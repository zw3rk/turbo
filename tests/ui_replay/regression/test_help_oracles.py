#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Help paint pure-oracle guards (lane A, A09 U2).

RED-first contract for the first U2 unit only:
`help_geometry`, `help_paint_complete` and
`cup_positions_in_bounds` per root REVIEW
reconciliation 3395d311. No witness, encoder,
constructor, Screen, session, app, or old-test
changes here; the helper module does not exist
yet, so every test fails at import until root
pins the tests and observes RED.

Seam (root veto point): a NEW module
`help_oracles` beside this file. Pure stdlib,
no Screen/session imports. The alternative is
hanging the three functions off the existing
replay module; that edit is a one-line import
change here.

`help_geometry(cols, rows)` returns the exact
dialog rect `(x, y, 72, 18)`: the 72x18
read-only modal centered in desktop
`(0, 1, cols, rows-3)` via truncating
division. Raises ValueError unless the dialog
fits fully (cols >= 72 and rows >= 21) and
TypeError for non-int sizes (bool rejected).
The three closed-flow sizes are pinned; the
closed fixture scope is the live leaf's, not
a whitelist inside the math.

`help_paint_complete(lines, cols, rows,
window_number)` is True only for a full exact
paint: double-border chrome, title, `[N]`
number, bracketed close/zoom controls, all
16 padded body rows, the full
63-block thumb bottom row, the unbroken left
border, and vscroll arrows with track/thumb
middles (thumb placement tolerant). Observed
screen problems return False, never raise:
row count must equal rows, every dialog row
must be text reaching x+72. Caller parameter
problems raise: TypeError for non-int
cols/rows/window_number (bool rejected),
ValueError for unfitting cols/rows or a
window_number outside 1..2**64-1 (the C
window id is uint64).

`cup_positions_in_bounds(data, cols, rows)`
parses raw bytes for CSI CUP (`H` final only)
with ECMA empty-parameter defaults and
returns `(positions, ok)`: positions lists
every parsed 1-based `(row, col)` in order
(including out-of-bounds ones); ok holds only
for a nonempty list with both coordinates of
every entry inside 1..rows/1..cols. Strict
shapes only: at most two numeric parameters,
no private/intermediate/extra bytes; anything
else is ignored, never fatal. A numeric field
longer than 20 digits is refused output: ok
is False, prior parsed positions are
retained, the field is neither converted nor
fatal. A literal 0 audits as out-of-bounds
(only empty parameters default to 1): the
oracle audits producer coordinates and does
not claim full ECMA VT semantics. Non-bytes
data raises TypeError; non-int dims raise
TypeError; dims below 1 raise ValueError.

