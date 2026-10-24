#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Campaign evidence keeps primary bridge facts and a real secondary fault.

Synthetic pump controls launch no child. Raw files are checked before the
bounded test owner deletes them. Public Result/Campaign APIs stay unchanged.
See docs/handoff/2026-10-04-turbo-testing-fixture-cleanup.md.
"""
import hashlib
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest import mock

BORLAND = Path(__file__).resolve().parents[2]
for name in ("ui_app_campaign", "ui_app_generated", "ui_app_compare",
             "ui_native_process", "ui_stateful", "ui_strategy"):
    sys.path.insert(0, str(BORLAND / name))
sys.path.insert(0, str(BORLAND / "ui_native_process" / "regression"))

from actions import export_case
import bridge
import campaign_ascii
from campaign_fixture import HISTORY_PACKETS, history_case, history_result, request_bytes
from test_fixture_cleanup_primary import KINDS, failure_facts, fixture_owner


class FixtureCleanupEvidence(unittest.TestCase):
    def _check_files(self, directory, case, captured):
        self.assertEqual((directory / "case.json").read_text(), export_case(case))
        self.assertEqual((directory / "request.bin").read_bytes(),
                         request_bytes(b"abc", HISTORY_PACKETS))
        self.assertEqual((directory / "stdout.bin").read_bytes(), captured.stdout)
        self.assertEqual((directory / "stderr.bin").read_bytes(), captured.stderr)
        return json.loads((directory / "metadata.json").read_text())

    def _failure(self, kind, cleanup_error):
        with tempfile.TemporaryDirectory(prefix="timui-cleanup-evidence-") as parent:
            root = Path(parent)
            helper = root / "helper"
            helper.write_bytes(b"helper-identity")
            case = history_case()
            with fixture_owner(parent, kind, cleanup_error) as probe:
                with self.assertRaises(campaign_ascii.CampaignFailure) as caught:
                    campaign_ascii.Campaign(str(helper), root / "evidence").run(case)
            failure = caught.exception
            self.assertEqual(len(probe.before), 1)
            primary = probe.before[0]["primary"]
            self.assertIs(failure.failure, primary)
            self.assertIs(failure.__cause__, primary)
            self.assertEqual(failure_facts(primary), probe.before[0]["facts"])
            self.assertIsNone(failure.result)
            self.assertIsNone(failure.evidence_error)
            directory = Path(failure.evidence_directory)
            self.assertFalse(directory.is_relative_to(probe.directory))
            metadata = self._check_files(directory, case, primary)
            expected = {"type": "BridgeFailure", "message": str(primary),
                        "step": None, "field": None, "kind": kind}
            if cleanup_error is not None:
                self.assertIs(primary.fixture_cleanup_error, cleanup_error)
                expected["fixture_cleanup_error"] = {
                    "type": type(cleanup_error).__name__, "message": str(cleanup_error)}
                self.assertEqual({path.name: path.read_bytes()
                                  for path in probe.directory.iterdir()}, probe.before[0]["files"])
            else:
                self.assertIsNone(getattr(primary, "fixture_cleanup_error", None))
                self.assertFalse(probe.directory.exists())
            self.assertEqual(metadata["failure"], expected)
            self.assertEqual(metadata["result"], {
                "returncode": primary.returncode, "cleanup_ok": None,
                "fixture_directory": primary.fixture_directory,
                "initial_group_signal": primary.initial_group_signal})
            self.assertEqual(metadata["helper"], {
                "path": str(helper.resolve()), "size": len(b"helper-identity"),
                "sha256": hashlib.sha256(b"helper-identity").hexdigest()})

    def test_primary_metadata_survives_successful_fixture_cleanup(self):
        for kind in KINDS:
            with self.subTest(kind=kind):
                self._failure(kind, None)

    def test_secondary_cleanup_fault_keeps_primary_kind_and_exact_raw_files(self):
        for kind in KINDS:
            with self.subTest(kind=kind):
                self._failure(kind, PermissionError("fixture removal refused"))

    def test_cleanup_only_fault_has_no_secondary_metadata(self):
        with tempfile.TemporaryDirectory(prefix="timui-cleanup-only-evidence-") as parent:
            root = Path(parent)
            helper = root / "helper"
            helper.write_bytes(b"helper-identity")
            error = OSError("fixture removal refused")
            case = history_case()
            with fixture_owner(parent, cleanup_error=error):
                with self.assertRaises(campaign_ascii.CampaignFailure) as caught:
                    campaign_ascii.Campaign(str(helper), root / "evidence").run(case)
            primary = caught.exception.failure
            self.assertEqual(primary.kind, "fixture_cleanup")
            self.assertIs(primary.__cause__, error)
            metadata = self._check_files(Path(caught.exception.evidence_directory), case, primary)
            self.assertEqual(metadata["failure"]["kind"], "fixture_cleanup")
            self.assertNotIn("fixture_cleanup_error", metadata["failure"])

    def test_non_oserror_attribute_is_not_secondary_cleanup_evidence(self):
        with tempfile.TemporaryDirectory(prefix="timui-cleanup-invalid-evidence-") as parent:
            root = Path(parent)
            helper = root / "helper"
            helper.write_bytes(b"helper-identity")
            primary = bridge.BridgeFailure("process", b"raw\x00\xff", b"stderr\xfe", 7,
                                           str(root / "fixture-removed"), "sent")
            primary.fixture_cleanup_error = ValueError("not a directory OS error")
            case = history_case()
            with mock.patch.object(bridge, "run_case", side_effect=primary), \
                 mock.patch("subprocess.Popen", side_effect=AssertionError("no child launch")), \
                 self.assertRaises(campaign_ascii.CampaignFailure) as caught:
                campaign_ascii.Campaign(str(helper), root / "evidence").run(case)
            self.assertIs(caught.exception.failure, primary)
            metadata = self._check_files(Path(caught.exception.evidence_directory), case, primary)
            self.assertNotIn("fixture_cleanup_error", metadata["failure"])

    def test_normal_success_retains_exact_result_without_failure_metadata(self):
        with tempfile.TemporaryDirectory(prefix="timui-cleanup-success-evidence-") as parent:
            root = Path(parent)
            helper = root / "helper"
            helper.write_bytes(b"helper-identity")
            result = history_result(root / "fixture-removed")
            case = history_case()
            with mock.patch.object(bridge, "run_case", return_value=result), \
                 mock.patch("subprocess.Popen", side_effect=AssertionError("no child launch")):
                returned = campaign_ascii.Campaign(str(helper), root / "evidence").run(case)
            self.assertIs(returned, result)
            manifests = list((root / "evidence").glob("*/metadata.json"))
            self.assertEqual(len(manifests), 1)
            metadata = self._check_files(manifests[0].parent, case, result)
            self.assertIsNone(metadata["failure"])
            self.assertEqual(metadata["result"]["returncode"], 0)
            self.assertIs(metadata["result"]["cleanup_ok"], True)


if __name__ == "__main__":
    unittest.main()
