#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Witness contract-gap guards (lane A, A09 U2).

RED-first companion to the pinned
test_witness_help.py contract (which stays
frozen): six reconciled gaps the scoped
30+3 do not pin. All six methods are
drafted; root RED precedes ANY fix.

Method 1: the entry lines observation
consumes the shared deadline — a 0.25
delay under budget 1 still succeeds with
the delay inside elapsed_s, while delays
1 and 1.25 refuse BEFORE F1 with zero
opens and unchanged facts/accepted_step.

Method 2: the paint slice anchors to the
F1 WRITE entry, not the post-write clock
read — a write that itself advances 0.25
still adopts image 8, while advances 1
and 1.25 close the late first paint and
retry a valid image 11 to success.

Method 3: after a valid paint, valid
close disappearance, and valid close CUP
every case, the final alive poll lands
before/at/after the shared deadline —
only timely adopts, and failures
preserve prior facts and accepted_step.
The CUP is flagged in the close record,
never via exact poll counts.

Method 4: an intact Help modal shifted
to (0,1) refuses at entry (no writes)
and is not close disappearance, while
absent and stray title text without
chrome succeed — no false modal.

Method 5: a scroll transition needs a
changed body WITH the line-21 hint AND
a non-initial [6:1] position — that
pair succeeds, while removing ONLY the
hint or retaining [1:1] refuses at the
transition (no restore attempt), even
though later restore/close paints stay
valid.

Method 6: an alive partial-8 close with
absence retries a valid 11 to success,
while the identical run dying after the
second write refuses with EXACT
[F1,ESC] — no second F1 — and unchanged
facts/accepted_step.