All screens are hand-authored literals: the
16 body rows, chrome cells, thumb runs, and
origins below were derived from the sample
Help builder, the stock command table, the
frame layout/draw order, and the glyph tables
— not from implementation output. Fixture
self-checks pin the literals themselves.
The fixed BODY table is the borland_editor
classic-Help text only (borland keymap,
non-turbo editor); Turbo/keymap witnesses
need their own separately derived facts.
"""
import sys
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE))

from help_oracles import (cup_positions_in_bounds, help_geometry,
                          help_paint_complete)

TITLE = "Help: Esc/F1 closes"
# borland_editor classic Help only; Turbo/keymap variants differ.
BODY = [
    "F1  Help",
    "F2  Save",
    "F3  Open file",
    "Alt-F3  Close",
    "F5  Zoom",
    "F6  Next window",
    "Shift-F6  Previous window",
    "F10  Menu",
    "Alt-X  Quit",
    "Menu: Reopen file",
    "Ctrl-F  Find",
    "Ctrl-R  Replace",
    "Ctrl-Z  Undo",
    "Ctrl-Y  Redo",
    "",
    "F4 Go to Cursor / F7 Trace Into / F8 Step Over:",
]
HINT = "Use arrows/PgUp/PgDn to scroll this Help."
# Double-border corners/edges, controls, scroll parts.
_TL = "╔"
_TR = "╗"
_BL = "╚"
_RSZ = "┘"
_H = "═"
_V = "║"
_CLOSE = "[●]"
_ZOOM = "[↑]"
_THUMB = "█"
_TRACK = "░"
_LEFT = "◀"
_RIGHT = "▶"
_UP = "▲"
_DOWN = "▼"
_POSITION = "[1:1]"
# Closed-flow sizes: (cols, rows, x, y, number).
SIZES = [
    (299, 81, 113, 31, 8),
    (281, 82, 104, 31, 11),
    (305, 85, 116, 33, 14),
]


def _top_row(number):
    label = "[%d]" % (number,)
    fill = 72 - 1 - 3 - len(TITLE) - len(label) - 3 - 1
    return _TL + _CLOSE + TITLE + _H * fill + label + _ZOOM + _TR


def _client_row(text, edge):
    return _V + text.ljust(70) + edge


def _bottom_row():
    return _BL + _LEFT + _THUMB * 63 + _RIGHT + _POSITION + _RSZ


def _dialog(number, thumbs):
    rows = [_top_row(number)]
    for index, text in enumerate(BODY):
        if index == 0:
            edge = _UP
        elif index == 15:
            edge = _DOWN
        elif index in thumbs:
            edge = _THUMB
        else:
            edge = _TRACK
        rows.append(_client_row(text, edge))
    rows.append(_bottom_row())
    return rows


def _screen(cols, rows, x, y, dialog):
    lines = [""] * rows
    pad = " " * x
    for offset, row in enumerate(dialog):
        lines[y + offset] = pad + row
    return lines


class HelpOracleFixtures(unittest.TestCase):
    """Self-checks on the hand-authored literals."""

    def test_dialog_rows_are_72_cells(self):
        for number in (8, 11, 14):
            dialog = _dialog(number, {1, 2})
            self.assertEqual(len(dialog), 18, number)
            for row in dialog:
                self.assertEqual(len(row), 72, (number, row))

    def test_chrome_cells_exact(self):
        top = _top_row(8)
        self.assertEqual(top[0], _TL)
        self.assertEqual(top[1:4], _CLOSE)
        self.assertEqual(top[4:23], TITLE)
        self.assertEqual(top[23:65], _H * 42)
        self.assertEqual(top[65:68], "[8]")
        self.assertEqual(top[68:71], _ZOOM)
        self.assertEqual(top[71], _TR)
        wide = _top_row(11)
        self.assertEqual(wide[23:64], _H * 41)
        self.assertEqual(wide[64:68], "[11]")
        self.assertEqual(wide[68:71], _ZOOM)
        self.assertEqual(wide[71], _TR)
        bottom = _bottom_row()
        self.assertEqual(bottom[0], _BL)
        self.assertEqual(bottom[1], _LEFT)
        self.assertEqual(bottom[2:65], _THUMB * 63)
        self.assertEqual(bottom[65], _RIGHT)
        self.assertEqual(bottom[66:71], _POSITION)
        self.assertEqual(bottom[71], _RSZ)

    def test_body_rows_padded_exact(self):
        self.assertEqual(len(TITLE), 19)
        self.assertEqual(len(BODY), 16)
        for text in BODY:
            self.assertLessEqual(len(text), 70, text)
        dialog = _dialog(8, {1, 2})
        first = dialog[1]
        self.assertEqual(first[0], _V)
        self.assertEqual(first[1:9], "F1  Help")
        self.assertEqual(first[9:71], " " * 62)
        self.assertEqual(first[71], _UP)
        self.assertEqual(dialog[15][1:71], " " * 70)
        last = dialog[16]
        self.assertEqual(last[1:48], BODY[15])
        self.assertEqual(last[48:71], " " * 23)
        self.assertEqual(last[71], _DOWN)
        self.assertEqual(dialog[2][71], _THUMB)
        self.assertEqual(dialog[3][71], _THUMB)
        self.assertEqual(dialog[4][71], _TRACK)


class HelpGeometryTests(unittest.TestCase):
    """Dialog-rect contract at the closed sizes."""

    def test_origins_at_closed_sizes(self):
        self.assertEqual(help_geometry(299, 81), (113, 31, 72, 18))
        self.assertEqual(help_geometry(281, 82), (104, 31, 72, 18))
        self.assertEqual(help_geometry(305, 85), (116, 33, 72, 18))

    def test_refuses_unfitting_sizes(self):
        for cols, rows in [(71, 81), (299, 20), (60, 20),
                           (72, 20), (0, 0)]:
            with self.assertRaises(ValueError, msg=(cols, rows)):
                help_geometry(cols, rows)

    def test_refuses_non_int_sizes(self):
        for cols, rows in [("299", 81), (299.0, 81),
                           (299, None), (True, 81)]:
            with self.assertRaises(TypeError, msg=(cols, rows)):
                help_geometry(cols, rows)

    def test_minimal_exact_fit(self):
        self.assertEqual(help_geometry(72, 21), (0, 1, 72, 18))


class HelpPaintCompleteTests(unittest.TestCase):
    """Exact-paint positives and negatives."""

    def test_complete_at_all_three_origins(self):
        for cols, rows, x, y, number in SIZES:
            lines = _screen(cols, rows, x, y,
                            _dialog(number, {1, 2}))
            self.assertTrue(
                help_paint_complete(lines, cols, rows, number),
                (cols, rows))

    def test_accepts_shifted_thumb(self):
        lines = _screen(299, 81, 113, 31,
                        _dialog(8, {9, 10, 11}))
        self.assertTrue(help_paint_complete(lines, 299, 81, 8))

    def test_accepts_tuple_screen(self):
        lines = _screen(299, 81, 113, 31,
                        _dialog(8, {1, 2}))
        self.assertTrue(
            help_paint_complete(tuple(lines), 299, 81, 8))

    def test_rejects_stale_origin(self):
        lines = _screen(281, 82, 113, 31,
                        _dialog(11, {1, 2}))
        self.assertFalse(
            help_paint_complete(lines, 281, 82, 11))

    def test_rejects_clamped_width(self):
        lines = _screen(299, 81, 113, 31,
                        _dialog(8, {1, 2}))
        clamped = [line[:150] for line in lines]
        self.assertFalse(
            help_paint_complete(clamped, 299, 81, 8))

    def test_rejects_blanked_bottom(self):
        dialog = _dialog(8, {1, 2})
        dialog[17] = " " * 72
        lines = _screen(299, 81, 113, 31, dialog)
        self.assertFalse(
            help_paint_complete(lines, 299, 81, 8))

    def test_rejects_track_cell_in_thumb_run(self):
        dialog = _dialog(8, {1, 2})
        bottom = dialog[17]
        dialog[17] = bottom[:2] + _TRACK + bottom[3:]
        self.assertEqual(len(dialog[17]), 72)
        lines = _screen(299, 81, 113, 31, dialog)
        self.assertFalse(
            help_paint_complete(lines, 299, 81, 8))

    def test_rejects_moved_position_caption(self):
        dialog = _dialog(8, {1, 2})
        bottom = dialog[17]
        dialog[17] = bottom[:66] + "[2:1]" + bottom[71:]
        self.assertEqual(len(dialog[17]), 72)
        lines = _screen(299, 81, 113, 31, dialog)
        self.assertFalse(
            help_paint_complete(lines, 299, 81, 8))

    def test_rejects_blanked_body_row(self):
        dialog = _dialog(8, {1, 2})
        dialog[5] = _client_row("", _TRACK)
        lines = _screen(299, 81, 113, 31, dialog)
        self.assertFalse(
            help_paint_complete(lines, 299, 81, 8))

    def test_rejects_broken_left_border(self):
        dialog = _dialog(8, {1, 2})
        dialog[6] = " " + dialog[6][1:]
        lines = _screen(299, 81, 113, 31, dialog)
        self.assertFalse(
            help_paint_complete(lines, 299, 81, 8))

    def test_rejects_broken_close(self):
        dialog = _dialog(8, {1, 2})
        dialog[0] = dialog[0][:1] + "[x]" + dialog[0][4:]
        lines = _screen(299, 81, 113, 31, dialog)
        self.assertFalse(
            help_paint_complete(lines, 299, 81, 8))

    def test_rejects_broken_zoom(self):
        dialog = _dialog(8, {1, 2})
        dialog[0] = dialog[0][:68] + "[^]" + dialog[0][71:]
        lines = _screen(299, 81, 113, 31, dialog)
        self.assertFalse(
            help_paint_complete(lines, 299, 81, 8))

    def test_rejects_wrong_number(self):
        lines = _screen(299, 81, 113, 31,
                        _dialog(8, {1, 2}))
        self.assertFalse(
            help_paint_complete(lines, 299, 81, 11))
        moved = _screen(281, 82, 104, 31,
                        _dialog(11, {1, 2}))
        self.assertFalse(
            help_paint_complete(moved, 281, 82, 8))

    def test_rejects_altered_body_text(self):
        dialog = _dialog(8, {1, 2})
        dialog[1] = _client_row("F1  Help!", _UP)
        lines = _screen(299, 81, 113, 31, dialog)
        self.assertFalse(
            help_paint_complete(lines, 299, 81, 8))

    def test_rejects_smuggled_hint(self):
        dialog = _dialog(8, {1, 2})
        dialog[16] = _client_row(HINT, _DOWN)
        lines = _screen(299, 81, 113, 31, dialog)
        self.assertFalse(
            help_paint_complete(lines, 299, 81, 8))

    def test_rejects_broken_arrows(self):
        dialog = _dialog(8, {1, 2})
        dialog[1] = _client_row(BODY[0], _TRACK)
        lines = _screen(299, 81, 113, 31, dialog)
        self.assertFalse(
            help_paint_complete(lines, 299, 81, 8))
        dialog = _dialog(8, {1, 2})
        dialog[16] = _client_row(BODY[15], _TRACK)
        lines = _screen(299, 81, 113, 31, dialog)
        self.assertFalse(
            help_paint_complete(lines, 299, 81, 8))

    def test_rejects_non_track_middle(self):
        dialog = _dialog(8, {1, 2})
        dialog[7] = _client_row(BODY[6], "X")
        lines = _screen(299, 81, 113, 31, dialog)
        self.assertFalse(
            help_paint_complete(lines, 299, 81, 8))

    def test_rejects_wrong_row_count(self):
        lines = _screen(299, 81, 113, 31,
                        _dialog(8, {1, 2}))
        self.assertFalse(
            help_paint_complete(lines[:80], 299, 81, 8))
        self.assertFalse(
            help_paint_complete([], 299, 81, 8))

    def test_rejects_short_dialog_row(self):
        lines = _screen(299, 81, 113, 31,
                        _dialog(8, {1, 2}))
        lines[48] = lines[48][:120]
        self.assertFalse(
            help_paint_complete(lines, 299, 81, 8))

    def test_rejects_non_text_row(self):
        lines = _screen(299, 81, 113, 31,
                        _dialog(8, {1, 2}))
        lines[40] = None
        self.assertFalse(
            help_paint_complete(lines, 299, 81, 8))

    def test_refuses_bad_paint_params(self):
        lines = _screen(299, 81, 113, 31,
                        _dialog(8, {1, 2}))
        with self.assertRaises(TypeError):
            help_paint_complete(lines, "299", 81, 8)
        with self.assertRaises(TypeError):
            help_paint_complete(lines, 299, 81, "8")
        with self.assertRaises(TypeError):
            help_paint_complete(lines, 299, 81, 8.0)

    def test_refuses_unfitting_paint_geometry(self):
        lines = _screen(299, 81, 113, 31,
                        _dialog(8, {1, 2}))
        with self.assertRaises(ValueError):
            help_paint_complete(lines, 60, 20, 8)

    def test_accepts_uint64_max_window_number(self):
        number = 2 ** 64 - 1
        dialog = _dialog(number, {1, 2})
        for row in dialog:
            self.assertEqual(len(row), 72, row)
        label = "[%d]" % (number,)
        self.assertEqual(len(label), 22)
        top = dialog[0]
        self.assertEqual(top[23:46], _H * 23)
        self.assertEqual(top[46:68], label)
        self.assertEqual(top[68:71], _ZOOM)
        self.assertEqual(top[71], _TR)
        lines = _screen(299, 81, 113, 31, dialog)
        self.assertTrue(
            help_paint_complete(lines, 299, 81, number))

    def test_refuses_invalid_window_numbers(self):
        lines = _screen(299, 81, 113, 31,
                        _dialog(8, {1, 2}))
        for number in (0, -1, 2 ** 64):
            with self.assertRaises(ValueError, msg=number):
                help_paint_complete(lines, 299, 81, number)
        with self.assertRaises(TypeError):
            help_paint_complete(lines, 299, 81, True)


class CupPositionsTests(unittest.TestCase):
    """Raw CUP parse-and-bound contract."""

    def test_single_cup(self):
        positions, ok = cup_positions_in_bounds(
            b"\x1b[31;113H", 299, 81)
        self.assertEqual(positions, [(31, 113)])
        self.assertTrue(ok)

    def test_multiple_cup_with_text(self):
        positions, ok = cup_positions_in_bounds(
            b"ab\x1b[1;1Hcd\x1b[81;299H", 299, 81)
        self.assertEqual(positions, [(1, 1), (81, 299)])
        self.assertTrue(ok)

    def test_cup_defaults(self):
        positions, ok = cup_positions_in_bounds(
            b"\x1b[H\x1b[5H\x1b[;7H\x1b[;H", 299, 81)
        self.assertEqual(
            positions, [(1, 1), (5, 1), (1, 7), (1, 1)])
        self.assertTrue(ok)

    def test_ignores_other_sequences(self):
        data = (b"\x1b[1m\x1b[2J\x1b[6~\x1b[?25h"
                b"\x1b[1;1f\x1b[10;20H")
        positions, ok = cup_positions_in_bounds(data, 299, 81)
        self.assertEqual(positions, [(10, 20)])
        self.assertTrue(ok)

    def test_empty_positions_fail(self):
        positions, ok = cup_positions_in_bounds(
            b"no escapes here", 299, 81)
        self.assertEqual(positions, [])
        self.assertFalse(ok)
        positions, ok = cup_positions_in_bounds(b"", 299, 81)
        self.assertEqual(positions, [])
        self.assertFalse(ok)

    def test_out_of_bounds_fail(self):
        positions, ok = cup_positions_in_bounds(
            b"\x1b[82;10H", 299, 81)
        self.assertEqual(positions, [(82, 10)])
        self.assertFalse(ok)
        positions, ok = cup_positions_in_bounds(
            b"\x1b[10;300H", 299, 81)
        self.assertEqual(positions, [(10, 300)])
        self.assertFalse(ok)
        positions, ok = cup_positions_in_bounds(
            b"\x1b[0;5H", 299, 81)
        self.assertEqual(positions, [(0, 5)])
        self.assertFalse(ok)

    def test_mixed_bounds_fail_but_list_all(self):
        positions, ok = cup_positions_in_bounds(
            b"\x1b[1;1H\x1b[99;99H", 299, 81)
        self.assertEqual(positions, [(1, 1), (99, 99)])
        self.assertFalse(ok)

    def test_malformed_cup_ignored(self):
        positions, ok = cup_positions_in_bounds(
            b"\x1b[1;2;3H\x1b[?1;1H\x1b[12H", 299, 81)
        self.assertEqual(positions, [(12, 1)])
        self.assertTrue(ok)

    def test_refuses_bad_cup_params(self):
        with self.assertRaises(TypeError):
            cup_positions_in_bounds("not bytes", 299, 81)
        with self.assertRaises(TypeError):
            cup_positions_in_bounds(b"\x1b[H", "299", 81)
        with self.assertRaises(ValueError):
            cup_positions_in_bounds(b"\x1b[H", 0, 81)
        with self.assertRaises(ValueError):
            cup_positions_in_bounds(b"\x1b[H", 299, 0)

    def test_converts_long_in_shape_fields(self):
        positions, ok = cup_positions_in_bounds(
            b"\x1b[1234567890;1H", 299, 81)
        self.assertEqual(positions, [(1234567890, 1)])
        self.assertFalse(ok)
        positions, ok = cup_positions_in_bounds(
            b"\x1b[99999999999999999999;1H", 299, 81)
        self.assertEqual(positions, [(99999999999999999999, 1)])
        self.assertFalse(ok)

    def test_refuses_overlong_numeric_field(self):
        positions, ok = cup_positions_in_bounds(
            b"\x1b[5;5H\x1b[12345678901234567890123;1H",
            299, 81)
        self.assertEqual(positions, [(5, 5)])
        self.assertFalse(ok)
        positions, ok = cup_positions_in_bounds(
            b"\x1b[1;123456789012345678901H", 299, 81)
        self.assertEqual(positions, [])
        self.assertFalse(ok)
        positions, ok = cup_positions_in_bounds(
            b"\x1b[" + b"9" * 100 + b"H", 299, 81)
        self.assertEqual(positions, [])
        self.assertFalse(ok)


if __name__ == "__main__":
    unittest.main()
