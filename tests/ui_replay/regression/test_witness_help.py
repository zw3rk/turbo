#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Synthetic witness_help guards (lane A, A09 U2).

RED-first contract for the narrow witness
method and dual-constructor state per root
3395d311 and the reconciled own plan. No
live app, encoder, Screen, or old-test
changes here; `witness_help` does not exist
yet, so every witness test fails until root
observes RED and GOes source.

Witness contract pinned here:
`witness_help(cols, rows, budget_s=10,
scroll=False)` proves fresh absence, a live
child, exact full paint, close with
disappearance while live, nonempty in-bounds
close-response CUPs, and live-after — then
makes ONE app-facts assignment. Semantic
proof refusals (unready, closed, dead)
raise ReadinessError; transport faults from
Replay.write/pump/owned session propagate
as the ORIGINAL SessionError object, never
wrapped; caller parameter problems raise
TypeError (types) or ValueError (ranges)
before any write. All failures preserve old
or unavailable facts. Both Replay and
Consumer initializers own opens 0 and the
EXACT two-key unavailable app object.
Returned verdicts and evidence are deep
copies. Retry: at most 3 opens per call,
each paint attempt waits at most
min(1.0, remaining/2), all phases share one
deadline, exhaustion forbids retry; attempt
k (1-based, instance-global) expects window
number 8+3*(k-1). Verdict opens counts this
call only. Disappearance means the Help
title is gone (a visible-but-wrong dialog
is not disappeared). Scroll-transition or
restore failure fails the call terminally
(no whole-attempt retry). These readings
are veto points at read-back.

Determinism: a shared synthetic clock is
patched into time.monotonic for every test
(the witness and readiness waits MUST read
time.monotonic for slices and deadlines —
pinned seam), and each stub pump advances
it by exactly 1/16 fake second — an exactly
representable binary fraction from an exact
epoch, so at-deadline ties never depend on
accumulated rounding. Timed paints anchor
to F1 WRITE timestamps recorded by the stub,
never to incidental read counts or wall
time. Assertions use outcomes, writes/IDs,
and deadline bounds: expiry paths reach
the overall deadline, and no write lands
past it plus one tick of expiry granularity.
Exact pump counts are deliberately NOT
pinned; the three-open cap uses synthetic
time without host waiting (it consumes
synthetic paint slices).

