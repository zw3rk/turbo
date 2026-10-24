#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Review issue 2026-10-03: retained history cannot have zero charged bytes.

See docs/handoff/2026-10-03-turbo-testing-model-app.md. This demands a logical
availability/charge relationship, not an allocation formula or exact size.
"""
import unittest

from app_compare import ComparisonFailure, compare_case
from cases import atomic_history, boundary_noops
from test_contract import atomic_observations, changed, observed


class RegressionZeroHistoryBytes(unittest.TestCase):
    def test_no_history_zero_passes_but_available_history_zero_fails(self):
        empty_history = tuple(observed(index, cursor=0 if index < 4 else 3)
                              for index in range(8))
        good = compare_case(boundary_noops(), empty_history)
        self.assertFalse(good.can_undo or good.can_redo or good.dirty)
        zero_history = tuple(changed(item, history_bytes=0)
                             for item in atomic_observations())
        for profile in ("borland", "emacs"):
            with self.subTest(profile=profile):
                with self.assertRaises(ComparisonFailure) as caught:
                    compare_case(atomic_history(profile), zero_history)
                self.assertEqual((caught.exception.step, caught.exception.field), (1, "history_bytes"))


if __name__ == "__main__":
    unittest.main()
