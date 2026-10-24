#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Fresh window-control replay on the real sample apps (lane A, A08).

Drives borland_editor/turbo_c through the lane stack only: bounded
PTYSession spawn/cleanup, the root copied-VT bridge for painted
screens, readiness waits with deadlines, strict window anchors and the
semantic encoder. The owned fixture file's exact bytes must survive
every phase; any phase failure writes a failure bundle before cleanup.
Byte quiet is only a sampling aid: every action completes on a semantic
paint predicate. Provenance collection stays explicitly partial (A03).
Unchanged-state holds are provisional until a later responsiveness
transition proves the input stream was consumed; silence is never a
completion claim.
"""
import argparse
import contextlib
import copy
import hashlib
import json
import os
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent / "ui_vterm"))

from encoding import (encode_key, encode_mouse_move, encode_mouse_press,
                      encode_mouse_release, encode_text)
from failure_bundle import BundleWriter
import help_witness
from pty_session import Budgets, PTYSession, SessionError
from readiness import (ReadinessError, settle_quiet, wait_for_text,
                       wait_for_windows, wait_until)
from screen_bridge import Screen, ScreenError
from targets import TargetError, resolve_window
from trace_validator import validate_trace

ARGS = None
COLUMNS, ROWS = 299, 81
APP_ENV = {"TERM": "xterm-256color", "TERM_PROGRAM": "Apple_Terminal"}


def help_modal_visible(lines):
    """True only for a real 72-cell Help modal top row, anywhere.

    Reconciled against the live sample capture of 2026-10-23
    (lane stack, borland_editor at 299x81): the modal top row is
    "╔[●]Help: Esc/F1 closes" + ═ fill + "[N]" + "[↑]╗", exactly
    72 cells; the frozen one-line "Help: Esc/F1 closes" status
    text is ordinary document text and no longer an anchor.
    Caveat: the sample's run_supported "Help" modal (grouped
    body, border hint) never paints in this lane stack because a
    PTYSession spawn grants no controlling terminal, so
    run_supported stays false; lanes verify the classic modal.
    Delegates to the witness grammar so the driver and the
    witness cannot drift apart.
    """
    return help_witness._help_visible(lines)


def status_visible(lines, dirty):
    """Dirty/saved oracle on the painted status row.

    The sample's ☼ border marker is run_supported-gated and the
    lane stack never grants the PTY foreground (tcgetpgrp
    mismatch), so no marker paints there; the live capture shows
    "1:1 INS Saved ok" / "1:2 INS Modified ok" on the status row
    for this fixture, so the row stays the oracle.
    """
    status = lines[ROWS - 1]
    return "INS" in status and ("Modified" if dirty else "Saved") in status


def circles_in(lines):
    found = []
    for y, line in enumerate(lines):
        start = 0
        while True:
            at = line.find("[●]", start)
            if at < 0:
                break
            found.append((at + 1, y))
            start = at + 1
    return found


def _row_is(lines, title, row):
    try:
        return resolve_window(lines, {"title": title,
                                      "which": "last"})["row"] == row
    except TargetError:
        return False


def replay_budgets():
    return Budgets(input_s=5.0, output_s=10.0, session_s=180.0,
                   cleanup_s=5.0, close_s=5.0,
                   max_output_bytes=64 << 20)


def bundle_root():
    if ARGS.bundle_dir:
        return Path(ARGS.bundle_dir)
    return Path(ARGS.build) / "ui-replay-bundles"


def bundle_tag(kind, name):
    return "%s-%s-p%d" % (kind, name, os.getpid())


class Replay:
    """One live app wired to a bridge screen through lane records."""

    def __init__(self, name, path, spawn=None, screen_factory=None):
        self.name = name
        self.path = path
        self.original_fixture = path.read_bytes()
        # Screen before spawn: a Screen failure must not strand an
        # owned PTY child, and a spawn failure must not strand the
        # new Screen.
        screen_factory = screen_factory or Screen
        self._screen = screen_factory(ARGS.library, ROWS, COLUMNS,
                                      16 << 20)
        try:
            binary = Path(ARGS.build).resolve() / name
            self._bound_binary_sha256 = None
            try:
                self._bound_binary_sha256 = hashlib.sha256(
                    binary.read_bytes()).hexdigest()
            except FileNotFoundError:
                # An injected spawn can model a child without a binary.
                # Default spawn still requires a bound prelaunch identity.
                if spawn is None:
                    raise
            spawn = spawn or PTYSession.spawn
            self.session = spawn(
                [str(binary), str(path)], cols=COLUMNS, rows=ROWS,
                env=dict(APP_ENV), budgets=replay_budgets())
        except Exception:
            self._screen.close()
            raise
        self.wire = bytearray()
        self.stderr_wire = bytearray()
        self.writes = []
        self._ops = []
        self.current = {"phase": "launch", "step": 0}
        self.accepted_step = None
        self._write_seq = 0
        self._record_mark = 0
        self._fed_seq = -1
        self._decoder_dims = (COLUMNS, ROWS)
        self._resize_seq = 0
        self._resize_history = []
        self._closed = False
        self._screen_closed = False
        self._help_opens = 0
        self._app_facts = {"available": False, "dimensions": None}

    def close(self):
        try:
            if self._closed:
                return None
            self._closed = True
            return self.session.close()
        finally:
            if not self._screen_closed:
                self._screen_closed = True
                self._screen.close()

    def write(self, payload, ops=()):
        try:
            self.session.write(payload)
        except Exception:
            self._harvest_partial_writes()
            raise
        data = bytes(payload)
        self.writes.append({"seq": self._write_seq,
                            "phase": self.current["phase"],
                            "step": self.current["step"],
                            "byte_len": len(data),
                            "bytes_hex": data.hex()})
        self._write_seq += 1
        self._record_mark = len(self.session.records()["records"])
        self._ops.extend(dict(op) for op in ops)

    def _harvest_partial_writes(self):
        records = self.session.records()["records"]
        for entry in records[self._record_mark:]:
            if entry.get("kind") != "write_chunk":
                continue
            chunk = bytes.fromhex(entry["bytes_hex"])
            self.writes.append({"seq": self._write_seq,
                                "phase": self.current["phase"],
                                "step": self.current["step"],
                                "byte_len": len(chunk),
                                "bytes_hex": chunk.hex(),
                                "partial": True})
            self._write_seq += 1
        self._record_mark = len(records)

    def pump_feed(self):
        fed = 0
        for entry in self.session.records()["records"]:
            if entry["kind"] != "read" or entry["seq"] <= self._fed_seq:
                continue
            self._fed_seq = entry["seq"]
            chunk = bytes.fromhex(entry["bytes_hex"])
            if entry.get("stream", "stdout") != "stdout":
                self.stderr_wire += chunk
                continue
            self.wire += chunk
            self._screen.feed(chunk)
            fed += len(chunk)
        return fed

    def _drain_raw_reads(self):
        """Collect already-observed raw reads independently of Screen.

        Runs only after a snapshot failure so a refused feed or a
        dead paint cannot drop the queued raw tail from the bundle.
        Never touches the Screen; sequence tracking keeps every
        byte exactly once.
        """
        for entry in self.session.records()["records"]:
            if entry["kind"] != "read" or entry["seq"] <= self._fed_seq:
                continue
            self._fed_seq = entry["seq"]
            chunk = bytes.fromhex(entry["bytes_hex"])
            if entry.get("stream", "stdout") != "stdout":
                self.stderr_wire += chunk
            else:
                self.wire += chunk

    def pump(self):
        self.session.pump(timeout=0.05)
        return self.pump_feed()

    def resize(self, cols, rows):
        """Resize the PTY then the decoder; return an isolated receipt.

        Strict positive ints with cols <= 400 and rows <= 200;
        already-captured reads drain at the old decoder size
        before the owned session ioctl/record, then the decoder
        follows. A decoder failure after a successful ioctl
        reports kernel/decoder divergence without rollback.
        The returned ledger entry is a mutable isolated copy;
        failed attempts consume no resize sequence. Neither
        step advances app geometry or the accepted step.
        """
        if type(cols) is not int or type(rows) is not int \
                or not 1 <= cols <= 400 \
                or not 1 <= rows <= 200:
            raise ValueError(
                "resize needs cols 1..400 and rows 1..200, got %r x %r"
                % (cols, rows))
        bound = self.session.snapshot()["budgets"]["max_records"]
        if len(self.session.records()["records"]) + 1 > bound:
            raise SessionError("record bound exceeded")
        old = self._decoder_dims
        self.pump_feed()
        self.session.resize(cols, rows)
        try:
            self._screen.resize(rows, cols)
        except Exception as failure:
            raise SessionError(
                "resize divergence: kernel %dx%d, decoder %dx%d: %s"
                % (cols, rows, old[0], old[1], failure)) from failure
        offset = None
        for record in self.session.records()["records"]:
            if record.get("kind") == "resize":
                offset = record.get("output_offset")
        if offset is None:
            raise SessionError("resize recorded no output offset")
        self._decoder_dims = (cols, rows)
        entry = {
            "old": {"cols": old[0], "rows": old[1]},
            "requested": {"cols": cols, "rows": rows},
            "kernel": {"cols": cols, "rows": rows},
            "decoder": {"cols": cols, "rows": rows},
            "last_accepted": {"cols": cols, "rows": rows},
            "resize_seq": self._resize_seq,
            "stdout_offset": offset,
        }
        self._resize_seq += 1
        self._resize_history.append(copy.deepcopy(entry))
        return copy.deepcopy(entry)

    def geometry_evidence(self):
        """Copied resize history plus separate app facts.

        App geometry stays unavailable until U2's fresh app
        witness; resizes never advance it or accepted_step.
        """
        return {
            "resizes": copy.deepcopy(self._resize_history),
            "app": copy.deepcopy(self._app_facts),
        }

    def witness_help(self, cols, rows, budget_s=10,
                     scroll=False):
        """Prove one fresh Help open; adopt app facts.

        Thin delegate: the narrow witness lives
        in help_witness.py.
        """
        return help_witness.witness_help(
            self, cols, rows, budget_s=budget_s,
            scroll=scroll)

    def _sample(self, rounds=5):
        """Bounded post-input pump sampling. Gives the app a chance to
        consume input before unchanged-state predicates are evaluated;
        never itself a completion claim."""
        for _ in range(rounds):
            self.pump()

    def lines(self):
        self.pump_feed()
        return list(self._screen.lines())

    def is_alive(self):
        return self.session.poll() is None

    def screen(self):
        lines = self.lines()
        if "Input reduction refused" in "\n".join(lines):
            raise AssertionError("input reduction refused")
        if not self.is_alive():
            raise AssertionError("child exited mid-scenario")
        return lines

    def wait_text(self, text, budget_s=10.0):
        return wait_for_text(self.pump, self.lines, self.is_alive,
                             text, budget_s)

    def wait_count(self, count, budget_s=10.0):
        return wait_until(
            lambda lines: len(circles_in(lines)) == count,
            self.pump, self.lines, self.is_alive, budget_s,
            label="%d circles" % count)

    def wait_anchored(self, title, count, budget_s=10.0):
        return wait_for_windows(self.pump, self.lines, self.is_alive,
                                title, count, budget_s)

    def wait_exit(self, budget_s=10.0):
        return wait_until(lambda lines: not self.is_alive(), self.pump,
                          self.lines, self.is_alive, budget_s,
                          require_alive=False, label="exit")

    def settle(self):
        """Bounded byte-quiet sampling aid. Never an action-completion
        predicate: every click/drag/type completes only on its semantic
        paint predicate."""
        return settle_quiet(self.pump, self.lines, self.is_alive,
                            quiet_s=0.2, budget_s=5.0)

    def click(self, col, row, expect, label, release_row=None,
              require_alive=True, budget_s=10.0):
        if release_row is None:
            release_row = row
        self.write(encode_mouse_press(col, row)
                   + encode_mouse_release(col, release_row),
                   ops=[{"op": "mouse_press", "x": col, "y": row},
                        {"op": "mouse_release", "x": col,
                         "y": release_row}])
        self._sample()
        wait_until(expect, self.pump, self.lines, self.is_alive,
                   budget_s, require_alive=require_alive, label=label)

    def drag(self, title, dy, expect_row, label, outside=False,
             budget_s=10.0):
        # Ordinal scope: last row-major anchored window is the front
        # (active) view, matching the original circles()[-1] drags.
        found = resolve_window(self.screen(), {"title": title,
                                               "which": "last"})
        x, y = found["title"]
        release_y = 100 if outside else y + dy
        self.write(encode_mouse_press(x, y)
                   + encode_mouse_move(x, y + dy)
                   + encode_mouse_release(x, release_y),
                   ops=[{"op": "mouse_press", "x": x, "y": y},
                        {"op": "mouse_move", "x": x, "y": y + dy},
                        {"op": "mouse_release", "x": x,
                         "y": release_y}])
        self._sample()
        wait_until(lambda lines: _row_is(lines, title, expect_row),
                   self.pump, self.lines, self.is_alive, budget_s,
                   label=label)
        return resolve_window(self.screen(), {"title": title,
                                              "which": "last"})["row"]

    def live_help(self):
        # 30s budgets plus a bounded pre-write drain: a view close
        # ahead of F1 can leave the workbench repainting (measured
        # ~10s of queued output after the step-5 close) before the
        # modal answer paints; 10s timed out on a healthy app.
        for _ in range(10):
            self.pump()
        self.write(encode_key("borland", "f1"),
                   ops=[{"op": "key", "name": "f1"}])
        wait_until(help_modal_visible, self.pump, self.lines,
                   self.is_alive, 30.0, label="help modal open")
        for _ in range(10):
            self.pump()
        self.write(encode_key("borland", "esc"),
                   ops=[{"op": "key", "name": "esc"}])
        wait_until(lambda lines: not help_modal_visible(lines),
                   self.pump, self.lines, self.is_alive, 30.0,
                   label="help closed")

    def write_failure_bundle(self, bundle_root, tag, phase, step,
                             predicate):
        trace = {"version": 1, "profile": "borland",
                 "clock_domain": "pty",
                 "dimensions": {"cols": COLUMNS, "rows": ROWS},
                 "fixtures": [{"name": self.path.name,
                               "byte_len": len(self.original_fixture),
                               "hex": self.original_fixture.hex()}],
                 "driver_chunks": [{"hex": entry["bytes_hex"],
                                    "byte_len": entry["byte_len"]}
                                   for entry in self.writes],
                 "actions": [dict(op) for op in self._ops]
                            + [{"op": "expect", "name": predicate}]}
        provenance = {"collection": "partial",
                      "app_args": [self.name, self.path.name],
                      "key_mode": "borland",
                      "dimensions": {"cols": COLUMNS, "rows": ROWS},
                      "environment": dict(APP_ENV)}
        if self._bound_binary_sha256 is None:
            provenance["binary_identity_available"] = False
        else:
            provenance["binary_sha256"] = self._bound_binary_sha256
        writer = BundleWriter(str(Path(bundle_root) / tag / "bundle"),
                              trace, provenance)
        try:
            lines = self.lines()
        except Exception as failure:
            lines = []
            screen_error = "%s: %s" % (type(failure).__name__, failure)
            self._drain_raw_reads()
        else:
            screen_error = None
        state = {"app": self.name, "phase": phase, "step": step,
                 "screen_tail": lines[-8:],
                 "circles": len(circles_in(lines)),
                 "screen_error": screen_error,
                 "writes": [dict(entry) for entry in self.writes],
                 "stderr_note": "stderr retained separately from "
                                "the master stream; never fed to paint",
                 "geometry_evidence": self.geometry_evidence()}
        writer.observe(
            failure_identity={"predicate": predicate, "step": step,
                              "state": phase},
            last_accepted_step=self.accepted_step,
            unmet_predicate=predicate,
            state=state,
            stdout=bytes(self.wire),
            stderr=bytes(self.stderr_wire),
            fixtures={self.path.name: self.original_fixture})
        try:
            evidence = self.session.close()
            self._closed = True
            cleanup = evidence.get("cleanup", evidence)
        except Exception as failure:
            cleanup = {"close_failed": "%s: %s"
                       % (type(failure).__name__, failure)}
        status = self.session.poll()
        if status is None:
            writer.finalize(outcome={"child_state": "running",
                                     "cleanup": cleanup})
        else:
            writer.finalize(outcome={"child_state": "exited",
                                     "exit_status": status,
                                     "cleanup": cleanup})
        return writer


def two_view_setup_bytes(path):
    """The sibling's exact one-shot two-view setup bytes.

    F3, the full fixture path, Enter, F10, Up, w, s: open the
    same document, then Window > Stack, byte-exact as
    tests/regression/test_sample_window_controls.py.
    The semantic encoder pins no F3/arrow entries, so this lane
    reuses the sibling's proven one-shot write instead of adding
    new key facts.
    """
    return b"\x1bOR" + os.fsencode(path) + b"\r\x1b[21~\x1b[Aws"


def run_window_controls(replay, check, bundles, tag):
    """Drive the nine-step window-controls scenario to acceptance.

    Shared extraction of the live control flow: launch expects
    the single-view paint (22d4e433), then an explicit two-view
    setup phase re-creates the overlapping views the scenario
    controls before step 0 is accepted. Steps 1-8 resolve,
    act, and verify through check, re-resolving close and
    circle targets before their second use. Failures write a
    bundle under bundles/tag before propagating; the replay
    always closes.
    """
    path = replay.path
    original = path.read_bytes()
    current = {"phase": "launch", "step": 0,
               "predicate": "launch paints one circle "
                            "and alpha"}
    replay.current = current
    try:
        replay.wait_count(1)
        replay.wait_text("alpha")
        # Bounded pre-write drain, the sibling's settle: idle
        # cursor frames keep the stream busy, so byte quiet is
        # unreachable; this only paces the one-shot setup past
        # the app's startup input flush.
        for _ in range(10):
            replay.pump()
        setup = two_view_setup_bytes(path)
        replay.write(setup, ops=[{"op": "text",
                                  "hex": setup.hex(),
                                  "byte_len": len(setup)}])
        current.update(predicate="setup opens a second view")
        replay.wait_count(2)
        replay.wait_anchored(path.name, 2)
        # The one-shot setup transits the sample's open-file dialog
        # ("Open file: Enter accepts / Esc cancels", the resize
        # driver's pinned title); hold until it is gone so step 0
        # accepts the settled two-view paint, not the transient.
        wait_until(
            lambda lines: len(circles_in(lines)) == 2
            and "Open file:" not in "\n".join(lines),
            replay.pump, replay.lines, replay.is_alive, 10.0,
            label="setup settled")
        replay.accepted_step = 0
        initial_y = resolve_window(
            replay.screen(),
            {"title": path.name, "which": "last"})["row"]
        current.update(phase="drag", step=1,
                       predicate="drag +5 returns")
        check.equal(replay.drag(path.name, 5, initial_y,
                                "drag +5 returns"),
                    initial_y)
        current.update(predicate="drag -2 lands")
        check.equal(replay.drag(path.name, -2, initial_y - 2,
                                "drag -2 lands"),
                    initial_y - 2)
        current.update(predicate="drag +2 returns")
        check.equal(replay.drag(path.name, 2, initial_y,
                                "drag +2 returns"),
                    initial_y)
        replay.accepted_step = 1
        current.update(step=2, predicate="outside release holds")
        for _ in range(16):
            check.equal(replay.drag(path.name, 5, initial_y,
                                    "outside release holds",
                                    outside=True),
                        initial_y)
        current.update(step=3, predicate="bytes after drags")
        check.equal(path.read_bytes(), original)
        replay.live_help()
        replay.accepted_step = 3
        current.update(step=4, predicate="offset release holds")
        found = resolve_window(replay.screen(),
                               {"title": path.name,
                                "which": "last"})
        x, y = found["close"]
        replay.click(x, y,
                     lambda lines: len(circles_in(lines)) == 2,
                     "offset release holds",
                     release_row=y + 2)
        check.equal(len(circles_in(replay.screen())), 2)
        current.update(step=5, predicate="close one view")
        found = resolve_window(replay.screen(),
                               {"title": path.name,
                                "which": "last"})
        check.equal(found["row"], initial_y)
        x, y = found["close"]
        replay.click(x, y,
                     lambda lines: len(circles_in(lines)) == 1,
                     "close one view")
        check.equal(path.read_bytes(), original)
        replay.live_help()
        replay.accepted_step = 5
        current.update(step=6, predicate="type marks dirty")
        typed = encode_text("borland", b"Z")
        replay.write(typed, ops=[{"op": "text",
                                  "hex": typed.hex(),
                                  "byte_len": len(typed)}])
        wait_until(
            lambda lines: status_visible(lines, True),
            replay.pump, replay.lines, replay.is_alive, 10.0,
            label="dirty status")
        check.contains("Zalpha", "\n".join(replay.screen()))
        replay.accepted_step = 6
        current.update(step=7, predicate="last view resists")
        x, y = circles_in(replay.screen())[0]
        replay.click(x, y,
                     lambda lines: len(circles_in(lines)) == 1,
                     "last view resists")
        check.equal(len(circles_in(replay.screen())), 1)
        check.equal(path.read_bytes(), original)
        current.update(step=8, predicate="final close exits")
        exit_xy = circles_in(replay.screen())[0]
        check.equal(exit_xy[1], y)
        x, y = exit_xy
        replay.click(x, y,
                     lambda lines: not replay.is_alive(),
                     "final close exits", require_alive=False)
        check.equal(replay.session.poll(), 0)
        replay.accepted_step = 8
    except Exception:
        replay.write_failure_bundle(bundles, tag, **current)
        raise
    finally:
        replay.close()


class WindowReplay(unittest.TestCase):
    def test_launch_paints_circles_and_keeps_exact_bytes(self):
        for name in ("borland_editor", "turbo_c"):
            with self.subTest(sample=name), tempfile.TemporaryDirectory(
                    prefix="timui-window-replay-") as directory:
                path = Path(directory) / "controls.c"
                original = b"alpha\r\n"
                path.write_bytes(original)
                replay = Replay(name, path)
                current = {"phase": "launch", "step": 0,
                           "predicate": "launch paints one circle "
                                        "and alpha"}
                replay.current = current
                try:
                    replay.wait_count(1)
                    replay.wait_text("alpha")
                    wait_until(
                        lambda lines: status_visible(lines, False),
                        replay.pump, replay.lines, replay.is_alive, 10.0,
                        label="saved status")
                    for _ in range(10):
                        replay.pump()
                    setup = two_view_setup_bytes(path)
                    replay.write(setup, ops=[{"op": "text",
                                              "hex": setup.hex(),
                                              "byte_len": len(setup)}])
                    current.update(predicate="setup opens a second view")
                    replay.wait_count(2)
                    replay.wait_anchored(path.name, 2)
                    wait_until(
                        lambda lines: len(circles_in(lines)) == 2
                        and "Open file:" not in "\n".join(lines),
                        replay.pump, replay.lines, replay.is_alive, 10.0,
                        label="setup settled")
                    lines = replay.screen()
                    self.assertEqual(len(circles_in(lines)), 2)
                    found = resolve_window(lines, {"title": "controls.c",
                                                   "which": "last"})
                    self.assertEqual(found["close"], circles_in(lines)[-1])
                    replay.accepted_step = 0
                    evidence = replay.close()
                    replay = None
                except Exception:
                    replay.write_failure_bundle(bundle_root(),
                                                bundle_tag("launch", name),
                                                **current)
                    raise
                finally:
                    if replay is not None:
                        replay.close()
                self.assertEqual(path.read_bytes(), original)
                self.assertEqual(evidence["cleanup"]["descendant_coverage"],
                                 "initial-group-only")

    def test_paint_reassembly_across_partitions(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-window-replay-") as directory:
            path = Path(directory) / "controls.c"
            path.write_bytes(b"alpha\r\n")
            replay = Replay("borland_editor", path)
            try:
                replay.wait_text("[●]")
                wire = bytes(replay.wire)
                self.assertGreater(len(wire), 0)
                first = Screen(ARGS.library, ROWS, COLUMNS, 16 << 20)
                second = Screen(ARGS.library, ROWS, COLUMNS, 16 << 20)
                try:
                    for offset in range(0, len(wire), 7):
                        first.feed(wire[offset:offset + 7])
                    for offset in range(len(wire)):
                        second.feed(wire[offset:offset + 1])
                    self.assertEqual(list(replay.lines()),
                                     list(first.lines()))
                    self.assertEqual(list(first.lines()),
                                     list(second.lines()))
                finally:
                    first.close()
                    second.close()
            finally:
                replay.close()

    def test_window_control_scenario(self):
        for name in ("borland_editor", "turbo_c"):
            with self.subTest(sample=name), tempfile.TemporaryDirectory(
                    prefix="timui-window-replay-") as directory:
                path = Path(directory) / "controls.c"
                original = b"alpha\r\n"
                path.write_bytes(original)
                replay = Replay(name, path)
                current = {"phase": "launch", "step": 0,
                           "predicate": "launch paints one circle "
                                        "and alpha"}
                replay.current = current
                try:
                    replay.wait_count(1)
                    replay.wait_text("alpha")
                    setup = two_view_setup_bytes(path)
                    replay.write(setup, ops=[{"op": "text",
                                              "hex": setup.hex(),
                                              "byte_len": len(setup)}])
                    current.update(predicate="setup opens a second view")
                    replay.wait_count(2)
                    replay.wait_anchored(path.name, 2)
                    replay.accepted_step = 0
                    initial_y = resolve_window(
                        replay.screen(),
                        {"title": path.name, "which": "last"})["row"]
                    # The +5 hold is provisional until the -2/+2
                    # transitions below prove the stream was consumed.
                    current.update(phase="drag", step=1,
                                   predicate="drag +5 returns")
                    self.assertEqual(replay.drag(path.name, 5, initial_y,
                                                 "drag +5 returns"),
                                     initial_y)
                    current.update(predicate="drag -2 lands")
                    self.assertEqual(replay.drag(path.name, -2, initial_y - 2,
                                                 "drag -2 lands"),
                                     initial_y - 2)
                    current.update(predicate="drag +2 returns")
                    self.assertEqual(replay.drag(path.name, 2, initial_y,
                                                 "drag +2 returns"),
                                     initial_y)
                    replay.accepted_step = 1
                    # Outside holds are provisional until the step-3
                    # Help cycle proves responsiveness.
                    current.update(step=2, predicate="outside release holds")
                    for _ in range(16):
                        self.assertEqual(
                            replay.drag(path.name, 5, initial_y,
                                        "outside release holds",
                                        outside=True),
                            initial_y)
                    current.update(step=3, predicate="bytes after drags")
                    self.assertEqual(path.read_bytes(), original)
                    # Help open/close transitions confirm step 2.
                    replay.live_help()
                    replay.accepted_step = 3
                    # Offset hold is provisional until the step-5
                    # close transition.
                    current.update(step=4, predicate="offset release holds")
                    found = resolve_window(replay.screen(),
                                           {"title": path.name,
                                            "which": "last"})
                    x, y = found["close"]
                    replay.click(x, y,
                                 lambda lines: len(circles_in(lines)) == 2,
                                 "offset release holds", release_row=y + 2)
                    self.assertEqual(len(circles_in(replay.screen())), 2)
                    # Close transition confirms the step-4 hold.
                    current.update(step=5, predicate="close one view")
                    replay.click(x, y,
                                 lambda lines: len(circles_in(lines)) == 1,
                                 "close one view")
                    self.assertEqual(path.read_bytes(), original)
                    replay.live_help()
                    replay.accepted_step = 5
                    current.update(step=6, predicate="type marks dirty")
                    typed = encode_text("borland", b"Z")
                    replay.write(typed, ops=[{"op": "text",
                                              "hex": typed.hex(),
                                              "byte_len": len(typed)}])
                    wait_until(
                        lambda lines: status_visible(lines, True),
                        replay.pump, replay.lines, replay.is_alive, 10.0,
                        label="dirty status")
                    self.assertIn("Zalpha", "\n".join(replay.screen()))
                    replay.accepted_step = 6
                    # Resist hold is provisional until the step-8
                    # exit transition.
                    current.update(step=7, predicate="last view resists")
                    x, y = circles_in(replay.screen())[0]
                    replay.click(x, y,
                                 lambda lines: len(circles_in(lines)) == 1,
                                 "last view resists")
                    self.assertEqual(len(circles_in(replay.screen())), 1)
                    self.assertEqual(path.read_bytes(), original)
                    # Exit transition confirms the step-7 hold.
                    current.update(step=8, predicate="final close exits")
                    replay.click(x, y,
                                 lambda lines: not replay.is_alive(),
                                 "final close exits", require_alive=False)
                    self.assertEqual(replay.session.poll(), 0)
                    replay.accepted_step = 8
                    evidence = replay.close()
                    replay = None
                except Exception:
                    replay.write_failure_bundle(bundle_root(),
                                                bundle_tag("scenario", name),
                                                **current)
                    raise
                finally:
                    if replay is not None:
                        replay.close()
                self.assertEqual(path.read_bytes(), original)
                self.assertEqual(evidence["cleanup"]["descendant_coverage"],
                                 "initial-group-only")


class _StubSession:
    def __init__(self, reads, exit_code=None):
        self._reads = list(reads)
        self._exit = exit_code
        self.written = bytearray()
        self.closed = False

    def write(self, payload):
        self.written += bytes(payload)

    def pump(self, timeout=0.0):
        del timeout
        return 0

    def records(self):
        return {"records": [{"kind": "read", "seq": index,
                             "bytes_hex": chunk.hex()}
                            for index, chunk in enumerate(self._reads)]}

    def poll(self):
        return self._exit

    def close(self):
        self.closed = True
        return {"cleanup": {"stub": True,
                            "descendant_coverage": "stub-none"}}


class _StubScreen:
    def __init__(self, paint, fail=False):
        self._paint = list(paint)
        self._fail = fail
        self.fed = bytearray()
        self.closed = False

    def feed(self, chunk):
        self.fed += chunk

    def lines(self):
        if self._fail:
            raise RuntimeError("vt snapshot failed")
        return list(self._paint)

    def close(self):
        self.closed = True


class _ReapingSession(_StubSession):
    def close(self):
        outcome = super().close()
        self._exit = 0
        return outcome


class _CountingScreen(_StubScreen):
    def __init__(self, paint, fail=False):
        super().__init__(paint, fail)
        self.close_calls = 0

    def close(self):
        self.close_calls += 1
        super().close()


class _TaggedSession(_StubSession):
    def __init__(self, reads, exit_code=None):
        super().__init__([], exit_code)
        self._tagged = [(stream, bytes(chunk))
                        for stream, chunk in reads]

    def records(self):
        return {"records": [{"kind": "read", "stream": stream,
                             "seq": index, "bytes_hex": chunk.hex(),
                             "byte_len": len(chunk)}
                            for index, (stream, chunk)
                            in enumerate(self._tagged)]}


class _EchoScreen(_StubScreen):
    def lines(self):
        return [bytes(self.fed).decode("ascii", "ignore")]


class _PrefixSession(_StubSession):
    def __init__(self, reads, sent):
        super().__init__(reads, None)
        self._sent = bytes(sent)
        self.attempts = 0

    def write(self, payload):
        del payload
        self.attempts += 1
        raise SessionError("input budget exhausted")

    def records(self):
        base = super().records()["records"]
        if not self.attempts:
            return {"records": base}
        chunk = {"kind": "write_chunk", "attempt": self.attempts,
                 "bytes_hex": self._sent.hex(),
                 "byte_len": len(self._sent), "offset": 0,
                 "seq": len(base)}
        return {"records": base + [chunk]}


class _FeedFailingScreen(_StubScreen):
    def feed(self, chunk):
        del chunk
        raise ScreenError("screen feed refused or byte budget exhausted")


_HELP_TITLE = "Help: Esc/F1 closes"


def _modal_top(number):
    """Captured 72-cell Help modal top row (live sample, 2026-10-23).

    Formula of help_oracles.help_paint_complete with the
    captured title text; the number is arbitrary because the
    driver anchor parses any positive uint64 fill+id suffix.
    """
    label = "[%d]" % (number,)
    fill = 72 - 1 - 3 - len(_HELP_TITLE) - len(label) - 3 - 1
    row = "╔[●]" + _HELP_TITLE + "═" * fill + label + "[↑]╗"
    assert len(row) == 72
    return row


def _script_paint(writes, fail_at):
    lines = [""] * ROWS
    front_gone = writes >= 24 and fail_at != 5
    # Single-view launch (22d4e433): writes == 0 paints one view;
    # the scripted two-view setup write is phase 1.
    if not front_gone:
        lines[2 if writes == 3 else 4] = "╔[●] controls.c ═══╗"
    if writes >= 1:
        lines[1] = "┌[●] controls.c ───┐"
    lines[10] = "Zalpha" if writes >= 27 else "alpha"
    if writes in (21, 25) and fail_at != 3:
        lines[20] = _modal_top(6)
    if writes >= 27:
        lines[ROWS - 1] = "1:1 INS Modified ok"
    else:
        lines[ROWS - 1] = "1:1 INS Saved ok"
    return lines


class _ScriptState:
    def __init__(self, fail_at):
        self.fail_at = fail_at
        self.writes = 0


class _ScriptSession:
    def __init__(self, state):
        self._state = state
        self.written = bytearray()
        self.closed = False

    def write(self, payload):
        self.written += bytes(payload)
        self._state.writes += 1

    def pump(self, timeout=0.0):
        del timeout
        return 0

    def records(self):
        return {"records": []}

    def poll(self):
        if self._state.writes >= 29 and self._state.fail_at != 8:
            return 0
        return None

    def close(self):
        self.closed = True
        return {"cleanup": {"descendant_coverage": "initial-group-only",
                            "script": True}}


class _ScriptScreen:
    def __init__(self, state):
        self._state = state
        self.fed = bytearray()
        self.closed = False

    def feed(self, chunk):
        self.fed += chunk

    def lines(self):
        return _script_paint(self._state.writes, self._state.fail_at)

    def close(self):
        self.closed = True


class _ScenarioScript:
    def __init__(self, fail_at):
        self.fail_at = fail_at
        self.original = None
        self.replays = []

    def __call__(self, name, path):
        state = _ScriptState(self.fail_at)
        replay = self.original(
            name, path,
            spawn=lambda *args, **kwargs: _ScriptSession(state),
            screen_factory=lambda *args, **kwargs: _ScriptScreen(state))
        self.replays.append(replay)
        return replay


class WindowBundleVerify(unittest.TestCase):
    def _replay(self, directory, reads, paint, exit_code=None,
                screen_fail=False):
        build = Path(directory) / "build"
        build.mkdir()
        (build / "borland_editor").write_bytes(b"stub-binary")
        path = Path(directory) / "controls.c"
        path.write_bytes(b"alpha\r\n")
        session = _StubSession(reads, exit_code)
        screen = _StubScreen(paint, screen_fail)
        saved, global_args = ARGS, argparse.Namespace(
            build=str(build), library="stub", bundle_dir=None)
        globals()["ARGS"] = global_args
        try:
            replay = Replay("borland_editor", path,
                            spawn=lambda *args, **kwargs: session,
                            screen_factory=lambda *args, **kwargs: screen)
        except Exception:
            globals()["ARGS"] = saved
            raise
        return replay, session, screen, saved

    def test_forced_failure_saves_primary_and_known_cleanup(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-window-bundle-verify-") as directory:
            replay, session, screen, saved = self._replay(
                directory, [b"\x1b[2J", b"alpha"], ["alpha"])
            try:
                replay.current = {"phase": "drag", "step": 1}
                replay.write(b"\x1b[<0;10;20M",
                             ops=[{"op": "mouse_press", "x": 10,
                                   "y": 20}])
                replay.accepted_step = 0
                replay.lines()
                replay.path.write_bytes(b"alpha\r\nZ")
                root = Path(directory) / "bundles"
                replay.write_failure_bundle(root, "verify-stub", "drag",
                                            1, "drag +5 returns")
            finally:
                globals()["ARGS"] = saved
                replay.close()
            bundle = root / "verify-stub" / "bundle"
            manifest = json.loads((bundle / "manifest.json").read_text())
            self.assertEqual(manifest["stage"], "final")
            self.assertEqual(manifest["last_accepted_step"], 0)
            self.assertEqual(manifest["failure_identity"],
                             {"predicate": "drag +5 returns", "step": 1,
                              "state": "drag"})
            trace = validate_trace(json.loads(
                (bundle / "trace.json").read_text()))
            self.assertEqual(trace["actions"],
                             [{"op": "mouse_press", "t_ms": None,
                               "x": 10, "y": 20},
                              {"op": "expect", "t_ms": None,
                               "name": "drag +5 returns"}])
            self.assertEqual(trace["driver_chunks"], [b"\x1b[<0;10;20M"])
            self.assertEqual(trace["fixtures"],
                             {"controls.c": b"alpha\r\n"})
            self.assertEqual((bundle / "fixtures" / "controls.c")
                             .read_bytes(), b"alpha\r\n")
            self.assertEqual((bundle / "streams" / "stdout.raw")
                             .read_bytes(), b"\x1b[2Jalpha")
            state = json.loads((bundle / "observed_state.json")
                               .read_text())
            self.assertEqual(state["screen_error"], None)
            self.assertEqual(state["writes"],
                             [{"seq": 0, "phase": "drag", "step": 1,
                               "byte_len": 11,
                               "bytes_hex": b"\x1b[<0;10;20M".hex()}])
            stage2 = manifest["stage2"]
            self.assertEqual(stage2["child_state"], "running")
            self.assertNotIn("exit_status", stage2)
            self.assertEqual(stage2["cleanup"],
                             {"stub": True,
                              "descendant_coverage": "stub-none"})
            self.assertTrue(session.closed)
            self.assertTrue(screen.closed)

    def test_screen_constructor_failure_leaves_no_child(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-window-lifecycle-") as directory:
            build = Path(directory) / "build"
            build.mkdir()
            (build / "borland_editor").write_bytes(b"stub-binary")
            path = Path(directory) / "controls.c"
            path.write_bytes(b"alpha\r\n")
            session = _StubSession([], None)
            calls = []

            def spawn(*args, **kwargs):
                calls.append(tuple(args))
                return session

            def raising(*args, **kwargs):
                raise ScreenError("missing shared library")

            saved = ARGS
            globals()["ARGS"] = argparse.Namespace(
                build=str(build), library="stub", bundle_dir=None)
            try:
                with self.assertRaises(ScreenError):
                    Replay("borland_editor", path, spawn=spawn,
                           screen_factory=raising)
            finally:
                globals()["ARGS"] = saved
            self.assertTrue(session.closed or not calls,
                            "owned PTY child left without cleanup after "
                            "Screen failure")

    def test_close_reaping_exit_zero_recorded_in_stage2(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-window-stage2-") as directory:
            build = Path(directory) / "build"
            build.mkdir()
            (build / "borland_editor").write_bytes(b"stub-binary")
            path = Path(directory) / "controls.c"
            path.write_bytes(b"alpha\r\n")
            session = _ReapingSession([b"alpha"], None)
            screen = _StubScreen(["alpha"])
            saved = ARGS
            globals()["ARGS"] = argparse.Namespace(
                build=str(build), library="stub", bundle_dir=None)
            try:
                replay = Replay("borland_editor", path,
                                spawn=lambda *args, **kwargs: session,
                                screen_factory=lambda *args, **kwargs: screen)
                try:
                    replay.current = {"phase": "drag", "step": 1}
                    replay.write(b"\x1b[<0;10;20M",
                                 ops=[{"op": "mouse_press", "x": 10,
                                       "y": 20}])
                    replay.accepted_step = 0
                    replay.lines()
                    root = Path(directory) / "bundles"
                    replay.write_failure_bundle(root, "verify-reap",
                                                "drag", 1,
                                                "drag +5 returns")
                finally:
                    replay.close()
            finally:
                globals()["ARGS"] = saved
            bundle = root / "verify-reap" / "bundle"
            manifest = json.loads((bundle / "manifest.json").read_text())
            self.assertEqual(manifest["stage"], "final")
            self.assertEqual(manifest["failure_identity"],
                             {"predicate": "drag +5 returns", "step": 1,
                              "state": "drag"})
            self.assertEqual(manifest["last_accepted_step"], 0)
            stage2 = manifest["stage2"]
            self.assertEqual(stage2["child_state"], "exited")
            self.assertEqual(stage2["exit_status"], 0)
            self.assertEqual(stage2["cleanup"],
                             {"stub": True,
                              "descendant_coverage": "stub-none"})

    def test_spawn_failure_closes_owned_screen(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-window-spawn-fail-") as directory:
            build = Path(directory) / "build"
            build.mkdir()
            (build / "borland_editor").write_bytes(b"stub-binary")
            path = Path(directory) / "controls.c"
            path.write_bytes(b"alpha\r\n")
            screen = _CountingScreen(["alpha"])
            calls = []

            def spawn(*args, **kwargs):
                calls.append(tuple(args))
                raise OSError("spawn refused")

            saved = ARGS
            globals()["ARGS"] = argparse.Namespace(
                build=str(build), library="stub", bundle_dir=None)
            try:
                with self.assertRaises(OSError):
                    Replay("borland_editor", path, spawn=spawn,
                           screen_factory=lambda *args, **kwargs: screen)
            finally:
                globals()["ARGS"] = saved
            self.assertEqual(len(calls), 1)
            self.assertEqual(screen.close_calls, 1)

    def test_stderr_retained_separately_from_paint(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-window-stderr-") as directory:
            build = Path(directory) / "build"
            build.mkdir()
            (build / "borland_editor").write_bytes(b"stub-binary")
            path = Path(directory) / "controls.c"
            path.write_bytes(b"alpha\r\n")
            session = _TaggedSession([("stdout", b"alpha"),
                                      ("stderr", b"oops\n")])
            screen = _StubScreen(["alpha"])
            saved = ARGS
            globals()["ARGS"] = argparse.Namespace(
                build=str(build), library="stub", bundle_dir=None)
            try:
                replay = Replay("borland_editor", path,
                                spawn=lambda *args, **kwargs: session,
                                screen_factory=lambda *args, **kwargs: screen)
                try:
                    replay.lines()
                    root = Path(directory) / "bundles"
                    replay.write_failure_bundle(root, "verify-stderr",
                                                "launch", 0,
                                                "launch paints circles")
                finally:
                    replay.close()
            finally:
                globals()["ARGS"] = saved
            self.assertEqual(bytes(replay.wire), b"alpha")
            self.assertEqual(bytes(screen.fed), b"alpha")
            bundle = root / "verify-stderr" / "bundle"
            self.assertEqual((bundle / "streams" / "stderr.raw")
                             .read_bytes(), b"oops\n")
            self.assertEqual((bundle / "streams" / "stdout.raw")
                             .read_bytes(), b"alpha")

    def test_stderr_text_cannot_satisfy_paint_readiness(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-window-stderr-ready-") as directory:
            path = Path(directory) / "controls.c"
            path.write_bytes(b"alpha\r\n")
            session = _TaggedSession([("stderr", b"ready")])
            screen = _EchoScreen(["boot"])
            replay = Replay("borland_editor", path,
                            spawn=lambda *args, **kwargs: session,
                            screen_factory=lambda *args, **kwargs: screen)
            try:
                with self.assertRaises(ReadinessError) as ctx:
                    replay.wait_text("ready", budget_s=0.2)
            finally:
                replay.close()
            self.assertIn("ready", str(ctx.exception))

    def test_untagged_reads_treated_as_master(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-window-untagged-") as directory:
            path = Path(directory) / "controls.c"
            path.write_bytes(b"alpha\r\n")
            session = _StubSession([b"alpha"], None)
            screen = _StubScreen(["alpha"])
            replay = Replay("borland_editor", path,
                            spawn=lambda *args, **kwargs: session,
                            screen_factory=lambda *args, **kwargs: screen)
            try:
                replay.lines()
            finally:
                replay.close()
            self.assertEqual(bytes(replay.wire), b"alpha")
            self.assertEqual(bytes(screen.fed), b"alpha")

    def test_partial_write_prefix_retained_from_session_records(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-window-prefix-") as directory:
            build = Path(directory) / "build"
            build.mkdir()
            (build / "borland_editor").write_bytes(b"stub-binary")
            path = Path(directory) / "controls.c"
            path.write_bytes(b"alpha\r\n")
            sent = b"\x1b[<0;10"
            session = _PrefixSession([b"alpha"], sent)
            screen = _StubScreen(["alpha"])
            saved = ARGS
            globals()["ARGS"] = argparse.Namespace(
                build=str(build), library="stub", bundle_dir=None)
            try:
                replay = Replay("borland_editor", path,
                                spawn=lambda *args, **kwargs: session,
                                screen_factory=lambda *args, **kwargs: screen)
                try:
                    replay.current = {"phase": "drag", "step": 1}
                    with self.assertRaises(SessionError):
                        replay.write(b"\x1b[<0;10;20M",
                                     ops=[{"op": "mouse_press", "x": 10,
                                           "y": 20}])
                    replay.lines()
                    root = Path(directory) / "bundles"
                    replay.write_failure_bundle(root, "verify-prefix",
                                                "drag", 1,
                                                "drag +5 returns")
                finally:
                    replay.close()
            finally:
                globals()["ARGS"] = saved
            bundle = root / "verify-prefix" / "bundle"
            manifest = json.loads((bundle / "manifest.json").read_text())
            self.assertEqual(manifest["stage"], "final")
            self.assertEqual(manifest["failure_identity"],
                             {"predicate": "drag +5 returns", "step": 1,
                              "state": "drag"})
            self.assertEqual(manifest["last_accepted_step"], None)
            trace = json.loads((bundle / "trace.json").read_text())
            self.assertEqual(trace["driver_chunks"],
                             [{"hex": sent.hex(),
                               "byte_len": len(sent)}])
            state = json.loads((bundle / "observed_state.json")
                               .read_text())
            hexes = [entry["bytes_hex"] for entry in state["writes"]]
            self.assertIn(sent.hex(), hexes)
            self.assertNotIn(b"\x1b[<0;10;20M".hex(), hexes)

    def test_feed_refusal_retains_raw_observed_bytes(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-window-feed-fail-") as directory:
            build = Path(directory) / "build"
            build.mkdir()
            (build / "borland_editor").write_bytes(b"stub-binary")
            path = Path(directory) / "controls.c"
            path.write_bytes(b"alpha\r\n")
            session = _StubSession([b"alpha", b"beta"], None)
            screen = _FeedFailingScreen(["paint"])
            saved = ARGS
            globals()["ARGS"] = argparse.Namespace(
                build=str(build), library="stub", bundle_dir=None)
            try:
                replay = Replay("borland_editor", path,
                                spawn=lambda *args, **kwargs: session,
                                screen_factory=lambda *args, **kwargs: screen)
                try:
                    with self.assertRaises(ScreenError):
                        replay.pump_feed()
                    self.assertEqual(bytes(replay.wire), b"alpha")
                    with self.assertRaises(ScreenError):
                        replay.pump_feed()
                    self.assertEqual(bytes(replay.wire), b"alphabeta")
                    root = Path(directory) / "bundles"
                    replay.write_failure_bundle(root, "verify-feed",
                                                "launch", 0,
                                                "launch paints circles")
                finally:
                    replay.close()
            finally:
                globals()["ARGS"] = saved
            bundle = root / "verify-feed" / "bundle"
            self.assertEqual((bundle / "streams" / "stdout.raw")
                             .read_bytes(), b"alphabeta")

    def test_feed_refusal_keeps_longer_queued_raw_tail(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-window-feed-tail-") as directory:
            build = Path(directory) / "build"
            build.mkdir()
            (build / "borland_editor").write_bytes(b"stub-binary")
            path = Path(directory) / "controls.c"
            path.write_bytes(b"alpha\r\n")
            session = _TaggedSession([("stdout", b"one"),
                                      ("stderr", b"err-a\n"),
                                      ("stdout", b"two"),
                                      ("stderr", b"err-b\n"),
                                      ("stdout", b"three")])
            screen = _FeedFailingScreen(["paint"])
            saved = ARGS
            globals()["ARGS"] = argparse.Namespace(
                build=str(build), library="stub", bundle_dir=None)
            try:
                replay = Replay("borland_editor", path,
                                spawn=lambda *args, **kwargs: session,
                                screen_factory=lambda *args, **kwargs: screen)
                try:
                    with self.assertRaises(ScreenError):
                        replay.pump_feed()
                    root = Path(directory) / "bundles"
                    replay.write_failure_bundle(root, "verify-tail",
                                                "launch", 0,
                                                "launch paints circles")
                finally:
                    replay.close()
            finally:
                globals()["ARGS"] = saved
            bundle = root / "verify-tail" / "bundle"
            self.assertEqual((bundle / "streams" / "stdout.raw")
                             .read_bytes(), b"onetwothree")
            self.assertEqual((bundle / "streams" / "stderr.raw")
                             .read_bytes(), b"err-a\nerr-b\n")
            state = json.loads((bundle / "observed_state.json")
                               .read_text())
            self.assertIn("refused", state["screen_error"])

    def _run_scripted_scenario(self, fail_at):
        script = _ScenarioScript(fail_at)
        script.original = Replay
        null_subtest = lambda *args, **kwargs: contextlib.nullcontext()
        with tempfile.TemporaryDirectory(
                prefix="timui-window-scripted-") as directory:
            build = Path(directory) / "build"
            build.mkdir()
            (build / "borland_editor").write_bytes(b"stub-binary")
            (build / "turbo_c").write_bytes(b"stub-binary")
            bundles = Path(directory) / "bundles"
            saved = ARGS
            globals()["ARGS"] = argparse.Namespace(
                build=str(build), library="stub",
                bundle_dir=str(bundles))
            module = sys.modules[__name__]
            patched_replay = mock.patch.object(module, "Replay", script)
            patched_subtest = mock.patch.object(
                WindowReplay, "subTest", null_subtest)
            try:
                with patched_replay, patched_subtest:
                    try:
                        driver = WindowReplay()
                        driver.test_window_control_scenario()
                    except ReadinessError as failure:
                        error = failure
                    else:
                        error = None
            finally:
                globals()["ARGS"] = saved
            manifests = {}
            for dated in sorted(bundles.glob("scenario-*")):
                manifest = dated / "bundle" / "manifest.json"
                manifests[dated.name] = json.loads(manifest.read_text())
        return script, error, manifests

    def test_hold2_failed_help_keeps_previous_acceptance(self):
        _, error, manifests = self._run_scripted_scenario(3)
        self.assertIsNotNone(error)
        self.assertEqual(len(manifests), 1)
        manifest = next(iter(manifests.values()))
        self.assertEqual(manifest["failure_identity"]["step"], 3)
        self.assertEqual(manifest["last_accepted_step"], 1)

    def test_hold4_failed_close_keeps_previous_acceptance(self):
        _, error, manifests = self._run_scripted_scenario(5)
        self.assertIsNotNone(error)
        self.assertEqual(len(manifests), 1)
        manifest = next(iter(manifests.values()))
        self.assertEqual(manifest["failure_identity"]["step"], 5)
        self.assertEqual(manifest["last_accepted_step"], 3)

    def test_hold7_failed_exit_keeps_previous_acceptance(self):
        _, error, manifests = self._run_scripted_scenario(8)
        self.assertIsNotNone(error)
        self.assertEqual(len(manifests), 1)
        manifest = next(iter(manifests.values()))
        self.assertEqual(manifest["failure_identity"]["step"], 8)
        self.assertEqual(manifest["last_accepted_step"], 6)

    def test_successful_confirmations_advance_acceptance(self):
        script, error, manifests = self._run_scripted_scenario(None)
        self.assertIsNone(error)
        self.assertEqual(manifests, {})
        self.assertEqual([replay.accepted_step
                          for replay in script.replays], [8, 8])

    def test_bundle_survives_vt_snapshot_failure(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-window-bundle-verify-") as directory:
            replay, session, screen, saved = self._replay(
                directory, [b"alpha"], ["alpha"], exit_code=0,
                screen_fail=True)
            try:
                root = Path(directory) / "bundles"
                replay.write_failure_bundle(root, "verify-vt", "launch",
                                            0, "launch paints circles")
            finally:
                globals()["ARGS"] = saved
                replay.close()
            bundle = root / "verify-vt" / "bundle"
            manifest = json.loads((bundle / "manifest.json").read_text())
            self.assertEqual(manifest["stage"], "final")
            self.assertEqual(manifest["last_accepted_step"], None)
            trace = validate_trace(json.loads(
                (bundle / "trace.json").read_text()))
            self.assertEqual(trace["actions"],
                             [{"op": "expect", "t_ms": None,
                               "name": "launch paints circles"}])
            self.assertEqual(trace["driver_chunks"], [])
            state = json.loads((bundle / "observed_state.json")
                               .read_text())
            self.assertIn("vt snapshot failed", state["screen_error"])
            stage2 = manifest["stage2"]
            self.assertEqual(stage2["child_state"], "exited")
            self.assertEqual(stage2["exit_status"], 0)
            self.assertTrue(session.closed)
            self.assertTrue(screen.closed)


class WindowMakeReachability(unittest.TestCase):
    def _scope_text(self):
        # This repository declares every lane in the one root Makefile, so
        # the scope is the Makefile text before the window target itself.
        root = HERE.parent.parent
        lines = (root / "Makefile").read_text().splitlines()
        hits = [index for index, line in enumerate(lines)
                if line.startswith("ui-replay-window:")]
        self.assertEqual(len(hits), 1,
                         "ui-replay-window target moved or duplicated")
        return root, lines[hits[0]], "\n".join(lines[:hits[0]])

    def test_window_prereqs_use_earlier_defined_variables(self):
        root, own, scope = self._scope_text()
        del root
        variables = re.findall(r"\$\(([^()]+)\)",
                               own.split(":", 1)[1])
        self.assertTrue(variables,
                        "window target names no prerequisite variable")
        for var in variables:
            pattern = r"^%s\s*[:?+]?=" % re.escape(var)
            self.assertTrue(re.search(pattern, scope, re.MULTILINE),
                            "$(%s) is not defined before the "
                            "ui-replay-window prerequisites expand" % var)

    def test_window_library_prereq_reaches_built_object(self):
        root = HERE.parent.parent
        completed = subprocess.run(
            ["make", "-n", "ui-replay-window"],
            cwd=str(root), capture_output=True, text=True,
            timeout=60)
        self.assertEqual(completed.returncode, 0,
                         msg=completed.stderr[-2000:])
        match = re.search(r"--library\s+(\S+)", completed.stdout)
        self.assertTrue(match, "dry run names no --library path:\n"
                        + completed.stdout[-2000:])
        self.assertTrue(os.path.isfile(match.group(1)),
                        "window gate library unreachable: %s"
                        % match.group(1))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--build", required=True)
    parser.add_argument("--library", required=True)
    parser.add_argument("--bundle-dir", default=None)
    ARGS, rest = parser.parse_known_args()
    unittest.main(argv=[__file__, *rest])
