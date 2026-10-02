#!/usr/bin/env python3
"""A live compiler has no exit result; a finished compiler has a real one."""
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
import argparse
import importlib.util
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

SPEC = importlib.util.spec_from_file_location(
    "sample_controls", Path(__file__).resolve().parents[1] / "test_sample_apps.py")
CONTROLS = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(CONTROLS)
ARGS = None


class CompilerTitle(unittest.TestCase):
    def test_real_completion_has_exit_status(self):
        self.check_title(False)

    def test_running_compiler_has_no_exit_status(self):
        self.check_title(True)

    def check_title(self, hanging):
        with tempfile.TemporaryDirectory(prefix="timui-sample-compiler-title-") as directory:
            path, record = Path(directory) / "source.c", Path(directory) / "argv.txt"
            source = b"alpha\r\n"
            path.write_bytes(source)
            controls = CONTROLS.Samples()
            mode = ("--hang",) if hanging else ()
            with controls.interactive("turbo_c", path, controls.compiler_env(record, *mode)) as (child, fd, wire, wait):
                self.assertTrue(wait(lambda: b"alpha" in wire))
                os.write(fd, b"\x1b[20~")
                marker = b"running" if hanging else b"finished"
                self.assertTrue(wait(lambda: record.exists() and marker in wire))
                raw = Path(directory) / "screen.raw"
                raw.write_bytes(wire)
                rendered = subprocess.run(
                    [str(Path(ARGS.build).resolve().parent.parent / "vt_render"),
                     "--cols", "80", "--rows", "24", str(raw)],
                    stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=2,
                    check=False,
                )
                self.assertEqual(rendered.returncode, 0, rendered.stderr)
                if hanging:
                    self.assertIn(b"compiler: running", rendered.stdout)
                    self.assertNotIn(b"(exit ", rendered.stdout)
                else:
                    self.assertIn(b"compiler: finished (exit 0)", rendered.stdout)
                self.assertIsNone(child.poll())
                self.assertEqual(path.read_bytes(), source)
                if not hanging:
                    os.write(fd, b"\x1bx")
                    self.assertTrue(wait(lambda: child.poll() is not None))
                    self.assertEqual(child.returncode, 0)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--build", required=True)
    parser.add_argument("--root", default=".")
    ARGS, remaining = parser.parse_known_args()
    CONTROLS.ARGS = ARGS
    unittest.main(argv=[__file__, *remaining])
