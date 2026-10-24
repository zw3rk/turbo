#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Root review issues: typed JSON errors and unchanged initial model capacity.

Issue evidence and RED receipts are in
docs/handoff/2026-10-03-turbo-testing-strategy.md.
"""
import unittest
from unittest.mock import patch

from model_ascii import Document, ModelRefusal
from actions import (Action, Budget, Case, MAX_JSON_BYTES, Target, apply_action,
                     export_case, load_case, replay_case)


class JsonBoundaryRegression(unittest.TestCase):
    def test_shallow_json_positive_and_deep_json_typed_refusal(self):
        case = Case(Document.create(b"A\n", max_bytes=2), (),
                    Budget(max_document_bytes=2), "borland")
        self.assertEqual(replay_case(load_case(export_case(case))).text, b"A\n")
        nested = '{"x":' * 10000 + "0" + "}" * 10000
        self.assertLess(len(nested), MAX_JSON_BYTES)
        with self.assertRaises(ModelRefusal):
            load_case(nested)

    def test_decoder_recursion_error_has_typed_refusal_boundary(self):
        case = Case(Document.create(b"A", max_bytes=1), (),
                    Budget(max_document_bytes=1), "borland")
        concrete = export_case(case)
        with patch("actions.json.loads", side_effect=RecursionError("decoder stack limit")):
            with self.assertRaises(ModelRefusal):
                load_case(concrete)
        self.assertEqual(load_case(concrete).initial.text, b"A")

    def test_ascii_json_positive_and_invalid_utf8_scalar_typed_refusal(self):
        case = Case(Document.create(max_bytes=0), (),
                    Budget(max_document_bytes=0), "emacs")
        self.assertEqual(load_case(export_case(case)).profile, "emacs")
        for scalar in ("\ud800", "\udfff"):
            with self.subTest(scalar=repr(scalar)), self.assertRaises(ModelRefusal):
                load_case(scalar)

    def test_tighter_initial_model_capacity_is_not_changed_by_replay(self):
        budget = Budget(max_document_bytes=2, max_payload_bytes=2)
        document = Document.create(b"", max_bytes=1)
        action = Action("insert", Target.current(document), (b"XX",))
        with self.assertRaises(ModelRefusal):
            apply_action(document, action, budget)
        case = Case(document, (action,), budget, "borland")
        with self.assertRaises(ModelRefusal):
            export_case(case)
        with self.assertRaises(ModelRefusal):
            replay_case(case)
        matching = Document.create(b"", max_bytes=2)
        case = Case(matching, (Action("insert", Target.current(matching), (b"XX",)),),
                    budget, "borland")
        self.assertEqual(replay_case(load_case(export_case(case))).text, b"XX")

    def test_preferred_column_crosses_unequal_lf_rows_after_roundtrip(self):
        budget = Budget(max_document_bytes=16)
        document = Document.create(b"abcd\nx\nabcdef", max_bytes=16).move_to(3)
        short = document.navigate("down")
        self.assertEqual((short.cursor, short.preferred_column), (6, 3))
        action = Action("navigate", Target.current(short), ("down", False, 1))
        case = Case(short, (action,), budget, "emacs")
        loaded = load_case(export_case(case))
        self.assertEqual((loaded.initial.cursor, loaded.initial.preferred_column), (6, 3))
        result = replay_case(loaded)
        self.assertEqual((result.cursor, result.anchor, result.preferred_column), (10, 10, 3))
        self.assertEqual(result.text, b"abcd\nx\nabcdef")


if __name__ == "__main__":
    unittest.main()
