#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Concrete D02 model actions; these do not drive SampleApp or painted targets."""
from dataclasses import replace
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

from model_ascii import Document, ModelRefusal, MAX_BYTES, MAX_ID
from actions import (Action, Budget, Case, Target, SOURCE_PIN, apply_action,
                     binding_inventory, export_case, load_case, replay_case)


class ConcreteActions(unittest.TestCase):
    def doc(self, text=b"abc"):
        return Document.create(text, document_id=7, generation=3,
                               revision=11, state_id=23, max_bytes=16)

    def action(self, document, kind, *parameters):
        return Action(kind, Target.current(document), parameters)

    def refused(self, document, action, budget=Budget(max_document_bytes=16)):
        before = document.snapshot()
        with self.assertRaises(ModelRefusal):
            apply_action(document, action, budget)
        self.assertEqual(document.snapshot(), before)

    def known_case(self):
        initial = self.doc()
        document = initial
        actions = []
        for kind, parameters in (("select", (1, 3)), ("cut", ()),
                                 ("paste", ()), ("undo", ()), ("redo", ()),
                                 ("navigate", ("home", False, 1)),
                                 ("insert", (b"X",)), ("delete_forward", ()),
                                 ("backspace", ())):
            action = self.action(document, kind, *parameters)
            actions.append(action)
            document = apply_action(document, action, Budget(max_document_bytes=16))
        return Case(initial, tuple(actions), Budget(max_document_bytes=16), "borland")

    def test_known_editing_history_clipboard_and_fresh_replay(self):
        case = self.known_case()
        expected = (b"abc", b"a", b"abc", b"a", b"abc", b"abc",
                    b"Xabc", b"Xbc", b"bc")
        document = case.initial
        for action, text in zip(case.actions, expected):
            document = apply_action(document, action, case.budget)
            self.assertEqual(document.text, text)
        self.assertEqual((document.cursor, document.anchor, document.clipboard),
                         (0, 0, b"bc"))
        first, second = replay_case(case), replay_case(case)
        self.assertEqual(first.text, b"bc")
        self.assertEqual(first.text, second.text)
        self.assertIsNot(first._origin, second._origin)
        self.assertEqual(case.initial.text, b"abc")

    def test_identity_and_range_refusals_preserve_the_input(self):
        document = self.doc()
        target = Target.current(document)
        for bad in (replace(target, document_id=8), replace(target, generation=2),
                    replace(target, revision=10), replace(target, document_id=0),
                    replace(target, document_id=MAX_ID + 1),
                    replace(target, generation=True)):
            self.refused(document, Action("insert", bad, (b"X",)))
        for kind, parameters in (("select", (-1, 0)), ("select", (0, 4)),
                                 ("navigate", ("left", False, MAX_BYTES + 1)),
                                 ("navigate", ("unknown", False, 1)),
                                 ("insert", (b"x" * 17,)),
                                 ("insert", (b"\x00",)), ("undo", ()),
                                 ("redo", ()), ("unknown", ()),
                                 ("copy", (1,)), ("insert", ("text",))):
            self.refused(document, self.action(document, kind, *parameters))

    def test_explicit_budget_positive_boundaries_and_negative_values(self):
        budget = Budget(max_actions=1, max_document_bytes=4, max_payload_bytes=1,
                        max_input_bytes=1, max_identity=32, max_navigation=1)
        document = Document.create(b"abc", document_id=32, generation=32,
                                   revision=31, state_id=31, max_bytes=8)
        action = self.action(document, "insert", b"X")
        self.assertEqual(apply_action(document, action, budget).text, b"Xabc")
        for kwargs in ({"max_actions": -1}, {"max_actions": 65},
                       {"max_document_bytes": MAX_BYTES + 1},
                       {"max_payload_bytes": -1}, {"max_input_bytes": -1},
                       {"max_identity": 1}, {"max_identity": MAX_ID + 1},
                       {"max_navigation": 0}, {"max_actions": True}):
            with self.subTest(kwargs=kwargs), self.assertRaises(ModelRefusal):
                Budget(**kwargs)
        self.refused(document, self.action(document, "insert", b"XX"), budget)
        self.refused(document, self.action(document, "navigate", "left", False, 2), budget)
        with self.assertRaises(ModelRefusal):
            replay_case(Case(document, (action, action), budget, "borland"))
        roomy = replace(budget, max_actions=2, max_document_bytes=8, max_identity=64)
        second = self.action(apply_action(document, action, roomy), "insert", b"Y")
        with self.assertRaises(ModelRefusal):
            replay_case(Case(document, (action, second), roomy, "borland"))
        with self.assertRaises(ModelRefusal):
            replay_case(Case(document, (), budget, "prepared-shortcuts"))

    def test_concrete_json_roundtrip_and_stdlib_replay_without_generator(self):
        case = self.known_case()
        concrete = export_case(case)
        record = json.loads(concrete)
        self.assertEqual(record["format"], "timui-ascii-model-actions-v1")
        self.assertEqual(record["source_pin"], SOURCE_PIN)
        self.assertEqual(record["actions"][6]["parameters"], ["58"])
        loaded = load_case(concrete)
        self.assertEqual(export_case(loaded), concrete)
        self.assertEqual(replay_case(loaded).text, b"bc")
        with tempfile.TemporaryDirectory() as directory:
            trace = Path(directory) / "case.json"
            trace.write_text(concrete)
            environment = dict(os.environ, PYTHONPATH=str(Path(__file__).resolve().parents[1] / "ui_stateful"))
            process = subprocess.run([sys.executable, "-S", "-B",
                                      str(Path(__file__).with_name("actions.py")), str(trace)],
                                     env=environment, capture_output=True, text=True, timeout=10)
        self.assertEqual(process.returncode, 0, process.stderr)
        self.assertEqual(json.loads(process.stdout)["text_hex"], "6263")

    def test_export_and_load_reject_malformed_or_unreplayable_cases(self):
        record = json.loads(export_case(self.known_case()))
        for field, value in (("format", "wrong-v2"), ("source_pin", "prepared"),
                             ("profile", "unknown"), ("actions", [])):
            bad = dict(record, **{field: value})
            if field == "actions":
                bad["unexpected"] = True
            with self.subTest(field=field), self.assertRaises(ModelRefusal):
                load_case(json.dumps(bad))
        for raw in ("{", "null", "[]", "x" * 65537):
            with self.assertRaises(ModelRefusal):
                load_case(raw)
        bad = json.loads(export_case(self.known_case()))
        bad["actions"][0]["kind"] = "unknown"
        with self.assertRaises(ModelRefusal):
            replay_case(load_case(json.dumps(bad)))
        changed = self.doc().insert(b"X")
        with self.assertRaises(ModelRefusal):
            export_case(Case(changed, (), Budget(max_document_bytes=16), "borland"))

    def test_binding_inventory_is_pinned_to_accepted_launch_source(self):
        self.assertEqual(SOURCE_PIN, "cce5d4ccae5d6a64d84be8a30701c459e24f7dfa")
        borland, emacs = binding_inventory("borland"), binding_inventory("emacs")
        self.assertEqual((borland["copy"], borland["cut"], borland["paste"]),
                         ("Ctrl-Insert", "Shift-Delete", "Shift-Insert"))
        self.assertEqual((emacs["copy"], emacs["cut"], emacs["paste"]),
                         ("Alt-W", "Ctrl-W", "Ctrl-Y"))
        self.assertEqual((borland["undo"], borland["redo"], emacs["redo"]),
                         ("F11", "F12", "F12"))
        self.assertEqual((emacs["left"], emacs["home"], emacs["delete_forward"]),
                         ("Ctrl-B", "Ctrl-A", "Ctrl-D"))
        self.assertFalse(any("Cmd" in key or "Shift-Ctrl-Z" in key
                             for key in (*borland.values(), *emacs.values())))
        with self.assertRaises(ModelRefusal):
            binding_inventory("prepared-shortcuts")


if __name__ == "__main__":
    unittest.main()
