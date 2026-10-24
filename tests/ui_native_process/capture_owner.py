# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Private shared capture owner; REVIEW E06 prerequisite at ceb1a9f3.

Transport and I/O time providers are supplied per invocation. Cleanup time is
separate from the I/O clock. Initial-group signalling is an outcome, not proof
of group absence or complete descendant cleanup.
"""
from dataclasses import dataclass
import errno
import math
import os
import signal
import time

MAX_ARGV = 9  # Accepted native command prefix8 plus its fixture directory.
MAX_STDIN = 70932  # header20 + initial4096 + 64*header20 + payload65536.
MAX_STDOUT = 2 * 1024 * 1024
MAX_STDERR = 65536


@dataclass(frozen=True)
class CleanupPolicy:
    attempts: int
    seconds: float
    total: bool

    def __post_init__(self):
        if (type(self.attempts) is not int or not 1 <= self.attempts <= 2 or
                type(self.seconds) not in (int, float) or
                not 0 < self.seconds <= 2 or not math.isfinite(self.seconds) or
                type(self.total) is not bool):
            raise ValueError("bounded cleanup policy required")


@dataclass(frozen=True)
class Result:
    stdout: bytes
    stderr: bytes
    returncode: int | None
    failure: str | None
    cause: BaseException | None
    cleanup_failures: tuple
    reaped: bool
    pipes_closed: bool
    stdout_complete: bool
    stderr_complete: bool
    initial_group_signal: str

    def legacy_tuple(self):
        """Project the accepted native failure precedence without mutation."""
        failure = self.failure
        if "reap" in self.cleanup_failures:
            failure = "reap"
        elif failure is None:
            if "group" in self.cleanup_failures:
                failure = "group"
            elif "close" in self.cleanup_failures:
                failure = "close"
        return self.stdout, self.stderr, self.returncode, failure, self.initial_group_signal


def _preflight(argv, stdin, cwd, env, timeout, stdout_cap, stderr_cap, cleanup):
    if (type(argv) not in (list, tuple) or not 1 <= len(argv) <= MAX_ARGV or
            any(type(word) is not str or not word or len(word) > 4096 or "\0" in word
                for word in argv) or not os.path.isabs(argv[0])):
        raise ValueError("bounded absolute command required")
    if stdin is not None and (type(stdin) is not bytes or len(stdin) > MAX_STDIN):
        raise ValueError("bounded byte input required")
    if cwd is not None and (type(cwd) is not str or "\0" in cwd):
        raise ValueError("explicit cwd required")
    if (type(env) is not dict or any(type(key) is not str or not key or
                                   "\0" in key or "=" in key or
                                   type(value) is not str or "\0" in value
                                   for key, value in env.items())):
        raise ValueError("explicit string environment required")
    if (type(timeout) not in (int, float) or not 0 < timeout <= 30 or
            not math.isfinite(timeout)):
        raise ValueError("positive finite I/O deadline required")
    if (type(stdout_cap) is not int or not 0 <= stdout_cap <= MAX_STDOUT or
            type(stderr_cap) is not int or not 0 <= stderr_cap <= MAX_STDERR):
        raise ValueError("bounded stream capacities required")
    if type(cleanup) is not CleanupPolicy:
        raise ValueError("explicit cleanup policy required")
    try:
        for word in argv:
            os.fsencode(word)
        if cwd is not None:
            os.fsencode(cwd)
        for key, value in env.items():
            os.fsencode(key)
            os.fsencode(value)
    except UnicodeError as error:
        raise ValueError("filesystem-encodable command required") from error


def capture(argv, *, stdin, cwd, env, timeout, stdout_cap, stderr_cap,
            cleanup, dependencies):
    """Return raw capture and owned cleanup facts after one isolated launch.

    Malformed requests refuse before launch. Popen OSError escapes unchanged;
    no child owner exists yet. KeyboardInterrupt is propagated unchanged after
    cleanup, with its immutable Result attached as capture_result. Native
    compatibility samples the first I/O time after Popen and keeps its normal
    I/O-bound wait followed by the final cleanup wait.
    """
    _preflight(argv, stdin, cwd, env, timeout, stdout_cap, stderr_cap, cleanup)
    process, transport, selectors = (dependencies.subprocess, dependencies.os,
                                     dependencies.selectors)
    io_time, cleanup_time = dependencies.time, dependencies.cleanup_time
    child = process.Popen(list(argv), stdin=process.DEVNULL if stdin is None else process.PIPE,
                          stdout=process.PIPE, stderr=process.PIPE, cwd=cwd,
                          start_new_session=True, close_fds=True, env=dict(env))
    output, error, offset = bytearray(), bytearray(), 0
    failure, cause, interrupted = None, None, None
    cleanup_failures = []
    ready, phase = None, "setup"
    group_signalled, exit_observed = False, False
    group_outcome = "not_attempted"
    complete = {"stdout": False, "stderr": False}

    def stop_group():
        nonlocal group_signalled, group_outcome
        if group_signalled:
            return
        group_signalled = True
        try:
            transport.killpg(child.pid, signal.SIGKILL)
            group_outcome = "sent"
        except ProcessLookupError:
            group_outcome = "absent"
        except OSError as error:
            group_outcome = "permission_refused" if error.errno == errno.EPERM else "failed"
            # Preserve the accepted observed-zombie EPERM policy separately
            # from evidence that any live initial-group members disappeared.
            if not (exit_observed and error.errno == errno.EPERM):
                cleanup_failures.append("group")
            if not exit_observed and child.returncode is None:
                try:
                    child.kill()
                except ProcessLookupError:
                    pass
                except OSError:
                    cleanup_failures.append("group")

    try:
        # The native fixture replaces only this provider, not cleanup time.
        deadline = io_time.monotonic() + timeout
        ready = selectors.DefaultSelector()
        for stream, event, name in ((child.stdin, selectors.EVENT_WRITE, "input"),
                                    (child.stdout, selectors.EVENT_READ, "stdout"),
                                    (child.stderr, selectors.EVENT_READ, "stderr")):
            if stream is None:
                continue
            if name == "input" and not stdin:
                stream.close()
                continue
            transport.set_blocking(stream.fileno(), False)
            ready.register(stream, event, name)
        phase = "io"
        while ready.get_map():
            remaining = deadline - io_time.monotonic()
            if remaining <= 0:
                failure = "timeout"
                break
            try:
                events = ready.select(min(remaining, 0.05))
            except InterruptedError:
                continue
            for key, _ in events:
                stream, name = key.fileobj, key.data
                if name == "input":
                    try:
                        written = transport.write(stream.fileno(), stdin[offset:offset + 16384])
                        if not written:
                            raise OSError("input write made no progress")
                        offset += written
                    except BrokenPipeError:
                        offset = len(stdin)
                    except (BlockingIOError, InterruptedError):
                        continue
                    if offset == len(stdin):
                        ready.unregister(stream)
                        stream.close()
                else:
                    try:
                        data = transport.read(stream.fileno(), 16384)
                    except (BlockingIOError, InterruptedError):
                        continue
                    if not data:
                        complete[name] = True
                        ready.unregister(stream)
                        stream.close()
                        continue
                    target, maximum = ((output, stdout_cap) if name == "stdout"
                                       else (error, stderr_cap))
                    available = maximum - len(target)
                    target.extend(data[:available])
                    if len(data) > available:
                        failure = name
                        break
            if failure:
                break
        if failure is None:
            phase = "exit"
            waitid = getattr(transport, "waitid", None)
            names = ("P_PID", "WEXITED", "WNOWAIT", "WNOHANG",
                     "CLD_EXITED", "CLD_KILLED", "CLD_DUMPED")
            if not callable(waitid) or not all(hasattr(transport, name) for name in names):
                failure = "exit"
            else:
                while True:
                    remaining = deadline - io_time.monotonic()
                    if remaining <= 0:
                        failure = "timeout"
                        break
                    try:
                        exited = waitid(transport.P_PID, child.pid,
                                        transport.WEXITED | transport.WNOWAIT | transport.WNOHANG)
                    except InterruptedError:
                        continue
                    if exited is not None:
                        exit_observed = (exited.si_pid == child.pid and
                                         exited.si_code in (transport.CLD_EXITED,
                                                            transport.CLD_KILLED,
                                                            transport.CLD_DUMPED))
                        if not exit_observed:
                            failure = "exit"
                        break
                    io_time.sleep(min(remaining, 0.01))
        if failure is None:
            stop_group()
        if failure is None and not cleanup_failures and not cleanup.total:
            while True:
                remaining = deadline - io_time.monotonic()
                if remaining <= 0:
                    failure = "timeout"
                    break
                try:
                    child.wait(timeout=remaining)
                    break
                except InterruptedError:
                    continue
                except process.TimeoutExpired:
                    failure = "timeout"
                    break
    except OSError as caught:
        failure, cause = phase, caught
    except KeyboardInterrupt as caught:
        failure, cause, interrupted = "cancel", caught, caught
    finally:
        stop_group()
        cleanup_deadline = cleanup_time.monotonic() + cleanup.seconds if cleanup.total else None
        for _ in range(cleanup.attempts):
            remaining = (cleanup_deadline - cleanup_time.monotonic()
                         if cleanup.total else cleanup.seconds)
            if remaining <= 0:
                cleanup_failures.append("reap")
                break
            try:
                child.wait(timeout=remaining)
                break
            except (process.TimeoutExpired, OSError):
                cleanup_failures.append("reap")
        for stream in (child.stdin, child.stdout, child.stderr):
            if stream is not None:
                try:
                    stream.close()
                except OSError:
                    cleanup_failures.append("close")
        if ready is not None:
            try:
                ready.close()
            except OSError:
                cleanup_failures.append("close")
    result = Result(bytes(output), bytes(error), child.returncode, failure, cause,
                    tuple(cleanup_failures), child.returncode is not None,
                    all(stream.closed for stream in (child.stdin, child.stdout, child.stderr)
                        if stream is not None), complete["stdout"], complete["stderr"], group_outcome)
    if interrupted is not None:
        interrupted.capture_result = result
        raise interrupted
    return result
