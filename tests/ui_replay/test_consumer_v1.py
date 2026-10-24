#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Closed window-controls-v1 consumer (lane A, A11 slice 3).

Fast tests only, no live apps: prelaunch refusal order, prespawn
binary checks, prune policy with stub sessions, and resolve-before-
write pins against scripted paints. Live end-to-end replay lives in
test_consumer_live.py.
"""
import hashlib
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

from consumer_v1 import consume_window_controls
from build_receipt import BuildError
from encoding import encode_mouse_press
from scenario_v1 import ScenarioError
from targets import TargetError, resolve_window
import test_window_replay as twr
from test_scenario_v1 import encode, golden_document

ALPHA = b"alpha\r\n"


def receipt_for(app, sha256):
    return {"app": app, "binary": {"sha256": sha256}}


class _StubSession:
    def __init__(self, poll_result=None):
        self.written = []
        self._poll = poll_result
        self.closed = False

    def write(self, payload):
        self.written.append(bytes(payload))

    def pump(self, timeout=0.0):
        return None

    def records(self):
        return {"records": []}

    def poll(self):
        return self._poll

    def close(self):
        self.closed = True
        return {"cleanup": {"descendant_coverage": "stub"}}


class _StubScreen:
    def __init__(self, library, rows, cols, cap):
        self.paint = []
        self.closed = False

    def lines(self):
        return list(self.paint)

    def feed(self, chunk):
        pass

    def close(self):
        self.closed = True


def make_spawn(session, calls):
    def spawn(argv, cols=0, rows=0, env=None, budgets=None):
        calls.append({"argv": [str(part) for part in argv],
                      "cols": cols, "rows": rows})
        return session
    return spawn


def make_screen_factory(screens):
    def factory(library, rows, cols, cap):
        screen = _StubScreen(library, rows, cols, cap)
        screens.append(screen)
        return screen
    return factory


def plant_binary(directory, app, data):
    path = Path(directory) / app
    path.write_bytes(data)
    return hashlib.sha256(data).hexdigest()


class ConsumerPrelaunch(unittest.TestCase):
    def test_malformed_intent_refuses_before_side_effects(self):
        raw = b"not json{"
        with tempfile.TemporaryDirectory(
                prefix="timui-consume-") as parent:
            bundle_dir = Path(parent) / "bundles"

            def spawn(*args, **kwargs):
                raise AssertionError("must not spawn")

            def screen_factory(*args):
                raise AssertionError("must not screen")

            with self.assertRaises(ScenarioError) as caught:
                consume_window_controls(
                    raw, {}, run_parent=parent,
                    build_dir=str(Path(parent) / "build"),
                    library="stub", bundle_dir=str(bundle_dir),
                    spawn=spawn, screen_factory=screen_factory)
            self.assertEqual(caught.exception.raw, raw)
            self.assertEqual(list(Path(parent).iterdir()), [])
            self.assertFalse(bundle_dir.exists())

    def test_receipt_shape_refused_before_spawn(self):
        raw = encode(golden_document())
        for receipt in ({}, {"app": "borland_editor"},
                        {"binary": {"sha256": "0" * 64}}):
            with self.subTest(receipt=receipt), \
                    tempfile.TemporaryDirectory(
                        prefix="timui-consume-") as parent:
                build = Path(parent) / "build"
                build.mkdir()
                plant_binary(build, "borland_editor", b"binary")
                calls = []

                def spawn(*args, **kwargs):
                    calls.append(args)

                with self.assertRaises(BuildError):
                    consume_window_controls(
                        raw, receipt, run_parent=parent,
                        build_dir=str(build), library="stub",
                        bundle_dir=str(Path(parent) / "bundles"),
                        spawn=spawn,
                        screen_factory=make_screen_factory([]))
                self.assertEqual(calls, [])

    def test_changed_binary_refuses_before_spawn(self):
        raw = encode(golden_document())
        with tempfile.TemporaryDirectory(
                prefix="timui-consume-") as parent:
            build = Path(parent) / "build"
            build.mkdir()
            plant_binary(build, "borland_editor", b"actual")
            receipt = receipt_for(
                "borland_editor",
                hashlib.sha256(b"expected").hexdigest())
            calls = []
            with self.assertRaises(BuildError):
                consume_window_controls(
                    raw, receipt, run_parent=parent,
                    build_dir=str(build), library="stub",
                    bundle_dir=str(Path(parent) / "bundles"),
                    spawn=make_spawn(_StubSession(), calls),
                    screen_factory=make_screen_factory([]))
            self.assertEqual(calls, [])

    def test_missing_binary_refused_before_spawn(self):
        raw = encode(golden_document())
        with tempfile.TemporaryDirectory(
                prefix="timui-consume-") as parent:
            build = Path(parent) / "build"
            build.mkdir()
            receipt = receipt_for("borland_editor", "0" * 64)
            calls = []
            with self.assertRaises(BuildError):
                consume_window_controls(
                    raw, receipt, run_parent=parent,
                    build_dir=str(build), library="stub",
                    bundle_dir=str(Path(parent) / "bundles"),
                    spawn=make_spawn(_StubSession(), calls),
                    screen_factory=make_screen_factory([]))
            self.assertEqual(calls, [])

    def test_receipt_app_mismatch_refused(self):
        raw = encode(golden_document())
        with tempfile.TemporaryDirectory(
                prefix="timui-consume-") as parent:
            build = Path(parent) / "build"
            build.mkdir()
            digest = plant_binary(build, "borland_editor",
                                  b"binary")
            receipt = receipt_for("turbo_c", digest)
            calls = []
            with self.assertRaises(BuildError):
                consume_window_controls(
                    raw, receipt, run_parent=parent,
                    build_dir=str(build), library="stub",
                    bundle_dir=str(Path(parent) / "bundles"),
                    spawn=make_spawn(_StubSession(), calls),
                    screen_factory=make_screen_factory([]))
            self.assertEqual(calls, [])


def trivial_driver(replay, check, bundle_dir, tag):
    replay.accepted_step = 8


class ConsumerLifecycle(unittest.TestCase):
    def consume(self, parent, session, driver=trivial_driver):
        raw = encode(golden_document())
        build = Path(parent) / "build"
        build.mkdir()
        digest = plant_binary(build, "borland_editor", b"binary")
        screens = []
        calls = []
        result = consume_window_controls(
            raw, receipt_for("borland_editor", digest),
            run_parent=parent, build_dir=str(build),
            library="stub",
            bundle_dir=str(Path(parent) / "bundles"),
            spawn=make_spawn(session, calls),
            screen_factory=make_screen_factory(screens),
            driver=driver)
        return result, screens, calls

    def test_unreaped_child_preserves_fixture(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-consume-") as parent:
            session = _StubSession(poll_result=None)
            result, screens, calls = self.consume(parent,
                                                  session)
            self.assertEqual(result["files"],
                             {"controls.c": ALPHA})
            self.assertEqual(result["accepted_step"], 8)
            self.assertTrue(session.closed)
            self.assertTrue(screens[0].closed)
            entries = list(Path(parent).iterdir())
            run_dirs = [entry for entry in entries
                        if entry.name != "build"
                        and entry.name != "bundles"]
            self.assertEqual(len(run_dirs), 1)
            fixture = run_dirs[0] / "controls.c"
            self.assertEqual(fixture.read_bytes(), ALPHA)
            self.assertTrue(calls[0]["argv"][0].endswith(
                "borland_editor"))
            self.assertEqual(calls[0]["cols"], 299)
            self.assertEqual(calls[0]["rows"], 81)

    def test_reaped_success_prunes_run_dir(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-consume-") as parent:
            session = _StubSession(poll_result=0)
            result, _, _ = self.consume(parent, session)
            self.assertEqual(result["files"],
                             {"controls.c": ALPHA})
            leftovers = [entry for entry in Path(parent).iterdir()
                         if entry.name != "build"]
            self.assertEqual(leftovers, [])

    def test_driver_exception_propagates_with_fixture_retained(self):
        def failing(replay, check, bundle_dir, tag):
            raise RuntimeError("boom")

        with tempfile.TemporaryDirectory(
                prefix="timui-consume-") as parent:
            session = _StubSession(poll_result=0)
            with self.assertRaisesRegex(RuntimeError, "boom"):
                self.consume(parent, session, driver=failing)
            self.assertTrue(session.closed)
            run_dirs = [entry for entry in Path(parent).iterdir()
                        if entry.name != "build"
                        and entry.name != "bundles"]
            self.assertEqual(len(run_dirs), 1)
            self.assertEqual(
                (run_dirs[0] / "controls.c").read_bytes(),
                ALPHA)
            self.assertFalse((Path(parent) / "bundles").exists())


PAINT_ROW_10 = [""] * 10 + ["  \u250c\u2500 controls.c [\u25cf] \u2500\u2510"]
PAINT_ROW_14 = [""] * 14 + \
    ["      \u250c\u2500 controls.c [\u25cf] \u2500\u2510"]
PAINT_EMPTY = ["", "empty desktop"]
PAINT_AMBIGUOUS_CLOSE = ["  \u250c\u2500 controls.c [\u25cf] [\u25cf] \u2500\u2510"]


class ConsumerResolution(unittest.TestCase):
    def setUp(self):
        self._saved_args = twr.ARGS
        scratch = tempfile.TemporaryDirectory(
            prefix="timui-consume-resolve-")
        self.addCleanup(scratch.cleanup)
        self.directory = Path(scratch.name)
        twr.ARGS = SimpleNamespace(
            build=str(self.directory / "build"),
            library="stub",
            bundle_dir=str(self.directory / "bundles"))

    def tearDown(self):
        twr.ARGS = self._saved_args

    def make_replay(self, paint):
        path = self.directory / "controls.c"
        path.write_bytes(ALPHA)
        screen = _StubScreen("stub", 81, 299, 16 << 20)
        screen.paint = list(paint)
        session = _StubSession()
        replay = twr.Replay(
            "borland_editor", path,
            spawn=make_spawn(session, []),
            screen_factory=lambda *args: screen)
        return replay, screen

    def test_moved_target_uses_current_coordinates(self):
        replay, screen = self.make_replay(PAINT_ROW_10)
        try:
            replay.drag("controls.c", 5, 10, "first")
            first = bytes.fromhex(
                replay.writes[0]["bytes_hex"])
            self.assertTrue(first.startswith(
                encode_mouse_press(10, 10)))
            screen.paint = list(PAINT_ROW_14)
            replay.drag("controls.c", 5, 14, "second")
            second = bytes.fromhex(
                replay.writes[1]["bytes_hex"])
            self.assertTrue(second.startswith(
                encode_mouse_press(14, 14)))
            self.assertNotIn(encode_mouse_press(10, 10),
                             second)
        finally:
            replay.close()

    def test_missing_target_refuses_before_write(self):
        replay, _ = self.make_replay(PAINT_EMPTY)
        try:
            with self.assertRaises(TargetError):
                replay.drag("controls.c", 5, 10, "missing")
            self.assertEqual(replay.writes, [])
        finally:
            replay.close()

    def test_ambiguous_close_refuses_before_write(self):
        replay, _ = self.make_replay(PAINT_AMBIGUOUS_CLOSE)
        try:
            with self.assertRaises(TargetError):
                replay.drag("controls.c", 5, 0, "ambiguous")
            self.assertEqual(replay.writes, [])
        finally:
            replay.close()

    def test_closed_target_refuses_before_write(self):
        replay, screen = self.make_replay(PAINT_ROW_10)
        try:
            found = resolve_window(
                replay.screen(),
                {"title": "controls.c", "which": "last"})
            self.assertEqual(found["row"], 10)
            screen.paint = list(PAINT_EMPTY)
            with self.assertRaises(TargetError):
                replay.drag("controls.c", 5, 10, "closed")
            self.assertEqual(replay.writes, [])
        finally:
            replay.close()


if __name__ == "__main__":
    unittest.main()
