#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Spaced-name strict-fresh live acceptance (lane A, A11 slice 3).

Calls the actual consume_fresh_window_controls entry with
a measured Make runner on both real sample apps using a
spaced fixture name, through the default real driver, and
asserts strict completion with the exact spaced final
map plus retained compiler and binary build evidence.
Runs only through Make in the root shell. The qualified
test_consumer_fresh_acceptance.py stays byte-identical.
"""
import argparse
import json
import os
import sys
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

from build_receipt import run_command
from consumer_v1 import consume_fresh_window_controls
from test_scenario_v1 import encode, golden_document

ARGS = None
ALPHA = b"alpha\r\n"
ALPHA_HEX = "616c7068610d0a"
SPACED = "my controls.c"
ROOT = Path(__file__).resolve().parents[2]
MAKE_TIMEOUT_S = 240


def _measured_runner(argv, cwd):
    return run_command(argv, cwd, MAKE_TIMEOUT_S)


class ConsumerFreshAcceptanceSpaces(unittest.TestCase):
    def test_spaced_fresh_acceptance_both_apps(self):
        fixture = {"name": SPACED, "byte_len": 7,
                   "data_hex": ALPHA_HEX}
        for app in ("borland_editor", "turbo_c"):
            with self.subTest(app=app), \
                    tempfile.TemporaryDirectory(
                        prefix="timui-fresh-spaces-") as parent:
                result = consume_fresh_window_controls(
                    encode(golden_document(
                        app=app, fixture=dict(fixture))),
                    repo_root=ROOT, run_parent=parent,
                    library=ARGS.library,
                    bundle_dir=str(Path(parent) / "bundles"),
                    make_runner=_measured_runner)
                self.assertEqual(result["files"],
                                 {SPACED: ALPHA})
                self.assertEqual(result["accepted_step"], 8)
                self.assertEqual(result["exit_status"], 0)
                self.assertTrue(result["reaped"])
                self.assertTrue(result["completed"])
                cleanup = result["cleanup"]
                self.assertTrue(cleanup["reaped"])
                self.assertFalse(cleanup["group_alive"])
                self.assertTrue(cleanup["within_budget"])
                self.assertEqual(
                    cleanup["descendant_coverage"],
                    "initial-group-only")
                self.assertIsNone(cleanup["teardown_error"])
                self.assertTrue(
                    result["close"]["within_budget"])
                self.assertEqual(
                    sorted(entry.name
                           for entry in Path(parent).iterdir()),
                    ["fresh-build"])
                build = Path(parent) / "fresh-build"
                binary = build / app
                self.assertTrue(binary.is_file())
                self.assertTrue(os.access(binary, os.X_OK))
                record = json.loads(
                    (build / "cc-records" / (app + ".json")
                     ).read_text())
                self.assertEqual(record["status"], 0)
                self.assertTrue(
                    record["compiler"]["version"].strip())


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--library", required=True)
    ARGS, rest = parser.parse_known_args()
    unittest.main(argv=[__file__, *rest])
