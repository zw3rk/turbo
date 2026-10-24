#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Regression pairs for process ownership and retained failure captures."""
import copy
import errno
import json
import os
import selectors
import signal
import subprocess
import sys
import unittest
from unittest.mock import patch

import bridge

HELPER = os.environ["UI_NATIVE_PROCESS_BIN"]


class ProcessFaults(unittest.TestCase):
    def setUp(self):
        self.children = []
        self.real_popen = subprocess.Popen
        self.real_wait = subprocess.Popen.wait

    def tearDown(self):
        # RED assertions must not leave the deliberately sleeping owned child.
        for child in self.children:
            if child.poll() is None:
                try:
                    os.killpg(child.pid, signal.SIGKILL)
                except ProcessLookupError:
                    pass
            self.real_wait(child, timeout=2)
            for stream in (child.stdin, child.stdout, child.stderr):
                stream.close()

    def spawn(self, *args, **kwargs):
        child = self.real_popen(*args, **kwargs)
        self.children.append(child)
        return child

    def assert_closed(self):
        self.assertTrue(self.children)
        for child in self.children:
            self.assertIsNotNone(child.poll())
            self.assertTrue(all(stream.closed for stream in
                                (child.stdin, child.stdout, child.stderr)))

    def test_registration_failure_stops_and_reaps_started_child(self):
        real_selector = selectors.DefaultSelector

        class BrokenSelector(real_selector):
            def register(self, *args, **kwargs):
                raise OSError("injected registration failure")

        with patch.object(bridge.subprocess, "Popen", side_effect=self.spawn), \
                patch.object(bridge.selectors, "DefaultSelector", BrokenSelector):
            with self.assertRaises(bridge.BridgeFailure) as raised:
                bridge.run_case((sys.executable, "-c", "import time; time.sleep(20)"),
                                b"abc", [])
        self.assertEqual(raised.exception.kind, "setup")
        self.assert_closed()

    def test_read_failure_retains_preceding_capture(self):
        real_read = os.read
        captured = bytearray()

        def read(fd, length):
            if self.children and fd == self.children[0].stdout.fileno():
                if captured:
                    raise OSError("injected read failure")
                value = real_read(fd, length)
                captured.extend(value)
                return value
            return real_read(fd, length)

        with patch.object(bridge.subprocess, "Popen", side_effect=self.spawn), \
                patch.object(bridge.os, "read", side_effect=read):
            with self.assertRaises(bridge.BridgeFailure) as raised:
                bridge.run_case(HELPER, b"abc", [])
        self.assertTrue(captured.startswith(b'{"type":"observation"'))
        self.assertEqual(raised.exception.kind, "io")
        self.assertEqual(raised.exception.stdout, bytes(captured))
        self.assert_closed()

    def test_zero_write_is_a_progress_failure(self):
        real_write = os.write

        def write(fd, data):
            if self.children and fd == self.children[0].stdin.fileno():
                return 0
            return real_write(fd, data)

        with patch.object(bridge.subprocess, "Popen", side_effect=self.spawn), \
                patch.object(bridge.os, "write", side_effect=write):
            with self.assertRaises(bridge.BridgeFailure) as raised:
                bridge.run_case(HELPER, b"abc", [], timeout=0.2)
        self.assertEqual(raised.exception.kind, "io")
        self.assert_closed()

    def test_interrupted_partial_io_and_selector_recover(self):
        real_write = os.write
        selected = selectors.DefaultSelector()
        real_select = selected.select
        interruptions = {"write": 0, "select": 0}

        def write(fd, data):
            if self.children and fd == self.children[0].stdin.fileno():
                if not interruptions["write"]:
                    interruptions["write"] += 1
                    raise InterruptedError("injected write interruption")
                return real_write(fd, data[:3])
            return real_write(fd, data)

        def select(timeout):
            if not interruptions["select"]:
                interruptions["select"] += 1
                raise InterruptedError("injected select interruption")
            return real_select(timeout)

        with patch.object(bridge.subprocess, "Popen", side_effect=self.spawn), \
                patch.object(bridge.os, "write", side_effect=write), \
                patch.object(bridge.selectors, "DefaultSelector", return_value=selected), \
                patch.object(selected, "select", side_effect=select):
            result = bridge.run_case(HELPER, b"abc", [bridge.Action(0, b"X")])
        self.assertEqual(result.observations[-1].primary, b"Xabc")
        self.assertEqual(interruptions, {"write": 1, "select": 1})
        self.assert_closed()

    def test_final_wait_failure_is_typed_and_preserves_capture(self):
        waits = 0

        def spawn(*args, **kwargs):
            child = self.spawn(*args, **kwargs)
            real_wait = child.wait

            def wait(*arguments, **options):
                nonlocal waits
                waits += 1
                if waits == 2:
                    raise subprocess.TimeoutExpired("injected final wait", 2)
                return real_wait(*arguments, **options)

            child.wait = wait
            return child

        with patch.object(bridge.subprocess, "Popen", side_effect=spawn):
            with self.assertRaises(bridge.BridgeFailure) as raised:
                bridge.run_case(HELPER, b"abc", [])
        self.assertEqual(raised.exception.kind, "reap")
        self.assertTrue(raised.exception.stdout.startswith(b'{"type":"observation"'))
        self.assert_closed()

    def test_normal_completion_cleans_only_its_initial_group(self):
        real_killpg = os.killpg
        with patch.object(bridge.subprocess, "Popen", side_effect=self.spawn), \
                patch.object(bridge.os, "killpg", wraps=real_killpg) as killed:
            result = bridge.run_case(HELPER, b"abc", [])
        self.assertTrue(result.cleanup_ok)
        killed.assert_called_once_with(self.children[0].pid, signal.SIGKILL)
        self.assert_closed()

    def test_initial_group_signal_precedes_the_first_reap(self):
        signalled = []
        real_killpg = os.killpg

        def killpg(group, sig):
            signalled.append((group, sig))
            return real_killpg(group, sig)

        def spawn(*args, **kwargs):
            child = self.spawn(*args, **kwargs)
            real_wait = child.wait

            def wait(*arguments, **options):
                self.assertIn((child.pid, signal.SIGKILL), signalled)
                return real_wait(*arguments, **options)

            child.wait = wait
            return child

        with patch.object(bridge.subprocess, "Popen", side_effect=spawn), \
                patch.object(bridge.os, "killpg", side_effect=killpg):
            result = bridge.run_case(HELPER, b"abc", [])
        self.assertTrue(result.cleanup_ok)
        self.assert_closed()

    def test_normal_exit_is_observed_without_reaping_before_signal(self):
        observed = []
        real_waitid, real_killpg = os.waitid, os.killpg

        def waitid(kind, pid, options):
            self.assertEqual(kind, os.P_PID)
            self.assertTrue(options & os.WEXITED)
            self.assertTrue(options & os.WNOWAIT)
            self.assertTrue(options & os.WNOHANG)
            result = real_waitid(kind, pid, options)
            if result is not None:
                observed.append(result)
            return result

        def killpg(group, sig):
            self.assertTrue(observed, "signal must follow a non-reaping exit observation")
            self.assertEqual(observed[-1].si_pid, group)
            self.assertEqual(observed[-1].si_code, os.CLD_EXITED)
            self.assertEqual(observed[-1].si_status, 0)
            return real_killpg(group, sig)

        with patch.object(bridge.subprocess, "Popen", side_effect=self.spawn), \
                patch.object(bridge.os, "waitid", side_effect=waitid), \
                patch.object(bridge.os, "killpg", side_effect=killpg):
            result = bridge.run_case(HELPER, b"abc", [])
        self.assertEqual(result.returncode, 0)
        self.assertEqual(result.observations[0].primary, b"abc")
        self.assertTrue(result.cleanup_ok)
        self.assert_closed()

    def test_observed_exit_allows_only_zombie_group_permission_refusal(self):
        # Darwin refuses killpg for a group containing only the unreaped zombie.
        # Emulate that precise errno on other hosts as well; EINVAL stays a fault.
        for refusal in (errno.EPERM, errno.EINVAL):
            with self.subTest(errno=refusal):
                with patch.object(bridge.subprocess, "Popen", side_effect=self.spawn), \
                        patch.object(bridge.os, "killpg", side_effect=OSError(refusal, "injected group refusal")):
                    if refusal == errno.EPERM:
                        result = bridge.run_case(HELPER, b"abc", [])
                        self.assertEqual(result.returncode, 0)
                        self.assertTrue(result.cleanup_ok)
                    else:
                        with self.assertRaises(bridge.BridgeFailure) as raised:
                            bridge.run_case(HELPER, b"abc", [])
                        self.assertEqual(raised.exception.kind, "group")
                        self.assertEqual(raised.exception.returncode, 0)
                        self.assertTrue(raised.exception.stdout.startswith(b'{"type":"observation"'))
        self.assert_closed()

    def test_live_helper_after_stream_eof_is_stopped_only_at_deadline(self):
        script = "import os,sys,time; sys.stdin.buffer.read(); os.close(1); os.close(2); time.sleep(20)"
        with patch.object(bridge.subprocess, "Popen", side_effect=self.spawn):
            with self.assertRaises(bridge.BridgeFailure) as raised:
                bridge.run_case((sys.executable, "-c", script), b"abc", [], timeout=0.2)
        self.assertEqual(raised.exception.kind, "timeout")
        self.assertEqual(raised.exception.returncode, -signal.SIGKILL)
        self.assert_closed()

    def test_unavailable_nonreaping_exit_api_is_a_typed_failure(self):
        with patch.object(bridge.subprocess, "Popen", side_effect=self.spawn), \
                patch.object(bridge.os, "waitid", None):
            with self.assertRaises(bridge.BridgeFailure) as raised:
                bridge.run_case(HELPER, b"abc", [])
        self.assertEqual(raised.exception.kind, "exit")
        self.assertTrue(raised.exception.stdout.startswith(b'{"type":"observation"'))
        self.assert_closed()

    def test_helper_command_types_counts_and_arguments_are_preflighted(self):
        malformed = [None, True, iter((HELPER,)), [], [HELPER] * 9,
                     [HELPER, "x" * 4097], [HELPER, b"bytes"], ["relative"]]
        with patch.object(bridge.subprocess, "Popen") as launched:
            for helper in malformed:
                with self.subTest(helper=type(helper)), self.assertRaises(ValueError):
                    bridge.run_case(helper, b"abc", [])
        launched.assert_not_called()

    def test_completed_record_requires_action_progress_and_drained_debt(self):
        result = bridge.run_case(HELPER, b"abc", [bridge.Action(0, b"X")])
        records = [json.loads(line) for line in result.stdout.splitlines()]
        bridge.validate_response(records, 1)
        mutations = []
        bad = copy.deepcopy(records)
        bad[1]["accepted_actions"] = 0
        mutations.append(bad)
        bad = copy.deepcopy(records)
        bad[1]["debt"]["redraw"] = True
        mutations.append(bad)
        bad = copy.deepcopy(records)
        bad[1]["frames"] = records[0]["frames"] + 33
        mutations.append(bad)
        for bad in mutations:
            with self.subTest(record=bad[1]), self.assertRaises(ValueError):
                bridge.validate_response(bad, 1)


if __name__ == "__main__":
    unittest.main()
