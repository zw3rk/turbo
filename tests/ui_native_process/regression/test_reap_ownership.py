#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""The parent may remove its fixture subtree only after confirmed reap."""
import errno
import os
from pathlib import Path
import shutil
import signal
import subprocess
import sys
import unittest
from unittest.mock import patch

import bridge
from fixture_clock import after_capture

HELPER = os.environ["UI_NATIVE_PROCESS_BIN"]
LIVE = ("import os,pathlib,sys,time; sys.stdin.buffer.read(); "
        "(pathlib.Path(sys.argv[-1])/'owned').write_bytes(b'live'); "
        "os.write(1,b'partial'); os.write(2,b'owned'); "
        "os.close(1); os.close(2); time.sleep(20)")


class ReapOwnership(unittest.TestCase):
    def setUp(self):
        self.children = []
        self.real_popen = subprocess.Popen
        self.real_wait = subprocess.Popen.wait

    def tearDown(self):
        # Both RED failures own only these fresh children and their directories.
        for child in self.children:
            try:
                child.kill()
            except ProcessLookupError:
                pass
            self.real_wait(child, timeout=2)
            for stream in (child.stdin, child.stdout, child.stderr):
                stream.close()
            directory = Path(child.args[-1])
            if directory.exists():
                shutil.rmtree(directory)

    def spawn(self, *args, **kwargs):
        child = self.real_popen(*args, **kwargs)
        self.children.append(child)
        return child

    def test_normal_reaped_helper_removes_only_its_owned_directory(self):
        with patch.object(bridge.subprocess, "Popen", side_effect=self.spawn):
            result = bridge.run_case(HELPER, b"abc", [])
        self.assertEqual(result.returncode, 0)
        self.assertTrue(result.cleanup_ok)
        self.assertFalse(Path(result.fixture_directory).exists())
        self.assertTrue(all(stream.closed for stream in
                            (self.children[0].stdin, self.children[0].stdout,
                             self.children[0].stderr)))

    def test_live_group_refusal_uses_only_owned_child_kill_then_reap(self):
        for refusal in (errno.EINVAL, errno.EPERM):
            killed = []

            def spawn(*args, **kwargs):
                child = self.spawn(*args, **kwargs)
                real_kill = child.kill

                def kill():
                    killed.append(child.pid)
                    return real_kill()

                child.kill = kill
                return child

            with self.subTest(errno=refusal):
                with after_capture(stdout=b"partial", stderr=b"owned") as readiness, \
                        patch.object(bridge.subprocess, "Popen", side_effect=spawn), \
                        patch.object(bridge.os, "killpg", side_effect=OSError(refusal, "injected refusal")):
                    with self.assertRaises(bridge.BridgeFailure) as raised:
                        bridge.run_case((sys.executable, "-c", LIVE), b"abc", [], timeout=0.2)
                failure, child = raised.exception, self.children[-1]
                self.assertTrue(readiness.ready)
                self.assertFalse(readiness.setup_expired)
                self.assertEqual(failure.kind, "timeout")
                self.assertEqual(killed, [child.pid])
                self.assertEqual(failure.returncode, -signal.SIGKILL)
                self.assertEqual((failure.stdout, failure.stderr), (b"partial", b"owned"))
                self.assertIsNotNone(child.returncode)
                self.assertFalse(Path(failure.fixture_directory).exists())

    def test_unknown_final_reap_preserves_owned_subtree_and_capture(self):
        def spawn(*args, **kwargs):
            child = self.spawn(*args, **kwargs)

            def wait(*arguments, **options):
                raise subprocess.TimeoutExpired("injected unknown reap", 2)

            child.wait = wait
            return child

        with after_capture(stdout=b"partial", stderr=b"owned") as readiness, \
                patch.object(bridge.subprocess, "Popen", side_effect=spawn):
            with self.assertRaises(bridge.BridgeFailure) as raised:
                bridge.run_case((sys.executable, "-c", LIVE), b"abc", [], timeout=0.2)
        failure, child = raised.exception, self.children[-1]
        self.assertTrue(readiness.ready)
        self.assertFalse(readiness.setup_expired)
        self.assertEqual(failure.kind, "reap")
        self.assertIsNone(failure.returncode)
        self.assertIsNone(child.returncode)
        self.assertEqual((failure.stdout, failure.stderr), (b"partial", b"owned"))
        self.assertTrue(Path(failure.fixture_directory).is_dir())
        self.assertEqual((Path(failure.fixture_directory)/"owned").read_bytes(), b"live")
        self.assertTrue(all(stream.closed for stream in
                            (child.stdin, child.stdout, child.stderr)))
        # tearDown performs the missing confirmed reap before deleting this subtree.

    def test_normal_exit_reports_signal_outcome_separate_from_native_cleanup(self):
        real_killpg = os.killpg
        expected = []

        def killpg(group, sig):
            try:
                result = real_killpg(group, sig)
            except ProcessLookupError:
                expected.append("absent")
                raise
            except PermissionError:
                expected.append("permission_refused")
                raise
            expected.append("sent")
            return result

        with patch.object(bridge.subprocess, "Popen", side_effect=self.spawn), \
                patch.object(bridge.os, "killpg", side_effect=killpg):
            result = bridge.run_case(HELPER, b"abc", [])
        self.assertTrue(result.cleanup_ok)
        self.assertEqual(expected, [result.initial_group_signal])
        self.assertIs(type(result.initial_group_signal), str)

    def test_permission_refusal_with_live_member_is_explicitly_unconfirmed(self):
        valid = bridge.run_case(HELPER, b"abc", []).stdout
        script = ("import subprocess,sys; "
                  "p=subprocess.Popen([sys.executable,'-c','import time; time.sleep(20)'], "
                  "stdin=subprocess.DEVNULL,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL); "
                  "sys.stderr.write(str(p.pid)); sys.stderr.flush(); sys.stdin.buffer.read(); "
                  f"sys.stdout.buffer.write({valid!r})")
        member, observed_live, cleaned = bytearray(), [], []
        real_read, real_killpg = os.read, os.killpg
        stderr_fd = None

        def spawn(*args, **kwargs):
            nonlocal stderr_fd
            child = self.spawn(*args, **kwargs)
            stderr_fd = child.stderr.fileno()
            real_wait = child.wait

            def wait(*arguments, **options):
                # The test owns the still-unreaped leader. Stop its initial
                # group before releasing that identity, even during RED.
                if not cleaned:
                    real_killpg(child.pid, signal.SIGKILL)
                    cleaned.append(child.pid)
                return real_wait(*arguments, **options)

            child.wait = wait
            return child

        def read(fd, length):
            value = real_read(fd, length)
            if fd == stderr_fd:
                member.extend(value)
            return value

        def killpg(group, sig):
            self.assertEqual(group, self.children[-1].pid)
            os.kill(int(member), 0)
            observed_live.append(int(member))
            raise PermissionError(errno.EPERM, "injected refusal with live member")

        with patch.object(bridge.subprocess, "Popen", side_effect=spawn), \
                patch.object(bridge.os, "read", side_effect=read), \
                patch.object(bridge.os, "killpg", side_effect=killpg):
            result = bridge.run_case((sys.executable, "-c", script), b"abc", [])
        self.assertEqual(len(observed_live), 1)
        self.assertEqual(len(cleaned), 1)
        self.assertEqual(result.initial_group_signal, "permission_refused")
        self.assertTrue(result.cleanup_ok)
        self.assertEqual(result.returncode, 0)
        self.assertFalse(Path(result.fixture_directory).exists())

    def test_group_error_metadata_survives_typed_failure(self):
        with patch.object(bridge.subprocess, "Popen", side_effect=self.spawn), \
                patch.object(bridge.os, "killpg", side_effect=OSError(errno.EINVAL, "injected refusal")):
            with self.assertRaises(bridge.BridgeFailure) as raised:
                bridge.run_case(HELPER, b"abc", [])
        self.assertEqual(raised.exception.kind, "group")
        self.assertEqual(raised.exception.initial_group_signal, "failed")
        self.assertEqual(raised.exception.returncode, 0)


if __name__ == "__main__":
    unittest.main()
