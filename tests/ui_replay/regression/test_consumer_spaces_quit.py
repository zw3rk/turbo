#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Spaced fixture and early quit pair (lane A, A11 slice 3).

Additive A11 replay coverage: a spaced fixture name flows
through the lower entry with intact list argv, an exact
spaced file map, and real title resolution against an
owned screen paint; and a child that quits right after
the first drag raises its original ReadinessError with a
finalized bundle pinning last accepted step 0. Lower
entry only: no completion, live, or full-provenance
claim. Old tests and fixtures stay untouched.
"""
import hashlib
import json
import sys
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE))

from consumer_v1 import consume_window_controls
from readiness import ReadinessError
from targets import count_windows, resolve_window
import test_window_replay as twr
from test_scenario_v1 import encode, golden_document

ALPHA = b"alpha\r\n"
ALPHA_HEX = "616c7068610d0a"
SPACED = "my controls.c"

CLEAN_CLEANUP = {"signal": None, "reaped": True,
                 "group_alive": False,
                 "within_budget": True, "elapsed_s": 0.01,
                 "descendant_coverage": "initial-group-only",
                 "teardown_error": None}
CLEAN_CLOSE = {"within_budget": True, "budget_s": 5.0,
               "elapsed_s": 0.01}


class _GapSession:
    """Stub session exiting after a fixed input count."""

    def __init__(self, cleanup, close, exit_after=None):
        self.written = []
        self._cleanup = dict(cleanup)
        self._close = dict(close)
        self._exit_after = exit_after
        self.closed = False
        self.close_calls = 0

    def write(self, payload):
        self.written.append(bytes(payload))

    def pump(self, timeout=0.0):
        return None

    def records(self):
        return {"records": []}

    def poll(self):
        if self._exit_after is not None \
                and len(self.written) >= self._exit_after:
            return 0
        return None

    def close(self):
        self.close_calls += 1
        self.closed = True
        return {"cleanup": dict(self._cleanup),
                "close": dict(self._close)}


class _GapScreen:
    """Stub screen with an owned preset paint."""

    def __init__(self, paint, library, rows, cols, cap):
        self._paint = paint
        self.args = (library, rows, cols, cap)
        self.closed = False
        self.close_calls = 0

    def lines(self):
        return list(self._paint)

    def feed(self, chunk):
        pass

    def close(self):
        self.close_calls += 1
        self.closed = True


def _make_spawn(session, calls):
    def spawn(argv, cols=0, rows=0, env=None, budgets=None):
        calls.append([str(part) for part in argv])
        return session
    return spawn


def _make_screens(paint, screens):
    def factory(library, rows, cols, cap):
        screen = _GapScreen(paint, library, rows, cols,
                            cap)
        screens.append(screen)
        return screen
    return factory


def _plant_build(parent):
    build = Path(parent) / "build"
    build.mkdir()
    path = build / "borland_editor"
    path.write_bytes(b"binary")
    digest = hashlib.sha256(b"binary").hexdigest()
    receipt = {"app": "borland_editor",
               "binary": {"sha256": digest}}
    return build, receipt


def _consume(raw, parent, build, receipt, session,
             screens, calls, driver, paint):
    return consume_window_controls(
        raw, receipt, run_parent=parent,
        build_dir=str(build), library="stub",
        bundle_dir=str(Path(parent) / "bundles"),
        spawn=_make_spawn(session, calls),
        screen_factory=_make_screens(paint, screens),
        driver=driver)


def _launch_paint():
    # Re-pinned for the single-view launch reconciliation, I07:
    # launch paints one view; the driver's two-view setup write
    # follows.
    lines = [""] * 81
    border = "  ┌─ controls.c [●] ─┐"
    lines[6] = border
    lines[20] = "alpha"
    lines[80] = "  INS  Saved"
    return lines


class SpacedFixtureReplay(unittest.TestCase):
    def test_spaced_name_flows_through_lower_entry(self):
        paint = [""] * 81
        paint[14] = ("  ┌─ my controls.c "
                     "[●] ─┐")
        raw = encode(golden_document(
            fixture={"name": SPACED, "byte_len": 7,
                     "data_hex": ALPHA_HEX}))
        with tempfile.TemporaryDirectory(
                prefix="timui-spaces-quit-") as parent:
            build, receipt = _plant_build(parent)
            session = _GapSession(CLEAN_CLEANUP,
                                  CLEAN_CLOSE)
            screens = []
            calls = []
            seen = {}

            def resolving(replay, check, bundle_dir, tag):
                lines = replay.screen()
                seen["found"] = resolve_window(
                    lines, {"title": SPACED,
                            "which": "last"})
                seen["count"] = count_windows(lines,
                                              SPACED)
                replay.accepted_step = 8

            result = _consume(raw, parent, build, receipt,
                              session, screens, calls,
                              resolving, paint)
            self.assertEqual(result["files"], {SPACED: ALPHA})
            self.assertEqual(result["accepted_step"], 8)
            self.assertFalse(result["reaped"])
            self.assertIsNone(result["exit_status"])
            self.assertEqual(len(calls), 1)
            self.assertEqual(len(calls[0]), 2)
            self.assertTrue(all(isinstance(part, str)
                                for part in calls[0]))
            self.assertTrue(calls[0][0].endswith(
                "borland_editor"))
            self.assertTrue(calls[0][1].endswith(SPACED))
            self.assertEqual(seen["found"],
                             {"close": (20, 14),
                              "title": (11, 14), "row": 14})
            self.assertEqual(seen["count"], 1)
            self.assertTrue(session.closed)
            self.assertTrue(screens[0].closed)
            run_dirs = [entry
                        for entry in Path(parent).iterdir()
                        if entry.name not in ("build",
                                              "bundles")]
            self.assertEqual(len(run_dirs), 1)
            self.assertEqual(
                (run_dirs[0] / SPACED).read_bytes(), ALPHA)


class EarlyQuitMidRun(unittest.TestCase):
    def test_quit_after_first_drag_writes_bundle(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-spaces-quit-") as parent:
            build, receipt = _plant_build(parent)
            session = _GapSession(CLEAN_CLEANUP,
                                  CLEAN_CLOSE, exit_after=1)
            screens = []
            calls = []
            digest = hashlib.sha256(b"binary").hexdigest()
            saved_args = twr.ARGS
            twr.ARGS = None
            try:
                with self.assertRaisesRegex(
                        ReadinessError, "child died"):
                    _consume(encode(golden_document()),
                             parent, build, receipt,
                             session, screens, calls, None,
                             _launch_paint())
                after_args = twr.ARGS
            finally:
                twr.ARGS = saved_args
            self.assertIsNone(after_args)
            self.assertEqual(len(session.written), 1)
            self.assertTrue(session.closed)
            self.assertEqual(session.close_calls, 1)
            self.assertEqual(len(screens), 1)
            self.assertTrue(screens[0].closed)
            self.assertEqual(screens[0].close_calls, 1)
            tags = list((Path(parent) / "bundles").iterdir())
            self.assertEqual(len(tags), 1)
            bundle = tags[0] / "bundle"
            manifest = json.loads(
                (bundle / "manifest.json").read_text())
            self.assertEqual(manifest["stage"], "final")
            # Re-pinned for the single-view launch reconciliation,
            # I07: with exit_after=1 the setup write is the first
            # write, so the child dies before step-0 acceptance.
            self.assertIsNone(
                manifest["last_accepted_step"])
            self.assertEqual(
                manifest["stage2"]["child_state"], "exited")
            self.assertEqual(
                manifest["stage2"]["exit_status"], 0)
            self.assertEqual(
                manifest["provenance"]["binary_sha256"],
                digest)
            self.assertEqual(
                (bundle / "fixtures"
                 / "controls.c").read_bytes(), ALPHA)
            run_dirs = [entry
                        for entry in Path(parent).iterdir()
                        if entry.name not in ("build",
                                              "bundles")]
            self.assertEqual(len(run_dirs), 1)
            self.assertEqual(
                (run_dirs[0] / "controls.c").read_bytes(),
                ALPHA)


if __name__ == "__main__":
    unittest.main()
