#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Demand startup-exit and typed resize ownership from the 2026-10-03 review.

Issue and scope: docs/handoff/2026-10-03-turbo-testing-pty-startup.md.
These authored fixtures check the exact child and fds before fallback teardown.
They establish no coverage beyond the initial process group and direct child.
"""
import errno
import os
import sys
import termios
import unittest
from contextlib import ExitStack
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from pty_session import PTYSession, SessionError
from ui_timing import PhaseTimers, TimingError
from test_pty_review_setup import BUDGETS, OwnedLaunch


def launch_owned(owner, method, timers=None):
    """Reuse exact ownership capture while passing the public timers argument."""
    with ExitStack() as stack:
        stack.enter_context(mock.patch("pty_session.pty.openpty", side_effect=owner.openpty))
        stack.enter_context(mock.patch("pty_session.subprocess.Popen", side_effect=owner.popen))
        stack.enter_context(mock.patch("pty_session.os.fork", side_effect=owner.fork))
        try:
            session = getattr(PTYSession, method)(
                owner.argv, raw=True, budgets=BUDGETS, timers=timers)
        except Exception as failure:
            return failure
        owner.sessions.append(session)
    return None


def exception_chain(failure):
    chain = []
    while failure is not None and failure not in chain:
        chain.append(failure)
        failure = failure.__cause__ or failure.__context__
    return chain


def assert_fds_closed(test, owner):
    test.assertEqual(len(set(owner.fds)), len(owner.fds))
    for fd in owner.fds:
        with test.subTest(fd=fd):
            with test.assertRaises(OSError) as failure:
                os.fstat(fd)
            test.assertEqual(failure.exception.errno, errno.EBADF)


class PTYStartupTimerOwnership(unittest.TestCase):
    def timer_case(self, method, fault):
        owner = OwnedLaunch()
        constructed = []
        clock_calls = []
        original = RuntimeError("owned startup final clock fault")
        real_constructor = PTYSession.__init__

        def completed_constructor(session, *args, **kwargs):
            real_constructor(session, *args, **kwargs)
            constructed.append(True)

        def clock():
            clock_calls.append(len(clock_calls) + 1)
            if len(clock_calls) == 2:
                # The only injected fault is the final startup stamp. Wait for
                # the authored child so group creation cannot confound cleanup.
                owner.wait_ready()
                if fault == "raise":
                    raise original
                if fault == "backwards":
                    return 99
            return 90 + len(clock_calls) * 10

        timers = PhaseTimers(enabled=True, clock=clock)
        try:
            with mock.patch.object(PTYSession, "__init__", new=completed_constructor):
                caught = launch_owned(owner, method, timers)
            self.assertEqual(constructed, [True], "setup completed before final stamp")
            self.assertEqual(clock_calls[:2], [1, 2])
            self.assertEqual(len(owner.pids), 1)
            self.assertEqual(len(owner.fds), 3 if method == "spawn" else 2)
            if fault is None:
                self.assertIsNone(caught)
                self.assertEqual(len(owner.sessions), 1)
                self.assertEqual(timers.snapshot()["phases"]["startup"],
                                 {"calls": 1, "elapsed_ns": 10})
                self.assertIsNone(owner.sessions[0].poll())
                evidence = owner.sessions[0].close()
                self.assertTrue(evidence["cleanup"]["reaped"])
                self.assertEqual(evidence["cleanup"]["descendant_coverage"],
                                 "initial-group-only")
            else:
                self.assertIsNotNone(caught, "startup clock failure must remain visible")
                chain = exception_chain(caught)
                if fault == "raise":
                    self.assertIn(original, chain)
                else:
                    self.assertTrue(any(isinstance(error, TimingError)
                                        and str(error) == "phase clock moved backwards"
                                        for error in chain))
                self.assertEqual(owner.sessions, [], "no owner returned after failed startup")
                self.assertNotIn("startup", timers.snapshot()["phases"])
            owner.assert_reaped_and_closed(self)
        finally:
            owner.close()

    def test_spawn_final_clock_error_reaps_and_closes(self):
        self.timer_case("spawn", "raise")

    def test_controlling_final_clock_error_reaps_and_closes(self):
        self.timer_case("spawn_controlling", "raise")

    def test_spawn_backward_final_clock_reaps_and_closes(self):
        self.timer_case("spawn", "backwards")

    def test_controlling_backward_final_clock_reaps_and_closes(self):
        self.timer_case("spawn_controlling", "backwards")

    def test_spawn_timely_clock_and_resize_succeed(self):
        self.timer_case("spawn", None)

    def test_controlling_timely_clock_and_resize_succeed(self):
        self.timer_case("spawn_controlling", None)


class PTYStartupResizeOwnership(unittest.TestCase):
    def resize_failure_case(self, method):
        owner = OwnedLaunch()
        original = OSError(errno.EIO, "owned prelaunch resize fault")
        ioctl_calls = []

        def failed_ioctl(fd, request, value):
            ioctl_calls.append((fd, request))
            raise original

        try:
            with mock.patch("pty_session.fcntl.ioctl", side_effect=failed_ioctl):
                caught = launch_owned(owner, method)
            self.assertIsInstance(caught, SessionError)
            self.assertIn("resize ioctl failed", str(caught))
            self.assertIn(original, exception_chain(caught))
            self.assertEqual(len(owner.fds), 2)
            self.assertEqual(ioctl_calls, [(owner.fds[1], termios.TIOCSWINSZ)])
            self.assertEqual(owner.pids, [], "resize failed before child launch")
            self.assertEqual(owner.processes, [])
            self.assertEqual(owner.sessions, [])
            assert_fds_closed(self, owner)
        finally:
            owner.close()

    def test_spawn_typed_resize_error_closes_before_launch(self):
        self.resize_failure_case("spawn")

    def test_controlling_typed_resize_error_closes_before_launch(self):
        self.resize_failure_case("spawn_controlling")


if __name__ == "__main__":
    unittest.main()
