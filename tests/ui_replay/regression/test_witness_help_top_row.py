#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Witness top-row strict-structure guards (lane A, A09 U2).

RED-first companion to the pinned
witness contract (which stays frozen):
two strict-structure gaps — presence
and scroll ID must match the exact real
72-cell top-row chrome and ID suffix,
not co-occurring substrings. Root RED
precedes ANY fix.

Presence: an intact shifted modal still
refuses, but plain text with reversed
corners, or correctly ordered corners
with non-border filler, passes entry
and close as ordinary text.

Scroll ID: a valid scrolled ID-8 top
succeeds, while a valid scrolled ID-11
top with one filler run replaced by a
same-width stray [8] refuses before
Ctrl-Home. Later restore/close paints
stay valid so a false acceptance
reaches success.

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


class _TopRowBase(wh._WitnessBase):
    def _reset_clock(self):
        self._clock.now = 1000.0


class WitnessHelpTopRowPresence(_TopRowBase):
    """Presence needs the exact real top-row chrome."""

    def _shifted(self):
        cols, rows, _, _, _ = toracles.SIZES[0]
        return toracles._screen(
            cols, rows, 10, 5, toracles._dialog(8, {1, 2}))

    def _stray_row(self, text):
        _, rows, _, _, _ = toracles.SIZES[0]
        lines = [""] * rows
        lines[60] = text
        return lines

    def test_top_row_presence(self):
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
        with self.subTest(scenario="reversed corners"):
            self._reset_clock()
            session = wh._StubSession(
                responses=(wh.PAINT_BYTES, wh.CUP_OK + b"done"))
            stray = self._stray_row(
                "note: ╗ Help: Esc/F1 closes [●] ╔")
            paint = lambda writes, calls: complete \
                if writes == 1 else stray
            screen = wh._ScriptedScreen(session, paint)
            replay = self._make_replay(session, screen)
            self.addCleanup(replay.close)
            verdict = replay.witness_help(cols, rows)
            self.assertTrue(verdict["adopted"])
            self.assertEqual(verdict["opens"], 1)
            self.assertEqual(verdict["window_number"], 8)
        with self.subTest(scenario="ordered corners, filler"):
            self._reset_clock()
            session = wh._StubSession(
                responses=(wh.PAINT_BYTES, wh.CUP_OK + b"done"))
            stray = self._stray_row(
                "╔ see Help: Esc/F1 closes [●] here ╗")
            paint = lambda writes, calls: complete \
                if writes == 1 else stray
            screen = wh._ScriptedScreen(session, paint)
            replay = self._make_replay(session, screen)
            self.addCleanup(replay.close)
            verdict = replay.witness_help(cols, rows)
            self.assertTrue(verdict["adopted"])
            self.assertEqual(verdict["opens"], 1)
            self.assertEqual(verdict["window_number"], 8)


class WitnessHelpTopRowScrollId(_TopRowBase):
    """Scroll ID is the top row's exact ID suffix."""

    def _id_spoofed(self):
        cols, rows, x, y, _ = toracles.SIZES[0]
        lines = wh._scrolled(cols, rows, x, y, 11)
        top = lines[y]
        run = toracles._H * 8
        index = top.find(run)
        self.assertGreaterEqual(index, x)
        spoof = "[8]" + " " * 5
        patched = top[:index] + spoof + top[index + 8:]
        self.assertEqual(len(patched), len(top))
        cell = patched[x:x + 72]
        self.assertEqual(len(cell), 72)
        self.assertTrue(
            cell.endswith("[11]" + toracles._ZOOM + toracles._TR))
        filler = cell[:cell.index("[11]")]
        self.assertIn("[8]", filler)
        lines[y] = patched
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

    def test_top_row_scroll_id(self):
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
        with self.subTest(id="spoofed suffix"):
            self._reset_clock()
            session, screen = self._scroll_case(
                self._id_spoofed())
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


if __name__ == "__main__":
    unittest.main()
