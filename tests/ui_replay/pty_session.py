# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Bounded PTY session with honest I/O chronology (lane A, A04/A06).

Spawns a child on a pseudo-terminal, pumps output without blocking
indefinitely, and records actual driver writes, actual reads and resize
output offsets. Replay built on these records is semantic/scheduled:
PTY writes cannot force parser read chunking, so records never claim
exact-feed equivalence. Native observations are explicitly unavailable
here; they belong to lane C.
"""
import errno
import fcntl
import math
import os
import pty
import select
import signal
import struct
import subprocess
import termios
import time
import tty
from contextlib import contextmanager

REPLAY_KIND = "semantic/scheduled"
MAX_READ_BYTES = 1 << 20
_MAX_EINTR_RETRIES = 10


class SessionError(Exception):
    """A session budget, spawn, I/O or cleanup step failed visibly."""


def _is_finite_number(value):
    return type(value) in (int, float) and math.isfinite(value)


class Budgets:
    """Per-input/output/session/cleanup/close deadlines plus output cap."""

    def __init__(self, input_s=5.0, output_s=5.0, session_s=60.0,
                 cleanup_s=5.0, close_s=5.0, max_output_bytes=1 << 22,
                 max_input_bytes=64 << 20, max_records=1 << 20):
        for label, value in (("input_s", input_s), ("output_s", output_s),
                             ("session_s", session_s),
                             ("cleanup_s", cleanup_s), ("close_s", close_s)):
            if not _is_finite_number(value) or value <= 0:
                raise SessionError("budget %s must be a finite positive "
                                   "number" % label)
        for label, value in (("max_output_bytes", max_output_bytes),
                             ("max_input_bytes", max_input_bytes),
                             ("max_records", max_records)):
            if type(value) is not int or value <= 0:
                raise SessionError("%s must be a positive int" % label)
        self.input_s = input_s
        self.output_s = output_s
        self.session_s = session_s
        self.cleanup_s = cleanup_s
        self.close_s = close_s
        self.max_output_bytes = max_output_bytes
        self.max_input_bytes = max_input_bytes
        self.max_records = max_records

    def as_dict(self):
        return {"input_s": self.input_s, "output_s": self.output_s,
                "session_s": self.session_s, "cleanup_s": self.cleanup_s,
                "close_s": self.close_s,
                "max_output_bytes": self.max_output_bytes,
                "max_input_bytes": self.max_input_bytes,
                "max_records": self.max_records}


class _NullTimers:
    @contextmanager
    def phase(self, name):
        yield

    def snapshot(self):
        return {"version": 1, "enabled": False, "clock": None, "phases": {},
                "phase_total_ns": 0}


class _PopenChild:
    def __init__(self, popen):
        self._child = popen
        self.pid = popen.pid

    def poll(self):
        return self._child.poll()

    def state(self):
        code = self._child.poll()
        if code is None:
            return "running"
        if code >= 0:
            return "exited"
        return "signaled"

    def wait_deadline(self, seconds):
        try:
            self._child.wait(timeout=seconds)
        except subprocess.TimeoutExpired:
            return False
        return True

    def kill_group(self, signo):
        try:
            os.killpg(self.pid, signo)
        except ProcessLookupError:
            return False
        except PermissionError:
            return False
        return True

    def group_alive(self):
        try:
            os.killpg(self.pid, 0)
        except (ProcessLookupError, PermissionError):
            return False
        return True


class _ForkChild:
    def __init__(self, pid):
        self.pid = pid
        self._status = None
        self._unknown = False

    def poll(self):
        if self._status is None and not self._unknown:
            try:
                finished, status = os.waitpid(self.pid, os.WNOHANG)
            except ChildProcessError:
                self._unknown = True
                return None
            if finished == self.pid:
                if os.WIFEXITED(status):
                    self._status = os.WEXITSTATUS(status)
                elif os.WIFSIGNALED(status):
                    self._status = -os.WTERMSIG(status)
                else:
                    self._unknown = True
                    return None
        return self._status

    def state(self):
        if self._unknown:
            return "unknown"
        if self._status is None:
            return "running"
        if self._status >= 0:
            return "exited"
        return "signaled"

    def wait_deadline(self, seconds):
        deadline = time.monotonic() + seconds
        while self.poll() is None and not self._unknown \
                and time.monotonic() < deadline:
            time.sleep(0.01)
        return self.poll() is not None

    def kill_group(self, signo):
        try:
            os.killpg(self.pid, signo)
        except ProcessLookupError:
            return False
        except PermissionError:
            return False
        return True

    def group_alive(self):
        try:
            os.killpg(self.pid, 0)
        except (ProcessLookupError, PermissionError):
            return False
        return True


def _check_dims(cols, rows):
    if type(cols) is not int or type(rows) is not int \
            or cols <= 0 or rows <= 0:
        raise SessionError("dimensions must be positive ints, got %r x %r"
                           % (cols, rows))
    if cols * 8 > 65535 or rows * 16 > 65535:
        raise SessionError("dimensions exceed terminal packing limits "
                           "(cols*8 and rows*16 must fit in 16 bits)")


def _check_argv(argv):
    if not isinstance(argv, (list, tuple)) or not argv \
            or not all(isinstance(word, str) for word in argv) \
            or not argv[0]:
        raise SessionError("argv must be a non-empty list of strings")


def _check_timeout(value, what):
    if value is not None and (not _is_finite_number(value) or value < 0):
        raise SessionError("%s must be None or a finite non-negative number"
                           % what)


def _cleanup_failed_spawn(child, master, slave, stderr, budgets):
    """Stop only the initial group and reap the owned setup-failure child.

    No session owner has been returned, and a stream may still be blocking.
    Cleanup uses the child owner directly and closes every owned fd.
    """
    try:
        for signo, seconds in ((signal.SIGTERM, budgets.cleanup_s),
                               (signal.SIGKILL, min(budgets.cleanup_s, 2.0))):
            deadline = time.monotonic() + seconds
            while True:
                child.kill_group(signo)
                remaining = max(deadline - time.monotonic(), 0.0)
                if child.wait_deadline(min(remaining, 0.02)):
                    return
                if child.state() != "running" or time.monotonic() >= deadline:
                    break
            if child.poll() is not None:
                return
            if child.state() != "running":
                break
        raise SessionError("setup child reap unconfirmed")
    finally:
        for fd in (master, slave):
            if fd is not None:
                try:
                    os.close(fd)
                except OSError:
                    pass
        if stderr is not None:
            try:
                stderr.close()
            except (OSError, ValueError):
                pass


def _resize_fd(fd, cols, rows):
    _check_dims(cols, rows)
    try:
        fcntl.ioctl(fd, termios.TIOCSWINSZ,
                    struct.pack("HHHH", rows, cols, cols * 8, rows * 16))
    except OSError as failure:
        raise SessionError("resize ioctl failed: %s" % failure)


class PTYSession:
    """One bounded child on a PTY. Public methods enforce budgets and
    record chronology; close() is idempotent and never raises."""

    def __init__(self, master, stderr, child, argv, cols, rows, raw,
                 controlling, budgets, timers):
        self._master = master
        self._stderr = stderr
        self._child = child
        self._argv = list(argv)
        self._cols = cols
        self._rows = rows
        self._raw = raw
        self._controlling = controlling
        self._budgets = budgets
        self._timers = timers if timers is not None else _NullTimers()
        self._stdout = bytearray()
        self._stderr_bytes = bytearray()
        self._records = []
        self._seq = 0
        self._write_seq = 0
        self._input_total = 0
        self._discarded = 0
        self._exhausted = False
        self._consumed = 0
        self._eof = False
        self._stderr_eof = stderr is None
        self._closed = False
        self._evidence = None
        self._deadline = time.monotonic() + budgets.session_s

    @classmethod
    def _finish_spawn(cls, master, slave, stderr, child, argv, cols, rows,
                      raw, controlling, budgets, timers):
        # The child is owned before nonblocking setup or cls construction.
        # See docs/handoff/2026-10-03-turbo-testing-pty-review.md.
        try:
            os.close(slave)
            slave = None
            os.set_blocking(master, False)
            if stderr is not None:
                os.set_blocking(stderr.fileno(), False)
            return cls(master, stderr, child, argv, cols, rows, raw,
                       controlling, budgets, timers)
        except BaseException as failure:
            message = "spawn setup failed: %s" % failure
            try:
                _cleanup_failed_spawn(child, master, slave, stderr, budgets)
            except BaseException as cleanup_failure:
                message += "; cleanup failed: %s" % cleanup_failure
            raise SessionError(message) from failure

    @classmethod
    def spawn(cls, argv, cols=80, rows=25, env=None, raw=False,
              budgets=None, timers=None):
        """Spawn on a PTY without taking a controlling terminal."""
        _check_argv(argv)
        _check_dims(cols, rows)
        budgets = budgets or Budgets()
        timers = timers if timers is not None else _NullTimers()
        session = None
        # Startup phase exit can fail after construction. Keep ownership until
        # it completes; see docs/handoff/2026-10-03-turbo-testing-pty-startup.md.
        try:
            with timers.phase("startup"):
                try:
                    master, slave = pty.openpty()
                except OSError as failure:
                    raise SessionError("openpty failed: %s" % failure)
                try:
                    _resize_fd(slave, cols, rows)
                    if raw:
                        tty.setraw(slave)
                    child_env = os.environ.copy()
                    if env:
                        child_env.update(env)
                    child_env.setdefault("TERM", "xterm-256color")
                    child = subprocess.Popen(
                        list(argv), stdin=slave, stdout=slave,
                        stderr=subprocess.PIPE, env=child_env,
                        start_new_session=True)
                except (OSError, ValueError, TypeError, SessionError) as failure:
                    for fd in (master, slave):
                        try:
                            os.close(fd)
                        except OSError:
                            pass
                    raise SessionError("spawn failed: %s" % failure) from failure
                child_owner = _PopenChild(child)
                session = cls._finish_spawn(master, slave, child.stderr,
                                            child_owner, argv, cols, rows,
                                            raw, False, budgets, timers)
            return session
        except BaseException as failure:
            if session is None:
                raise
            message = "spawn startup failed: %s" % failure
            try:
                _cleanup_failed_spawn(child_owner, master, None,
                                      child.stderr, budgets)
            except BaseException as cleanup_failure:
                message += "; cleanup failed: %s" % cleanup_failure
            raise SessionError(message) from failure

    @classmethod
    def spawn_controlling(cls, argv, cols=80, rows=25, env=None, raw=False,
                          budgets=None, timers=None):
        """Spawn as a session leader with the PTY as controlling terminal
        (the Run handoff shape: setsid + TIOCSCTTY + stdio on the slave)."""
        _check_argv(argv)
        _check_dims(cols, rows)
        budgets = budgets if budgets is not None else Budgets()
        timers = timers if timers is not None else _NullTimers()
        session = None
        # Keep the constructed owner guarded through the final startup stamp.
        try:
            with timers.phase("startup"):
                try:
                    master, slave = pty.openpty()
                except OSError as failure:
                    raise SessionError("openpty failed: %s" % failure)
                try:
                    _resize_fd(slave, cols, rows)
                    if raw:
                        tty.setraw(slave)
                    child_env = os.environ.copy()
                    if env:
                        child_env.update(env)
                    child_env.setdefault("TERM", "xterm-256color")
                    pid = os.fork()
                except (OSError, ValueError, TypeError, SessionError) as failure:
                    for fd in (master, slave):
                        try:
                            os.close(fd)
                        except OSError:
                            pass
                    raise SessionError("spawn failed: %s" % failure) from failure
                if pid == 0:
                    try:
                        os.close(master)
                        os.setsid()
                        fcntl.ioctl(slave, termios.TIOCSCTTY, 0)
                        for number in (0, 1, 2):
                            os.dup2(slave, number)
                        if slave > 2:
                            os.close(slave)
                        os.execve(argv[0], list(argv), child_env)
                    except BaseException:
                        os._exit(99)
                child_owner = _ForkChild(pid)
                session = cls._finish_spawn(master, slave, None, child_owner,
                                            argv, cols, rows, raw, True,
                                            budgets, timers)
            return session
        except BaseException as failure:
            if session is None:
                raise
            message = "spawn startup failed: %s" % failure
            try:
                _cleanup_failed_spawn(child_owner, master, None, None, budgets)
            except BaseException as cleanup_failure:
                message += "; cleanup failed: %s" % cleanup_failure
            raise SessionError(message) from failure

    @property
    def replay_kind(self):
        return REPLAY_KIND

    def __enter__(self):
        return self

    def __exit__(self, exc_type, exc_value, traceback):
        self.close()
        return False

    def _check_open(self):
        if self._closed:
            raise SessionError("session is closed")

    def _check_session(self):
        if time.monotonic() >= self._deadline:
            raise SessionError("session budget exhausted after %.1fs"
                               % self._budgets.session_s)

    def _wait_slice(self, local_deadline, cap):
        """Bound one wait slice by the local, session and step caps.

        Expiration boundary is now >= deadline everywhere, matching
        the input `remaining <= 0` checks. Callers recheck budgets
        after the wait and refuse late success with capture kept.
        """
        now = time.monotonic()
        return min(local_deadline - now, self._deadline - now, cap)

    def _record(self, entry):
        if len(self._records) >= self._budgets.max_records:
            raise SessionError("record bound exceeded at %d records"
                               % len(self._records))
        entry["seq"] = self._seq
        self._seq += 1
        self._records.append(entry)

    def _wait_writable(self, deadline):
        while True:
            now = time.monotonic()
            if now >= self._deadline:
                raise SessionError("session budget exhausted after %.1fs"
                                   % self._budgets.session_s)
            remaining = deadline - now
            if remaining <= 0:
                raise SessionError("input budget exhausted")
            try:
                _, ready, _ = select.select(
                    [], [self._master], [],
                    max(self._wait_slice(deadline, remaining), 0.0))
            except InterruptedError:
                continue
            except (OSError, ValueError) as failure:
                raise SessionError("select failed: %s" % failure)
            if not ready:
                continue
            return

    def _write_raw(self, data, deadline, attempt):
        view = bytes(data)
        offset = 0
        while offset < len(view):
            if time.monotonic() >= deadline:
                raise SessionError("input budget exhausted")
            self._check_session()
            # Reserve this chunk plus the call summary before the
            # irreversible send, so partial writes never emit bytes that
            # cannot be recorded.
            if len(self._records) + 2 > self._budgets.max_records:
                raise SessionError("record bound exceeded")
            try:
                count = os.write(self._master, view[offset:])
            except InterruptedError:
                continue
            except BlockingIOError:
                self._wait_writable(deadline)
                continue
            except OSError as failure:
                raise SessionError("write failed: %s" % failure)
            if count == 0:
                self._wait_writable(deadline)
                continue
            self._record({"kind": "write_chunk", "attempt": attempt,
                          "bytes_hex": view[offset:offset + count].hex(),
                          "byte_len": count, "offset": offset})
            self._input_total += count
            offset += count

    def write(self, data):
        """Write bytes; records one entry per call (call boundaries, not
        transport chunks)."""
        self._check_open()
        self._check_session()
        if not isinstance(data, bytes):
            raise SessionError("write needs bytes")
        if self._input_total + len(data) > self._budgets.max_input_bytes:
            raise SessionError("input byte bound exceeded")
        if len(self._records) + 2 > self._budgets.max_records:
            raise SessionError("record bound exceeded")
        with self._timers.phase("input"):
            deadline = time.monotonic() + self._budgets.input_s
            self._write_seq += 1
            self._write_raw(data, deadline, self._write_seq)
            self._check_session()
            if time.monotonic() >= deadline:
                raise SessionError("input budget exhausted")
            self._record({"kind": "write", "attempt": self._write_seq,
                          "bytes_hex": data.hex(), "byte_len": len(data)})
        return len(data)

    def _read_fd(self, fd, size):
        attempts = 0
        while True:
            try:
                return os.read(fd, size)
            except InterruptedError:
                attempts += 1
                if attempts > _MAX_EINTR_RETRIES:
                    return None
            except BlockingIOError:
                return None

    def _select_ready(self, fds, timeout):
        stop = time.monotonic() + max(timeout, 0.0)
        while True:
            try:
                ready, _, _ = select.select(
                    fds, [], [], max(stop - time.monotonic(), 0.0))
                return ready
            except InterruptedError:
                if time.monotonic() >= stop:
                    return []
                continue
            except (OSError, ValueError) as failure:
                raise SessionError("select failed: %s" % failure)

    def _pump_once(self, timeout, max_read):
        fds = [self._master]
        if self._stderr is not None and not self._stderr_eof:
            fds.append(self._stderr.fileno())
        ready = self._select_ready(fds, timeout)
        got = False
        for fd in ready:
            try:
                chunk = self._read_fd(fd, max_read)
            except OSError as failure:
                if fd == self._master and failure.errno == errno.EIO:
                    chunk = b""
                else:
                    raise SessionError("read failed: %s" % failure)
            if chunk is None:
                continue
            if chunk == b"":
                if fd == self._master and not self._eof:
                    self._record({"kind": "eof", "stream": "stdout",
                                  "output_offset": len(self._stdout)})
                    self._eof = True
                elif self._stderr is not None \
                        and fd == self._stderr.fileno():
                    self._stderr_eof = True
                continue
            stream = "stdout" if fd == self._master else "stderr"
            retained = len(self._stdout) + len(self._stderr_bytes)
            if retained + len(chunk) > self._budgets.max_output_bytes:
                self._discarded += len(chunk)
                if not self._exhausted:
                    self._exhausted = True
                    self._record({"kind": "exhausted", "stream": stream,
                                  "discarded": len(chunk),
                                  "output_offset": len(self._stdout)})
                raise SessionError("output cap exceeded at %d retained bytes"
                                   % retained)
            # Refuse before retaining so buffers never hold bytes that
            # cannot be recorded; the bytes are counted as discarded,
            # which stays visible in evidence.
            if len(self._records) + 1 > self._budgets.max_records:
                self._discarded += len(chunk)
                raise SessionError("record bound exceeded")
            if fd == self._master:
                self._stdout.extend(chunk)
            else:
                self._stderr_bytes.extend(chunk)
            self._record({"kind": "read", "stream": stream,
                          "bytes_hex": chunk.hex(),
                          "byte_len": len(chunk),
                          "output_offset": len(self._stdout)})
            got = True
        return got

    def _pump_discard(self):
        """Pump during cleanup: drop bytes into the discard counter (EOF
        tracking preserved) so a spewing child cannot grow buffers."""
        try:
            fds = [self._master]
            if self._stderr is not None and not self._stderr_eof:
                fds.append(self._stderr.fileno())
            ready = self._select_ready(fds, 0.02)
        except SessionError:
            return False
        got = False
        for fd in ready:
            try:
                chunk = self._read_fd(fd, 65536)
            except OSError as failure:
                if fd == self._master and failure.errno == errno.EIO:
                    chunk = b""
                else:
                    return False
            if chunk is None:
                continue
            if chunk == b"":
                if fd == self._master and not self._eof:
                    self._eof = True
                    try:
                        self._record({"kind": "eof", "stream": "stdout",
                                      "output_offset": len(self._stdout)})
                    except SessionError:
                        pass
                elif self._stderr is not None \
                        and fd == self._stderr.fileno():
                    self._stderr_eof = True
                continue
            self._discarded += len(chunk)
            got = True
        return got

    def _drain_pass(self, wait_s, max_read):
        got = self._pump_once(wait_s, max_read)
        tail = min(0.02, max(self._deadline - time.monotonic(), 0.0))
        stop = time.monotonic() + tail
        while time.monotonic() < stop:
            if not self._pump_once(0, max_read):
                break
            got = True
        return got

    def pump(self, timeout=None, max_read=65536):
        """Pump ready output once; returns True when bytes arrived."""
        self._check_open()
        self._check_session()
        _check_timeout(timeout, "pump timeout")
        if type(max_read) is not int or max_read <= 0:
            raise SessionError("max_read must be a positive int")
        capped = min(max_read, MAX_READ_BYTES)
        remaining = self._deadline - time.monotonic()
        wait = min(timeout or 0.0, max(remaining, 0.0))
        with self._timers.phase("input"):
            got = self._drain_pass(wait, capped)
        self._check_session()
        return got

    def read_until(self, marker, timeout=None):
        """Read until marker bytes arrive; returns bytes since the last
        consumed position."""
        self._check_open()
        self._check_session()
        if not isinstance(marker, bytes) or not marker:
            raise SessionError("read_until needs a non-empty bytes marker")
        _check_timeout(timeout, "read timeout")
        limit = self._budgets.output_s if timeout is None else timeout
        with self._timers.phase("input"):
            deadline = time.monotonic() + limit
            while True:
                at = self._stdout.find(marker, self._consumed)
                if at >= 0:
                    self._check_session()
                    if time.monotonic() >= deadline:
                        raise SessionError("output budget exhausted")
                    end = at + len(marker)
                    out = bytes(self._stdout[self._consumed:end])
                    self._consumed = end
                    return out
                self._check_session()
                remaining = deadline - time.monotonic()
                if remaining <= 0:
                    raise SessionError("output budget exhausted")
                self._pump_once(self._wait_slice(deadline, 0.05), 65536)
                if self._eof and \
                        self._stdout.find(marker, self._consumed) < 0:
                    raise SessionError("EOF before marker arrived")

    def drain(self, timeout=None):
        """Drain until EOF; raises on timeout (a held stream stays held)."""
        self._check_open()
        self._check_session()
        _check_timeout(timeout, "drain timeout")
        limit = self._budgets.output_s if timeout is None else timeout
        with self._timers.phase("input"):
            deadline = time.monotonic() + limit
            while not (self._eof and self._stderr_eof):
                self._check_session()
                remaining = deadline - time.monotonic()
                if remaining <= 0:
                    raise SessionError("drain timed out; a stream stays open")
                self._pump_once(self._wait_slice(deadline, 0.05), 65536)
            self._check_session()
            if time.monotonic() >= deadline:
                raise SessionError("output budget exhausted")
            out = bytes(self._stdout[self._consumed:])
            self._consumed = len(self._stdout)
            return out

    def resize(self, cols, rows):
        """Resize the PTY; records the output offset at the resize."""
        self._check_open()
        self._check_session()
        if len(self._records) + 1 > self._budgets.max_records:
            raise SessionError("record bound exceeded")
        _resize_fd(self._master, cols, rows)
        self._cols, self._rows = cols, rows
        self._record({"kind": "resize", "cols": cols, "rows": rows,
                      "output_offset": len(self._stdout)})

    def poll(self):
        return self._child.poll()

    def _records_raw(self):
        return {"replay_kind": REPLAY_KIND,
                "records": [dict(entry) for entry in self._records]}

    def records(self):
        with self._timers.phase("artifact"):
            return self._records_raw()

    def _snapshot_raw(self):
        evidence = {
            "argv": list(self._argv),
            "cols": self._cols,
            "rows": self._rows,
            "raw": self._raw,
            "controlling": self._controlling,
            "output_hex": bytes(self._stdout).hex(),
            "output_len": len(self._stdout),
            "stderr_len": len(self._stderr_bytes),
            "discarded_bytes": self._discarded,
            "output_exhausted": self._exhausted,
            "records": [dict(entry) for entry in self._records],
            "replay_kind": REPLAY_KIND,
            "exit_status": self._child.poll(),
            "exit_state": self._child.state(),
            "native_observations": {
                "available": False,
                "reason": "pty-session",
            },
            "budgets": self._budgets.as_dict(),
        }
        if self._evidence is not None:
            evidence["close"] = dict(self._evidence["close"])
            evidence["cleanup"] = dict(self._evidence["cleanup"])
        return evidence

    def snapshot(self):
        """Capture evidence; callable before cleanup and after close."""
        with self._timers.phase("artifact"):
            evidence = self._snapshot_raw()
        evidence["timers"] = self._timers.snapshot()
        return evidence

    def _cleanup_group(self):
        budgets = self._budgets
        start = time.monotonic()
        signal_sent = None
        if self._child.kill_group(signal.SIGTERM):
            signal_sent = "SIGTERM"
        deadline = start + budgets.cleanup_s
        while time.monotonic() < deadline:
            self._pump_discard()
            status = self._child.poll()
            if status is not None and not self._child.group_alive():
                break
            if status is None and self._child.state() != "running":
                break
            # A just-spawned child may not have joined its group yet, so a
            # missed first kill is retried until a signal lands or the
            # child is reaped; a missing group alone never ends cleanup.
            if signal_sent is None \
                    and self._child.kill_group(signal.SIGTERM):
                signal_sent = "SIGTERM"
        reaped = self._child.poll() is not None
        if (reaped and self._child.group_alive()) \
                or (not reaped
                    and self._child.state() == "running"):
            if self._child.kill_group(signal.SIGKILL):
                signal_sent = "SIGKILL"
            deadline = time.monotonic() + min(budgets.cleanup_s, 2.0)
            while time.monotonic() < deadline:
                self._pump_discard()
                status = self._child.poll()
                if status is not None and not self._child.group_alive():
                    break
                if status is None and self._child.state() != "running":
                    break
                self._child.kill_group(signal.SIGKILL)
            reaped = self._child.poll() is not None
        stop = time.monotonic() + 1.0
        while not (self._eof and self._stderr_eof) \
                and time.monotonic() < stop:
            if not self._pump_discard():
                break
        elapsed = time.monotonic() - start
        alive = self._child.group_alive()
        return {
            "signal": signal_sent,
            "reaped": reaped,
            "group_alive": alive,
            "within_budget": bool(reaped and not alive
                                  and elapsed <= budgets.cleanup_s),
            "elapsed_s": elapsed,
            # Limited contract: only the direct child's initial group
            # is signaled. Whole-session descendant cleanup is
            # unavailable here (a setpgid descendant survives); A10
            # Run needs the reviewed broader mechanism.
            "descendant_coverage": "initial-group-only",
        }

    def _close_fds(self):
        ok = True
        try:
            os.close(self._master)
        except OSError:
            ok = False
        if self._stderr is not None:
            try:
                self._stderr.close()
            except (OSError, ValueError):
                ok = False
        return ok

    def _safe_reaped(self):
        try:
            return self._child.poll() is not None
        except Exception:
            return False

    def close(self):
        """Terminate the group, close every fd, return final evidence.
        Idempotent; records outcomes instead of raising. Teardown runs
        under finally so a drain/signal/timer failure cannot strand the
        child, the fds or the evidence itself."""
        if self._closed:
            return self._evidence
        self._closed = True
        teardown_error = None
        cleanup = None
        try:
            with self._timers.phase("cleanup"):
                cleanup = self._cleanup_group()
        except Exception as failure:
            teardown_error = "%s: %s" % (type(failure).__name__, failure)
        finally:
            if cleanup is None:
                try:
                    cleanup = self._cleanup_group()
                except Exception as failure:
                    extra = "%s: %s" % (type(failure).__name__, failure)
                    parts = [part for part in (teardown_error, extra)
                             if part]
                    teardown_error = "; ".join(parts)
                    cleanup = {"signal": None,
                               "reaped": self._safe_reaped(),
                               "group_alive": None, "within_budget": False,
                               "elapsed_s": 0.0,
                               "descendant_coverage": "initial-group-only"}
            close_start = time.monotonic()
            close_ok = self._close_fds()
            close_elapsed = time.monotonic() - close_start
        cleanup["teardown_error"] = teardown_error
        self._evidence = self._snapshot_raw()
        self._evidence["close"] = {
            "within_budget": bool(close_ok
                                  and close_elapsed <= self._budgets.close_s),
            "budget_s": self._budgets.close_s,
            "elapsed_s": close_elapsed,
        }
        self._evidence["cleanup"] = cleanup
        try:
            self._evidence["timers"] = self._timers.snapshot()
        except Exception as failure:
            self._evidence["timers"] = {
                "error": "%s: %s" % (type(failure).__name__, failure)}
        return self._evidence