Standard paints come from the read-back-
approved test_help_oracles fixtures (single
source of literals); scrolled paints are
composed locally from the same pieces.
"""
import sys
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest import mock
import tempfile

HERE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE / "regression"))

import test_window_replay as twr
import test_help_oracles as toracles
from consumer_v1 import _ConsumerReplay
from encoding import encode_key
from pty_session import SessionError
from readiness import ReadinessError

F1 = encode_key("borland", "f1")
ESC = encode_key("borland", "esc")
# Scroll bytes cited to the input parser
# (csi_tilde 6; CSI 1;5H HOME+ctrl), the same
# source the encoder guards will pin. Tests
# hold literals so witness RED stays
# independent of the encoder landing.
PAGEDOWN = b"\x1b[6~"
CTRL_HOME = b"\x1b[1;5H"
CUP_OK = b"\x1b[10;20H"
CUP_OOB = b"\x1b[99;99H"
PAINT_BYTES = b"paint-bytes"
BELOW_FOLD = [
    "reserved; this sample has no debugger.",
    "Ctrl-F9 Run: unavailable in the editor.",
    "F11/F12 Undo/Redo are sample extensions.",
    "Reopen: File menu. Cancel compiler: Compile menu.",
]


# Exactly representable binary fraction: every
# pinned instant is an exact multiple, so
# at-deadline ties never depend on rounding.
_PUMP_DT = 1 / 16


class _FakeClock:
    """Synthetic monotonic clock, advanced by stub pumps."""

    def __init__(self):
        self.now = 1000.0

    def monotonic(self):
        return self.now

    def advance(self, seconds):
        self.now += seconds


class _StubSession:
    """Writes with gated response reads and death."""

    clock = None

    def __init__(self, responses=(), die_after_writes=None,
                 fail_writes=None, fail_pump=None):
        self._responses = list(responses)
        self._die_after = die_after_writes
        self._fail_writes = dict(fail_writes or {})
        self._fail_pump = fail_pump
        self.written = []
        self.write_times = []
        self._records = []
        self._stdout_len = 0
        self._closed = False

    def write(self, data):
        if self._closed:
            raise SessionError("session is closed")
        data = bytes(data)
        self.written.append(data)
        if _StubSession.clock is not None:
            self.write_times.append(_StubSession.clock.now)
        index = len(self.written)
        if index in self._fail_writes:
            raise self._fail_writes[index]
        if index <= len(self._responses):
            chunk = self._responses[index - 1]
            self._stdout_len += len(chunk)
            self._records.append({
                "kind": "read", "seq": len(self._records),
                "bytes_hex": chunk.hex(), "stream": "stdout",
                "output_offset": self._stdout_len})
        return len(data)

    def pump(self, timeout=0.0):
        if self._fail_pump is not None:
            raise self._fail_pump
        if _StubSession.clock is not None:
            _StubSession.clock.advance(_PUMP_DT)
        return 0

    def records(self):
        return {"records": list(self._records)}

    def poll(self):
        if self._closed:
            return 0
        if self._die_after is not None \
                and len(self.written) >= self._die_after:
            return 0
        return None

    def close(self):
        self._closed = True
        return {}


class _ScriptedScreen:
    """Paints from a (write_count, call_count) function."""

    def __init__(self, session, paint):
        self._session = session
        self._paint = paint
        self.calls = 0
        self.closed = False

    def feed(self, chunk):
        pass

    def lines(self):
        self.calls += 1
        return list(self._paint(len(self._session.written),
                                self.calls))

    def resize(self, rows, cols):
        raise AssertionError("witness must not resize")

    def close(self):
        self.closed = True


def _absent(rows):
    return [""] * rows


def _complete(cols, rows, x, y, number, thumbs=(1, 2)):
    return toracles._screen(
        cols, rows, x, y,
        toracles._dialog(number, set(thumbs)))


def _partial(cols, rows, x, y, number):
    dialog = toracles._dialog(number, {1, 2})
    dialog[17] = " " * 72
    return toracles._screen(cols, rows, x, y, dialog)


def _scrolled(cols, rows, x, y, number):
    body = toracles.BODY[5:14] + [toracles.BODY[14],
                                  toracles.BODY[15]] \
        + BELOW_FOLD + [toracles.HINT]
    dialog = [toracles._top_row(number)]
    for index, text in enumerate(body):
        if index == 0:
            edge = toracles._UP
        elif index == 15:
            edge = toracles._DOWN
        elif index in (12, 13):
            edge = toracles._THUMB
        else:
            edge = toracles._TRACK
        dialog.append(toracles._client_row(text, edge))
    dialog.append(
        toracles._bottom_row().replace("[1:1]", "[6:1]"))
    return toracles._screen(cols, rows, x, y, dialog)


def _attempt_f1_time(session, attempt):
    """Clock at this attempt's F1 write (F1/Esc alternate)."""
    return session.write_times[(attempt - 1) * 2]


class _WitnessBase(unittest.TestCase):
    def setUp(self):
        self._saved_args = twr.ARGS
        scratch = tempfile.TemporaryDirectory(
            prefix="timui-witness-u2-")
        self.addCleanup(scratch.cleanup)
        self.directory = Path(scratch.name)
        twr.ARGS = SimpleNamespace(
            build=str(self.directory / "build"),
            library="stub",
            bundle_dir=str(self.directory / "bundles"))
        self._clock = _FakeClock()
        _StubSession.clock = self._clock
        patcher = mock.patch(
            "time.monotonic", self._clock.monotonic)
        patcher.start()
        self.addCleanup(patcher.stop)

    def tearDown(self):
        _StubSession.clock = None
        twr.ARGS = self._saved_args

    def _make_replay(self, session, screen):
        path = self.directory / "doc.bin"
        path.write_bytes(b"fixture-v1")
        return twr.Replay(
            "borland_editor", path,
            spawn=lambda *args, **kwargs: session,
            screen_factory=lambda *args, **kwargs: screen)

    def _make_consumer(self, session, screen):
        path = self.directory / "doc.bin"
        path.write_bytes(b"fixture-v1")
        return _ConsumerReplay(
            "borland_editor", path, session, screen,
            str(self.directory))

    def _assert_unavailable_exact(self, replay):
        self.assertEqual(
            replay.geometry_evidence()["app"],
            {"available": False, "dimensions": None})

    def _assert_writes_within_deadline(
            self, session, t0, budget):
        for stamped in session.write_times:
            self.assertGreaterEqual(stamped, t0)
            self.assertLessEqual(
                stamped, t0 + budget + _PUMP_DT)


