#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Fresh completion contract (lane A, A11 slice 3).

Test-only completion predicates for the fresh measured
entry, with new complete-verdict stubs mirroring the
real session close evidence shape. Covers simulated
successful completion plus independent negatives for
driver failure, nonzero exit, wrong final file map,
unreaped leader, live initial group, over-budget close,
and binary changed before launch. Does not duplicate
the lower/prelaunch/resolution tests in
test_consumer_v1.py or the binding/order/map tests in
test_consumer_fresh.py; old stubs and assertions there
stay exactly as pinned.
"""
import sys
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

from consumer_v1 import consume_fresh_window_controls
from build_receipt import BuildError
from test_build_receipt import FakeMake, plant_root
from test_scenario_v1 import encode, golden_document

ALPHA = b"alpha\r\n"

CLEAN_CLEANUP = {"signal": None, "reaped": True,
                 "group_alive": False, "within_budget": True,
                 "elapsed_s": 0.01,
                 "descendant_coverage": "initial-group-only",
                 "teardown_error": None}
CLEAN_CLOSE = {"within_budget": True, "budget_s": 5.0,
               "elapsed_s": 0.01}
LIVE_GROUP_CLEANUP = dict(
    CLEAN_CLEANUP, signal="SIGKILL", group_alive=True,
    within_budget=False, elapsed_s=5.0)
UNREAPED_CLEANUP = dict(
    CLEAN_CLEANUP, signal="SIGKILL", reaped=False,
    group_alive=True, within_budget=False, elapsed_s=5.0)
OVER_BUDGET_CLOSE = dict(
    CLEAN_CLOSE, within_budget=False, elapsed_s=9.0)


class _VerdictSession:
    """Stub session returning a complete close verdict."""

    def __init__(self, poll_result, cleanup, close):
        self._poll = poll_result
        self._cleanup = dict(cleanup)
        self._close = dict(close)
        self.closed = False

    def write(self, payload):
        pass

    def pump(self, timeout=0.0):
        return None

    def records(self):
        return {"records": []}

    def poll(self):
        return self._poll

    def close(self):
        self.closed = True
        return {"cleanup": dict(self._cleanup),
                "close": dict(self._close)}


class _VerdictScreen:
    def __init__(self, library, rows, cols, cap):
        self.closed = False

    def lines(self):
        return []

    def feed(self, chunk):
        pass

    def close(self):
        self.closed = True


def _make_spawn(session, calls):
    def spawn(argv, cols=0, rows=0, env=None, budgets=None):
        calls.append({"argv": [str(part) for part in argv]})
        return session
    return spawn


def _make_screens(screens):
    def factory(library, rows, cols, cap):
        screen = _VerdictScreen(library, rows, cols, cap)
        screens.append(screen)
        return screen
    return factory


def _consume(parent, runner, session, driver, calls, screens):
    root = Path(parent) / "root"
    plant_root(root)
    return consume_fresh_window_controls(
        encode(golden_document()), repo_root=str(root),
        run_parent=parent, library="stub",
        bundle_dir=str(Path(parent) / "bundles"),
        make_runner=runner,
        spawn=_make_spawn(session, calls),
        screen_factory=_make_screens(screens),
        driver=driver)


def _run_dirs(parent):
    return [entry for entry in Path(parent).iterdir()
            if entry.name not in ("root", "root-dep",
                                  "fresh-build", "bundles")]


def _trivial_driver(replay, check, bundle_dir, tag):
    replay.accepted_step = 8


class ConsumerCompletion(unittest.TestCase):
    def test_valid_completion_carries_complete_verdicts(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-consume-complete-") as parent:
            runner = FakeMake("borland_editor")
            session = _VerdictSession(0, CLEAN_CLEANUP,
                                      CLEAN_CLOSE)
            calls = []
            screens = []
            result = _consume(parent, runner, session,
                              _trivial_driver, calls,
                              screens)
            self.assertEqual(result["files"],
                             {"controls.c": ALPHA})
            self.assertEqual(result["accepted_step"], 8)
            self.assertTrue(result["reaped"])
            self.assertTrue(result["completed"])
            self.assertEqual(result["exit_status"], 0)
            self.assertEqual(result["cleanup"],
                             CLEAN_CLEANUP)
            self.assertEqual(result["close"], CLEAN_CLOSE)
            self.assertTrue(session.closed)
            self.assertTrue(screens[0].closed)
            self.assertEqual(len(runner.calls), 1)
            self.assertEqual(len(calls), 1)
            self.assertEqual(
                sorted(entry.name
                       for entry in Path(parent).iterdir()
                       if entry.name not in ("root", "root-dep")),
                ["fresh-build"])
            self.assertTrue(
                (Path(parent) / "fresh-build"
                 / "borland_editor").is_file())
            self.assertFalse(
                (Path(parent) / "bundles").exists())

    def test_driver_failure_propagates_and_retains(self):
        def failing(replay, check, bundle_dir, tag):
            raise RuntimeError("boom")

        with tempfile.TemporaryDirectory(
                prefix="timui-consume-complete-") as parent:
            runner = FakeMake("borland_editor")
            session = _VerdictSession(0, CLEAN_CLEANUP,
                                      CLEAN_CLOSE)
            calls = []
            screens = []
            with self.assertRaisesRegex(RuntimeError, "boom"):
                _consume(parent, runner, session, failing,
                         calls, screens)
            self.assertEqual(len(calls), 1)
            self.assertTrue(session.closed)
            self.assertTrue(screens[0].closed)
            run_dirs = _run_dirs(parent)
            self.assertEqual(len(run_dirs), 1)
            self.assertEqual(
                (run_dirs[0] / "controls.c").read_bytes(),
                ALPHA)
            self.assertTrue(
                (Path(parent) / "fresh-build"
                 / "borland_editor").is_file())
            self.assertFalse(
                (Path(parent) / "bundles").exists())

    def test_nonzero_exit_reaps_without_completing(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-consume-complete-") as parent:
            runner = FakeMake("borland_editor")
            session = _VerdictSession(3, CLEAN_CLEANUP,
                                      CLEAN_CLOSE)
            calls = []
            screens = []
            result = _consume(parent, runner, session,
                              _trivial_driver, calls,
                              screens)
            self.assertEqual(len(calls), 1)
            self.assertEqual(result["files"],
                             {"controls.c": ALPHA})
            self.assertEqual(result["accepted_step"], 8)
            self.assertTrue(result["reaped"])
            self.assertFalse(result["completed"])
            self.assertEqual(result["exit_status"], 3)
            self.assertEqual(result["cleanup"],
                             CLEAN_CLEANUP)
            self.assertEqual(result["close"], CLEAN_CLOSE)
            self.assertTrue(session.closed)
            self.assertTrue(screens[0].closed)
            run_dirs = _run_dirs(parent)
            self.assertEqual(len(run_dirs), 1)
            self.assertEqual(
                (run_dirs[0] / "controls.c").read_bytes(),
                ALPHA)
            self.assertTrue(
                (Path(parent) / "fresh-build"
                 / "borland_editor").is_file())
            self.assertFalse(
                (Path(parent) / "bundles").exists())

    def test_missing_final_file_refuses_and_retains(self):
        def deleting(replay, check, bundle_dir, tag):
            Path(replay.path).unlink()
            replay.accepted_step = 8

        with tempfile.TemporaryDirectory(
                prefix="timui-consume-complete-") as parent:
            runner = FakeMake("borland_editor")
            session = _VerdictSession(0, CLEAN_CLEANUP,
                                      CLEAN_CLOSE)
            calls = []
            screens = []
            with self.assertRaises(AssertionError):
                _consume(parent, runner, session, deleting,
                         calls, screens)
            self.assertEqual(len(calls), 1)
            self.assertTrue(session.closed)
            self.assertTrue(screens[0].closed)
            run_dirs = _run_dirs(parent)
            self.assertEqual(len(run_dirs), 1)
            self.assertFalse(
                (run_dirs[0] / "controls.c").exists())
            self.assertTrue(
                (Path(parent) / "fresh-build"
                 / "borland_editor").is_file())
            self.assertFalse(
                (Path(parent) / "bundles").exists())

    def test_unreaped_leader_reports_live_verdict(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-consume-complete-") as parent:
            runner = FakeMake("borland_editor")
            session = _VerdictSession(None, UNREAPED_CLEANUP,
                                      CLEAN_CLOSE)
            calls = []
            screens = []
            result = _consume(parent, runner, session,
                              _trivial_driver, calls,
                              screens)
            self.assertEqual(len(calls), 1)
            self.assertEqual(result["files"],
                             {"controls.c": ALPHA})
            self.assertEqual(result["accepted_step"], 8)
            self.assertFalse(result["reaped"])
            self.assertFalse(result["completed"])
            self.assertIsNone(result["exit_status"])
            self.assertEqual(result["cleanup"],
                             UNREAPED_CLEANUP)
            self.assertEqual(result["close"], CLEAN_CLOSE)
            self.assertTrue(session.closed)
            self.assertTrue(screens[0].closed)
            run_dirs = _run_dirs(parent)
            self.assertEqual(len(run_dirs), 1)
            self.assertEqual(
                (run_dirs[0] / "controls.c").read_bytes(),
                ALPHA)
            self.assertTrue(
                (Path(parent) / "fresh-build"
                 / "borland_editor").is_file())
            self.assertFalse(
                (Path(parent) / "bundles").exists())

    def test_live_initial_group_blocks_completion(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-consume-complete-") as parent:
            runner = FakeMake("borland_editor")
            session = _VerdictSession(0, LIVE_GROUP_CLEANUP,
                                      CLEAN_CLOSE)
            calls = []
            screens = []
            result = _consume(parent, runner, session,
                              _trivial_driver, calls,
                              screens)
            self.assertEqual(len(calls), 1)
            self.assertEqual(result["files"],
                             {"controls.c": ALPHA})
            self.assertEqual(result["accepted_step"], 8)
            self.assertTrue(result["reaped"])
            self.assertFalse(result["completed"])
            self.assertEqual(result["exit_status"], 0)
            self.assertEqual(result["cleanup"],
                             LIVE_GROUP_CLEANUP)
            self.assertEqual(result["close"], CLEAN_CLOSE)
            self.assertTrue(session.closed)
            self.assertTrue(screens[0].closed)
            run_dirs = _run_dirs(parent)
            self.assertEqual(len(run_dirs), 1)
            self.assertEqual(
                (run_dirs[0] / "controls.c").read_bytes(),
                ALPHA)
            self.assertTrue(
                (Path(parent) / "fresh-build"
                 / "borland_editor").is_file())
            self.assertFalse(
                (Path(parent) / "bundles").exists())

    def test_over_budget_close_blocks_completion(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-consume-complete-") as parent:
            runner = FakeMake("borland_editor")
            session = _VerdictSession(0, CLEAN_CLEANUP,
                                      OVER_BUDGET_CLOSE)
            calls = []
            screens = []
            result = _consume(parent, runner, session,
                              _trivial_driver, calls,
                              screens)
            self.assertEqual(len(calls), 1)
            self.assertEqual(result["files"],
                             {"controls.c": ALPHA})
            self.assertEqual(result["accepted_step"], 8)
            self.assertTrue(result["reaped"])
            self.assertFalse(result["completed"])
            self.assertEqual(result["exit_status"], 0)
            self.assertEqual(result["cleanup"],
                             CLEAN_CLEANUP)
            self.assertEqual(result["close"],
                             OVER_BUDGET_CLOSE)
            self.assertTrue(session.closed)
            self.assertTrue(screens[0].closed)
            run_dirs = _run_dirs(parent)
            self.assertEqual(len(run_dirs), 1)
            self.assertEqual(
                (run_dirs[0] / "controls.c").read_bytes(),
                ALPHA)
            self.assertTrue(
                (Path(parent) / "fresh-build"
                 / "borland_editor").is_file())
            self.assertFalse(
                (Path(parent) / "bundles").exists())

    def test_changed_binary_refuses_before_fresh_spawn(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-consume-complete-") as parent:
            root = Path(parent) / "root"
            plant_root(root)
            runner = FakeMake("borland_editor")
            session = _VerdictSession(0, CLEAN_CLEANUP,
                                      CLEAN_CLOSE)
            calls = []
            screens = []
            tampered = []

            def tampering_factory(library, rows, cols, cap):
                binary = Path(parent) / "fresh-build" \
                    / "borland_editor"
                binary.write_bytes(b"tampered-before-spawn")
                tampered.append(True)
                screen = _VerdictScreen(
                    library, rows, cols, cap)
                screens.append(screen)
                return screen

            with self.assertRaises(BuildError):
                consume_fresh_window_controls(
                    encode(golden_document()),
                    repo_root=str(root), run_parent=parent,
                    library="stub",
                    bundle_dir=str(Path(parent) / "bundles"),
                    make_runner=runner,
                    spawn=_make_spawn(session, calls),
                    screen_factory=tampering_factory,
                    driver=_trivial_driver)
            self.assertEqual(calls, [])
            self.assertEqual(tampered, [True])
            self.assertTrue(screens[0].closed)
            run_dirs = _run_dirs(parent)
            self.assertEqual(len(run_dirs), 1)
            self.assertEqual(
                (run_dirs[0] / "controls.c").read_bytes(),
                ALPHA)
            binary = Path(parent) / "fresh-build" \
                / "borland_editor"
            self.assertEqual(binary.read_bytes(),
                             b"tampered-before-spawn")
            self.assertFalse(
                (Path(parent) / "bundles").exists())


if __name__ == "__main__":
    unittest.main()
