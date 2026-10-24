#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Concrete D02 ASCII model actions and stdlib-only replay.

This local format is not the application's shared trace contract. Each model
content call is one explicit transaction; typed app bursts may coalesce Undo.
Binding labels are source inventory, not encoded input or painted controls.
See docs/research/turbo-c-testing/{TODO,REVIEW}.md and the dated lane handoff.
"""
from __future__ import annotations

from dataclasses import asdict, dataclass
import json
from pathlib import Path
import sys

from model_ascii import Document, ModelRefusal, MAX_BYTES, MAX_HISTORY, MAX_ID

SOURCE_PIN = "cce5d4ccae5d6a64d84be8a30701c459e24f7dfa"
FORMAT = "timui-ascii-model-actions-v1"
MAX_JSON_BYTES = 65536
KINDS = ("insert", "delete_forward", "backspace", "navigate", "select",
         "copy", "cut", "paste", "undo", "redo")
DIRECTIONS = ("left", "right", "up", "down", "home", "end",
              "document_start", "document_end")


def _integer(value, minimum, maximum):
    if type(value) is not int or not minimum <= value <= maximum:
        raise ModelRefusal("action integer outside its budget")


@dataclass(frozen=True)
class Budget:
    max_actions: int = 16
    max_document_bytes: int = 128
    max_payload_bytes: int = 16
    max_input_bytes: int = 128
    max_identity: int = 65535
    max_navigation: int = 8

    def __post_init__(self):
        _integer(self.max_actions, 0, 64)
        for value in (self.max_document_bytes, self.max_payload_bytes, self.max_input_bytes):
            _integer(value, 0, MAX_BYTES)
        _integer(self.max_identity, self.max_actions + 2, MAX_ID)
        _integer(self.max_navigation, 1, MAX_BYTES)


@dataclass(frozen=True)
class Target:
    document_id: int
    generation: int
    revision: int

    @classmethod
    def current(cls, document):
        return cls(document.document_id, document.generation, document.revision)


@dataclass(frozen=True)
class Action:
    kind: str
    target: Target
    parameters: tuple = ()


@dataclass(frozen=True)
class Case:
    initial: Document
    actions: tuple[Action, ...]
    budget: Budget
    profile: str


def binding_inventory(profile):
    """Labels from cce5d4cc stock bindings and the sample F11/F12 overrides.

    The pinned timui.h borland workbench supplies navigation and
    clipboard commands; borland_sample.h supplies F11/F12.
    Shift extends navigation. Direct model selection has no wire mapping here.
    """
    if type(profile) is not str or profile not in ("borland", "emacs"):
        raise ModelRefusal("unknown or unadopted key profile")
    result = {"left": "Left", "right": "Right", "up": "Up", "down": "Down",
              "home": "Home", "end": "End", "document_start": "Ctrl-Home",
              "document_end": "Ctrl-End", "delete_forward": "Delete",
              "backspace": "Backspace", "copy": "Ctrl-Insert",
              "cut": "Shift-Delete", "paste": "Shift-Insert", "undo": "F11",
              "redo": "F12"}
    if profile == "emacs":
        result.update(left="Ctrl-B", right="Ctrl-F", up="Ctrl-P", down="Ctrl-N",
                      home="Ctrl-A", end="Ctrl-E", delete_forward="Ctrl-D",
                      copy="Alt-W", cut="Ctrl-W", paste="Ctrl-Y")
    return result


def _document_budget(document, budget):
    if type(document) is not Document or type(budget) is not Budget:
        raise ModelRefusal("model document and action budget required")
    _integer(document.document_id, 1, budget.max_identity)
    _integer(document.generation, 1, budget.max_identity)
    _integer(document.revision, 0, budget.max_identity)
    _integer(document.state_id, 0, budget.max_identity)
    if len(document.text) > budget.max_document_bytes:
        raise ModelRefusal("initial or resulting document byte budget")


def apply_action(document, action, budget):
    """Apply one identity-checked model operation; refusal preserves the input."""
    _document_budget(document, budget)
    if type(action) is not Action or type(action.target) is not Target:
        raise ModelRefusal("concrete action and target required")
    _integer(action.target.document_id, 1, budget.max_identity)
    _integer(action.target.generation, 1, budget.max_identity)
    _integer(action.target.revision, 0, budget.max_identity)
    if action.target != Target.current(document):
        raise ModelRefusal("unknown or stale action target")
    if type(action.kind) is not str or action.kind not in KINDS:
        raise ModelRefusal("unknown model action")
    if type(action.parameters) is not tuple:
        raise ModelRefusal("concrete tuple of action parameters required")
    parameters = action.parameters
    arity = {"insert": 1, "select": 2, "navigate": 3}.get(action.kind, 0)
    if len(parameters) != arity:
        raise ModelRefusal("wrong action parameter count")
    if action.kind == "insert":
        if type(parameters[0]) is not bytes or len(parameters[0]) > budget.max_payload_bytes:
            raise ModelRefusal("action payload byte budget or type")
        result = document.insert(parameters[0])
    elif action.kind == "navigate":
        _integer(parameters[2], 0, budget.max_navigation)
        result = document.navigate(parameters[0], extend=parameters[1], count=parameters[2])
    elif action.kind == "select":
        result = document.select(*parameters)
    else:
        result = getattr(document, action.kind)()
    _document_budget(result, budget)
    return result


def _initial_record(case):
    if type(case) is not Case or type(case.budget) is not Budget:
        raise ModelRefusal("concrete case and budget required")
    binding_inventory(case.profile)
    document = case.initial
    _document_budget(document, case.budget)
    if document.max_bytes != case.budget.max_document_bytes:
        raise ModelRefusal("initial model capacity differs from the case budget")
    if (document.can_undo or document.can_redo or document.dirty or
            document.max_history != MAX_HISTORY or document._pending_save is not None):
        raise ModelRefusal("case must start with fresh model history and no pending save")
    if type(case.actions) is not tuple or len(case.actions) > case.budget.max_actions:
        raise ModelRefusal("case action budget or type")
    return {"text_hex": document.text.hex(), "document_id": document.document_id,
            "generation": document.generation, "revision": document.revision,
            "state_id": document.state_id, "cursor": document.cursor,
            "anchor": document.anchor, "clipboard_hex": document.clipboard.hex(),
            "preferred_column": document.preferred_column}


def _fresh_document(record, budget):
    record = dict(record)
    text, clipboard = record.pop("text_hex"), record.pop("clipboard_hex")
    if type(text) is not str or type(clipboard) is not str:
        raise ModelRefusal("hexadecimal byte strings required")
    return Document(text=bytes.fromhex(text), clipboard=bytes.fromhex(clipboard),
                    max_bytes=budget.max_document_bytes, **record)


def replay_case(case):
    """Create a fresh value, then apply concrete actions without any generator."""
    document = _fresh_document(_initial_record(case), case.budget)
    input_bytes = 0
    for action in case.actions:
        if type(action) is Action and action.kind == "insert":
            if (type(action.parameters) is not tuple or len(action.parameters) != 1 or
                    type(action.parameters[0]) is not bytes):
                raise ModelRefusal("insert byte parameters required")
            input_bytes += len(action.parameters[0])
            if input_bytes > case.budget.max_input_bytes:
                raise ModelRefusal("case total input byte budget")
        document = apply_action(document, action, case.budget)
    return document


def export_case(case):
    """Export exact concrete parameters; no seed, database or blob is needed."""
    initial = _initial_record(case)
    records = []
    for action in case.actions:
        if type(action) is not Action or type(action.target) is not Target:
            raise ModelRefusal("concrete action required for export")
        parameters = action.parameters
        if type(parameters) is not tuple:
            raise ModelRefusal("concrete tuple parameters required for export")
        if action.kind == "insert":
            if len(parameters) != 1 or type(parameters[0]) is not bytes:
                raise ModelRefusal("insert byte parameters required for export")
            parameters = (parameters[0].hex(),)
        if any(type(value) not in (str, int, bool) for value in parameters):
            raise ModelRefusal("non-concrete exported parameter")
        records.append({"kind": action.kind, "target": asdict(action.target),
                        "parameters": list(parameters)})
    raw = json.dumps({"format": FORMAT, "source_pin": SOURCE_PIN,
                      "profile": case.profile, "budget": asdict(case.budget),
                      "initial": initial, "actions": records},
                     sort_keys=True, separators=(",", ":")) + "\n"
    if len(raw.encode("utf-8")) > MAX_JSON_BYTES:
        raise ModelRefusal("concrete case JSON byte budget")
    return raw


def _keys(record, expected):
    if type(record) is not dict or set(record) != set(expected):
        raise ModelRefusal("malformed concrete record fields")


def load_case(raw):
    """Reject malformed local envelopes; semantic refusals are checked on replay."""
    try:
        if type(raw) is not str or len(raw.encode("utf-8")) > MAX_JSON_BYTES:
            raise ModelRefusal("concrete case JSON byte budget or type")
        record = json.loads(raw)
        _keys(record, ("format", "source_pin", "profile", "budget", "initial", "actions"))
        if record["format"] != FORMAT or record["source_pin"] != SOURCE_PIN:
            raise ModelRefusal("unknown format or unadopted source")
        binding_inventory(record["profile"])
        _keys(record["budget"], Budget.__dataclass_fields__)
        budget = Budget(**record["budget"])
        _keys(record["initial"], ("text_hex", "document_id", "generation", "revision",
                                   "state_id", "cursor", "anchor", "clipboard_hex",
                                   "preferred_column"))
        initial = _fresh_document(record["initial"], budget)
        records = record["actions"]
        if type(records) is not list or len(records) > budget.max_actions:
            raise ModelRefusal("concrete case action budget or type")
        actions = []
        for item in records:
            _keys(item, ("kind", "target", "parameters"))
            _keys(item["target"], Target.__dataclass_fields__)
            parameters = item["parameters"]
            if type(parameters) is not list:
                raise ModelRefusal("concrete parameter list required")
            if item["kind"] == "insert":
                if len(parameters) != 1 or type(parameters[0]) is not str:
                    raise ModelRefusal("insert hexadecimal bytes required")
                parameters = [bytes.fromhex(parameters[0])]
            actions.append(Action(item["kind"], Target(**item["target"]), tuple(parameters)))
        case = Case(initial, tuple(actions), budget, record["profile"])
        _initial_record(case)
        return case
    except (ValueError, TypeError, KeyError, OverflowError, RecursionError) as error:
        raise ModelRefusal(str(error)) from error


def main():
    if len(sys.argv) != 2:
        print("usage: actions.py CASE.json", file=sys.stderr)
        return 2
    try:
        with Path(sys.argv[1]).open("rb") as stream:
            raw = stream.read(MAX_JSON_BYTES + 1)
        document = replay_case(load_case(raw.decode("utf-8")))
        print(json.dumps({"text_hex": document.text.hex(), "cursor": document.cursor,
                          "anchor": document.anchor, "clipboard_hex": document.clipboard.hex(),
                          "document_id": document.document_id, "generation": document.generation,
                          "revision": document.revision, "state_id": document.state_id},
                         sort_keys=True))
        return 0
    except (ModelRefusal, OSError, UnicodeError) as error:
        print(f"ASCII model replay refused: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
