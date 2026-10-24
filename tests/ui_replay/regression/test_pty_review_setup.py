#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Owned post-launch setup failures from the 2026-10-03 periodic review.

Issue and scope: docs/handoff/2026-10-03-turbo-testing-pty-review.md.
Each authored fixture has its own PID, PTY and readiness file. Test teardown
also reaps that exact child when the implementation is still RED.
"""
import errno
import os
import signal
import subprocess
import sys
import tempfile
import time
import unittest
from contextlib import ExitStack
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from pty_session import Budgets, PTYSession


CHILD = (
    "import os, sys, time\n"
    "with open(sys.argv[1], 'w') as handle:\n"
    "    handle.write(str(os.getpid()))\n"
    "time.sleep(30)\n"
)
BUDGETS = Budgets(session_s=10.0, cleanup_s=2.0, close_s=2.0)


class OwnedLaunch:
    """Capture exact ownership without replacing the real launch or reap."""

    def __init__(self):
        self.directory = tempfile.TemporaryDirectory(prefix="timui-pty-setup-")
        self.ready = Path(self.directory.name) / "ready"
        self.argv = [sys.executable, "-c", CHILD, str(self.ready)]
        self.fds = []
        self.pids = []
        self.processes = []
        self.sessions = []
        self.master = None
        self.stderr = None
        self.real_openpty = os.openpty
        self.real_popen = subprocess.Popen
        self.real_fork = os.fork
        self.real_set_blocking = os.set_blocking

    def openpty(self):
        master, slave = self.real_openpty()
        self.master = master
        self.fds.extend((master, slave))
        return master, slave

    def popen(self, *args, **kwargs):
        child = self.real_popen(*args, **kwargs)
        self.processes.append(child)
        self.pids.append(child.pid)
        self.stderr = child.stderr.fileno()
        self.fds.append(self.stderr)
        return child

    def fork(self):
        pid = self.real_fork()
        if pid > 0:
            self.pids.append(pid)
        return pid

    def wait_ready(self):
        deadline = time.monotonic() + 3.0
        while not self.ready.exists() and time.monotonic() < deadline:
            time.sleep(0.01)
        if not self.ready.exists():
            raise AssertionError("owned setup fixture did not become ready")

    def launch(self, method, fault=None):
        failure = OSError(errno.EIO, "owned %s setup fault" % fault)
        owner = self

        class ConstructionFailure(PTYSession):
            def __init__(self, *args, **kwargs):
                owner.wait_ready()
                raise failure

        def set_blocking(fd, blocking):
            target = self.stderr if fault == "stderr" else self.master
            if fault in ("master", "stderr") and fd == target:
                self.wait_ready()
                raise failure
            return self.real_set_blocking(fd, blocking)

        session_type = ConstructionFailure if fault == "construction" else PTYSession
        caught = None
        with ExitStack() as stack:
            stack.enter_context(mock.patch("pty_session.pty.openpty", side_effect=self.openpty))
            stack.enter_context(mock.patch("pty_session.subprocess.Popen", side_effect=self.popen))
            stack.enter_context(mock.patch("pty_session.os.fork", side_effect=self.fork))
            stack.enter_context(mock.patch("pty_session.os.set_blocking", side_effect=set_blocking))
            try:
                session = getattr(session_type, method)(self.argv, raw=True, budgets=BUDGETS)
                self.sessions.append(session)
            except Exception as error:
                caught = error
        return caught, failure

    def assert_reaped_and_closed(self, test):
        test.assertEqual(len(self.pids), 1)
        with test.assertRaises(ChildProcessError):
            os.waitpid(self.pids[0], os.WNOHANG)
        test.assertEqual(len(set(self.fds)), len(self.fds))
        for fd in self.fds:
            with test.subTest(fd=fd):
                with test.assertRaises(OSError) as error:
                    os.fstat(fd)
                test.assertEqual(error.exception.errno, errno.EBADF)

    def close(self):
        for session in self.sessions:
            session.close()
        popen_pids = {child.pid for child in self.processes}
        for child in self.processes:
            if child.poll() is None:
                try:
                    os.killpg(child.pid, signal.SIGKILL)
                except ProcessLookupError:
                    child.kill()
                child.wait(timeout=3.0)
            if child.stderr is not None:
                child.stderr.close()
        for pid in self.pids:
            if pid in popen_pids:
                continue
            try:
                finished, _ = os.waitpid(pid, os.WNOHANG)
            except ChildProcessError:
                continue
            if not finished:
                try:
                    os.killpg(pid, signal.SIGKILL)
                except ProcessLookupError:
                    os.kill(pid, signal.SIGKILL)
                deadline = time.monotonic() + 3.0
                while time.monotonic() < deadline:
                    finished, _ = os.waitpid(pid, os.WNOHANG)
                    if finished == pid:
                        break
                    time.sleep(0.01)
                if finished != pid:
                    raise AssertionError("owned fixture child was not reaped")
        for fd in self.fds:
            try:
                os.close(fd)
            except OSError as error:
                if error.errno != errno.EBADF:
                    raise
        self.directory.cleanup()


class PTYSetupOwnershipReview(unittest.TestCase):
    def failure_case(self, method, fault):
        launch = OwnedLaunch()
        try:
            caught, original = launch.launch(method, fault)
            self.assertIsNotNone(caught, "setup fault must remain visible")
            chain = []
            while caught is not None and caught not in chain:
                chain.append(caught)
                caught = caught.__cause__ or caught.__context__
            self.assertIn(original, chain, "original setup failure must remain visible")
            launch.assert_reaped_and_closed(self)
        finally:
            launch.close()

    def success_case(self, method):
        launch = OwnedLaunch()
        try:
            caught, _ = launch.launch(method)
            self.assertIsNone(caught)
            self.assertEqual(len(launch.sessions), 1)
            launch.wait_ready()
            session = launch.sessions[0]
            self.assertIsNone(session.poll())
            evidence = session.close()
            self.assertTrue(evidence["cleanup"]["reaped"])
            self.assertEqual(evidence["cleanup"]["descendant_coverage"], "initial-group-only")
            launch.assert_reaped_and_closed(self)
        finally:
            launch.close()

    def test_spawn_master_setup_fault_reaps_and_closes(self):
        self.failure_case("spawn", "master")

    def test_spawn_stderr_setup_fault_reaps_and_closes(self):
        self.failure_case("spawn", "stderr")

    def test_spawn_construction_fault_reaps_and_closes(self):
        self.failure_case("spawn", "construction")

    def test_controlling_master_setup_fault_reaps_and_closes(self):
        self.failure_case("spawn_controlling", "master")

    def test_controlling_construction_fault_reaps_and_closes(self):
        self.failure_case("spawn_controlling", "construction")

    def test_spawn_timely_setup_succeeds(self):
        self.success_case("spawn")

    def test_controlling_timely_setup_succeeds(self):
        self.success_case("spawn_controlling")


if __name__ == "__main__":
    unittest.main()
