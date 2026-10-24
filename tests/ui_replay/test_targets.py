#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Painted target resolution tests (lane A, A05).

Resolves semantic window/control targets against current screen lines.
Coordinates are 0-based (col, row) cells; the encoder converts to wire
format. Missing or ambiguous targets are rejected, never guessed.
"""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from targets import TargetError, resolve


def sample_lines():
    return [
        "┌[●] borland_editor ─────────────────────┐",
        "│alpha                                   │",
        "└────────────────────────────────────────┘",
        "┌[●] controls.c ─────────────────────────┐",
        "│beta                                    │",
        "└────────────────────────────────────────┘",
    ]


class Targets(unittest.TestCase):
    def test_close_first(self):
        self.assertEqual(
            resolve(sample_lines(), {"control": "close", "which": "first"}),
            (2, 0))

    def test_close_last(self):
        self.assertEqual(
            resolve(sample_lines(), {"control": "close", "which": "last"}),
            (2, 3))

    def test_title_center(self):
        lines = sample_lines()
        row = 3
        expect = lines[row].index("controls.c") + len("controls.c") // 2
        self.assertEqual(
            resolve(lines, {"control": "title", "text": "controls.c"}),
            (expect, row))

    def test_missing_close_rejected(self):
        with self.assertRaises(TargetError) as ctx:
            resolve(["plain", "lines"], {"control": "close",
                                        "which": "first"})
        self.assertIn("close", str(ctx.exception))

    def test_missing_title_rejected(self):
        with self.assertRaises(TargetError) as ctx:
            resolve(sample_lines(), {"control": "title", "text": "absent.c"})
        self.assertIn("absent.c", str(ctx.exception))

    def test_ambiguous_title_rejected(self):
        lines = ["xx dup.c yy", "zz dup.c ww"]
        with self.assertRaises(TargetError) as ctx:
            resolve(lines, {"control": "title", "text": "dup.c"})
        self.assertIn("ambiguous", str(ctx.exception))

    def test_ambiguous_title_disambiguated(self):
        lines = ["xx dup.c yy", "zz dup.c ww"]
        first = resolve(lines, {"control": "title", "text": "dup.c",
                                "which": "first"})
        last = resolve(lines, {"control": "title", "text": "dup.c",
                               "which": "last"})
        self.assertEqual((first[1], last[1]), (0, 1))

    def test_unknown_control_rejected(self):
        with self.assertRaises(TargetError):
            resolve(sample_lines(), {"control": "scrollbar"})

    def test_malformed_target_rejected(self):
        for target in ({"which": "first"},
                       {"control": "close", "which": "middle"},
                       {"control": "title"},
                       "close"):
            with self.subTest(target=target):
                with self.assertRaises(TargetError):
                    resolve(sample_lines(), target)

    def test_same_row_close_marks_enumerated(self):
        lines = ["[●] one [●] two"]
        first = resolve(lines, {"control": "close", "which": "first"})
        last = resolve(lines, {"control": "close", "which": "last"})
        self.assertEqual(first, (1, 0))
        self.assertEqual(last, (9, 0))

    def test_same_row_duplicate_title_ambiguous(self):
        with self.assertRaises(TargetError) as ctx:
            resolve(["dup.c xx dup.c"], {"control": "title",
                                         "text": "dup.c"})
        self.assertIn("ambiguous", str(ctx.exception))

    def test_same_row_duplicate_title_disambiguated(self):
        lines = ["dup.c xx dup.c"]
        first = resolve(lines, {"control": "title", "text": "dup.c",
                                "which": "first"})
        last = resolve(lines, {"control": "title", "text": "dup.c",
                               "which": "last"})
        self.assertNotEqual(first, last)
        self.assertEqual((first[1], last[1]), (0, 0))

    def test_close_anchored_to_title(self):
        self.assertEqual(
            resolve(sample_lines(), {"control": "close",
                                     "text": "borland_editor"}),
            (2, 0))
        self.assertEqual(
            resolve(sample_lines(), {"control": "close",
                                     "text": "controls.c"}),
            (2, 3))

    def test_close_anchor_missing_rejected(self):
        with self.assertRaises(TargetError) as ctx:
            resolve(sample_lines(), {"control": "close",
                                     "text": "absent.c"})
        self.assertIn("absent.c", str(ctx.exception))

    def test_close_anchor_ambiguous_rejected(self):
        lines = ["┌[●] dup.c ──┐", "┌[●] dup.c ──┐"]
        with self.assertRaises(TargetError) as ctx:
            resolve(lines, {"control": "close", "text": "dup.c"})
        self.assertIn("ambiguous", str(ctx.exception))

    def test_close_anchor_disambiguated(self):
        lines = ["┌[●] dup.c ──┐", "┌[●] dup.c ──┐"]
        first = resolve(lines, {"control": "close", "text": "dup.c",
                                "which": "first"})
        last = resolve(lines, {"control": "close", "text": "dup.c",
                               "which": "last"})
        self.assertEqual((first[1], last[1]), (0, 1))

    def test_track_same_cell(self):
        from targets import track
        cell, status = track(sample_lines(), sample_lines(),
                             {"control": "close", "text": "controls.c"})
        self.assertEqual((cell, status), ((2, 3), "same"))

    def test_track_relocated_resolution(self):
        from targets import track
        before = ["┌[●] controls.c ──┐", "│x│"]
        after = ["│x│", "┌[●] controls.c ──┐"]
        cell, status = track(before, after, {"control": "close",
                                             "text": "controls.c"})
        self.assertEqual((cell, status), ((2, 1), "relocated"))

    def test_track_unresolved_after_repaint(self):
        from targets import track
        before = sample_lines()
        after = [line for line in before if "controls.c" not in line
                 or "[●]" not in line]
        cell, status = track(before, after, {"control": "close",
                                             "text": "controls.c"})
        # Unresolved means the anchor no longer paints here; that is
        # closed, hidden, occluded or repainted — text alone cannot say.
        self.assertEqual((cell, status), (None, "unresolved"))

    def test_track_missing_before_rejected(self):
        from targets import track
        with self.assertRaises(TargetError):
            track(["plain"], sample_lines(), {"control": "close",
                                              "text": "controls.c"})

    def test_window_close_top_border(self):
        from targets import resolve_window
        found = resolve_window(sample_lines(), {"title": "controls.c"})
        self.assertEqual(found["close"], (2, 3))
        self.assertEqual(found["row"], 3)
        expect = sample_lines()[3].index("controls.c") + len("controls.c") // 2
        self.assertEqual(found["title"], (expect, 3))

    def test_window_lookalike_body_refused(self):
        from targets import resolve_window
        lines = ["│ see [●] controls.c note │",
                 "plain controls.c and [●] here"]
        with self.assertRaises(TargetError) as ctx:
            resolve_window(lines, {"title": "controls.c"})
        self.assertIn("controls.c", str(ctx.exception))

    def test_window_adjacent_titles_scoped(self):
        from targets import resolve_window
        lines = ["┌[●] a.c ───┐┌[●] b.c ───┐"]
        first = resolve_window(lines, {"title": "a.c"})
        second = resolve_window(lines, {"title": "b.c"})
        self.assertEqual(first["close"], (2, 0))
        self.assertEqual(second["close"], (15, 0))
        with self.assertRaises(TargetError):
            resolve_window(lines, {"title": "c.c"})

    def test_window_ambiguous_duplicate_refused(self):
        from targets import resolve_window
        lines = ["┌[●] dup.c ──┐", "┌[●] dup.c ──┐"]
        with self.assertRaises(TargetError) as ctx:
            resolve_window(lines, {"title": "dup.c"})
        self.assertIn("ambiguous", str(ctx.exception))
        first = resolve_window(lines, {"title": "dup.c", "which": "first"})
        last = resolve_window(lines, {"title": "dup.c", "which": "last"})
        self.assertEqual((first["row"], last["row"]), (0, 1))

    def test_window_resolves_after_movement(self):
        from targets import resolve_window
        before = ["┌[●] controls.c ──┐", "│x│", "│y│"]
        after = ["│x│", "│y│", "┌[●] controls.c ──┐"]
        self.assertEqual(resolve_window(before, {"title": "controls.c"})
                         ["close"], (2, 0))
        self.assertEqual(resolve_window(after, {"title": "controls.c"})
                         ["close"], (2, 2))

    def test_window_partial_border_refused(self):
        from targets import resolve_window
        with self.assertRaises(TargetError):
            resolve_window(["┌[●] controls.c ───"], {"title": "controls.c"})

    def test_window_nested_open_outer_refused(self):
        from targets import resolve_window
        lines = ["┌ a.c ─── ┌[●] b.c ───┐"]
        with self.assertRaises(TargetError) as ctx:
            resolve_window(lines, {"title": "a.c"})
        self.assertIn("a.c", str(ctx.exception))

    def test_window_nested_open_inner_explicit(self):
        from targets import resolve_window
        lines = ["┌ a.c ─── ┌[●] b.c ───┐"]
        found = resolve_window(lines, {"title": "b.c"})
        self.assertEqual(found["close"], (12, 0))

    def test_window_focused_double_border_resolves(self):
        from targets import resolve_window
        found = resolve_window(["╔[●] a.c ═══╗"], {"title": "a.c"})
        self.assertEqual(found["close"], (2, 0))
        self.assertEqual(found["title"], (6, 0))
        self.assertEqual(found["row"], 0)

    def test_window_inactive_single_alongside_double(self):
        from targets import resolve_window
        lines = ["┌[●] a.c ───┐", "╔[●] b.c ═══╗"]
        found = resolve_window(lines, {"title": "a.c"})
        self.assertEqual(found["close"], (2, 0))
        self.assertEqual(found["row"], 0)
        found = resolve_window(lines, {"title": "b.c"})
        self.assertEqual(found["close"], (2, 1))
        self.assertEqual(found["row"], 1)

    def test_window_known_screenshot_last_prefers_focused(self):
        from targets import resolve_window
        single = "┌" + " " * 20 + "[●] controls.c ────────┐"
        double = "╔" + " " * 20 + "[●] controls.c ════════╗"
        lines = ["", single, "", double]
        found = resolve_window(lines, {"title": "controls.c",
                                       "which": "last"})
        self.assertEqual(found["close"], (22, 3))
        self.assertEqual(found["row"], 3)
        found = resolve_window(lines, {"title": "controls.c",
                                       "which": "first"})
        self.assertEqual(found["close"], (22, 1))
        self.assertEqual(found["row"], 1)

    def test_window_nested_open_across_styles_refused(self):
        from targets import resolve_window
        lines = ["┌ a.c ─── ╔[●] b.c ───┐"]
        with self.assertRaises(TargetError) as ctx:
            resolve_window(lines, {"title": "a.c"})
        self.assertIn("a.c", str(ctx.exception))

    def test_window_nested_open_inner_double_explicit(self):
        from targets import resolve_window
        lines = ["┌ a.c ─── ╔[●] b.c ═══╗"]
        found = resolve_window(lines, {"title": "b.c"})
        self.assertEqual(found["close"], (12, 0))
        self.assertEqual(found["title"], (16, 0))
        with self.assertRaises(TargetError) as ctx:
            resolve_window(lines, {"title": "a.c"})
        self.assertIn("a.c", str(ctx.exception))

    def test_window_mismatched_style_refused(self):
        from targets import resolve_window
        with self.assertRaises(TargetError):
            resolve_window(["╔[●] a.c ───┐"], {"title": "a.c"})
        with self.assertRaises(TargetError):
            resolve_window(["┌[●] b.c ═══╗"], {"title": "b.c"})

    def test_window_partial_double_border_never_matches(self):
        from targets import resolve_window
        with self.assertRaises(TargetError):
            resolve_window(["╔[●] controls.c ═══"],
                           {"title": "controls.c"})

    def test_count_windows_counts_both_styles(self):
        from targets import count_windows
        lines = ["┌[●] a.c ───┐", "╔[●] a.c ═══╗"]
        self.assertEqual(count_windows(lines, "a.c"), 2)

    def test_count_windows_ignores_partial_and_body(self):
        from targets import count_windows
        lines = ["╔[●] a.c ═══", "a.c without border", "┌[●] a.c ───┐"]
        self.assertEqual(count_windows(lines, "a.c"), 1)
        self.assertEqual(count_windows(lines, "missing.c"), 0)

    def test_window_malformed_spec_rejected(self):
        from targets import resolve_window
        for spec in ({"which": "first"},
                     {"title": "controls.c", "which": "middle"},
                     {"title": ""},
                     "controls.c"):
            with self.subTest(spec=spec):
                with self.assertRaises(TargetError):
                    resolve_window(sample_lines(), spec)


if __name__ == "__main__":
    unittest.main()
