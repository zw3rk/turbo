# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Bounded D02 strategies over fresh independent ASCII/LF model values.

Valid cases update their model after every draw. Refusals are distinct
strategies, so malformed identities and ranges do not drown out valid edits.
No app process, shared view, menu, Unicode, painted target or clock is modeled.
"""
from dataclasses import dataclass, replace

from hypothesis import strategies as st

from model_ascii import Document, ModelRefusal
from actions import (Action, Budget, Case, Target, DIRECTIONS, apply_action,
                     binding_inventory, _document_budget, _integer)

ASCII_LF = (10, *range(32, 127))


def _text(maximum):
    return st.lists(st.sampled_from(ASCII_LF), max_size=maximum).map(bytes)


def available_actions(document, budget, remaining_input=None):
    """Enabled operations for model histories produced within these budgets."""
    _document_budget(document, budget)
    remaining = budget.max_input_bytes if remaining_input is None else remaining_input
    _integer(remaining, 0, budget.max_input_bytes)
    kinds = ["delete_forward", "backspace", "navigate", "select"]
    start, end = document.selection
    capacity = min(document.max_bytes, budget.max_document_bytes) - len(document.text) + end - start
    if min(capacity, budget.max_payload_bytes, remaining) > 0 or start != end:
        kinds.append("insert")
    if start != end:
        kinds.extend(("copy", "cut"))
    if document.clipboard and len(document.clipboard) <= capacity:
        kinds.append("paste")
    if document.can_undo:
        kinds.append("undo")
    if document.can_redo:
        kinds.append("redo")
    return tuple(kinds)


def valid_actions(document, budget, *, remaining_input=None, kind=None):
    """Draw only enabled operations; a named disabled rule is an explicit error."""
    remaining = budget.max_input_bytes if remaining_input is None else remaining_input
    choices = available_actions(document, budget, remaining)
    if kind is not None and kind not in choices:
        raise ModelRefusal("requested action has no valid model precondition")

    @st.composite
    def draw_action(draw):
        operation = kind if kind is not None else draw(st.sampled_from(choices))
        start, end = document.selection
        if operation == "insert":
            capacity = min(document.max_bytes, budget.max_document_bytes) - len(document.text) + end - start
            parameters = (draw(_text(min(capacity, budget.max_payload_bytes, remaining))),)
        elif operation == "select":
            positions = st.integers(0, len(document.text))
            parameters = (draw(positions), draw(positions))
        elif operation == "navigate":
            parameters = (draw(st.sampled_from(DIRECTIONS)), draw(st.booleans()),
                          draw(st.integers(1, budget.max_navigation)))
        else:
            parameters = ()
        return Action(operation, Target.current(document), parameters)

    return draw_action()


def valid_cases(budget=Budget(), *, profile="borland"):
    """Fresh model per draw, current identities, bounded actions and input bytes."""
    if type(budget) is not Budget:
        raise ModelRefusal("action budget required")
    binding_inventory(profile)

    @st.composite
    def draw_case(draw):
        label = st.integers(0, budget.max_identity - budget.max_actions)
        identity = st.integers(1, budget.max_identity)
        initial = Document.create(draw(_text(budget.max_document_bytes)),
                                  document_id=draw(identity), generation=draw(identity),
                                  revision=draw(label), state_id=draw(label),
                                  max_bytes=budget.max_document_bytes)
        document = initial
        remaining = budget.max_input_bytes
        actions = []
        for _ in range(draw(st.integers(0, budget.max_actions))):
            action = draw(valid_actions(document, budget, remaining_input=remaining))
            document = apply_action(document, action, budget)
            if action.kind == "insert":
                remaining -= len(action.parameters[0])
            actions.append(action)
        return Case(initial, tuple(actions), budget, profile)

    return draw_case()


@dataclass(frozen=True)
class RefusedAction:
    reason: str
    action: Action


def identity_refusals(document, budget, *, reason=None):
    """Missing document or an older generation/revision; all ranges remain valid."""
    _document_budget(document, budget)
    current = Target.current(document)
    changes = {"missing_document": replace(current, document_id=current.document_id % budget.max_identity + 1)}
    if current.generation > 1:
        changes["stale_generation"] = replace(current, generation=current.generation - 1)
    if current.revision > 0:
        changes["stale_revision"] = replace(current, revision=current.revision - 1)
    if reason is not None and reason not in changes:
        raise ModelRefusal("requested identity refusal is unavailable")
    reasons = (reason,) if reason is not None else tuple(changes)
    return st.sampled_from(reasons).map(
        lambda selected: RefusedAction(selected, Action("select", changes[selected], (0, 0))))


def range_refusals(document, budget, *, reason=None):
    """Bad positions/counts or an oversized insertion, with the current identity."""
    _document_budget(document, budget)
    target = Target.current(document)
    bad_position = st.sampled_from((-1, len(document.text) + 1))
    start, end = document.selection
    capacity = min(document.max_bytes, budget.max_document_bytes) - len(document.text) + end - start
    oversized = min(budget.max_payload_bytes, capacity) + 1
    choices = {
        "selection_anchor": bad_position.map(lambda value: Action("select", target, (value, 0))),
        "selection_cursor": bad_position.map(lambda value: Action("select", target, (0, value))),
        "navigation_count": st.sampled_from((-1, budget.max_navigation + 1)).map(
            lambda value: Action("navigate", target, ("left", False, value))),
        "insert_size": st.just(Action("insert", target, (b"X" * oversized,))),
    }
    if reason is not None and reason not in choices:
        raise ModelRefusal("unknown range refusal")
    reasons = (reason,) if reason is not None else tuple(choices)
    return st.sampled_from(reasons).flatmap(
        lambda selected: choices[selected].map(lambda action: RefusedAction(selected, action)))
