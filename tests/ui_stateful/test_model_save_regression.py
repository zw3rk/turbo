#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Regression: saved completion must validate records before value equality.

The valid twin retains immutable value semantics for copied save tickets.
See docs/handoff/2026-10-03-turbo-testing-model.md.
"""
from dataclasses import replace
import unittest

from model_ascii import Document, ModelRefusal


class SavedCompletionRegression(unittest.TestCase):
    def document(self):
        return Document.create(b"a", document_id=1, generation=1,
                               revision=1, state_id=1).move_to(1)

    def test_owned_ticket_copy_completes_exact_event_time_identity(self):
        document = self.document()
        pending, ticket = document.begin_save(document.snapshot(), 1)
        copied = replace(ticket, snapshot=replace(ticket.snapshot))
        later = pending.insert(b"b")
        completed = later.complete_save(copied, succeeded=True)
        self.assertEqual((completed.text, completed.state_id), (b"ab", 2))
        self.assertTrue(completed.dirty)
        self.assertFalse(completed.undo().dirty)
        self.assertEqual(pending.snapshot(), document.snapshot())
        with self.assertRaises(ModelRefusal):
            completed.complete_save(copied, succeeded=True)

    def test_equal_but_malformed_completion_refuses_without_consuming(self):
        document = self.document()
        pending, ticket = document.begin_save(document.snapshot(), 1)
        malformed = [replace(ticket, request_id=True)]
        for field in ("document_id", "generation", "revision", "state_id",
                      "cursor", "anchor"):
            malformed.append(replace(ticket, snapshot=replace(
                ticket.snapshot, **{field: True})))
        malformed.extend((
            replace(ticket, snapshot=replace(ticket.snapshot, text=bytearray(b"a"))),
            replace(ticket, snapshot=replace(ticket.snapshot, clipboard=bytearray())),
        ))
        before = pending.snapshot()
        for candidate in malformed:
            with self.subTest(candidate=candidate):
                # bool/int and bytearray/bytes equality cannot validate a record.
                self.assertEqual(candidate, ticket)
                with self.assertRaises(ModelRefusal):
                    pending.complete_save(candidate, succeeded=True)
                self.assertEqual(pending.snapshot(), before)
        self.assertFalse(pending.complete_save(ticket, succeeded=True).dirty)

    def test_begin_save_validates_snapshot_view_and_clipboard_fields(self):
        document = self.document()
        snapshot = document.snapshot()
        for changes in ({"cursor": True}, {"anchor": True}, {"cursor": 2},
                        {"anchor": -1}, {"clipboard": bytearray()},
                        {"clipboard": b"\t"}):
            with self.subTest(changes=changes), self.assertRaises(ModelRefusal):
                document.begin_save(replace(snapshot, **changes), 1)
        pending, ticket = document.begin_save(replace(snapshot), 1)
        self.assertFalse(pending.complete_save(ticket, succeeded=True).dirty)


if __name__ == "__main__":
    unittest.main()