class WitnessHelpCtor(_WitnessBase):
    """Dual-constructor initial state."""

    def test_replay_initial_state(self):
        session = _StubSession()
        screen = _ScriptedScreen(
            session, lambda writes, calls: _absent(81))
        replay = self._make_replay(session, screen)
        self.addCleanup(replay.close)
        self._assert_unavailable_exact(replay)
        self.assertEqual(replay._help_opens, 0)
        self.assertEqual(
            replay._app_facts,
            {"available": False, "dimensions": None})

    def test_consumer_initial_state(self):
        session = _StubSession()
        screen = _ScriptedScreen(
            session, lambda writes, calls: _absent(81))
        replay = self._make_consumer(session, screen)
        self.addCleanup(replay.close)
        self._assert_unavailable_exact(replay)
        self.assertEqual(replay._help_opens, 0)
        self.assertEqual(
            replay._app_facts,
            {"available": False, "dimensions": None})


class WitnessHelpSuccess(_WitnessBase):
    """Full proof records facts once."""

    def _success_case(self, size):
        cols, rows, x, y, number = size
        session = _StubSession(
            responses=(PAINT_BYTES, CUP_OK + b"done"))
        paint = lambda writes, calls: _complete(
            cols, rows, x, y, number) if writes == 1 \
            else _absent(rows)
        screen = _ScriptedScreen(session, paint)
        return session, screen

    def test_success_records_facts(self):
        cols, rows, x, y, number = toracles.SIZES[0]
        session, screen = self._success_case(
            toracles.SIZES[0])
        replay = self._make_replay(session, screen)
        self.addCleanup(replay.close)
        verdict = replay.witness_help(cols, rows)
        self.assertEqual(
            sorted(verdict.keys()),
            ["adopted", "cup_count", "elapsed_s", "opens",
             "window_number"])
        self.assertTrue(verdict["adopted"])
        self.assertEqual(verdict["opens"], 1)
        self.assertEqual(verdict["window_number"], 8)
        self.assertEqual(verdict["cup_count"], 1)
        self.assertGreaterEqual(verdict["elapsed_s"], 0)
        app = replay.geometry_evidence()["app"]
        self.assertEqual(
            sorted(app.keys()),
            ["available", "dimensions", "probe",
             "verdict"])
        self.assertTrue(app["available"])
        self.assertEqual(
            app["dimensions"], {"cols": 299, "rows": 81})
        probe = app["probe"]
        self.assertEqual(
            sorted(probe.keys()),
            ["input_bytes", "input_first_seq",
             "input_last_seq", "response_end_offset",
             "response_start_offset"])
        self.assertEqual(probe["input_first_seq"], 0)
        self.assertEqual(probe["input_last_seq"], 1)
        self.assertEqual(
            probe["input_bytes"], len(F1) + len(ESC))
        self.assertEqual(probe["response_start_offset"], 0)
        self.assertEqual(probe["response_end_offset"], 23)
        self.assertEqual(app["verdict"], verdict)
        self.assertEqual(session.written, [F1, ESC])
        self.assertIsNone(replay.accepted_step)
        self.assertEqual(
            replay.geometry_evidence()["resizes"], [])

    def test_success_deep_copies(self):
        session, screen = self._success_case(
            toracles.SIZES[0])
        replay = self._make_replay(session, screen)
        self.addCleanup(replay.close)
        verdict = replay.witness_help(299, 81)
        verdict["opens"] = 99
        verdict["adopted"] = False
        evidence = replay.geometry_evidence()
        evidence["app"]["dimensions"]["cols"] = 1
        evidence["app"]["probe"]["input_first_seq"] = 99
        evidence["app"]["verdict"]["adopted"] = False
        fresh = replay.geometry_evidence()["app"]
        self.assertEqual(fresh["verdict"]["opens"], 1)
        self.assertTrue(fresh["verdict"]["adopted"])
        self.assertEqual(
            fresh["dimensions"], {"cols": 299, "rows": 81})
        self.assertEqual(
            fresh["probe"]["input_first_seq"], 0)


