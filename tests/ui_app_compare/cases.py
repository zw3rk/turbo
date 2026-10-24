# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Fixed D03 test inputs; actions reuse the existing D02 Case format."""
from actions import Action, Budget, Case, Target, apply_action
from model_ascii import Document, ModelRefusal

BUDGET = Budget(max_actions=16, max_document_bytes=128, max_payload_bytes=16)
WRITES = {"insert", "delete_forward", "backspace", "cut", "paste"}


def case(text, steps, profile="borland", *, read_only=False):
    initial = Document.create(text, document_id=7, generation=3,
                              revision=11, state_id=23, max_bytes=128)
    document, actions = initial, []
    for kind, parameters in steps:
        action = Action(kind, Target.current(document), parameters)
        actions.append(action)
        if read_only and kind in WRITES | {"undo", "redo"}:
            continue
        try:
            document = apply_action(document, action, BUDGET)
        except ModelRefusal:
            if kind not in {"undo", "redo"}:
                raise
    return Case(initial, tuple(actions), BUDGET, profile)


def atomic_history(profile="borland"):
    return case(b"abc", (("insert", (b"X",)), ("insert", (b"Y",)),
                         ("undo", ()), ("redo", ()),
                         ("navigate", ("home", False, 1)),
                         ("delete_forward", ()), ("undo", ()),
                         ("undo", ()), ("redo", ())), profile)


def clipboard_history(profile="borland"):
    return case(b"abc", (("select", (1, 3)), ("copy", ()), ("cut", ()),
                         ("paste", ()), ("delete_forward", ()),
                         ("backspace", ()), ("undo", ()), ("undo", ()),
                         ("redo", ()), ("select", (3, 1)),
                         ("cut", ()), ("undo", ())), profile)


def navigation(profile="borland"):
    return case(b"abcd\nx\nwxyz", (("navigate", ("end", False, 1)),
                                 ("navigate", ("down", False, 1)),
                                 ("navigate", ("down", False, 1)),
                                 ("navigate", ("up", False, 1)),
                                 ("navigate", ("up", False, 1)),
                                 ("select", (6, 2)),
                                 ("navigate", ("left", False, 1)),
                                 ("navigate", ("right", False, 2)),
                                 ("navigate", ("down", True, 1)),
                                 ("navigate", ("document_end", False, 1)),
                                 ("navigate", ("document_start", False, 1))), profile)


def refused_writes(profile="borland"):
    return case(b"abc", (("insert", (b"X",)),
                         ("navigate", ("end", False, 1)),
                         ("backspace", ()), ("select", (0, 2)),
                         ("copy", ()), ("cut", ()), ("paste", ()),
                         ("delete_forward", ()), ("undo", ()),
                         ("redo", ())), profile, read_only=True)


def boundary_noops(profile="borland"):
    return case(b"abc", (("backspace", ()), ("undo", ()), ("redo", ()),
                         ("navigate", ("end", False, 1)),
                         ("delete_forward", ()), ("copy", ()),
                         ("paste", ())), profile)


def consecutive_clipboard_paste(profile="borland"):
    return case(b"abc", (("select", (0, 1)), ("copy", ()),
                         ("navigate", ("document_end", False, 1)),
                         ("paste", ()), ("paste", ()), ("undo", ()),
                         ("undo", ()), ("redo", ()), ("redo", ())), profile)
