#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Semantic action encoding tests (lane A, A05).

Every byte sequence below cites its source: existing driver literals,
docs/TERMINAL_PROTOCOLS.md, or the input parser. Emacs Ctrl-chords are
deferred to I12 (pending shortcut adoption).
"""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from encoding import (
    EncodeError,
    encode_action,
    encode_key,
    encode_mouse_move,
    encode_mouse_press,
    encode_mouse_release,
    encode_paste,
    encode_text,
    encode_wheel,
)


class Encoding(unittest.TestCase):
    def test_borland_function_keys(self):
        self.assertEqual(encode_key("borland", "f1"), b"\x1bOP")
        self.assertEqual(encode_key("borland", "f2"), b"\x1bOQ")
        self.assertEqual(encode_key("borland", "f10"), b"\x1b[21~")
        self.assertEqual(encode_key("borland", "enter"), b"\r")
        self.assertEqual(encode_key("borland", "esc"), b"\x1b[27u")
        self.assertEqual(encode_key("borland", "alt_x"), b"\x1bx")
        self.assertEqual(encode_key("borland", "run"), b"\x1b[20;5~")

    def test_emacs_function_keys_identical(self):
        for name in ("f1", "f2", "f10", "enter", "esc", "alt_x", "run"):
            with self.subTest(name=name):
                self.assertEqual(encode_key("emacs", name),
                                 encode_key("borland", name))

    def test_unknown_key_rejected(self):
        with self.assertRaises(EncodeError) as ctx:
            encode_key("borland", "f99")
        self.assertIn("f99", str(ctx.exception))
        self.assertIn("f1", str(ctx.exception))

    def test_ctrl_a_baseline_emacs(self):
        self.assertEqual(encode_key("emacs", "ctrl_a"), b"\x01")

    def test_ctrl_e_k_baseline_emacs(self):
        self.assertEqual(encode_key("emacs", "ctrl_e"), b"\x05")
        self.assertEqual(encode_key("emacs", "ctrl_k"), b"\x0b")

    def test_unknown_profile_rejected(self):
        with self.assertRaises(EncodeError):
            encode_key("vi", "f1")

    def test_text_passthrough(self):
        self.assertEqual(encode_text("borland", b"Zalpha"), b"Zalpha")
        self.assertEqual(encode_text("emacs", b"a\x00b"), b"a\x00b")
        with self.assertRaises(EncodeError):
            encode_text("borland", "not-bytes")

    def test_paste_bracketed(self):
        self.assertEqual(encode_paste("borland", b"B"),
                         b"\x1b[200~B\x1b[201~")
        with self.assertRaises(EncodeError):
            encode_paste("borland", "not-bytes")

    def test_mouse_press_move_release(self):
        # 0-based screen cells; the wire carries 1-based SGR coordinates.
        self.assertEqual(encode_mouse_press(4, 7), b"\x1b[<0;5;8M")
        self.assertEqual(encode_mouse_move(4, 9), b"\x1b[<32;5;10M")
        self.assertEqual(encode_mouse_release(4, 7), b"\x1b[<0;5;8m")

    def test_mouse_wheel(self):
        self.assertEqual(encode_wheel(4, 7, "up"), b"\x1b[<64;5;8M")
        self.assertEqual(encode_wheel(4, 7, "down"), b"\x1b[<65;5;8M")
        with self.assertRaises(EncodeError):
            encode_wheel(4, 7, "sideways")

    def test_mouse_coords_validated(self):
        for bad in (encode_mouse_press, encode_mouse_move,
                    encode_mouse_release):
            with self.subTest(code=bad.__name__):
                with self.assertRaises(EncodeError):
                    bad(-1, 7)
                with self.assertRaises(EncodeError):
                    bad(4, "7")

    def test_encode_action_named_key(self):
        self.assertEqual(
            encode_action("borland", {"op": "key", "name": "f1"}), b"\x1bOP")

    def test_encode_action_raw_key_passthrough(self):
        self.assertEqual(
            encode_action("borland", {"op": "key", "bytes": b"Z"}), b"Z")

    def test_encode_action_ambiguous_key_rejected(self):
        with self.assertRaises(EncodeError):
            encode_action("borland", {"op": "key", "name": "f1",
                                      "bytes": b"Z"})

    def test_encode_action_text_paste_resize(self):
        self.assertEqual(
            encode_action("borland", {"op": "text", "bytes": b"hi"}), b"hi")
        self.assertEqual(
            encode_action("borland", {"op": "paste", "bytes": b"xy"}),
            b"\x1b[200~xy\x1b[201~")
        self.assertIsNone(
            encode_action("borland", {"op": "resize", "cols": 80, "rows": 25}))

    def test_encode_action_direct_mouse(self):
        self.assertEqual(
            encode_action("borland", {"op": "mouse_press", "x": 4, "y": 7}),
            b"\x1b[<0;5;8M")
        self.assertEqual(
            encode_action("borland", {"op": "mouse_move", "x": 4, "y": 9}),
            b"\x1b[<32;5;10M")
        self.assertEqual(
            encode_action("borland", {"op": "mouse_release", "x": 4, "y": 7}),
            b"\x1b[<0;5;8m")
        self.assertEqual(
            encode_action("borland", {"op": "wheel", "x": 4, "y": 7,
                                      "delta": -3}),
            b"\x1b[<65;5;8M")

    def test_encode_action_unknown_op_rejected(self):
        with self.assertRaises(EncodeError):
            encode_action("borland", {"op": "teleport"})

    def test_encode_action_unresolved_target_rejected(self):
        with self.assertRaises(EncodeError) as ctx:
            encode_action("borland", {"op": "mouse_press",
                                      "target": {"control": "close"}})
        self.assertIn("resolve", str(ctx.exception))

    def test_encode_action_expect_rejected(self):
        with self.assertRaises(EncodeError) as ctx:
            encode_action("borland", {"op": "expect", "name": "ready"})
        self.assertIn("readiness", str(ctx.exception))


if __name__ == "__main__":
    unittest.main()
