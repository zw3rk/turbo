#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""run_command capture-fault ownership guards (lane A, A11).

Cleared-context review finds `run_command` lets a
selector-wait exception escape through a finally that
closes streams and the selector but leaves the owned
child unreaped; the read path also turns arbitrary
(non-`BlockingIOError`) `OSError` into EOF, silently
accepting incomplete capture; and selector
cancellation via `KeyboardInterrupt` strands the
child the same way (contract root319dd5e8 REVIEW).

Paired contract, both isolated outer ownership and
the allowed same-group wrapper path: normal runs
return exact status and streams; injected selector,
read, and cancellation faults refuse visibly with
the original cause while the exact owned child is
reaped and capture resources closed. Tests inspect
the cached return code and fd balance immediately —
never test poll/wait — with bounded fallback
cleanup only after the assertions. Real owned
`Popen` children, 30s runs, 5s fallback waits.
"""
import os
import selectors
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

HERE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE))

from build_receipt import BuildError, run_command


class RunCommandCaptureFaults(unittest.TestCase):
    def _spawn_capturing(self, spawned):
        real = subprocess.Popen

        def capturing(*args, **kwargs):
            proc = real(*args, **kwargs)
            spawned.append((proc, proc.wait))
            return proc

        return capturing

    def _spawn_recording_fds(self, spawned, wanted):
        real = subprocess.Popen

        def recording(*args, **kwargs):
            proc = real(*args, **kwargs)
            spawned.append((proc, proc.wait))
            wanted.add(proc.stdout.fileno())
            wanted.add(proc.stderr.fileno())
            return proc

        return recording

    def _reap_spawned(self, spawned):
        for proc, original_wait in spawned:
            try:
                proc.kill()
            except OSError:
                pass
            try:
                original_wait(timeout=5)
            except (subprocess.TimeoutExpired, OSError):
                pass

    def _faulting_read(self, wanted, err):
        real_read = os.read

        def faulting(fd, n):
            if fd in wanted:
                raise err
            return real_read(fd, n)

        return faulting

    def _fds(self):
        return sorted(os.listdir("/dev/fd"))

    def _assert_reaped_and_balanced(self, spawned, before):
        self.assertEqual(len(spawned), 1)
        proc, _ = spawned[0]
        self.assertIsNotNone(proc.returncode)
        self.assertTrue(proc.stdout.closed)
        self.assertTrue(proc.stderr.closed)
        self.assertEqual(self._fds(), before)

    def test_success_returns_exact_streams_isolated(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-run-command-") as directory:
            before = self._fds()
            status, stdout, stderr = run_command(
                [sys.executable, "-c",
                 "import sys; sys.stdout.write('out-7\\n'); "
                 "sys.stderr.write('err-9\\n'); sys.exit(7)"],
                directory, 30, isolated=True)
            self.assertEqual((status, stdout, stderr),
                             (7, b"out-7\n", b"err-9\n"))
            self.assertEqual(self._fds(), before)

    def test_success_returns_exact_streams_same_group(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-run-command-") as directory:
            before = self._fds()
            status, stdout, stderr = run_command(
                [sys.executable, "-c",
                 "import sys; sys.stdout.write('out-7\\n'); "
                 "sys.stderr.write('err-9\\n'); sys.exit(7)"],
                directory, 30, isolated=False)
            self.assertEqual((status, stdout, stderr),
                             (7, b"out-7\n", b"err-9\n"))
            self.assertEqual(self._fds(), before)

    def _select_fault(self, directory, isolated, fault,
                      expected):
        before = self._fds()
        spawned = []
        try:
            with mock.patch.object(
                    subprocess, "Popen",
                    side_effect=self._spawn_capturing(
                        spawned)):
                with mock.patch.object(
                        selectors.DefaultSelector, "select",
                        side_effect=fault):
                    with self.assertRaises(expected) as caught:
                        run_command(
                            [sys.executable, "-c",
                             "print('hi')"],
                            directory, 30,
                            isolated=isolated)
            return caught.exception, spawned, before
        finally:
            self._reap_spawned(spawned)

    def test_select_oserror_refuses_and_reaps_isolated(
            self):
        err = OSError("select-boom")
        with tempfile.TemporaryDirectory(
                prefix="timui-run-command-") as directory:
            caught, spawned, before = self._select_fault(
                directory, True, err, BuildError)
            self.assertIs(caught.__cause__, err)
            self._assert_reaped_and_balanced(spawned,
                                             before)

    def test_select_oserror_refuses_and_reaps_same_group(
            self):
        err = OSError("select-boom")
        with tempfile.TemporaryDirectory(
                prefix="timui-run-command-") as directory:
            caught, spawned, before = self._select_fault(
                directory, False, err, BuildError)
            self.assertIs(caught.__cause__, err)
            self._assert_reaped_and_balanced(spawned,
                                             before)

    def _read_fault(self, directory, isolated, err):
        before = self._fds()
        spawned = []
        wanted = set()
        try:
            with mock.patch.object(
                    subprocess, "Popen",
                    side_effect=self._spawn_recording_fds(
                        spawned, wanted)):
                with mock.patch.object(
                        os, "read",
                        side_effect=self._faulting_read(
                            wanted, err)):
                    with self.assertRaises(
                            BuildError) as caught:
                        run_command(
                            [sys.executable, "-c",
                             "print('captured-bytes')"],
                            directory, 30,
                            isolated=isolated)
            return caught.exception, spawned, before
        finally:
            self._reap_spawned(spawned)

    def test_read_oserror_refuses_not_eof_isolated(self):
        err = OSError("read-boom")
        with tempfile.TemporaryDirectory(
                prefix="timui-run-command-") as directory:
            caught, spawned, before = self._read_fault(
                directory, True, err)
            self.assertIs(caught.__cause__, err)
            self._assert_reaped_and_balanced(spawned,
                                             before)

    def test_read_oserror_refuses_not_eof_same_group(self):
        err = OSError("read-boom")
        with tempfile.TemporaryDirectory(
                prefix="timui-run-command-") as directory:
            caught, spawned, before = self._read_fault(
                directory, False, err)
            self.assertIs(caught.__cause__, err)
            self._assert_reaped_and_balanced(spawned,
                                             before)

    def test_keyboard_interrupt_reaps_and_propagates(
            self):
        for isolated in (True, False):
            with self.subTest(isolated=isolated):
                self._interrupt_once(isolated)

    def _interrupt_once(self, isolated):
        stop = KeyboardInterrupt("cancel-boom")
        with tempfile.TemporaryDirectory(
                prefix="timui-run-command-") as directory:
            before = self._fds()
            spawned = []
            try:
                with mock.patch.object(
                        subprocess, "Popen",
                        side_effect=self._spawn_capturing(
                            spawned)):
                    with mock.patch.object(
                            selectors.DefaultSelector,
                            "select", side_effect=stop):
                        with self.assertRaises(
                                KeyboardInterrupt) as caught:
                            run_command(
                                [sys.executable, "-c",
                                 "print('hi')"],
                                directory, 30,
                                isolated=isolated)
                self.assertIs(caught.exception, stop)
                self._assert_reaped_and_balanced(spawned,
                                                 before)
            finally:
                self._reap_spawned(spawned)


if __name__ == "__main__":
    unittest.main()
