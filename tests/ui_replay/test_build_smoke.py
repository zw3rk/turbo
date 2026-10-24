#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Real-Make build smoke (lane A, A11 slice 2).

Runs only through Make in the root shell: builds the real app
binaries through build-borland-samples with a fresh BLDDIR and
the owned wrapper, then checks the measured receipt for the
editor profile. turbo_c shares the identical Make shape and is
covered by the fake matrix.
"""
import hashlib
import os
import sys
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

from build_receipt import fresh_make_receipt, run_command

ROOT = Path(__file__).resolve().parents[2]
WRAPPER = HERE / "cc_wrapper.py"


class BuildSmoke(unittest.TestCase):
    def test_real_make_borland_editor(self):
        self.assertTrue(WRAPPER.is_file())
        self.assertTrue(os.access(WRAPPER, os.X_OK))
        with tempfile.TemporaryDirectory(
                prefix="timui-build-smoke-") as directory:
            output = Path(directory) / "build"
            receipt = fresh_make_receipt(
                "borland_editor", ROOT, output,
                lambda argv, cwd: run_command(argv, cwd, 240),
                evidence={"head": "smoke", "dirty": ""})
            self.assertEqual(receipt["make_status"], 0)
            self.assertEqual(receipt["make_argv"][0], "make")
            self.assertIn("build-borland-samples",
                          receipt["make_argv"])
            self.assertIn("BLDDIR=" + str(output),
                          receipt["make_argv"])
            self.assertTrue(
                receipt["compiler"]["version"].strip())
            binary = output / "borland_editor"
            self.assertTrue(binary.is_file())
            self.assertEqual(
                receipt["binary"]["sha256"],
                hashlib.sha256(binary.read_bytes()).hexdigest())
            self.assertGreater(len(receipt["sources"]), 0)
            self.assertGreater(len(receipt["depfiles"]), 0)


if __name__ == "__main__":
    unittest.main()
