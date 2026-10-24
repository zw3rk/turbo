#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Demand bounded orchestration before adding run_ascii.py.

run_campaign(helper, evidence_root) returns forty existing Results from one
Campaign(seed=20261004). Construct that owner before collecting sixteen
generation-only cases per profile, then execute all thirty-two writable cases
and four authored (Case, read_only) controls per profile. authored_cases(profile)
returns those controls. main(argv) requires --backend real-app, --helper and
--evidence-dir. Synthetic controls launch no process. Full D03 stays open.
See docs/research/turbo-c-testing/REVIEW.md, 2026-10-04 reconciliation.
"""
from collections import Counter
from dataclasses import replace
import io
import json
from pathlib import Path
import tempfile
from types import MappingProxyType
import unittest
from unittest import mock

from hypothesis import Phase, seed, settings

from actions import Action, Target, export_case
from app_compare import ComparisonFailure, compare_case, compile_case
from bridge import Result
from campaign_ascii import Campaign, CampaignFailure
from campaign_fixture import copied, request_bytes
import campaign_ascii
from generated_ascii import compile_generated_case
from model_ascii import ModelRefusal
from run_fixture import SPECS, concrete, control_result, generated_control
import run_ascii


class RunContract(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(prefix="timui-campaign-run-contract-")
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.helper = self.root / "helper"
        self.helper.write_bytes(b"synthetic helper identity")
        self.helper.chmod(0o700)
        self.evidence = self.root / "evidence"
        launch = mock.patch("subprocess.Popen", side_effect=AssertionError(
            "runner contracts must not launch a process"))
        self.launch = launch.start()
        self.addCleanup(launch.stop)

    def test_fixed_seed_settings_collect_all_cases_before_one_shared_owner_executes(self):
        serialized_runs = []
        for repeat in range(2):
            events, owners, calls, results, draws = [], [], [], [], []

            class Owner:
                def __init__(owner, helper, evidence_root, seed=20261004):
                    self.assertEqual((helper, evidence_root, seed),
                                     (str(self.helper), self.evidence, 20261004))
                    events.append("owner")
                    owners.append(owner)

                def run(owner, case, read_only=False):
                    self.assertEqual(events, ["owner", "borland", "emacs"])
                    for profile in ("borland", "emacs"):
                        self.assertGreaterEqual(draws.count(profile), 16,
                                                "collect all profiles before execution")
                    self.assertIs(owner, owners[0])
                    compile_generated_case(case)
                    compile_case(case, read_only=read_only)
                    calls.append((case, read_only))
                    result = object()
                    results.append(result)
                    return result

            def strategy(profile="borland"):
                self.assertTrue(owners, "the 300s owner must exist before generation")
                self.assertEqual(len(owners), 1)
                events.append(profile)
                def observed(case):
                    draws.append(profile)
                    return case
                return generated_control(profile).map(observed)

            with mock.patch.object(run_ascii, "Campaign", Owner), \
                    mock.patch.object(run_ascii, "generated_cases", side_effect=strategy), \
                    mock.patch.object(run_ascii, "settings", wraps=settings) as configured, \
                    mock.patch.object(run_ascii, "seed", wraps=seed) as seeded:
                returned = run_ascii.run_campaign(str(self.helper), self.evidence)
            self.assertIs(type(returned), tuple)
            self.assertEqual(returned, tuple(results))
            self.assertEqual(len(owners), 1)
            self.assertEqual(len(calls), 40)
            self.assertLess(len(calls), 64)
            self.assertEqual(Counter(case.profile for case, _ in calls),
                             {"borland": 20, "emacs": 20})
            generated, authored = calls[:32], calls[32:]
            self.assertEqual(Counter(case.profile for case, _ in generated),
                             {"borland": 16, "emacs": 16})
            self.assertTrue(all(not read_only for _, read_only in generated))
            self.assertEqual(Counter((case.profile, read_only) for case, read_only in authored),
                             {("borland", False): 3, ("borland", True): 1,
                              ("emacs", False): 3, ("emacs", True): 1})
            self.assertEqual([(case.profile, case.initial.text,
                               tuple((action.kind, action.parameters) for action in case.actions),
                               read_only) for case, read_only in authored],
                             [(profile, text, steps, index == 3)
                              for profile in ("borland", "emacs")
                              for index, (text, steps) in enumerate(SPECS)])
            for configured_call in configured.call_args_list:
                self.assertEqual(configured_call.kwargs["max_examples"], 16)
                self.assertIsNone(configured_call.kwargs["database"])
                self.assertIsNone(configured_call.kwargs["deadline"])
                self.assertEqual(configured_call.kwargs["phases"], (Phase.generate,))
            self.assertTrue(configured.call_count)
            self.assertTrue(seeded.call_count)
            self.assertTrue(all(call.args == (20261004,) for call in seeded.call_args_list))
            serialized_runs.append(tuple((export_case(case), read_only) for case, read_only in calls))
        self.assertEqual(serialized_runs[0], serialized_runs[1])
        self.launch.assert_not_called()

    def test_authored_controls_pin_multiline_clamping_separate_undo_branch_and_readonly(self):
        for profile in ("borland", "emacs"):
            controls = run_ascii.authored_cases(profile)
            self.assertIs(type(controls), tuple)
            self.assertEqual(len(controls), 4)
            for index, (case, read_only) in enumerate(controls):
                self.assertIs(read_only, index == 3)
                self.assertEqual(case.profile, profile)
                self.assertEqual(case.initial.text, SPECS[index][0])
                self.assertEqual(tuple((action.kind, action.parameters) for action in case.actions),
                                 SPECS[index][1])
                compile_generated_case(case)
                result = control_result(index, self.root / "removed-native-fixture")
                final = compare_case(case, result.observations, read_only=read_only)
                expected = ((b"X\nY\nb", 3, 3), (b"abX\n", 0, 0),
                            (b"XaZb", 3, 3), (b"abc", 2, 0))[index]
                self.assertEqual((final.text, final.cursor, final.anchor), expected)
                if index == 2:
                    self.assertTrue(final.can_undo)
                    self.assertFalse(final.can_redo)
                    disabled = Action("redo", Target.current(final))
                    with self.assertRaises(ModelRefusal):
                        compile_generated_case(replace(case, actions=case.actions + (disabled,)))
                if index == 3:
                    first, last = result.observations[0], result.observations[-1]
                    self.assertEqual((last.revision, last.state_id, last.history_bytes),
                                     (first.revision, first.state_id, first.history_bytes))
                    self.assertTrue(all(item.status == 0 for item in result.observations))
                    self.assertFalse(final.can_undo or final.can_redo or final.dirty)
            # Paired bad copied controls fail at the intended semantic field.
            for index, step, field in ((0, 4, "cursor"), (1, 3, "primary"),
                                       (2, 4, "can_redo"), (3, 2, "primary")):
                case, read_only = controls[index]
                bad = list(control_result(index, self.root / "removed").observations)
                if field == "cursor":
                    item = bad[step]
                    views = tuple(MappingProxyType(dict(view) | {"cursor": 2, "anchor": 2})
                                  if view["id"] == item.fields["focus"] else view
                                  for view in item.views)
                    bad[step] = replace(item, cursor=2, anchor=2, views=views)
                elif field == "can_redo":
                    bad[step] = replace(bad[step], can_redo=True)
                else:
                    bad[step] = replace(bad[step], primary=b"abX\n" if index == 1 else b"Xbc")
                with self.assertRaises(ComparisonFailure) as caught:
                    compare_case(case, bad, read_only=read_only)
                self.assertEqual((caught.exception.step, caught.exception.field), (step, field))
        for invalid in ("vim", "", None, True):
            with self.assertRaises(ModelRefusal):
                run_ascii.authored_cases(invalid)
        self.launch.assert_not_called()

    def test_short_excess_or_wrong_profile_generation_refuses_before_any_campaign_run(self):
        for count, profile in ((1, "borland"), (17, "borland"), (16, "emacs")):
            owner = mock.Mock()
            case = concrete(b"ab", (("navigate", ("right", False, 1)),), profile)

            def examples(*strategies, **named):
                def decorate(function):
                    def run():
                        for _ in range(count):
                            function(case)
                    return run
                return decorate

            with self.subTest(count=count, profile=profile), \
                    mock.patch.object(run_ascii, "Campaign", return_value=owner), \
                    mock.patch.object(run_ascii, "given", side_effect=examples), \
                    mock.patch.object(run_ascii, "settings", side_effect=lambda **options: lambda f: f), \
                    mock.patch.object(run_ascii, "seed", side_effect=lambda value: lambda f: f):
                with self.assertRaises(ModelRefusal):
                    run_ascii.run_campaign(str(self.helper), self.evidence)
            owner.run.assert_not_called()
        self.launch.assert_not_called()

    def test_primary_campaign_failure_is_not_rerun_or_replaced(self):
        result = control_result(0, self.root / "removed")
        primary = ComparisonFailure(4, "cursor", "authored clamp mismatch")
        failure = CampaignFailure(result, primary, None, self.evidence / "retained")
        owner = mock.Mock()
        owner.run.side_effect = failure
        with mock.patch.object(run_ascii, "Campaign", return_value=owner), \
                mock.patch.object(run_ascii, "generated_cases", side_effect=generated_control):
            with self.assertRaises(CampaignFailure) as caught:
                run_ascii.run_campaign(str(self.helper), self.evidence)
        self.assertIs(caught.exception, failure)
        self.assertIs(caught.exception.result, result)
        self.assertIs(caught.exception.failure, primary)
        self.assertEqual(owner.run.call_count, 1)
        self.launch.assert_not_called()

    def test_real_wrapper_retains_independent_mismatch_result_and_exact_evidence(self):
        captured = []

        def bridge_control(helper, initial, actions, **options):
            self.assertEqual(helper, str(self.helper))
            self.assertEqual(tuple(action.payload for action in actions), (b"\x1b[C",))
            self.assertEqual((options["profile"], options["read_only"]), (0, False))
            self.assertEqual((actions[0].kind, actions[0].frames), (0, 32))
            # The good caret is 1. A completed route with caret 0 must fail.
            result = Result((copied(0, initial), copied(1, initial)), True,
                            b'{"synthetic":"completed wrong caret"}\n', b"raw\x00\xff", 0,
                            str(self.root / "native-fixture-already-removed"), "sent")
            captured.append((initial, result))
            return result

        with mock.patch.object(run_ascii, "Campaign", Campaign), \
                mock.patch.object(run_ascii, "generated_cases", side_effect=generated_control), \
                mock.patch.object(campaign_ascii.bridge, "run_case", side_effect=bridge_control) as bridge:
            with self.assertRaises(CampaignFailure) as caught:
                run_ascii.run_campaign(str(self.helper), self.evidence)
        self.assertEqual(bridge.call_count, 1)
        initial, result = captured[0]
        self.assertIs(caught.exception.result, result)
        self.assertEqual((caught.exception.failure.step, caught.exception.failure.field), (1, "cursor"))
        directory = Path(caught.exception.evidence_directory)
        self.assertFalse(directory.is_relative_to(Path(result.fixture_directory)))
        self.assertFalse(Path(result.fixture_directory).exists())
        self.assertEqual((directory / "request.bin").read_bytes(), request_bytes(initial, (b"\x1b[C",)))
        self.assertEqual((directory / "stdout.bin").read_bytes(), result.stdout)
        self.assertEqual((directory / "stderr.bin").read_bytes(), result.stderr)
        metadata = json.loads((directory / "metadata.json").read_text())
        self.assertEqual((metadata["seed"], metadata["profile"], metadata["failure"]["step"],
                          metadata["failure"]["field"]), (20261004, "borland", 1, "cursor"))
        self.launch.assert_not_called()

    def test_explicit_real_app_cli_and_invalid_inputs_preserve_visible_failure(self):
        argv = ["--backend", "real-app", "--helper", str(self.helper),
                "--evidence-dir", str(self.evidence)]
        with mock.patch.object(run_ascii, "run_campaign", return_value=(object(),) * 40) as run:
            self.assertEqual(run_ascii.main(argv), 0)
        run.assert_called_once_with(str(self.helper), str(self.evidence))
        for invalid in ([], argv[2:], ["--backend", "model"] + argv[2:],
                        argv[:4], ["--backend", "real-app", "--evidence-dir", str(self.evidence)]):
            with mock.patch.object(run_ascii, "run_campaign") as run, mock.patch("sys.stderr", io.StringIO()):
                with self.assertRaises(SystemExit) as caught:
                    run_ascii.main(invalid)
            self.assertEqual(caught.exception.code, 2)
            run.assert_not_called()
        for helper in ("relative-helper", "", None, True):
            with mock.patch.object(run_ascii, "Campaign", Campaign), \
                    mock.patch.object(run_ascii, "generated_cases") as generate:
                with self.assertRaises(ModelRefusal):
                    run_ascii.run_campaign(helper, self.evidence)
            generate.assert_not_called()
        failure = CampaignFailure(None, RuntimeError("original bridge failure"), None,
                                  self.evidence / "retained")
        with mock.patch.object(run_ascii, "run_campaign", side_effect=failure) as run, \
                mock.patch("sys.stderr", io.StringIO()) as stderr:
            self.assertEqual(run_ascii.main(argv), 1)
        run.assert_called_once()
        self.assertIn("original bridge failure", stderr.getvalue())
        self.assertIn(str(self.evidence / "retained"), stderr.getvalue())
        self.launch.assert_not_called()


if __name__ == "__main__":
    unittest.main()