Harness: fresh replay plus clock reset
per subcase; outcomes, writes/IDs, and
deadline bounds only — no exact pump
counts.
"""
import sys
import unittest
from pathlib import Path
from unittest import mock

HERE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE / "regression"))

import help_witness
import test_help_oracles as toracles
import test_witness_help as wh
from readiness import ReadinessError


class _EntryDelayedScreen(wh._ScriptedScreen):
    """Advances the clock once, on entry observation."""

    def __init__(self, session, paint, delay):
        super().__init__(session, paint)
        self._delay = delay

    def lines(self):
        self.calls += 1
        if self._delay is not None:
            delay, self._delay = self._delay, None
            wh._StubSession.clock.advance(delay)
        return list(self._paint(len(self._session.written),
                                self.calls))


class _FirstWriteDelayedSession(wh._StubSession):
    """Advances the clock once, after the first write."""

    def __init__(self, *args, delay=0.0, **kwargs):
        super().__init__(*args, **kwargs)
        self._delay = delay

    def write(self, data):
        result = super().write(data)
        if self._delay is not None \
                and len(self.written) == 1:
            delay, self._delay = self._delay, None
            wh._StubSession.clock.advance(delay)
        return result


class _CupArmedDelayedSession(wh._StubSession):
    """Advances once, on the first poll after CUP proof.

    The CUP wrapper sets cup_proven only after
    a successful close-CUP proof, so the delay
    always lands after CUP processing no
    matter how many liveness polls any wait
    performs first.
    """

    def __init__(self, *args, **kwargs):
        super().__init__(*args, **kwargs)
        self._delay = None
        self.cup_proven = False

    def arm_close_delay(self, delay):
        self._delay = delay
        self.cup_proven = False

    def poll(self):
        if self._delay is not None and self.cup_proven:
            delay, self._delay = self._delay, None
            wh._StubSession.clock.advance(delay)
        return super().poll()


def _scrolled_variant(cols, rows, x, y, number,
                      hint, position):
    """wh._scrolled with chosen hint line and position.

    Derives from the shared fixture and edits
    only the hint text field (padding, border,
    and vscroll edge preserved) plus the
    bottom position marker — negatives differ
    solely in their intended cell content.
    """
    lines = wh._scrolled(cols, rows, x, y, number)
    hint_row = lines[y + 16]
    lines[y + 16] = hint_row[:x + 1] + hint.ljust(70) \
        + hint_row[x + 71:]
    bottom = lines[y + 17]
    cell = bottom[x:x + 72].replace("[6:1]", position)
    lines[y + 17] = bottom[:x] + cell + bottom[x + 72:]
    return lines


class _GapsBase(wh._WitnessBase):
    def _reset_clock(self):
        self._clock.now = 1000.0


class WitnessHelpEntryTiming(_GapsBase):
    """Entry observation delay consumes the deadline."""

    def _entry_case(self, delay):
        cols, rows, x, y, number = toracles.SIZES[0]
        session = wh._StubSession(
            responses=(wh.PAINT_BYTES, wh.CUP_OK + b"done"))
        paint = lambda writes, calls: wh._complete(
            cols, rows, x, y, number) if writes == 1 \
            else wh._absent(rows)
        screen = _EntryDelayedScreen(
            session, paint, delay)
        return session, screen

    def test_entry_observation_delay(self):
        cols, rows, _, _, number = toracles.SIZES[0]
        self._reset_clock()
        session, screen = self._entry_case(0.25)
        replay = self._make_replay(session, screen)
        self.addCleanup(replay.close)
        verdict = replay.witness_help(
            cols, rows, budget_s=1.0)
        self.assertTrue(verdict["adopted"])
        self.assertEqual(verdict["opens"], 1)
        self.assertEqual(
            verdict["window_number"], number)
        self.assertGreaterEqual(
            verdict["elapsed_s"], 0.25)
        app = replay.geometry_evidence()["app"]
        self.assertTrue(app["available"])
        self.assertEqual(
            app["dimensions"], {"cols": cols, "rows": rows})
        for delay in (1.0, 1.25):
            with self.subTest(delay=delay):
                self._reset_clock()
                session, screen = self._entry_case(delay)
                replay = self._make_replay(session, screen)
                self.addCleanup(replay.close)
                t0 = self._clock.now
                with self.assertRaises(ReadinessError):
                    replay.witness_help(
                        cols, rows, budget_s=1.0)
                self.assertEqual(session.written, [])
                self.assertEqual(replay._help_opens, 0)
                self.assertGreaterEqual(
                    self._clock.now - t0, delay)
                self.assertIsNone(replay.accepted_step)
                self._assert_unavailable_exact(replay)


class WitnessHelpF1WriteTiming(_GapsBase):
    """Paint slice anchors to the F1 write entry."""

    def _write_case(self, delay):
        cols, rows, x, y, _ = toracles.SIZES[0]
        session = _FirstWriteDelayedSession(
            responses=(wh.PAINT_BYTES, wh.CUP_OK + b"closed-once",
                       wh.PAINT_BYTES, wh.CUP_OK + b"done"),
            delay=delay)
        paints = {
            1: wh._complete(cols, rows, x, y, 8),
            3: wh._complete(cols, rows, x, y, 11),
        }
        paint = lambda writes, calls: paints.get(
            writes, wh._absent(rows))
        screen = wh._ScriptedScreen(session, paint)
        return session, screen

    def test_f1_write_entry_timing(self):
        cols, rows, _, _, _ = toracles.SIZES[0]
        self._reset_clock()
        session, screen = self._write_case(0.25)
        replay = self._make_replay(session, screen)
        self.addCleanup(replay.close)
        verdict = replay.witness_help(cols, rows)
        self.assertTrue(verdict["adopted"])
        self.assertEqual(verdict["opens"], 1)
        self.assertEqual(verdict["window_number"], 8)
        for delay in (1.0, 1.25):
            with self.subTest(delay=delay):
                self._reset_clock()
                session, screen = self._write_case(delay)
                replay = self._make_replay(session, screen)
                self.addCleanup(replay.close)
                verdict = replay.witness_help(cols, rows)
                self.assertGreaterEqual(
                    session.write_times[1]
                    - session.write_times[0],
                    delay)
                self.assertTrue(verdict["adopted"])
                self.assertEqual(verdict["opens"], 2)
                self.assertEqual(
                    verdict["window_number"], 11)
                self.assertEqual(
                    session.written,
                    [wh.F1, wh.ESC, wh.F1, wh.ESC])
                app = replay.geometry_evidence()["app"]
                self.assertTrue(app["available"])


class WitnessHelpCloseTiming(_GapsBase):
    """Adoption respects the deadline after a valid close."""

    def _close_case(self):
        cols, rows, x, y, _ = toracles.SIZES[0]
        session = _CupArmedDelayedSession(
            responses=(wh.PAINT_BYTES, wh.CUP_OK + b"done") * 2)
        paints = {
            1: wh._complete(cols, rows, x, y, 8),
            3: wh._complete(cols, rows, x, y, 11),
        }
        paint = lambda writes, calls: paints.get(
            writes, wh._absent(rows))
        screen = wh._ScriptedScreen(session, paint)
        return session, screen

    def _cup_patched(self, session):
        real_cup = help_witness.cup_positions_in_bounds

        def arming(data, proof_cols, proof_rows):
            positions, ok = real_cup(
                data, proof_cols, proof_rows)
            if ok:
                session.cup_proven = True
            return positions, ok

        return mock.patch.object(
            help_witness, "cup_positions_in_bounds",
            side_effect=arming)

    def _adopted_pair(self, delay):
        cols, rows, _, _, _ = toracles.SIZES[0]
        self._reset_clock()
        session, screen = self._close_case()
        replay = self._make_replay(session, screen)
        self.addCleanup(replay.close)
        first = replay.witness_help(cols, rows)
        self.assertTrue(first["adopted"])
        replay.accepted_step = 7
        before = replay.geometry_evidence()["app"]
        session.arm_close_delay(delay)
        return session, replay, before

    def test_close_proof_deadline(self):
        cols, rows, _, _, _ = toracles.SIZES[0]
        session, replay, _ = self._adopted_pair(0.25)
        with self._cup_patched(session):
            verdict = replay.witness_help(
                cols, rows, budget_s=1.0)
        self.assertTrue(verdict["adopted"])
        self.assertEqual(verdict["opens"], 1)
        self.assertEqual(verdict["window_number"], 11)
        self.assertEqual(replay.accepted_step, 7)
        for delay in (1.0, 1.25):
            with self.subTest(delay=delay):
                session, replay, before = \
                    self._adopted_pair(delay)
                with self._cup_patched(session):
                    with self.assertRaises(ReadinessError):
                        replay.witness_help(
                            cols, rows, budget_s=1.0)
                self.assertEqual(
                    session.written.count(wh.F1), 2)
                records = session.records()["records"]
                close_bytes = bytes.fromhex(
                    records[-1]["bytes_hex"])
                self.assertIn(wh.CUP_OK, close_bytes)
                after = replay.geometry_evidence()["app"]
                self.assertEqual(after, before)
                self.assertEqual(replay.accepted_step, 7)


class WitnessHelpModalPlacement(_GapsBase):
    """Intact chrome counts anywhere; bare title text does not."""

    def _shifted(self):
        cols, rows, _, _, _ = toracles.SIZES[0]
        return toracles._screen(
            cols, rows, 0, 1, toracles._dialog(8, {1, 2}))

    def _stray_title(self, row, col):
        _, rows, _, _, _ = toracles.SIZES[0]
        lines = [""] * rows
        # Exact oracle title as bare text, no dialog chrome.
        lines[row] = " " * col \
            + "seen: Help: Esc/F1 closes (no dialog)"
        return lines

    def test_modal_placement(self):
        cols, rows, x, y, number = toracles.SIZES[0]
        shifted = self._shifted()
        complete = wh._complete(cols, rows, x, y, number)
        with self.subTest(scenario="shifted entry"):
            self._reset_clock()
            session = wh._StubSession()
            paint = lambda writes, calls: shifted
            screen = wh._ScriptedScreen(session, paint)
            replay = self._make_replay(session, screen)
            self.addCleanup(replay.close)
            with self.assertRaises(ReadinessError):
                replay.witness_help(cols, rows)
            self.assertEqual(session.written, [])
            self.assertEqual(replay._help_opens, 0)
            self.assertIsNone(replay.accepted_step)
            self._assert_unavailable_exact(replay)
        with self.subTest(scenario="shifted close"):
            self._reset_clock()
            session = wh._StubSession(
                responses=(wh.PAINT_BYTES, wh.CUP_OK + b"done"))
            paint = lambda writes, calls: wh._absent(rows) \
                if not writes else complete if writes == 1 \
                else shifted
            screen = wh._ScriptedScreen(session, paint)
            replay = self._make_replay(session, screen)
            self.addCleanup(replay.close)
            with self.assertRaises(ReadinessError):
                replay.witness_help(cols, rows, budget_s=1.0)
            self.assertEqual(session.written.count(wh.F1), 1)
            self.assertIsNone(replay.accepted_step)
            self._assert_unavailable_exact(replay)
        with self.subTest(scenario="bare title outside"):
            self._reset_clock()
            session = wh._StubSession(
                responses=(wh.PAINT_BYTES, wh.CUP_OK + b"done"))
            stray = self._stray_title(60, 0)
            paint = lambda writes, calls: complete \
                if writes == 1 else stray
            screen = wh._ScriptedScreen(session, paint)
            replay = self._make_replay(session, screen)
            self.addCleanup(replay.close)
            verdict = replay.witness_help(cols, rows)
            self.assertTrue(verdict["adopted"])
            self.assertEqual(verdict["opens"], 1)
            self.assertEqual(verdict["window_number"], 8)
        with self.subTest(scenario="bare title at requested row"):
            self._reset_clock()
            session = wh._StubSession(
                responses=(wh.PAINT_BYTES, wh.CUP_OK + b"done"))
            stray = self._stray_title(y, x)
            paint = lambda writes, calls: complete \
                if writes == 1 else stray
            screen = wh._ScriptedScreen(session, paint)
            replay = self._make_replay(session, screen)
            self.addCleanup(replay.close)
            verdict = replay.witness_help(cols, rows)
            self.assertTrue(verdict["adopted"])
            self.assertEqual(verdict["opens"], 1)
            self.assertEqual(verdict["window_number"], 8)
        with self.subTest(scenario="absent"):
            self._reset_clock()
            session = wh._StubSession(
                responses=(wh.PAINT_BYTES, wh.CUP_OK + b"done"))
            paint = lambda writes, calls: complete \
                if writes == 1 else wh._absent(rows)
            screen = wh._ScriptedScreen(session, paint)
            replay = self._make_replay(session, screen)
            self.addCleanup(replay.close)
            verdict = replay.witness_help(cols, rows)
            self.assertTrue(verdict["adopted"])
            self.assertEqual(verdict["opens"], 1)
            self.assertEqual(verdict["window_number"], 8)


class WitnessHelpScrollValidity(_GapsBase):
    """Scroll transitions need hint and moved position."""

    def _scroll_case(self, transition):
        cols, rows, x, y, _ = toracles.SIZES[0]
        session = wh._StubSession(responses=(
            wh.PAINT_BYTES, b"scrolled", b"restored",
            wh.CUP_OK + b"done"))
        complete = wh._complete(cols, rows, x, y, 8)
        paints = {1: complete, 2: transition, 3: complete}
        paint = lambda writes, calls: paints.get(
            writes, wh._absent(rows))
        screen = wh._ScriptedScreen(session, paint)
        return session, screen

    def test_scroll_transition_validity(self):
        cols, rows, x, y, _ = toracles.SIZES[0]
        with self.subTest(variant="valid"):
            self._reset_clock()
            session, screen = self._scroll_case(
                wh._scrolled(cols, rows, x, y, 8))
            replay = self._make_replay(session, screen)
            self.addCleanup(replay.close)
            verdict = replay.witness_help(
                cols, rows, scroll=True)
            self.assertTrue(verdict["adopted"])
            self.assertEqual(verdict["opens"], 1)
            self.assertEqual(verdict["window_number"], 8)
            self.assertEqual(
                session.written,
                [wh.F1, wh.PAGEDOWN, wh.CTRL_HOME, wh.ESC])
        with self.subTest(variant="hint removed"):
            self._reset_clock()
            session, screen = self._scroll_case(
                _scrolled_variant(
                    cols, rows, x, y, 8, "", "[6:1]"))
            replay = self._make_replay(session, screen)
            self.addCleanup(replay.close)
            t0 = self._clock.now
            with self.assertRaises(ReadinessError):
                replay.witness_help(
                    cols, rows, budget_s=1.0, scroll=True)
            self.assertEqual(session.written.count(wh.F1), 1)
            self.assertIn(wh.PAGEDOWN, session.written)
            self.assertNotIn(wh.CTRL_HOME, session.written)
            self.assertGreaterEqual(self._clock.now - t0, 1.0)
            self._assert_writes_within_deadline(session, t0, 1.0)
            self.assertIsNone(replay.accepted_step)
            self._assert_unavailable_exact(replay)
        with self.subTest(variant="position retained"):
            self._reset_clock()
            session, screen = self._scroll_case(
                _scrolled_variant(
                    cols, rows, x, y, 8, toracles.HINT,
                    "[1:1]"))
            replay = self._make_replay(session, screen)
            self.addCleanup(replay.close)
            t0 = self._clock.now
            with self.assertRaises(ReadinessError):
                replay.witness_help(
                    cols, rows, budget_s=1.0, scroll=True)
            self.assertEqual(session.written.count(wh.F1), 1)
            self.assertIn(wh.PAGEDOWN, session.written)
            self.assertNotIn(wh.CTRL_HOME, session.written)
            self.assertGreaterEqual(self._clock.now - t0, 1.0)
            self._assert_writes_within_deadline(session, t0, 1.0)
            self.assertIsNone(replay.accepted_step)
            self._assert_unavailable_exact(replay)


class WitnessHelpRetryLiveness(_GapsBase):
    """Retry needs a live child after the cleanup close."""

    def _retry_case(self, die_after):
        cols, rows, x, y, _ = toracles.SIZES[0]
        session = wh._StubSession(
            responses=(wh.PAINT_BYTES, b"closed-once",
                       wh.PAINT_BYTES, wh.CUP_OK + b"done"),
            die_after_writes=die_after)
        paints = {
            1: wh._partial(cols, rows, x, y, 8),
            3: wh._complete(cols, rows, x, y, 11),
        }
        paint = lambda writes, calls: paints.get(
            writes, wh._absent(rows))
        screen = wh._ScriptedScreen(session, paint)
        return session, screen

    def test_retry_needs_live_child(self):
        cols, rows, _, _, _ = toracles.SIZES[0]
        with self.subTest(alive=True):
            self._reset_clock()
            session, screen = self._retry_case(None)
            replay = self._make_replay(session, screen)
            self.addCleanup(replay.close)
            verdict = replay.witness_help(cols, rows)
            self.assertTrue(verdict["adopted"])
            self.assertEqual(verdict["opens"], 2)
            self.assertEqual(verdict["window_number"], 11)
            self.assertEqual(
                session.written,
                [wh.F1, wh.ESC, wh.F1, wh.ESC])
            app = replay.geometry_evidence()["app"]
            self.assertTrue(app["available"])
        with self.subTest(alive=False):
            self._reset_clock()
            session, screen = self._retry_case(2)
            replay = self._make_replay(session, screen)
            self.addCleanup(replay.close)
            with self.assertRaises(ReadinessError):
                replay.witness_help(cols, rows)
            self.assertEqual(session.written, [wh.F1, wh.ESC])
            self.assertEqual(session.written.count(wh.F1), 1)
            self.assertIsNone(replay.accepted_step)
            self._assert_unavailable_exact(replay)


if __name__ == "__main__":
    unittest.main()
