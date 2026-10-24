#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Final successful writes must still meet the input and session deadlines.

Issue and scope: docs/handoff/2026-10-03-turbo-testing-pty-review.md.
The clock and write result are scripted; no child, fd or real wait is used.
"""
import sys
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from pty_session import Budgets, PTYSession, SessionError


class PTYFinalWriteDeadlineReview(unittest.TestCase):
    def write_case(self, final_time, session_s, refusal=None):
        now = [1000.0]
        sent = []

        def final_write(fd, data):
            self.assertEqual(fd, 71)
            sent.append(bytes(data))
            now[0] = final_time
            return len(data)

        with mock.patch("pty_session.time.monotonic", side_effect=lambda: now[0]):
            session = PTYSession(71, None, object(), ["scripted"], 80, 25,
                                 False, False, Budgets(input_s=1.0, session_s=session_s), None)
            with mock.patch("pty_session.os.write", side_effect=final_write):
                if refusal:
                    with self.assertRaisesRegex(SessionError, refusal):
                        session.write(b"actual")
                else:
                    self.assertEqual(session.write(b"actual"), 6)
            records = session.records()["records"]
        self.assertEqual(sent, [b"actual"])
        self.assertEqual(session._input_total, 6)
        chunks = [item for item in records if item["kind"] == "write_chunk"]
        self.assertEqual(len(chunks), 1)
        self.assertEqual(bytes.fromhex(chunks[0]["bytes_hex"]), b"actual")
        self.assertEqual(chunks[0]["byte_len"], 6)
        self.assertEqual(chunks[0]["offset"], 0)
        summaries = [item for item in records if item["kind"] == "write"]
        if refusal:
            self.assertEqual(summaries, [], "late send must not record call success")
        else:
            self.assertEqual(len(summaries), 1)
            self.assertEqual(bytes.fromhex(summaries[0]["bytes_hex"]), b"actual")

    def test_final_write_past_input_deadline_refuses_with_bytes_kept(self):
        self.write_case(1001.01, 10.0, "input budget exhausted")

    def test_final_write_before_input_deadline_succeeds(self):
        self.write_case(1000.99, 10.0)

    def test_final_write_past_session_deadline_refuses_with_bytes_kept(self):
        self.write_case(1000.51, 0.5, "session budget exhausted")

    def test_final_write_before_session_deadline_succeeds(self):
        self.write_case(1000.49, 0.5)


if __name__ == "__main__":
    unittest.main()
