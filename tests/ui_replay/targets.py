# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Painted target resolution (lane A, A05).

Resolves semantic window/control targets against current screen lines,
returning 0-based (col, row) cells for the encoder. Coordinates are
always resolved fresh per snapshot: missing or ambiguous targets are
rejected, never guessed. Ordinal first/last is row order, not view
identity; title anchors reduce misdirection but prove nothing about
view lifecycle. Text alone claims no stale repaint or close event;
repaint readiness needs expected cells/markers plus a deadline (A07).
"""
CLOSE_MARK = "[●]"
TOP_LEFT = "┌"
TOP_RIGHT = "┐"
DTOP_LEFT = "╔"
DTOP_RIGHT = "╗"
_TOP_CLOSE = {TOP_LEFT: TOP_RIGHT, DTOP_LEFT: DTOP_RIGHT}


class TargetError(Exception):
    """A semantic target is malformed, missing or ambiguous."""


def _find_all(line, needle):
    found = []
    start = 0
    while True:
        at = line.find(needle, start)
        if at < 0:
            return found
        found.append(at)
        start = at + 1


def _close_cells(lines):
    return [(at + 1, y)
            for y, line in enumerate(lines)
            for at in _find_all(line, CLOSE_MARK)]


def _resolve_close(lines, target):
    text = target.get("text")
    if text is not None:
        if not isinstance(text, str) or not text:
            raise TargetError("close anchor needs non-empty text")
        cells = [(at + 1, y)
                 for y, line in enumerate(lines) if text in line
                 for at in _find_all(line, CLOSE_MARK)]
        if not cells:
            raise TargetError("no painted close for title %r" % (text,))
        if len(cells) > 1 and "which" not in target:
            raise TargetError("ambiguous close for title %r: %d matches"
                              % (text, len(cells)))
    else:
        cells = _close_cells(lines)
        if not cells:
            raise TargetError("no painted close control on screen")
    which = target.get("which", "last")
    if which == "first":
        return cells[0]
    if which == "last":
        return cells[-1]
    raise TargetError("close which must be first or last")


def _resolve_title(lines, target):
    text = target.get("text")
    if not isinstance(text, str) or not text:
        raise TargetError("title target needs non-empty text")
    matches = [(at + len(text) // 2, y)
               for y, line in enumerate(lines)
               for at in _find_all(line, text)]
    if not matches:
        raise TargetError("title not painted: %r" % (text,))
    if len(matches) > 1 and "which" not in target:
        raise TargetError("ambiguous title %r: %d matches" % (text,
                                                              len(matches)))
    which = target.get("which", "first")
    if which == "first":
        return matches[0]
    if which == "last":
        return matches[-1]
    raise TargetError("title which must be first or last")


def resolve(lines, target):
    """Resolve target against screen lines to a 0-based (col, row) cell."""
    if not isinstance(lines, list) \
            or not all(isinstance(line, str) for line in lines):
        raise TargetError("screen lines must be a list of strings")
    if not isinstance(target, dict):
        raise TargetError("target must be an object")
    control = target.get("control")
    if control == "close":
        return _resolve_close(lines, target)
    if control == "title":
        return _resolve_title(lines, target)
    raise TargetError("unknown control: %r" % (control,))


def track(previous_lines, current_lines, target):
    """Resolve target in two snapshots; report the observable delta.

    Returns (cell, status): "same" (identical cell), "relocated"
    (anchor resolves elsewhere), or (None, "unresolved") (anchor no
    longer paints). Statuses describe resolution only: relocated may
    be reflow, repaint or occlusion; unresolved may be closed,
    hidden, occluded or repainted. No stale-repaint or close-event
    claim is made from text.
    """
    before = resolve(previous_lines, target)
    try:
        after = resolve(current_lines, target)
    except TargetError:
        return (None, "unresolved")
    if after == before:
        return (after, "same")
    return (after, "relocated")


def _border_segments(line):
    """Split a row into authored top-border segments (offset, text).

    Only matched-style pairs (┌…┐ inactive, ╔…╗ focused) form
    segments; any second open corner of either style abandons an
    unclosed outer open.
    """
    segments = []
    start = 0
    while True:
        opens = [(line.find(mark, start), mark)
                 for mark in _TOP_CLOSE]
        opens = [(at, mark) for at, mark in opens if at >= 0]
        if not opens:
            return segments
        open_at, open_mark = min(opens)
        close_at = line.find(_TOP_CLOSE[open_mark], open_at + 1)
        if close_at < 0:
            start = open_at + 1
            continue
        nested = [line.find(mark, open_at + 1) for mark in _TOP_CLOSE]
        nested = [at for at in nested if 0 <= at < close_at]
        if nested:
            start = min(nested)
            continue
        segments.append((open_at, line[open_at:close_at + 1]))
        start = close_at + 1


def _window_matches(lines, title, strict=True):
    if not isinstance(lines, list) \
            or not all(isinstance(line, str) for line in lines):
        raise TargetError("screen lines must be a list of strings")
    if not isinstance(title, str) or not title:
        raise TargetError("window spec needs non-empty title")
    matches = []
    for y, line in enumerate(lines):
        for open_at, segment in _border_segments(line):
            if title not in segment:
                continue
            marks = _find_all(segment, CLOSE_MARK)
            if not marks:
                continue
            if len(marks) > 1:
                if not strict:
                    continue
                raise TargetError("ambiguous close in window %r row %d"
                                  % (title, y))
            title_at = segment.index(title)
            matches.append({
                "close": (open_at + marks[0] + 1, y),
                "title": (open_at + title_at + len(title) // 2, y),
                "row": y,
            })
    return matches


def count_windows(lines, title):
    """Count fully anchored top-border matches for title.

    Observational: counts segments holding the title with exactly
    one close mark; partial borders, body text and multi-mark
    segments never count. Resolution strictness (ambiguity errors)
    stays in resolve_window, which re-reads coordinates after the
    wait, so the wait and the read can never disagree on what a
    match is.
    """
    return len(_window_matches(lines, title, strict=False))


def resolve_window(lines, spec):
    """Strict top-border control resolution for authored fixtures.

    Associates each close mark with its neighboring title inside one
    matched top-border segment (┌…┐ inactive, ╔…╗ focused); body
    text and partial borders never match. spec is
    {"title": str} plus optional "which" ("first"/"last", row-major)
    for duplicate titles. Returns {"close", "title", "row"} cells for
    mouse replay. Fresh per snapshot; no identity claim beyond the
    painted association.
    """
    if not isinstance(spec, dict):
        raise TargetError("window spec must be an object")
    title = spec.get("title")
    which = spec.get("which")
    if which is not None and which not in ("first", "last"):
        raise TargetError("window which must be first or last")
    matches = _window_matches(lines, title)
    if not matches:
        raise TargetError("no painted window for title %r" % (title,))
    if len(matches) > 1 and which is None:
        raise TargetError("ambiguous window %r: %d matches"
                          % (title, len(matches)))
    if which == "last":
        return matches[-1]
    return matches[0]
