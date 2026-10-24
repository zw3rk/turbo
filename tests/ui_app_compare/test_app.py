#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""D03 RED: fresh real SampleApp processes, both source-supported profiles."""
from dataclasses import replace
import os
from pathlib import Path
from types import MappingProxyType
import unittest

from cases import (atomic_history, boundary_noops, case, clipboard_history,
                   consecutive_clipboard_paste, navigation, refused_writes)
from app_compare import ComparisonFailure, compare_case, run_app_case


class ActualApplication(unittest.TestCase):
    def test_consecutive_clipboard_paste_has_separate_history_and_detects_coalesced_control(self):
        helper = os.environ["UI_NATIVE_PROCESS_BIN"]
        for profile in ("borland", "emacs"):
            inputs = consecutive_clipboard_paste(profile)
            with self.subTest(profile=profile):
                states = run_app_case(helper, inputs).observations
                self.assertEqual([item.primary for item in states],
                                 [b"abc", b"abc", b"abc", b"abc", b"abca",
                                  b"abcaa", b"abca", b"abc", b"abca", b"abcaa"])
                self.assertEqual(states[6].state_id, states[4].state_id)
                self.assertEqual(states[7].state_id, states[0].state_id)
                self.assertEqual(states[8].state_id, states[4].state_id)
                self.assertEqual(states[9].state_id, states[5].state_id)
                self.assertFalse(states[7].can_undo or states[7].dirty)
                self.assertTrue(states[7].can_redo)
                # Known-bad control changes only copied observations after a
                # real successful trace. It does not posit a production bug.
                coalesced = list(states)
                views = tuple(MappingProxyType(dict(view) |
                                               {"cursor": min(view["cursor"], 3),
                                                "anchor": min(view["anchor"], 3)})
                              for view in states[6].views)
                coalesced[6] = replace(states[6], primary=b"abc", cursor=3, anchor=3,
                                       state_id=states[0].state_id, can_undo=False,
                                       dirty=False, views=views)
                with self.assertRaises(ComparisonFailure) as caught:
                    compare_case(inputs, coalesced)
                self.assertEqual((caught.exception.step, caught.exception.field), (6, "primary"))

    def test_fixed_comparisons_use_fresh_processes_in_both_profiles(self):
        helper = os.environ["UI_NATIVE_PROCESS_BIN"]
        for profile in ("borland", "emacs"):
            for builder, text, cursor, anchor, clipboard in (
                    (atomic_history, b"XYabc", 0, 0, b""),
                    (clipboard_history, b"abc", 1, 1, b"bc"),
                    (navigation, b"abcd\nx\nwxyz", 0, 0, b""),
                    (boundary_noops, b"abc", 3, 3, b"")):
                with self.subTest(profile=profile, case=builder.__name__):
                    result = run_app_case(helper, builder(profile))
                    first, last = result.observations[0], result.observations[-1]
                    self.assertEqual((last.primary, last.cursor, last.anchor, last.clipboard),
                                     (text, cursor, anchor, clipboard))
                    self.assertFalse(first.dirty or first.can_undo or first.can_redo)
                    self.assertEqual(first.clipboard, b"")
                    self.assertTrue(result.cleanup_ok)
                    self.assertFalse(Path(result.fixture_directory).exists())

    def test_read_only_completion_preserves_document_selection_and_history(self):
        helper = os.environ["UI_NATIVE_PROCESS_BIN"]
        for profile in ("borland", "emacs"):
            with self.subTest(profile=profile):
                result = run_app_case(helper, refused_writes(profile), read_only=True)
                first, last = result.observations[0], result.observations[-1]
                self.assertEqual((last.primary, last.cursor, last.anchor, last.clipboard),
                                 (b"abc", 2, 0, b"ab"))
                self.assertEqual((last.revision, last.state_id, last.history_bytes),
                                 (first.revision, first.state_id, first.history_bytes))
                self.assertTrue(all(item.status == 0 for item in result.observations))
                self.assertFalse(last.dirty or last.can_undo or last.can_redo or
                                 last.frontend_refusal_available)

    def test_ascii_lf_complete_paste_is_one_atomic_history_unit(self):
        helper = os.environ["UI_NATIVE_PROCESS_BIN"]
        for profile in ("borland", "emacs"):
            inputs = case(b"a\nb", (("insert", (b"X\nY",)), ("undo", ()),
                                    ("redo", ())), profile)
            with self.subTest(profile=profile):
                states = run_app_case(helper, inputs).observations
                self.assertEqual([item.primary for item in states],
                                 [b"a\nb", b"X\nYa\nb", b"a\nb", b"X\nYa\nb"])
                self.assertEqual(states[2].state_id, states[0].state_id)
                self.assertEqual(states[3].state_id, states[1].state_id)
                self.assertFalse(states[2].can_undo)


if __name__ == "__main__":
    unittest.main()
