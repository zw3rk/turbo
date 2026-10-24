#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Unavailable or invalid recorded binary pins return mismatches.

The review and scope are recorded in
docs/handoff/2026-10-04-turbo-testing-consumer-review.md.
These guards compare pins only; they do not attest a binary or complete A03.
"""
import hashlib
import json
import sys
import tempfile
import unittest
from pathlib import Path

REPLAY = Path(__file__).resolve().parents[2] / "ui_replay"
sys.path.insert(0, str(REPLAY))

from failure_bundle import BundleWriter, verify_provenance
from test_failure_bundle import observe_all, sample_trace

BOUND_SHA = hashlib.sha256(b"bound-binary").hexdigest()
OTHER_SHA = hashlib.sha256(b"other-binary").hexdigest()
NON_STRING_VALUES = (7, 1.5, False, ["sha"], {"sha": BOUND_SHA})


class UnavailableBinaryIdentity(unittest.TestCase):
    def _verify(self, provenance, expected):
        with tempfile.TemporaryDirectory(
                prefix="timui-unavailable-binary-") as parent:
            root = Path(parent) / "bundle"
            writer = BundleWriter(root, sample_trace(), provenance)
            observe_all(writer)
            manifest = json.loads((root / "manifest.json").read_text())
            self.assertEqual(manifest["stage"], "observed")
            self.assertEqual(manifest["provenance"], provenance)
            self.assertEqual(manifest["last_accepted_step"], 0)
            self.assertNotIn("stage2", manifest)
            self.assertEqual(
                (root / "fixtures" / "main.c").read_bytes(), b"int m")
            self.assertEqual(
                (root / "streams" / "stdout.raw").read_bytes(),
                b"\x1b[Hmenu")
            self.assertEqual(
                (root / "streams" / "stderr.raw").read_bytes(), b"")
            before = {path.relative_to(root).as_posix(): path.read_bytes()
                      for path in root.rglob("*") if path.is_file()}
            mismatches = verify_provenance(root, {
                "trace_version": 1, "binary_sha256": expected,
                "fixtures": {"main.c": None}})
            after = {path.relative_to(root).as_posix(): path.read_bytes()
                     for path in root.rglob("*") if path.is_file()}
            self.assertEqual(after, before)
            return mismatches

    def _assert_binary_mismatch(self, provenance):
        mismatches = self._verify(provenance, BOUND_SHA)
        self.assertEqual(len(mismatches), 1, mismatches)
        self.assertTrue(mismatches[0].startswith("binary mismatch:"),
                        mismatches)
        self.assertIn(", current " + BOUND_SHA[:12], mismatches[0])

    def test_valid_equal_binary_pin_passes(self):
        self.assertEqual(self._verify({
            "collection": "partial", "binary_sha256": BOUND_SHA},
            BOUND_SHA), [])

    def test_valid_unequal_binary_pin_keeps_existing_diagnostic(self):
        self.assertEqual(self._verify({
            "collection": "partial", "binary_sha256": OTHER_SHA},
            BOUND_SHA), ["binary mismatch: bundle %s, current %s"
                         % (OTHER_SHA[:12], BOUND_SHA[:12])])

    def test_none_expected_binary_keeps_no_pin_behavior(self):
        provenance_cases = [
            {"collection": "partial", "binary_sha256": BOUND_SHA},
            {"collection": "partial", "binary_identity_available": False},
            {"collection": "partial", "binary_sha256": None},
        ] + [{"collection": "partial", "binary_sha256": value}
             for value in NON_STRING_VALUES]
        for provenance in provenance_cases:
            with self.subTest(provenance=provenance):
                self.assertEqual(self._verify(provenance, None), [])

    def test_explicit_unavailable_identity_reports_binary_mismatch(self):
        self._assert_binary_mismatch({
            "collection": "partial", "binary_identity_available": False})

    def test_explicit_null_recorded_hash_reports_binary_mismatch(self):
        self._assert_binary_mismatch({
            "collection": "partial", "binary_sha256": None})

    def test_non_string_json_recorded_hashes_report_binary_mismatch(self):
        for value in NON_STRING_VALUES:
            with self.subTest(value=value):
                self._assert_binary_mismatch({
                    "collection": "partial", "binary_sha256": value})


if __name__ == "__main__":
    unittest.main()
