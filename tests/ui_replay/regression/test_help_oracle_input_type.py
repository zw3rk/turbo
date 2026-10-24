#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""CUP input bytes-only regression (lane A, A09 U2).

Paired guards for the root source-review gap
at 30eba8b7: `cup_positions_in_bounds` caller
data is exactly `bytes`. `bytearray` and
`memoryview` are refused with TypeError —
never silently copied or coerced. Exact
`bytes` input keeps the audited contract.
RED until the helper source narrows; the
frozen 42 stay untouched.
"""
import sys
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE))

from help_oracles import cup_positions_in_bounds


class CupInputTypeTests(unittest.TestCase):
    """Bytes-only caller data contract."""

    def test_bytes_accepted(self):
        positions, ok = cup_positions_in_bounds(
            b"\x1b[1;1H", 299, 81)
        self.assertEqual(positions, [(1, 1)])
        self.assertTrue(ok)

    def test_bytearray_and_memoryview_refused(self):
        with self.assertRaises(TypeError):
            cup_positions_in_bounds(
                bytearray(b"\x1b[1;1H"), 299, 81)
        with self.assertRaises(TypeError):
            cup_positions_in_bounds(
                memoryview(b"\x1b[1;1H"), 299, 81)


if __name__ == "__main__":
    unittest.main()
