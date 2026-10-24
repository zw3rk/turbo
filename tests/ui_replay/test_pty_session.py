#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Bounded PTY session and honest I/O chronology tests (lane A, A04/A06).

Drives only authored fixture children (inline scripts below) in owned
temporary directories. No user program, sample binary or VT emulator here.
"""
import os
import select
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent))

from pty_session import (
    REPLAY_KIND,
    Budgets,
    PTYSession,
    SessionError,
)
from ui_timing import PhaseTimers

PYTHON = sys.executable

ECHO_CHILD = (
    "import os\n"
    "while True:\n"
    "    data = os.read(0, 65536)\n"
    "    if not data:\n"
    "        break\n"
    "    os.write(1, data)\n"
)
EXIT_CHILD = "import sys; sys.exit(3)\n"
SILENT_CHILD = "import time; time.sleep(60)\n"
SPEW_CHILD = "import os\nwhile True:\n    os.write(1, b'x' * 65536)\n"
GRANDCHILD = (
    "import os, sys, time\n"
    "sys.stdout.write('READY\\n'); sys.stdout.flush()\n"
    "pid = os.fork()\n"
    "if pid == 0:\n"
    "    time.sleep(60)\n"
    "    os._exit(0)\n"
    "sys.exit(0)\n"
)
FGCHECK_CHILD = (
    "import os, sys\n"
    "fg = os.tcgetpgrp(0) == os.getpgrp()\n"
    "tty = os.isatty(0) and os.isatty(1) and os.isatty(2)\n"
    "sys.stdout.write('FG=%d TTY=%d\\n' % (fg, tty))\n"
)
STDERR_TRICKLE_CHILD = (
    "import os, time\n"
    "for _ in range(20):\n"
    "    os.write(2, b'y' * 1024)\n"
    "    time.sleep(0.02)\n"
    "time.sleep(60)\n"
)
STDERR_ONCE_CHILD = "import os; os.write(2, b'E')\n"
SETPGID_CHILD = (
    "import os, sys, time\n"
    "pid = os.fork()\n"
    "if pid == 0:\n"
    "    os.setpgid(0, 0)\n"
    "    tmp = sys.argv[1] + \".tmp\"\n"
    "    with open(tmp, \"w\") as handle:\n"
    "        handle.write(\"%d %d\" % (os.getpid(), os.getpgid(0)))\n"
    "    os.replace(tmp, sys.argv[1])\n"
    "    time.sleep(30)\n"
    "    os._exit(0)\n"
    "sys.exit(0)\n"
)
CLOSE_THEN_EXIT_CHILD = (
    "import os, sys, time\n"
    "for fd in (0, 1, 2):\n"
    "    try:\n"
    "        os.close(fd)\n"
    "    except OSError:\n"
    "        pass\n"
    "time.sleep(0.5)\n"
    "sys.exit(3)\n"
)

FAST = Budgets(input_s=5.0, output_s=5.0, session_s=30.0, cleanup_s=5.0,
               close_s=5.0, max_output_bytes=1 << 20)


def writes(records):
    return [bytes.fromhex(item["bytes_hex"]) for item in records
            if item["kind"] == "write"]


def reads(records):
    return [bytes.fromhex(item["bytes_hex"]) for item in records
            if item["kind"] == "read"]


class PTYSessionTests(unittest.TestCase):
    def test_replay_kind_labels_semantic_scheduled(self):
        self.assertEqual(REPLAY_KIND, "semantic/scheduled")

    def test_echo_roundtrip_records_writes_and_reads(self):
        with PTYSession.spawn([PYTHON, "-c", ECHO_CHILD], raw=True,
                              budgets=FAST) as session:
            session.write(b"hello\n")
            self.assertEqual(session.read_until(b"hello\n"), b"hello\n")
            records = session.records()["records"]
            self.assertEqual(writes(records), [b"hello\n"])
            self.assertEqual(b"".join(reads(records)), b"hello\n")
            self.assertEqual(session.records()["replay_kind"],
                             "semantic/scheduled")

    def test_coalesced_writes_keep_call_boundaries(self):
        with PTYSession.spawn([PYTHON, "-c", ECHO_CHILD], raw=True,
                              budgets=FAST) as session:
            session.write(b"ab")
            session.write(b"cd")
            session.read_until(b"abcd")
            self.assertEqual(writes(session.records()["records"]),
                             [b"ab", b"cd"])

    def test_split_reads_concatenate(self):
        with PTYSession.spawn([PYTHON, "-c", ECHO_CHILD], raw=True,
                              budgets=FAST) as session:
            session.write(b"0123456789abcdef")
            chunks = []
            for _ in range(16):
                session.pump(timeout=2.0, max_read=4)
                chunks = [bytes.fromhex(item["bytes_hex"])
                          for item in session.records()["records"]
                          if item["kind"] == "read"]
                if sum(map(len, chunks)) >= 16:
                    break
            self.assertEqual(b"".join(chunks), b"0123456789abcdef")
            self.assertGreater(len(chunks), 1)

    def test_early_exit_reports_eof_and_status(self):
        import time
        with PTYSession.spawn([PYTHON, "-c", EXIT_CHILD], raw=True,
                              budgets=FAST) as session:
            output = session.drain(timeout=5.0)
            deadline = time.monotonic() + 1.0
            while session.poll() is None and time.monotonic() < deadline:
                time.sleep(0.02)
            self.assertEqual(session.poll(), 3)
            kinds = [item["kind"] for item in session.records()["records"]]
            self.assertIn("eof", kinds)
            evidence = session.snapshot()
            self.assertEqual(evidence["exit_status"], 3)
            self.assertEqual(output, b"")

    def test_eof_before_reap_characterization(self):
        import time
        with PTYSession.spawn([PYTHON, "-c", CLOSE_THEN_EXIT_CHILD],
                              raw=True, budgets=FAST) as session:
            output = session.drain(timeout=5.0)
            self.assertEqual(output, b"")
            kinds = [item["kind"] for item in session.records()["records"]]
            self.assertIn("eof", kinds)
            # Drain contract: EOF does not prove process completion;
            # either observation is honest here.
            self.assertIn(session.poll(), (None, 3))
            deadline = time.monotonic() + 5.0
            status = session.poll()
            while status is None and time.monotonic() < deadline:
                time.sleep(0.02)
                status = session.poll()
            self.assertEqual(status, 3)
            evidence = session.snapshot()
            self.assertEqual(evidence["exit_status"], 3)

    def test_short_write_resumed(self):
        real_write = os.write
        calls = []

        def flaky_write(fd, data):
            calls.append(len(data))
            if len(calls) == 1:
                return real_write(fd, data[:2])
            return real_write(fd, data)

        with PTYSession.spawn([PYTHON, "-c", ECHO_CHILD], raw=True,
                              budgets=FAST) as session:
            with mock.patch("os.write", side_effect=flaky_write):
                session.write(b"hello\n")
            self.assertEqual(session.read_until(b"hello\n"), b"hello\n")
            self.assertGreater(len(calls), 1)

    def test_interrupted_write_retried(self):
        real_write = os.write
        calls = []

        def flaky_write(fd, data):
            calls.append(1)
            if len(calls) == 1:
                raise InterruptedError()
            return real_write(fd, data)

        with PTYSession.spawn([PYTHON, "-c", ECHO_CHILD], raw=True,
                              budgets=FAST) as session:
            with mock.patch("os.write", side_effect=flaky_write):
                session.write(b"ok\n")
            self.assertEqual(session.read_until(b"ok\n"), b"ok\n")

    def test_output_budget_timeout_keeps_child_for_cleanup(self):
        budgets = Budgets(input_s=2.0, output_s=0.2, session_s=10.0,
                          cleanup_s=5.0, close_s=5.0,
                          max_output_bytes=1 << 20)
        with PTYSession.spawn([PYTHON, "-c", SILENT_CHILD], raw=True,
                              budgets=budgets) as session:
            with self.assertRaises(SessionError):
                session.read_until(b"never", timeout=0.2)
            self.assertIsNone(session.poll())
            evidence = session.snapshot()
            self.assertIsNone(evidence["exit_status"])

    def test_session_budget_exhaustion(self):
        budgets = Budgets(input_s=2.0, output_s=2.0, session_s=0.2,
                          cleanup_s=5.0, close_s=5.0,
                          max_output_bytes=1 << 20)
        with PTYSession.spawn([PYTHON, "-c", SILENT_CHILD], raw=True,
                              budgets=budgets) as session:
            import time
            time.sleep(0.3)
            with self.assertRaises(SessionError) as ctx:
                session.write(b"x")
            self.assertIn("session", str(ctx.exception))

    def test_max_output_bytes_enforced(self):
        budgets = Budgets(input_s=2.0, output_s=5.0, session_s=15.0,
                          cleanup_s=5.0, close_s=5.0, max_output_bytes=1024)
        with PTYSession.spawn([PYTHON, "-c", SPEW_CHILD], raw=True,
                              budgets=budgets) as session:
            with self.assertRaises(SessionError):
                session.drain(timeout=5.0)

    def test_descendant_holds_stream_until_group_cleanup(self):
        budgets = Budgets(input_s=5.0, output_s=5.0, session_s=30.0,
                          cleanup_s=5.0, close_s=5.0,
                          max_output_bytes=1 << 20)
        session = PTYSession.spawn([PYTHON, "-c", GRANDCHILD], raw=True,
                                   budgets=budgets)
        try:
            session.read_until(b"READY\n", timeout=5.0)
            deadline = 50
            while session.poll() is None and deadline:
                import time
                time.sleep(0.1)
                deadline -= 1
            self.assertIsNotNone(session.poll())
            with self.assertRaises(SessionError):
                session.drain(timeout=0.3)
        finally:
            evidence = session.close()
        self.assertTrue(evidence["cleanup"]["reaped"])
        self.assertTrue(evidence["cleanup"]["within_budget"])

    def test_close_kills_group_and_reports_cleanup(self):
        with PTYSession.spawn([PYTHON, "-c", SILENT_CHILD], raw=True,
                              budgets=FAST) as session:
            self.assertIsNone(session.poll())
            evidence = session.close()
        self.assertIsNotNone(session.poll())
        self.assertIn("close", evidence)
        self.assertIn("cleanup", evidence)
        self.assertTrue(evidence["cleanup"]["reaped"])
        self.assertTrue(evidence["close"]["within_budget"])

    def test_evidence_captured_before_cleanup(self):
        session = PTYSession.spawn([PYTHON, "-c", ECHO_CHILD], raw=True,
                                   budgets=FAST)
        try:
            session.write(b"data\n")
            session.read_until(b"data\n")
            snapshot = session.snapshot()
            self.assertEqual(snapshot["output_len"], 5)
            self.assertIsNone(snapshot["exit_status"])
        finally:
            evidence = session.close()
        self.assertEqual(evidence["output_len"], 5)
        self.assertIn("cleanup", evidence)

    def test_resize_records_output_offset(self):
        with PTYSession.spawn([PYTHON, "-c", ECHO_CHILD], raw=True,
                              budgets=FAST) as session:
            session.write(b"abcdef")
            session.read_until(b"abcdef")
            session.resize(100, 30)
            session.write(b"gh")
            session.read_until(b"gh")
            session.resize(80, 25)
            resizes = [item for item in session.records()["records"]
                       if item["kind"] == "resize"]
            self.assertEqual(len(resizes), 2)
            self.assertEqual(resizes[0]["output_offset"], 6)
            self.assertEqual(resizes[0]["cols"], 100)
            self.assertEqual(resizes[1]["output_offset"], 8)

    def test_native_observations_explicitly_unavailable(self):
        with PTYSession.spawn([PYTHON, "-c", ECHO_CHILD], raw=True,
                              budgets=FAST) as session:
            unir = session.snapshot()["native_observations"]
            self.assertFalse(unir["available"])
            self.assertTrue(unir["reason"])

    def test_timers_default_off(self):
        with PTYSession.spawn([PYTHON, "-c", ECHO_CHILD], raw=True,
                              budgets=FAST) as session:
            session.write(b"x\n")
            session.read_until(b"x\n")
            timers = session.snapshot()["timers"]
            self.assertFalse(timers["enabled"])
            self.assertEqual(timers["phases"], {})

    def test_timers_record_phases_when_enabled(self):
        state = [0]

        def clock():
            state[0] += 1000
            return state[0]

        timers = PhaseTimers(enabled=True, clock=clock)
        with PTYSession.spawn([PYTHON, "-c", ECHO_CHILD], raw=True,
                              budgets=FAST, timers=timers) as session:
            session.write(b"x\n")
            session.read_until(b"x\n")
            session.snapshot()
        phases = session.snapshot()["timers"]["phases"]
        for name in ("startup", "input", "artifact", "cleanup"):
            self.assertIn(name, phases)
            self.assertGreaterEqual(phases[name]["calls"], 1)

    def test_controlling_tty_foreground(self):
        with PTYSession.spawn_controlling([PYTHON, "-c", FGCHECK_CHILD],
                                         budgets=FAST) as session:
            output = session.drain(timeout=5.0)
            self.assertIn(b"FG=1 TTY=1", output)

    def test_malformed_spawn_rejected(self):
        with self.assertRaises(SessionError):
            PTYSession.spawn([], budgets=FAST)
        with self.assertRaises(SessionError):
            PTYSession.spawn([PYTHON, "-c", "pass"], cols=0, budgets=FAST)

    def test_write_after_close_rejected(self):
        session = PTYSession.spawn([PYTHON, "-c", ECHO_CHILD], raw=True,
                                   budgets=FAST)
        session.close()
        with self.assertRaises(SessionError):
            session.write(b"x")
        with self.assertRaises(SessionError):
            session.pump(timeout=0.1)


class PTYSessionReview(unittest.TestCase):
    """A04 review regressions: finite budgets, packing caps, chunk evidence,
    combined output bounds, clamped waits, measured teardown, reap honesty."""

    def test_nonfinite_budgets_rejected(self):
        for field in ("input_s", "output_s", "session_s", "cleanup_s",
                      "close_s"):
            for bad in (float("nan"), float("inf")):
                with self.subTest(field=field, value=bad):
                    with self.assertRaises(SessionError):
                        Budgets(**{field: bad})

    def test_nonfinite_timeout_rejected(self):
        with PTYSession.spawn([PYTHON, "-c", ECHO_CHILD], raw=True,
                              budgets=FAST) as session:
            session.write(b"x\n")
            with self.assertRaises(SessionError):
                session.pump(timeout=float("inf"))
            with self.assertRaises(SessionError):
                session.pump(timeout=float("nan"))
            with self.assertRaises(SessionError):
                session.read_until(b"x\n", timeout=float("inf"))

    def test_huge_spawn_dims_rejected(self):
        with self.assertRaises(SessionError):
            PTYSession.spawn([PYTHON, "-c", EXIT_CHILD], cols=100000)
        with self.assertRaises(SessionError):
            PTYSession.spawn([PYTHON, "-c", EXIT_CHILD], rows=100000)

    def test_huge_resize_rejected(self):
        with PTYSession.spawn([PYTHON, "-c", ECHO_CHILD], raw=True,
                              budgets=FAST) as session:
            with self.assertRaises(SessionError):
                session.resize(9000, 25)
            with self.assertRaises(SessionError):
                session.resize(80, 5000)

    def test_packed_boundary_resize_accepted(self):
        with PTYSession.spawn([PYTHON, "-c", ECHO_CHILD], raw=True,
                              budgets=FAST) as session:
            session.resize(8191, 4095)
            resizes = [item for item in session.records()["records"]
                       if item["kind"] == "resize"]
            self.assertEqual((resizes[-1]["cols"], resizes[-1]["rows"]),
                             (8191, 4095))

    def test_zero_write_progress_times_out(self):
        import signal
        import time
        budgets = Budgets(input_s=0.2, output_s=2.0, session_s=10.0,
                          cleanup_s=5.0, close_s=5.0,
                          max_output_bytes=1 << 20)
        with PTYSession.spawn([PYTHON, "-c", ECHO_CHILD], raw=True,
                              budgets=budgets) as session:
            def stalled(fd, data):
                time.sleep(0.001)
                return 0

            def expired(signum, frame):
                raise AssertionError("write spun past its alarm")

            with mock.patch("os.write", side_effect=stalled):
                previous = signal.signal(signal.SIGALRM, expired)
                signal.alarm(3)
                try:
                    with self.assertRaises(SessionError) as ctx:
                        session.write(b"hi")
                finally:
                    signal.alarm(0)
                    signal.signal(signal.SIGALRM, previous)
            self.assertIn("input", str(ctx.exception))

    def test_input_bytes_bounded(self):
        budgets = Budgets(input_s=5.0, output_s=5.0, session_s=30.0,
                          cleanup_s=5.0, close_s=5.0, max_output_bytes=1 << 20,
                          max_input_bytes=3)
        with PTYSession.spawn([PYTHON, "-c", ECHO_CHILD], raw=True,
                              budgets=budgets) as session:
            session.write(b"ab")
            with self.assertRaises(SessionError):
                session.write(b"cd")
            self.assertEqual(session.read_until(b"ab"), b"ab")

    def test_record_count_bounded(self):
        budgets = Budgets(input_s=5.0, output_s=5.0, session_s=30.0,
                          cleanup_s=5.0, close_s=5.0, max_output_bytes=1 << 20,
                          max_records=3)
        with PTYSession.spawn([PYTHON, "-c", ECHO_CHILD], raw=True,
                              budgets=budgets) as session:
            session.write(b"a")
            with self.assertRaises(SessionError):
                session.write(b"b")
            self.assertEqual(session.read_until(b"a"), b"a")

    def test_write_chunks_recorded(self):
        with PTYSession.spawn([PYTHON, "-c", ECHO_CHILD], raw=True,
                              budgets=FAST) as session:
            session.write(b"hello")
            records = session.records()["records"]
            chunks = [item for item in records
                      if item["kind"] == "write_chunk"]
            calls = [item for item in records if item["kind"] == "write"]
            self.assertEqual(len(chunks), 1)
            self.assertEqual(bytes.fromhex(chunks[0]["bytes_hex"]), b"hello")
            self.assertEqual(chunks[0]["attempt"], calls[0]["attempt"])

    def test_short_prefix_preserved_on_timeout(self):
        real_write = os.write

        def flaky_write(fd, data):
            if not hasattr(flaky_write, "sent"):
                flaky_write.sent = True
                return real_write(fd, data[:2])
            raise BlockingIOError()

        budgets = Budgets(input_s=0.2, output_s=2.0, session_s=10.0,
                          cleanup_s=5.0, close_s=5.0,
                          max_output_bytes=1 << 20)
        with PTYSession.spawn([PYTHON, "-c", ECHO_CHILD], raw=True,
                              budgets=budgets) as session:
            with mock.patch("os.write", side_effect=flaky_write):
                with self.assertRaises(SessionError):
                    session.write(b"hello!")
            records = session.records()["records"]
            chunks = [bytes.fromhex(item["bytes_hex"]) for item in records
                      if item["kind"] == "write_chunk"]
            self.assertEqual(chunks, [b"he"])
            self.assertEqual([item for item in records
                              if item["kind"] == "write"], [])

    def test_stderr_spew_bounded(self):
        budgets = Budgets(input_s=5.0, output_s=5.0, session_s=30.0,
                          cleanup_s=5.0, close_s=5.0, max_output_bytes=1024)
        with PTYSession.spawn([PYTHON, "-c", STDERR_TRICKLE_CHILD], raw=True,
                              budgets=budgets) as session:
            with self.assertRaises(SessionError):
                session.drain(timeout=5.0)
            evidence = session.snapshot()
            self.assertLessEqual(evidence["output_len"]
                                 + evidence["stderr_len"], 1024)
            self.assertGreater(evidence["discarded_bytes"], 0)
            self.assertTrue(evidence["output_exhausted"])

    def test_cap_keeps_bounded_evidence(self):
        budgets = Budgets(input_s=5.0, output_s=5.0, session_s=30.0,
                          cleanup_s=5.0, close_s=5.0, max_output_bytes=4)
        with PTYSession.spawn([PYTHON, "-c", ECHO_CHILD], raw=True,
                              budgets=budgets) as session:
            session.write(b"0123456789")
            with self.assertRaises(SessionError):
                session.pump(timeout=2.0)
            evidence = session.snapshot()
            self.assertLessEqual(evidence["output_len"], 4)
            self.assertGreater(evidence["discarded_bytes"], 0)
            self.assertTrue(evidence["output_exhausted"])

    def test_stderr_reads_tagged(self):
        with PTYSession.spawn([PYTHON, "-c", STDERR_ONCE_CHILD], raw=True,
                              budgets=FAST) as session:
            session.drain(timeout=5.0)
            tagged = [bytes.fromhex(item["bytes_hex"])
                      for item in session.records()["records"]
                      if item["kind"] == "read"
                      and item["stream"] == "stderr"]
            self.assertEqual(b"".join(tagged), b"E")

    def test_pump_clamped_to_session(self):
        import time
        budgets = Budgets(input_s=2.0, output_s=5.0, session_s=0.3,
                          cleanup_s=5.0, close_s=5.0,
                          max_output_bytes=1 << 20)
        with PTYSession.spawn([PYTHON, "-c", SILENT_CHILD], raw=True,
                              budgets=budgets) as session:
            time.sleep(0.25)
            start = time.monotonic()
            with self.assertRaises(SessionError) as ctx:
                session.pump(timeout=5.0)
            self.assertLess(time.monotonic() - start, 2.0)
            self.assertIn("session", str(ctx.exception))

    def test_pump_max_read_clamped(self):
        with PTYSession.spawn([PYTHON, "-c", ECHO_CHILD], raw=True,
                              budgets=FAST) as session:
            session.write(b"0123456789abcdef")
            with mock.patch("pty_session.MAX_READ_BYTES", 8):
                session.pump(timeout=2.0, max_read=1 << 30)
            lengths = [item["byte_len"]
                       for item in session.records()["records"]
                       if item["kind"] == "read"]
            self.assertTrue(lengths)
            self.assertTrue(all(size <= 8 for size in lengths))

    def test_select_genuine_error_typed(self):
        session = PTYSession.spawn([PYTHON, "-c", ECHO_CHILD], raw=True,
                                   budgets=FAST)
        os.close(session._master)
        try:
            with self.assertRaises(SessionError):
                session.pump(timeout=0.1)
        finally:
            evidence = session.close()
        self.assertIn("cleanup", evidence)

    def test_select_eintr_retried(self):
        real_select = select.select
        calls = []

        def flaky_select(readers, writers, errors, timeout=None):
            calls.append(1)
            if len(calls) <= 2:
                raise InterruptedError()
            return real_select(readers, writers, errors, timeout)

        with PTYSession.spawn([PYTHON, "-c", ECHO_CHILD], raw=True,
                              budgets=FAST) as session:
            session.write(b"x\n")
            with mock.patch("select.select", side_effect=flaky_select):
                self.assertTrue(session.pump(timeout=2.0))
            self.assertGreaterEqual(len(calls), 3)

    def test_cleanup_measures_elapsed(self):
        session = PTYSession.spawn([PYTHON, "-c", SILENT_CHILD], raw=True,
                                   budgets=FAST)
        evidence = session.close()
        self.assertIn("elapsed_s", evidence["cleanup"])
        self.assertGreaterEqual(evidence["cleanup"]["elapsed_s"], 0.0)
        self.assertIn("elapsed_s", evidence["close"])
        self.assertTrue(evidence["cleanup"]["within_budget"])

    def test_close_survives_timer_failure(self):
        class BoomTimers:
            def phase(self, name):
                raise RuntimeError("boom")

            def snapshot(self):
                return {"boom": True}

        session = PTYSession.spawn([PYTHON, "-c", EXIT_CHILD], raw=True,
                                   budgets=FAST)
        session._timers = BoomTimers()
        evidence = session.close()
        self.assertIn("boom", evidence["cleanup"]["teardown_error"])
        self.assertTrue(evidence["cleanup"]["reaped"])
        self.assertIs(session.close(), evidence)

    def test_stolen_reap_is_unknown_not_99(self):
        session = PTYSession.spawn_controlling([PYTHON, "-c", EXIT_CHILD],
                                               budgets=FAST)
        try:
            pid = session._child.pid
            import time
            deadline = time.monotonic() + 5.0
            reaped = (0, 0)
            while reaped[0] != pid and time.monotonic() < deadline:
                reaped = os.waitpid(pid, os.WNOHANG)
                time.sleep(0.01)
            self.assertEqual(reaped[0], pid)
            self.assertIsNone(session.poll())
            evidence = session.snapshot()
            self.assertIsNone(evidence["exit_status"])
            self.assertEqual(evidence["exit_state"], "unknown")
        finally:
            session.close()

    def test_close_retries_signal_when_group_appears_late(self):
        import pty
        import signal as sig

        class LateGroupChild:
            """Simulates the pre-setsid window: killpg misses until the
            group exists; the child dies only once a signal lands."""

            def __init__(self):
                self.pid = 424242
                self.kills = []
                self._landed = 0
                self._reaped = False

            def poll(self):
                if self._landed:
                    self._reaped = True
                    return -sig.SIGTERM
                return None

            def state(self):
                if self._landed:
                    return "signaled"
                return "running"

            def wait_deadline(self, seconds):
                return self.poll() is not None

            def kill_group(self, signo):
                self.kills.append(signo)
                if len(self.kills) < 3:
                    return False
                self._landed += 1
                return True

            def group_alive(self):
                # Sole-member group: missing before setsid, zombie-held
                # after the signal lands, gone once reaped.
                return len(self.kills) >= 3 and not self._reaped

        child = LateGroupChild()
        master, slave = pty.openpty()
        os.close(slave)
        session = PTYSession(master, None, child, ["stub"], 80, 25,
                             False, False, FAST, None)
        evidence = session.close()
        self.assertTrue(evidence["cleanup"]["reaped"])
        self.assertEqual(evidence["cleanup"]["signal"], "SIGTERM")
        self.assertGreaterEqual(len(child.kills), 3)

    def test_eagain_then_writable_recovers_exact(self):
        real_write = os.write
        calls = []

        def flaky_write(fd, data):
            calls.append(len(data))
            if len(calls) == 1:
                raise BlockingIOError()
            return real_write(fd, data)

        with PTYSession.spawn([PYTHON, "-c", SILENT_CHILD], raw=True,
                              budgets=FAST) as session:
            with mock.patch("os.write", side_effect=flaky_write):
                self.assertEqual(session.write(b"hello"), 5)
            records = session.records()["records"]
            chunks = [bytes.fromhex(item["bytes_hex"]) for item in records
                      if item["kind"] == "write_chunk"]
            calls_out = [item for item in records
                         if item["kind"] == "write"]
            self.assertEqual(chunks, [b"hello"])
            self.assertEqual(len(calls_out), 1)
            self.assertEqual(bytes.fromhex(calls_out[0]["bytes_hex"]),
                             b"hello")

    def test_persistent_eagain_refuses_at_input_budget(self):
        import time
        budgets = Budgets(input_s=0.3, output_s=2.0, session_s=10.0,
                          cleanup_s=5.0, close_s=5.0,
                          max_output_bytes=1 << 20)
        with PTYSession.spawn([PYTHON, "-c", SILENT_CHILD], raw=True,
                              budgets=budgets) as session:
            with mock.patch("os.write",
                            side_effect=BlockingIOError):
                start = time.monotonic()
                with self.assertRaises(SessionError):
                    session.write(b"hello")
                elapsed = time.monotonic() - start
            self.assertGreaterEqual(elapsed, 0.2)
            self.assertLess(elapsed, 10.0)
            records = session.records()["records"]
            self.assertEqual([item for item in records
                              if item["kind"] == "write_chunk"], [])

    def test_partial_write_refuses_before_unrecorded_send(self):
        real_write = os.write
        sent = []

        def short_write(fd, data):
            count = real_write(fd, data[:4])
            sent.append(count)
            return count

        budgets = Budgets(input_s=5.0, output_s=5.0, session_s=30.0,
                          cleanup_s=5.0, close_s=5.0,
                          max_output_bytes=1 << 20, max_records=2)
        with PTYSession.spawn([PYTHON, "-c", ECHO_CHILD], raw=True,
                              budgets=budgets) as session:
            with mock.patch("os.write", side_effect=short_write):
                with self.assertRaises(SessionError):
                    session.write(b"0123456789AB")
            records = session.records()["records"]
            recorded = sum(item["byte_len"] for item in records
                           if item["kind"] == "write_chunk")
            self.assertEqual(sum(sent), recorded)
            self.assertLess(sum(sent), 12)

    def test_resize_refuses_before_ioctl_when_records_full(self):
        budgets = Budgets(input_s=5.0, output_s=5.0, session_s=30.0,
                          cleanup_s=5.0, close_s=5.0,
                          max_output_bytes=1 << 20, max_records=2)
        with PTYSession.spawn([PYTHON, "-c", SILENT_CHILD], raw=True,
                              budgets=budgets) as session:
            session.write(b"a")
            with self.assertRaises(SessionError):
                session.resize(100, 30)
            size = os.get_terminal_size(session._master)
            self.assertEqual((size.columns, size.lines), (80, 25))
            evidence = session.snapshot()
            self.assertEqual((evidence["cols"], evidence["rows"]),
                             (80, 25))

    def test_read_refuses_before_retain_when_records_full(self):
        budgets = Budgets(input_s=5.0, output_s=5.0, session_s=30.0,
                          cleanup_s=5.0, close_s=5.0,
                          max_output_bytes=1 << 20, max_records=2)
        with PTYSession.spawn([PYTHON, "-c", ECHO_CHILD], raw=True,
                              budgets=budgets) as session:
            session.write(b"a")
            with self.assertRaises(SessionError):
                session.pump(timeout=2.0)
            evidence = session.snapshot()
            self.assertEqual(evidence["output_len"], 0)
            self.assertEqual(evidence["discarded_bytes"], 1)

    def test_read_fd_persistent_eintr_stays_bounded(self):
        import threading
        outcomes = []
        with PTYSession.spawn([PYTHON, "-c", SILENT_CHILD], raw=True,
                              budgets=FAST) as session:
            with mock.patch("os.read",
                            side_effect=InterruptedError) as intercepted:
                worker = threading.Thread(
                    target=lambda: outcomes.append(
                        session._read_fd(session._master, 1024)),
                    daemon=True)
                worker.start()
                worker.join(5.0)
                self.assertFalse(worker.is_alive())
                self.assertLessEqual(intercepted.call_count, 16)
        self.assertEqual(outcomes, [None])

    def test_wait_writable_clamps_to_session_budget(self):
        with PTYSession.spawn([PYTHON, "-c", SILENT_CHILD], raw=True,
                              budgets=FAST) as session:
            session._deadline = 1000.05
            now = [1000.0]
            timeouts = []

            def fake_select(rlist, wlist, xlist, timeout=None):
                timeouts.append(timeout)
                now[0] += timeout or 0.0
                return ([], [], [])

            with mock.patch("time.monotonic", side_effect=lambda: now[0]):
                with mock.patch("select.select", side_effect=fake_select):
                    with self.assertRaises(SessionError):
                        session._wait_writable(1005.0)
            self.assertTrue(timeouts)
            self.assertLessEqual(max(timeouts), 0.06)

    def test_wait_writable_reports_session_exhaustion(self):
        with PTYSession.spawn([PYTHON, "-c", SILENT_CHILD], raw=True,
                              budgets=FAST) as session:
            session._deadline = 1000.05
            now = [1000.0]

            def fake_select(rlist, wlist, xlist, timeout=None):
                now[0] += timeout or 0.0
                return ([], [], [])

            with mock.patch("time.monotonic", side_effect=lambda: now[0]):
                with mock.patch("select.select", side_effect=fake_select):
                    with self.assertRaisesRegex(SessionError,
                                                "session budget exhausted"):
                        session._wait_writable(1005.0)

    def test_wait_writable_keeps_input_exhaustion(self):
        with PTYSession.spawn([PYTHON, "-c", SILENT_CHILD], raw=True,
                              budgets=FAST) as session:
            session._deadline = 2000.0
            now = [1000.0]

            def fake_select(rlist, wlist, xlist, timeout=None):
                now[0] += timeout or 0.0
                return ([], [], [])

            with mock.patch("time.monotonic", side_effect=lambda: now[0]):
                with mock.patch("select.select", side_effect=fake_select):
                    with self.assertRaisesRegex(SessionError,
                                                "input budget exhausted"):
                        session._wait_writable(1000.2)

    def _scripted_session(self, master):
        return PTYSession(master, None, object(), ["stub"], 80, 25,
                          False, False, FAST, None)

    def test_read_until_late_marker_refuses(self):
        import pty
        master, slave = pty.openpty()
        os.close(slave)
        try:
            session = self._scripted_session(master)
            session._deadline = 1000.1
            now = [1000.0]
            reads = [b"xx", b"MARK"]

            def fake_select(rlist, wlist, xlist, timeout=None):
                now[0] += 0.06
                return ([master], [], [])

            with mock.patch("time.monotonic",
                            side_effect=lambda: now[0]):
                with mock.patch("select.select", side_effect=fake_select):
                    with mock.patch("os.read",
                                    side_effect=lambda fd, n: reads.pop(0)):
                        with self.assertRaisesRegex(SessionError,
                                                    "session budget"):
                            session.read_until(b"MARK", timeout=5.0)
            kept = [item for item in session.records()["records"]
                    if item["kind"] == "read"]
            self.assertEqual(b"".join(bytes.fromhex(item["bytes_hex"])
                                      for item in kept), b"xxMARK")
        finally:
            os.close(master)

    def test_drain_late_eof_refuses(self):
        import pty
        master, slave = pty.openpty()
        os.close(slave)
        try:
            session = self._scripted_session(master)
            session._deadline = 1000.1
            now = [1000.0]
            reads = [b"aa", b""]

            def fake_select(rlist, wlist, xlist, timeout=None):
                now[0] += 0.06
                return ([master], [], [])

            with mock.patch("time.monotonic",
                            side_effect=lambda: now[0]):
                with mock.patch("select.select", side_effect=fake_select):
                    with mock.patch("os.read",
                                    side_effect=lambda fd, n: reads.pop(0)):
                        with self.assertRaisesRegex(SessionError,
                                                    "session budget"):
                            session.drain(timeout=5.0)
            kinds = [item["kind"] for item in session.records()["records"]]
            self.assertIn("read", kinds)
            self.assertIn("eof", kinds)
        finally:
            os.close(master)

    def test_pump_data_after_session_deadline_refuses(self):
        import pty
        master, slave = pty.openpty()
        os.close(slave)
        try:
            session = self._scripted_session(master)
            session._deadline = 1000.1
            now = [1000.0]
            calls = []

            def fake_select(rlist, wlist, xlist, timeout=None):
                calls.append(timeout)
                if len(calls) == 1:
                    now[0] += 0.2
                    return ([master], [], [])
                return ([], [], [])

            with mock.patch("time.monotonic",
                            side_effect=lambda: now[0]):
                with mock.patch("select.select", side_effect=fake_select):
                    with mock.patch("os.read", return_value=b"ZZ"):
                        with self.assertRaisesRegex(SessionError,
                                                    "session budget"):
                            session.pump(timeout=5.0)
            kept = [item for item in session.records()["records"]
                    if item["kind"] == "read"]
            self.assertEqual(len(kept), 1)
            self.assertEqual(bytes.fromhex(kept[0]["bytes_hex"]), b"ZZ")
        finally:
            os.close(master)

    def test_read_until_timely_marker_returns(self):
        import pty
        master, slave = pty.openpty()
        os.close(slave)
        try:
            session = self._scripted_session(master)
            session._deadline = 2000.0
            now = [1000.0]
            reads = [b"xx", b"MARK"]

            def fake_select(rlist, wlist, xlist, timeout=None):
                now[0] += 0.01
                return ([master], [], [])

            with mock.patch("time.monotonic",
                            side_effect=lambda: now[0]):
                with mock.patch("select.select", side_effect=fake_select):
                    with mock.patch("os.read",
                                    side_effect=lambda fd, n: reads.pop(0)):
                        self.assertEqual(session.read_until(b"MARK",
                                                            timeout=5.0),
                                         b"xxMARK")
        finally:
            os.close(master)

    def test_drain_timely_eof_returns(self):
        import pty
        master, slave = pty.openpty()
        os.close(slave)
        try:
            session = self._scripted_session(master)
            session._deadline = 2000.0
            now = [1000.0]
            reads = [b"aa", b""]

            def fake_select(rlist, wlist, xlist, timeout=None):
                now[0] += 0.01
                return ([master], [], [])

            with mock.patch("time.monotonic",
                            side_effect=lambda: now[0]):
                with mock.patch("select.select", side_effect=fake_select):
                    with mock.patch("os.read",
                                    side_effect=lambda fd, n: reads.pop(0)):
                        self.assertEqual(session.drain(timeout=5.0), b"aa")
        finally:
            os.close(master)

    def test_pump_timely_data_returns_true(self):
        import pty
        master, slave = pty.openpty()
        os.close(slave)
        try:
            session = self._scripted_session(master)
            session._deadline = 2000.0
            now = [1000.0]
            calls = []

            def fake_select(rlist, wlist, xlist, timeout=None):
                calls.append(timeout)
                now[0] += 0.01
                if len(calls) == 1:
                    return ([master], [], [])
                return ([], [], [])

            with mock.patch("time.monotonic",
                            side_effect=lambda: now[0]):
                with mock.patch("select.select", side_effect=fake_select):
                    with mock.patch("os.read", return_value=b"ZZ"):
                        self.assertTrue(session.pump(timeout=5.0))
        finally:
            os.close(master)

    def test_read_until_continuous_output_bounded(self):
        import pty
        master, slave = pty.openpty()
        os.close(slave)
        try:
            session = self._scripted_session(master)
            session._deadline = 1000.1
            now = [1000.0]

            def fake_select(rlist, wlist, xlist, timeout=None):
                now[0] += 0.06
                return ([master], [], [])

            with mock.patch("time.monotonic",
                            side_effect=lambda: now[0]):
                with mock.patch("select.select", side_effect=fake_select):
                    with mock.patch("os.read", return_value=b"xx"):
                        with self.assertRaisesRegex(SessionError,
                                                    "session budget"):
                            session.read_until(b"ZZZ", timeout=5.0)
            kept = [item for item in session.records()["records"]
                    if item["kind"] == "read"]
            self.assertEqual(b"".join(bytes.fromhex(item["bytes_hex"])
                                      for item in kept), b"xxxx")
        finally:
            os.close(master)

    def test_pump_at_exact_deadline_refuses(self):
        import pty
        master, slave = pty.openpty()
        os.close(slave)
        try:
            session = self._scripted_session(master)
            session._deadline = 1000.0
            now = [1000.0]

            def fake_select(rlist, wlist, xlist, timeout=None):
                return ([], [], [])

            with mock.patch("time.monotonic",
                            side_effect=lambda: now[0]):
                with mock.patch("select.select", side_effect=fake_select):
                    with mock.patch("os.read", return_value=b"ZZ"):
                        with self.assertRaisesRegex(SessionError,
                                                    "session budget"):
                            session.pump(timeout=5.0)
            kept = [item for item in session.records()["records"]
                    if item["kind"] == "read"]
            self.assertEqual(kept, [])
        finally:
            os.close(master)

    def test_setpgid_descendant_survives_initial_group_cleanup(self):
        import signal as sig
        import time
        with tempfile.TemporaryDirectory(prefix="timui-pgid-") as directory:
            rendezvous = str(Path(directory) / "grandchild.txt")
            session = PTYSession.spawn(
                [PYTHON, "-c", SETPGID_CHILD, rendezvous],
                raw=True, budgets=FAST)
            grandchild = None
            try:
                deadline = time.monotonic() + 5.0
                while not os.path.exists(rendezvous) \
                        and time.monotonic() < deadline:
                    time.sleep(0.02)
                self.assertTrue(os.path.exists(rendezvous))
                with open(rendezvous) as handle:
                    gpid, pgid = (int(part)
                                  for part in handle.read().split())
                grandchild = gpid
                self.assertEqual(pgid, gpid)
                self.assertNotEqual(pgid, session._child.pid)
                evidence = session.close()
                self.assertTrue(evidence["cleanup"]["reaped"])
                self.assertFalse(evidence["cleanup"]["group_alive"])
                os.kill(gpid, 0)
                self.assertEqual(
                    evidence["cleanup"]["descendant_coverage"],
                    "initial-group-only")
            finally:
                if grandchild is not None:
                    try:
                        os.kill(grandchild, sig.SIGKILL)
                    except OSError:
                        pass
                    deadline = time.monotonic() + 5.0
                    while time.monotonic() < deadline:
                        try:
                            os.kill(grandchild, 0)
                        except OSError:
                            break
                        time.sleep(0.02)
                    with self.assertRaises(OSError):
                        os.kill(grandchild, 0)
                session.close()


if __name__ == "__main__":
    unittest.main()
