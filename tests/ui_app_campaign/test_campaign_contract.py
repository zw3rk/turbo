#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Demand retained D03 campaign evidence with synthetic bridge controls.

Contract: Campaign(helper, evidence_root, seed=20261004).run(Case,
read_only=False) returns the existing Result. CampaignFailure retains result,
failure, evidence_error and evidence_directory. replay_generated_case loads a
concrete case file without importing Hypothesis. No native child is launched.
See docs/research/turbo-c-testing/REVIEW.md, 2026-10-04 reconciliation.
"""
from dataclasses import replace
import hashlib
from importlib.metadata import version
import json
from pathlib import Path
import platform
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

from actions import Action, SOURCE_PIN, export_case
from app_compare import ComparisonFailure, compare_case
from bridge import BridgeFailure, SOURCE_VERSION
from generated_ascii import compile_generated_case
from model_ascii import ModelRefusal
from campaign_fixture import (CAPS, HISTORY_PACKETS, history_case, history_result,
                              readonly_case, readonly_result, request_bytes)
import campaign_ascii


class CampaignContract(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(prefix="timui-campaign-contract-")
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.helper = self.root / "helper"
        self.helper.write_bytes(b"abc")
        self.helper.chmod(0o700)
        self.evidence = self.root / "evidence"
        self.fixture = self.root / "native-child-removed"
        self.result = history_result(self.fixture)
        self.real_popen = subprocess.Popen
        launcher = mock.patch("subprocess.Popen", side_effect=AssertionError(
            "synthetic campaign contracts must not launch processes"))
        self.launcher = launcher.start()
        self.addCleanup(launcher.stop)

    def owner(self):
        return campaign_ascii.Campaign(str(self.helper), self.evidence, seed=20261004)

    def bundles(self):
        return sorted(self.evidence.glob("*/metadata.json"))

    def check_bundle(self, path, inputs, result, *, read_only=False, failure=None):
        directory = path.parent
        self.assertFalse(directory.is_relative_to(Path(result.fixture_directory)))
        self.assertFalse(Path(result.fixture_directory).exists())
        self.assertEqual((directory / "case.json").read_text(), export_case(inputs))
        packets = (HISTORY_PACKETS if not read_only else
                   (b"\x1b[1;5H\x1b[1;2C\x1b[1;2C", b"\x1b[200~X\x1b[201~"))
        self.assertEqual((directory / "request.bin").read_bytes(),
                         request_bytes(inputs.initial.text, packets, inputs.profile, read_only))
        self.assertEqual((directory / "stdout.bin").read_bytes(), result.stdout)
        self.assertEqual((directory / "stderr.bin").read_bytes(), result.stderr)
        metadata = json.loads(path.read_text())
        self.assertEqual(metadata["format"], "timui-generated-app-evidence-v1")
        self.assertEqual(metadata["seed"], 20261004)
        self.assertEqual(metadata["profile"], inputs.profile)
        self.assertIs(metadata["read_only"], read_only)
        self.assertEqual(metadata["source_version"], SOURCE_VERSION)
        self.assertEqual(metadata["python_version"], platform.python_version())
        self.assertEqual(metadata["hypothesis_version"], version("hypothesis"))
        self.assertEqual(metadata["binding_source_pin"], SOURCE_PIN)
        self.assertEqual(metadata["caps"], CAPS)
        self.assertEqual(metadata["result"], {
            "returncode": result.returncode, "cleanup_ok": result.cleanup_ok,
            "fixture_directory": result.fixture_directory,
            "initial_group_signal": result.initial_group_signal})
        if failure is None:
            self.assertIsNone(metadata["failure"])
        else:
            self.assertEqual((metadata["failure"]["step"], metadata["failure"]["field"]), failure)
            self.assertEqual(metadata["failure"]["type"], "ComparisonFailure")
        self.launcher.assert_not_called()
        return metadata

    def test_compile_bridge_compare_order_retains_exact_success_result_and_request(self):
        for profile in ("borland", "emacs"):
            self.evidence = self.root / profile
            inputs, order = history_case(profile), []
            def compile_control(case):
                order.append("compile")
                return compile_generated_case(case)
            def bridge_control(helper, initial, actions, **options):
                order.append("bridge")
                self.assertEqual(helper, str(self.helper))
                self.assertEqual(initial, b"abc")
                self.assertEqual(tuple(action.payload for action in actions), HISTORY_PACKETS)
                self.assertTrue(all((action.kind, action.frames, action.columns, action.rows)
                                    == (0, 32, 0, 0) for action in actions))
                self.assertEqual(options, {"profile": int(profile == "emacs"),
                                          "read_only": False, "timeout": 5})
                return self.result
            def compare_control(case, observations, **options):
                order.append("compare")
                self.assertIs(observations, self.result.observations)
                return compare_case(case, observations, **options)
            with mock.patch.object(campaign_ascii, "compile_generated_case", side_effect=compile_control), \
                 mock.patch.object(campaign_ascii.bridge, "run_case", side_effect=bridge_control), \
                 mock.patch.object(campaign_ascii, "compare_case", side_effect=compare_control):
                returned = self.owner().run(inputs)
            self.assertIs(returned, self.result)
            self.assertEqual(order, ["compile", "bridge", "compare"])
            self.assertEqual(len(self.bundles()), 1)
            self.check_bundle(self.bundles()[0], inputs, returned)

    def test_copied_byte_caret_revision_and_undo_state_mutations_retain_primary_failure(self):
        for step, field, value in ((2, "primary", b"ZZabc"), (2, "cursor", 3),
                                   (2, "revision", 44), (3, "state_id", 17)):
            with self.subTest(step=step, field=field):
                self.evidence = self.root / field
                observations = list(self.result.observations)
                item = observations[step]
                views = item.views
                if field in ("cursor", "revision"):
                    views = tuple(dict(view) | ({field: value} if
                                  field == "revision" or view["id"] == 200002 else {})
                                  for view in views)
                observations[step] = replace(item, views=views, **{field: value})
                result = replace(self.result, observations=tuple(observations))
                with mock.patch.object(campaign_ascii.bridge, "run_case", return_value=result), \
                     self.assertRaises(campaign_ascii.CampaignFailure) as caught:
                    self.owner().run(history_case())
                failure = caught.exception
                self.assertIs(failure.result, result)
                self.assertIsInstance(failure.failure, ComparisonFailure)
                self.assertEqual((failure.failure.step, failure.failure.field), (step, field))
                self.assertIn(str(failure.failure), str(failure))
                self.assertIsNone(failure.evidence_error)
                self.assertEqual(len(self.bundles()), 1)
                self.assertEqual(Path(failure.evidence_directory), self.bundles()[0].parent)
                self.check_bundle(self.bundles()[0], history_case(), result, failure=(step, field))

    def test_missing_observation_is_a_retained_failure_not_success(self):
        result = replace(self.result, observations=self.result.observations[:-1])
        with mock.patch.object(campaign_ascii.bridge, "run_case", return_value=result), \
             self.assertRaises(campaign_ascii.CampaignFailure) as caught:
            self.owner().run(history_case())
        self.assertIs(caught.exception.result, result)
        self.check_bundle(self.bundles()[0], history_case(), result, failure=(0, "observations"))

    def test_readonly_completed_routing_preserves_selection_bytes_and_history(self):
        for profile in ("borland", "emacs"):
            self.evidence = self.root / profile
            inputs, result = readonly_case(profile), readonly_result(self.fixture)
            with mock.patch.object(campaign_ascii.bridge, "run_case", return_value=result) as bridge:
                self.assertIs(self.owner().run(inputs, read_only=True), result)
            self.assertTrue(bridge.call_args.kwargs["read_only"])
            first, last = result.observations[0], result.observations[-1]
            self.assertTrue(all(item.status == 0 for item in result.observations))
            self.assertEqual(last.accepted_actions, 2)
            self.assertEqual((last.primary, last.cursor, last.anchor), (b"abc", 2, 0))
            self.assertEqual((last.revision, last.state_id, last.history_bytes),
                             (first.revision, first.state_id, first.history_bytes))
            self.check_bundle(self.bundles()[0], inputs, result, read_only=True)
            # Completed routing cannot prove acceptance of the requested edit.
            self.evidence = self.root / (profile + "-wrong-writable")
            with mock.patch.object(campaign_ascii.bridge, "run_case", return_value=result), \
                 self.assertRaises(campaign_ascii.CampaignFailure) as caught:
                self.owner().run(inputs)
            self.assertEqual((caught.exception.failure.step, caught.exception.failure.field), (2, "primary"))

    def test_invalid_case_and_writable_history_in_readonly_mode_refuse_before_bridge(self):
        inputs = history_case()
        stale = replace(inputs.actions[0].target, revision=10)
        bad = replace(inputs, actions=(Action("insert", stale, (b"X",)),))
        with mock.patch.object(campaign_ascii.bridge, "run_case") as bridge:
            owner = self.owner()
            for case, read_only in ((bad, False), (inputs, True)):
                with self.assertRaises(ModelRefusal):
                    owner.run(case, read_only=read_only)
            bridge.assert_not_called()
        self.assertEqual(self.bundles(), [])

    def test_helper_hash_is_measured_before_each_launch_separate_from_binding_tag(self):
        def bridge_control(*args, **options):
            self.helper.write_bytes(b"abd")
            return self.result
        with mock.patch.object(campaign_ascii.bridge, "run_case", side_effect=bridge_control):
            owner = self.owner()
            owner.run(history_case())
            first = self.bundles()[0]
            owner.run(history_case())
        bundles = self.bundles()
        self.assertEqual(len(bundles), 2)
        second = (set(bundles) - {first}).pop()
        identities = [json.loads(path.read_text())["helper"] for path in (first, second)]
        self.assertEqual(identities, [
            {"path": str(self.helper.resolve()), "size": 3, "sha256": hashlib.sha256(data).hexdigest()}
            for data in (b"abc", b"abd")])
        self.assertTrue(all(identity["sha256"] != SOURCE_PIN for identity in identities))
        self.assertNotEqual(bundles[0].parent, bundles[1].parent)

    def test_bridge_failure_keeps_raw_partial_response_and_request_evidence(self):
        failure = BridgeFailure("timeout", b"partial\x00response", b"raw\xfferror", -9,
                                str(self.fixture), "sent")
        with mock.patch.object(campaign_ascii.bridge, "run_case", side_effect=failure), \
             self.assertRaises(campaign_ascii.CampaignFailure) as caught:
            self.owner().run(history_case())
        self.assertIs(caught.exception.failure, failure)
        self.assertIsNone(caught.exception.result)
        directory = Path(caught.exception.evidence_directory)
        self.assertEqual((directory / "stdout.bin").read_bytes(), failure.stdout)
        self.assertEqual((directory / "stderr.bin").read_bytes(), failure.stderr)
        self.assertEqual((directory / "request.bin").read_bytes(), request_bytes(b"abc", HISTORY_PACKETS))
        metadata = json.loads((directory / "metadata.json").read_text())
        self.assertEqual(metadata["failure"]["type"], "BridgeFailure")
        self.assertEqual(metadata["failure"]["kind"], "timeout")

    def test_evidence_write_failure_stays_visible_and_keeps_result_and_primary_mismatch(self):
        for mismatch in (False, True):
            self.evidence = self.root / str(mismatch)
            result = self.result
            if mismatch:
                observations = list(result.observations)
                observations[2] = replace(observations[2], primary=b"ZZabc")
                result = replace(result, observations=tuple(observations))
            def block_evidence(*args, **options):
                if self.evidence.exists():
                    shutil.rmtree(self.evidence)
                self.evidence.write_bytes(b"owned write fault")
                return result
            with mock.patch.object(campaign_ascii.bridge, "run_case", side_effect=block_evidence), \
                 self.assertRaises(campaign_ascii.CampaignFailure) as caught:
                self.owner().run(history_case())
            self.assertIs(caught.exception.result, result)
            self.assertIsInstance(caught.exception.evidence_error, OSError)
            self.assertIn(str(caught.exception.evidence_error), str(caught.exception))
            if mismatch:
                self.assertIsInstance(caught.exception.failure, ComparisonFailure)
                self.assertEqual((caught.exception.failure.step, caught.exception.failure.field), (2, "primary"))

    def test_launch_cap_counts_successes_and_failed_attempts_with_no_sixty_fifth_launch(self):
        for failed in (False, True):
            self.evidence = self.root / str(failed)
            failure = BridgeFailure("process", b"", b"failure", 3, str(self.fixture), "sent")
            with mock.patch.object(campaign_ascii.bridge, "run_case", return_value=self.result,
                                   side_effect=failure if failed else None) as bridge:
                owner = self.owner()
                for _ in range(64):
                    if failed:
                        with self.assertRaises(campaign_ascii.CampaignFailure):
                            owner.run(history_case())
                    else:
                        self.assertIs(owner.run(history_case()), self.result)
                with self.assertRaises(ModelRefusal):
                    owner.run(history_case())
                self.assertEqual(bridge.call_count, 64)

    def test_campaign_deadline_allows_timely_run_and_refuses_expired_prelaunch(self):
        now = [0.0]
        with mock.patch.object(campaign_ascii.time, "monotonic", side_effect=lambda: now[0]), \
             mock.patch.object(campaign_ascii.bridge, "run_case", return_value=self.result) as bridge:
            owner = self.owner()
            now[0] = 299.999
            self.assertIs(owner.run(history_case()), self.result)
            self.assertTrue(0 < bridge.call_args.kwargs["timeout"] <= 300.0 - now[0])
            now[0] = 300.0
            with self.assertRaises(TimeoutError):
                owner.run(history_case())
            self.assertEqual(bridge.call_count, 1)

    def test_final_bridge_result_crossing_campaign_deadline_cannot_report_success(self):
        now = [0.0]
        def late_bridge(*args, **options):
            now[0] = 300.0
            return self.result
        with mock.patch.object(campaign_ascii.time, "monotonic", side_effect=lambda: now[0]), \
             mock.patch.object(campaign_ascii.bridge, "run_case", side_effect=late_bridge), \
             self.assertRaises(campaign_ascii.CampaignFailure) as caught:
            self.owner().run(history_case())
        self.assertIs(caught.exception.result, self.result)
        self.assertIsInstance(caught.exception.failure, TimeoutError)
        metadata = json.loads(self.bundles()[0].read_text())
        self.assertEqual(metadata["failure"]["type"], "TimeoutError")

    def test_concrete_replay_imports_no_hypothesis_and_uses_fresh_loaded_case(self):
        case_file = self.root / "case.json"
        inputs = history_case("emacs")
        case_file.write_text(export_case(inputs))
        with mock.patch.object(campaign_ascii.bridge, "run_case", return_value=self.result), \
             mock.patch.object(campaign_ascii, "compare_case", wraps=compare_case) as compare:
            returned = campaign_ascii.replay_generated_case(str(self.helper), case_file, self.evidence)
        self.assertIs(returned, self.result)
        loaded = compare.call_args.args[0]
        self.assertIsNot(loaded.initial, inputs.initial)
        self.assertEqual(export_case(loaded), export_case(inputs))
        self.check_bundle(self.bundles()[0], loaded, returned)
        # A fresh interpreter blocks Hypothesis before loading any lane
        # dependency, so cached imports cannot conceal an eager dependency.
        probe = Path(__file__).with_name("replay_without_hypothesis.py")
        with mock.patch("subprocess.Popen", self.real_popen):
            completed = subprocess.run([sys.executable, "-B", str(probe), str(self.helper),
                                        str(case_file), str(self.root / "fresh-evidence")],
                                       capture_output=True, timeout=5, check=False)
        self.assertEqual(completed.returncode, 0, completed.stderr.decode("utf-8", errors="replace"))
        self.assertEqual(completed.stdout, b"concrete replay retained result without Hypothesis\n")

    def test_malformed_replay_and_invalid_helper_or_seed_refuse_without_launch(self):
        case_file = self.root / "bad.json"
        case_file.write_text('{"format":"wrong-version"}')
        with mock.patch.object(campaign_ascii.bridge, "run_case") as bridge:
            with self.assertRaises(ValueError):
                campaign_ascii.replay_generated_case(str(self.helper), case_file, self.evidence)
            for helper, seed in (("relative-helper", 20261004), (None, 20261004),
                                 (str(self.helper), True), (str(self.helper), -1)):
                with self.assertRaises(ValueError):
                    campaign_ascii.Campaign(helper, self.evidence, seed=seed)
            bridge.assert_not_called()
        self.launcher.assert_not_called()


if __name__ == "__main__":
    unittest.main()
