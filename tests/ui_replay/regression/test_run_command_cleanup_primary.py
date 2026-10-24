#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""run_command cleanup-primary guards (lane A, A11).

When owned cleanup itself fails, the secondary fault
must not replace the primary one: a `reap_target`
timeout after a capture fault currently masks the
original capture cause (or the identical
KeyboardInterrupt). This separate file pins the
primary-preserving contract without touching the
frozen tests: the original OSError stays the capture
BuildError cause (the identical KI still propagates),
the secondary BuildError is retained as
`cleanup_error` keeping the original TimeoutExpired
cause, the owned wait still ran with a finite bound,
streams close, fds balance, and the cached reap stays
unconfirmed before the finally fallback reaps with
the saved real wait. Both isolated outer ownership
and the allowed same-group wrapper path; real owned
`Popen` children, 30s runs, 5s fallback waits.
"""
import math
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


class RunCommandCleanupPrimary(unittest.TestCase):
    def _spawn_capturing(self, spawned):
        real = subprocess.Popen

        def capturing(*args, **kwargs):
            proc = real(*args, **kwargs)
            spawned.append(proc)
            return proc

        return capturing

    def _spawn_recording_fds(self, spawned, wanted):
        real = subprocess.Popen

        def recording(*args, **kwargs):
            proc = real(*args, **kwargs)
            spawned.append(proc)
            wanted.add(proc.stdout.fileno())
            wanted.add(proc.stderr.fileno())
            return proc

        return recording

    def _timing_out_wait(self, waited, expired):
        def timing_out(timeout=None):
            waited.append(timeout)
            raise expired

        return timing_out

    def _reap_spawned_real(self, spawned, real_wait):
        for proc in spawned:
            try:
                proc.kill()
            except OSError:
                pass
            try:
                real_wait(proc, timeout=5)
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

    def _assert_primary_kept(self, primary, err, expired,
                             waited, spawned, before):
        self.assertIs(primary.__cause__, err)
        cleanup = primary.cleanup_error
        self.assertIsInstance(cleanup, BuildError)
        self.assertIs(cleanup.__cause__, expired)
        self.assertTrue(waited)
        for bound in waited:
            self.assertTrue(math.isfinite(bound))
        self.assertEqual(len(spawned), 1)
        proc = spawned[0]
        self.assertIsNone(proc.returncode)
        self.assertTrue(proc.stdout.closed)
        self.assertTrue(proc.stderr.closed)
        self.assertEqual(self._fds(), before)

    def _select_primary(self, directory, isolated, err):
        expired = subprocess.TimeoutExpired(["run"], 5)
        waited = []
        real_wait = subprocess.Popen.wait
        before = self._fds()
        spawned = []
        try:
            with mock.patch.object(
                    subprocess.Popen, "wait",
                    side_effect=self._timing_out_wait(
                        waited, expired)):
                with mock.patch.object(
                        subprocess, "Popen",
                        side_effect=self._spawn_capturing(
                            spawned)):
                    with mock.patch.object(
                            selectors.DefaultSelector,
                            "select", side_effect=err):
                        with self.assertRaises(
                                BuildError) as caught:
                            run_command(
                                [sys.executable, "-c",
                                 "import sys, time; "
                                 "sys.stdout.write("
                                 "'captured-bytes\\n'); "
                                 "sys.stdout.flush(); "
                                 "time.sleep(30)"],
                                directory, 30,
                                isolated=isolated)
            self._assert_primary_kept(
                caught.exception, err, expired,
                waited, spawned, before)
        finally:
            self._reap_spawned_real(spawned, real_wait)

    def test_select_oserror_keeps_primary(self):
        for isolated in (True, False):
            with self.subTest(isolated=isolated):
                with tempfile.TemporaryDirectory(
                        prefix="timui-run-command-"
                        ) as directory:
                    self._select_primary(
                        directory, isolated,
                        OSError("select-boom"))

    def _read_primary(self, directory, isolated, err):
        expired = subprocess.TimeoutExpired(["run"], 5)
        waited = []
        real_wait = subprocess.Popen.wait
        before = self._fds()
        spawned = []
        wanted = set()
        try:
            with mock.patch.object(
                    subprocess.Popen, "wait",
                    side_effect=self._timing_out_wait(
                        waited, expired)):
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
                                 "import sys, time; "
                                 "sys.stdout.write("
                                 "'captured-bytes\\n'); "
                                 "sys.stdout.flush(); "
                                 "time.sleep(30)"],
                                directory, 30,
                                isolated=isolated)
            self._assert_primary_kept(
                caught.exception, err, expired,
                waited, spawned, before)
        finally:
            self._reap_spawned_real(spawned, real_wait)

    def test_read_oserror_keeps_primary(self):
        for isolated in (True, False):
            with self.subTest(isolated=isolated):
                with tempfile.TemporaryDirectory(
                        prefix="timui-run-command-"
                        ) as directory:
                    self._read_primary(
                        directory, isolated,
                        OSError("read-boom"))

    def _interrupt_primary(self, isolated):
        stop = KeyboardInterrupt("cancel-boom")
        expired = subprocess.TimeoutExpired(["run"], 5)
        waited = []
        real_wait = subprocess.Popen.wait
        with tempfile.TemporaryDirectory(
                prefix="timui-run-command-") as directory:
            before = self._fds()
            spawned = []
            try:
                with mock.patch.object(
                        subprocess.Popen, "wait",
                        side_effect=self._timing_out_wait(
                            waited, expired)):
                    with mock.patch.object(
                            subprocess, "Popen",
                            side_effect=self._spawn_capturing(
                                spawned)):
                        with mock.patch.object(
                                selectors.DefaultSelector,
                                "select",
                                side_effect=stop):
                            with self.assertRaises(
                                    KeyboardInterrupt
                                    ) as caught:
                                run_command(
                                    [sys.executable, "-c",
                                     "import time; "
                                     "time.sleep(30)"],
                                    directory, 30,
                                    isolated=isolated)
                self.assertIs(caught.exception, stop)
                cleanup = caught.exception.cleanup_error
                self.assertIsInstance(cleanup, BuildError)
                self.assertIs(cleanup.__cause__, expired)
                self.assertTrue(waited)
                for bound in waited:
                    self.assertTrue(math.isfinite(bound))
                self.assertEqual(len(spawned), 1)
                proc = spawned[0]
                self.assertIsNone(proc.returncode)
                self.assertTrue(proc.stdout.closed)
                self.assertTrue(proc.stderr.closed)
                self.assertEqual(self._fds(), before)
            finally:
                self._reap_spawned_real(spawned,
                                        real_wait)

    def test_keyboard_interrupt_keeps_primary(self):
        for isolated in (True, False):
            with self.subTest(isolated=isolated):
                self._interrupt_primary(isolated)


if __name__ == "__main__":
    unittest.main()
