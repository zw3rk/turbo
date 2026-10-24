#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""run_command ownership regression guards (lane A, A11 slice 2).

Source review of foundation unit 1 found three concrete lifecycle
gaps; these paired controls pin them before any fix. Standalone
file importing only committed unit-1 names because
fresh_make_receipt is still absent and test_build_receipt.py
cannot be collected until it lands.

(1) An isolated timeout after the direct parent already exited
skips killpg (poll is non-None) and leaves the owned group
alive; a grandchild holding the capture pipes must still be
reaped. Paired with the live-parent group-kill positive in
test_build_receipt.py, which must keep passing.
(2) Selector setup runs before the try/finally, so an injected
setup error must still reap the exact child and balance fds,
then refuse with typed BuildError. Paired with the success
fd-balance positive below.
(3) Non-finite deadlines (inf/nan) must be rejected with
ValueError before Popen; a finite deadline must still spawn.

Two further ownership predicates pin the remaining
cleanup gaps. DefaultSelector construction runs after
launch but outside the cleanup guard: an injected
construction failure must still kill, reap, and close
before a typed refusal. The three cleanup waits (setup,
deadline, cap overflow) are unbounded: every cleanup
wait must carry a finite bound, and a reap timeout must
surface as BuildError rather than silent success or a
hang. Normal construction and prompt waits are covered
by the in-file positives.
"""
import math
import os
import selectors
import signal
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path
from unittest import mock

HERE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE))

from build_receipt import BuildError, run_command


class RunCommandRegression(unittest.TestCase):
    def _reap_owned_child(self, pid):
        """Kill a direct child and confirm the reap.

        True when no residual child remains (already gone
        or reaped here); False when still present after the
        bound, which must not read as cleaned.
        """
        try:
            os.kill(pid, signal.SIGKILL)
        except ProcessLookupError:
            return True
        except PermissionError:
            return False
        deadline = time.monotonic() + 5
        while True:
            try:
                reaped, _ = os.waitpid(pid, os.WNOHANG)
            except ChildProcessError:
                return False
            if reaped == pid:
                return True
            if time.monotonic() > deadline:
                return False
            time.sleep(0.05)

    def _quiesce_reparented(self, pid):
        """Signal a reparented grandchild; disappearance only.

        True only when disappearance was observed within the
        bound; False means still present. Never waits: a
        reparented pid is not ours to reap.
        """
        try:
            os.kill(pid, signal.SIGKILL)
        except ProcessLookupError:
            return True
        except PermissionError:
            return False
        deadline = time.monotonic() + 5
        while True:
            try:
                os.kill(pid, 0)
            except ProcessLookupError:
                return True
            if time.monotonic() > deadline:
                return False
            time.sleep(0.05)

    def _cleanup_pidfile(self, pidfile, settle):
        """Run settle over a pidfile pid; False when unreadable."""
        try:
            pid = int(Path(pidfile).read_text())
        except (OSError, ValueError):
            return False
        return settle(pid)

    def test_isolated_timeout_reaps_group_after_parent_exit(
            self):
        with tempfile.TemporaryDirectory(
                prefix="timui-run-command-") as directory:
            pidfile = Path(directory) / "grandchild.pid"
            grandchild = Path(directory) / "grandchild.py"
            grandchild.write_text(
                "import os, sys, time\n"
                "open(sys.argv[1], 'w').write("
                "str(os.getpid()))\n"
                "time.sleep(30)\n")
            parent = Path(directory) / "parent.py"
            parent.write_text(
                "import subprocess, sys\n"
                "subprocess.Popen([sys.executable, sys.argv[2],\n"
                "                  sys.argv[1]])\n")
            try:
                with self.assertRaises(subprocess.TimeoutExpired):
                    run_command([sys.executable, str(parent),
                                 str(pidfile), str(grandchild)],
                                directory, 3)
                orphan = int(pidfile.read_text())
                deadline = time.monotonic() + 5
                while True:
                    try:
                        os.kill(orphan, 0)
                    except ProcessLookupError:
                        break
                    if time.monotonic() > deadline:
                        self.fail("owned group survived parent exit")
                    time.sleep(0.05)
            finally:
                self._cleanup_pidfile(
                    pidfile, self._quiesce_reparented)

    def test_setup_failure_reaps_child_and_closes(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-run-command-") as directory:
            pidfile = Path(directory) / "child.pid"
            script = (
                "import os, time; "
                "open(r'%s', 'w').write(str(os.getpid())); "
                "time.sleep(30)" % pidfile)
            before = sorted(os.listdir("/dev/fd"))

            def fail_when_ready(*args, **kwargs):
                deadline = time.monotonic() + 5
                while True:
                    try:
                        if pidfile.read_text().strip():
                            break
                    except OSError:
                        pass
                    if time.monotonic() > deadline:
                        raise AssertionError(
                            "child never signalled readiness")
                    time.sleep(0.01)
                raise OSError("injected")

            try:
                with mock.patch.object(
                        selectors.DefaultSelector, "register",
                        side_effect=fail_when_ready):
                    with self.assertRaises(BuildError):
                        run_command([sys.executable, "-c", script],
                                    directory, 30)
                self.assertEqual(sorted(os.listdir("/dev/fd")),
                                 before)
                child = int(pidfile.read_text())
                deadline = time.monotonic() + 5
                while True:
                    try:
                        os.kill(child, 0)
                    except ProcessLookupError:
                        break
                    if time.monotonic() > deadline:
                        self.fail("setup-failed child not reaped")
                    time.sleep(0.05)
            finally:
                self._cleanup_pidfile(
                    pidfile, self._reap_owned_child)

    def test_success_balances_fds(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-run-command-") as directory:
            before = sorted(os.listdir("/dev/fd"))
            status, stdout, stderr = run_command(
                [sys.executable, "-c", "print('hi')"],
                directory, 30)
            self.assertEqual((status, stdout, stderr),
                             (0, b"hi\n", b""))
            self.assertEqual(sorted(os.listdir("/dev/fd")),
                             before)

    def test_nonfinite_deadline_rejected_before_spawn(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-run-command-") as directory:
            for timeout in (float("inf"), float("nan")):
                with self.subTest(timeout=timeout):
                    with mock.patch.object(
                            subprocess, "Popen") as popen:
                        with self.assertRaises(ValueError):
                            run_command(
                                [sys.executable, "-c", "pass"],
                                directory, timeout)
                    self.assertEqual(popen.call_count, 0)

    def test_finite_deadline_spawns(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-run-command-") as directory:
            real = subprocess.Popen
            with mock.patch.object(
                    subprocess, "Popen",
                    wraps=real) as popen:
                status, stdout, _ = run_command(
                    [sys.executable, "-c", "print('hi')"],
                    directory, 30)
            self.assertEqual((status, stdout), (0, b"hi\n"))
            self.assertEqual(popen.call_count, 1)

    def _spawn_capturing(self, spawned):
        real = subprocess.Popen

        def capturing(*args, **kwargs):
            proc = real(*args, **kwargs)
            spawned.append((proc, proc.wait))
            return proc

        return capturing

    def _spawn_wait_failing(self, waits, spawned):
        real = subprocess.Popen

        def failing(*args, **kwargs):
            proc = real(*args, **kwargs)
            original_wait = proc.wait

            def observing_wait(timeout=None):
                waits.append(timeout)
                raise subprocess.TimeoutExpired(
                    cmd=args[0], timeout=timeout)

            proc.wait = observing_wait
            spawned.append((proc, original_wait))
            return proc

        return failing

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

    def _assert_finite_bound(self, timeout):
        self.assertIsNotNone(timeout)
        self.assertTrue(math.isfinite(timeout))
        self.assertGreater(timeout, 0)
        self.assertLessEqual(timeout, 60)

    def test_selector_construction_failure_reaps_and_refuses(
            self):
        with tempfile.TemporaryDirectory(
                prefix="timui-run-command-") as directory:
            before = sorted(os.listdir("/dev/fd"))
            spawned = []
            try:
                with mock.patch.object(
                        subprocess, "Popen",
                        side_effect=self._spawn_capturing(
                            spawned)):
                    with mock.patch.object(
                            selectors, "DefaultSelector",
                            side_effect=OSError("injected")):
                        with self.assertRaises(BuildError):
                            run_command(
                                [sys.executable, "-c",
                                 "import time; time.sleep(30)"],
                                directory, 30)
                self.assertEqual(len(spawned), 1)
                proc, _ = spawned[0]
                self.assertIsNotNone(proc.returncode)
                self.assertEqual(sorted(os.listdir("/dev/fd")),
                                 before)
            finally:
                self._reap_spawned(spawned)

    def test_setup_reap_wait_is_bounded(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-run-command-") as directory:
            waits = []
            spawned = []
            try:
                with mock.patch.object(
                        subprocess, "Popen",
                        side_effect=self._spawn_wait_failing(
                            waits, spawned)):
                    with mock.patch.object(
                            selectors.DefaultSelector, "register",
                            side_effect=OSError("injected")):
                        with self.assertRaises(BuildError):
                            run_command(
                                [sys.executable, "-c",
                                 "import time; time.sleep(30)"],
                                directory, 30)
                self.assertEqual(len(waits), 1)
                self._assert_finite_bound(waits[0])
            finally:
                self._reap_spawned(spawned)

    def test_deadline_reap_wait_is_bounded(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-run-command-") as directory:
            waits = []
            spawned = []
            try:
                with mock.patch.object(
                        subprocess, "Popen",
                        side_effect=self._spawn_wait_failing(
                            waits, spawned)):
                    with self.assertRaises(BuildError):
                        run_command(
                            [sys.executable, "-c",
                             "import time; time.sleep(30)"],
                            directory, 2)
                self.assertEqual(len(waits), 1)
                self._assert_finite_bound(waits[0])
            finally:
                self._reap_spawned(spawned)

    def test_overflow_reap_wait_is_bounded(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-run-command-") as directory:
            waits = []
            spawned = []
            try:
                with mock.patch.object(
                        subprocess, "Popen",
                        side_effect=self._spawn_wait_failing(
                            waits, spawned)):
                    with self.assertRaises(BuildError):
                        run_command(
                            [sys.executable, "-c",
                             "import sys; sys.stdout.write("
                             "'x' * 3000000)"],
                            directory, 30, output_cap=1024)
                self.assertEqual(len(waits), 1)
                self._assert_finite_bound(waits[0])
            finally:
                self._reap_spawned(spawned)


if __name__ == "__main__":
    unittest.main()
