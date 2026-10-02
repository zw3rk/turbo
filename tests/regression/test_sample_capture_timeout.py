#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""An exited capture leader does not make an inherited stderr stream settled."""
import importlib.util
import json
import os
from pathlib import Path
import signal
import subprocess
import sys
import tempfile
import time
from types import SimpleNamespace
import unittest
from unittest import mock

SCRIPT = Path(__file__).resolve().parents[1] / "test_sample_visual.py"

WORKER = r'''
import importlib.util, json, os, sys
spec = importlib.util.spec_from_file_location("capture", sys.argv[1])
capture = importlib.util.module_from_spec(spec)
spec.loader.exec_module(capture)
try:
    wire, error, result = capture.capture_native(
        [sys.executable, sys.argv[2], sys.argv[3]], b"", os.environ.copy(), 80, 25)
except AssertionError as error:
    print(json.dumps({"refused": str(error)}))
else:
    print(json.dumps({"wire": wire.decode(), "stderr": error.decode(), "exit": result}))
'''
NORMAL = r'''
import os, sys
with open(sys.argv[1], "w") as record:
    record.write(str(os.getpid()))
os.write(1, b"initial cells\n\x1b[?25h\x1b[?2004l\x1b[?1049l")
os.write(2, b"honest final stderr\n")
'''
HELD = r'''
import os, signal, sys, time
leader = os.getpid()
holder = os.fork()
if holder == 0:
    os.close(0)
    os.close(1)
    signal.signal(signal.SIGTERM, signal.SIG_IGN)
    with open(sys.argv[1], "w") as record:
        record.write(f"{leader} {os.getpid()} {os.getpgrp()}")
    while True:
        time.sleep(1)
else:
    os.write(1, b"initial cells\n")
    os.write(2, b"leader final stderr\n")
    os._exit(0)
'''
CLOSED = r'''
import os, signal, sys, time
leader = os.getpid()
holder = os.fork()
if holder == 0:
    for descriptor in (0, 1, 2):
        os.close(descriptor)
    signal.signal(signal.SIGTERM, signal.SIG_IGN)
    with open(sys.argv[1], "w") as record:
        record.write(f"{leader} {os.getpid()} {os.getpgrp()}")
    while True:
        time.sleep(1)
else:
    while not os.path.exists(sys.argv[1]):
        time.sleep(.001)
    os.write(1, b"initial cells\n\x1b[?25h\x1b[?2004l\x1b[?1049l")
    os.write(2, b"honest final stderr\n")
    os._exit(0)
'''


def alive(pid):
    try:
        os.kill(pid, 0)
        return True
    except ProcessLookupError:
        return False


class CaptureDeadline(unittest.TestCase):
    def exercise(self, child_source, held=False, descendant=False):
        with tempfile.TemporaryDirectory(prefix="timui-capture-timeout-") as directory:
            root = Path(directory)
            worker, child, record = root / "worker.py", root / "child.py", root / "pids"
            worker.write_text(WORKER)
            child.write_text(child_source)
            process = subprocess.Popen([sys.executable, str(worker), str(SCRIPT),
                                        str(child), str(record)], stdout=subprocess.PIPE,
                                       stderr=subprocess.PIPE, start_new_session=True)
            started = time.monotonic()
            try:
                try:
                    stdout, stderr = process.communicate(timeout=9)
                except subprocess.TimeoutExpired:
                    self.fail("capture blocked after leader exit beyond its six-second deadline")
                elapsed = time.monotonic() - started
                self.assertEqual(process.returncode, 0, stderr)
                receipt = json.loads(stdout)
                self.assertLess(elapsed, 8)
                pids = [int(value) for value in record.read_text().split()]
                if held or descendant:
                    self.assertEqual(pids[0], pids[2], "holder escaped the owned session group")
                if held:
                    self.assertIn("bounded", receipt.get("refused", ""))
                    self.assertGreaterEqual(elapsed, 1.8)
                else:
                    self.assertEqual(receipt["exit"], 0)
                    self.assertIn("initial cells", receipt["wire"])
                    for restored in ("\x1b[?25h", "\x1b[?2004l", "\x1b[?1049l"):
                        self.assertIn(restored, receipt["wire"])
                    self.assertEqual(receipt["stderr"], "honest final stderr\n")
                until = time.monotonic() + 2
                owned = pids[:2 if held or descendant else 1]
                while any(alive(pid) for pid in owned) and time.monotonic() < until:
                    time.sleep(0.01)
                self.assertFalse(any(alive(pid) for pid in owned),
                                 "capture left an owned leader/holder alive")
            finally:
                # The RED also stays bounded and leaves no background holder.
                if (held or descendant) and record.exists():
                    leader, holder, group = [int(value) for value in record.read_text().split()]
                    try:
                        if group == leader and os.getpgid(holder) == group:
                            os.killpg(group, signal.SIGKILL)
                    except ProcessLookupError:
                        pass
                if process.poll() is None:
                    os.killpg(process.pid, signal.SIGKILL)
                process.communicate(timeout=2)

    def test_normal_final_stderr_and_real_exit(self):
        self.exercise(NORMAL)

    def test_exited_leader_with_stderr_holder_refuses_and_cleans(self):
        self.exercise(HELD, True)

    def test_settled_streams_still_clean_the_owned_group(self):
        self.exercise(CLOSED, descendant=True)

    def test_missing_waitid_refuses_before_allocating_a_pty(self):
        spec = importlib.util.spec_from_file_location("capture", SCRIPT)
        capture = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(capture)
        with mock.patch.object(capture.os, "waitid", None, create=True), \
             mock.patch.object(capture.pty, "openpty", side_effect=AssertionError("PTY created before capability guard")):
            with self.assertRaisesRegex(AssertionError, "requires.*waitid"):
                capture.capture_native([], b"", os.environ.copy(), 80, 25)

    def test_cleanup_permission_error_is_not_ignored_on_other_platforms(self):
        spec = importlib.util.spec_from_file_location("capture", SCRIPT)
        capture = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(capture)
        with mock.patch.object(capture, "sys", SimpleNamespace(platform="linux"), create=True), \
             mock.patch.object(capture.os, "killpg", side_effect=PermissionError(1, "denied")):
            with self.assertRaises(PermissionError):
                capture.capture_native([sys.executable, "-c", "pass"], b"", os.environ.copy(), 80, 25)

    def test_cleanup_permission_error_requires_an_observed_exit(self):
        spec = importlib.util.spec_from_file_location("capture", SCRIPT)
        capture = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(capture)
        kill_group = os.killpg

        def denied_after_cleanup(group, signum):
            kill_group(group, signum)
            raise PermissionError(1, "denied")

        with mock.patch.object(capture, "sys", SimpleNamespace(platform="darwin"), create=True), \
             mock.patch.object(capture.time, "monotonic", side_effect=(0, 7)), \
             mock.patch.object(capture.os, "killpg", side_effect=denied_after_cleanup):
            with self.assertRaises(PermissionError):
                capture.capture_native([sys.executable, "-c", "import time; time.sleep(20)"],
                                       b"", os.environ.copy(), 80, 25)


if __name__ == "__main__":
    unittest.main()
