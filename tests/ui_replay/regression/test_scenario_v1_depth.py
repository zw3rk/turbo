#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Scenario depth regression (lane A, A11 slice 1).

Source review: json.loads can raise RecursionError for a within-cap
document nested above Python's recursion limit, escaping the
ValueError-only catch in parse_scenario. A ~1100-deep payload must
refuse with typed ScenarioError retaining the exact raw. Paired with
the shallow ordinary acceptance in test_scenario_v1.py
(test_golden_validates, depth ~3), which must keep passing.
"""
import json
import sys
import unittest
from pathlib import Path
from unittest import mock

HERE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE))

from scenario_v1 import ScenarioError, parse_scenario


class ScenarioDepthRegression(unittest.TestCase):
    def test_1100_deep_lists_refuse_with_raw_retained(self):
        raw = b"[" * 1100 + b"1" + b"]" * 1100
        self.assertLessEqual(len(raw), 65536)
        with self.assertRaises(ScenarioError) as caught:
            parse_scenario(raw)
        self.assertEqual(caught.exception.raw, raw)

    def test_mocked_recursion_error_refuses_with_raw_retained(self):
        raw = json.dumps({
            "scenario_format": 1,
            "scenario_id": "window-controls-v1",
            "profile": "borland",
            "dimensions": {"cols": 299, "rows": 81},
            "app": "borland_editor",
            "fixture": {"name": "controls.c", "byte_len": 7,
                        "data_hex": "616c7068610d0a"},
        }, sort_keys=True).encode("utf-8")
        self.assertLessEqual(len(raw), 65536)
        with mock.patch("scenario_v1.json.loads",
                        side_effect=RecursionError("decoder nesting")):
            with self.assertRaises(ScenarioError) as caught:
                parse_scenario(raw)
        self.assertEqual(caught.exception.raw, raw)


if __name__ == "__main__":
    unittest.main()