class WitnessHelpEntry(_WitnessBase):
    """Entry refusals happen before any write."""

    def test_visible_at_entry_refuses(self):
        session = _StubSession()
        paint = lambda writes, calls: _complete(
            299, 81, 113, 31, 8)
        screen = _ScriptedScreen(session, paint)
        replay = self._make_replay(session, screen)
        self.addCleanup(replay.close)
        with self.assertRaises(ReadinessError):
            replay.witness_help(299, 81)
        self.assertEqual(session.written, [])
        self.assertIsNone(replay.accepted_step)
        self._assert_unavailable_exact(replay)

    def test_dead_at_entry_refuses(self):
        session = _StubSession(die_after_writes=0)
        paint = lambda writes, calls: _absent(81)
        screen = _ScriptedScreen(session, paint)
        replay = self._make_replay(session, screen)
        self.addCleanup(replay.close)
        with self.assertRaises(ReadinessError):
            replay.witness_help(299, 81)
        self.assertEqual(session.written, [])
        self._assert_unavailable_exact(replay)

    def test_witness_after_close_refuses(self):
        session = _StubSession()
        paint = lambda writes, calls: _absent(81)
        screen = _ScriptedScreen(session, paint)
        replay = self._make_replay(session, screen)
        replay.close()
        with self.assertRaises(ReadinessError):
            replay.witness_help(299, 81)
        self.assertEqual(session.written, [])
        self._assert_unavailable_exact(replay)


class WitnessHelpParams(_WitnessBase):
    """Caller parameter problems raise unwritten."""

    def test_bad_types_raise(self):
        session = _StubSession()
        paint = lambda writes, calls: _absent(81)
        screen = _ScriptedScreen(session, paint)
        replay = self._make_replay(session, screen)
        self.addCleanup(replay.close)
        with self.assertRaises(TypeError):
            replay.witness_help("299", 81)
        with self.assertRaises(TypeError):
            replay.witness_help(299, "81")
        with self.assertRaises(TypeError):
            replay.witness_help(299, 81, budget_s="10")
        with self.assertRaises(TypeError):
            replay.witness_help(299, 81, budget_s=None)
        with self.assertRaises(TypeError):
            replay.witness_help(299, 81, budget_s=True)
        with self.assertRaises(TypeError):
            replay.witness_help(299, 81, scroll="yes")
        with self.assertRaises(TypeError):
            replay.witness_help(299, 81, scroll=1)
        self.assertEqual(session.written, [])
        self._assert_unavailable_exact(replay)

    def test_bad_ranges_raise(self):
        session = _StubSession()
        paint = lambda writes, calls: _absent(81)
        screen = _ScriptedScreen(session, paint)
        replay = self._make_replay(session, screen)
        self.addCleanup(replay.close)
        with self.assertRaises(ValueError):
            replay.witness_help(60, 20)
        with self.assertRaises(ValueError):
            replay.witness_help(299, 81, budget_s=0)
        with self.assertRaises(ValueError):
            replay.witness_help(299, 81, budget_s=-1)
        with self.assertRaises(ValueError):
            replay.witness_help(
                299, 81, budget_s=float("inf"))
        with self.assertRaises(ValueError):
            replay.witness_help(
                299, 81, budget_s=float("nan"))
        self.assertEqual(session.written, [])
        self._assert_unavailable_exact(replay)


