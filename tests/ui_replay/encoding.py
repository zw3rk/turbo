# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Semantic action encoding (lane A, A05).

Maps validated trace actions to terminal bytes for the selected keyboard
profile. Every entry cites its source: existing driver literals,
docs/TERMINAL_PROTOCOLS.md, the input parser, or the accepted cce
baseline sends. Baseline Emacs Ctrl-A/E/K resolve here; other chords
stay deferred (prepared-only adoption is I12's). Coordinates are
0-based screen cells; the wire carries 1-based SGR coordinates.
"""
import re

PROFILES = ("borland", "emacs")

# Sources: F1/F2/enter/esc/alt_x/run from the PTY drivers
# (tests/regression/test_sample_window_controls.py, tests/regression/test_sample_terminal_resize.py,
# test_sample_run.py RUN constant); F10 opens the file dialog in the
# resize driver. Esc uses the Kitty form; a bare ESC is an Alt prefix.
KEYS = {
    "f1": b"\x1bOP",
    "f2": b"\x1bOQ",
    "f10": b"\x1b[21~",
    "enter": b"\r",
    "esc": b"\x1b[27u",
    "alt_x": b"\x1bx",
    "run": b"\x1b[20;5~",
}

# Sources: accepted cce baseline sends in
# tests/borland/regression/test_emacs_keys.c (read-only): routing_
# sends "\001" (Ctrl-A) and "\005" (Ctrl-E); kill_yank_undo_ sends
# "\013" (Ctrl-K). Emacs profile only.
EMACS_CTRL = {
    "ctrl_a": b"\x01",
    "ctrl_e": b"\x05",
    "ctrl_k": b"\x0b",
}

# Sources: U2 scroll phase (A09). pagedown is
# CSI 6 ~ (input parser csi_tilde 6 maps to
# PAGE_DOWN); ctrl_home is CSI 1;5H
# (csi_letter H with the ;5 modifier decode
# maps to HOME with ctrl, routed to
# document-home). Profile-independent like
# the function keys; ctrl_home is the single
# carved-out navigation chord — every other
# prepared ctrl_* chord stays refused
# pending I12 shortcut adoption.
NAV_KEYS = {
    "pagedown": b"\x1b[6~",
    "ctrl_home": b"\x1b[1;5H",
}


class EncodeError(Exception):
    """An action cannot be encoded for the selected profile."""


def _check_profile(profile):
    if not isinstance(profile, str) or profile not in PROFILES:
        raise EncodeError("unknown keyboard profile: %r" % (profile,))


def _check_bytes(data, what):
    if not isinstance(data, bytes):
        raise EncodeError("%s needs bytes" % what)
    return data


def _check_cell(value, what):
    if type(value) is not int or value < 0:
        raise EncodeError("%s must be a non-negative int cell" % what)
    return value


def encode_key(profile, name):
    """Encode a named key. Function keys are profile-independent."""
    _check_profile(profile)
    if isinstance(name, str) and profile == "emacs" \
            and name in EMACS_CTRL:
        return EMACS_CTRL[name]
    if isinstance(name, str) and name in NAV_KEYS:
        return NAV_KEYS[name]
    if isinstance(name, str) and name.startswith("ctrl_"):
        raise EncodeError("ctrl chords pending I12 shortcut adoption: %r"
                          % (name,))
    if not isinstance(name, str) or name not in KEYS:
        raise EncodeError("unknown key %r (known: %s)"
                          % (name, ", ".join(sorted(KEYS))))
    return KEYS[name]


def encode_text(profile, data):
    """Literal text bytes pass through unchanged (NUL included)."""
    _check_profile(profile)
    return _check_bytes(data, "text")


def encode_paste(profile, data):
    """Bracketed paste: CSI 200 ~ payload CSI 201 ~ (as in the apps
    driver malformed-paste cases and the input parser)."""
    _check_profile(profile)
    _check_bytes(data, "paste")
    return b"\x1b[200~" + data + b"\x1b[201~"


def encode_mouse_press(col, row):
    """SGR press, code 0 + M (window-controls driver form)."""
    _check_cell(col, "press col")
    _check_cell(row, "press row")
    return b"\x1b[<%d;%d;%dM" % (0, col + 1, row + 1)


def encode_mouse_move(col, row):
    """SGR drag/motion, code 32 + M (window-controls drag form)."""
    _check_cell(col, "move col")
    _check_cell(row, "move row")
    return b"\x1b[<%d;%d;%dM" % (32, col + 1, row + 1)


def encode_mouse_release(col, row):
    """SGR release, code 0 + m (window-controls release form)."""
    _check_cell(col, "release col")
    _check_cell(row, "release row")
    return b"\x1b[<%d;%d;%dm" % (0, col + 1, row + 1)


def encode_wheel(col, row, direction):
    """SGR wheel: 64 up, 65 down (TERMINAL_PROTOCOLS.md range + xterm
    sign convention; the sign mapping is marked for review)."""
    _check_cell(col, "wheel col")
    _check_cell(row, "wheel row")
    if direction == "up":
        code = 64
    elif direction == "down":
        code = 65
    else:
        raise EncodeError("wheel direction must be up or down")
    return b"\x1b[<%d;%d;%dM" % (code, col + 1, row + 1)


def _mouse_coords(action, op):
    if "target" in action:
        raise EncodeError("%s carries an unresolved target: resolve it "
                          "against the current screen first" % op)
    try:
        col = action["x"]
        row = action["y"]
    except KeyError as missing:
        raise EncodeError("%s needs x/y coordinates" % op)
    return _check_cell(col, "%s col" % op), _check_cell(row, "%s row" % op)


def encode_action(profile, action):
    """Encode one validated action to bytes. Resize/expect are not byte
    actions: resize returns None (the driver resizes the PTY) and expect
    raises (it is a readiness predicate, not input)."""
    _check_profile(profile)
    if not isinstance(action, dict):
        raise EncodeError("action must be an object")
    op = action.get("op")
    if op == "key":
        named = "name" in action
        raw = "bytes" in action
        if named and raw:
            raise EncodeError("key takes a name or raw bytes, not both")
        if named:
            return encode_key(profile, action["name"])
        if raw:
            return _check_bytes(action["bytes"], "key bytes")
        raise EncodeError("key needs a name or raw bytes")
    if op == "text":
        if "bytes" not in action:
            raise EncodeError("text needs bytes")
        return encode_text(profile, action["bytes"])
    if op == "paste":
        if "bytes" not in action:
            raise EncodeError("paste needs bytes")
        return encode_paste(profile, action["bytes"])
    if op == "mouse_press":
        col, row = _mouse_coords(action, op)
        return encode_mouse_press(col, row)
    if op == "mouse_move":
        col, row = _mouse_coords(action, op)
        return encode_mouse_move(col, row)
    if op == "mouse_release":
        col, row = _mouse_coords(action, op)
        return encode_mouse_release(col, row)
    if op == "wheel":
        col, row = _mouse_coords(action, op)
        delta = action.get("delta")
        if not isinstance(delta, int) or isinstance(delta, bool) \
                or delta == 0:
            raise EncodeError("wheel needs a non-zero int delta")
        return encode_wheel(col, row, "up" if delta > 0 else "down")
    if op == "resize":
        return None
    if op == "expect":
        raise EncodeError("expect is a readiness predicate, not bytes")
    raise EncodeError("unknown action op: %r" % (op,))
