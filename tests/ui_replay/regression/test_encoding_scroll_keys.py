#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Scroll-key encoder guards (lane A, A09 U2).

NEW paired encoder tests before source: the
U2 scroll phase needs PgDn and Ctrl-Home
bytes. `pagedown` is `CSI 6 ~` (parser
csi_tilde 6 maps to PAGE_DOWN) and
`ctrl_home` is `CSI 1;5H` (csi_letter H
with `;5` modifier decode maps to HOME with
ctrl, routed to document-home). Both are
profile-independent like the existing
function keys. `ctrl_home` is the single
carved-out navigation chord. Baseline
Emacs Ctrl-A/E/K resolve as before; every
other prepared ctrl_* chord stays refused,
deferred pending I12 shortcut adoption.
Key names are veto points at read-back.
"""
import sys
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE))

from encoding import EncodeError, encode_key


class ScrollKeyEncodingTests(unittest.TestCase):
    """PgDn and Ctrl-Home byte contract."""

    def test_pagedown_bytes(self):
        self.assertEqual(
            encode_key("borland", "pagedown"), b"\x1b[6~")
        self.assertEqual(
            encode_key("emacs", "pagedown"), b"\x1b[6~")

    def test_ctrl_home_bytes(self):
        self.assertEqual(
            encode_key("borland", "ctrl_home"),
            b"\x1b[1;5H")
        self.assertEqual(
            encode_key("emacs", "ctrl_home"), b"\x1b[1;5H")

    def test_other_ctrl_chords_still_refused(self):
        with self.assertRaises(EncodeError):
            encode_key("borland", "ctrl_x")


if __name__ == "__main__":
    unittest.main()
