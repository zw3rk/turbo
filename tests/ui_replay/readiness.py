# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Action readiness and progress waits (lane A, A07).

Waits complete only on expected painted content plus a live child
under a deadline. Frozen output, silence, dead children and partial
paint fail with distinct evidence instead of passing on stale
screens. Byte quiet (settle_quiet) is a sampling aid only, never an
action-completion predicate.
"""
import time

from targets import count_windows


class ReadinessError(Exception):
    """Readiness failed; evidence carries bytes_seen/elapsed_s detail."""

    def __init__(self, message, evidence):
        super().__init__(message)
        self.evidence = evidence


def _died(label, seen, start):
    return ReadinessError(
        "child died while waiting for '%s'" % (label,),
        {"bytes_seen": seen, "elapsed_s": time.monotonic() - start})


def _wait_timeout(label, seen, start):
    return ReadinessError(
        "timed out waiting for '%s' (%d bytes seen)"
        % (label, seen),
        {"bytes_seen": seen, "elapsed_s": time.monotonic() - start})


def _text_timeout(text, seen, start, detail):
    return ReadinessError(
        "timed out waiting for '%s': %s (%d bytes seen)"
        % (text, detail, seen),
        {"text": text, "bytes_seen": seen,
         "elapsed_s": time.monotonic() - start})


def _quiet_timeout(quiet_s, seen, start):
    return ReadinessError(
        "never quiet for %.3fs within budget (%d bytes seen)"
        % (quiet_s, seen),
        {"bytes_seen": seen, "elapsed_s": time.monotonic() - start})


def wait_until(predicate, pump, lines, is_alive, budget_s,
               require_alive=True, label="wait"):
    """Wait until predicate(lines()) holds; refuse stale/dead screens."""
    start = time.monotonic()
    seen = 0
    while True:
        if require_alive and not is_alive():
            raise _died(label, seen, start)
        if predicate(lines()):
            if require_alive and not is_alive():
                raise _died(label, seen, start)
            now = time.monotonic()
            if now - start >= budget_s:
                raise _wait_timeout(label, seen, start)
            return {"bytes_seen": seen, "elapsed_s": now - start}
        if time.monotonic() - start >= budget_s:
            raise _wait_timeout(label, seen, start)
        seen += pump()


def wait_for_text(pump, lines, is_alive, text, budget_s):
    """Wait until text paints while the child stays alive."""
    if not isinstance(text, str) or not text:
        raise ValueError("wait_for_text needs non-empty text")
    start = time.monotonic()
    seen = 0
    first = lines()
    if not is_alive():
        raise _died(text, seen, start)
    if text in "\n".join(first):
        if time.monotonic() - start >= budget_s:
            raise _text_timeout(text, seen, start,
                                "content arrived after budget")
        return {"text": text, "bytes_seen": seen,
                "elapsed_s": time.monotonic() - start}
    last = first
    repainted = False
    while True:
        if not is_alive():
            raise _died(text, seen, start)
        if time.monotonic() - start >= budget_s:
            if seen == 0:
                detail = "no output observed"
            elif not repainted:
                detail = "no repaint observed"
            else:
                detail = "content never painted"
            raise _text_timeout(text, seen, start, detail)
        seen += pump()
        current = lines()
        if current != last:
            repainted = True
            last = current
        if not is_alive():
            raise _died(text, seen, start)
        if text in "\n".join(current):
            if time.monotonic() - start >= budget_s:
                raise _text_timeout(text, seen, start,
                                    "content arrived after budget")
            return {"text": text, "bytes_seen": seen,
                    "elapsed_s": time.monotonic() - start}


def _windows_timeout(label, seen, start, found):
    return ReadinessError(
        "timed out waiting for '%s' (%d bytes seen)"
        % (label, seen),
        {"count_seen": found, "bytes_seen": seen,
         "elapsed_s": time.monotonic() - start})


def wait_for_windows(pump, lines, is_alive, title, count, budget_s,
                     label=None):
    """Wait until count fully anchored windows paint while alive."""
    if label is None:
        label = "%d windows %r" % (count, title)
    start = time.monotonic()
    seen = 0
    current = lines()
    if not is_alive():
        raise _died(label, seen, start)
    found = count_windows(current, title)
    if found >= count:
        if time.monotonic() - start >= budget_s:
            raise _windows_timeout(label, seen, start, found)
        return {"count_seen": found, "bytes_seen": seen,
                "elapsed_s": time.monotonic() - start}
    while True:
        if not is_alive():
            raise _died(label, seen, start)
        if time.monotonic() - start >= budget_s:
            raise _windows_timeout(label, seen, start, found)
        seen += pump()
        current = lines()
        if not is_alive():
            raise _died(label, seen, start)
        found = count_windows(current, title)
        if found >= count:
            now = time.monotonic()
            if now - start >= budget_s:
                raise _windows_timeout(label, seen, start, found)
            return {"count_seen": found, "bytes_seen": seen,
                    "elapsed_s": now - start}


def settle_quiet(pump, lines, is_alive, quiet_s, budget_s):
    """Sample until quiet_s passes with no bytes; sampling aid only."""
    del lines
    start = time.monotonic()
    last_busy = start
    seen = 0
    while True:
        if not is_alive():
            raise _died("quiet", seen, start)
        if time.monotonic() - start >= budget_s:
            raise _quiet_timeout(quiet_s, seen, start)
        count = pump()
        seen += count
        now = time.monotonic()
        if count > 0:
            last_busy = now
        elif now - last_busy >= quiet_s:
            if not is_alive():
                raise _died("quiet", seen, start)
            if now - start >= budget_s:
                raise _quiet_timeout(quiet_s, seen, start)
            return {"bytes_seen": seen, "elapsed_s": now - start}
