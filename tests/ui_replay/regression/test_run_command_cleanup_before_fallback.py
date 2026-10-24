#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""run_command cleanup-before-fallback guards (lane A, A11).

The sibling capture-faults helpers reap in a finally
that runs when the helper returns, before the caller
cleanup assertions — so those assertions could prove
test fallback rather than `run_command` ownership.
This separate file pins the correct order without
touching the frozen tests: cause identity, cached
return code, closed streams, and fd balance are all
asserted inside the try, with bounded fallback
cleanup only in the finally afterwards. A typed
error with cleanup omitted therefore fails, while
a typed error with cleanup complete passes. Both
isolated outer ownership and the allowed same-group
wrapper path; real owned `Popen` children, 30s
runs, 5s fallback waits.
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


class RunCommandCleanupBeforeFallback(unittest.TestCase):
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

    def _select_once(self, directory, isolated, err):
        before = self._fds()
        spawned = []
        try:
            with mock.patch.object(
                    subprocess, "Popen",
                    side_effect=self._spawn_capturing(
                        spawned)):
                with mock.patch.object(
                        selectors.DefaultSelector, "select",
                        side_effect=err):
                    with self.assertRaises(
                            BuildError) as caught:
                        run_command(
                            [sys.executable, "-c",
                             "print('hi')"],
                            directory, 30,
                            isolated=isolated)
            self.assertIs(caught.exception.__cause__, err)
            self._assert_reaped_and_balanced(spawned,
                                             before)
        finally:
            self._reap_spawned(spawned)

    def test_select_oserror_cleans_before_fallback(self):
        for isolated in (True, False):
            with self.subTest(isolated=isolated):
                with tempfile.TemporaryDirectory(
                        prefix="timui-run-command-"
                        ) as directory:
                    self._select_once(
                        directory, isolated,
                        OSError("select-boom"))

    def _read_once(self, directory, isolated, err):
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
            self.assertIs(caught.exception.__cause__, err)
            self._assert_reaped_and_balanced(spawned,
                                             before)
        finally:
            self._reap_spawned(spawned)

    def test_read_oserror_cleans_before_fallback(self):
        for isolated in (True, False):
            with self.subTest(isolated=isolated):
                with tempfile.TemporaryDirectory(
                        prefix="timui-run-command-"
                        ) as directory:
                    self._read_once(
                        directory, isolated,
                        OSError("read-boom"))


if __name__ == "__main__":
    unittest.main()
