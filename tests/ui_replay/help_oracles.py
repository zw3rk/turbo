# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Pure Help paint oracles (lane A, A09 U2).

`help_geometry`, `help_paint_complete` and
`cup_positions_in_bounds` per root REVIEW
reconciliation 3395d311 and the frozen
test_help_oracles.py contract: exact dialog
rect math, full exact classic-Help paint
recognition with vscroll thumb tolerance,
and strict raw CUP parse-and-bound auditing.
Stdlib only; no Screen, session, or app
imports. Observed screen problems return
False, never raise; caller parameter
problems raise TypeError (types) or
ValueError (ranges).
"""
_TITLE = "Help: Esc/F1 closes"
# borland_editor classic Help only (borland
# keymap, non-turbo editor). Turbo/keymap
# variants need separately derived facts: do
# not extend this table, add a new oracle.
_BODY = [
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
_POSITION = "[1:1]"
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
_UINT64_MAX = 2 ** 64 - 1
_MAX_CUP_DIGITS = 20


def _check_int(value, name):
    if type(value) is not int:
        raise TypeError(
            "%s must be int, got %r" % (name, value))
    return value


def _check_dialog_size(cols, rows):
    _check_int(cols, "cols")
    _check_int(rows, "rows")
    if cols < 72 or rows < 21:
        raise ValueError(
            "help dialog needs cols >= 72 and rows >= 21,"
            " got %r x %r" % (cols, rows))


def help_geometry(cols, rows):
    """Center the 72x18 modal in desktop (0,1,cols,rows-3).

    Returns (x, y, 72, 18) via truncating
    division. TypeError for non-int sizes
    (bool rejected); ValueError unless the
    dialog fits fully.
    """
    _check_dialog_size(cols, rows)
    return ((cols - 72) // 2, 1 + (rows - 3 - 18) // 2,
            72, 18)


def help_paint_complete(lines, cols, rows, window_number):
    """True only for a full exact classic-Help paint.

    Checks the dialog rect from help_geometry:
    double-border chrome, title, exact [N]
    number, bracketed close/zoom, all 16
    padded body rows, the 63-block thumb
    bottom row, the unbroken left border, and
    vscroll arrows with track/thumb middles
    (thumb placement tolerant). Malformed
    observed screens return False; bad caller
    parameters raise.
    """
    _check_dialog_size(cols, rows)
    _check_int(window_number, "window_number")
    if not 1 <= window_number <= _UINT64_MAX:
        raise ValueError(
            "window_number must be 1..2**64-1")
    if not isinstance(lines, (list, tuple)) \
            or len(lines) != rows:
        return False
    x, y, _, _ = help_geometry(cols, rows)
    label = "[%d]" % (window_number,)
    fill = 72 - 1 - 3 - len(_TITLE) - len(label) - 3 - 1
    top = _TL + _CLOSE + _TITLE + _H * fill + label \
        + _ZOOM + _TR
    bottom = _BL + _LEFT + _THUMB * 63 + _RIGHT \
        + _POSITION + _RSZ
    for offset in range(18):
        row = lines[y + offset]
        if not isinstance(row, str) \
                or len(row) < x + 72:
            return False
        cell = row[x:x + 72]
        if offset == 0:
            if cell != top:
                return False
        elif offset == 17:
            if cell != bottom:
                return False
        else:
            index = offset - 1
            if cell[0] != _V:
                return False
            if cell[1:71] != _BODY[index].ljust(70):
                return False
            edge = cell[71]
            if index == 0:
                if edge != _UP:
                    return False
            elif index == 15:
                if edge != _DOWN:
                    return False
            elif edge != _THUMB and edge != _TRACK:
                return False
    return True


def cup_positions_in_bounds(data, cols, rows):
    """Parse raw CSI CUP and audit 1-based bounds.

    Returns (positions, ok): positions lists
    every parsed (row, col) in order, including
    out-of-bounds entries; ok holds only for a
    nonempty list with every entry inside
    1..rows/1..cols and no refused field. Only
    H-final shapes with at most two numeric
    parameters count; anything else is
    ignored. A numeric field longer than 20
    digits is refused (ok False, priors kept)
    without conversion; a literal 0 audits as
    out-of-bounds.
    """
    if type(data) is not bytes:
        raise TypeError("data must be bytes")
    _check_int(cols, "cols")
    _check_int(rows, "rows")
    if cols < 1 or rows < 1:
        raise ValueError(
            "cup bounds need cols >= 1 and rows >= 1")
    positions = []
    refused = False
    i, n = 0, len(data)
    while i + 2 < n:
        if data[i] != 0x1B or data[i + 1] != 0x5B:
            i += 1
            continue
        j = i + 2
        while j < n and (0x30 <= data[j] <= 0x39
                         or data[j] == 0x3B):
            j += 1
        if j >= n or data[j] != 0x48:
            i += 1
            continue
        parts = data[i + 2:j].split(b";")
        i = j + 1
        if len(parts) > 2:
            continue
        fields = []
        for part in parts:
            if len(part) > _MAX_CUP_DIGITS:
                refused = True
                fields = None
                break
            fields.append(1 if not part else int(part))
        if fields is None:
            continue
        col = fields[1] if len(fields) > 1 else 1
        positions.append((fields[0], col))
    ok = not refused and len(positions) > 0 and all(
        1 <= row <= rows and 1 <= col <= cols
        for row, col in positions)
    return (positions, ok)
