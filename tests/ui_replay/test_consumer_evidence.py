#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Fresh-entry evidence forwarding (lane A, A11 slice 3).

The fresh entry accepts opaque caller evidence and
forwards it exactly into the measured receipt, defaults
to None when omitted with completion unaffected, and
refuses a malformed scenario before the Make callback
runs. Caller evidence is unvalidated metadata, not
complete provenance. Self-contained verdict stubs;
held old fresh stubs stay untouched.
"""
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

import consumer_v1
from consumer_v1 import consume_fresh_window_controls
from scenario_v1 import ScenarioError
from test_build_receipt import FakeMake, plant_root
from test_scenario_v1 import encode, golden_document

ALPHA = b"alpha\r\n"

EVIDENCE = {"head": "deadbeef", "dirty": " M tests/x"}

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


def _consume(parent, root, runner, session, driver,
             calls, screens, **kwargs):
    return consume_fresh_window_controls(
        encode(golden_document()), repo_root=str(root),
        run_parent=parent, library="stub",
        bundle_dir=str(Path(parent) / "bundles"),
        make_runner=runner,
        spawn=_make_spawn(session, calls),
        screen_factory=_make_screens(screens),
        driver=driver, **kwargs)


def _trivial_driver(replay, check, bundle_dir, tag):
    replay.accepted_step = 8


def _recording_receipt(captured):
    real = consumer_v1.fresh_make_receipt

    def recording(app, repo_root, output, make_runner,
                  **kwargs):
        captured["evidence"] = kwargs.get("evidence")
        receipt = real(app, repo_root, output, make_runner,
                       **kwargs)
        captured["receipt_evidence"] = receipt["evidence"]
        return receipt

    return recording


class FreshEvidenceForwarding(unittest.TestCase):
    def _assert_completed(self, parent, result, session,
                          screens, runner, calls):
        self.assertEqual(result["files"],
                         {"controls.c": ALPHA})
        self.assertEqual(result["accepted_step"], 8)
        self.assertTrue(result["reaped"])
        self.assertTrue(result["completed"])
        self.assertEqual(result["exit_status"], 0)
        self.assertEqual(result["cleanup"], CLEAN_CLEANUP)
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

    def test_supplied_evidence_forwarded_exactly(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-consume-evidence-") as parent:
            root = Path(parent) / "root"
            plant_root(root)
            runner = FakeMake("borland_editor")
            session = _VerdictSession(0, CLEAN_CLEANUP,
                                      CLEAN_CLOSE)
            calls = []
            screens = []
            captured = {}
            with mock.patch.object(
                    consumer_v1, "fresh_make_receipt",
                    _recording_receipt(captured)):
                result = _consume(
                    parent, root, runner, session,
                    _trivial_driver, calls, screens,
                    evidence=dict(EVIDENCE))
            self.assertEqual(captured["evidence"], EVIDENCE)
            self.assertEqual(captured["receipt_evidence"],
                             EVIDENCE)
            self._assert_completed(parent, result, session,
                                   screens, runner, calls)

    def test_omitted_evidence_defaults_to_none(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-consume-evidence-") as parent:
            root = Path(parent) / "root"
            plant_root(root)
            runner = FakeMake("borland_editor")
            session = _VerdictSession(0, CLEAN_CLEANUP,
                                      CLEAN_CLOSE)
            calls = []
            screens = []
            captured = {}
            with mock.patch.object(
                    consumer_v1, "fresh_make_receipt",
                    _recording_receipt(captured)):
                result = _consume(parent, root, runner,
                                  session, _trivial_driver,
                                  calls, screens)
            self.assertIsNone(captured["evidence"])
            self.assertIsNone(captured["receipt_evidence"])
            self._assert_completed(parent, result, session,
                                   screens, runner, calls)

    def test_malformed_scenario_refuses_before_callback(
            self):
        raw = b"not json{"
        with tempfile.TemporaryDirectory(
                prefix="timui-consume-evidence-") as parent:
            runner = FakeMake("borland_editor")
            with self.assertRaises(ScenarioError) as caught:
                consume_fresh_window_controls(
                    raw, repo_root=str(Path(parent)
                                       / "root"),
                    run_parent=parent, library="stub",
                    bundle_dir=str(Path(parent) / "bundles"),
                    make_runner=runner,
                    evidence=dict(EVIDENCE))
            self.assertEqual(caught.exception.raw, raw)
            self.assertEqual(runner.calls, [])
            self.assertFalse(
                (Path(parent) / "fresh-build").exists())
            self.assertFalse(
                (Path(parent) / "bundles").exists())


if __name__ == "__main__":
    unittest.main()
