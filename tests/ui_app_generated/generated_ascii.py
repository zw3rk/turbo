# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""First bounded generated D03 slice over the existing independent model.

Each insertion compiles as one complete bracketed paste and one history unit.
This module generates and preflights cases only; it does not launch an app.
Concrete validation has no Hypothesis dependency. See the 2026-10-04
reconciliation in docs/research/turbo-c-testing/REVIEW.md.
"""
from actions import (Action, Budget, Case, Target, apply_action,
                     binding_inventory, export_case)
from app_compare import compile_case
from model_ascii import Document, ModelRefusal


KINDS = ("insert", "select", "navigate", "undo", "redo")
DIRECTIONS = ("left", "right", "home", "end", "document_start", "document_end")
ALPHABET = (32, 97, 98, 88, 10)  # Space, a, b, X, LF.
BUDGET = Budget(max_actions=12, max_document_bytes=48, max_payload_bytes=8,
                max_input_bytes=32, max_navigation=3)
MAX_INITIAL, MAX_PACKET, MAX_WIRE_INPUT = 16, 1024, 8192


def compile_generated_case(case):
    """Refuse outside-slice cases before calling the existing wire compiler."""
    if type(case) is not Case or type(case.budget) is not Budget:
        raise ModelRefusal("concrete generated case and budget required")
    budget = case.budget
    if any(getattr(budget, field) > getattr(BUDGET, field) for field in
           ("max_actions", "max_document_bytes", "max_payload_bytes",
            "max_input_bytes", "max_navigation")):
        raise ModelRefusal("generated case exceeds the reviewed budget")
    binding_inventory(case.profile)
    initial = case.initial
    if type(initial) is not Document or len(initial.text) > MAX_INITIAL:
        raise ModelRefusal("fresh bounded initial document required")
    if (initial.cursor != 0 or initial.anchor != 0 or initial.clipboard or
            initial.preferred_column is not None or initial.can_undo or
            initial.can_redo or initial.dirty):
        raise ModelRefusal("generated case must start with a fresh view and history")
    if (type(case.actions) is not tuple or
            not 1 <= len(case.actions) <= budget.max_actions):
        raise ModelRefusal("nonempty bounded tuple of generated actions required")

    document, inserted = initial, 0
    for action in case.actions:
        if (type(action) is not Action or type(action.kind) is not str or
                action.kind not in KINDS or type(action.parameters) is not tuple):
            raise ModelRefusal("concrete action in the generated slice required")
        parameters = action.parameters
        if len(parameters) != {"insert": 1, "select": 2, "navigate": 3}.get(action.kind, 0):
            raise ModelRefusal("wrong generated action parameter count")
        if action.kind == "insert":
            payload = parameters[0]
            if type(payload) is not bytes or not 1 <= len(payload) <= budget.max_payload_bytes:
                raise ModelRefusal("nonempty bounded insertion bytes required")
            start, end = document.selection
            if payload == document.text[start:end]:
                raise ModelRefusal("identical selected insertion is outside this slice")
            inserted += len(payload)
            if inserted > budget.max_input_bytes:
                raise ModelRefusal("generated case total inserted byte budget")
        elif action.kind == "navigate":
            direction, extend, count = parameters
            if (type(direction) is not str or direction not in DIRECTIONS or
                    type(extend) is not bool or type(count) is not int or
                    not 1 <= count <= budget.max_navigation):
                raise ModelRefusal("generated navigation direction, flag or count")
        # The model checks current targets, ASCII/LF, selection bounds, result
        # capacity and enabled history. Its immutable input survives refusal.
        document = apply_action(document, action, budget)

    # Preserve the existing fresh-history envelope and JSON binding format.
    export_case(case)
    packets = compile_case(case)
    if (any(len(packet) > MAX_PACKET for packet in packets) or
            sum(map(len, packets)) > MAX_WIRE_INPUT):
        raise ModelRefusal("expanded generated packet or total input byte budget")
    return packets


def generated_cases(profile="borland"):
    """Draw each action against the current model without filtering histories."""
    binding_inventory(profile)
    from hypothesis import strategies as st

    @st.composite
    def cases(draw):
        text = bytes(draw(st.lists(st.sampled_from(ALPHABET), max_size=MAX_INITIAL)))
        initial = Document.create(text, max_bytes=BUDGET.max_document_bytes)
        document, actions, inserted = initial, [], 0
        count = draw(st.integers(min_value=1, max_value=BUDGET.max_actions))
        for _ in range(count):
            start, end = document.selection
            capacity = BUDGET.max_document_bytes - len(document.text) + end - start
            maximum = min(BUDGET.max_payload_bytes, BUDGET.max_input_bytes - inserted,
                          capacity)
            kinds = ["navigate", "select"]
            if maximum:
                kinds.append("insert")
            if document.can_undo:
                kinds.append("undo")
            if document.can_redo:
                kinds.append("redo")
            kind = draw(st.sampled_from(kinds))
            if kind == "insert":
                length = draw(st.integers(min_value=1, max_value=maximum))
                prefix = bytes(draw(st.lists(st.sampled_from(ALPHABET),
                                            min_size=length - 1, max_size=length - 1)))
                selected = document.text[start:end]
                last = ALPHABET
                # When the prefix matches, exclude only the identical last
                # byte. Every draw remains a changed edit without rejection.
                if len(selected) == length and selected[:-1] == prefix:
                    last = tuple(byte for byte in ALPHABET if byte != selected[-1])
                payload = prefix + bytes((draw(st.sampled_from(last)),))
                parameters = (payload,)
                inserted += len(payload)
            elif kind == "select":
                positions = st.integers(min_value=0, max_value=len(document.text))
                parameters = (draw(positions), draw(positions))
            elif kind == "navigate":
                parameters = (draw(st.sampled_from(DIRECTIONS)), draw(st.booleans()),
                              draw(st.integers(min_value=1, max_value=BUDGET.max_navigation)))
            else:
                parameters = ()
            action = Action(kind, Target.current(document), parameters)
            document = apply_action(document, action, BUDGET)
            actions.append(action)
        return Case(initial, tuple(actions), BUDGET, profile)

    return cases()
