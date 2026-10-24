#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Regression: completed evidence writes remain inside the campaign deadline.

Review of campaign source at testing 0c7fd716 found that run() checks time
before _write_evidence, then returns without checking its completion time.
These controls wrap the actual writer and retain its real owned artifacts.
See docs/handoff/2026-10-04-turbo-testing-campaign-deadline.md.
"""
import json
from pathlib import Path
import tempfile
import unittest
from unittest import mock

import campaign_ascii
from campaign_fixture import (HISTORY_PACKETS, history_case, history_result,
                              request_bytes)


class EvidenceDeadline(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(prefix="timui-campaign-deadline-")
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.helper = self.root / "helper"
        self.helper.write_bytes(b"abc")
        self.helper.chmod(0o700)
        self.result = history_result(self.root / "removed-native-fixture")
        self.actual_writer = campaign_ascii._write_evidence
        launcher = mock.patch("subprocess.Popen", side_effect=AssertionError(
            "campaign deadline controls must not launch native processes"))
        self.launcher = launcher.start()
        self.addCleanup(launcher.stop)

    def directory(self, profile):
        directories = list((self.root / profile).iterdir())
        self.assertEqual(len(directories), 1)
        self.assertTrue(directories[0].is_dir())
        return directories[0]

    def copied_evidence(self, directory, profile):
        self.assertEqual((directory / "stdout.bin").read_bytes(), self.result.stdout)
        self.assertEqual((directory / "stderr.bin").read_bytes(), self.result.stderr)
        self.assertEqual((directory / "request.bin").read_bytes(),
                         request_bytes(b"abc", HISTORY_PACKETS, profile))
        self.assertTrue((directory / "case.json").is_file())

    def result_metadata(self, metadata):
        self.assertEqual(metadata["result"], {
            "returncode": self.result.returncode,
            "cleanup_ok": self.result.cleanup_ok,
            "fixture_directory": self.result.fixture_directory,
            "initial_group_signal": self.result.initial_group_signal})

    def test_writer_finishing_before_deadline_keeps_success_and_exact_result(self):
        for profile in ("borland", "emacs"):
            with self.subTest(profile=profile):
                now, calls = [0.0], []
                def writer(*arguments, **options):
                    calls.append(arguments[-1])
                    self.actual_writer(*arguments, **options)
                    now[0] = 299.999
                with mock.patch.object(campaign_ascii.time, "monotonic",
                                       side_effect=lambda: now[0]), \
                     mock.patch.object(campaign_ascii.bridge, "run_case",
                                       return_value=self.result) as bridge, \
                     mock.patch.object(campaign_ascii, "_write_evidence", side_effect=writer):
                    owner = campaign_ascii.Campaign(str(self.helper), self.root / profile)
                    returned = owner.run(history_case(profile))
                self.assertIs(returned, self.result)
                self.assertEqual(bridge.call_count, 1)
                self.assertEqual(calls, [None])
                directory = self.directory(profile)
                self.copied_evidence(directory, profile)
                metadata = json.loads((directory / "metadata.json").read_text())
                self.assertIsNone(metadata["failure"])
                self.result_metadata(metadata)
        self.launcher.assert_not_called()

    def test_writer_finishing_at_deadline_records_timeout_and_keeps_exact_result(self):
        for profile in ("borland", "emacs"):
            with self.subTest(profile=profile):
                now, calls, written = [0.0], [], []
                def writer(*arguments, **options):
                    calls.append(arguments[-1])
                    self.actual_writer(*arguments, **options)
                    written.append(json.loads(
                        (arguments[0] / "metadata.json").read_text())["failure"])
                    now[0] = 300.0
                with mock.patch.object(campaign_ascii.time, "monotonic",
                                       side_effect=lambda: now[0]), \
                     mock.patch.object(campaign_ascii.bridge, "run_case",
                                       return_value=self.result) as bridge, \
                     mock.patch.object(campaign_ascii, "_write_evidence", side_effect=writer), \
                     self.assertRaises(campaign_ascii.CampaignFailure) as caught:
                    owner = campaign_ascii.Campaign(str(self.helper), self.root / profile)
                    owner.run(history_case(profile))
                failure = caught.exception
                self.assertIs(failure.result, self.result)
                self.assertIsInstance(failure.failure, TimeoutError)
                self.assertIsNone(failure.evidence_error)
                self.assertIs(failure.__cause__, failure.failure)
                self.assertEqual(bridge.call_count, 1)
                self.assertEqual(len(calls), 2)
                self.assertIsNone(calls[0])
                self.assertIs(calls[1], failure.failure)
                self.assertIsNone(written[0])
                directory = self.directory(profile)
                self.assertEqual(Path(failure.evidence_directory), directory)
                self.copied_evidence(directory, profile)
                metadata = json.loads((directory / "metadata.json").read_text())
                self.assertEqual(metadata["failure"], {
                    "type": "TimeoutError", "message": str(failure.failure),
                    "step": None, "field": None})
                self.assertEqual(written[1], metadata["failure"])
                self.result_metadata(metadata)
        self.launcher.assert_not_called()

    def test_timeout_manifest_rewrite_error_keeps_primary_and_invalidates_success(self):
        for profile in ("borland", "emacs"):
            with self.subTest(profile=profile):
                now, calls, stale_at_retry = [0.0], [], []
                write_error = PermissionError("owned timeout manifest write refused")
                original_write_text = Path.write_text
                def writer(*arguments, **options):
                    calls.append(arguments[-1])
                    manifest = arguments[0] / "metadata.json"
                    if len(calls) == 1:
                        self.actual_writer(*arguments, **options)
                        now[0] = 300.0
                        return
                    stale_at_retry.append(manifest.exists())
                    def write_text(path, *values, **keywords):
                        if path == manifest:
                            raise write_error
                        return original_write_text(path, *values, **keywords)
                    with mock.patch.object(Path, "write_text", write_text):
                        self.actual_writer(*arguments, **options)
                with mock.patch.object(campaign_ascii.time, "monotonic",
                                       side_effect=lambda: now[0]), \
                     mock.patch.object(campaign_ascii.bridge, "run_case",
                                       return_value=self.result) as bridge, \
                     mock.patch.object(campaign_ascii, "_write_evidence", side_effect=writer), \
                     self.assertRaises(campaign_ascii.CampaignFailure) as caught:
                    owner = campaign_ascii.Campaign(str(self.helper), self.root / profile)
                    owner.run(history_case(profile))
                failure = caught.exception
                self.assertIs(failure.result, self.result)
                self.assertIsInstance(failure.failure, TimeoutError)
                self.assertIs(failure.evidence_error, write_error)
                self.assertIs(failure.__cause__, failure.failure)
                self.assertIn(str(write_error), str(failure))
                self.assertEqual(bridge.call_count, 1)
                self.assertEqual(len(calls), 2)
                self.assertIsNone(calls[0])
                self.assertIs(calls[1], failure.failure)
                self.assertEqual(stale_at_retry, [False])
                directory = self.directory(profile)
                self.assertEqual(Path(failure.evidence_directory), directory)
                self.copied_evidence(directory, profile)
                self.assertFalse((directory / "metadata.json").exists())
        self.launcher.assert_not_called()


if __name__ == "__main__":
    unittest.main()
