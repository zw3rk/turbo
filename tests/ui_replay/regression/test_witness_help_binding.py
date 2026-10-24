#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Witness chrome/ID binding guards (lane A, A09 U2).

RED-first companion to the pinned
witness contract (which stays frozen):
three concrete bindings the six gaps do
not pin. Root RED precedes ANY fix.

Presence: an actual shifted modal rejects
at entry, while plain document text
holding both the title and [●] but no
border succeeds — chrome binding, not
substring co-occurrence.

Scroll ID: a correct scrolled ID 8 with
hint and [6:1] passes, while a scrolled
ID 11 with a stray [8] elsewhere refuses
before Ctrl-Home — the ID binds to the
modal's own top row. Later restore/close
paints stay valid so a wrong advance
reaches success.

Open guard: the entry-absence observation
arms the next session poll, which lands
before/at/after the shared deadline
while staying alive — timely opens and
adopts, while at/after refuse with zero
input, zero opens, and preserved facts
and accepted step.

Harness: fresh replay plus clock reset
per subcase; outcomes, writes/IDs, and
deadline bounds only — no exact pump
counts.
"""
import sys
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE / "regression"))

import test_help_oracles as toracles
import test_witness_help as wh
from readiness import ReadinessError


class _PollDelayedSession(wh._StubSession):
    """Advances once, on the next poll after arming."""

    def __init__(self, *args, **kwargs):
        super().__init__(*args, **kwargs)
        self._delay = None

    def arm_poll_delay(self, delay):
        self._delay = delay

    def poll(self):
        if self._delay is not None:
            delay, self._delay = self._delay, None
            wh._StubSession.clock.advance(delay)
        return super().poll()


class _ArmingScreen(wh._ScriptedScreen):
    """Arms the session poll delay on entry observation."""

    def __init__(self, session, paint, delay):
        super().__init__(session, paint)
        self._delay = delay

    def lines(self):
        self.calls += 1
        observed = list(self._paint(len(self._session.written),
                                    self.calls))
        if self._delay is not None:
            delay, self._delay = self._delay, None
            self._session.arm_poll_delay(delay)
        return observed


class _BindingBase(wh._WitnessBase):
    def _reset_clock(self):
        self._clock.now = 1000.0


class WitnessHelpModalBinding(_BindingBase):
    """Modal presence needs title plus border chrome."""

    def _shifted(self):
        cols, rows, _, _, _ = toracles.SIZES[0]
        return toracles._screen(
            cols, rows, 10, 5, toracles._dialog(8, {1, 2}))

    def _stray_title_close(self):
        _, rows, _, _, _ = toracles.SIZES[0]
        lines = [""] * rows
        # Exact title plus close box as bare
        # document text — no border chrome.
        lines[60] = \
            "note: Help: Esc/F1 closes [●] (no dialog)"
        return lines

    def test_modal_binding(self):
        cols, rows, x, y, number = toracles.SIZES[0]
        shifted = self._shifted()
        complete = wh._complete(cols, rows, x, y, number)
        with self.subTest(scenario="shifted modal"):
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
        with self.subTest(scenario="bare title and close box"):
            self._reset_clock()
            session = wh._StubSession(
                responses=(wh.PAINT_BYTES, wh.CUP_OK + b"done"))
            stray = self._stray_title_close()
            paint = lambda writes, calls: complete \
                if writes == 1 else stray
            screen = wh._ScriptedScreen(session, paint)
            replay = self._make_replay(session, screen)
            self.addCleanup(replay.close)
            verdict = replay.witness_help(cols, rows)
            self.assertTrue(verdict["adopted"])
            self.assertEqual(verdict["opens"], 1)
            self.assertEqual(verdict["window_number"], 8)


class WitnessHelpScrollIdBinding(_BindingBase):
    """Scroll ID binds to the modal's own top row."""

    def _mislabeled(self):
        cols, rows, x, y, _ = toracles.SIZES[0]
        lines = wh._scrolled(cols, rows, x, y, 11)
        lines[60] = "doc [8] ref without dialog"
        return lines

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

    def test_scroll_id_binding(self):
        cols, rows, x, y, _ = toracles.SIZES[0]
        with self.subTest(id="correct"):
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
        with self.subTest(id="mislabeled"):
            self._reset_clock()
            session, screen = self._scroll_case(
                self._mislabeled())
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


class WitnessHelpEntryPollTiming(_BindingBase):
    """Open guard binds the F1 write to a live poll."""

    def _poll_case(self, delay):
        cols, rows, x, y, number = toracles.SIZES[0]
        session = _PollDelayedSession(
            responses=(wh.PAINT_BYTES, wh.CUP_OK + b"done"))
        paint = lambda writes, calls: wh._complete(
            cols, rows, x, y, number) if writes == 1 \
            else wh._absent(rows)
        screen = _ArmingScreen(session, paint, delay)
        return session, screen

    def test_entry_poll_delay(self):
        cols, rows, _, _, number = toracles.SIZES[0]
        self._reset_clock()
        session, screen = self._poll_case(0.25)
        replay = self._make_replay(session, screen)
        self.addCleanup(replay.close)
        replay.accepted_step = 7
        verdict = replay.witness_help(
            cols, rows, budget_s=1.0)
        self.assertTrue(verdict["adopted"])
        self.assertEqual(verdict["opens"], 1)
        self.assertEqual(verdict["window_number"], number)
        self.assertGreaterEqual(verdict["elapsed_s"], 0.25)
        self.assertEqual(replay.accepted_step, 7)
        app = replay.geometry_evidence()["app"]
        self.assertTrue(app["available"])
        for delay in (1.0, 1.25):
            with self.subTest(delay=delay):
                self._reset_clock()
                session, screen = self._poll_case(delay)
                replay = self._make_replay(session, screen)
                self.addCleanup(replay.close)
                replay.accepted_step = 7
                t0 = self._clock.now
                with self.assertRaises(ReadinessError):
                    replay.witness_help(
                        cols, rows, budget_s=1.0)
                self.assertEqual(session.written, [])
                self.assertEqual(replay._help_opens, 0)
                self.assertGreaterEqual(
                    self._clock.now - t0, delay)
                self.assertEqual(replay.accepted_step, 7)
                self._assert_unavailable_exact(replay)


if __name__ == "__main__":
    unittest.main()
