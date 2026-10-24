#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Owned CC recording wrapper (lane A, A11 slice 2).

Drives the wrapper executable against a fake compiler script:
passthrough status, record shape, depfile flags, fail-closed
refusals. The REAL_CC default path is covered by the real-Make
smoke, which never sets it.
"""
import json
import os
import signal
import stat
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
WRAPPER = HERE / "cc_wrapper.py"
FAKE_CC = """#!/bin/sh
echo "$@" >> "$FAKE_CC_LOG"
if [ "$1" = "--version" ]; then
  if [ -n "$FAKE_CC_VERSION_FAIL" ]; then exit 1; fi
  echo "fake cc 9.9"
  exit 0
fi
out=""
mf=""
prev=""
for arg in "$@"; do
  if [ "$prev" = "-o" ]; then out="$arg"; fi
  if [ "$prev" = "-MF" ]; then mf="$arg"; fi
  prev="$arg"
done
[ -n "$out" ] && printf 'fakeobj' > "$out"
[ -n "$mf" ] && printf '%s: fake.c\\n' "$out" > "$mf"
exit ${FAKE_CC_STATUS:-0}
"""
FAKE_CC_SLOW = """#!/bin/sh
echo "$@" >> "$FAKE_CC_LOG"
if [ "$1" = "--version" ]; then echo "slow cc 1.0"; exit 0; fi
echo $$ > "$FAKE_CC_PIDFILE"
sleep 20
"""
FAKE_CC_SLOW_VERSION = """#!/bin/sh
echo "$@" >> "$FAKE_CC_LOG"
if [ "$1" = "--version" ]; then
  sleep ${FAKE_CC_VERSION_SLEEP:-20}
  echo "slow version"
  exit 0
fi
out=""
prev=""
for arg in "$@"; do
  if [ "$prev" = "-o" ]; then out="$arg"; fi
  prev="$arg"
done
[ -n "$out" ] && printf 'fakeobj' > "$out"
exit 0
"""
FAKE_CC_SLOW_VERSION_PID = """#!/bin/sh
echo "$@" >> "$FAKE_CC_LOG"
if [ "$1" = "--version" ]; then
  echo $$ > "$FAKE_CC_PIDFILE"
  sleep ${FAKE_CC_VERSION_SLEEP:-20}
  echo "slow version"
  exit 0
fi
out=""
prev=""
for arg in "$@"; do
  if [ "$prev" = "-o" ]; then out="$arg"; fi
  prev="$arg"
