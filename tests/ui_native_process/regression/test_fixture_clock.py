#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Private fixture clock: exact readiness, bounded missing data, isolated time."""
import os
from pathlib import Path
import signal
import sys
import time
import unittest

import bridge
from fixture_clock import CaptureClock, after_capture


class FixtureClock(unittest.TestCase):
    def test_clock_advances_only_after_complete_exact_capture(self):
        real = [100.0]
        clock = CaptureClock(b"partial", b"owned", real_monotonic=lambda: real[0])
        start = clock.monotonic()
        real[0] += 1
        self.assertEqual(clock.monotonic(), start)
        clock.observe("stdout", b"par")
        clock.observe("stderr", b"owned")
        self.assertFalse(clock.ready)
        self.assertEqual(clock.monotonic(), start)
        clock.observe("stdout", b"tial")
        self.assertTrue(clock.ready)
        self.assertFalse(clock.setup_expired)
        self.assertGreater(clock.monotonic(), start + 0.2)
        self.assertTrue(clock.events)
        self.assertLessEqual(len(clock.events), 32)

    def test_missing_or_mismatched_capture_cannot_arm_readiness(self):
        for received in (b"par", b"wrong", b"partial-extra"):
            with self.subTest(received=received):
                real = [100.0]
                clock = CaptureClock(b"partial", b"owned", real_monotonic=lambda: real[0])
                start = clock.monotonic()
                clock.observe("stdout", received)
                clock.observe("stderr", b"owned")
                real[0] += 1
                self.assertFalse(clock.ready)
                self.assertEqual(clock.monotonic(), start)
                real[0] += 5
                self.assertGreater(clock.monotonic(), start + 0.2)
                self.assertTrue(clock.setup_expired)
                self.assertFalse(clock.ready)

    def test_ready_clock_expires_every_valid_bridge_wall_allowance(self):
        for allowance in (0.2, 2, 30):
            with self.subTest(allowance=allowance):
                clock = CaptureClock(b"x", b"", real_monotonic=lambda: 100.0)
                start = clock.monotonic()
                clock.observe("stdout", b"x")
                self.assertTrue(clock.ready)
                self.assertGreater(clock.monotonic(), start + allowance)

    def test_late_first_sample_anchors_then_expires_under_real_setup_cap(self):
        real = [100.0]
        clock = CaptureClock(b"required", b"", real_monotonic=lambda: real[0])
        real[0] += 6
        start = clock.monotonic()
        self.assertEqual(start, 100.0)
        self.assertFalse(clock.ready)
        self.assertGreater(clock.monotonic(), start + 30)
        self.assertTrue(clock.setup_expired)
        self.assertFalse(clock.ready)

    def test_capture_arriving_after_setup_cap_cannot_arm_between_samples(self):
        real = [100.0]
        clock = CaptureClock(b"x", b"", real_monotonic=lambda: real[0])
        start = clock.monotonic()
        real[0] += 6
        clock.observe("stdout", b"x")
        self.assertFalse(clock.ready)
        self.assertTrue(clock.setup_expired)
        self.assertGreater(clock.monotonic(), start + 30)

    def test_capture_completed_within_cap_stays_ready_after_later_delay(self):
        real = [100.0]
        clock = CaptureClock(b"x", b"", real_monotonic=lambda: real[0])
        start = clock.monotonic()
        real[0] += 1
        clock.observe("stdout", b"x")
        self.assertTrue(clock.ready)
        real[0] += 10
        self.assertGreater(clock.monotonic(), start + 30)
        self.assertTrue(clock.ready)
        self.assertFalse(clock.setup_expired)

    def test_fixture_bounds_are_preflighted(self):
        for stdout, stderr in [(b"", b""), (bytearray(b"x"), b""),
                               (b"x" * 4097, b""), (b"", None)]:
            with self.subTest(stdout=type(stdout), stderr=type(stderr)), self.assertRaises(ValueError):
                CaptureClock(stdout, stderr)
        for value in (0, -1, True, float("inf"), float("nan"), 31):
            with self.subTest(value=value), self.assertRaises(ValueError):
                CaptureClock(b"x", b"", setup_seconds=value)
        clock = CaptureClock(b"x", b"")
        with self.assertRaises(ValueError):
            clock.observe("other", b"x")
        with self.assertRaises(ValueError):
            clock.observe("stdout", bytearray(b"x"))

    def test_owned_capture_then_logical_timeout_preserves_raw_bytes(self):
        original_time, real_monotonic = bridge.time, time.monotonic
        script = ("import os,sys,time; sys.stdin.buffer.read(); "
                  "os.write(1,b'partial'); os.write(2,b'owned'); time.sleep(20)")
        with after_capture(stdout=b"partial", stderr=b"owned") as clock:
            self.assertIs(time.monotonic, real_monotonic)
            with self.assertRaises(bridge.BridgeFailure) as raised:
                bridge.run_case((sys.executable, "-c", script), b"abc", [], timeout=0.2)
        self.assertIs(bridge.time, original_time)
        self.assertTrue(clock.ready)
        self.assertFalse(clock.setup_expired)
        self.assertEqual(raised.exception.kind, "timeout")
        self.assertEqual((raised.exception.stdout, raised.exception.stderr), (b"partial", b"owned"))
        self.assertEqual(raised.exception.returncode, -signal.SIGKILL)
        self.assertFalse(Path(raised.exception.fixture_directory).exists())

    def test_missing_capture_reaches_real_setup_cap_and_remains_unready(self):
        script = "import sys,time; sys.stdin.buffer.read(); time.sleep(20)"
        with after_capture(stdout=b"required", setup_seconds=0.1) as clock:
            with self.assertRaises(bridge.BridgeFailure) as raised:
                bridge.run_case((sys.executable, "-c", script), b"abc", [], timeout=0.2)
        self.assertFalse(clock.ready)
        self.assertTrue(clock.setup_expired)
        self.assertEqual(raised.exception.kind, "timeout")
        self.assertEqual((raised.exception.stdout, raised.exception.stderr), (b"", b""))
        self.assertEqual(raised.exception.returncode, -signal.SIGKILL)
        self.assertFalse(Path(raised.exception.fixture_directory).exists())

    def test_owned_directory_stderr_readiness_is_exact(self):
        script = ("import pathlib,sys,time; p=pathlib.Path(sys.argv[-1]); "
                  "(p/'owned').write_bytes(b'x'); "
                  "sys.stderr.write(str(p)); sys.stderr.flush(); time.sleep(20)")
        with after_capture(directory_stderr=True) as clock:
            with self.assertRaises(bridge.BridgeFailure) as raised:
                bridge.run_case((sys.executable, "-c", script), b"abc", [], timeout=0.2)
        self.assertTrue(clock.ready)
        self.assertFalse(clock.setup_expired)
        self.assertEqual(raised.exception.stderr.decode(), raised.exception.fixture_directory)
        self.assertEqual(raised.exception.kind, "timeout")
        self.assertFalse(Path(raised.exception.fixture_directory).exists())


if __name__ == "__main__":
    unittest.main()
