# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Actual raw-packet boundary Delete versus a fresh no-edit control.

The requested preferred-column predicate is unqualified until the central
actual-process gate runs. This file does not use app_compare's selection
restoration compiler or read a private preferred-column field.
See docs/handoff/2026-10-04-turbo-testing-app-navigation.md.

SPDX-License-Identifier: Apache-2.0
Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""

import os
from pathlib import Path
import unittest

from bridge import Action, run_case


INITIAL = b"abcd\nx"
FRAME_ALLOWANCE = 32
PACKETS = {
    "borland": (b"\x1b[F", b"\x1b[B", b"\x1b[3~", b"\x1b[A"),
    "emacs": (b"\x05", b"\x0e", b"\x04", b"\x10"),
}


class RawBoundaryDeleteColumn(unittest.TestCase):
    def run_raw(self, profile, include_delete):
        end, down, delete, up = PACKETS[profile]
        packets = (end, down, delete, up) if include_delete else (end, down, up)
        actions = tuple(Action(0, packet, frames=FRAME_ALLOWANCE) for packet in packets)
        self.assertLessEqual(len(actions), 4)
        self.assertLessEqual(sum(len(packet) for packet in packets), 16)
        result = run_case(os.environ["UI_NATIVE_PROCESS_BIN"], INITIAL, actions,
                          profile=1 if profile == "emacs" else 0, timeout=5)
        self.assertTrue(result.cleanup_ok)
        self.assertFalse(Path(result.fixture_directory).exists())
        states = result.observations
        self.assertEqual(len(states), len(actions) + 1)
        first = states[0]
        # native_primary_ reinitializes both views through the public
        # editor_state_init, which zeroes cursor/anchor (not first-line End).
        self.assertEqual((first.cursor, first.anchor), (0, 0))
        self.assertEqual((first.accepted_actions, first.accepted_input), (0, 0))
        initial_views = {(view["id"], view["generation"]) for view in first.views}
        self.assertEqual(len(initial_views), 2)
        expected_input = 0
        for step, item in enumerate(states):
            if step:
                expected_input += len(packets[step - 1])
                self.assertGreaterEqual(item.frames - states[step - 1].frames, 0)
                self.assertLessEqual(item.frames - states[step - 1].frames,
                                     actions[step - 1].frames)
            self.assertEqual(item.step, step)
            self.assertEqual(item.status, 0)
            self.assertEqual(item.primary, INITIAL)
            self.assertEqual((item.document_id, item.generation, item.revision,
                              item.state_id, item.history_bytes),
                             (first.document_id, first.generation, first.revision,
                              first.state_id, first.history_bytes))
            self.assertFalse(item.dirty or item.can_undo or item.can_redo)
            self.assertEqual(item.clipboard, b"")
            self.assertEqual((item.accepted_actions, item.accepted_input),
                             (step, expected_input))
            self.assertEqual({(view["id"], view["generation"]) for view in item.views},
                             initial_views)
            self.assertEqual(item.fields["focus"], first.fields["focus"])
            for view in item.views:
                self.assertEqual((view["document_id"], view["document_generation"],
                                  view["revision"]),
                                 (first.document_id, first.generation, first.revision))
            self.assertFalse(item.capture or item.fields["modal"] or item.fields["help"] or
                             item.fields["done"] or item.fields["failed"])
            self.assertFalse(item.frontend_refusal_available or item.menu_available or
                             item.intended_available or item.run_supported)
        return states

    def test_no_delete_control_returns_to_first_line_byte_four(self):
        for profile in PACKETS:
            with self.subTest(profile=profile):
                states = self.run_raw(profile, False)
                self.assertEqual([(item.cursor, item.anchor) for item in states],
                                 [(0, 0), (4, 4), (6, 6), (4, 4)])

    def test_boundary_delete_preserves_preferred_column_without_edit(self):
        for profile in PACKETS:
            with self.subTest(profile=profile):
                states = self.run_raw(profile, True)
                self.assertEqual([(item.cursor, item.anchor) for item in states],
                                 [(0, 0), (4, 4), (6, 6), (6, 6), (4, 4)])


if __name__ == "__main__":
    unittest.main()
