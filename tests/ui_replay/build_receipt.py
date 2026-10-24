#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Measured fresh-build companion receipts (lane A, A11 slice 2).

Bounded subprocess runner, closure discovery, hash helpers,
and the fresh_make_receipt builder with depfile guards.
"""

import hashlib
import json
import math
import os
import selectors
import signal
import subprocess
import time
from pathlib import Path

APPS = ("borland_editor", "turbo_c")
# The app entry points at this repository's root: the editor profile is the
# app-model PTY harness entry (upstream examples/borland_editor.c role).
APP_SOURCES = {"borland_editor": "editor_profile.c",
               "turbo_c": "turbo_c.c"}


def app_source_dir():
    """The directory holding the Turbo app sources and sample headers."""
    return "."


def app_source(app):
    """The app entry point, relative to the repository root."""
    if app not in APP_SOURCES:
        raise BuildError("unknown app: %r" % (app,))
    return APP_SOURCES[app]
RUN_COMMAND_DEFAULT_CAP = 1 << 20
RUN_COMMAND_REAP_TIMEOUT = 5
DEFAULT_EXTERNAL_PREFIXES = ("/nix/store/", "/usr/include/",
                             "/usr/lib/", "/Library/Developer/",
                             "/Applications/")
SAMPLE_HEADERS = ["borland_sample.h", "borland_sample_effects.h",
                  "borland_sample_help.h", "borland_sample_search.h",
                  "borland_sample_demo.h", "borland_sample_file.h",
                  "borland_sample_policy.h", "borland_sample_menus.h",
                  "borland_sample_run.h", "borland_sample_intelligence.h",
                  "borland_sample_dock.h", "borland_sample_languages.h",
                  "borland_sample_save_as.h", "borland_sample_tool.h",
                  "turbo_c_run_adapter.h", "turbo_c_adapter.h"]


class BuildError(Exception):
    """A build receipt step failed visibly."""


def file_identity(path):
    """Hash one file as a {path, bytes, sha256} record."""
    path = Path(path)
    data = path.read_bytes()
    return {"path": str(path), "bytes": len(data),
            "sha256": hashlib.sha256(data).hexdigest()}


def dependency_root():
    """The pinned timui.h source tree (TIMUI_SRC), or a typed refusal.

    The library is this repository's pinned dependency: its sources live
    under the flake input's read-only store path exported as TIMUI_SRC,
    never inside this repository."""
    root = os.environ.get("TIMUI_SRC")
    if not root:
        raise BuildError("TIMUI_SRC is not set: the pinned dependency "
                         "sources are required for the receipt closure")
    return Path(root)


def closure_inputs(repo_root, app):
    """Discover the conservative required source closure, sorted."""
    if app not in APPS:
        raise BuildError("unknown app: %r" % (app,))
    root = Path(repo_root)
    dep = dependency_root()
    members = []
    explicit = [root / app_source("borland_editor"),
                root / app_source("turbo_c")]
    explicit += [root / app_source_dir() / name
                 for name in SAMPLE_HEADERS]
    explicit += [dep / "include" / "timui.h",
                 dep / "include" / "timui_borland.h",
                 dep / "src" / "timui_int.h",
                 dep / "tools" / "vendor" / "stb_image.h"]
    for path in explicit:
        if not path.is_file():
            raise BuildError("required source missing: %s"
                             % (path,))
        members.append(path)
    members.extend(sorted(path for path in
                          (dep / "src").glob("timui_*.c")
                          if path.is_file()))
    borland = dep / "src" / "borland"
    if borland.is_dir():
        members.extend(sorted(path for path in
                              borland.rglob("*")
                              if path.is_file()))
    return sorted(members)


def verify_binary(path, sha256):
    """Re-hash a binary against its expected digest."""
    path = Path(path)
    try:
        data = path.read_bytes()
    except OSError:
        raise BuildError("binary missing: %s" % (path,))
    digest = hashlib.sha256(data).hexdigest()
    if digest != sha256:
        raise BuildError("binary hash mismatch: %s" % (path,))
    return {"bytes": len(data), "sha256": digest}


def run_command(argv, cwd, timeout_s,
                output_cap=RUN_COMMAND_DEFAULT_CAP, *,
                isolated=True):
    """Run argv with a real deadline and capped streams.

    Single-threaded capture over selectors plus nonblocking
    reads, one owned child, finite EOF/deadline handling.
    Returns (status, stdout, stderr). Isolated runs own a new
    session and kill the whole group on deadline/cap
    overflow; same-group runs kill and reap only the exact
    direct child while the outer owner handles the group.
    Deadline expiry raises TimeoutExpired; cap overflow
    raises BuildError. Non-finite deadlines refuse before
    launch; setup failures kill, reap, and close before a
    typed refusal. Cleanup waits carry a finite bound; an
    unconfirmed reap refuses with BuildError. Isolated
    normal completion observes the leader without
    consuming it, signals the initial group, then reaps
    boundedly before returning the preserved status and
    streams. A signal outcome alone proves no descendant
    or group cleanup. Selector-wait and non-blocking
    read faults kill the owned target, reap boundedly,
    close capture, and refuse as BuildError keeping
    the original cause; KeyboardInterrupt cleans up
    the same way and propagates unchanged. No group
    signal follows once the leader is reaped.
    If the owned reap itself times out, that
    secondary refusal is kept as `cleanup_error`
    while the primary still raises.
    """
    if timeout_s is None:
        raise TypeError("run_command needs a real deadline")
    if not math.isfinite(timeout_s):
        raise ValueError("run_command needs a finite deadline")
    words = [str(part) for part in argv]
    try:
        proc = subprocess.Popen(
            words, cwd=str(cwd),
            stdout=subprocess.PIPE, stderr=subprocess.PIPE,
            stdin=subprocess.DEVNULL,
            start_new_session=isolated)
    except OSError as failure:
        raise BuildError("command failed to start: %s"
                         % (failure,))
    child_pid = proc.pid
    streams = {"stdout": proc.stdout, "stderr": proc.stderr}
    collected = {"stdout": bytearray(), "stderr": bytearray()}
    selector = None

    def kill_target():
        try:
            if isolated:
                os.killpg(child_pid, signal.SIGKILL)
            else:
                proc.kill()
        except (ProcessLookupError, PermissionError):
            pass

    def reap_target():
        try:
            return proc.wait(timeout=RUN_COMMAND_REAP_TIMEOUT)
        except subprocess.TimeoutExpired as failure:
            raise BuildError("reap timed out: %s"
                             % (failure,)) from failure

    def cleanup_target():
        if proc.returncode is None:
            kill_target()
        try:
            reap_target()
        except BuildError as cleanup:
            return cleanup
        return None

    def observe_leader():
        """Non-consuming isolated exit observation.

        True once the leader has exited, False while it
        runs. Raises BuildError when observation is
        unavailable or nonconforming.
        """
        waitid = getattr(os, "waitid", None)
        names = ("P_PID", "WEXITED", "WNOWAIT", "WNOHANG",
                 "CLD_EXITED", "CLD_KILLED", "CLD_DUMPED")
        if (not callable(waitid)
                or not all(hasattr(os, name)
                           for name in names)):
            raise BuildError(
                "leader exit observation unavailable")
        try:
            exited = waitid(os.P_PID, proc.pid,
                            os.WEXITED | os.WNOWAIT
                            | os.WNOHANG)
        except InterruptedError:
            return False
        except OSError as failure:
            raise BuildError(
                "leader exit observation failed: %s"
                % (failure,)) from failure
        if exited is None:
            return False
        if (exited.si_pid != proc.pid
                or exited.si_code not in (os.CLD_EXITED,
                                          os.CLD_KILLED,
                                          os.CLD_DUMPED)):
            raise BuildError(
                "leader exit observation nonconforming")
        return True

    def observe_or_cleanup():
        try:
            return observe_leader()
        except BuildError:
            kill_target()
            try:
                reap_target()
            except BuildError:
                pass
            raise

    def close_capture():
        if selector is not None:
            for key in list(selector.get_map().values()):
                try:
                    selector.unregister(key.fd)
                except (KeyError, ValueError):
                    pass
        for stream in (proc.stdout, proc.stderr):
            try:
                stream.close()
            except OSError:
                pass

    def close_selector():
        if selector is None:
            return
        try:
            selector.close()
        except OSError:
            pass

    try:
        selector = selectors.DefaultSelector()
        for name, stream in (("stdout", proc.stdout),
                             ("stderr", proc.stderr)):
            os.set_blocking(stream.fileno(), False)
            selector.register(stream.fileno(),
                              selectors.EVENT_READ,
                              data=name)
    except OSError as failure:
        kill_target()
        try:
            reap_target()
        finally:
            close_capture()
            close_selector()
        raise BuildError("capture setup failed: %s"
                         % (failure,)) from failure

    def expired():
        kill_target()
        try:
            reap_target()
        finally:
            close_capture()
        raise subprocess.TimeoutExpired(
            cmd=words, timeout=timeout_s,
            output=bytes(collected["stdout"]),
            stderr=bytes(collected["stderr"]))

    def overfull():
        kill_target()
        try:
            reap_target()
        finally:
            close_capture()
        raise BuildError("command output exceeded %d bytes"
                         % (output_cap,))

    deadline = time.monotonic() + timeout_s
    try:
        status = None
        observed = False
        while True:
            if status is None and not observed:
                if isolated:
                    observed = observe_or_cleanup()
                else:
                    status = proc.poll()
            if (status is not None or observed) \
                    and not selector.get_map():
                break
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                expired()
            if selector.get_map():
                events = selector.select(timeout=remaining)
                for key, _mask in events:
                    try:
                        chunk = os.read(key.fd, 65536)
                    except BlockingIOError:
                        continue
                    if not chunk:
                        try:
                            selector.unregister(key.fd)
                        except (KeyError, ValueError):
                            pass
                        try:
                            streams[key.data].close()
                        except OSError:
                            pass
                        continue
                    collected[key.data].extend(chunk)
                    if len(collected[key.data]) > output_cap:
                        overfull()
            elif isolated:
                while True:
                    if observe_or_cleanup():
                        observed = True
                        break
                    remaining = deadline - time.monotonic()
                    if remaining <= 0:
                        expired()
                    time.sleep(min(remaining, 0.01))
            else:
                try:
                    status = proc.wait(timeout=remaining)
                except subprocess.TimeoutExpired:
                    expired()
        if isolated:
            kill_target()
            status = reap_target()
        return (status, bytes(collected["stdout"]),
                bytes(collected["stderr"]))
    except OSError as failure:
        secondary = cleanup_target()
        primary = BuildError("capture failed: %s"
                             % (failure,))
        if secondary is not None:
            primary.cleanup_error = secondary
        raise primary from failure
    except KeyboardInterrupt as stop:
        secondary = cleanup_target()
        if secondary is not None:
            stop.cleanup_error = secondary
        raise
    finally:
        close_capture()
        close_selector()


def _depfile_entries(text):
    """Split depfile prerequisites honoring continuations."""
    entries = []
    word = []
    index = 0
    end = len(text)
    while index < end:
        char = text[index]
        if char == "\\" and index + 1 < end:
            nxt = text[index + 1]
            if nxt == "\n":
                index += 2
                continue
            if nxt == "\r":
                index += 2
                if index < end and text[index] == "\n":
                    index += 1
                continue
            word.append(nxt)
            index += 2
            continue
        if char in " \t\n\r\f\v":
            if word:
                entries.append("".join(word))
                word = []
            index += 1
            continue
        word.append(char)
        index += 1
    if word:
        entries.append("".join(word))
    return entries


def _read_record(path):
    """Load one wrapper record or refuse it as malformed."""
    try:
        text = Path(path).read_text()
    except OSError as failure:
        raise BuildError("record unreadable: %s" % (path,)) \
            from failure
    try:
        record = json.loads(text)
    except ValueError as failure:
        raise BuildError("record malformed: %s" % (path,)) \
            from failure
    if not isinstance(record, dict):
        raise BuildError("record malformed: %s" % (path,))
    for key in ("argv", "status", "compiler", "depfile",
                "output"):
        if key not in record:
            raise BuildError("record malformed: %s" % (path,))
    if not isinstance(record["argv"], list):
        raise BuildError("record malformed: %s" % (path,))
    if not isinstance(record["status"], int):
        raise BuildError("record malformed: %s" % (path,))
    compiler = record["compiler"]
    if (not isinstance(compiler, dict)
            or "path" not in compiler
            or "version" not in compiler):
        raise BuildError("record malformed: %s" % (path,))
    if not isinstance(record["depfile"], str):
        raise BuildError("record malformed: %s" % (path,))
    if not isinstance(record["output"], str):
        raise BuildError("record malformed: %s" % (path,))
    return record


def _output_flags(argv):
    """Collect every separate -o value or refuse a dangling one."""
    found = []
    for index, part in enumerate(argv):
        if part != "-o":
            continue
        if index + 1 >= len(argv):
            raise BuildError("record has dangling -o")
        found.append(argv[index + 1])
    return found


def _identify(path):
    """Hash one file or refuse it with a typed error."""
    try:
        return file_identity(path)
    except OSError as failure:
        raise BuildError("input unreadable: %s" % (path,)) \
            from failure


def fresh_make_receipt(app, repo_root, output_dir, runner, *,
                       make="make", evidence=None,
                       external_prefixes=None):
    """Build through Make and measure a fresh-build receipt.

    Refuses unknown apps and non-fresh output before
    running, inventories and hashes the closure, runs the
    owned Make shape through runner, then binds the app
    wrapper record, re-verifies the inventory, guards the
    depfile inputs, and hashes the produced binary.
    Caller-relative repo_root/output_dir spellings join
    the caller cwd before freshness, runner cwd, and
    argv; absolute inputs keep their spelling and `..`
    segments stay uncollapsed for physical resolution.
    """
    if app not in APPS:
        raise BuildError("unknown app: %r" % (app,))
    caller = Path(os.getcwd())
    root = caller / repo_root
    output = caller / output_dir
    if output.exists() and (not output.is_dir()
                            or any(output.iterdir())):
        raise BuildError("output directory not fresh: %s"
                         % (output,))
    prefixes = (DEFAULT_EXTERNAL_PREFIXES
                if external_prefixes is None
                else tuple(external_prefixes))
    before = closure_inputs(root, app)
    pre = {}
    for path in before:
        pre[str(path)] = _identify(path)["sha256"]
    output.mkdir(parents=True, exist_ok=True)
    argv = [make, "-C", str(root), "build-borland-samples",
            "BLDDIR=" + str(output),
            "CC=" + str(Path(__file__).resolve().parent
                        / "cc_wrapper.py")]
    status, stdout, stderr = runner(argv, str(root))
    if status != 0:
        raise BuildError(
            "make failed with status %d: %s %s"
            % (status,
               stdout.decode("utf-8", errors="replace"),
               stderr.decode("utf-8", errors="replace")))
    records_dir = output / "cc-records"
    records = []
    for name in APPS:
        record_file = records_dir / (name + ".json")
        if record_file.is_file():
            records.append(_read_record(record_file))
    source = app_source(app)
    app_record = None
    for record in records:
        if source in record["argv"]:
            app_record = record
            break
    if app_record is None:
        raise BuildError("no record names %s" % (source,))
    if app_record["status"] != 0:
        raise BuildError("app record status %r"
                         % (app_record["status"],))
    expected = os.path.realpath(str(output / app))
    outs = _output_flags(app_record["argv"])
    if len(outs) != 1:
        raise BuildError("app record must carry exactly one -o")
    if (not isinstance(outs[0], str)
            or os.path.realpath(outs[0]) != expected):
        raise BuildError("record -o does not name %s"
                         % (output / app,))
    if os.path.realpath(app_record["output"]) != expected:
        raise BuildError("record output does not name %s"
                         % (output / app,))
    after = closure_inputs(root, app)
    post = {}
    for path in after:
        post[str(path)] = _identify(path)
    if sorted(post) != sorted(pre):
        raise BuildError("closure membership changed")
    for path, digest in pre.items():
        if post[path]["sha256"] != digest:
            raise BuildError("input changed during build: %s"
                             % (path,))
    depfile_text = app_record["depfile"]
    try:
        raw = Path(depfile_text).read_bytes()
    except OSError as failure:
        raise BuildError("depfile absent: %s" % (depfile_text,)) \
            from failure
    try:
        text = raw.decode("utf-8")
    except UnicodeDecodeError as failure:
        raise BuildError("depfile undecodable: %s"
                         % (depfile_text,)) from failure
    target_text, colon, prereq_text = text.partition(":")
    if not colon or not target_text.strip():
        raise BuildError("depfile malformed: %s"
                         % (depfile_text,))
    if os.path.realpath(target_text.strip()) != expected:
        raise BuildError("depfile target does not name %s"
                         % (output / app,))
    entries = _depfile_entries(prereq_text)
    root_real = os.path.realpath(str(root))
    output_real = os.path.realpath(str(output))
    dep_real = os.path.realpath(str(dependency_root()))
    closure_real = {os.path.realpath(key) for key in post}
    externals = set()
    for entry in entries:
        if os.path.isabs(entry):
            resolved = os.path.realpath(entry)
        else:
            resolved = os.path.realpath(
                os.path.join(str(root), entry))
        if (resolved == output_real
                or resolved.startswith(output_real + os.sep)):
            # Generated outputs of this receipt (the amalgamated release
            # headers live under the build dir), not source inputs.
            continue
        if (resolved == root_real
                or resolved.startswith(root_real + os.sep)):
            if resolved not in closure_real:
                raise BuildError("newly-required input: %s"
                                 % (entry,))
            continue
        if (resolved == dep_real
                or resolved.startswith(dep_real + os.sep)):
            # The pinned dependency is read-only and inventoried by the
            # closure above; undeclared dependency files are externals.
            externals.add(entry)
            continue
        if any(resolved.startswith(prefix)
               for prefix in prefixes):
            externals.add(entry)
            continue
        raise BuildError("unclassified input: %s" % (entry,))
    try:
        binary = file_identity(output / app)
    except OSError as failure:
        raise BuildError("binary missing: %s" % (output / app,)) \
            from failure
    return {
        "app": app,
        "make_argv": argv,
        "make_status": status,
        "cc_records": records,
        "compiler": app_record["compiler"],
        "sources": [post[key] for key in sorted(post)],
        "binary": binary,
        "depfiles": {depfile_text: entries},
        "external_inputs": sorted(externals),
        "evidence": evidence,
    }
