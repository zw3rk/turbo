# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Narrow Help witness (lane A, A09 U2).

`witness_help` proves one fresh Help open
against a Replay-compatible driver: fresh
absence, a live child, exact full paint,
close with disappearance while live,
nonempty in-bounds close-response CUPs,
and live-after — then makes ONE app-facts
assignment. Semantic proof refusals raise
ReadinessError; transport faults from the
driver's write/pump/session propagate as
the ORIGINAL SessionError object, never
wrapped; caller parameter problems raise
TypeError (types) or ValueError (ranges)
before any write. All failures preserve
old or unavailable facts.

Retry: at most 3 opens per call, each
paint attempt waits at most
min(1.0, remaining/2) from its F1 write,
all phases share one deadline, exhaustion
forbids retry. Window numbers are derived,
never assumed: the first complete paint at
the pinned rect IDs the window (reconciled
2026-10-23 against the live lane capture —
single-view launch borland_editor opens
Help as window 6, +3 per subsequent open,
while the frozen synthetic contract paints
8/11/14; no fixed base fits both). The
verdict reports the parsed id; scroll and
restore pin that id. Verdict opens counts
this call only. Disappearance means no
Help modal (exact 72-cell top row, wherever
it paints) remains while the child is
live; nearby substrings are ordinary text.
Scroll-transition or restore failure fails
the call terminally; a transition needs a
changed body, the exact scroll hint where
end-of-document lands it — the last
non-empty client row; the reconciled text
trails one blank line — and a moved
position. One page-down no longer
reaches the hint (the redesigned help text
is longer), so the transition pages
down — bounded, within the shared deadline
— until the hint lands where
end-of-document puts it. The shared
deadline guards every open, page and the
final adoption. Paint and CUP verdicts
reuse help_oracles; timing reads
time.monotonic only.
"""
import copy
import math
import time

from encoding import encode_key
from help_oracles import (cup_positions_in_bounds, help_geometry,
                          help_paint_complete)
from readiness import ReadinessError

# Pinned to help_oracles._TITLE, the single
# source of the classic-Help title literal.
_HELP_TITLE = "Help: Esc/F1 closes"
# Pinned to help_oracles._CLOSE: top-row
# dialog chrome. Bare title text without
# it is not a modal.
_HELP_CLOSE = "[●]"
# Pinned to help_oracles._TL/_TR: the
# top-border corners a real modal top row
# carries. Title plus close box without
# them is plain document text.
_HELP_TL = "╔"
_HELP_TR = "╗"
# Pinned to help_oracles._H/_ZOOM: the
# top-row fill and zoom suffix of the
# frozen top-row formula.
_HELP_FILL = "═"
_HELP_ZOOM = "[↑]"
# Pinned to the help_oracles window-ID
# bound: positive uint64 only.
_UINT64_MAX = 2 ** 64 - 1
# Pinned to the frozen
# test_help_oracles.HINT fixture: the
# line-21 scroll hint a valid scrolled
# view keeps. No production scrolled
# oracle exists to cite instead.
_SCROLL_HINT = "Use arrows/PgUp/PgDn to scroll this Help."
# Pinned to help_oracles._POSITION: the
# initial marker a scrolled view must
# have moved away from.
_INITIAL_POSITION = "[1:1]"
_MAX_OPENS = 3
_PAINT_SLICE = 1.0
# Bounded page-downs before the scroll
# transition is refused; the live help text
# needs about ten pages to its end, each
# answered in a fraction of a second
# (measured 2026-10-23), so pages wait on
# a shorter slice than the paint slice and
# the shared deadline bounds the phase.
_MAX_PAGES = 16
_PAGE_SLICE = 0.25

_F1 = encode_key("borland", "f1")
_ESC = encode_key("borland", "esc")
_PAGEDOWN = encode_key("borland", "pagedown")
_CTRL_HOME = encode_key("borland", "ctrl_home")


def _parse_top_id(cell):
    """Window ID of an exact 72-cell Help top row, else None.

    Follows the frozen help_oracles
    formula: corner, close box, title,
    fill run, positive uint64 “[N]”
    suffix, zoom box, corner. Fill
    cannot spoof the ID: only the exact
    suffix parses.
    """
    if not isinstance(cell, str) or len(cell) != 72:
        return None
    prefix = _HELP_TL + _HELP_CLOSE + _HELP_TITLE
    suffix = _HELP_ZOOM + _HELP_TR
    if not cell.startswith(prefix) \
            or not cell.endswith(suffix):
        return None
    middle = cell[len(prefix):len(cell) - len(suffix)]
    if not middle.endswith("]"):
        return None
    opening = middle.rfind("[")
    if opening < 0:
        return None
    digits = middle[opening + 1:-1]
    fill = middle[:opening]
    if not digits or any(
            char != _HELP_FILL for char in fill):
        return None
    try:
        number = int(digits)
    except ValueError:
        return None
    if digits != str(number) \
            or not 1 <= number <= _UINT64_MAX:
        return None
    return number


def _help_visible(lines):
    """True only for a real modal top row, anywhere.

    Whole-screen scan for an exact
    72-cell top row: an intact modal
    counts wherever it paints, while
    jumbled or filler text sharing its
    substrings is ordinary text.
    """
    try:
        rows = list(lines)
    except TypeError:
        return False
    for row in rows:
        if not isinstance(row, str) or len(row) < 72:
            continue
        for start in range(len(row) - 71):
            if _parse_top_id(row[start:start + 72]) \
                    is not None:
                return True
    return False


def _parsed_at(lines, x, y):
    """Window ID of the exact top row at the pinned rect, else None."""
    try:
        row = lines[y]
    except (IndexError, TypeError):
        return None
    if not isinstance(row, str) or len(row) < x + 72:
        return None
    return _parse_top_id(row[x:x + 72])


def _top_id_matches(lines, x, y, expected):
    """True only if the requested top row IDs the window."""
    try:
        row = lines[y]
    except (IndexError, TypeError):
        return False
    if not isinstance(row, str) \
            or len(row) < x + 72:
        return False
    return _parse_top_id(row[x:x + 72]) == expected


def _position_moved(lines, x, y):
    """True only for a non-initial position marker."""
    try:
        row = lines[y + 17]
    except (IndexError, TypeError):
        return False
    if not isinstance(row, str) \
            or len(row) < x + 72:
        return False
    cell = row[x:x + 72]
    return _INITIAL_POSITION not in cell \
        and "[" in cell and "]" in cell


def _body_cells(lines, x, y):
    cells = []
    for offset in range(1, 17):
        try:
            row = lines[y + offset]
        except (IndexError, TypeError):
            return None
        if not isinstance(row, str) \
                or len(row) < x + 72:
            return None
        cells.append(row[x:x + 72])
    return cells


def _stdout_end(records):
    end = 0
    for entry in records:
        if entry.get("kind") != "read":
            continue
        if entry.get("stream", "stdout") != "stdout":
            continue
        offset = entry.get("output_offset", 0)
        if offset > end:
            end = offset
    return end


def _stdout_bytes(records):
    out = bytearray()
    for entry in records:
        if entry.get("kind") != "read":
            continue
        if entry.get("stream", "stdout") != "stdout":
            continue
        out += bytes.fromhex(entry["bytes_hex"])
    return bytes(out)


def _refuse(message, t0, phase, **detail):
    evidence = {"phase": phase,
                "elapsed_s": time.monotonic() - t0}
    evidence.update(detail)
    return ReadinessError(message, evidence)


def _wait_gone(replay, deadline, t0, detail):
    while True:
        lines = replay.lines()
        now = time.monotonic()
        alive = replay.is_alive()
        if not _help_visible(lines) and alive \
                and now < deadline:
            return
        if not alive:
            raise _refuse(
                "child died while closing help",
                t0, "close", **detail)
        if now >= deadline:
            raise _refuse(
                "help never disappeared",
                t0, "close", **detail)
        replay.pump()


def _wait_scrolled(replay, x, y, expected,
                   base_body, slice_end, t0,
                   detail):
    """Wait one bounded slice for the scrolled predicate.

    True only for a changed body with the exact hint where
    end-of-document lands it — the last non-empty client row
    (the reconciled text trails one blank line, measured
    2026-10-23), a moved position and this window's top row,
    all inside slice_end. A live child that never satisfies
    the predicate returns False so the caller can page again;
    death raises.
    """
    while True:
        lines = replay.lines()
        now = time.monotonic()
        body = _body_cells(lines, x, y)
        hint_ok = body is not None and any(
            body[row][1:71] == _SCROLL_HINT.ljust(70)
            and all(not body[later][1:71].strip()
                    for later in range(row + 1, 16))
            for row in range(10, 16))
        if _help_visible(lines) \
                and _top_id_matches(lines, x, y, expected) \
                and body is not None \
                and body != base_body \
                and hint_ok \
                and _position_moved(lines, x, y) \
                and now < slice_end:
            return True
        if not replay.is_alive():
            raise _refuse(
                "child died while scrolling help",
                t0, "scroll", **detail)
        if now >= slice_end:
            return False
        replay.pump()


def _wait_restored(replay, cols, rows,
                   expected, deadline, t0,
                   detail):
    while True:
        lines = replay.lines()
        now = time.monotonic()
        if help_paint_complete(
                lines, cols, rows, expected) \
                and now < deadline:
            return
        if not replay.is_alive():
            raise _refuse(
                "child died while restoring help",
                t0, "scroll", **detail)
        if now >= deadline:
            raise _refuse(
                "help never restored",
                t0, "scroll", **detail)
        replay.pump()


def witness_help(replay, cols, rows, budget_s=10,
                 scroll=False, paint_slice_s=None):
    """Prove one fresh Help open; adopt app facts.

    paint_slice_s widens the per-attempt paint slice for a
    slow app (measured live answers past the frozen 1s slice
    under aggregate host load); None keeps the frozen default.
    """
    x, y, _, _ = help_geometry(cols, rows)
    if type(budget_s) is bool \
            or not isinstance(budget_s, (int, float)):
        raise TypeError(
            "budget_s must be a number, got %r"
            % (budget_s,))
    if not math.isfinite(budget_s) or budget_s <= 0:
        raise ValueError(
            "budget_s must be finite and positive")
    if paint_slice_s is None:
        paint_slice_s = _PAINT_SLICE
    elif type(paint_slice_s) is bool \
            or not isinstance(paint_slice_s, (int, float)):
        raise TypeError(
            "paint_slice_s must be a number or None, got %r"
            % (paint_slice_s,))
    elif not math.isfinite(paint_slice_s) or paint_slice_s <= 0:
        raise ValueError(
            "paint_slice_s must be finite and positive")
    if type(scroll) is not bool:
        raise TypeError(
            "scroll must be bool, got %r" % (scroll,))
    t0 = time.monotonic()
    if replay._closed:
        raise _refuse("replay is closed", t0,
                      "entry")
    if not replay.is_alive():
        raise _refuse("child is dead", t0,
                      "entry")
    if _help_visible(replay.lines()):
        raise _refuse("help already visible", t0,
                      "entry")
    deadline = t0 + budget_s
    first_seq = replay._write_seq
    input_bytes = 0
    start_offset = _stdout_end(
        replay.session.records()["records"])
    opens = 0
    expected = None
    while True:
        phase = "entry" if not opens else "retry"
        if time.monotonic() >= deadline:
            raise _refuse(
                "deadline exhausted before open",
                t0, phase, opens=opens)
        if not replay.is_alive():
            raise _refuse(
                "child died before open",
                t0, phase, opens=opens)
        # The liveness poll itself consumes
        # shared time: recheck before F1.
        if time.monotonic() >= deadline:
            raise _refuse(
                "deadline exhausted before open",
                t0, phase, opens=opens)
        start = time.monotonic()
        replay.write(_F1)
        input_bytes += len(_F1)
        replay._help_opens += 1
        opens += 1
        slice_end = start + min(
            paint_slice_s, (deadline - start) / 2)
        accepted = None
        while True:
            lines = replay.lines()
            now = time.monotonic()
            # Derive, never assume: only a
            # complete paint IDs the window.
            found = _parsed_at(lines, x, y)
            if found is not None \
                    and help_paint_complete(
                        lines, cols, rows, found) \
                    and now < slice_end:
                accepted = list(lines)
                expected = found
                break
            if not replay.is_alive():
                raise _refuse(
                    "child died waiting for paint",
                    t0, "paint", opens=opens,
                    window_number=found)
            if now >= slice_end:
                break
            replay.pump()
        if accepted is None:
            replay.write(_ESC)
            input_bytes += len(_ESC)
            _wait_gone(replay, deadline, t0,
                       {"opens": opens,
                        "window_number": expected,
                        "stage": "cleanup"})
            if opens >= _MAX_OPENS:
                raise _refuse(
                    "help paint never completed",
                    t0, "paint", opens=opens,
                    window_number=expected)
            continue
        if scroll:
            base_body = _body_cells(accepted, x, y)
            pages = 0
            while True:
                if not replay.is_alive():
                    raise _refuse(
                        "child died while scrolling help",
                        t0, "scroll", opens=opens,
                        window_number=expected,
                        stage="transition")
                if time.monotonic() >= deadline:
                    raise _refuse(
                        "help never scrolled",
                        t0, "scroll", opens=opens,
                        window_number=expected,
                        stage="transition", pages=pages)
                start = time.monotonic()
                replay.write(_PAGEDOWN)
                input_bytes += len(_PAGEDOWN)
                pages += 1
                slice_end = start + min(
                    _PAGE_SLICE, (deadline - start) / 2)
                if _wait_scrolled(replay, x, y, expected,
                                  base_body, slice_end,
                                  t0,
                                  {"opens": opens,
                                   "window_number": expected,
                                   "stage": "transition"}):
                    break
                if pages >= _MAX_PAGES:
                    raise _refuse(
                        "help never scrolled",
                        t0, "scroll", opens=opens,
                        window_number=expected,
                        stage="transition", pages=pages)
            replay.write(_CTRL_HOME)
            input_bytes += len(_CTRL_HOME)
            _wait_restored(replay, cols, rows,
                           expected, deadline, t0,
                           {"opens": opens,
                            "window_number": expected,
                            "stage": "restore"})
        mark = len(
            replay.session.records()["records"])
        replay.write(_ESC)
        input_bytes += len(_ESC)
        _wait_gone(replay, deadline, t0,
                   {"opens": opens,
                    "window_number": expected,
                    "stage": "close"})
        positions, ok = cup_positions_in_bounds(
            _stdout_bytes(
                replay.session.records()["records"][mark:]),
            cols, rows)
        if not ok:
            raise _refuse(
                "close CUP proof failed",
                t0, "cup", opens=opens,
                window_number=expected,
                cup_count=len(positions))
        if not replay.is_alive():
            raise _refuse(
                "child died before adoption",
                t0, "adopt", opens=opens,
                window_number=expected)
        if time.monotonic() >= deadline:
            raise _refuse(
                "deadline exhausted before adoption",
                t0, "adopt", opens=opens,
                window_number=expected)
        verdict = {
            "adopted": True,
            "cup_count": len(positions),
            "elapsed_s": time.monotonic() - t0,
            "opens": opens,
            "window_number": expected,
        }
        replay._app_facts = {
            "available": True,
            "dimensions": {"cols": cols, "rows": rows},
            "probe": {
                "input_bytes": input_bytes,
                "input_first_seq": first_seq,
                "input_last_seq": replay._write_seq - 1,
                "response_start_offset": start_offset,
                "response_end_offset": _stdout_end(
                    replay.session.records()["records"]),
            },
            "verdict": copy.deepcopy(verdict),
        }
        return verdict
