#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Hand-computable D01 examples; no app, generator or filesystem effects."""
from dataclasses import FrozenInstanceError, replace
import unittest

from model_ascii import Document, Edit, ModelRefusal, MAX_BYTES, MAX_EDITS, MAX_ID


class AsciiDocument(unittest.TestCase):
    def doc(self, text=b"abc", **kwargs):
        return Document.create(text, document_id=7, generation=2,
                               revision=11, state_id=23, **kwargs)

    def refused(self, document, operation):
        before = document.snapshot()
        with self.assertRaises(ModelRefusal):
            operation()
        self.assertEqual(document.snapshot(), before)

    def test_fresh_immutable_examples_and_empty_document(self):
        first = self.doc(b"")
        second = self.doc(b"")
        self.assertEqual((first.text, first.cursor, first.anchor), (b"", 0, 0))
        self.assertFalse(first.dirty or first.can_undo or first.can_redo)
        changed = first.insert(b"A\nB")
        self.assertEqual(changed.text, b"A\nB")
        self.assertEqual((changed.cursor, changed.anchor), (3, 3))
        self.assertEqual(first.text, b"")
        self.assertEqual(second.text, b"")
        with self.assertRaises(FrozenInstanceError):
            changed.cursor = 0

    def test_insert_selection_and_forward_backward_delete(self):
        original = self.doc(b"abc\ndef")
        inserted = original.move_to(3).insert(b"X\n")
        self.assertEqual(inserted.text, b"abcX\n\ndef")
        self.assertEqual((inserted.cursor, inserted.anchor), (5, 5))
        self.assertEqual(inserted.backspace().text, b"abcX\ndef")
        self.assertEqual(original.move_to(3).delete_forward().text, b"abcdef")
        replaced = original.select(6, 4).insert(b"Z")
        self.assertEqual(replaced.text, b"abc\nZf")
        self.assertEqual((replaced.cursor, replaced.anchor), (5, 5))
        self.assertEqual(original.select(1, 3).delete_forward().text, b"a\ndef")
        self.assertIs(original.backspace(), original)
        end = original.move_to(len(original.text))
        self.assertIs(end.delete_forward(), end)

    def test_navigation_selection_collapse_and_extension(self):
        document = self.doc(b"abc\ndef").move_to(2)
        self.assertEqual(document.navigate("home").cursor, 0)
        self.assertEqual(document.navigate("end").cursor, 3)
        self.assertEqual(document.navigate("document_end").cursor, 7)
        self.assertEqual(document.navigate("document_start").cursor, 0)
        self.assertEqual(document.navigate("left", count=20).cursor, 0)
        self.assertEqual(document.navigate("right", count=20).cursor, 7)
        selected = document.select(1, 3)
        self.assertEqual(selected.navigate("left").selection, (1, 1))
        self.assertEqual(selected.navigate("right").selection, (3, 3))
        extended = selected.navigate("left", extend=True)
        self.assertEqual((extended.anchor, extended.cursor), (1, 2))
        self.assertEqual(document.move_to(5, extend=True).selection, (2, 5))
        self.assertIs(selected.navigate("left", count=0), selected)

    def test_vertical_navigation_retains_preferred_column(self):
        document = self.doc(b"abcd\nx\nabcdef\n").move_to(3)
        short = document.navigate("down")
        self.assertEqual(short.cursor, 6)  # x's end: column 3 clamps to 1.
        longer = short.navigate("down")
        self.assertEqual(longer.cursor, 10)  # Third row, column 3.
        self.assertEqual(longer.navigate("up").navigate("up").cursor, 3)
        self.assertEqual(longer.navigate("down").cursor, 14)  # Empty last row.
        self.assertEqual(short.navigate("left").navigate("down").cursor, 7)

    def test_copy_cut_paste_preserve_owned_clipboard_across_history(self):
        original = self.doc(b"alpha\nbeta")
        copied = original.select(0, 5).copy()
        self.assertEqual(copied.clipboard, b"alpha")
        self.assertEqual(original.clipboard, b"")
        self.assertEqual(copied.revision, original.revision)
        self.assertFalse(copied.can_undo)
        pasted = copied.navigate("document_end").paste()
        self.assertEqual(pasted.text, b"alpha\nbetaalpha")
        self.assertEqual(pasted.cursor, 15)
        self.assertEqual(pasted.undo().text, original.text)
        self.assertEqual(pasted.undo().clipboard, b"alpha")
        cut = copied.select(10, 6).cut()
        self.assertEqual((cut.text, cut.clipboard), (b"alpha\n", b"beta"))
        self.assertEqual((cut.cursor, cut.anchor), (6, 6))
        restored = cut.undo()
        self.assertEqual(restored.text, b"alpha\nbeta")
        self.assertEqual(restored.clipboard, b"beta")
        self.assertEqual((restored.cursor, restored.anchor), (6, 6))
        collapsed = restored.move_to(0)
        self.assertIs(collapsed.copy(), collapsed)
        self.assertIs(collapsed.cut(), collapsed)
        self.assertIs(original.paste(), original)

    def test_each_content_operation_is_one_explicit_undo_unit(self):
        original = self.doc()
        once = original.insert(b"X")
        twice = once.insert(b"Y")
        self.assertEqual(twice.text, b"XYabc")
        self.assertEqual(twice.undo().text, b"Xabc")
        self.assertEqual(twice.undo().undo().text, b"abc")
        edited = original.move_to(2).transaction(
            (Edit(1, 2, b"B"), Edit(0, 1, b"A")), base_revision=11)
        self.assertEqual(edited.text, b"ABc")
        self.assertEqual(edited.revision, 12)
        self.assertEqual(edited.undo().text, b"abc")
        self.assertFalse(edited.undo().can_undo)
        self.assertEqual(edited.undo().redo().text, b"ABc")

    def test_net_noop_preserves_view_revision_saved_identity_and_redo(self):
        document = self.doc().insert(b"X").undo().select(0, 2).copy()
        before = document.snapshot()
        no_change = document.transaction((Edit(0, 0, b"Z"), Edit(0, 1, b"")))
        self.assertIs(no_change, document)
        self.assertEqual(no_change.snapshot(), before)
        self.assertTrue(no_change.can_redo)
        self.assertIs(document.transaction((Edit(0, 1, b"a"),)), document)
        self.assertIs(document.transaction(()), document)
        self.assertEqual(document.redo().text, b"Xabc")

    def test_undo_redo_restore_content_identity_and_clamp_current_view(self):
        original = self.doc(b"ab").move_to(2)
        longer = original.insert(b"XYZ")
        self.assertEqual((longer.cursor, longer.anchor), (5, 5))
        restored = longer.undo()
        self.assertEqual(restored.text, b"ab")
        self.assertEqual(restored.state_id, original.state_id)
        self.assertEqual((restored.cursor, restored.anchor), (2, 2))
        self.assertEqual(restored.revision, longer.revision + 1)
        replayed = restored.redo()
        self.assertEqual(replayed.state_id, longer.state_id)
        self.assertEqual((replayed.cursor, replayed.anchor), (2, 2))
        self.assertEqual(replayed.revision, restored.revision + 1)
        branch = restored.insert(b"!")
        self.assertNotEqual(branch.state_id, longer.state_id)
        self.assertFalse(branch.can_redo)

    def test_saved_event_time_state_and_undo_dirty_relation(self):
        original = self.doc()
        changed = original.insert(b"X")
        pending, ticket = changed.begin_save(changed.snapshot(), 10)
        later = pending.insert(b"Y")
        saved = later.complete_save(ticket, succeeded=True)
        self.assertEqual(saved.text, b"XYabc")
        self.assertTrue(saved.dirty)
        self.assertFalse(saved.undo().dirty)
        self.assertTrue(saved.undo().undo().dirty)
        self.assertFalse(saved.undo().undo().redo().dirty)

    def test_failed_save_consumes_decision_without_marking_clean(self):
        document = self.doc().insert(b"X")
        pending, ticket = document.begin_save(document.snapshot(), 1)
        failed = pending.complete_save(ticket, succeeded=False)
        self.assertTrue(failed.dirty)
        self.assertEqual(failed.revision, document.revision)
        self.refused(failed, lambda: failed.complete_save(ticket, succeeded=True))

    def test_saved_snapshot_identity_fields_and_completion_flags_are_strict(self):
        document = Document.create(b"a")
        for snapshot in (replace(document.snapshot(), document_id=True),
                         replace(document.snapshot(), generation=True),
                         replace(document.snapshot(), revision=True),
                         replace(document.snapshot(), state_id=True),
                         None):
            with self.subTest(snapshot=snapshot):
                self.refused(document, lambda: document.begin_save(snapshot, 1))
        pending, ticket = document.begin_save(document.snapshot(), 1)
        self.refused(pending, lambda: pending.complete_save(ticket, succeeded=1))
        self.refused(pending, lambda: pending.complete_save(None, succeeded=True))
        self.assertFalse(pending.complete_save(ticket, succeeded=True).dirty)

    def test_superseded_duplicate_foreign_and_forged_saved_identities(self):
        document = self.doc().insert(b"X")
        first, old = document.begin_save(document.snapshot(), 1)
        second, newest = first.begin_save(first.snapshot(), 2)
        self.refused(second, lambda: second.complete_save(old, succeeded=True))
        saved = second.complete_save(newest, succeeded=True)
        self.assertFalse(saved.dirty)
        self.refused(saved, lambda: saved.complete_save(newest, succeeded=True))
        self.refused(saved, lambda: saved.begin_save(saved.snapshot(), 2))
        foreign = self.doc(b"Xabc").snapshot()
        self.refused(document, lambda: document.begin_save(foreign, 3))
        for bad in (replace(document.snapshot(), document_id=8),
                    replace(document.snapshot(), generation=3),
                    replace(document.snapshot(), state_id=999),
                    replace(document.snapshot(), text=b"forged")):
            with self.subTest(snapshot=bad):
                self.refused(document, lambda: document.begin_save(bad, 3))

    def test_invalid_initial_text_identity_and_request_types(self):
        for text in ("abc", bytearray(b"abc"), b"\x00", b"\r", b"\t", b"\x80"):
            with self.subTest(text=text), self.assertRaises(ModelRefusal):
                self.doc(text)
        for kwargs in ({"document_id": 0}, {"generation": 0},
                       {"document_id": True}, {"state_id": -1},
                       {"revision": MAX_ID + 1}):
            with self.subTest(kwargs=kwargs), self.assertRaises(ModelRefusal):
                Document.create(b"", **kwargs)
        document = self.doc()
        for bad in (-1, 4, True, "1"):
            self.refused(document, lambda: document.move_to(bad))
        for bad in (0, -1, True, MAX_ID + 1):
            self.refused(document, lambda: document.begin_save(document.snapshot(), bad))
        self.refused(document, lambda: document.navigate("unknown"))
        self.refused(document, lambda: document.navigate("left", count=-1))
        self.refused(document, lambda: document.navigate("right", count=MAX_BYTES + 1))
        self.refused(document, lambda: document.move_to(1, extend=1))
        self.refused(document, lambda: document.select(-1, 1))
        self.refused(document, lambda: document.insert(b"\x00"))

    def test_factory_rejects_private_history_options(self):
        with self.assertRaises(TypeError):
            Document.create(b"a", _known=())

    def test_refused_transaction_is_atomic_including_sequential_ranges(self):
        document = self.doc()
        for edits in ((Edit(-1, 0, b""),), (Edit(2, 1, b""),),
                      (Edit(0, 4, b""),), (Edit(0, 1, b"\x80"),),
                      (Edit(0, 3, b""), Edit(1, 1, b"X")),
                      ("not an edit",)):
            with self.subTest(edits=edits):
                self.refused(document, lambda: document.transaction(edits))
        self.refused(document, lambda: document.transaction([Edit(0, 0, b"X")]))
        self.refused(document, lambda: document.transaction((Edit(0, 0, b"X"),), base_revision=10))
        self.refused(document, lambda: document.transaction((Edit(0, 0, b""),) * (MAX_EDITS + 1)))
        self.refused(document, lambda: document.undo())
        self.refused(document, lambda: document.redo())

    def test_byte_history_and_counter_bounds_have_positive_twins(self):
        empty = self.doc(b"", max_bytes=0)
        self.assertIs(empty.insert(b""), empty)
        self.refused(empty, lambda: empty.insert(b"x"))
        document = self.doc(b"ab", max_bytes=3).move_to(2)
        full = document.insert(b"c")
        self.assertEqual(full.text, b"abc")
        self.refused(full, lambda: full.insert(b"d"))
        with self.assertRaises(ModelRefusal):
            self.doc(b"a" * (MAX_BYTES + 1))
        limited = self.doc(max_history=1).insert(b"X")
        self.assertTrue(limited.can_undo)
        self.refused(limited, lambda: limited.insert(b"Y"))
        self.assertIs(limited.transaction((Edit(0, 1, b"X"),)), limited)
        for kwargs in ({"revision": MAX_ID}, {"state_id": MAX_ID}):
            document = Document.create(b"a", **kwargs)
            self.assertIs(document.transaction(()), document)
            self.refused(document, lambda: document.insert(b"X"))


if __name__ == "__main__":
    unittest.main()