done
[ -n "$out" ] && printf 'fakeobj' > "$out"
exit 0
"""


class CcWrapper(unittest.TestCase):
    def make_fake_cc(self, directory):
        path = Path(directory) / "fake-cc"
        path.write_text(FAKE_CC)
        path.chmod(path.stat().st_mode | stat.S_IXUSR)
        return path

    def make_named_fake_cc(self, directory, text, name):
        path = Path(directory) / name
        path.write_text(text)
        path.chmod(path.stat().st_mode | stat.S_IXUSR)
        return path

    def run_wrapper(self, args, directory, extra_env=None):
        env = {"PATH": os.environ.get("PATH", ""),
               "FAKE_CC_LOG": str(Path(directory) / "cc.log")}
        if extra_env:
            env.update(extra_env)
        return subprocess.run(
            [str(WRAPPER), *args], cwd=directory, env=env,
            capture_output=True, timeout=30)

    def test_passthrough_records_argv_status_compiler(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-cc-wrapper-") as directory:
            fake = self.make_fake_cc(directory)
            output = Path(directory) / "out" / "app.o"
            completed = self.run_wrapper(
                ["-std=c99", "fake.c", "-o", str(output)],
                directory, {"REAL_CC": str(fake)})
            self.assertEqual(completed.returncode, 0)
            record_path = (output.parent / "cc-records"
                           / "app.o.json")
            self.assertTrue(record_path.is_file())
            record = json.loads(record_path.read_text())
            self.assertIn("fake.c", record["argv"])
            self.assertIn("-o", record["argv"])
            self.assertIn(str(output), record["argv"])
            self.assertIn("-MMD", record["argv"])
            self.assertIn("-MF", record["argv"])
            self.assertEqual(record["status"], 0)
            self.assertTrue(
                record["compiler"]["path"].endswith("fake-cc"))
            self.assertIn("fake cc 9.9",
                          record["compiler"]["version"])
            self.assertEqual(record["output"], str(output))
            self.assertTrue(
                Path(record["depfile"]).is_file())
            log = Path(directory, "cc.log").read_text()
            self.assertIn("-MMD", log)
            self.assertTrue(output.is_file())

    def test_failure_status_passthrough(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-cc-wrapper-") as directory:
            fake = self.make_fake_cc(directory)
            output = Path(directory) / "out" / "app.o"
            completed = self.run_wrapper(
                ["broken.c", "-o", str(output)], directory,
                {"REAL_CC": str(fake), "FAKE_CC_STATUS": "3"})
            self.assertEqual(completed.returncode, 3)
            record = json.loads(
                (output.parent / "cc-records"
                 / "app.o.json").read_text())
            self.assertEqual(record["status"], 3)

    def test_missing_output_flag_fails_closed(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-cc-wrapper-") as directory:
            fake = self.make_fake_cc(directory)
            completed = self.run_wrapper(
                ["-std=c99", "fake.c"], directory,
                {"REAL_CC": str(fake)})
            self.assertNotEqual(completed.returncode, 0)
            self.assertFalse(
                Path(directory, "cc.log").exists())

    def test_version_capture_failure_fails_closed(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-cc-wrapper-") as directory:
            fake = self.make_fake_cc(directory)
            output = Path(directory) / "out" / "app.o"
            completed = self.run_wrapper(
                ["fake.c", "-o", str(output)], directory,
                {"REAL_CC": str(fake),
                 "FAKE_CC_VERSION_FAIL": "1"})
            self.assertNotEqual(completed.returncode, 0)
            log = Path(directory, "cc.log").read_text()
            self.assertNotIn("-o %s" % output, log)

    def test_multiple_output_flags_fail_closed(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-cc-wrapper-") as directory:
            fake = self.make_fake_cc(directory)
            completed = self.run_wrapper(
                ["a.c", "-o", "x.o", "-o", "y.o"], directory,
                {"REAL_CC": str(fake)})
            self.assertNotEqual(completed.returncode, 0)
            self.assertFalse(
                Path(directory, "cc.log").exists())

    def test_compiler_streams_recorded_to_files(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-cc-wrapper-") as directory:
            fake = self.make_fake_cc(directory)
            output = Path(directory) / "out" / "app.o"
            completed = self.run_wrapper(
                ["fake.c", "-o", str(output)], directory,
                {"REAL_CC": str(fake)})
            self.assertEqual(completed.returncode, 0)
            records = output.parent / "cc-records"
            self.assertEqual(
                (records / "app.o.stdout").read_bytes(), b"")
            self.assertEqual(
                (records / "app.o.stderr").read_bytes(), b"")

    def test_version_deadline_fires(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-cc-wrapper-") as directory:
            fake = self.make_named_fake_cc(
                directory, FAKE_CC_SLOW_VERSION, "slow-ver-cc")
            output = Path(directory) / "out" / "app.o"
            start = time.monotonic()
            completed = self.run_wrapper(
                ["fake.c", "-o", str(output)], directory,
                {"REAL_CC": str(fake),
                 "FAKE_CC_VERSION_SLEEP": "20",
                 "CC_VERSION_TIMEOUT": "3"})
            elapsed = time.monotonic() - start
            self.assertNotEqual(completed.returncode, 0)
            self.assertLess(elapsed, 15)
            log = Path(directory, "cc.log").read_text()
            self.assertNotIn("-o", log)

    def test_wrapper_stays_in_caller_group(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-cc-wrapper-") as directory:
            fake = self.make_named_fake_cc(
                directory, FAKE_CC_SLOW, "slow-cc")
            pidfile = Path(directory) / "cc.pid"
            output = Path(directory) / "out" / "app.o"
            env = {"PATH": os.environ.get("PATH", ""),
                   "FAKE_CC_LOG": str(Path(directory)
                                      / "cc.log"),
                   "FAKE_CC_PIDFILE": str(pidfile),
                   "REAL_CC": str(fake)}
            proc = subprocess.Popen(
                [str(WRAPPER), "fake.c", "-o", str(output)],
                cwd=directory, env=env,
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
                start_new_session=True)
            try:
                deadline = time.monotonic() + 10
                while not pidfile.exists():
                    if time.monotonic() > deadline:
                        self.fail("compiler never started")
                    time.sleep(0.05)
                compiler = int(pidfile.read_text())
                os.killpg(proc.pid, signal.SIGTERM)
                proc.wait(timeout=10)
                self.assertEqual(proc.returncode,
                                 -signal.SIGTERM)
                deadline = time.monotonic() + 5
                while True:
                    try:
                        os.kill(compiler, 0)
                    except ProcessLookupError:
                        break
                    if time.monotonic() > deadline:
                        self.fail("compiler survived group")
                    time.sleep(0.05)
            finally:
                if proc.poll() is None:
                    proc.kill()
                    proc.wait()

    def test_version_child_stays_in_caller_group(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-cc-wrapper-") as directory:
            fake = self.make_named_fake_cc(
                directory, FAKE_CC_SLOW_VERSION_PID,
                "slow-ver-pid-cc")
            pidfile = Path(directory) / "ver.pid"
            output = Path(directory) / "out" / "app.o"
            env = {"PATH": os.environ.get("PATH", ""),
                   "FAKE_CC_LOG": str(Path(directory)
                                      / "cc.log"),
                   "FAKE_CC_PIDFILE": str(pidfile),
                   "FAKE_CC_VERSION_SLEEP": "20",
                   "CC_VERSION_TIMEOUT": "60",
                   "REAL_CC": str(fake)}
            proc = subprocess.Popen(
                [str(WRAPPER), "fake.c", "-o", str(output)],
                cwd=directory, env=env,
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
                start_new_session=True)
            try:
                deadline = time.monotonic() + 10
                while not pidfile.exists():
                    if time.monotonic() > deadline:
                        self.fail("version child never started")
                    time.sleep(0.05)
                version_child = int(pidfile.read_text())
                os.killpg(proc.pid, signal.SIGTERM)
                proc.wait(timeout=10)
                self.assertEqual(proc.returncode,
                                 -signal.SIGTERM)
                deadline = time.monotonic() + 5
                while True:
                    try:
                        os.kill(version_child, 0)
                    except ProcessLookupError:
                        break
                    if time.monotonic() > deadline:
                        self.fail("version child survived group")
                    time.sleep(0.05)
            finally:
                if proc.poll() is None:
                    proc.kill()
                    proc.wait()

    def test_compile_deadline_fires(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-cc-wrapper-") as directory:
            fake = self.make_named_fake_cc(
                directory, FAKE_CC_SLOW, "slow-cc")
            pidfile = Path(directory) / "cc.pid"
            output = Path(directory) / "out" / "app.o"
            start = time.monotonic()
            completed = self.run_wrapper(
                ["fake.c", "-o", str(output)], directory,
                {"REAL_CC": str(fake),
                 "FAKE_CC_PIDFILE": str(pidfile),
                 "CC_COMPILE_TIMEOUT": "3"})
            elapsed = time.monotonic() - start
            self.assertNotEqual(completed.returncode, 0)
            self.assertLess(elapsed, 15)
            self.assertFalse(
                (output.parent / "cc-records"
                 / "app.o.json").exists())
            compiler = int(pidfile.read_text())
            deadline = time.monotonic() + 5
            while True:
                try:
                    os.kill(compiler, 0)
                except ProcessLookupError:
                    break
                if time.monotonic() > deadline:
                    self.fail("timed-out compiler survived")
                time.sleep(0.05)


if __name__ == "__main__":
    unittest.main()
