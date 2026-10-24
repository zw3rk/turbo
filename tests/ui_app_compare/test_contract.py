#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""D03 RED: hand-computable copied observations and wire mapping demand.

Contract: compile_case(Case, read_only=False) returns one bytes packet per D02
action. compare_case(Case, copied_observations, read_only=False) returns the
final independent Document or raises ComparisonFailure with step/field.
Model labels are local; initial app IDs/revision/state come from observation 0.
No saved-file, timed input, Run, menu or private frontend oracle is required.
"""
from dataclasses import replace
from types import MappingProxyType, SimpleNamespace
import unittest

from actions import Action, Case, Target
from model_ascii import Document
from cases import (BUDGET, atomic_history, boundary_noops, case,
                   clipboard_history, consecutive_clipboard_paste,
                   navigation, refused_writes)
from app_compare import ComparisonFailure, compare_case, compile_case

HOME = b"\x1b[1;5H"
RIGHT = b"\x1b[C"
SHIFT_RIGHT = b"\x1b[1;2C"
SHIFT_LEFT = b"\x1b[1;2D"


def selected(anchor, cursor):
    movement = SHIFT_RIGHT if cursor >= anchor else SHIFT_LEFT
    return HOME + RIGHT * anchor + movement * abs(cursor - anchor)


def observed(step, text=b"abc", cursor=0, anchor=None, *, revision=41,
             state=17, clipboard=b"", undo=False, redo=False, dirty=False,
             history=0):
    anchor = cursor if anchor is None else anchor
    views = tuple(MappingProxyType({"id": identity, "generation": 12,
                                   "document_id": 100001,
                                   "document_generation": 9,
                                   "revision": revision,
                                   "cursor": cursor if identity == 200002 else 0,
                                   "anchor": anchor if identity == 200002 else 0,
                                   "scroll_x": 0, "scroll_y": 0,
                                   "overwrite": False})
                  for identity in (200001, 200002))
    return SimpleNamespace(step=step, primary=text, cursor=cursor, anchor=anchor,
                           document_id=100001, generation=9, revision=revision,
                           state_id=state, history_bytes=history, dirty=dirty,
                           can_undo=undo, can_redo=redo, clipboard=clipboard,
                           views=views, status=0, capture=0,
                           menu_available=False, intended_available=False,
                           frontend_refusal_available=False, run_supported=False,
                           fields=MappingProxyType({"focus": 200002,
                                                    "modal": False, "help": False,
                                                    "done": False, "failed": False}))


def changed(item, **fields):
    return SimpleNamespace(**(vars(item) | fields))


def atomic_observations():
    # App state IDs are opaque and intentionally differ from model labels.
    return (observed(0),
            observed(1, b"Xabc", 1, revision=42, state=801, undo=True, dirty=True, history=100),
            observed(2, b"XYabc", 2, revision=43, state=2501, undo=True, dirty=True, history=200),
            observed(3, b"Xabc", 2, revision=44, state=801, undo=True, redo=True, dirty=True, history=200),
            observed(4, b"XYabc", 2, revision=45, state=2501, undo=True, dirty=True, history=200),
            observed(5, b"XYabc", 0, revision=45, state=2501, undo=True, dirty=True, history=200),
            observed(6, b"Yabc", 0, revision=46, state=5005, undo=True, dirty=True, history=300),
            observed(7, b"XYabc", 0, revision=47, state=2501, undo=True, redo=True, dirty=True, history=300),
            observed(8, b"Xabc", 0, revision=48, state=801, undo=True, redo=True, dirty=True, history=300),
            observed(9, b"XYabc", 0, revision=49, state=2501, undo=True, redo=True, dirty=True, history=300))


class MappingContract(unittest.TestCase):
    def test_packets_use_atomic_paste_and_profile_navigation(self):
        for profile, home, deletion in (("borland", b"\x1b[H", b"\x1b[3~"),
                                        ("emacs", b"\x01", b"\x04")):
            with self.subTest(profile=profile):
                packets = compile_case(atomic_history(profile))
                self.assertIsInstance(packets, tuple)
                self.assertTrue(all(type(packet) is bytes for packet in packets))
                self.assertEqual(packets[:4],
                                 (b"\x1b[200~X\x1b[201~", b"\x1b[200~Y\x1b[201~",
                                  b"\x1b[23~", b"\x1b[24~"))
                self.assertEqual(packets[4], home)
                self.assertEqual(packets[5], selected(0, 0) + deletion)
                self.assertEqual(packets[6:], (b"\x1b[23~", b"\x1b[23~", b"\x1b[24~"))

    def test_selection_macros_clipboard_and_explicit_delete_group_breaks(self):
        for profile, copy, cut, paste, deletion in (
                ("borland", b"\x1b[2;5~", b"\x1b[3;2~", b"\x1b[2;2~", b"\x1b[3~"),
                ("emacs", b"\x1b[119;3u", b"\x17", b"\x19", b"\x04")):
            with self.subTest(profile=profile):
                packets = compile_case(clipboard_history(profile))
                self.assertEqual(packets[0], selected(1, 3))
                self.assertEqual(packets[1:4], (copy, cut, paste))
                self.assertEqual(packets[4], selected(3, 3) + deletion)
                self.assertEqual(packets[5], selected(3, 3) + b"\x7f")
                self.assertEqual(packets[9], selected(3, 1))
                self.assertEqual(packets[10], cut)

    def test_navigation_count_extension_and_lf_insertion(self):
        steps = (("navigate", ("right", False, 2)),
                 ("navigate", ("down", True, 1)), ("insert", (b"A\nB",)))
        self.assertEqual(compile_case(case(b"ab\ncd", steps)),
                         (RIGHT * 2, b"\x1b[1;2B", b"\x1b[200~A\nB\x1b[201~"))
        self.assertEqual(compile_case(case(b"ab\ncd", steps, "emacs")),
                         (b"\x06" * 2, b"\x1b[110;6u", b"\x1b[200~A\nB\x1b[201~"))

    def test_refused_history_and_read_only_packets_remain_concrete(self):
        self.assertEqual(len(compile_case(boundary_noops())), 7)
        self.assertEqual(len(compile_case(refused_writes(), read_only=True)), 10)

    def test_preflight_rejects_stale_ranges_sizes_and_uncharacterized_actions(self):
        base = case(b"abc", ())
        current = Target.current(base.initial)
        invalid = (Action("insert", replace(current, document_id=8), (b"X",)),
                   Action("select", current, (0, 4)),
                   Action("navigate", current, ("left", False, 9)),
                   Action("insert", current, (b"X" * 17,)),
                   Action("insert", current, (b"\0",)),
                   Action("insert", current, (b"",)),
                   Action("unknown", current))
        for action in invalid:
            with self.subTest(action=action), self.assertRaises(ValueError):
                compile_case(replace(base, actions=(action,)))
        identical = case(b"abc", (("select", (0, 2)), ("insert", (b"ab",))))
        with self.assertRaisesRegex(ValueError, "identical|character"):
            compile_case(identical)
        with self.assertRaises(ValueError):
            compile_case(replace(base, actions=(Action("copy", current),) * 17))
        with self.assertRaises(ValueError):
            compile_case(replace(base, initial=base.initial.select(0, 1)))
        large = Document.create(b"x" * 129, max_bytes=129)
        with self.assertRaises(ValueError):
            compile_case(Case(large, (), replace(BUDGET, max_document_bytes=129), "borland"))


class ObservationContract(unittest.TestCase):
    def test_consecutive_clipboard_paste_distinguishes_coalesced_undo_control(self):
        snapshots = (observed(0), observed(1, cursor=1, anchor=0),
                     observed(2, cursor=1, anchor=0, clipboard=b"a"),
                     observed(3, cursor=3, clipboard=b"a"),
                     observed(4, b"abca", 4, revision=42, state=801,
                              clipboard=b"a", undo=True, dirty=True, history=100),
                     observed(5, b"abcaa", 5, revision=43, state=2501,
                              clipboard=b"a", undo=True, dirty=True, history=200),
                     observed(6, b"abca", 4, revision=44, state=801,
                              clipboard=b"a", undo=True, redo=True, dirty=True, history=200),
                     observed(7, cursor=3, revision=45, clipboard=b"a", redo=True, history=200),
                     observed(8, b"abca", 3, revision=46, state=801,
                              clipboard=b"a", undo=True, redo=True, dirty=True, history=200),
                     observed(9, b"abcaa", 3, revision=47, state=2501,
                              clipboard=b"a", undo=True, dirty=True, history=200))
        for profile in ("borland", "emacs"):
            inputs = consecutive_clipboard_paste(profile)
            with self.subTest(profile=profile):
                result = compare_case(inputs, snapshots)
                self.assertEqual((result.text, result.cursor, result.clipboard), (b"abcaa", 3, b"a"))
                coalesced = list(snapshots)
                coalesced[6] = observed(6, cursor=3, revision=44, clipboard=b"a",
                                        redo=True, history=200)
                with self.assertRaises(ComparisonFailure) as caught:
                    compare_case(inputs, coalesced)
                self.assertEqual((caught.exception.step, caught.exception.field), (6, "primary"))

    def test_opaque_initial_ids_revision_offset_and_history_return(self):
        for profile in ("borland", "emacs"):
            with self.subTest(profile=profile):
                result = compare_case(atomic_history(profile), atomic_observations())
                self.assertEqual((result.text, result.cursor, result.anchor), (b"XYabc", 0, 0))
                self.assertEqual(result.document_id, 7)
                self.assertEqual(result.state_id, 25)
                self.assertEqual(result.revision, 19)
                self.assertTrue(result.can_undo and result.can_redo and result.dirty)

    def test_vertical_preferred_column_selection_and_boundary_noops(self):
        text = b"abcd\nx\nwxyz"
        positions = ((0, 0), (4, 4), (6, 6), (11, 11), (6, 6), (4, 4),
                     (2, 6), (2, 2), (4, 4), (6, 4), (11, 11), (0, 0))
        snapshots = tuple(observed(index, text, cursor, anchor)
                          for index, (cursor, anchor) in enumerate(positions))
        result = compare_case(navigation(), snapshots)
        self.assertEqual((result.text, result.cursor, result.anchor), (text, 0, 0))
        positions = (0, 0, 0, 0, 3, 3, 3, 3)
        result = compare_case(boundary_noops(), tuple(observed(index, cursor=cursor)
                                                    for index, cursor in enumerate(positions)))
        self.assertFalse(result.can_undo or result.can_redo or result.dirty)

    def test_read_only_edits_preserve_selection_history_and_allow_copy(self):
        positions = ((0, 0), (0, 0), (3, 3), (3, 3), (2, 0), (2, 0),
                     (2, 0), (2, 0), (2, 0), (2, 0), (2, 0))
        snapshots = tuple(observed(index, cursor=cursor, anchor=anchor,
                                   clipboard=b"ab" if index >= 5 else b"")
                          for index, (cursor, anchor) in enumerate(positions))
        result = compare_case(refused_writes(), snapshots, read_only=True)
        self.assertEqual((result.text, result.cursor, result.anchor, result.clipboard),
                         (b"abc", 2, 0, b"ab"))
        self.assertFalse(result.dirty or result.can_undo or result.can_redo)

    def test_changed_bytes_cursor_selection_history_and_identity_fail_at_step(self):
        mutations = (("primary", b"ZZabc"), ("cursor", 3), ("anchor", 1),
                     ("revision", 44), ("document_id", 100002), ("generation", 10),
                     ("can_undo", False), ("can_redo", True), ("dirty", False),
                     ("clipboard", b"unexpected"), ("status", 2))
        for field, value in mutations:
            snapshots = list(atomic_observations())
            snapshots[2] = changed(snapshots[2], **{field: value})
            with self.subTest(field=field), self.assertRaises(ComparisonFailure) as caught:
                compare_case(atomic_history(), snapshots)
            self.assertEqual(caught.exception.step, 2)
            self.assertEqual(caught.exception.field, field)

    def test_state_ledger_refuses_reused_new_state_and_wrong_undo_identity(self):
        for step, state in ((2, 801), (3, 17), (4, 5005)):
            snapshots = list(atomic_observations())
            snapshots[step] = changed(snapshots[step], state_id=state)
            with self.subTest(step=step), self.assertRaises(ComparisonFailure) as caught:
                compare_case(atomic_history(), snapshots)
            self.assertEqual((caught.exception.step, caught.exception.field), (step, "state_id"))

    def test_shared_view_identity_revision_and_count_are_not_optional(self):
        for mutation in ("document_id", "document_generation", "revision", "id"):
            snapshots = list(atomic_observations())
            views = list(snapshots[2].views)
            views[0] = MappingProxyType(dict(views[0]) | {mutation: views[0][mutation] + 1})
            snapshots[2] = changed(snapshots[2], views=tuple(views))
            with self.subTest(mutation=mutation), self.assertRaises(ComparisonFailure):
                compare_case(atomic_history(), snapshots)
        snapshots[2] = changed(atomic_observations()[2], views=())
        with self.assertRaises(ComparisonFailure):
            compare_case(atomic_history(), snapshots)

    def test_missing_malformed_and_unavailable_capability_observations_fail(self):
        valid = atomic_observations()
        for snapshots in (valid[:-1], valid + (valid[-1],), (None,) + valid[1:]):
            with self.subTest(count=len(snapshots)), self.assertRaises(ComparisonFailure):
                compare_case(atomic_history(), snapshots)
        for field, value in (("primary", bytearray(b"XYabc")), ("cursor", True),
                             ("anchor", -1), ("state_id", True), ("can_undo", 1),
                             ("menu_available", True), ("intended_available", True),
                             ("frontend_refusal_available", True), ("run_supported", True)):
            snapshots = list(valid)
            snapshots[2] = changed(snapshots[2], **{field: value})
            with self.subTest(field=field), self.assertRaises(ComparisonFailure):
                compare_case(atomic_history(), snapshots)

    def test_refused_history_memory_and_saved_identity_relationship_stay_equal(self):
        inputs = boundary_noops()
        good = tuple(observed(index, cursor=0 if index < 4 else 3) for index in range(8))
        self.assertEqual(compare_case(inputs, good).text, b"abc")
        for field, value in (("history_bytes", 100), ("state_id", 801), ("dirty", True)):
            snapshots = list(good)
            snapshots[1] = changed(snapshots[1], **{field: value})
            with self.subTest(field=field), self.assertRaises(ComparisonFailure):
                compare_case(inputs, snapshots)


if __name__ == "__main__":
    unittest.main()
