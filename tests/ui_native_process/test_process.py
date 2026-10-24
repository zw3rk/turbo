#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Process protocol/lifecycle pairs; fixed ASCII actions, no model oracle."""
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

from bridge import Action, BridgeFailure, encode_case, run_case, validate_response
from fixture_clock import after_capture

HELPER = os.environ["UI_NATIVE_PROCESS_BIN"]


def pasted(value):
    return Action(0, b"\x1b[200~" + value + b"\x1b[201~")


class ActualProcess(unittest.TestCase):
    def test_copied_initial_and_ordered_explicit_nul(self):
        result = run_case(HELPER, b"abc", [Action(0, b"A\0B")])
        first, last = result.observations
        self.assertEqual((first.primary, last.primary), (b"abc", b"ABabc"))
        self.assertEqual((first.step, last.step), (0, 1))
        self.assertEqual(last.status, 0)
        self.assertEqual(last.accepted_input, 3)
        self.assertGreater(last.revision, first.revision)
        self.assertTrue(last.dirty and last.can_undo)
        self.assertFalse(last.can_redo)
        self.assertFalse(last.menu_available or last.intended_available or
                         last.frontend_refusal_available or last.run_supported)
        self.assertEqual(last.cursor, 2)
        self.assertEqual(last.anchor, 2)
        self.assertTrue(result.cleanup_ok)
        self.assertFalse(Path(result.fixture_directory).exists())
        self.assertEqual(first.primary, b"abc")

    def test_bracketed_paste_navigation_delete_and_history_mapping(self):
        actions = [pasted(b"X"), pasted(b"Y"), Action(0, b"\x1b[23~"),
                   Action(0, b"\x1b[24~"), Action(0, b"\x1b[F"),
                   Action(0, b"\x7f"), Action(0, b"\x1b[H"),
                   Action(0, b"\x1b[3~")]
        states = run_case(HELPER, b"abc", actions).observations
        self.assertEqual([item.primary for item in states],
                         [b"abc", b"Xabc", b"XYabc", b"Xabc", b"XYabc",
                          b"XYabc", b"XYab", b"XYab", b"Yab"])
        self.assertEqual(states[3].state_id, states[1].state_id)
        self.assertEqual(states[4].state_id, states[2].state_id)
        self.assertGreater(states[3].revision, states[2].revision)
        self.assertTrue(states[3].can_redo)
        self.assertFalse(states[4].can_redo)
        self.assertEqual((states[5].cursor, states[5].anchor), (5, 5))
        self.assertEqual((states[6].cursor, states[6].anchor), (4, 4))
        self.assertEqual((states[7].cursor, states[7].anchor), (0, 0))
        self.assertEqual((states[8].cursor, states[8].anchor), (0, 0))
        for item in states:
            self.assertEqual(item.status, 0)
            self.assertTrue(all(view["document_id"] == item.document_id and
                                view["document_generation"] == item.generation and
                                view["revision"] == item.revision
                                for view in item.views))

    def test_fresh_instances_profiles_pending_and_unsupported(self):
        for profile in (0, 1):
            for _ in range(2):
                result = run_case(HELPER, b"abc", [pasted(b"X")], profile=profile)
                first = result.observations[0]
                self.assertEqual(first.clipboard, b"")
                self.assertFalse(first.can_undo or first.can_redo or first.capture)
                self.assertEqual(result.observations[-1].primary, b"Xabc")
                self.assertTrue(result.cleanup_ok)
        states = run_case(HELPER, b"abc", [Action(0, b"\x1b[200~")]).observations
        self.assertEqual(states[-1].status, 2)
        self.assertTrue(states[-1].debt["paste_active"])
        self.assertEqual(states[-1].primary, b"abc")
        states = run_case(HELPER, b"abc", [Action(3)]).observations
        self.assertEqual(states[-1].status, 5)
        self.assertEqual(states[-1].accepted_actions, 0)

    def test_read_only_completion_is_not_semantic_acceptance(self):
        states = run_case(HELPER, b"abc", [pasted(b"X")], read_only=True).observations
        self.assertEqual(states[-1].status, 0)
        self.assertEqual(states[-1].primary, b"abc")
        self.assertEqual(states[-1].state_id, states[0].state_id)
        self.assertFalse(states[-1].can_undo or states[-1].dirty or
                         states[-1].frontend_refusal_available)

    def test_wire_rejection_before_fixture_creation(self):
        valid = encode_case(b"abc", [Action(0, b"X")])
        vectors = [b"", valid[:7], valid[:-1], valid + b"x",
                   b"BAD!" + valid[4:], valid[:4] + struct.pack("<I", 2) + valid[8:],
                   valid[:12] + struct.pack("<I", 65) + valid[16:],
                   valid[:16] + struct.pack("<I", 4097) + valid[20:]]
        for malformed in vectors:
            with self.subTest(length=len(malformed)), tempfile.TemporaryDirectory() as directory:
                child = subprocess.run([HELPER, directory], input=malformed,
                                       capture_output=True, timeout=5, check=False)
                self.assertEqual(child.returncode, 2)
                self.assertEqual(json.loads(child.stdout),
                                 {"type": "error", "version": 1, "code": "protocol"})
                self.assertEqual(list(Path(directory).iterdir()), [])


