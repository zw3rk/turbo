#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Default replay interface and ownership (lane A, A11 slice 3).

Independent review: consumer_v1's default replay exposes
only close, while the shared run_window_controls driver
requires the full live interface (waits, screen, drag,
click, write, live_help, pump, lines, is_alive) plus the
failure-bundle hook. The missing bundle hook also masks
the first AttributeError behind a second one.

Default resolution has the same shape: a clean-process
import of consumer_v1 must resolve the default Screen
without test_window_replay first importing the sibling
ui_vterm path, and default spawn/env/driver resolution
must not strand a constructed Screen or a spawned
session when it fails.

Paired contract: the replay handed to the driver exposes
every method run_window_controls touches; a default-driver
failure raises the predicate (ReadinessError, never
AttributeError) with a bundle on disk; injected default
failures preserve the original error, close exactly once,
and retain the fixture. A scripted positive drives the
unmodified default driver to step 8 with exact inputs,
sentinel context restoration, and close-once evidence.
A default failure with no global context must still
raise its original error with a valid bundle under this
consumer's exact binary identity, and a replay
construction fault must close the owned pair once.
No live apps; old tests and stubs stay untouched.
"""
import hashlib
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

HERE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE))

import consumer_v1
from consumer_v1 import consume_window_controls
from encoding import (encode_key, encode_mouse_move,
                      encode_mouse_press,
                      encode_mouse_release, encode_text)
from readiness import ReadinessError
from targets import resolve_window
import test_window_replay as twr
from test_scenario_v1 import encode, golden_document

ALPHA = b"alpha\r\n"

REQUIRED_METHODS = (
    "wait_count", "wait_text", "wait_anchored", "screen",
    "drag", "live_help", "click", "write", "pump",
    "lines", "is_alive", "write_failure_bundle", "close",
)
REQUIRED_ATTRS = ("path", "session", "accepted_step",
                  "current")

CLEAN_CLEANUP = {"signal": None, "reaped": True,
                 "group_alive": False,
                 "within_budget": True, "elapsed_s": 0.01,
                 "descendant_coverage": "initial-group-only",
                 "teardown_error": None}
CLEAN_CLOSE = {"within_budget": True, "budget_s": 5.0,
               "elapsed_s": 0.01}


class _ProbeSession:
    """Stub session with counted close and full verdicts."""

    def __init__(self, poll_result, cleanup, close):
        self._poll = poll_result
        self._cleanup = dict(cleanup)
        self._close = dict(close)
        self.closed = False
        self.close_calls = 0

    def write(self, payload):
        pass

    def pump(self, timeout=0.0):
        return None

    def records(self):
        return {"records": []}

    def poll(self):
        return self._poll

    def close(self):
        self.close_calls += 1
        self.closed = True
        return {"cleanup": dict(self._cleanup),
                "close": dict(self._close)}


class _FailingCloseSession(_ProbeSession):
    """Stub session whose close raises its sentinel."""

    def close(self):
        self.close_calls += 1
        raise RuntimeError("close-boom")


class _ProbeScreen:
    """Stub screen with counted close."""

    def __init__(self, library, rows, cols, cap):
        self.args = (library, rows, cols, cap)
        self.paint = []
        self.closed = False
        self.close_calls = 0

    def lines(self):
        return list(self.paint)

    def feed(self, chunk):
        pass

    def close(self):
        self.close_calls += 1
        self.closed = True


def _make_spawn(session, calls):
    def spawn(argv, cols=0, rows=0, env=None, budgets=None):
        calls.append({"argv": [str(part) for part in argv],
                      "cols": cols, "rows": rows})
        return session
    return spawn


def _make_screens(screens):
    def factory(library, rows, cols, cap):
        screen = _ProbeScreen(library, rows, cols, cap)
        screens.append(screen)
        return screen
    return factory


def _plant_build(parent):
    build = Path(parent) / "build"
    build.mkdir()
    path = build / "borland_editor"
    path.write_bytes(b"binary")
    digest = hashlib.sha256(b"binary").hexdigest()
    receipt = {"app": "borland_editor",
               "binary": {"sha256": digest}}
    return build, receipt


def _consume(parent, build, receipt, session, screens,
             calls, driver, spawn=None, screen_factory=None):
    if spawn is None:
        spawn = _make_spawn(session, calls)
    if screen_factory is None:
        screen_factory = _make_screens(screens)
    return consume_window_controls(
        encode(golden_document()), receipt,
        run_parent=parent, build_dir=str(build),
        library="stub",
        bundle_dir=str(Path(parent) / "bundles"),
        spawn=spawn, screen_factory=screen_factory,
        driver=driver)


def _trivial_driver(replay, check, bundle_dir, tag):
    replay.accepted_step = 8


def _run_dirs(parent):
    return [entry for entry in Path(parent).iterdir()
            if entry.name not in ("build", "bundles")]


def _resolve_in_clean_process(name):
    """Resolve one consumer default in a clean process.

    Only the ui_replay directory is importable;
    test_window_replay is never imported first.
    """
    probe = ("import sys; sys.path.insert(0, %r); "
             "import consumer_v1; "
             "consumer_v1.%s(); "
             "print('resolved')" % (str(HERE), name))
    return subprocess.run(
        [sys.executable, "-c", probe],
        capture_output=True, text=True, timeout=60,
        cwd=str(HERE))


class CleanProcessDefaults(unittest.TestCase):
    def test_clean_import_resolves_default_spawn(self):
        proc = _resolve_in_clean_process("_default_spawn")
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertEqual(proc.stdout.strip(), "resolved")

    def test_clean_import_resolves_default_driver(self):
        proc = _resolve_in_clean_process("_default_driver")
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertEqual(proc.stdout.strip(), "resolved")

    def test_clean_import_resolves_default_screen(self):
        proc = _resolve_in_clean_process(
            "_default_screen_factory")
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertEqual(proc.stdout.strip(), "resolved")


class DefaultReplayInterface(unittest.TestCase):
    def test_driver_replay_exposes_window_controls(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-replay-iface-") as parent:
            build, receipt = _plant_build(parent)
            session = _ProbeSession(0, CLEAN_CLEANUP,
                                    CLEAN_CLOSE)
            screens = []
            calls = []
            seen = {}

            def capturing(replay, check, bundle_dir, tag):
                seen["replay"] = replay
                seen["check"] = check
                seen["bundle_dir"] = bundle_dir
                seen["tag"] = tag
                seen["fixture"] = replay.path.read_bytes()
                replay.accepted_step = 8

            result = _consume(parent, build, receipt,
                              session, screens, calls,
                              capturing)
            replay = seen["replay"]
            for name in REQUIRED_METHODS:
                self.assertTrue(
                    callable(getattr(replay, name, None)),
                    "default replay lacks %s" % name)
            for name in REQUIRED_ATTRS:
                self.assertTrue(
                    hasattr(replay, name),
                    "default replay lacks %s" % name)
            self.assertIs(replay.session, session)
            self.assertEqual(replay.path.name, "controls.c")
            self.assertEqual(seen["fixture"], ALPHA)
            self.assertEqual(result["accepted_step"], 8)
            self.assertTrue(
                callable(seen["check"].equal))
            self.assertTrue(
                callable(seen["check"].contains))
            self.assertEqual(
                seen["bundle_dir"],
                str(Path(parent) / "bundles"))
            self.assertTrue(isinstance(seen["tag"], str)
                            and seen["tag"])

    def test_default_driver_failure_writes_bundle(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-replay-iface-") as parent:
            build, receipt = _plant_build(parent)
            session = _ProbeSession(0, CLEAN_CLEANUP,
                                    CLEAN_CLOSE)
            screens = []
            calls = []
            saved = twr.ARGS
            twr.ARGS = SimpleNamespace(
                build=str(build), library="stub",
                bundle_dir=str(Path(parent) / "bundles"))
            try:
                with self.assertRaisesRegex(
                        ReadinessError, "child died"):
                    _consume(parent, build, receipt,
                             session, screens, calls, None)
            finally:
                twr.ARGS = saved
            self.assertTrue(session.closed)
            self.assertTrue(screens[0].closed)
            tags = list((Path(parent) / "bundles").iterdir())
            self.assertEqual(len(tags), 1)
            manifest = tags[0] / "bundle" / "manifest.json"
            self.assertTrue(manifest.is_file())
            run_dirs = _run_dirs(parent)
            self.assertEqual(len(run_dirs), 1)
            self.assertEqual(
                (run_dirs[0] / "controls.c").read_bytes(),
                ALPHA)


class DefaultReplayOwnership(unittest.TestCase):
    def test_spawn_failure_closes_screen_and_retains(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-replay-own-") as parent:
            build, receipt = _plant_build(parent)
            screens = []
            calls = []

            def spawn(*args, **kwargs):
                raise RuntimeError("spawn-boom")

            with self.assertRaisesRegex(RuntimeError,
                                        "spawn-boom"):
                _consume(parent, build, receipt, None,
                         screens, calls, _trivial_driver,
                         spawn=spawn)
            self.assertEqual(len(screens), 1)
            self.assertTrue(screens[0].closed)
            self.assertEqual(screens[0].close_calls, 1)
            run_dirs = _run_dirs(parent)
            self.assertEqual(len(run_dirs), 1)
            self.assertEqual(
                (run_dirs[0] / "controls.c").read_bytes(),
                ALPHA)

    def test_screen_failure_spawns_nothing(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-replay-own-") as parent:
            build, receipt = _plant_build(parent)
            session = _ProbeSession(0, CLEAN_CLEANUP,
                                    CLEAN_CLOSE)
            calls = []

            def screen_factory(*args):
                raise RuntimeError("screen-boom")

            with self.assertRaisesRegex(RuntimeError,
                                        "screen-boom"):
                _consume(parent, build, receipt, session,
                         [], calls, _trivial_driver,
                         screen_factory=screen_factory)
            self.assertEqual(calls, [])

    def test_session_close_failure_still_closes_screen(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-replay-own-") as parent:
            build, receipt = _plant_build(parent)
            session = _FailingCloseSession(
                0, CLEAN_CLEANUP, CLEAN_CLOSE)
            screens = []
            calls = []
            with self.assertRaisesRegex(RuntimeError,
                                        "close-boom"):
                _consume(parent, build, receipt, session,
                         screens, calls, _trivial_driver)
            self.assertEqual(session.close_calls, 1)
            self.assertEqual(len(screens), 1)
            self.assertTrue(screens[0].closed)
            self.assertEqual(screens[0].close_calls, 1)


class DefaultResolutionOwnership(unittest.TestCase):
    def _assert_retained(self, parent):
        run_dirs = _run_dirs(parent)
        self.assertEqual(len(run_dirs), 1)
        self.assertEqual(
            (run_dirs[0] / "controls.c").read_bytes(),
            ALPHA)

    def test_spawn_resolution_failure_closes_screen(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-replay-resolve-") as parent:
            build, receipt = _plant_build(parent)
            screens = []
            calls = []
            with mock.patch.object(
                    consumer_v1, "_default_spawn",
                    side_effect=RuntimeError(
                        "spawn-resolve-boom")):
                with self.assertRaisesRegex(
                        RuntimeError, "spawn-resolve-boom"):
                    consume_window_controls(
                        encode(golden_document()), receipt,
                        run_parent=parent,
                        build_dir=str(build), library="stub",
                        bundle_dir=str(Path(parent)
                                       / "bundles"),
                        spawn=None,
                        screen_factory=_make_screens(
                            screens),
                        driver=_trivial_driver)
            self.assertEqual(len(screens), 1)
            self.assertTrue(screens[0].closed)
            self.assertEqual(screens[0].close_calls, 1)
            self.assertEqual(calls, [])
            self._assert_retained(parent)

    def test_env_resolution_failure_closes_screen(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-replay-resolve-") as parent:
            build, receipt = _plant_build(parent)
            session = _ProbeSession(0, CLEAN_CLEANUP,
                                    CLEAN_CLOSE)
            screens = []
            calls = []
            with mock.patch.object(
                    consumer_v1, "_live_env_budgets",
                    side_effect=RuntimeError(
                        "env-resolve-boom")):
                with self.assertRaisesRegex(
                        RuntimeError, "env-resolve-boom"):
                    _consume(parent, build, receipt,
                             session, screens, calls,
                             _trivial_driver)
            self.assertEqual(len(screens), 1)
            self.assertTrue(screens[0].closed)
            self.assertEqual(screens[0].close_calls, 1)
            self.assertFalse(session.closed)
            self._assert_retained(parent)

    def test_driver_resolution_failure_closes_both(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-replay-resolve-") as parent:
            build, receipt = _plant_build(parent)
            session = _ProbeSession(0, CLEAN_CLEANUP,
                                    CLEAN_CLOSE)
            screens = []
            calls = []
            with mock.patch.object(
                    consumer_v1, "_default_driver",
                    side_effect=RuntimeError(
                        "driver-resolve-boom")):
                with self.assertRaisesRegex(
                        RuntimeError, "driver-resolve-boom"):
                    _consume(parent, build, receipt,
                             session, screens, calls, None)
            self.assertTrue(session.closed)
            self.assertEqual(session.close_calls, 1)
            self.assertEqual(len(screens), 1)
            self.assertTrue(screens[0].closed)
            self.assertEqual(screens[0].close_calls, 1)
            self._assert_retained(parent)


_BORDER = "  \u250c\u2500 controls.c [\u25cf] \u2500\u2510"


def _scripted_paint(writes):
    """Paint after exactly `writes` session inputs."""
    # Re-pinned for the single-view launch reconciliation, I07:
    # writes == 0 is the one-view launch, the two-view setup
    # write is 1, the front view closes at write 24, and the
    # modal anchor is the captured 72-cell top-row grammar (the
    # sample's run_supported "Help" modal never paints in this
    # lane stack, so the classic modal stays the live anchor).
    two_views = 1 <= writes < 24
    last_row = 12 if writes == 3 else 14
    lines = [""] * 81
    if two_views:
        lines[6] = _BORDER
    lines[last_row] = _BORDER
    lines[20] = "Zalpha" if writes >= 27 else "alpha"
    lines[30] = twr._modal_top(6) if writes in (21, 25) else ""
    if writes >= 27:
        lines[80] = "  INS  Modified"
    else:
        lines[80] = "  INS  Saved"
    return lines


class _ScriptedSession:
    """Session exiting on the 29th input with full verdicts."""

    # Re-pinned for the single-view launch reconciliation, I07
    # (the two-view setup write adds one input).
    FINAL_WRITES = 29

    def __init__(self, cleanup, close):
        self.written = []
        self._cleanup = dict(cleanup)
        self._close = dict(close)
        self.closed = False
        self.close_calls = 0

    def write(self, payload):
        self.written.append(bytes(payload))

    def pump(self, timeout=0.0):
        return None

    def records(self):
        return {"records": []}

    def poll(self):
        if len(self.written) >= self.FINAL_WRITES:
            return 0
        return None

    def close(self):
        self.close_calls += 1
        self.closed = True
        return {"cleanup": dict(self._cleanup),
                "close": dict(self._close)}


class _ScriptedScreen:
    """Screen painting the scripted phase per input count."""

    def __init__(self, holder, library, rows, cols, cap):
        self._holder = holder
        self.args = (library, rows, cols, cap)
        self.closed = False
        self.close_calls = 0

    def lines(self):
        session = self._holder.get("session")
        if session is None:
            count = 0
        else:
            count = len(session.written)
        return _scripted_paint(count)

    def feed(self, chunk):
        pass

    def close(self):
        self.close_calls += 1
        self.closed = True


def _make_scripted_spawn(session, holder, calls):
    def spawn(argv, cols=0, rows=0, env=None, budgets=None):
        calls.append({"argv": [str(part) for part in argv],
                      "cols": cols, "rows": rows})
        holder["session"] = session
        return session
    return spawn


def _make_scripted_screens(holder, screens):
    def factory(library, rows, cols, cap):
        screen = _ScriptedScreen(holder, library, rows,
                                 cols, cap)
        screens.append(screen)
        return screen
    return factory


def _expected_script_inputs():
    """Exact 28 post-setup inputs the default driver must emit.

    Re-pinned for the single-view launch reconciliation, I07:
    the two-view setup write precedes these and is prepended
    at the comparison, once the run's fixture path is known.
    """
    launch = resolve_window(
        _scripted_paint(0),
        {"title": "controls.c", "which": "last"})
    moved = resolve_window(
        _scripted_paint(3),
        {"title": "controls.c", "which": "last"})
    tx, ty = launch["title"]
    mx, my = moved["title"]
    cx, cy = launch["close"]
    f1 = encode_key("borland", "f1")
    esc = encode_key("borland", "esc")
    writes = [
        encode_mouse_press(tx, ty)
        + encode_mouse_move(tx, ty + 5)
        + encode_mouse_release(tx, ty + 5),
        encode_mouse_press(tx, ty)
        + encode_mouse_move(tx, ty - 2)
        + encode_mouse_release(tx, ty - 2),
        encode_mouse_press(mx, my)
        + encode_mouse_move(mx, my + 2)
        + encode_mouse_release(mx, my + 2),
    ]
    outside = (encode_mouse_press(tx, ty)
               + encode_mouse_move(tx, ty + 5)
               + encode_mouse_release(tx, 100))
    writes.extend([outside] * 16)
    writes.extend([f1, esc])
    writes.append(encode_mouse_press(cx, cy)
                  + encode_mouse_release(cx, cy + 2))
    writes.append(encode_mouse_press(cx, cy)
                  + encode_mouse_release(cx, cy))
    writes.extend([f1, esc])
    writes.append(encode_text("borland", b"Z"))
    zx, zy = twr.circles_in(_scripted_paint(27))[0]
    writes.append(encode_mouse_press(zx, zy)
                  + encode_mouse_release(zx, zy))
    ex, ey = twr.circles_in(_scripted_paint(28))[0]
    writes.append(encode_mouse_press(ex, ey)
                  + encode_mouse_release(ex, ey))
    return writes


class DefaultDriverPositive(unittest.TestCase):
    def test_scripted_default_driver_reaches_step_eight(self):
        expected = _expected_script_inputs()
        # Re-pinned for the single-view launch reconciliation,
        # I07: 28 post-setup inputs plus the setup write.
        self.assertEqual(len(expected), 28)
        launch = resolve_window(
            _scripted_paint(0),
            {"title": "controls.c", "which": "last"})
        self.assertEqual(launch["row"], 14)
        moved = resolve_window(
            _scripted_paint(3),
            {"title": "controls.c", "which": "last"})
        self.assertEqual(moved["row"], 12)
        for count, circles in ((0, 1), (1, 2), (22, 2),
                               (23, 2), (24, 1), (27, 1),
                               (28, 1)):
            self.assertEqual(
                len(twr.circles_in(
                    _scripted_paint(count))),
                circles)
        # Re-pinned for the single-view launch reconciliation,
        # I07: the modal anchor is the captured 72-cell grammar.
        self.assertTrue(
            twr.help_modal_visible(_scripted_paint(21)))
        self.assertFalse(
            twr.help_modal_visible(_scripted_paint(22)))
        self.assertIn("Zalpha",
                      "\n".join(_scripted_paint(27)))
        with tempfile.TemporaryDirectory(
                prefix="timui-replay-positive-") as parent:
            build, receipt = _plant_build(parent)
            session = _ScriptedSession(CLEAN_CLEANUP,
                                       CLEAN_CLOSE)
            holder = {}
            screens = []
            calls = []
            sentinel = object()
            saved_args = twr.ARGS
            twr.ARGS = sentinel
            try:
                result = consume_window_controls(
                    encode(golden_document()), receipt,
                    run_parent=parent, build_dir=str(build),
                    library="stub",
                    bundle_dir=str(Path(parent) / "bundles"),
                    spawn=_make_scripted_spawn(
                        session, holder, calls),
                    screen_factory=_make_scripted_screens(
                        holder, screens),
                    driver=None)
                after_args = twr.ARGS
            finally:
                twr.ARGS = saved_args
            self.assertIs(after_args, sentinel)
            # Re-pinned for the single-view launch reconciliation,
            # I07: the two-view setup write precedes the 28
            # scenario inputs, addressed to the run's fixture.
            setup = twr.two_view_setup_bytes(
                Path(calls[0]["argv"][1]))
            self.assertEqual(session.written,
                             [setup] + expected)
            self.assertEqual(result["files"],
                             {"controls.c": ALPHA})
            self.assertEqual(result["accepted_step"], 8)
            self.assertEqual(result["exit_status"], 0)
            self.assertTrue(result["reaped"])
            self.assertEqual(result["cleanup"],
                             CLEAN_CLEANUP)
            self.assertEqual(result["close"], CLEAN_CLOSE)
            self.assertTrue(session.closed)
            self.assertEqual(session.close_calls, 1)
            self.assertEqual(len(screens), 1)
            self.assertTrue(screens[0].closed)
            self.assertEqual(screens[0].close_calls, 1)
            self.assertEqual(
                screens[0].args,
                ("stub", 81, 299, consumer_v1.SCREEN_CAP))
            self.assertEqual(len(calls), 1)
            self.assertTrue(calls[0]["argv"][0].endswith(
                "borland_editor"))
            self.assertEqual(calls[0]["cols"], 299)
            self.assertEqual(calls[0]["rows"], 81)
            leftovers = [entry
                         for entry in Path(parent).iterdir()
                         if entry.name != "build"]
            self.assertEqual(leftovers, [])


class DefaultFailureOwnership(unittest.TestCase):
    def test_default_failure_bundles_without_context(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-replay-failctx-") as parent:
            build, receipt = _plant_build(parent)
            session = _ProbeSession(0, CLEAN_CLEANUP,
                                    CLEAN_CLOSE)
            screens = []
            calls = []
            digest = hashlib.sha256(b"binary").hexdigest()
            saved_args = twr.ARGS
            twr.ARGS = None
            try:
                with self.assertRaisesRegex(
                        ReadinessError, "child died"):
                    _consume(parent, build, receipt,
                             session, screens, calls, None)
                after_args = twr.ARGS
            finally:
                twr.ARGS = saved_args
            self.assertIsNone(after_args)
            self.assertTrue(session.closed)
            self.assertEqual(session.close_calls, 1)
            self.assertEqual(len(screens), 1)
            self.assertTrue(screens[0].closed)
            self.assertEqual(screens[0].close_calls, 1)
            tags = list((Path(parent) / "bundles").iterdir())
            self.assertEqual(len(tags), 1)
            manifest_path = (tags[0] / "bundle"
                             / "manifest.json")
            manifest = json.loads(manifest_path.read_text())
            self.assertEqual(manifest["stage"], "final")
            self.assertEqual(
                manifest["provenance"]["binary_sha256"],
                digest)
            self.assertEqual(
                manifest["stage2"]["child_state"], "exited")
            self.assertEqual(
                manifest["stage2"]["exit_status"], 0)
            run_dirs = _run_dirs(parent)
            self.assertEqual(len(run_dirs), 1)
            self.assertEqual(
                (run_dirs[0] / "controls.c").read_bytes(),
                ALPHA)

    def test_replay_construction_failure_closes_pair(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-replay-ctor-") as parent:
            build, receipt = _plant_build(parent)
            session = _ProbeSession(0, CLEAN_CLEANUP,
                                    CLEAN_CLOSE)
            screens = []
            calls = []

            def unlinking_spawn(argv, cols=0, rows=0,
                                env=None, budgets=None):
                calls.append([str(part) for part in argv])
                Path(argv[1]).unlink()
                return session

            with self.assertRaises(FileNotFoundError):
                _consume(parent, build, receipt, session,
                         screens, calls, _trivial_driver,
                         spawn=unlinking_spawn)
            self.assertEqual(len(calls), 1)
            self.assertTrue(session.closed)
            self.assertEqual(session.close_calls, 1)
            self.assertEqual(len(screens), 1)
            self.assertTrue(screens[0].closed)
            self.assertEqual(screens[0].close_calls, 1)
            run_dirs = _run_dirs(parent)
            self.assertEqual(len(run_dirs), 1)
            self.assertTrue(run_dirs[0].is_dir())


if __name__ == "__main__":
    unittest.main()
