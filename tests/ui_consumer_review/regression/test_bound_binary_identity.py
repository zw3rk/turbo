#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Failure bundles keep the binary identity bound before launch.

The source finding and frozen review hash are recorded in
docs/handoff/2026-10-04-turbo-testing-consumer-review.md.
Use the qualified synthetic session/screen seam with the actual default
driver. The first poll mutates the pathname after construction and spawn;
the real readiness code then creates the original ReadinessError.
"""
import hashlib
import json
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

REPLAY = Path(__file__).resolve().parents[2] / "ui_replay"
sys.path.insert(0, str(REPLAY))
sys.path.insert(0, str(REPLAY / "regression"))

from consumer_v1 import _Check, consume_window_controls
from failure_bundle import verify_provenance
import readiness
from readiness import ReadinessError
from test_scenario_v1 import encode, golden_document
import test_consumer_replay as replay_cases
import test_window_replay as twr

ALPHA = b"alpha\r\n"
STDOUT = b"observed launch\x1b[31m"
STDERR = b"observed stderr\n"
REPLACEMENT = b"replacement-after-launch"


class _MutationSession(replay_cases._ProbeSession):
    def __init__(self, binary, mutation):
        super().__init__(0, replay_cases.CLEAN_CLEANUP,
                         replay_cases.CLEAN_CLOSE)
        self.binary = binary
        self.mutation = mutation
        self.mutated = False
        self.before_mutation = None

    def poll(self):
        if not self.mutated:
            self.before_mutation = hashlib.sha256(
                self.binary.read_bytes()).hexdigest()
            self.mutated = True
            if self.mutation == "remove":
                self.binary.unlink()
            elif self.mutation == "replace":
                self.binary.write_bytes(REPLACEMENT)
        return super().poll()

    def records(self):
        return {"records": [
            {"kind": "read", "seq": index, "stream": stream,
             "byte_len": len(data), "bytes_hex": data.hex()}
            for index, (stream, data) in enumerate(
                (("stdout", STDOUT), ("stderr", STDERR)))]}


class BoundBinaryIdentity(unittest.TestCase):
    def _exercise(self, entry, mutation):
        with tempfile.TemporaryDirectory(
                prefix="timui-bound-binary-") as parent:
            build, receipt = replay_cases._plant_build(parent)
            expected = receipt["binary"]["sha256"]
            binary = build / "borland_editor"
            session = _MutationSession(binary, mutation)
            screens = []
            calls = []
            observed = []
            original_errors = []
            original_died = readiness._died
            original_observe = twr.BundleWriter.observe
            bundles = Path(parent) / "bundles"

            def recording_died(*args, **kwargs):
                error = original_died(*args, **kwargs)
                original_errors.append(error)
                return error

            def recording_observe(writer, *args, **kwargs):
                root = Path(original_observe(writer, *args, **kwargs))
                observed.append({
                    "manifest": json.loads(
                        (root / "manifest.json").read_text()),
                    "session_closes": session.close_calls,
                    "screen_closes": screens[0].close_calls,
                    "fixture": (root / "fixtures" / "controls.c")
                    .read_bytes(),
                    "stdout": (root / "streams" / "stdout.raw")
                    .read_bytes(),
                    "stderr": (root / "streams" / "stderr.raw")
                    .read_bytes(),
                })
                return str(root)

            spawn = replay_cases._make_spawn(session, calls)
            screen_factory = replay_cases._make_screens(screens)
            saved_args = twr.ARGS
            context = None if entry == "consumer" else SimpleNamespace(
                build=str(build), library="stub", bundle_dir=str(bundles))
            twr.ARGS = context
            try:
                with mock.patch.object(readiness, "_died", recording_died), \
                        mock.patch.object(twr.BundleWriter, "observe",
                                          recording_observe):
                    # Re-pinned for the single-view launch
                    # reconciliation, I07: launch waits for one
                    # circle before the two-view setup.
                    with self.assertRaisesRegex(
                            ReadinessError, "child died.*1 circles") as caught:
                        if entry == "consumer":
                            consume_window_controls(
                                encode(golden_document()), receipt,
                                build_dir=str(build), library="stub",
                                run_parent=parent, bundle_dir=str(bundles),
                                spawn=spawn, screen_factory=screen_factory)
                        else:
                            fixture = Path(parent) / "run-legacy"
                            fixture.mkdir()
                            path = fixture / "controls.c"
                            path.write_bytes(ALPHA)
                            # Exercise legacy's real/default spawn selection;
                            # the qualified stub replaces only the PTY boundary.
                            with mock.patch.object(twr.PTYSession, "spawn",
                                                   spawn):
                                replay = twr.Replay(
                                    "borland_editor", path,
                                    screen_factory=screen_factory)
                            twr.run_window_controls(
                                replay, _Check(), bundles,
                                "legacy-failure")
                after_args = twr.ARGS
            finally:
                twr.ARGS = saved_args

            self.assertIs(after_args, context)
            self.assertEqual(len(original_errors), 1)
            self.assertIs(caught.exception, original_errors[0])
            self.assertEqual(len(calls), 1)
            self.assertIs(session.mutated, True)
            self.assertEqual(session.before_mutation, expected)
            self.assertTrue(session.closed)
            self.assertEqual(session.close_calls, 1)
            self.assertEqual(len(screens), 1)
            self.assertTrue(screens[0].closed)
            self.assertEqual(screens[0].close_calls, 1)
            self.assertEqual(len(observed), 1)
            before_close = observed[0]
            self.assertEqual(before_close["session_closes"], 0)
            self.assertEqual(before_close["screen_closes"], 0)
            self.assertEqual(before_close["fixture"], ALPHA)
            self.assertEqual(before_close["stdout"], STDOUT)
            self.assertEqual(before_close["stderr"], STDERR)
            stage1 = before_close["manifest"]
            self.assertEqual(stage1["stage"], "observed")
            self.assertIsNone(stage1["last_accepted_step"])
            self.assertNotIn("stage2", stage1)
            self.assertEqual(stage1["provenance"]["binary_sha256"], expected)
            # Re-pinned for the single-view launch reconciliation,
            # I07: launch waits for one circle before the two-view
            # setup.
            self.assertEqual(stage1["failure_identity"], {
                "predicate": "launch paints one circle and alpha",
                "step": 0, "state": "launch"})

            tags = list(bundles.iterdir())
            self.assertEqual(len(tags), 1)
            bundle = tags[0] / "bundle"
            final = json.loads((bundle / "manifest.json").read_text())
            self.assertEqual(final["stage"], "final")
            self.assertIsNone(final["last_accepted_step"])
            self.assertEqual(final["provenance"]["binary_sha256"], expected)
            self.assertEqual(final["stage2"], {
                "child_state": "exited", "exit_status": 0,
                "cleanup": replay_cases.CLEAN_CLEANUP})
            self.assertEqual(verify_provenance(bundle, {
                "trace_version": 1, "binary_sha256": expected}), [])
            self.assertEqual(
                (bundle / "fixtures" / "controls.c").read_bytes(), ALPHA)
            self.assertEqual(
                (bundle / "streams" / "stdout.raw").read_bytes(), STDOUT)
            self.assertEqual(
                (bundle / "streams" / "stderr.raw").read_bytes(), STDERR)
            runs = [path for path in Path(parent).iterdir()
                    if path.name not in ("build", "bundles")]
            self.assertEqual(len(runs), 1)
            self.assertEqual((runs[0] / "controls.c").read_bytes(), ALPHA)
            if mutation == "remove":
                self.assertFalse(binary.exists())
            elif mutation == "replace":
                self.assertEqual(binary.read_bytes(), REPLACEMENT)
                self.assertNotEqual(
                    hashlib.sha256(REPLACEMENT).hexdigest(), expected)
            else:
                self.assertEqual(binary.read_bytes(), b"binary")

    def test_consumer_unchanged_binary_keeps_identity(self):
        self._exercise("consumer", None)

    def test_consumer_removed_binary_keeps_original_error_and_identity(self):
        self._exercise("consumer", "remove")

    def test_consumer_replaced_binary_keeps_bound_identity(self):
        self._exercise("consumer", "replace")

    def test_legacy_unchanged_binary_keeps_identity(self):
        self._exercise("legacy", None)

    def test_legacy_removed_binary_keeps_original_error_and_identity(self):
        self._exercise("legacy", "remove")

    def test_legacy_replaced_binary_keeps_bound_identity(self):
        self._exercise("legacy", "replace")


if __name__ == "__main__":
    unittest.main()