class WitnessHelpRetry(_WitnessBase):
    """Bounded retry with ID+3 accounting."""

    def test_retry_accounts_ids(self):
        session = _StubSession(responses=(
            PAINT_BYTES, b"closed-once", PAINT_BYTES,
            CUP_OK + b"done"))
        paints = {
            1: _partial(299, 81, 113, 31, 8),
            3: _complete(299, 81, 113, 31, 11),
        }
        paint = lambda writes, calls: paints.get(
            writes, _absent(81))
        screen = _ScriptedScreen(session, paint)
        replay = self._make_replay(session, screen)
        self.addCleanup(replay.close)
        verdict = replay.witness_help(299, 81)
        self.assertTrue(verdict["adopted"])
        self.assertEqual(verdict["opens"], 2)
        self.assertEqual(verdict["window_number"], 11)
        self.assertEqual(
            session.written, [F1, ESC, F1, ESC])
        app = replay.geometry_evidence()["app"]
        self.assertTrue(app["available"])
        self.assertEqual(
            app["dimensions"], {"cols": 299, "rows": 81})

    def test_partial_to_complete_within_attempt(self):
        session = _StubSession(
            responses=(PAINT_BYTES, CUP_OK + b"done"))
        partial = _partial(299, 81, 113, 31, 8)
        complete = _complete(299, 81, 113, 31, 8)

        def paint(writes, calls):
            if writes != 1:
                return _absent(81)
            start = _attempt_f1_time(session, 1)
            if _StubSession.clock.now - start < 0.25:
                return partial
            return complete

        screen = _ScriptedScreen(session, paint)
        replay = self._make_replay(session, screen)
        self.addCleanup(replay.close)
        verdict = replay.witness_help(299, 81)
        self.assertTrue(verdict["adopted"])
        self.assertEqual(verdict["opens"], 1)
        self.assertEqual(verdict["window_number"], 8)

    def test_late_at_slice_first_paint_retries_valid(self):
        session = _StubSession(responses=(
            PAINT_BYTES, b"closed-once", PAINT_BYTES,
            CUP_OK + b"done"))
        partial8 = _partial(299, 81, 113, 31, 8)
        complete8 = _complete(299, 81, 113, 31, 8)
        complete11 = _complete(299, 81, 113, 31, 11)

        def paint(writes, calls):
            if writes == 1:
                start = _attempt_f1_time(session, 1)
                if _StubSession.clock.now - start < 1.0:
                    return partial8
                return complete8
            if writes == 3:
                return complete11
            return _absent(81)

        screen = _ScriptedScreen(session, paint)
        replay = self._make_replay(session, screen)
        self.addCleanup(replay.close)
        verdict = replay.witness_help(299, 81)
        self.assertTrue(verdict["adopted"])
        self.assertEqual(verdict["opens"], 2)
        self.assertEqual(verdict["window_number"], 11)
        self.assertEqual(
            session.written, [F1, ESC, F1, ESC])
        app = replay.geometry_evidence()["app"]
        self.assertTrue(app["available"])

    def test_late_after_slice_first_paint_retries_valid(self):
        session = _StubSession(responses=(
            PAINT_BYTES, b"closed-once", PAINT_BYTES,
            CUP_OK + b"done"))
        partial8 = _partial(299, 81, 113, 31, 8)
        complete8 = _complete(299, 81, 113, 31, 8)
        complete11 = _complete(299, 81, 113, 31, 11)

        def paint(writes, calls):
            if writes == 1:
                start = _attempt_f1_time(session, 1)
                if _StubSession.clock.now - start < 1.25:
                    return partial8
                return complete8
            if writes == 3:
                return complete11
            return _absent(81)

        screen = _ScriptedScreen(session, paint)
        replay = self._make_replay(session, screen)
        self.addCleanup(replay.close)
        verdict = replay.witness_help(299, 81)
        self.assertTrue(verdict["adopted"])
        self.assertEqual(verdict["opens"], 2)
        self.assertEqual(verdict["window_number"], 11)
        self.assertEqual(
            session.written, [F1, ESC, F1, ESC])
        app = replay.geometry_evidence()["app"]
        self.assertTrue(app["available"])

    def test_max_three_opens(self):
        session = _StubSession(
            responses=(b"r",) * 8)
        partials = {
            1: _partial(299, 81, 113, 31, 8),
            3: _partial(299, 81, 113, 31, 11),
            5: _partial(299, 81, 113, 31, 14),
        }
        paint = lambda writes, calls: partials.get(
            writes, _absent(81))
        screen = _ScriptedScreen(session, paint)
        replay = self._make_replay(session, screen)
        self.addCleanup(replay.close)
        t0 = self._clock.now
        with self.assertRaises(ReadinessError):
            replay.witness_help(299, 81, budget_s=4)
        self.assertEqual(session.written.count(F1), 3)
        self._assert_writes_within_deadline(session, t0, 4)
        self._assert_unavailable_exact(replay)

    def test_no_retry_when_exhausted(self):
        session = _StubSession(
            responses=(b"r",) * 4)
        partial = _partial(299, 81, 113, 31, 8)
        paint = lambda writes, calls: _absent(81) \
            if not writes else partial
        screen = _ScriptedScreen(session, paint)
        replay = self._make_replay(session, screen)
        self.addCleanup(replay.close)
        t0 = self._clock.now
        with self.assertRaises(ReadinessError):
            replay.witness_help(299, 81, budget_s=0.5)
        self.assertEqual(session.written.count(F1), 1)
        self.assertGreaterEqual(self._clock.now - t0, 0.5)
        self._assert_writes_within_deadline(session, t0, 0.5)
        self._assert_unavailable_exact(replay)

    def test_cross_call_numbering(self):
        geos = toracles.SIZES
        session = _StubSession(responses=(
            PAINT_BYTES, CUP_OK + b"done") * 3)
        phase = [0]

        def paint(writes, calls):
            cols, rows, x, y, number = geos[phase[0]]
            relative = writes - phase[0] * 2
            if relative == 1:
                return _complete(
                    cols, rows, x, y, number)
            return _absent(rows)

        screen = _ScriptedScreen(session, paint)
        replay = self._make_replay(session, screen)
        self.addCleanup(replay.close)
        for index, size in enumerate(geos):
            cols, rows, _, _, number = size
            phase[0] = index
            verdict = replay.witness_help(cols, rows)
            self.assertTrue(verdict["adopted"])
            self.assertEqual(verdict["opens"], 1)
            self.assertEqual(
                verdict["window_number"], number)
        app = replay.geometry_evidence()["app"]
        self.assertTrue(app["available"])
        self.assertEqual(
            app["dimensions"], {"cols": 305, "rows": 85})

    def test_prior_facts_survive_failed_witness(self):
        session = _StubSession(responses=(
            PAINT_BYTES, CUP_OK + b"done",
            b"r", b"r", b"r"))
        phase = [0]
        good = _complete(299, 81, 113, 31, 8)
        stale = _partial(281, 82, 104, 31, 11)

        def paint(writes, calls):
            if not phase[0]:
                if writes == 1:
                    return good
                return _absent(81)
            if writes < 3:
                return _absent(82)
            return stale

        screen = _ScriptedScreen(session, paint)
        replay = self._make_replay(session, screen)
        self.addCleanup(replay.close)
        first = replay.witness_help(299, 81)
        self.assertTrue(first["adopted"])
        before = replay.geometry_evidence()["app"]
        phase[0] = 1
        t2 = self._clock.now
        with self.assertRaises(ReadinessError):
            replay.witness_help(281, 82, budget_s=0.5)
        self.assertEqual(session.written.count(F1), 2)
        self.assertGreaterEqual(self._clock.now - t2, 0.5)
        after = replay.geometry_evidence()["app"]
        self.assertEqual(after, before)
        self.assertEqual(after["verdict"]["opens"], 1)
        self.assertEqual(
            after["verdict"]["window_number"], 8)


