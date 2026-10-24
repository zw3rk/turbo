#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Characterize a read-only edit between vertical movements through SampleApp.

Review hypothesis 2026-10-03: selection-restoration macros can clear the
preferred column before a refused write. This is unverified until the actual
production-path gate runs; see docs/handoff/2026-10-03-turbo-testing-model-app.md.
The oracle uses public copied cursor/content/history observations only.
"""
import os
import unittest

from app_compare import run_app_case
from cases import case


class ReadOnlyPreferredColumn(unittest.TestCase):
    def assert_no_edits(self, states):
        first = states[0]
        for item in states:
            self.assertEqual(item.primary, b"abcd\nx\nwxyz")
            self.assertEqual((item.revision, item.state_id, item.history_bytes),
                             (first.revision, first.state_id, first.history_bytes))
            self.assertFalse(item.dirty or item.can_undo or item.can_redo)
            self.assertEqual(item.status, 0)

    def test_no_edit_control_retains_vertical_column(self):
        helper = os.environ["UI_NATIVE_PROCESS_BIN"]
        for profile in ("borland", "emacs"):
            inputs = case(b"abcd\nx\nwxyz", (("navigate", ("end", False, 1)),
                                            ("navigate", ("down", False, 1)),
                                            ("navigate", ("down", False, 1))),
                          profile, read_only=True)
            with self.subTest(profile=profile):
                states = run_app_case(helper, inputs, read_only=True).observations
                self.assertEqual([item.cursor for item in states], [0, 4, 6, 11])
                self.assertEqual([item.anchor for item in states], [0, 4, 6, 11])
                self.assert_no_edits(states)

    def test_refused_delete_and_backspace_retain_vertical_column(self):
        helper = os.environ["UI_NATIVE_PROCESS_BIN"]
        for profile in ("borland", "emacs"):
            for operation in ("backspace", "delete_forward"):
                inputs = case(b"abcd\nx\nwxyz", (("navigate", ("end", False, 1)),
                                                ("navigate", ("down", False, 1)),
                                                (operation, ()),
                                                ("navigate", ("down", False, 1))),
                              profile, read_only=True)
                with self.subTest(profile=profile, operation=operation):
                    states = run_app_case(helper, inputs, read_only=True).observations
                    self.assertEqual([item.cursor for item in states], [0, 4, 6, 6, 11])
                    self.assertEqual([item.anchor for item in states], [0, 4, 6, 6, 11])
                    self.assert_no_edits(states)


if __name__ == "__main__":
    unittest.main()
