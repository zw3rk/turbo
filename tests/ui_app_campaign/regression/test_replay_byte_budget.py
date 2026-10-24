#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Regression: replay must bound file bytes before parsing the Case envelope.

Review of source 3a941e62 found replay_generated_case.read_text() preceding
load_case's MAX_JSON_BYTES check. The accepted actions.main reads cap+1 bytes.
These new guards preserve all thirteen original campaign contracts.
See docs/handoff/2026-10-04-turbo-testing-app-campaign.md.
"""
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

from actions import MAX_JSON_BYTES, export_case
from campaign_fixture import history_case, history_result
from campaign_ascii import replay_generated_case
from model_ascii import ModelRefusal


class ObservedReader:
    """Record owned file reads without replacing their bytes or semantics."""

    def __init__(self, stream, reads):
        self.stream, self.reads = stream, reads

    def __enter__(self):
        self.stream.__enter__()
        return self

    def __exit__(self, *arguments):
        return self.stream.__exit__(*arguments)

    def read(self, size=-1):
        data = self.stream.read(size)
        self.reads.append((size, len(data), type(data)))
        return data

    def __getattr__(self, name):
        return getattr(self.stream, name)


class ReplayByteBudget(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(prefix="timui-replay-budget-")
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.helper = self.root / "helper"
        self.helper.write_bytes(b"abc")
        self.helper.chmod(0o700)
        self.result = history_result(self.root / "native-child-removed")
        self.real_popen = subprocess.Popen
        launcher = mock.patch("subprocess.Popen", side_effect=AssertionError(
            "replay byte-budget controls must not launch native processes"))
        self.launcher = launcher.start()
        self.addCleanup(launcher.stop)

    def watch(self, case_file, reads):
        original_open = Path.open
        def opened(path, *arguments, **options):
            stream = original_open(path, *arguments, **options)
            return ObservedReader(stream, reads) if path == case_file else stream
        return mock.patch.object(Path, "open", opened)

    def bounded(self, reads):
        self.assertTrue(reads, "replay must read the owned input file")
        self.assertTrue(all(type(size) is int and 0 <= size <= MAX_JSON_BYTES + 1
                            for size, _, _ in reads), reads)
        self.assertTrue(all(kind is bytes for _, _, kind in reads), reads)
        self.assertLessEqual(sum(size for size, _, _ in reads), MAX_JSON_BYTES + 1)
        self.assertLessEqual(sum(received for _, received, _ in reads), MAX_JSON_BYTES + 1)

    def test_valid_case_at_byte_limit_replays_through_bounded_binary_read(self):
        for profile in ("borland", "emacs"):
            with self.subTest(profile=profile):
                raw = export_case(history_case(profile)).encode("utf-8")
                case_file = self.root / (profile + "-boundary.json")
                case_file.write_bytes(raw + b" " * (MAX_JSON_BYTES - len(raw)))
                reads = []
                with self.watch(case_file, reads), \
                     mock.patch("campaign_ascii.bridge.run_case", return_value=self.result) as bridge:
                    returned = replay_generated_case(str(self.helper), case_file, self.root / profile)
                self.assertIs(returned, self.result)
                self.assertEqual(bridge.call_count, 1)
                self.assertEqual(bridge.call_args.args[1], b"abc")
                self.bounded(reads)
                self.assertEqual(sum(received for _, received, _ in reads), MAX_JSON_BYTES)

                # Reuse the accepted fresh probe with a canonical Case file.
                # It blocks imports and simulates absent Hypothesis metadata.
                canonical = self.root / (profile + "-canonical.json")
                canonical.write_bytes(raw)
                probe = Path(__file__).parents[1] / "replay_without_hypothesis.py"
                with mock.patch("subprocess.Popen", self.real_popen):
                    completed = subprocess.run(
                        [sys.executable, "-B", str(probe), str(self.helper), str(canonical),
                         str(self.root / (profile + "-fresh"))],
                        capture_output=True, timeout=5, check=False)
                self.assertEqual(completed.returncode, 0,
                                 completed.stderr.decode("utf-8", errors="replace"))
                self.assertEqual(completed.stdout,
                                 b"concrete replay retained result without Hypothesis\n")
        self.launcher.assert_not_called()

    def test_oversized_valid_json_refuses_after_bounded_read_before_bridge(self):
        raw = export_case(history_case()).encode("utf-8")
        case_file = self.root / "oversized.json"
        case_file.write_bytes(raw + b" " * (MAX_JSON_BYTES + 1 - len(raw)))
        reads = []
        with self.watch(case_file, reads), mock.patch("campaign_ascii.bridge.run_case") as bridge:
            with self.assertRaises(ModelRefusal):
                replay_generated_case(str(self.helper), case_file, self.root / "refused")
            bridge.assert_not_called()
        self.bounded(reads)
        self.assertEqual(sum(received for _, received, _ in reads), MAX_JSON_BYTES + 1)
        self.assertFalse((self.root / "refused").exists())
        self.launcher.assert_not_called()


if __name__ == "__main__":
    unittest.main()
