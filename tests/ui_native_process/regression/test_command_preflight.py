#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Malformed helper strings must fail before directory or child creation."""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch

import bridge

HELPER = os.environ["UI_NATIVE_PROCESS_BIN"]


class CommandPreflight(unittest.TestCase):
    def test_valid_command_creates_and_cleans_one_owned_instance(self):
        with patch.object(bridge.tempfile, "mkdtemp", wraps=tempfile.mkdtemp) as created, \
                patch.object(bridge.subprocess, "Popen", wraps=subprocess.Popen) as launched:
            result = bridge.run_case((HELPER,), b"abc", [])
        self.assertEqual(created.call_count, 1)
        self.assertEqual(launched.call_count, 1)
        self.assertEqual(result.returncode, 0)
        self.assertEqual(result.observations[0].primary, b"abc")
        self.assertTrue(result.cleanup_ok)
        self.assertFalse(Path(result.fixture_directory).exists())

    def test_nul_and_unencodable_executable_or_argument_have_no_side_effect(self):
        malformed = [HELPER + "\0", (HELPER, "argument\0tail"),
                     HELPER + "\ud800", (HELPER, "argument\ud800")]
        for command in malformed:
            with self.subTest(position="executable" if type(command) is str else "argument"):
                # A RED run stops at the first forbidden side effect without
                # creating a directory/child or printing inherited environment.
                with patch.object(bridge.tempfile, "mkdtemp", side_effect=AssertionError("entered directory creation")) as created, \
                        patch.object(bridge.subprocess, "Popen", side_effect=AssertionError("entered child launch")) as launched:
                    with self.assertRaises(ValueError):
                        bridge.run_case(command, b"abc", [])
                self.assertFalse(created.called)
                self.assertFalse(launched.called)


if __name__ == "__main__":
    unittest.main()