class WitnessHelpFailures(_WitnessBase):
    """Stale/dead/CUP refusals preserve facts."""

    def test_stale_paint_refuses(self):
        session = _StubSession(
            responses=(b"r",) * 4)
        stale = toracles._screen(
            281, 82, 113, 31,
            toracles._dialog(8, {1, 2}))
        paint = lambda writes, calls: _absent(82) \
            if not writes else stale
        screen = _ScriptedScreen(session, paint)
        replay = self._make_replay(session, screen)
        self.addCleanup(replay.close)
        t0 = self._clock.now
        with self.assertRaises(ReadinessError):
            replay.witness_help(281, 82, budget_s=0.5)
        self.assertEqual(session.written.count(F1), 1)
        self.assertGreaterEqual(self._clock.now - t0, 0.5)
        self._assert_writes_within_deadline(session, t0, 0.5)
        self._assert_unavailable_exact(replay)

    def test_empty_cup_refuses(self):
        session = _StubSession(
            responses=(PAINT_BYTES, b"done"))
        paint = lambda writes, calls: _complete(
            299, 81, 113, 31, 8) if writes == 1 \
            else _absent(81)
        screen = _ScriptedScreen(session, paint)
        replay = self._make_replay(session, screen)
        self.addCleanup(replay.close)
        with self.assertRaises(ReadinessError):
            replay.witness_help(299, 81)
        self.assertEqual(session.written.count(F1), 1)
        self._assert_unavailable_exact(replay)

    def test_oob_cup_refuses(self):
        session = _StubSession(
            responses=(PAINT_BYTES, CUP_OOB + b"done"))
        paint = lambda writes, calls: _complete(
            299, 81, 113, 31, 8) if writes == 1 \
            else _absent(81)
        screen = _ScriptedScreen(session, paint)
        replay = self._make_replay(session, screen)
        self.addCleanup(replay.close)
        with self.assertRaises(ReadinessError):
            replay.witness_help(299, 81)
        self._assert_unavailable_exact(replay)

    def test_paint_cup_does_not_count(self):
        session = _StubSession(
            responses=(CUP_OK + b"paint", b"done"))
        paint = lambda writes, calls: _complete(
            299, 81, 113, 31, 8) if writes == 1 \
            else _absent(81)
        screen = _ScriptedScreen(session, paint)
        replay = self._make_replay(session, screen)
        self.addCleanup(replay.close)
        with self.assertRaises(ReadinessError):
            replay.witness_help(299, 81)
        self._assert_unavailable_exact(replay)

    def test_dies_mid_proof(self):
        session = _StubSession(die_after_writes=1)
        paint = lambda writes, calls: _absent(81)
        screen = _ScriptedScreen(session, paint)
        replay = self._make_replay(session, screen)
        self.addCleanup(replay.close)
        with self.assertRaises(ReadinessError):
            replay.witness_help(299, 81)
        self.assertEqual(session.written, [F1])
        self._assert_unavailable_exact(replay)

    def test_close_after_overall_deadline_refuses(self):
        session = _StubSession(
            responses=(PAINT_BYTES, CUP_OK + b"done"))
        complete = _complete(299, 81, 113, 31, 8)

        def paint(writes, calls):
            if writes < 1:
                return _absent(81)
            if writes == 1:
                return complete
            start = _attempt_f1_time(session, 1)
            if _StubSession.clock.now - start < 1.0:
                return complete
            return _absent(81)

        screen = _ScriptedScreen(session, paint)
        replay = self._make_replay(session, screen)
        self.addCleanup(replay.close)
        t0 = self._clock.now
        with self.assertRaises(ReadinessError):
            replay.witness_help(299, 81, budget_s=1.0)
        self.assertEqual(session.written, [F1, ESC])
        self.assertGreaterEqual(self._clock.now - t0, 1.0)
        self._assert_writes_within_deadline(session, t0, 1.0)
        self._assert_unavailable_exact(replay)


