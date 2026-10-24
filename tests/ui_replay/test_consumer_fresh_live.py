#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Measured fresh-consumer live acceptance (lane A, A11 slice 3).

Acquires a real fresh_make_receipt per app and binds its selected
fresh output to launch, then checks the exact final file map.
Runs only through Make in the root shell.
"""
import argparse
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

from build_receipt import fresh_make_receipt, run_command
from consumer_v1 import consume_window_controls
from test_scenario_v1 import encode, golden_document

ARGS = None
ALPHA = b"alpha\r\n"
ROOT = Path(__file__).resolve().parents[2]


def git_evidence():
    head = subprocess.run(
        ["git", "rev-parse", "HEAD"], cwd=ROOT,
        capture_output=True, timeout=30, check=True,
        text=True).stdout.strip()
    dirty = subprocess.run(
        ["git", "status", "--short"], cwd=ROOT,
        capture_output=True, timeout=30, check=True,
        text=True).stdout.strip()
    return {"head": head, "dirty": dirty}


class ConsumerFreshLive(unittest.TestCase):
    def test_fresh_receipt_bound_launch_both_apps(self):
        evidence = git_evidence()
        self.assertTrue(evidence["head"])
        self.assertIsInstance(evidence["dirty"], str)
        for app in ("borland_editor", "turbo_c"):
            with self.subTest(app=app), \
                    tempfile.TemporaryDirectory(
                        prefix="timui-consume-fresh-") as parent:
                build_out = Path(parent) / "fresh-build"
                receipt = fresh_make_receipt(
                    app, ROOT, build_out,
                    lambda argv, cwd: run_command(argv, cwd,
                                                 240),
                    evidence=evidence)
                result = consume_window_controls(
                    encode(golden_document(app=app)), receipt,
                    run_parent=parent,
                    build_dir=str(build_out),
                    library=ARGS.library,
                    bundle_dir=str(Path(parent) / "bundles"))
                self.assertEqual(result["files"],
                                 {"controls.c": ALPHA})
                self.assertEqual(result["accepted_step"], 8)
                self.assertEqual(
                    sorted(entry.name
                           for entry in Path(parent).iterdir()),
                    ["fresh-build"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--library", required=True)
    ARGS, rest = parser.parse_known_args()
    unittest.main(argv=[__file__, *rest])
