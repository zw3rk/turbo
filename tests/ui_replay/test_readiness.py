#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Action readiness and progress tests (lane A, A07).

Readiness waits for expected painted text plus a live child under a
deadline; frozen, silent, dead-child and partial-paint outcomes fail
with distinct evidence instead of passing on stale screens.
"""
import sys
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))

from readiness import ReadinessError, settle_quiet, wait_for_text, wait_until


def scripted(paints, alive, bytes_per_pump):
    state = {"step": 0}

    def pump():
        state["step"] += 1
        return bytes_per_pump[min(state["step"], len(bytes_per_pump)) - 1]

    def lines():
        index = min(state["step"], len(paints) - 1)
        return list(paints[index])

    def is_alive():
        index = min(state["step"], len(alive) - 1)
        return alive[index]

    return pump, lines, is_alive


def clocked(paints, alive_flags, step_s, byte_counts):
    now = [0.0]
    step = [0]

    def pump():
        step[0] += 1
        now[0] += step_s
        index = min(step[0], len(byte_counts)) - 1
        return byte_counts[index]

    def lines():
        return list(paints[min(step[0], len(paints) - 1)])

    def is_alive():
        return alive_flags[min(step[0], len(alive_flags) - 1)]

    return pump, lines, is_alive, now


class Readiness(unittest.TestCase):
    def test_visible_while_alive_returns_progress(self):
        pump, lines, is_alive = scripted(
            [["boot"], ["menu Saved"]], [True], [12, 0])
        evidence = wait_for_text(pump, lines, is_alive, "Saved",
                                 budget_s=2.0)
        self.assertEqual(evidence["text"], "Saved")
        self.assertGreaterEqual(evidence["bytes_seen"], 12)
        self.assertGreaterEqual(evidence["elapsed_s"], 0.0)

    def test_frozen_child_reports_no_repaint(self):
        pump, lines, is_alive = scripted(
            [["boot"]], [True], [64, 64, 64, 64])
        with self.assertRaises(ReadinessError) as ctx:
            wait_for_text(pump, lines, is_alive, "Saved", budget_s=0.2)
        self.assertIn("repaint", str(ctx.exception))
        self.assertGreater(ctx.exception.evidence["bytes_seen"], 0)

    def test_silent_child_reports_no_output(self):
        pump, lines, is_alive = scripted(
            [["boot"]], [True], [0])
        with self.assertRaises(ReadinessError) as ctx:
            wait_for_text(pump, lines, is_alive, "Saved", budget_s=0.2)
        self.assertIn("output", str(ctx.exception))
        self.assertEqual(ctx.exception.evidence["bytes_seen"], 0)

    def test_dead_child_with_old_screen_refused(self):
        pump, lines, is_alive = scripted(
            [["menu Saved"]], [False], [0])
        with self.assertRaises(ReadinessError) as ctx:
            wait_for_text(pump, lines, is_alive, "Saved", budget_s=2.0)
        self.assertIn("died", str(ctx.exception))

    def test_child_dying_during_wait_refused(self):
        pump, lines, is_alive = scripted(
            [["boot"], ["boot"]], [True, True, False], [8, 8, 0])
        with self.assertRaises(ReadinessError) as ctx:
            wait_for_text(pump, lines, is_alive, "Saved", budget_s=2.0)
        self.assertIn("died", str(ctx.exception))

    def test_partial_marker_insufficient_then_ready(self):
        pump, lines, is_alive = scripted(
            [["contr"], ["controls.c"]], [True], [5, 5])
        evidence = wait_for_text(pump, lines, is_alive, "controls.c",
                                 budget_s=2.0)
        self.assertEqual(evidence["text"], "controls.c")

    def test_settle_quiet_returns_fast(self):
        pump, lines, is_alive = scripted(
            [["steady"]], [True], [4, 0, 0])
        evidence = settle_quiet(pump, lines, is_alive, quiet_s=0.05,
                                budget_s=2.0)
        self.assertLess(evidence["elapsed_s"], 1.0)

    def test_settle_never_quiet_times_out(self):
        paints = [["frame %d" % step] for step in range(50)]
        pump, lines, is_alive = scripted(
            paints, [True], [4] * 50)
        with self.assertRaises(ReadinessError) as ctx:
            settle_quiet(pump, lines, is_alive, quiet_s=10.0,
                         budget_s=0.2)
        self.assertIn("quiet", str(ctx.exception))

    def test_settle_child_death_refused(self):
        pump, lines, is_alive = scripted(
            [["steady"]], [True, False], [4, 0])
        with self.assertRaises(ReadinessError) as ctx:
            settle_quiet(pump, lines, is_alive, quiet_s=0.05,
                         budget_s=2.0)
        self.assertIn("died", str(ctx.exception))

    def test_until_predicate_success(self):
        pump, lines, is_alive = scripted(
            [["boot"], ["ready"]], [True], [6, 0])
        evidence = wait_until(lambda current: current == ["ready"],
                              pump, lines, is_alive, 2.0, label="ready")
        self.assertGreaterEqual(evidence["bytes_seen"], 6)
        self.assertGreaterEqual(evidence["elapsed_s"], 0.0)

    def test_until_dead_refused_stale_predicate(self):
        pump, lines, is_alive = scripted(
            [["ready"]], [False], [0])
        with self.assertRaises(ReadinessError) as ctx:
            wait_until(lambda current: True, pump, lines, is_alive,
                       2.0, label="ready")
        self.assertIn("died", str(ctx.exception))

    def test_until_allows_expected_exit(self):
        pump, lines, is_alive = scripted(
            [["boot"]], [True, True, False], [4, 4, 0])
        evidence = wait_until(lambda current: not is_alive(), pump,
                              lines, is_alive, 2.0, require_alive=False,
                              label="exit")
        self.assertGreaterEqual(evidence["bytes_seen"], 8)

    def test_until_timeout_names_label(self):
        pump, lines, is_alive = scripted(
            [["boot"]], [True], [3])
        with self.assertRaises(ReadinessError) as ctx:
            wait_until(lambda current: False, pump, lines, is_alive,
                       0.2, label="single circle")
        self.assertIn("single circle", str(ctx.exception))

    def test_complete_chrome_missing_alpha_refused(self):
        pump, lines, is_alive = scripted(
            [["┌[●] controls.c ─┐"],
             ["┌[●] controls.c ─┐", "INS Saved"]], [True], [8, 8])
        with self.assertRaises(ReadinessError) as ctx:
            wait_for_text(pump, lines, is_alive, "alpha", budget_s=0.2)
        self.assertIn("alpha", str(ctx.exception))
        self.assertGreater(ctx.exception.evidence["bytes_seen"], 0)

    def test_until_late_predicate_refused_after_budget(self):
        pump, lines, is_alive, now = clocked(
            [["boot"], ["ready"]], [True], 5.0, [4])
        with mock.patch("time.monotonic", lambda: now[0]):
            with self.assertRaises(ReadinessError) as ctx:
                wait_until(lambda current: current == ["ready"],
                           pump, lines, is_alive, 2.0, label="ready")
        self.assertIn("ready", str(ctx.exception))

    def test_until_timely_predicate_accepted(self):
        pump, lines, is_alive, now = clocked(
            [["boot"], ["ready"]], [True], 0.5, [4])
        with mock.patch("time.monotonic", lambda: now[0]):
            evidence = wait_until(
                lambda current: current == ["ready"], pump, lines,
                is_alive, 2.0, label="ready")
        self.assertEqual(evidence["bytes_seen"], 4)

    def test_text_late_marker_refused_after_budget(self):
        pump, lines, is_alive, now = clocked(
            [["boot"], ["menu ready"]], [True], 5.0, [4])
        with mock.patch("time.monotonic", lambda: now[0]):
            with self.assertRaises(ReadinessError) as ctx:
                wait_for_text(pump, lines, is_alive, "ready",
                              budget_s=2.0)
        self.assertIn("ready", str(ctx.exception))

    def test_text_timely_marker_accepted(self):
        pump, lines, is_alive, now = clocked(
            [["boot"], ["menu ready"]], [True], 0.5, [4])
        with mock.patch("time.monotonic", lambda: now[0]):
            evidence = wait_for_text(pump, lines, is_alive, "ready",
                                     budget_s=2.0)
        self.assertEqual(evidence["text"], "ready")
        self.assertEqual(evidence["bytes_seen"], 4)

    def test_settle_late_quiet_refused_after_budget(self):
        pump, lines, is_alive, now = clocked(
            [["steady"]], [True], 5.0, [0])
        with mock.patch("time.monotonic", lambda: now[0]):
            with self.assertRaises(ReadinessError) as ctx:
                settle_quiet(pump, lines, is_alive, quiet_s=4.0,
                             budget_s=2.0)
        self.assertIn("quiet", str(ctx.exception))

    def test_settle_quiet_refused_when_child_dies(self):
        pump, lines, is_alive, now = clocked(
            [["steady"]], [True, False], 0.0, [0])
        with self.assertRaises(ReadinessError) as ctx:
            settle_quiet(pump, lines, is_alive, quiet_s=0.0,
                         budget_s=2.0)
        self.assertIn("died", str(ctx.exception))

    def test_windows_incomplete_front_header_keeps_waiting(self):
        from readiness import wait_for_windows
        paints = [["boot"],
                  ["┌[●] controls.c ───┐",
                   "╔[●] controls.c ═══",
                   "alpha",
                   "INS Saved"]]
        pump, lines, is_alive = scripted(paints, [True], [8, 8])
        with self.assertRaises(ReadinessError) as ctx:
            wait_for_windows(pump, lines, is_alive, "controls.c", 2,
                             budget_s=0.2)
        self.assertIn("controls.c", str(ctx.exception))

    def test_windows_completed_two_headers_return_anchors(self):
        from readiness import wait_for_windows
        paints = [["boot"],
                  ["┌[●] controls.c ───┐",
                   "╔[●] controls.c ═══",
                   "alpha"],
                  ["┌[●] controls.c ───┐",
                   "╔[●] controls.c ═══╗",
                   "alpha"]]
        pump, lines, is_alive = scripted(paints, [True], [8, 8, 8])
        evidence = wait_for_windows(pump, lines, is_alive, "controls.c",
                                    2, budget_s=2.0)
        self.assertEqual(evidence["count_seen"], 2)
        self.assertGreaterEqual(evidence["bytes_seen"], 16)
        self.assertGreaterEqual(evidence["elapsed_s"], 0.0)

    def test_windows_child_death_refused(self):
        from readiness import wait_for_windows
        pump, lines, is_alive = scripted(
            [["┌[●] controls.c ───┐"]], [True, False], [8, 0])
        with self.assertRaises(ReadinessError) as ctx:
            wait_for_windows(pump, lines, is_alive, "controls.c", 2,
                             budget_s=2.0)
        self.assertIn("died", str(ctx.exception))

    def test_text_initial_visible_after_budget_refused(self):
        now = [0.0]

        def lines():
            now[0] += 5.0
            return ["menu ready"]

        with mock.patch("time.monotonic", lambda: now[0]):
            with self.assertRaises(ReadinessError) as ctx:
                wait_for_text(lambda: 0, lines, lambda: True, "ready",
                              budget_s=2.0)
        self.assertIn("ready", str(ctx.exception))

    def test_text_initial_visible_within_budget_accepted(self):
        now = [0.0]

        def lines():
            now[0] += 0.5
            return ["menu ready"]

        with mock.patch("time.monotonic", lambda: now[0]):
            evidence = wait_for_text(lambda: 0, lines, lambda: True,
                                     "ready", budget_s=2.0)
        self.assertEqual(evidence["text"], "ready")

    def test_windows_initial_enough_after_budget_refused(self):
        from readiness import wait_for_windows
        now = [0.0]
        paint = ["┌[●] controls.c ───┐", "╔[●] controls.c ═══╗"]

        def lines():
            now[0] += 5.0
            return list(paint)

        with mock.patch("time.monotonic", lambda: now[0]):
            with self.assertRaises(ReadinessError) as ctx:
                wait_for_windows(lambda: 0, lines, lambda: True,
                                 "controls.c", 2, budget_s=2.0)
        self.assertIn("controls.c", str(ctx.exception))

    def test_windows_initial_enough_within_budget_accepted(self):
        from readiness import wait_for_windows
        now = [0.0]
        paint = ["┌[●] controls.c ───┐", "╔[●] controls.c ═══╗"]

        def lines():
            now[0] += 0.5
            return list(paint)

        with mock.patch("time.monotonic", lambda: now[0]):
            evidence = wait_for_windows(lambda: 0, lines, lambda: True,
                                        "controls.c", 2, budget_s=2.0)
        self.assertEqual(evidence["count_seen"], 2)

    def test_until_death_during_lines_refused(self):
        state = {"reads": 0}

        def lines():
            state["reads"] += 1
            return ["ready"]

        def is_alive():
            return state["reads"] == 0

        with self.assertRaises(ReadinessError) as ctx:
            wait_until(lambda current: current == ["ready"], lambda: 0,
                       lines, is_alive, 2.0, label="ready")
        self.assertIn("died", str(ctx.exception))

    def test_until_true_predicate_alive_accepted(self):
        pump, lines, is_alive = scripted([["ready"]], [True], [0])
        evidence = wait_until(lambda current: current == ["ready"],
                              pump, lines, is_alive, 2.0, label="ready")
        self.assertEqual(evidence["bytes_seen"], 0)

    def test_empty_text_rejected(self):
        pump, lines, is_alive = scripted([["boot"]], [True], [0])
        with self.assertRaises(ValueError):
            wait_for_text(pump, lines, is_alive, "", budget_s=1.0)


if __name__ == "__main__":
    unittest.main()
