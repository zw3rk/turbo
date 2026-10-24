#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Closed consumer live replay (lane A, A11 slice 3).

Diagnostic/provided-binary case: binds app+hash of a provided
ARGS.build binary, outside fresh-build acceptance. The measured
fresh acceptance lives in test_consumer_fresh_live.py. Runs only
through Make in the root shell.
"""
import argparse
import hashlib
import sys
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

from consumer_v1 import consume_window_controls
from test_scenario_v1 import encode, golden_document

ARGS = None
ALPHA = b"alpha\r\n"


class ConsumerLive(unittest.TestCase):
    # Diagnostic/provided-binary case, outside fresh-build
    # acceptance; body frozen, see test_consumer_fresh_live.py.
    def test_provided_binary_final_map_diagnostic(self):
        for app in ("borland_editor", "turbo_c"):
            with self.subTest(app=app), \
                    tempfile.TemporaryDirectory(
                        prefix="timui-consume-live-") as parent:
                binary = Path(ARGS.build) / app
                receipt = {
                    "app": app,
                    "binary": {"sha256": hashlib.sha256(
                        binary.read_bytes()).hexdigest()},
                }
                result = consume_window_controls(
                    encode(golden_document(app=app)), receipt,
                    run_parent=parent, build_dir=ARGS.build,
                    library=ARGS.library,
                    bundle_dir=str(Path(parent) / "bundles"))
                self.assertEqual(result["files"],
                                 {"controls.c": ALPHA})
                self.assertEqual(result["accepted_step"], 8)
                self.assertEqual(list(Path(parent).iterdir()),
                                 [])


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--build", required=True)
    parser.add_argument("--library", required=True)
    ARGS, rest = parser.parse_known_args()
    unittest.main(argv=[__file__, *rest])
