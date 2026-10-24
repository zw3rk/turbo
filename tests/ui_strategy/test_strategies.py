#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Paired valid/refused D02 strategies, using the actual locked Hypothesis."""
from dataclasses import replace
import unittest

import hypothesis
from hypothesis import given, settings, strategies as st

from model_ascii import Document, ModelRefusal
from actions import Budget, Case, Target, apply_action, export_case, load_case, replay_case
from strategies import (available_actions, identity_refusals, range_refusals,
                        valid_actions, valid_cases)

settings.register_profile("timui_strategy", max_examples=80, deadline=None,
                          database=None, derandomize=True)
settings.load_profile("timui_strategy")
BUDGET = Budget(max_actions=16, max_document_bytes=48, max_payload_bytes=8,
                max_input_bytes=32, max_identity=1024, max_navigation=8)


class GeneratedActions(unittest.TestCase):
    def test_actual_hypothesis_version(self):
        self.assertEqual(hypothesis.__version__, "6.151.10")

    @given(valid_cases(BUDGET, profile="borland"))
    def test_valid_actions_have_current_preconditions_and_bounded_replay(self, case):
        self.assertLessEqual(len(case.actions), BUDGET.max_actions)
        self.assertLessEqual(sum(len(action.parameters[0]) for action in case.actions
                                 if action.kind == "insert"), BUDGET.max_input_bytes)
        document = case.initial
        for action in case.actions:
            self.assertEqual(action.target, Target.current(document))
            self.assertIn(action.kind, available_actions(document, case.budget))
            document = apply_action(document, action, case.budget)
            self.assertLessEqual(len(document.text), BUDGET.max_document_bytes)
            self.assertTrue(0 <= document.cursor <= len(document.text))
            self.assertTrue(0 <= document.anchor <= len(document.text))
        loaded = load_case(export_case(case))
        self.assertEqual(export_case(loaded), export_case(case))
        self.assertEqual(replay_case(loaded).text, document.text)
        self.assertIsNot(loaded.initial._origin, case.initial._origin)

    @given(valid_cases(BUDGET, profile="emacs"))
    def test_emacs_cases_are_concrete_model_histories(self, case):
        self.assertEqual(case.profile, "emacs")
        self.assertEqual(replay_case(load_case(export_case(case))).text,
                         replay_case(case).text)

    @given(st.data())
    def test_each_enabled_rule_is_drawable_without_filtering(self, data):
        document = Document.create(b"ab\ncd", document_id=7, generation=3,
                                   revision=11, state_id=23, max_bytes=48)
        selected = document.select(1, 4).copy()
        edited = selected.insert(b"X")
        undone = edited.undo()
        reached = set()
        for current in (selected, edited, undone):
            for kind in available_actions(current, BUDGET):
                action = data.draw(valid_actions(current, BUDGET, kind=kind), label=kind)
                self.assertEqual(action.kind, kind)
                apply_action(current, action, BUDGET)
                reached.add(kind)
        self.assertEqual(reached, {"insert", "delete_forward", "backspace", "navigate",
                                   "select", "copy", "cut", "paste", "undo", "redo"})

    @given(st.data())
    def test_identity_and_range_strategies_are_distinct_refusal_lanes(self, data):
        document = Document.create(b"ab\ncd", document_id=7, generation=3,
                                   revision=11, state_id=23, max_bytes=48)
        before = document.snapshot()
        for reason in ("missing_document", "stale_generation", "stale_revision"):
            refusal = data.draw(identity_refusals(document, BUDGET, reason=reason))
            self.assertEqual(refusal.reason, reason)
            self.assertNotEqual(refusal.action.target, Target.current(document))
            with self.assertRaises(ModelRefusal):
                apply_action(document, refusal.action, BUDGET)
            concrete = export_case(Case(document, (refusal.action,), BUDGET, "borland"))
            with self.assertRaises(ModelRefusal):
                replay_case(load_case(concrete))
        for reason in ("selection_anchor", "selection_cursor", "navigation_count", "insert_size"):
            refusal = data.draw(range_refusals(document, BUDGET, reason=reason))
            self.assertEqual(refusal.reason, reason)
            self.assertEqual(refusal.action.target, Target.current(document))
            with self.assertRaises(ModelRefusal):
                apply_action(document, refusal.action, BUDGET)
            concrete = export_case(Case(document, (refusal.action,), BUDGET, "emacs"))
            with self.assertRaises(ModelRefusal):
                replay_case(load_case(concrete))
        self.assertEqual(document.snapshot(), before)

    def test_preconditions_exclude_missing_history_and_capacity(self):
        empty = Document.create(max_bytes=0)
        tiny = replace(BUDGET, max_document_bytes=0, max_payload_bytes=0,
                       max_input_bytes=0, max_actions=0)
        choices = available_actions(empty, tiny)
        self.assertNotIn("undo", choices)
        self.assertNotIn("redo", choices)
        self.assertNotIn("paste", choices)
        self.assertNotIn("copy", choices)
        self.assertNotIn("cut", choices)
        self.assertNotIn("insert", choices)
        with self.assertRaises(ModelRefusal):
            valid_actions(empty, tiny, kind="undo")
        with self.assertRaises(ModelRefusal):
            valid_cases(BUDGET, profile="prepared-shortcuts")

    @given(valid_cases(Budget(max_actions=0, max_document_bytes=0,
                              max_payload_bytes=0, max_input_bytes=0)))
    def test_zero_budget_case_has_fresh_empty_model_and_no_actions(self, case):
        self.assertEqual((case.initial.text, case.actions), (b"", ()))
        self.assertFalse(replay_case(case).can_undo)


if __name__ == "__main__":
    unittest.main()
