#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Replay.resize chronology/dimension guards (lane A, A09 U1).

RED-first contract for `Replay.resize(cols, rows)`
per the reconciled REVIEW A09 section (which
supersedes the first-pass plan): strict positive
ints with cols <= 400 and rows <= 200; already-
captured reads drain at the old decoder size before
the owned session ioctl/record, then the decoder
follows; every accepted resize returns an immutable
copied ledger entry with old/requested/kernel/
decoder/last-accepted dims, resize seq, and stdout
offset. Invalid or full-record preflight refuses
before any ioctl, drain, or decoder change; ioctl
failure changes no session record, kernel dims, or
decoder state; a decoder failure after a successful
ioctl reports kernel/decoder divergence without
rollback, preserving the original cause and the raw
tail. The byte offset is a read boundary only, never
a frame or kernel-drain fence. No app geometry is
accepted from footer or current screen content here;
the fresh initially-absent Help witness is deferred
U2/live work. Seams are the qualified spawn and
screen_factory injections; no Screen internals,
sample code, trace schema, parser feed, or old
fixture is touched. All methods fail until the
source lands (root RED held before source).
"""
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace

HERE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE))

import test_window_replay as twr
from pty_session import SessionError
from screen_bridge import ScreenError


class _StubSession:
    """Canned reads with an owned kernel resize/record bound."""

    def __init__(self, reads=(), max_records=1 << 20,
                 fail_ioctl=False):
        self._records = []
        for index, chunk in enumerate(reads):
            self._records.append({
                "kind": "read", "seq": index,
                "bytes_hex": bytes(chunk).hex(),
                "stream": "stdout",
            })
        self._max_records = max_records
        self._fail_ioctl = fail_ioctl
        self.cols = twr.COLUMNS
        self.rows = twr.ROWS
        self.resize_calls = []
        self.spawn_args = None
        self.written = []
        self.closed = False

    def _stdout_len(self):
        total = 0
        for entry in self._records:
            if entry.get("kind") != "read":
                continue
            if entry.get("stream", "stdout") != "stdout":
                continue
            total += len(bytes.fromhex(entry["bytes_hex"]))
        return total

    def queue_read(self, chunk):
        self._records.append({
            "kind": "read", "seq": len(self._records),
            "bytes_hex": bytes(chunk).hex(),
            "stream": "stdout",
        })

    def write(self, payload):
        self.written.append(bytes(payload))

    def pump(self, timeout=0.0):
        return False

    def records(self):
        return {"records": [dict(entry)
                            for entry in self._records]}

    def snapshot(self):
        return {"cols": self.cols, "rows": self.rows,
                "budgets":
                    {"max_records": self._max_records}}

    def poll(self):
        return None

    def close(self):
        self.closed = True
        return {}

    def resize(self, cols, rows):
        if len(self._records) + 1 > self._max_records:
            raise SessionError("record bound exceeded")
        if self._fail_ioctl:
            raise SessionError(
                "resize ioctl failed: injected")
        self.resize_calls.append((cols, rows))
        self.cols, self.rows = cols, rows
        self._records.append({
            "kind": "resize", "seq": len(self._records),
            "cols": cols, "rows": rows,
            "output_offset": self._stdout_len(),
        })


class _StubScreen:
    """Canned decoder with dims tracking and resize failure."""

    def __init__(self, rows, columns, fail_resize=None):
        self.rows = rows
        self.columns = columns
        self._fail_resize = fail_resize
        self.events = []
        self.fed = bytearray()
        self.factory_args = None
        self.closed = False

    @property
    def dimensions(self):
        return (self.rows, self.columns)

    def feed(self, chunk):
        self.events.append(("feed", self.rows,
                            self.columns, len(chunk)))
        self.fed += bytes(chunk)

    def resize(self, rows, columns):
        if self._fail_resize is not None:
            raise self._fail_resize
        self.events.append(("resize", rows, columns))
        self.rows, self.columns = rows, columns

    def lines(self):
        return ()

    def close(self):
        self.closed = True


def _spawn_for(session):
    def spawn(argv, cols=None, rows=None, env=None,
              budgets=None):
        session.spawn_args = {
            "argv": list(argv), "cols": cols,
            "rows": rows,
        }
        return session

    return spawn


def _factory_for(screen):
    def factory(library, rows, columns, budget):
        screen.factory_args = {
            "library": library, "rows": rows,
            "columns": columns, "budget": budget,
        }
        return screen

    return factory


class ReplayResize(unittest.TestCase):
    def setUp(self):
        self._saved_args = twr.ARGS
        scratch = tempfile.TemporaryDirectory(
            prefix="timui-resize-u1-")
        self.addCleanup(scratch.cleanup)
        self.directory = Path(scratch.name)
        twr.ARGS = SimpleNamespace(
            build=str(self.directory / "build"),
            library="stub",
            bundle_dir=str(self.directory / "bundles"))

    def tearDown(self):
        twr.ARGS = self._saved_args

    def _make_replay(self, reads=(),
                     max_records=1 << 20,
                     fail_ioctl=False, fail_resize=None):
        path = self.directory / "doc.bin"
        path.write_bytes(b"fixture-v1")
        session = _StubSession(
            reads, max_records=max_records,
            fail_ioctl=fail_ioctl)
        screen = _StubScreen(twr.ROWS, twr.COLUMNS,
                             fail_resize=fail_resize)
        replay = twr.Replay(
            "borland_editor", path,
            spawn=_spawn_for(session),
            screen_factory=_factory_for(screen))
        self.addCleanup(replay.close)
        return replay, session, screen

    def _assert_entry(self, entry, old, requested,
                      kernel, decoder, last_accepted,
                      seq, offset):
        for key, dims in (("old", old),
                          ("requested", requested),
                          ("kernel", kernel),
                          ("decoder", decoder),
                          ("last_accepted",
                           last_accepted)):
            self.assertEqual(
                entry[key],
                {"cols": dims[0], "rows": dims[1]})
        self.assertEqual(entry["resize_seq"], seq)
        self.assertEqual(entry["stdout_offset"], offset)

    def _resize_records(self, session):
        return [entry for entry in
                session.records()["records"]
                if entry["kind"] == "resize"]

    def test_shrink_grow_chronology(self):
        replay, session, screen = self._make_replay(
            reads=[b"abcd", b"efghij"])
        self.assertEqual(
            (session.spawn_args["cols"],
             session.spawn_args["rows"]),
            (twr.COLUMNS, twr.ROWS))
        first = replay.resize(100, 30)
        self._assert_entry(
            first, (twr.COLUMNS, twr.ROWS), (100, 30),
            (100, 30), (100, 30), (100, 30), 0, 10)
        self.assertEqual((screen.rows, screen.columns),
                         (30, 100))
        self.assertEqual(bytes(replay.wire),
                         b"abcdefghij")
        session.queue_read(b"klmnopqr")
        second = replay.resize(200, 50)
        self._assert_entry(
            second, (100, 30), (200, 50),
            (200, 50), (200, 50), (200, 50), 1, 18)
        self.assertEqual((screen.rows, screen.columns),
                         (50, 200))
        self.assertEqual(bytes(replay.wire),
                         b"abcdefghijklmnopqr")
        self.assertEqual(
            [(entry["cols"], entry["rows"],
              entry["output_offset"])
             for entry in self._resize_records(session)],
            [(100, 30, 10), (200, 50, 18)])
        self.assertEqual(session.resize_calls,
                         [(100, 30), (200, 50)])

    def test_boundary_dimensions_accepted(self):
        replay, session, screen = self._make_replay()
        for seq, (cols, rows) in enumerate(
                [(1, 1), (400, 200), (400, 1),
                 (1, 200)]):
            with self.subTest(cols=cols, rows=rows):
                entry = replay.resize(cols, rows)
                self.assertEqual(
                    entry["requested"],
                    {"cols": cols, "rows": rows})
                self.assertEqual(
                    entry["last_accepted"],
                    {"cols": cols, "rows": rows})
                self.assertEqual(entry["resize_seq"],
                                 seq)
        self.assertEqual((screen.rows, screen.columns),
                         (200, 1))

    def test_drain_feeds_old_decoder_before_follow(self):
        replay, session, screen = self._make_replay(
            reads=[b"abc", b"defgh"])
        calls = {"wire_at_ioctl": None,
                 "ioctl_at_decoder": None}
        inner_session_resize = session.resize

        def traced_session_resize(cols, rows):
            calls["wire_at_ioctl"] = len(replay.wire)
            return inner_session_resize(cols, rows)

        session.resize = traced_session_resize
        inner_screen_resize = screen.resize

        def traced_screen_resize(rows, columns):
            calls["ioctl_at_decoder"] = list(
                session.resize_calls)
            return inner_screen_resize(rows, columns)

        screen.resize = traced_screen_resize
        entry = replay.resize(100, 30)
        self.assertEqual(calls["wire_at_ioctl"], 8)
        self.assertEqual(calls["ioctl_at_decoder"],
                         [(100, 30)])
        self.assertEqual(
            screen.events,
            [("feed", twr.ROWS, twr.COLUMNS, 3),
             ("feed", twr.ROWS, twr.COLUMNS, 5),
             ("resize", 30, 100)])
        self.assertEqual(entry["stdout_offset"], 8)

    def test_stdout_offset_is_read_boundary(self):
        replay, session, screen = self._make_replay(
            reads=[b"abcdef"])
        first = replay.resize(100, 30)
        self.assertEqual(first["stdout_offset"], 6)
        records = self._resize_records(session)
        self.assertEqual(len(records), 1)
        self.assertEqual(records[0]["output_offset"], 6)
        self.assertEqual(first["stdout_offset"],
                         records[0]["output_offset"])
        session.queue_read(b"gh")
        second = replay.resize(120, 40)
        self.assertEqual(second["stdout_offset"], 8)
        self.assertEqual(
            self._resize_records(session)[-1][
                "output_offset"], 8)

    def test_ledger_entries_are_copies(self):
        replay, session, screen = self._make_replay()
        first = replay.resize(100, 30)
        self.assertEqual(
            sorted(first),
            ["decoder", "kernel", "last_accepted",
             "old", "requested", "resize_seq",
             "stdout_offset"])
        first["requested"]["cols"] = 999
        first["old"]["rows"] = 999
        first["resize_seq"] = 999
        first["kernel"] = None
        second = replay.resize(120, 40)
        self._assert_entry(
            second, (100, 30), (120, 40),
            (120, 40), (120, 40), (120, 40), 1, 0)
        self.assertIsNot(first, second)
        self.assertIsNot(first["requested"],
                         second["requested"])
        self.assertIsNot(first["old"], second["old"])

    def test_invalid_dimensions_refuse_before_ioctl(self):
        replay, session, screen = self._make_replay(
            reads=[b"queued"])
        before = session.records()["records"]
        invalid = [(0, 30), (100, 0), (-1, 30),
                   (100, -2), (401, 30), (100, 201),
                   (400, 201), (401, 200), ("100", 30),
                   (100, "30"), (100.0, 30),
                   (100, 30.0), (None, 30), (100, None),
                   (True, 30), (100, False)]
        for cols, rows in invalid:
            with self.subTest(cols=cols, rows=rows):
                with self.assertRaises(ValueError):
                    replay.resize(cols, rows)
        self.assertEqual(session.resize_calls, [])
        self.assertEqual(screen.events, [])
        self.assertEqual(session.records()["records"],
                         before)
        self.assertEqual(bytes(replay.wire), b"")
        entry = replay.resize(100, 30)
        self.assertEqual(entry["resize_seq"], 0)
        self.assertEqual(bytes(replay.wire), b"queued")

    def test_full_records_refuse_before_ioctl(self):
        replay, session, screen = self._make_replay(
            reads=[b"a", b"b"], max_records=2)
        self.assertEqual(
            len(session.records()["records"]), 2)
        with self.assertRaises(SessionError):
            replay.resize(100, 30)
        self.assertEqual(session.resize_calls, [])
        self.assertEqual(screen.events, [])
        self.assertEqual(
            len(session.records()["records"]), 2)
        self.assertEqual((session.cols, session.rows),
                         (twr.COLUMNS, twr.ROWS))
        self.assertEqual(bytes(replay.wire), b"")

    def test_ioctl_failure_changes_no_resize_state(self):
        replay, session, screen = self._make_replay(
            reads=[b"abcdef"], fail_ioctl=True)
        before = session.records()["records"]
        with self.assertRaises(SessionError) as caught:
            replay.resize(100, 30)
        messages = str(caught.exception)
        if caught.exception.__cause__ is not None:
            messages += str(caught.exception.__cause__)
        self.assertIn("ioctl", messages)
        self.assertEqual(session.records()["records"],
                         before)
        self.assertEqual((session.cols, session.rows),
                         (twr.COLUMNS, twr.ROWS))
        self.assertEqual(
            [event for event in screen.events
             if event[0] == "resize"], [])
        self.assertEqual((screen.rows, screen.columns),
                         (twr.ROWS, twr.COLUMNS))
        self.assertEqual(bytes(replay.wire), b"abcdef")
        session._fail_ioctl = False
        entry = replay.resize(100, 30)
        self.assertEqual(entry["resize_seq"], 0)
        self.assertEqual(entry["stdout_offset"], 6)

    def test_decoder_failure_reports_divergence(self):
        failure = ScreenError("screen resize refused")
        replay, session, screen = self._make_replay(
            reads=[b"abcdef"], fail_resize=failure)
        with self.assertRaises(SessionError) as caught:
            replay.resize(100, 30)
        error = caught.exception
        self.assertIn("divergen", str(error))
        for numeral in ("100", "30", str(twr.COLUMNS),
                        str(twr.ROWS)):
            self.assertIn(numeral, str(error))
        self.assertIs(error.__cause__, failure)
        self.assertEqual(session.resize_calls,
                         [(100, 30)])
        self.assertEqual((session.cols, session.rows),
                         (100, 30))
        self.assertEqual(
            [event for event in screen.events
             if event[0] == "resize"], [])
        self.assertEqual((screen.rows, screen.columns),
                         (twr.ROWS, twr.COLUMNS))
        self.assertEqual(bytes(replay.wire), b"abcdef")
        self.assertEqual(
            len(self._resize_records(session)), 1)
        screen._fail_resize = None
        entry = replay.resize(120, 40)
        self._assert_entry(
            entry, (twr.COLUMNS, twr.ROWS), (120, 40),
            (120, 40), (120, 40), (120, 40), 0, 6)


if __name__ == "__main__":
    unittest.main()
