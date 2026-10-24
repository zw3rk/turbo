# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Bounded D03 adapter for existing D02 actions and copied native observations.

Each content action is isolated by a declared group boundary. Model labels
remain local; a fresh comparison captures the app's identities and revision
origin, then records opaque state IDs for exact Undo/Redo returns. Real clocks,
saved-file bytes and private frontend state are outside this first scope.
See docs/handoff/2026-10-03-turbo-testing-model-app.md.
"""
from collections.abc import Mapping

from actions import (Action, Budget, Case, Target, apply_action, export_case,
                     binding_inventory)
from model_ascii import ModelRefusal

MAX_ACTIONS, MAX_DOCUMENT, MAX_INSERT = 16, 128, 16
MAX_PACKET, MAX_WIRE_INPUT = 4096, 65536
MAX_ID = (1 << 64) - 1


class ComparisonFailure(AssertionError):
    """A copied observation cannot establish the expected semantic state."""

    def __init__(self, step, field, detail):
        super().__init__(f"observation {step}, {field}: {detail}")
        self.step, self.field = step, field


def _next(document, action, budget, read_only):
    """Validate the existing action, preserving explicit disabled operations."""
    try:
        following = apply_action(document, action, budget)
    except ModelRefusal:
        # Only absent history has an app-level disabled-key correspondence.
        # A stale target, malformed action or model quota refusal stays invalid.
        if (type(action) is not Action or type(action.target) is not Target or
                any(type(value) is not int for value in
                    (action.target.document_id, action.target.generation,
                     action.target.revision)) or
                action.target != Target.current(document) or
                type(action.kind) is not str or
                type(action.parameters) is not tuple or action.parameters or
                not ((action.kind == "undo" and not document.can_undo) or
                     (action.kind == "redo" and not document.can_redo))):
            raise
        following = document
    if read_only and action.kind in {
            "insert", "delete_forward", "backspace", "cut", "paste", "undo", "redo"}:
        return document
    return following


def _selection(anchor, cursor):
    movement = b"\x1b[1;2C" if cursor >= anchor else b"\x1b[1;2D"
    return b"\x1b[1;5H" + b"\x1b[C" * anchor + movement * abs(cursor - anchor)


def _navigation(profile, direction, extend, count):
    if direction in {"document_start", "document_end"}:
        final = "H" if direction == "document_start" else "F"
        packet = f"\x1b[1;{6 if extend else 5}{final}".encode("ascii")
    elif profile == "emacs":
        letter = {"left": "b", "right": "f", "up": "p", "down": "n",
                  "home": "a", "end": "e"}[direction]
        packet = (f"\x1b[{ord(letter)};6u".encode("ascii") if extend
                  else bytes((ord(letter) - ord("a") + 1,)))
    else:
        final = {"left": "D", "right": "C", "up": "A", "down": "B",
                 "home": "H", "end": "F"}[direction]
        packet = f"\x1b[{('1;2' if extend else '')}{final}".encode("ascii")
    return packet * count


def compile_case(case, *, read_only=False):
    """Preflight all model actions and encoded limits before any process launch."""
    if type(read_only) is not bool or type(case) is not Case or type(case.budget) is not Budget:
        raise ModelRefusal("concrete case, budget and read_only boolean required")
    export_case(case)  # Existing D02 envelope/initial-history/type validation.
    budget, document = case.budget, case.initial
    if (budget.max_actions > MAX_ACTIONS or budget.max_document_bytes > MAX_DOCUMENT or
            budget.max_payload_bytes > MAX_INSERT or budget.max_navigation > 8 or
            len(case.actions) > MAX_ACTIONS):
        raise ModelRefusal("case exceeds the bounded app comparison scope")
    if document.cursor or document.anchor or document.clipboard or document.preferred_column is not None:
        raise ModelRefusal("initial app view and clipboard must be fresh")
    binding_inventory(case.profile)
    emacs = case.profile == "emacs"
    commands = {"copy": b"\x1b[119;3u" if emacs else b"\x1b[2;5~",
                "cut": b"\x17" if emacs else b"\x1b[3;2~",
                "paste": b"\x19" if emacs else b"\x1b[2;2~",
                "undo": b"\x1b[23~", "redo": b"\x1b[24~"}
    packets, inserted_total, encoded_total = [], 0, 0
    for action in case.actions:
        following = _next(document, action, budget, read_only)
        start, end = document.selection
        if action.kind == "insert":
            payload = action.parameters[0]
            if not payload:
                raise ModelRefusal("empty insertion needs production characterization")
            if not read_only and start != end and payload == document.text[start:end]:
                raise ModelRefusal("identical selected insertion needs characterization")
            packet = b"\x1b[200~" + payload + b"\x1b[201~"
            inserted_total += len(payload)
        elif action.kind == "navigate":
            packet = _navigation(case.profile, *action.parameters)
        elif action.kind == "select":
            packet = _selection(*action.parameters)
        elif action.kind in {"delete_forward", "backspace"}:
            key = b"\x7f" if action.kind == "backspace" else (b"\x04" if emacs else b"\x1b[3~")
            # Writable raw edits need a group break after local Paste. A refused
            # read-only edit must leave the view's preferred column untouched.
            packet = key if read_only else _selection(document.anchor, document.cursor) + key
        else:
            if not read_only and action.kind == "paste" and start != end:
                if not document.clipboard or document.clipboard == document.text[start:end]:
                    raise ModelRefusal("empty or identical selected paste needs characterization")
            packet = commands[action.kind]
        encoded_total += len(packet)
        if (len(packet) > MAX_PACKET or encoded_total > MAX_WIRE_INPUT or
                inserted_total > budget.max_input_bytes):
            raise ModelRefusal("expanded packet or total input byte budget")
        packets.append(packet)
        document = following
    return tuple(packets)


def _require(condition, step, field, detail):
    if not condition:
        raise ComparisonFailure(step, field, detail)


def _integer(value, step, field, minimum=0, maximum=MAX_ID):
    _require(type(value) is int and minimum <= value <= maximum,
             step, field, "integer outside copied-observation bounds")


def _equal(actual, expected, step, field):
    _require(type(actual) is type(expected) and actual == expected, step, field,
             f"expected {expected!r}, got {actual!r}")


def _checked(item, step):
    names = ("step", "primary", "cursor", "anchor", "document_id", "generation",
             "revision", "state_id", "history_bytes", "dirty", "can_undo",
             "can_redo", "clipboard", "views", "status", "capture", "fields",
             "menu_available", "intended_available", "frontend_refusal_available",
             "run_supported")
    try:
        value = {name: getattr(item, name) for name in names}
    except AttributeError as error:
        raise ComparisonFailure(step, "observation", "missing copied field") from error
    _equal(value["step"], step, step, "step")
    for field in ("primary", "clipboard"):
        data = value[field]
        _require(type(data) is bytes and len(data) <= MAX_DOCUMENT and
                 all(byte == 10 or 32 <= byte <= 126 for byte in data),
                 step, field, "copied ASCII/LF bytes required")
    for field in ("document_id", "generation", "state_id"):
        _integer(value[field], step, field, minimum=1)
    for field in ("revision", "history_bytes"):
        _integer(value[field], step, field)
    for field in ("cursor", "anchor"):
        _integer(value[field], step, field, maximum=len(value["primary"]))
    for field in ("dirty", "can_undo", "can_redo"):
        _require(type(value[field]) is bool, step, field, "copied boolean required")
    _require(not (value["can_undo"] or value["can_redo"]) or value["history_bytes"] > 0,
             step, "history_bytes", "available history requires positive charged bytes")
    for field in ("status", "capture"):
        _equal(value[field], 0, step, field)
    for field in ("menu_available", "intended_available", "frontend_refusal_available", "run_supported"):
        _equal(value[field], False, step, field)
    fields = value["fields"]
    _require(isinstance(fields, Mapping) and
             {"focus", "modal", "help", "done", "failed"} <= fields.keys(),
             step, "fields", "missing copied application fields")
    _integer(fields["focus"], step, "focus", minimum=1)
    for field in ("modal", "help", "done", "failed"):
        _equal(fields[field], False, step, field)
    views = value["views"]
    _require(type(views) is tuple and len(views) == 2, step, "views", "two copied shared views required")
    keys = {"id", "generation", "document_id", "document_generation", "revision",
            "cursor", "anchor", "scroll_x", "scroll_y", "overwrite"}
    identities = set()
    for view in views:
        _require(isinstance(view, Mapping) and set(view) == keys,
                 step, "views", "malformed copied view")
        for field in ("id", "generation", "document_id", "document_generation"):
            _integer(view[field], step, "views", minimum=1)
        for field in ("revision", "scroll_x", "scroll_y"):
            _integer(view[field], step, "views")
        for field in ("cursor", "anchor"):
            _integer(view[field], step, "views", maximum=len(value["primary"]))
        _equal(view["overwrite"], False, step, "views")
        identity = view["id"], view["generation"]
        _require(identity not in identities, step, "views", "duplicate copied view identity")
        identities.add(identity)
    active = [view for view in views if view["id"] == fields["focus"]]
    _require(len(active) == 1, step, "focus", "active shared view absent")
    for field in ("cursor", "anchor"):
        _equal(value[field], active[0][field], step, field)
    return value, frozenset(identities)


def compare_case(case, observations, *, read_only=False):
    """Check semantic state after each declared packet, with local identity maps."""
    compile_case(case, read_only=read_only)
    _require(type(observations) in (list, tuple) and len(observations) == len(case.actions) + 1,
             0, "observations", "initial and one copied observation per action required")
    first, initial_views = _checked(observations[0], 0)
    document = case.initial
    states, reverse_states = {}, {}
    previous, previous_document = None, None
    for step, item in enumerate(observations):
        if step:
            document = _next(document, case.actions[step - 1], case.budget, read_only)
        value, views = _checked(item, step)
        for field, expected in (("primary", document.text), ("cursor", document.cursor),
                                ("anchor", document.anchor), ("clipboard", document.clipboard),
                                ("dirty", document.dirty), ("can_undo", document.can_undo),
                                ("can_redo", document.can_redo),
                                ("document_id", first["document_id"]),
                                ("generation", first["generation"]),
                                ("revision", first["revision"] + document.revision - case.initial.revision)):
            _equal(value[field], expected, step, field)
        _require(views == initial_views, step, "views", "captured view identity changed")
        for view in value["views"]:
            _require(view["document_id"] == value["document_id"] and
                     view["document_generation"] == value["generation"] and
                     view["revision"] == value["revision"],
                     step, "views", "shared document/revision differs")
        _equal(value["fields"]["focus"], first["fields"]["focus"], step, "focus")
        state = value["state_id"]
        if document.state_id in states:
            _equal(state, states[document.state_id], step, "state_id")
        else:
            _require(state not in reverse_states, step, "state_id", "new model state reused an app identity")
            states[document.state_id] = state
            reverse_states[state] = document.state_id
        if previous is not None and (document.revision == previous_document.revision or
                                     case.actions[step - 1].kind in {"undo", "redo"}):
            _equal(value["history_bytes"], previous["history_bytes"], step, "history_bytes")
        previous, previous_document = value, document
    return document


def run_app_case(helper, case, *, read_only=False):
    """Launch through the integrated bridge only after complete case preflight."""
    packets = compile_case(case, read_only=read_only)
    # Contract checks need no helper module. The process bridge is imported
    # lazily from the same repository after its separate acceptance/rebase.
    from bridge import Action as WireAction, run_case

    result = run_case(helper, case.initial.text, tuple(WireAction(0, packet) for packet in packets),
                      profile=1 if case.profile == "emacs" else 0, read_only=read_only)
    compare_case(case, result.observations, read_only=read_only)
    return result
