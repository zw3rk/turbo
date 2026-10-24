#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Known submitted actions require exact accepted-input counter deltas."""
import copy
import json
import os
import unittest
from unittest.mock import patch

import bridge

HELPER = os.environ["UI_NATIVE_PROCESS_BIN"]


class InputAccounting(unittest.TestCase):
    def test_untouched_input_and_drain_observations_have_exact_deltas(self):
        actions = [bridge.Action(0, b"XY"), bridge.Action(1)]
        result = bridge.run_case(HELPER, b"abc", actions)
        initial, typed, drained = result.observations
        self.assertEqual([item.accepted_actions for item in result.observations], [0, 1, 2])
        self.assertEqual(typed.accepted_input - initial.accepted_input, 2)
        self.assertEqual(drained.accepted_input - typed.accepted_input, 0)
        self.assertEqual(drained.primary, b"XYabc")

    def test_underreported_input_and_growth_on_drain_are_rejected(self):
        actions = [bridge.Action(0, b"XY"), bridge.Action(1)]
        result = bridge.run_case(HELPER, b"abc", actions)
        records = [json.loads(line) for line in result.stdout.splitlines()]
        mutations = []
        bad = copy.deepcopy(records)
        bad[1]["accepted_input"] = bad[2]["accepted_input"] = 1
        mutations.append(bad)
        bad = copy.deepcopy(records)
        bad[1]["accepted_input"] = 1
        mutations.append(bad)
        # Both remain monotonic and within the old submitted-prefix ceiling.
        # The second lies about where one byte was accepted: DRAIN has no bytes.
        for bad in mutations:
            with self.subTest(counters=[item.get("accepted_input") for item in bad]):
                with patch.object(bridge.json, "loads", side_effect=bad):
                    with self.assertRaises(bridge.BridgeFailure) as raised:
                        bridge.run_case(HELPER, b"abc", actions)
                self.assertEqual(raised.exception.kind, "observation")
                self.assertTrue(raised.exception.stdout.startswith(b'{"type":"observation"'))


if __name__ == "__main__":
    unittest.main()
