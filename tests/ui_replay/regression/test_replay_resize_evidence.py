#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Replay.resize evidence guards (lane A, A09 U1).

Additive to the frozen chronology/dimension file.
The reconciled REVIEW A09 section distinguishes the
private seven-key resize receipt from application
geometry: `last_accepted` means the last completed
kernel/decoder synchronization only, and returned
dictionaries are MUTABLE isolated copies (mutation
is allowed but must never leak inward — this file
clarifies that receipt meaning). Neither a
successful ioctl nor a decoder resize advances app
geometry or the scenario's accepted step.
`geometry_evidence()` returns copied `resizes`
history plus separate `app` facts with
available=false and dimensions=null until U2's
fresh app witness; observed failure evidence after
resize retains the same typed distinction and raw
tail. The capture ledger may include divergence
reports; nothing here claims app adoption or a
frame fence. Seams are the qualified spawn and
screen_factory injections with NEW doubles carrying
a full explicit cleanup verdict; no held stub, old
fixture, Screen internal, sample, trace schema, or
parser feed is touched. All methods fail until the
source lands (root additional RED held).
"""
import json
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace

HERE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE))

import test_window_replay as twr
from pty_session import SessionError
from screen_bridge import ScreenError

FOOTER_LINES = ("", "F1 Help   F2 Save   Ln 1 Col 1",
                "geometry 299x81")

CLEANUP_VERDICT = {
    "signal": "SIGKILL",
    "reaped": True,
    "group_alive": False,
    "within_budget": True,
    "elapsed_s": 0.01,
    "descendant_coverage": "initial-group-only",
    "teardown_error": None,
}


class _EvidenceSession:
    """Canned reads, kernel resize, full close verdict."""

    def __init__(self, reads=(), fail_ioctl=False):
        self._records = []
        for index, chunk in enumerate(reads):
            self._records.append({
                "kind": "read", "seq": index,
                "bytes_hex": bytes(chunk).hex(),
                "stream": "stdout",
            })
        self._fail_ioctl = fail_ioctl
        self.cols = twr.COLUMNS
        self.rows = twr.ROWS
        self.resize_calls = []
        self.closed = False

    def _stdout_len(self):
        total = 0
        for entry in self._records:
            if entry.get("kind") != "read":
                continue
            if entry.get("stream", "stdout") != "stdout":
                continue
            total += len(bytes.fromhex(entry["bytes_hex"]))
        return total

    def write(self, payload):
        raise AssertionError("unexpected session write")

    def pump(self, timeout=0.0):
        return False

    def records(self):
        return {"records": [dict(entry)
                            for entry in self._records]}

    def snapshot(self):
        return {"cols": self.cols, "rows": self.rows,
                "budgets": {"max_records": 1 << 20}}

    def poll(self):
        return 0 if self.closed else None

    def close(self):
        self.closed = True
        return {"close": {"within_budget": True,
                          "budget_s": 5.0,
                          "elapsed_s": 0.01},
                "cleanup": dict(CLEANUP_VERDICT)}

    def resize(self, cols, rows):
        if self._fail_ioctl:
            raise SessionError(
                "resize ioctl failed: injected")
        self.resize_calls.append((cols, rows))
        self.cols, self.rows = cols, rows
        self._records.append({
            "kind": "resize", "seq": len(self._records),
            "cols": cols, "rows": rows,
            "output_offset": self._stdout_len(),
        })


class _FooterScreen:
    """Footer-looking decoder with resize failure."""

    def __init__(self, rows, columns, fail_resize=None):
        self.rows = rows
        self.columns = columns
        self._fail_resize = fail_resize
        self.fed = bytearray()
        self.closed = False

    @property
    def dimensions(self):
        return (self.rows, self.columns)

    def feed(self, chunk):
        self.fed += bytes(chunk)

    def resize(self, rows, columns):
        if self._fail_resize is not None:
            raise self._fail_resize
        self.rows, self.columns = rows, columns

    def lines(self):
        return FOOTER_LINES

    def close(self):
        self.closed = True


def _spawn_for(session):
    def spawn(argv, cols=None, rows=None, env=None,
              budgets=None):
        return session

    return spawn


def _factory_for(screen):
    def factory(library, rows, columns, budget):
        return screen

    return factory


class ReplayResizeEvidence(unittest.TestCase):
    def setUp(self):
        self._saved_args = twr.ARGS
        scratch = tempfile.TemporaryDirectory(
            prefix="timui-resize-evidence-")
        self.addCleanup(scratch.cleanup)
        self.directory = Path(scratch.name)
        twr.ARGS = SimpleNamespace(
            build=str(self.directory / "build"),
            library="stub",
            bundle_dir=str(self.directory / "bundles"))

    def tearDown(self):
        twr.ARGS = self._saved_args

    def _make_replay(self, reads=(), fail_resize=None):
        path = self.directory / "doc.bin"
        path.write_bytes(b"fixture-v1")
        session = _EvidenceSession(
            reads, fail_ioctl=False)
        screen = _FooterScreen(twr.ROWS, twr.COLUMNS,
                               fail_resize=fail_resize)
        replay = twr.Replay(
            "borland_editor", path,
            spawn=_spawn_for(session),
            screen_factory=_factory_for(screen))
        self.addCleanup(replay.close)
        return replay, session, screen

    def _assert_app_unavailable(self, app):
        self.assertEqual(sorted(app),
                         ["available", "dimensions"])
        self.assertIs(app["available"], False)
        self.assertIsNone(app["dimensions"])

    def test_returned_mutations_leave_history_intact(self):
        replay, session, screen = self._make_replay()
        first = replay.resize(100, 30)
        first["decoder"]["cols"] = 999
        first["decoder"]["rows"] = 999
        first["last_accepted"]["cols"] = 999
        first["last_accepted"]["rows"] = 999
        first["resize_seq"] = 999
        history = replay.geometry_evidence()["resizes"]
        self.assertEqual(len(history), 1)
        self.assertEqual(
            history[0]["decoder"],
            {"cols": 100, "rows": 30})
        self.assertEqual(
            history[0]["last_accepted"],
            {"cols": 100, "rows": 30})
        self.assertEqual(history[0]["resize_seq"], 0)
        second = replay.resize(120, 40)
        self.assertEqual(
            second["old"], {"cols": 100, "rows": 30})
        self.assertEqual(
            second["last_accepted"],
            {"cols": 120, "rows": 40})
        self.assertEqual(second["resize_seq"], 1)

    def test_history_mutations_leave_state_intact(self):
        replay, session, screen = self._make_replay()
        replay.resize(100, 30)
        first = replay.geometry_evidence()
        first["resizes"][0]["decoder"]["cols"] = 999
        first["resizes"][0]["last_accepted"] = None
        first["resizes"][0]["resize_seq"] = 999
        first["app"]["available"] = True
        first["app"]["dimensions"] = {"cols": 1,
                                      "rows": 1}
        second = replay.geometry_evidence()
        self.assertEqual(len(second["resizes"]), 1)
        self.assertEqual(
            second["resizes"][0]["decoder"],
            {"cols": 100, "rows": 30})
        self.assertEqual(
            second["resizes"][0]["last_accepted"],
            {"cols": 100, "rows": 30})
        self.assertEqual(
            second["resizes"][0]["resize_seq"], 0)
        self._assert_app_unavailable(second["app"])
        self.assertIsNot(first["resizes"],
                         second["resizes"])
        self.assertIsNot(first["resizes"][0],
                         second["resizes"][0])
        self.assertIsNot(first["app"], second["app"])
        entry = replay.resize(120, 40)
        self.assertEqual(
            entry["old"], {"cols": 100, "rows": 30})
        self.assertEqual(entry["resize_seq"], 1)

    def test_app_unavailable_before_and_after_resize(self):
        replay, session, screen = self._make_replay()
        before = replay.geometry_evidence()
        self.assertEqual(sorted(before), ["app",
                                          "resizes"])
        self.assertEqual(before["resizes"], [])
        self._assert_app_unavailable(before["app"])
        self.assertIsNone(replay.accepted_step)
        entry = replay.resize(100, 30)
        after = replay.geometry_evidence()
        self.assertEqual(after["resizes"], [entry])
        self.assertIsNot(after["resizes"][0], entry)
        self.assertEqual(
            sorted(after["resizes"][0]),
            ["decoder", "kernel", "last_accepted",
             "old", "requested", "resize_seq",
             "stdout_offset"])
        self._assert_app_unavailable(after["app"])
        self.assertIsNone(replay.accepted_step)
        sentinel = object()
        replay.accepted_step = sentinel
        replay.resize(120, 40)
        self.assertIs(replay.accepted_step, sentinel)
        still = replay.geometry_evidence()
        self.assertEqual(len(still["resizes"]), 2)
        self._assert_app_unavailable(still["app"])

    def test_divergence_keeps_app_unavailable(self):
        failure = ScreenError("screen resize refused")
        replay, session, screen = self._make_replay(
            fail_resize=failure)
        with self.assertRaises(SessionError):
            replay.resize(100, 30)
        self.assertEqual((session.cols, session.rows),
                         (100, 30))
        self.assertEqual((screen.rows, screen.columns),
                         (twr.ROWS, twr.COLUMNS))
        diverged = replay.geometry_evidence()
        self._assert_app_unavailable(diverged["app"])
        screen._fail_resize = None
        entry = replay.resize(120, 40)
        self.assertEqual(
            entry["old"],
            {"cols": twr.COLUMNS, "rows": twr.ROWS})
        self.assertEqual(
            entry["last_accepted"],
            {"cols": 120, "rows": 40})
        self.assertEqual(entry["resize_seq"], 0)
        recovered = replay.geometry_evidence()
        self.assertTrue(
            any(stored == entry
                for stored in recovered["resizes"]))
        self._assert_app_unavailable(recovered["app"])

    def test_bundle_carries_unavailable_app_evidence(self):
        replay, session, screen = self._make_replay(
            reads=[b"raw-tail-bytes"])
        entry = replay.resize(100, 30)
        replay.accepted_step = 2
        bundles = self.directory / "bundles"
        writer = replay.write_failure_bundle(
            bundles, "u1-evidence", "resize", 1,
            "resize-accepted")
        self.assertTrue(writer is not None)
        root = bundles / "u1-evidence" / "bundle"
        state = json.loads(
            (root / "observed_state.json").read_text())
        self.assertEqual(state["phase"], "resize")
        self.assertIn("screen_tail", state)
        evidence = state["geometry_evidence"]
        fresh = replay.geometry_evidence()
        self.assertEqual(evidence, fresh)
        self.assertEqual(evidence["resizes"], [entry])
        self._assert_app_unavailable(evidence["app"])
        self.assertEqual(
            (root / "streams" / "stdout.raw").read_bytes(),
            b"raw-tail-bytes")
        manifest = json.loads(
            (root / "manifest.json").read_text())
        self.assertEqual(manifest["stage"], "final")
        self.assertEqual(manifest["last_accepted_step"],
                         2)
        self.assertEqual(manifest["stage2"]["cleanup"],
                         CLEANUP_VERDICT)
        self.assertEqual(
            manifest["stage2"]["child_state"], "exited")
        self.assertEqual(manifest["stage2"]["exit_status"],
                         0)


if __name__ == "__main__":
    unittest.main()