class WitnessHelpTransport(_WitnessBase):
    """Transport faults propagate identical SessionErrors."""

    def test_f1_write_fault_propagates(self):
        sentinel = SessionError("f1 transport down")
        session = _StubSession(fail_writes={1: sentinel})
        paint = lambda writes, calls: _absent(81)
        screen = _ScriptedScreen(session, paint)
        replay = self._make_replay(session, screen)
        self.addCleanup(replay.close)
        with self.assertRaises(SessionError) as caught:
            replay.witness_help(299, 81)
        self.assertIs(caught.exception, sentinel)
        self.assertEqual(session.written, [F1])
        self._assert_unavailable_exact(replay)

    def test_close_write_fault_propagates(self):
        sentinel = SessionError("close transport down")
        session = _StubSession(
            responses=(PAINT_BYTES,),
            fail_writes={2: sentinel})
        paint = lambda writes, calls: _complete(
            299, 81, 113, 31, 8) if writes == 1 \
            else _absent(81)
        screen = _ScriptedScreen(session, paint)
        replay = self._make_replay(session, screen)
        self.addCleanup(replay.close)
        with self.assertRaises(SessionError) as caught:
            replay.witness_help(299, 81)
        self.assertIs(caught.exception, sentinel)
        self.assertEqual(session.written, [F1, ESC])
        self._assert_unavailable_exact(replay)

    def test_pump_fault_propagates(self):
        sentinel = SessionError("pump transport down")
        session = _StubSession(fail_pump=sentinel)
        partial = _partial(299, 81, 113, 31, 8)
        paint = lambda writes, calls: _absent(81) \
            if not writes else partial
        screen = _ScriptedScreen(session, paint)
        replay = self._make_replay(session, screen)
        self.addCleanup(replay.close)
        with self.assertRaises(SessionError) as caught:
            replay.witness_help(299, 81)
        self.assertIs(caught.exception, sentinel)
        self.assertEqual(session.written, [F1])
        self._assert_unavailable_exact(replay)


