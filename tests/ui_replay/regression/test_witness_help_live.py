#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Live Help-witness acceptance (lane A, A09 U2, plan section C).

One real borland_editor through the
production path — actual Replay, real
PTY/VT, original real clocks (never
patched): witness at 299x81, resize to
281x82 and witness, resize to 305x85
and witness with scroll. Each proof is
bounded by budget 10s. Adoption is
asserted exclusively from the
witness-recorded geometry_evidence()
['app'] and the returned isolated
verdict; window IDs follow the live
sample's accounting measured 2026-10-23
(single-view launch opens Help as
window 6, +3 per subsequent open over
opens so far — the witness itself still
derives, never assumes), accepted_step
must not advance implicitly, and fixture
bytes stay unchanged. Strict owned
cleanup: close evidence is captured
pre-fallback, the child is always
reaped, and a failing predicate retains
a failure bundle. Runs only through
Make with --build/--library. The
synthetic negative cases remain the
paired basis; no Turbo/Emacs/platform
claims here.
"""
import argparse
import sys
import tempfile
import time
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE / "regression"))

import test_window_replay as twr

ARGS = None
ORIGINAL = b"alpha\r\n"


def _settle(replay, seconds=6.0):
    """Bounded wall-clock pump drain before an F1 probe.

    The fresh or freshly-resized sample answers Help 1.8-6.5s
    after the transition (measured 2026-10-23, lane stack), past
    the frozen 1s paint slice; pumping brings the answer under
    1s so the frozen retry contract stays meaningful. Six
    seconds keeps that margin under aggregate host load, where
    a three-second drain still missed the slice. Wall-clock
    bounded: pumps return as fast as the transition stream
    arrives.
    """
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        replay.pump()


class WitnessHelpLive(unittest.TestCase):
    def _adopt(self, replay, cols, rows, **kwargs):
        opens_before = replay._help_opens
        verdict = replay.witness_help(
            cols, rows, budget_s=10, **kwargs)
        opens = verdict["opens"]
        self.assertTrue(verdict["adopted"])
        self.assertTrue(1 <= opens <= 3)
        self.assertEqual(
            verdict["window_number"],
            6 + 3 * (opens_before + opens - 1))
        self.assertEqual(
            replay._help_opens, opens_before + opens)
        self.assertEqual(
            sorted(verdict.keys()),
            ["adopted", "cup_count", "elapsed_s", "opens",
             "window_number"])
        self.assertGreaterEqual(verdict["elapsed_s"], 0)
        self.assertLessEqual(verdict["elapsed_s"], 10)
        self.assertGreaterEqual(verdict["cup_count"], 1)
        app = replay.geometry_evidence()["app"]
        self.assertEqual(
            sorted(app.keys()),
            ["available", "dimensions", "probe",
             "verdict"])
        self.assertTrue(app["available"])
        self.assertEqual(
            app["dimensions"], {"cols": cols, "rows": rows})
        probe = app["probe"]
        self.assertEqual(
            sorted(probe.keys()),
            ["input_bytes", "input_first_seq",
             "input_last_seq", "response_end_offset",
             "response_start_offset"])
        self.assertGreater(probe["input_bytes"], 0)
        self.assertGreaterEqual(
            probe["input_last_seq"], probe["input_first_seq"])
        self.assertGreater(
            probe["response_end_offset"],
            probe["response_start_offset"])
        self.assertEqual(app["verdict"], verdict)
        self.assertIsNone(replay.accepted_step)
        return verdict

    def test_borland_editor_witness_resize_scroll(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-witness-live-") as directory:
            path = Path(directory) / "controls.c"
            path.write_bytes(ORIGINAL)
            replay = twr.Replay("borland_editor", path)
            current = {"phase": "witness", "step": 0,
                       "predicate": "witness adopts 299x81"}
            replay.current = current
            try:
                _settle(replay)
                self._adopt(replay, 299, 81)
                before = replay.geometry_evidence()["app"]
                current.update(
                    step=1,
                    predicate="resize keeps app facts 281x82")
                receipt = replay.resize(281, 82)
                self.assertEqual(
                    receipt["requested"],
                    {"cols": 281, "rows": 82})
                self.assertEqual(
                    replay.geometry_evidence()["app"], before)
                self.assertIsNone(replay.accepted_step)
                _settle(replay)
                current.update(
                    step=2,
                    predicate="witness adopts 281x82")
                self._adopt(replay, 281, 82)
                current.update(
                    step=3,
                    predicate="resize keeps app facts 305x85")
                receipt = replay.resize(305, 85)
                self.assertEqual(
                    receipt["requested"],
                    {"cols": 305, "rows": 85})
                self.assertIsNone(replay.accepted_step)
                _settle(replay)
                current.update(
                    step=4, predicate="scroll witness 305x85")
                last = self._adopt(
                    replay, 305, 85, scroll=True)
                opens = last["opens"]
                last["opens"] = 99
                last["adopted"] = False
                fresh = replay.geometry_evidence()["app"]
                self.assertEqual(
                    fresh["verdict"]["opens"], opens)
                self.assertTrue(fresh["verdict"]["adopted"])
                current.update(
                    step=5, predicate="close reaps owned child")
                evidence = replay.close()
                replay = None
            except Exception:
                replay.write_failure_bundle(
                    twr.bundle_root(),
                    twr.bundle_tag(
                        "witness-help-live", "borland_editor"),
                    **current)
                raise
            finally:
                if replay is not None:
                    replay.close()
            self.assertEqual(path.read_bytes(), ORIGINAL)
            self.assertEqual(
                evidence["cleanup"]["descendant_coverage"],
                "initial-group-only")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--build", required=True)
    parser.add_argument("--library", required=True)
    parser.add_argument("--bundle-dir", default=None)
    ARGS, rest = parser.parse_known_args()
    twr.ARGS = ARGS
    unittest.main(argv=[__file__, *rest])
