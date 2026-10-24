#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Strict fresh-completion verdict guards (lane A, A11 slice 3).

Independent review: strict fresh completion ignores
descendant_coverage and teardown_error, and the live-group
and over-budget negatives only cover combined verdicts.
These independent guards require initial-group-only
coverage with no teardown error, plus isolated negatives
for a live initial group and an over-budget cleanup with
every other field valid. Self-contained verdict stubs;
old tests and stubs stay untouched.
"""
import sys
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE))

from consumer_v1 import consume_fresh_window_controls
from test_build_receipt import FakeMake, plant_root
from test_scenario_v1 import encode, golden_document

ALPHA = b"alpha\r\n"

CLEAN_CLEANUP = {"signal": None, "reaped": True,
                 "group_alive": False,
                 "within_budget": True, "elapsed_s": 0.01,
                 "descendant_coverage": "initial-group-only",
                 "teardown_error": None}
CLEAN_CLOSE = {"within_budget": True, "budget_s": 5.0,
               "elapsed_s": 0.01}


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


def _consume(parent, runner, session, driver, calls,
             screens):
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


class StrictCompletionVerdicts(unittest.TestCase):
    def _consume_with(self, parent, cleanup, close):
        runner = FakeMake("borland_editor")
        session = _VerdictSession(0, cleanup, close)
        calls = []
        screens = []
        result = _consume(parent, runner, session,
                          _trivial_driver, calls, screens)
        return result, session, screens

    def _assert_blocked_and_retained(self, parent, result,
                                     cleanup, close,
                                     session, screens):
        self.assertEqual(result["files"],
                         {"controls.c": ALPHA})
        self.assertEqual(result["accepted_step"], 8)
        self.assertTrue(result["reaped"])
        self.assertFalse(result["completed"])
        self.assertEqual(result["exit_status"], 0)
        self.assertEqual(result["cleanup"], cleanup)
        self.assertEqual(result["close"], close)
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

    def test_wrong_descendant_coverage_blocks_completion(
            self):
        cleanup = dict(CLEAN_CLEANUP,
                       descendant_coverage="untracked")
        with tempfile.TemporaryDirectory(
                prefix="timui-complete-strict-") as parent:
            result, session, screens = self._consume_with(
                parent, cleanup, CLEAN_CLOSE)
            self._assert_blocked_and_retained(
                parent, result, cleanup, CLEAN_CLOSE,
                session, screens)

    def test_teardown_error_blocks_completion(self):
        cleanup = dict(CLEAN_CLEANUP,
                       teardown_error="close timed out")
        with tempfile.TemporaryDirectory(
                prefix="timui-complete-strict-") as parent:
            result, session, screens = self._consume_with(
                parent, cleanup, CLEAN_CLOSE)
            self._assert_blocked_and_retained(
                parent, result, cleanup, CLEAN_CLOSE,
                session, screens)

    def test_live_group_alone_blocks_completion(self):
        cleanup = dict(CLEAN_CLEANUP, group_alive=True)
        with tempfile.TemporaryDirectory(
                prefix="timui-complete-strict-") as parent:
            result, session, screens = self._consume_with(
                parent, cleanup, CLEAN_CLOSE)
            self._assert_blocked_and_retained(
                parent, result, cleanup, CLEAN_CLOSE,
                session, screens)

    def test_cleanup_over_budget_alone_blocks_completion(
            self):
        cleanup = dict(CLEAN_CLEANUP, within_budget=False,
                       elapsed_s=9.0)
        with tempfile.TemporaryDirectory(
                prefix="timui-complete-strict-") as parent:
            result, session, screens = self._consume_with(
                parent, cleanup, CLEAN_CLOSE)
            self._assert_blocked_and_retained(
                parent, result, cleanup, CLEAN_CLOSE,
                session, screens)


if __name__ == "__main__":
    unittest.main()
