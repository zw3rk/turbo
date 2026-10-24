# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Literal controls for the bounded D03 runner, not native acceptance evidence."""
from actions import Action, Case, Target, apply_action
from bridge import Result
from campaign_fixture import copied
from generated_ascii import BUDGET
from model_ascii import Document


SPECS = (
    (b"a\nb", (("select", (0, 1)), ("insert", (b"X\nY",)),
                ("navigate", ("document_end", False, 1)), ("undo", ()), ("redo", ()))),
    (b"", (("insert", (b"ab",)), ("insert", (b"X\n",)),
            ("undo", ()), ("undo", ()), ("redo", ()), ("redo", ()))),
    (b"ab", (("insert", (b"X",)), ("insert", (b"Y",)),
              ("undo", ()), ("insert", (b"Z",)))),
    (b"abc", (("select", (0, 2)), ("insert", (b"X",)))),
)

# text, cursor, anchor, revision delta, opaque state, charged history,
# dirty, can_undo, can_redo. These values do not come from model replay.
RECORDS = (
    ((b"a\nb", 0, 0, 0, 17, 0, False, False, False),
     (b"a\nb", 1, 0, 0, 17, 0, False, False, False),
     (b"X\nY\nb", 3, 3, 1, 801, 100, True, True, False),
     (b"X\nY\nb", 5, 5, 1, 801, 100, True, True, False),
     (b"a\nb", 3, 3, 2, 17, 100, False, False, True),
     (b"X\nY\nb", 3, 3, 3, 801, 100, True, True, False)),
    ((b"", 0, 0, 0, 17, 0, False, False, False),
     (b"ab", 2, 2, 1, 801, 100, True, True, False),
     (b"abX\n", 4, 4, 2, 2501, 200, True, True, False),
     (b"ab", 2, 2, 3, 801, 200, True, True, True),
     (b"", 0, 0, 4, 17, 200, False, False, True),
     (b"ab", 0, 0, 5, 801, 200, True, True, True),
     (b"abX\n", 0, 0, 6, 2501, 200, True, True, False)),
    ((b"ab", 0, 0, 0, 17, 0, False, False, False),
     (b"Xab", 1, 1, 1, 801, 100, True, True, False),
     (b"XYab", 2, 2, 2, 2501, 200, True, True, False),
     (b"Xab", 2, 2, 3, 801, 200, True, True, True),
     (b"XaZb", 3, 3, 4, 9901, 200, True, True, False)),
    ((b"abc", 0, 0, 0, 17, 0, False, False, False),
     (b"abc", 2, 0, 0, 17, 0, False, False, False),
     (b"abc", 2, 0, 0, 17, 0, False, False, False)),
)


def concrete(text, steps, profile="borland"):
    initial = Document.create(text, max_bytes=48)
    document, actions = initial, []
    for kind, parameters in steps:
        action = Action(kind, Target.current(document), parameters)
        document = apply_action(document, action, BUDGET)
        actions.append(action)
    return Case(initial, tuple(actions), BUDGET, profile)


def generated_control(profile):
    """A rich finite strategy makes sixteen distinct generation calls feasible."""
    from hypothesis import strategies as st

    def case(number):
        text = bytes(97 + ((number >> bit) & 1) for bit in range(15))
        text += b"a" if profile == "borland" else b"b"
        return concrete(text, (("navigate", ("right", False, 1)),), profile)
    return st.integers(min_value=0, max_value=32767).map(case)


def control_result(index, directory):
    observations = []
    for step, row in enumerate(RECORDS[index]):
        text, cursor, anchor, revision, state, history, dirty, undo, redo = row
        observations.append(copied(step, text, cursor, anchor, revision=41 + revision,
                                   state=state, history=history, dirty=dirty,
                                   undo=undo, redo=redo))
    return Result(tuple(observations), True, b'{"synthetic":"runner control"}\n',
                  b"copied diagnostic\x00\xff", 0, str(directory), "sent")