class WitnessHelpScroll(_WitnessBase):
    """Optional scroll phase transitions."""

    def test_scroll_positive(self):
        session = _StubSession(responses=(
            PAINT_BYTES, b"scrolled", b"restored",
            CUP_OK + b"done"))
        paints = {
            1: _complete(299, 81, 113, 31, 8),
            2: _scrolled(299, 81, 113, 31, 8),
            3: _complete(299, 81, 113, 31, 8),
        }
        paint = lambda writes, calls: paints.get(
            writes, _absent(81))
        screen = _ScriptedScreen(session, paint)
        replay = self._make_replay(session, screen)
        self.addCleanup(replay.close)
        verdict = replay.witness_help(
            299, 81, scroll=True)
        self.assertTrue(verdict["adopted"])
        self.assertEqual(verdict["opens"], 1)
        self.assertEqual(verdict["window_number"], 8)
        self.assertEqual(
            session.written,
            [F1, PAGEDOWN, CTRL_HOME, ESC])

    def test_scroll_no_transition_refuses(self):
        session = _StubSession(
            responses=(b"r",) * 8)
        complete = _complete(299, 81, 113, 31, 8)
        paint = lambda writes, calls: _absent(81) \
            if not writes else complete
        screen = _ScriptedScreen(session, paint)
        replay = self._make_replay(session, screen)
        self.addCleanup(replay.close)
        t0 = self._clock.now
        with self.assertRaises(ReadinessError):
            replay.witness_help(
                299, 81, budget_s=1.0, scroll=True)
        self.assertEqual(session.written.count(F1), 1)
        self.assertIn(PAGEDOWN, session.written)
        self.assertGreaterEqual(self._clock.now - t0, 1.0)
        self._assert_writes_within_deadline(session, t0, 1.0)
        self._assert_unavailable_exact(replay)

    def test_scroll_restore_fails_refuses(self):
        session = _StubSession(
            responses=(b"r",) * 8)
        complete = _complete(299, 81, 113, 31, 8)
        scrolled = _scrolled(299, 81, 113, 31, 8)
        paint = lambda writes, calls: _absent(81) \
            if not writes else scrolled if writes > 1 \
            else complete
        screen = _ScriptedScreen(session, paint)
        replay = self._make_replay(session, screen)
        self.addCleanup(replay.close)
        t0 = self._clock.now
        with self.assertRaises(ReadinessError):
            replay.witness_help(
                299, 81, budget_s=1.0, scroll=True)
        self.assertEqual(session.written.count(F1), 1)
        self.assertIn(CTRL_HOME, session.written)
        self.assertGreaterEqual(self._clock.now - t0, 1.0)
        self._assert_writes_within_deadline(session, t0, 1.0)
        self._assert_unavailable_exact(replay)


class WitnessHelpConsumer(_WitnessBase):
    """Consumer reuses the witness contract."""

    def test_consumer_success(self):
        session = _StubSession(
            responses=(PAINT_BYTES, CUP_OK + b"done"))
        paint = lambda writes, calls: _complete(
            299, 81, 113, 31, 8) if writes == 1 \
            else _absent(81)
        screen = _ScriptedScreen(session, paint)
        replay = self._make_consumer(session, screen)
        self.addCleanup(replay.close)
        self._assert_unavailable_exact(replay)
        verdict = replay.witness_help(299, 81)
        self.assertTrue(verdict["adopted"])
        self.assertEqual(verdict["opens"], 1)
        self.assertEqual(verdict["window_number"], 8)
        app = replay.geometry_evidence()["app"]
        self.assertTrue(app["available"])
        self.assertEqual(
            app["dimensions"], {"cols": 299, "rows": 81})
        evidence = replay.geometry_evidence()
        evidence["app"]["dimensions"]["cols"] = 1
        fresh = replay.geometry_evidence()["app"]
        self.assertEqual(
            fresh["dimensions"], {"cols": 299, "rows": 81})
        self.assertIsNone(replay.accepted_step)


if __name__ == "__main__":
    unittest.main()
