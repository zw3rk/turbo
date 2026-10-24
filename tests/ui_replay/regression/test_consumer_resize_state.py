#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Consumer resize-state guards (lane A, A09 U1).

Paired regression for the consumer integration gap:
`_ConsumerReplay.__init__` overrides the base without
initializing the resize state, so any default-driver
failure bundle dies with AttributeError inside
`geometry_evidence` before stage 1, and consumer
resize has missing state. Both concrete constructor
paths are covered with NEW coherent doubles (a
closed session reports reaped/exited consistently;
a public snapshot budget is always present); no old
fixture is touched. A fresh directly-constructed
consumer has empty unavailable evidence plus a
strict resize chain with isolated copies; a driver
failure through the core preserves the identical
cause while the observed bundle carries the raw
tail, the resize geometry, and the bound binary
identity. All methods fail until the consumer init
fix lands (root RED held before source).
"""
import hashlib
import json
import sys
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE))

import test_window_replay as twr
from consumer_v1 import _ConsumerReplay
from consumer_v1 import consume_window_controls
from pty_session import SessionError
from test_scenario_v1 import encode, golden_document

CLEANUP_VERDICT = {
    "signal": "SIGKILL",
    "reaped": True,
    "group_alive": False,
    "within_budget": True,
    "elapsed_s": 0.01,
    "descendant_coverage": "initial-group-only",
    "teardown_error": None,
}


class _DriverBoom(Exception):
    """Injected default-driver failure."""


class _ConsumerSession:
    """Canned reads with coherent poll/close/snapshot."""

    def __init__(self, reads=(), max_records=1 << 20):
        self._records = []
        for index, chunk in enumerate(reads):
            self._records.append({
                "kind": "read", "seq": index,
                "bytes_hex": bytes(chunk).hex(),
                "stream": "stdout",
            })
        self._max_records = max_records
        self.cols = twr.COLUMNS
        self.rows = twr.ROWS
        self.resize_calls = []
        self._status = None
        self._closed = False
        self._evidence = None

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
                "budgets":
                    {"max_records": self._max_records}}

    def poll(self):
        return self._status

    def close(self):
        if self._closed:
            return self._evidence
        self._closed = True
        self._status = 0
        self._evidence = {
            "close": {"within_budget": True,
                      "budget_s": 5.0,
                      "elapsed_s": 0.01},
            "cleanup": dict(CLEANUP_VERDICT),
        }
        return self._evidence

    def resize(self, cols, rows):
        if len(self._records) + 1 > self._max_records:
            raise SessionError("record bound exceeded")
        self.resize_calls.append((cols, rows))
        self.cols, self.rows = cols, rows
        self._records.append({
            "kind": "resize", "seq": len(self._records),
            "cols": cols, "rows": rows,
            "output_offset": self._stdout_len(),
        })


class _ConsumerScreen:
    """Benign decoder with dims tracking."""

    def __init__(self, rows, columns):
        self.rows = rows
        self.columns = columns
        self.fed = bytearray()
        self.resize_calls = []
        self.closed = False

    @property
    def dimensions(self):
        return (self.rows, self.columns)

    def feed(self, chunk):
        self.fed += bytes(chunk)

    def resize(self, rows, columns):
        self.resize_calls.append((rows, columns))
        self.rows, self.columns = rows, columns

    def lines(self):
        return ("", "desktop ready")

    def close(self):
        self.closed = True


def _spawn_for(session, calls):
    def spawn(argv, cols=None, rows=None, env=None,
              budgets=None):
        calls.append({"argv": [str(part) for part in argv],
                      "cols": cols, "rows": rows})
        return session

    return spawn


class ConsumerResizeState(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory(
            prefix="timui-consumer-resize-")
        self.addCleanup(scratch.cleanup)
        self.directory = Path(scratch.name)

    def _direct_replay(self, reads=()):
        path = self.directory / "doc.bin"
        path.write_bytes(b"fixture-v1")
        session = _ConsumerSession(reads)
        screen = _ConsumerScreen(twr.ROWS, twr.COLUMNS)
        replay = _ConsumerReplay(
            "borland_editor", path, session, screen,
            str(self.directory / "build"))
        self.addCleanup(replay.close)
        return replay, session, screen

    def _assert_app_unavailable(self, app):
        self.assertEqual(sorted(app),
                         ["available", "dimensions"])
        self.assertIs(app["available"], False)
        self.assertIsNone(app["dimensions"])

    def test_fresh_consumer_evidence_empty_unavailable(
            self):
        replay, session, screen = self._direct_replay()
        evidence = replay.geometry_evidence()
        self.assertEqual(sorted(evidence),
                         ["app", "resizes"])
        self.assertEqual(evidence["resizes"], [])
        self._assert_app_unavailable(evidence["app"])
        self.assertIsNone(replay.accepted_step)

    def test_consumer_strict_resize_chain_and_copies(
            self):
        replay, session, screen = self._direct_replay(
            reads=[b"abcd"])
        first = replay.resize(100, 30)
        self.assertEqual(
            first["old"],
            {"cols": twr.COLUMNS, "rows": twr.ROWS})
        self.assertEqual(
            first["requested"],
            {"cols": 100, "rows": 30})
        self.assertEqual(
            first["last_accepted"],
            {"cols": 100, "rows": 30})
        self.assertEqual(first["resize_seq"], 0)
        self.assertEqual(first["stdout_offset"], 4)
        for cols, rows in [(0, 30), (401, 30),
                           (100, 201), (True, 30),
                           ("100", 30)]:
            with self.subTest(cols=cols, rows=rows):
                with self.assertRaises(ValueError):
                    replay.resize(cols, rows)
        self.assertEqual(session.resize_calls,
                         [(100, 30)])
        first["decoder"]["cols"] = 999
        first["last_accepted"]["rows"] = 999
        history = replay.geometry_evidence()["resizes"]
        self.assertEqual(
            history[0]["decoder"],
            {"cols": 100, "rows": 30})
        self.assertEqual(
            history[0]["last_accepted"],
            {"cols": 100, "rows": 30})
        second = replay.resize(200, 50)
        self.assertEqual(
            second["old"], {"cols": 100, "rows": 30})
        self.assertEqual(second["resize_seq"], 1)
        self.assertEqual((screen.rows, screen.columns),
                         (50, 200))

    def test_driver_failure_bundle_carries_state(self):
        build = self.directory / "build"
        build.mkdir()
        (build / "borland_editor").write_bytes(b"binary")
        digest = hashlib.sha256(b"binary").hexdigest()
        receipt = {"app": "borland_editor",
                   "binary": {"sha256": digest}}
        session = _ConsumerSession(
            reads=[b"driver-output-tail"])
        screens = []

        def factory(library, rows, cols, cap):
            screen = _ConsumerScreen(rows, cols)
            screens.append(screen)
            return screen

        calls = []
        stash = {}
        boom = _DriverBoom("driver-boom")

        def driver(replay, check, bundle_dir, tag):
            replay.accepted_step = 3
            entry = replay.resize(100, 30)
            stash["entry"] = entry
            stash["replay"] = replay
            stash["bundle_dir"] = bundle_dir
            raise boom

        with self.assertRaises(_DriverBoom) as caught:
            consume_window_controls(
                encode(golden_document()), receipt,
                run_parent=str(self.directory),
                build_dir=str(build), library="stub",
                bundle_dir=str(
                    self.directory / "bundles"),
                spawn=_spawn_for(session, calls),
                screen_factory=factory, driver=driver)
        self.assertIs(caught.exception, boom)
        self.assertEqual(
            [(call["cols"], call["rows"])
             for call in calls],
            [(twr.COLUMNS, twr.ROWS)])
        replay = stash["replay"]
        writer = replay.write_failure_bundle(
            stash["bundle_dir"],
            "consumer-resize-failure", "resize", 1,
            "driver-boom")
        self.assertTrue(writer is not None)
        root = Path(stash["bundle_dir"]) \
            / "consumer-resize-failure" / "bundle"
        state = json.loads(
            (root / "observed_state.json").read_text())
        evidence = state["geometry_evidence"]
        self.assertEqual(evidence["resizes"],
                         [stash["entry"]])
        self._assert_app_unavailable(evidence["app"])
        self.assertEqual(
            (root / "streams" / "stdout.raw").read_bytes(),
            b"driver-output-tail")
        manifest = json.loads(
            (root / "manifest.json").read_text())
        self.assertEqual(
            manifest["provenance"]["binary_sha256"],
            digest)
        self.assertEqual(manifest["last_accepted_step"],
                         3)
        self.assertEqual(manifest["stage2"]["cleanup"],
                         CLEANUP_VERDICT)
        self.assertEqual(
            manifest["stage2"]["child_state"], "exited")
        self.assertEqual(manifest["stage2"]["exit_status"],
                         0)


if __name__ == "__main__":
    unittest.main()
