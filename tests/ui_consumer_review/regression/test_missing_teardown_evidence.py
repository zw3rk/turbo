#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Explicit teardown evidence versus absent evidence (A11 review).

The source finding and frozen review hash are recorded in
docs/handoff/2026-10-04-turbo-testing-consumer-review.md.
New tests only: qualified old tests and verdict stubs stay unchanged.
"""
import sys
import tempfile
import unittest
from pathlib import Path

REPLAY = Path(__file__).resolve().parents[2] / "ui_replay"
sys.path.insert(0, str(REPLAY))
sys.path.insert(0, str(REPLAY / "regression"))

from consumer_v1 import consume_fresh_window_controls
from test_build_receipt import BINARY_BYTES, FakeMake, plant_root
from test_scenario_v1 import encode, golden_document
import test_consumer_replay as replay_cases

ALPHA = b"alpha\r\n"


class TeardownEvidence(unittest.TestCase):
    def _consume(self, parent, cleanup):
        root = Path(parent) / "root"
        plant_root(root)
        runner = FakeMake("borland_editor")
        session = replay_cases._ProbeSession(
            0, cleanup, replay_cases.CLEAN_CLOSE)
        screens = []
        calls = []
        result = consume_fresh_window_controls(
            encode(golden_document()), repo_root=root,
            run_parent=parent, library="stub",
            bundle_dir=Path(parent) / "bundles",
            make_runner=runner,
            spawn=replay_cases._make_spawn(session, calls),
            screen_factory=replay_cases._make_screens(screens),
            driver=replay_cases._trivial_driver)
        self.assertEqual(len(runner.calls), 1)
        self.assertEqual(len(calls), 1)
        self.assertTrue(session.closed)
        self.assertEqual(session.close_calls, 1)
        self.assertEqual(len(screens), 1)
        self.assertTrue(screens[0].closed)
        self.assertEqual(screens[0].close_calls, 1)
        self.assertEqual(result["files"], {"controls.c": ALPHA})
        self.assertEqual(result["accepted_step"], 8)
        self.assertEqual(result["exit_status"], 0)
        self.assertIs(result["reaped"], True)
        self.assertEqual(result["cleanup"], cleanup)
        self.assertEqual(result["close"], replay_cases.CLEAN_CLOSE)
        self.assertEqual(
            (Path(parent) / "fresh-build" / "borland_editor")
            .read_bytes(), BINARY_BYTES)
        self.assertFalse((Path(parent) / "bundles").exists())
        return result

    def test_explicit_none_completes_and_prunes(self):
        cleanup = dict(replay_cases.CLEAN_CLEANUP)
        self.assertIn("teardown_error", cleanup)
        self.assertIsNone(cleanup["teardown_error"])
        with tempfile.TemporaryDirectory(
                prefix="timui-teardown-evidence-") as parent:
            result = self._consume(parent, cleanup)
            self.assertIs(result["completed"], True)
            self.assertEqual(
                sorted(path.name for path in Path(parent).iterdir()),
                ["fresh-build", "root", "root-dep"])

    def test_missing_key_blocks_completion_and_retains(self):
        cleanup = dict(replay_cases.CLEAN_CLEANUP)
        del cleanup["teardown_error"]
        self.assertNotIn("teardown_error", cleanup)
        with tempfile.TemporaryDirectory(
                prefix="timui-teardown-evidence-") as parent:
            result = self._consume(parent, cleanup)
            self.assertIs(result["completed"], False)
            runs = [path for path in Path(parent).iterdir()
                    if path.name not in ("root", "root-dep",
                                         "fresh-build")]
            self.assertEqual(len(runs), 1)
            self.assertTrue(runs[0].name.startswith("run-"))
            self.assertEqual(
                sorted(path.name for path in runs[0].iterdir()),
                ["controls.c"])
            self.assertEqual(
                (runs[0] / "controls.c").read_bytes(), ALPHA)


if __name__ == "__main__":
    unittest.main()
