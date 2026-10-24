#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Live early-Quit negative (lane A, A11 slice 3).

One real borland_editor run through the unmodified
default driver: launch accepted, then the app quits via
two real close-box clicks right after step 0. Requires
the original mid-scenario error, a finalized bundle at
last accepted step 0, and close-once owned cleanup. The
injected quit writes keep canonical ops and verbatim
PTY bytes; their indices and label live only in a
test-owned sidecar beside the bundle. Runs only through
Make in the root shell.
"""
import argparse
import json
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

from build_receipt import fresh_make_receipt, run_command
import consumer_v1
from consumer_v1 import consume_window_controls
from targets import resolve_window
import test_window_replay as twr
from test_scenario_v1 import encode, golden_document

ARGS = None
ALPHA = b"alpha\r\n"
ROOT = Path(__file__).resolve().parents[2]
MAKE_TIMEOUT_S = 240
QUIT_LABEL = "early-quit-after-step-0"


def _measured_runner(argv, cwd):
    return run_command(argv, cwd, MAKE_TIMEOUT_S)


class _CountingSession:
    """Real session with counted, evidence-stashing close."""

    def __init__(self, inner, record):
        self._inner = inner
        self._record = record
        self.close_calls = 0

    def write(self, payload):
        return self._inner.write(payload)

    def pump(self, timeout=0.0):
        return self._inner.pump(timeout=timeout)

    def records(self):
        return self._inner.records()

    def poll(self):
        return self._inner.poll()

    def close(self):
        self.close_calls += 1
        evidence = self._inner.close()
        self._record["evidence"] = evidence
        return evidence


class _CountingScreen:
    """Real screen with counted close."""

    def __init__(self, inner):
        self._inner = inner
        self.close_calls = 0

    def lines(self):
        return self._inner.lines()

    def feed(self, chunk):
        return self._inner.feed(chunk)

    def close(self):
        self.close_calls += 1
        return self._inner.close()


class ConsumerQuitEarly(unittest.TestCase):
    def test_live_quit_after_launch_acceptance(self):
        injected = []
        quit_state = {"done": False, "injecting": False}
        record = {}
        made = {}

        class _QuitReplay(consumer_v1._ConsumerReplay):
            def drag(self, title, dy, expect_row, label,
                     outside=False, budget_s=10.0):
                if not quit_state["done"]:
                    quit_state["done"] = True
                    quit_state["injecting"] = True
                    try:
                        found = resolve_window(
                            self.screen(),
                            {"title": self.path.name,
                             "which": "last"})
                        x, y = found["close"]
                        self.click(
                            x, y, lambda lines: len(
                                twr.circles_in(lines)) == 1,
                            "quit first close")
                        found = resolve_window(
                            self.screen(),
                            {"title": self.path.name,
                             "which": "last"})
                        x, y = found["close"]
                        self.click(
                            x, y, lambda lines: not
                            self.is_alive(),
                            "quit last close",
                            require_alive=False)
                    finally:
                        quit_state["injecting"] = False
                return super().drag(
                    title, dy, expect_row, label,
                    outside=outside, budget_s=budget_s)

            def write(self, payload, ops=()):
                seq = self._write_seq
                super().write(payload, ops)
                if quit_state["injecting"]:
                    injected.append(seq)

        def factory(*args, **kwargs):
            replay = _QuitReplay(*args, **kwargs)
            made["replay"] = replay
            return replay

        def spawn(argv, cols=0, rows=0, env=None,
                  budgets=None):
            inner = consumer_v1._default_spawn()(
                argv, cols=cols, rows=rows, env=env,
                budgets=budgets)
            session = _CountingSession(inner, record)
            made["session"] = session
            return session

        def screen_factory(library, rows, cols, cap):
            inner = consumer_v1._default_screen_factory()(
                library, rows, cols, cap)
            screen = _CountingScreen(inner)
            made["screen"] = screen
            return screen

        with tempfile.TemporaryDirectory(
                prefix="timui-quit-early-") as parent:
            build_out = Path(parent) / "fresh-build"
            receipt = fresh_make_receipt(
                "borland_editor", ROOT, build_out,
                _measured_runner)
            saved_args = twr.ARGS
            twr.ARGS = None
            try:
                with mock.patch.object(
                        consumer_v1, "_ConsumerReplay",
                        factory):
                    with self.assertRaisesRegex(
                            AssertionError,
                            "child exited mid-scenario"):
                        consume_window_controls(
                            encode(golden_document()),
                            receipt, run_parent=parent,
                            build_dir=str(build_out),
                            library=ARGS.library,
                            bundle_dir=str(Path(parent)
                                           / "bundles"),
                            spawn=spawn,
                            screen_factory=screen_factory)
                after_args = twr.ARGS
            finally:
                twr.ARGS = saved_args
            self.assertIsNone(after_args)
            # Re-pinned for the single-view launch reconciliation, I07:
            # the two-view setup write now takes seq 0 before the quit.
            self.assertEqual(injected, [1, 2])
            tags = list((Path(parent) / "bundles").iterdir())
            self.assertEqual(len(tags), 1)
            sidecar = tags[0] / "injected-inputs.json"
            sidecar.write_text(json.dumps(
                {"injected_writes": [
                    {"seq": seq, "label": QUIT_LABEL}
                    for seq in injected]}, indent=2,
                sort_keys=True) + "\n")
            stored = json.loads(sidecar.read_text())
            # Re-pinned for the single-view launch reconciliation, I07
            # (the setup write shifts the injected seqs by one).
            self.assertEqual(
                stored,
                {"injected_writes": [
                    {"seq": 1, "label": QUIT_LABEL},
                    {"seq": 2, "label": QUIT_LABEL}]})
            bundle = tags[0] / "bundle"
            manifest = json.loads(
                (bundle / "manifest.json").read_text())
            self.assertEqual(manifest["stage"], "final")
            self.assertEqual(
                manifest["last_accepted_step"], 0)
            self.assertEqual(
                manifest["stage2"]["child_state"], "exited")
            self.assertEqual(
                manifest["stage2"]["exit_status"], 0)
            self.assertEqual(
                manifest["provenance"]["binary_sha256"],
                receipt["binary"]["sha256"])
            self.assertEqual(
                (bundle / "fixtures"
                 / "controls.c").read_bytes(), ALPHA)
            trace = json.loads(
                (bundle / "trace.json").read_text())
            # Re-pinned for the single-view launch reconciliation, I07
            # (setup write + the two injected quit clicks).
            self.assertEqual(len(trace["driver_chunks"]), 3)
            for entry in trace["actions"]:
                self.assertNotIn("injected", entry)
            evidence = record["evidence"]
            self.assertTrue(evidence["cleanup"]["reaped"])
            self.assertFalse(
                evidence["cleanup"]["group_alive"])
            self.assertTrue(
                evidence["cleanup"]["within_budget"])
            self.assertEqual(
                evidence["cleanup"]["descendant_coverage"],
                "initial-group-only")
            self.assertIsNone(
                evidence["cleanup"]["teardown_error"])
            self.assertTrue(
                evidence["close"]["within_budget"])
            self.assertEqual(
                made["session"].close_calls, 1)
            self.assertEqual(
                made["screen"].close_calls, 1)
            run_dirs = [entry
                        for entry in Path(parent).iterdir()
                        if entry.name not in ("fresh-build",
                                              "bundles")]
            self.assertEqual(len(run_dirs), 1)
            self.assertEqual(
                (run_dirs[0] / "controls.c").read_bytes(),
                ALPHA)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--library", required=True)
    ARGS, rest = parser.parse_known_args()
    unittest.main(argv=[__file__, *rest])