class ParentControls(unittest.TestCase):
    def failure(self, script, kind, **kwargs):
        with self.assertRaises(BridgeFailure) as captured:
            run_case((sys.executable, "-c", script), b"abc", [], **kwargs)
        self.assertEqual(captured.exception.kind, kind)
        self.assertFalse(Path(captured.exception.fixture_directory).exists())
        return captured.exception

    def test_missing_cleanup_death_timeout_and_owned_subtree(self):
        error = self.failure("import sys; sys.stdout.buffer.write(b'partial'); sys.exit(9)",
                             "process")
        self.assertEqual(error.stdout, b"partial")
        self.assertEqual(error.returncode, 9)
        error = self.failure("import sys; sys.stdout.write('{}\\n')", "observation")
        self.assertEqual(error.stdout, b"{}\n")
        with after_capture(directory_stderr=True) as readiness:
            error = self.failure("import pathlib,sys,time; p=pathlib.Path(sys.argv[-1]); "
                                 "(p/'owned').write_bytes(b'x'); "
                                 "sys.stderr.write(str(p)); sys.stderr.flush(); time.sleep(20)",
                                 "timeout", timeout=0.2)
        self.assertTrue(readiness.ready)
        self.assertFalse(readiness.setup_expired)
        self.assertEqual(error.stderr.decode(), error.fixture_directory)

    def test_dual_stream_caps_and_unicode_recursion_failures(self):
        error = self.failure("import sys; sys.stdout.buffer.write(b'x'*2200000)", "stdout")
        self.assertLessEqual(len(error.stdout), 2 * 1024 * 1024)
        error = self.failure("import sys; sys.stderr.buffer.write(b'y'*70000)", "stderr")
        self.assertLessEqual(len(error.stderr), 65536)
        self.failure("import sys; sys.stdout.buffer.write(b'\\xff\\n')", "observation")
        self.failure("print('['*2000 + ']'*2000)", "observation")

    def test_request_types_and_preflight_budgets(self):
        for source, actions in [(b"a" * 4097, []), (b"abc", [Action(0, b"x" * 4097)]),
                                (b"abc", [Action(0)] * 65), (b"abc", [Action(99)]),
                                (b"abc", [Action(0, frames=0)]),
                                (b"abc", [Action(0, frames=True)]),
                                (b"abc", [Action(0, bytearray(b"x"))]),
                                (b"abc", [Action(0, b"x" * 4096)] * 17),
                                (b"\0", [])]:
            with self.subTest(source=len(source), actions=len(actions)):
                with self.assertRaises(ValueError):
                    encode_case(source, actions)

    def test_response_mutations_are_not_success(self):
        result = run_case(HELPER, b"abc", [])
        records = [json.loads(line) for line in result.stdout.splitlines()]
        for field, value in [("step", True), ("status", 99), ("source_version", "0.3.0"),
                             ("accepted_input", True)]:
            bad = [dict(record) for record in records]
            bad[0][field] = value
            with self.subTest(field=field), self.assertRaises(ValueError):
                validate_response(bad, 0)
        for mutation in (records[:-1], [records[0], records[0], records[1]]):
            with self.assertRaises(ValueError):
                validate_response(mutation, 0)
        for field in ("paste_active", "physical_output"):
            bad = [dict(record) for record in records]
            bad[0]["debt"] = dict(records[0]["debt"], **{field: 0})
            with self.assertRaises(ValueError):
                validate_response(bad, 0)
        bad = [dict(record) for record in records]
        bad[-1]["allocator_blocks"] = 1
        with self.assertRaises(ValueError):
            validate_response(bad, 0)


if __name__ == "__main__":
    unittest.main()
