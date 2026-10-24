#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Demand the reconciled first generated D03 unit before implementation.

Contract: generated_cases(profile="borland") returns a Hypothesis strategy of
fresh existing Case values. compile_generated_case(Case) validates the narrow
slice and returns the existing compiler's tuple of packets, without launching.
See docs/research/turbo-c-testing/REVIEW.md, 2026-10-04 reconciliation.
No actual-app, campaign, evidence writer or new replay format is tested here.
"""
from dataclasses import replace
import json
import unittest
from unittest import mock

from hypothesis import Phase, given, seed, settings

from actions import (Action, Budget, Case, SOURCE_PIN, Target, apply_action,
                     export_case, load_case, replay_case)
from app_compare import compile_case
from model_ascii import Document, ModelRefusal
from generated_ascii import compile_generated_case, generated_cases


KINDS = {"insert", "select", "navigate", "undo", "redo"}
DIRECTIONS = {"left", "right", "home", "end", "document_start", "document_end"}
BUDGET = Budget(max_actions=12, max_document_bytes=48, max_payload_bytes=8,
                max_input_bytes=32, max_navigation=3)


def concrete_case(text, steps, profile="borland", budget=BUDGET):
    """Author current model targets; this is independent test data construction."""
    initial = Document.create(text, document_id=7, generation=3,
                              revision=11, state_id=23,
                              max_bytes=budget.max_document_bytes)
    document, actions = initial, []
    for kind, parameters in steps:
        action = Action(kind, Target.current(document), parameters)
        actions.append(action)
        document = apply_action(document, action, budget)
    return Case(initial, tuple(actions), budget, profile)


class GeneratedContract(unittest.TestCase):
    def setUp(self):
        launch = mock.patch("subprocess.Popen", side_effect=AssertionError(
            "generation/validation contracts must not launch a process"))
        self.launch = launch.start()
        self.addCleanup(launch.stop)

    def refuse(self, inputs):
        before = inputs.initial.snapshot() if type(inputs) is Case else None
        with self.assertRaises(ModelRefusal):
            compile_generated_case(inputs)
        if before is not None:
            self.assertEqual(inputs.initial.snapshot(), before)
        self.launch.assert_not_called()

    def check_case(self, inputs):
        self.assertIs(type(inputs), Case)
        initial_snapshot = inputs.initial.snapshot()
        self.assertIs(type(inputs.actions), tuple)
        self.assertTrue(1 <= len(inputs.actions) <= 12)
        self.assertLessEqual(len(inputs.initial.text), 16)
        self.assertEqual((inputs.initial.cursor, inputs.initial.anchor,
                          inputs.initial.clipboard, inputs.initial.preferred_column),
                         (0, 0, b"", None))
        self.assertFalse(inputs.initial.dirty or inputs.initial.can_undo or inputs.initial.can_redo)
        self.assertLessEqual(inputs.budget.max_actions, 12)
        self.assertLessEqual(inputs.budget.max_document_bytes, 48)
        self.assertLessEqual(inputs.budget.max_payload_bytes, 8)
        self.assertLessEqual(inputs.budget.max_input_bytes, 32)
        self.assertLessEqual(inputs.budget.max_navigation, 3)
        document, inserted = inputs.initial, 0
        for index, action in enumerate(inputs.actions):
            self.assertIs(type(action), Action)
            self.assertEqual(action.target, Target.current(document), "step %d" % (index + 1))
            self.assertIn(action.kind, KINDS)
            self.assertIs(type(action.parameters), tuple)
            if action.kind == "insert":
                payload = action.parameters[0]
                self.assertIs(type(payload), bytes)
                self.assertTrue(1 <= len(payload) <= 8)
                self.assertTrue(all(byte == 10 or 32 <= byte <= 126 for byte in payload))
                start, end = document.selection
                self.assertNotEqual(payload, document.text[start:end])
                inserted += len(payload)
                self.assertLessEqual(inserted, 32)
            elif action.kind == "navigate":
                direction, extend, count = action.parameters
                self.assertIn(direction, DIRECTIONS)
                self.assertIs(type(extend), bool)
                self.assertIs(type(count), int)
                self.assertTrue(1 <= count <= 3)
            elif action.kind == "undo":
                self.assertTrue(document.can_undo)
            elif action.kind == "redo":
                self.assertTrue(document.can_redo)
            document = apply_action(document, action, inputs.budget)
            self.assertLessEqual(len(document.text), 48)
            self.assertTrue(0 <= document.cursor <= len(document.text))
            self.assertTrue(0 <= document.anchor <= len(document.text))
        packets = compile_generated_case(inputs)
        self.assertIs(type(packets), tuple)
        self.assertEqual(packets, compile_case(inputs))
        self.assertEqual(len(packets), len(inputs.actions))
        self.assertTrue(all(type(packet) is bytes and len(packet) <= 1024 for packet in packets))
        self.assertLessEqual(sum(map(len, packets)), 8192)
        raw = export_case(inputs)
        loaded = load_case(raw)
        self.assertEqual(export_case(loaded), raw)
        self.assertEqual(compile_generated_case(loaded), packets)
        replayed = replay_case(loaded)
        for field in ("text", "cursor", "anchor", "clipboard", "document_id",
                      "generation", "revision", "state_id", "preferred_column",
                      "dirty", "can_undo", "can_redo"):
            self.assertEqual(getattr(replayed, field), getattr(document, field), field)
        self.assertIsNot(loaded.initial._origin, inputs.initial._origin)
        self.assertEqual(inputs.initial.snapshot(), initial_snapshot)
        self.launch.assert_not_called()
        return document, packets

    @seed(20261004)
    @settings(max_examples=16, database=None, deadline=None, phases=(Phase.generate,))
    @given(generated_cases())
    def test_generated_histories_have_current_targets_and_exact_roundtrips(self, inputs):
        self.assertEqual(inputs.profile, "borland")
        for profile in ("borland", "emacs"):
            self.check_case(replace(inputs, profile=profile))

    @seed(20261004)
    @settings(max_examples=16, database=None, deadline=None, phases=(Phase.generate,))
    @given(generated_cases(profile="emacs"))
    def test_explicit_emacs_strategy_keeps_the_requested_profile(self, inputs):
        self.assertEqual(inputs.profile, "emacs")
        self.check_case(inputs)

    def test_five_actions_separate_paste_history_and_caret_clamping(self):
        for profile in ("borland", "emacs"):
            with self.subTest(profile=profile):
                separate = concrete_case(b"", (("insert", (b"ab",)),
                    ("insert", (b"X\n",)), ("undo", ()), ("undo", ()),
                    ("redo", ()), ("redo", ())), profile)
                final, packets = self.check_case(separate)
                self.assertEqual((final.text, final.cursor, final.anchor), (b"abX\n", 0, 0))
                self.assertEqual(packets, (b"\x1b[200~ab\x1b[201~",
                    b"\x1b[200~X\n\x1b[201~", b"\x1b[23~", b"\x1b[23~",
                    b"\x1b[24~", b"\x1b[24~"))
                selected = concrete_case(b"a\nb", (("select", (0, 1)),
                    ("insert", (b"X\nY",)), ("navigate", ("document_end", False, 1)),
                    ("undo", ()), ("redo", ())), profile)
                final, _ = self.check_case(selected)
                self.assertEqual((final.text, final.cursor, final.anchor), (b"X\nY\nb", 3, 3))
                self.assertEqual(final.revision, selected.initial.revision + 3)

    def test_branch_edit_invalidates_redo_but_absent_history_is_refused(self):
        inputs = concrete_case(b"ab", (("insert", (b"X",)), ("insert", (b"Y",)),
            ("undo", ()), ("insert", (b"Z",))))
        final, _ = self.check_case(inputs)
        self.assertEqual((final.text, final.cursor, final.anchor), (b"XaZb", 3, 3))
        self.assertTrue(final.can_undo)
        self.assertFalse(final.can_redo)
        disabled = Action("redo", Target.current(final))
        self.refuse(replace(inputs, actions=inputs.actions + (disabled,)))
        base = concrete_case(b"", (("navigate", ("left", False, 1)),))
        for kind in ("undo", "redo"):
            with self.subTest(kind=kind):
                self.refuse(replace(base, actions=(Action(kind, Target.current(base.initial)),)))

    def test_six_navigation_directions_and_extension_compile_in_both_profiles(self):
        finals = {"left": "D", "right": "C", "home": "H", "end": "F"}
        emacs = {"left": "b", "right": "f", "home": "a", "end": "e"}
        for profile in ("borland", "emacs"):
            for direction in sorted(DIRECTIONS):
                for extend in (False, True):
                    with self.subTest(profile=profile, direction=direction, extend=extend):
                        inputs = concrete_case(b"a\nb", (("navigate", (direction, extend, 3)),), profile)
                        _, packets = self.check_case(inputs)
                        if direction in ("document_start", "document_end"):
                            key = f"\x1b[1;{6 if extend else 5}{'H' if direction == 'document_start' else 'F'}".encode()
                        elif profile == "emacs":
                            letter = emacs[direction]
                            key = (f"\x1b[{ord(letter)};6u".encode() if extend
                                   else bytes((ord(letter) - ord('a') + 1,)))
                        else:
                            key = f"\x1b[{'1;2' if extend else ''}{finals[direction]}".encode()
                        self.assertEqual(packets, (key * 3,))
        base = concrete_case(b"a\nb", (("navigate", ("left", False, 1)),))
        for direction in ("up", "down", "word_left", "page_down"):
            self.refuse(replace(base, actions=(Action("navigate", Target.current(base.initial),
                                                      (direction, False, 1)),)))

    def test_maximum_content_and_action_boundaries_pass_and_excess_fails(self):
        full = concrete_case(b"a" * 16, (("insert", (b"X" * 8,)),) * 4)
        final, _ = self.check_case(full)
        self.assertEqual(len(final.text), 48)
        maximum = concrete_case(b"", (("navigate", ("left", False, 3)),) * 12)
        self.check_case(maximum)
        self.refuse(replace(maximum, actions=maximum.actions + (maximum.actions[-1],)))
        self.refuse(replace(maximum, actions=()))
        initial = Document.create(b"a" * 17, max_bytes=48)
        self.refuse(Case(initial, (Action("navigate", Target.current(initial),
                                          ("left", False, 1)),), BUDGET, "borland"))
        excess = concrete_case(b"", (("insert", (b"X" * 8,)),) * 4 + (("insert", (b"Y",)),))
        self.refuse(excess)
        base = concrete_case(b"", (("insert", (b"X",)),))
        self.refuse(replace(base, actions=(Action("insert", Target.current(base.initial), (b"X" * 9,)),)))
        for changes in ({"max_actions": 13}, {"max_document_bytes": 49},
                        {"max_payload_bytes": 9}, {"max_input_bytes": 33},
                        {"max_navigation": 4}):
            self.refuse(replace(base, budget=replace(BUDGET, **changes)))

    def test_stale_targets_and_malformed_parameters_preserve_initial_state(self):
        base = concrete_case(b"abc", (("insert", (b"X",)),))
        current = Target.current(base.initial)
        for target in (replace(current, document_id=8), replace(current, generation=2),
                       replace(current, revision=10), replace(current, revision=True), None):
            self.refuse(replace(base, actions=(Action("insert", target, (b"X",)),)))
        for kind, parameters in (("insert", ("X",)), ("insert", (bytearray(b"X"),)),
            ("insert", []), ("insert", ()), ("select", (-1, 0)), ("select", (0, 4)),
            ("select", (True, 0)), ("navigate", ("left", False, 0)),
            ("navigate", ("left", False, 4)), ("navigate", ("left", 1, 1)),
            ("navigate", ("left", False, True)), ("undo", (1,)), (True, ())):
            with self.subTest(kind=kind, parameters=parameters):
                self.refuse(replace(base, actions=(Action(kind, current, parameters),)))
        for inputs in (None, {}, replace(base, actions=list(base.actions)),
                       replace(base, actions=(None,)), replace(base, budget=None)):
            self.refuse(inputs)

    def test_empty_identical_non_ascii_and_out_of_slice_actions_are_refused(self):
        base = concrete_case(b"abc", (("insert", (b"X",)),))
        target = Target.current(base.initial)
        for payload in (b"", b"\0", b"\t", b"\r", b"\xc3\xa9"):
            self.refuse(replace(base, actions=(Action("insert", target, (payload,)),)))
        identical = concrete_case(b"abc", (("select", (0, 2)), ("insert", (b"ab",))))
        self.refuse(identical)
        for kind in ("copy", "cut", "paste", "delete_forward", "backspace",
                     "run", "save", "unknown"):
            self.refuse(replace(base, actions=(Action(kind, target),)))

    def test_fresh_initial_view_history_and_supported_profiles_are_required(self):
        base = concrete_case(b"abc", (("navigate", ("right", False, 1)),))
        self.check_case(base)
        for initial in (base.initial.select(0, 1), base.initial.insert(b"X"),
                        replace(base.initial, clipboard=b"X"),
                        replace(base.initial, preferred_column=1)):
            self.refuse(replace(base, initial=initial))
        for profile in (None, True, "prepared-shortcuts", "unknown"):
            with self.subTest(profile=profile), self.assertRaises(ModelRefusal):
                generated_cases(profile=profile)
            self.refuse(replace(base, profile=profile))

    def test_existing_json_binding_tag_is_preserved_and_bad_loaded_cases_are_refused(self):
        inputs = concrete_case(b"abc", (("select", (1, 3)), ("insert", (b"X\n",))))
        _, packets = self.check_case(inputs)
        raw = export_case(inputs)
        record = json.loads(raw)
        self.assertEqual(record["format"], "timui-ascii-model-actions-v1")
        self.assertEqual(record["source_pin"], SOURCE_PIN)
        self.assertEqual(SOURCE_PIN, "cce5d4ccae5d6a64d84be8a30701c459e24f7dfa")
        self.assertEqual(record["actions"][1]["parameters"], ["580a"])
        self.assertEqual(compile_generated_case(load_case(raw)), packets)
        for field, value in (("kind", "copy"), ("parameters", [""])):
            bad = json.loads(raw)
            bad["actions"][1][field] = value
            self.refuse(load_case(json.dumps(bad)))
        bad = json.loads(raw)
        bad["actions"][1]["target"]["revision"] -= 1
        self.refuse(load_case(json.dumps(bad)))


if __name__ == "__main__":
    unittest.main()
