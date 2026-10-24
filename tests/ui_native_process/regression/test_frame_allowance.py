#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Review regression: validate each submitted frame allowance, not only 32.

Synthetic protocol observations isolate parent evidence validation. They do
not claim that the C runner produces these application states or exceeds its
own allowance. See docs/handoff/2026-10-03-turbo-testing-native-process.md.
"""
import copy
import json
import os
import sys
import unittest

import bridge

FAKE_HELPER = ("import sys; sys.stdin.buffer.read(); "
               "sys.stdout.write(sys.argv[1]); sys.stdout.flush()")


def response(deltas, *, status=0, accepted=True, done=False, failed=False):
    record = {
        "type": "observation", "version": 1, "source_version": "0.4.0",
        "step": 0, "status": 0,
        "primary": {"hex": "616263", "id": 1, "generation": 1,
                    "revision": 0, "state_id": 0, "history_bytes": 0,
                    "dirty": False, "can_undo": False, "can_redo": False},
        "document_count": 1, "views": [], "active_view": None,
        "active_window": 0, "focus": 0, "columns": 80, "rows": 24,
        "capture": 0, "barrier": 0, "modal": False, "help": False,
        "done": done, "failed": failed, "run_supported": False,
        "menu_available": False, "intended_available": False,
        "frontend_refusal_available": False, "clipboard_hex": "",
        "accepted_actions": 0, "accepted_input": 0, "frames": 1,
        "debt": {"unwritten_input": 0, "retained_output": 0,
                 "maintenance_delay_ms": 0, "wakeup_deadline_ms": 0,
                 "pipe_readable": False, "input_queued": False,
                 "maintenance": False, "physical_output": False,
                 "redraw": False, "paste_active": False,
                 "paste_draining": False, "proposal": False,
                 "paste_receipt": False, "retry": False,
                 "search_request": False, "search_ack": False,
                 "barrier": False, "capture": False, "wakeup": False},
        "status_hex": "", "refusal_hex": "",
    }
    records = [copy.deepcopy(record)]
    for step, delta in enumerate(deltas, 1):
        record["step"] = step
        record["status"] = status
        record["accepted_actions"] = step if accepted else 0
        record["frames"] += delta
        records.append(copy.deepcopy(record))
    records.append({"type": "cleanup", "version": 1, "allocator_blocks": 0,
                    "allocator_bytes": 0, "open_fds": 0, "app_clean": True,
                    "fixture_removed": True, "ok": True})
    return b"".join(json.dumps(item, separators=(",", ":")).encode() + b"\n"
                    for item in records)


class FrameAllowance(unittest.TestCase):
    def invoke(self, actions, raw):
        self.assertLessEqual(len(raw), 4096, "bounded fake-helper argument")
        return bridge.run_case((sys.executable, "-c", FAKE_HELPER, raw.decode()),
                               b"abc", actions)

    def assert_rejected(self, actions, raw):
        with self.assertRaises(bridge.BridgeFailure) as raised:
            self.invoke(actions, raw)
        failure = raised.exception
        self.assertEqual(failure.kind, "observation")
        self.assertEqual(failure.stdout, raw)
        self.assertEqual(failure.stderr, b"")
        self.assertEqual(failure.returncode, 0)
        self.assertFalse(os.path.exists(failure.fixture_directory))

    def test_exact_and_smaller_submitted_allowances_are_accepted(self):
        for allowance, delta in ((1, 1), (7, 3), (32, 32)):
            with self.subTest(allowance=allowance, delta=delta):
                raw = response([delta])
                result = self.invoke([bridge.Action(1, frames=allowance)], raw)
                self.assertEqual(result.stdout, raw)
                self.assertEqual(result.observations[-1].frames, 1 + delta)
                self.assertEqual(result.observations[-1].accepted_actions, 1)
                self.assertEqual(result.observations[-1].primary, b"abc")
                self.assertTrue(result.cleanup_ok)
                self.assertFalse(os.path.exists(result.fixture_directory))

    def test_one_frame_above_each_submitted_allowance_is_rejected(self):
        for allowance in (1, 3, 31):
            with self.subTest(allowance=allowance):
                self.assert_rejected([bridge.Action(1, frames=allowance)],
                                     response([allowance + 1]))

    def test_each_record_uses_its_own_allowance_and_previous_counter(self):
        actions = [bridge.Action(1, frames=4), bridge.Action(1, frames=1)]
        result = self.invoke(actions, response([3, 1]))
        self.assertEqual([item.frames for item in result.observations], [1, 4, 5])
        self.assertEqual([item.accepted_actions for item in result.observations], [0, 1, 2])
        self.assert_rejected(actions, response([3, 2]))

    def test_done_failed_and_refused_observations_keep_valid_zero_or_bounded_delta(self):
        cases = [(5, False, True, False, 0),
                 (6, False, False, True, 0),
                 (1, True, False, False, 1)]
        for status, accepted, done, failed, delta in cases:
            with self.subTest(status=status):
                raw = response([delta], status=status, accepted=accepted,
                               done=done, failed=failed)
                result = self.invoke([bridge.Action(1, frames=1)], raw)
                final = result.observations[-1]
                self.assertEqual(final.status, status)
                self.assertEqual(final.frames, 1 + delta)
                self.assertEqual(final.accepted_actions, int(accepted))
                self.assertEqual(final.fields["done"], done)
                self.assertEqual(final.fields["failed"], failed)
                self.assertEqual(final.primary, b"abc")
                self.assertTrue(result.cleanup_ok)


if __name__ == "__main__":
    unittest.main()
