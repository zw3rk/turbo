#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Initial-group cleanup on completion (lane A, A11 slice 2).

Independent source review: an isolated outer run_command
returns any completed Make status without cleaning its
owned initial group; a compiler shell can fork a
same-group sleeper that outlives the timed-out direct
child and stays alive when Make reports the error. This
is the initial group only, separate from descendants
that escape to other groups.

Paired controls: a normal completed command keeps its
exact status and streams, while an isolated command
that exits nonzero with a same-group sleeper (streams
already closed, so capture completes) must have its
owned group cleaned before the return is accepted, with
the nonzero status and streams preserved.
"""
import os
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

from build_receipt import run_command


class InitialGroupCleanup(unittest.TestCase):
    def _spawn_capturing(self, spawned):
        real = subprocess.Popen

        def capturing(*args, **kwargs):
            proc = real(*args, **kwargs)
            spawned.append(proc)
            return proc

        return capturing

    def _quiesce_reparented(self, pid):
        """Signal a reparented sleeper; disappearance only.

        True only when disappearance was observed within
        the bound; False means still present. Never waits:
        a reparented pid is not ours to reap.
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

    def test_completed_command_preserves_status_and_streams(
            self):
        with tempfile.TemporaryDirectory(
                prefix="timui-group-cleanup-") as directory:
            status, out, err = run_command(
                [sys.executable, "-c",
                 "import sys; "
                 "sys.stdout.write('out\\n'); "
                 "sys.stderr.write('err\\n'); "
                 "sys.exit(7)"],
                directory, 30)
            self.assertEqual((status, out, err),
                             (7, b"out\n", b"err\n"))

    def test_isolated_nonzero_completion_cleans_owned_group(
            self):
        with tempfile.TemporaryDirectory(
                prefix="timui-group-cleanup-") as directory:
            pidfile = Path(directory) / "sleeper.pid"
            sleeper = Path(directory) / "sleeper.py"
            sleeper.write_text(
                "import os, sys, time\n"
                "for fd in (1, 2):\n"
                "    try:\n"
                "        os.close(fd)\n"
                "    except OSError:\n"
                "        pass\n"
                "open(sys.argv[1], 'w').write("
                "str(os.getpid()))\n"
                "time.sleep(30)\n")
            parent = Path(directory) / "parent.py"
            parent.write_text(
                "import subprocess, sys, time\n"
                "from pathlib import Path\n"
                "pidfile = Path(sys.argv[1])\n"
                "subprocess.Popen([sys.executable, sys.argv[2],\n"
                "                  sys.argv[1]])\n"
                "deadline = time.monotonic() + 10\n"
                "while not pidfile.exists():\n"
                "    if time.monotonic() > deadline:\n"
                "        sys.exit(9)\n"
                "    time.sleep(0.01)\n"
                "sys.stdout.write('parent-out\\n')\n"
                "sys.stderr.write('parent-err\\n')\n"
                "sys.exit(4)\n")
            spawned = []
            try:
                with mock.patch.object(
                        subprocess, "Popen",
                        side_effect=self._spawn_capturing(
                            spawned)):
                    status, out, err = run_command(
                        [sys.executable, str(parent),
                         str(pidfile), str(sleeper)],
                        directory, 30)
                self.assertEqual(
                    (status, out, err),
                    (4, b"parent-out\n", b"parent-err\n"))
                self.assertEqual(len(spawned), 1)
                group = spawned[0].pid
                orphan = int(pidfile.read_text())
                deadline = time.monotonic() + 5
                while True:
                    try:
                        os.kill(orphan, 0)
                    except ProcessLookupError:
                        break
                    if time.monotonic() > deadline:
                        self.fail("sleeper survived completion")
                    time.sleep(0.05)
                deadline = time.monotonic() + 5
                while True:
                    try:
                        os.killpg(group, 0)
                    except ProcessLookupError:
                        break
                    if time.monotonic() > deadline:
                        self.fail("owned group not empty")
                    time.sleep(0.05)
            finally:
                self._cleanup_pidfile(
                    pidfile, self._quiesce_reparented)


if __name__ == "__main__":
    unittest.main()
