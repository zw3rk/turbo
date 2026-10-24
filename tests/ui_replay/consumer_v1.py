# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Closed scenario consumers (lane A, A11 slice 3).

Provided-receipt lower entry plus the fresh measured
entry with strict completion validation: exact final
files, prelaunch parse/build/binary binding, and owned
cleanup with prune-on-completion retention otherwise.
"""
import shutil
import sys
import tempfile
from pathlib import Path

_HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(_HERE.parent / "ui_vterm"))

from build_receipt import (BuildError, fresh_make_receipt,
                           verify_binary)
from scenario_v1 import (ScenarioError, parse_scenario,
                         reconstruct_fixture)
import test_window_replay as twr

FINAL_STEP = 8
SCREEN_CAP = 16 << 20


class _Check:
    """Per-step driver check with assertion helpers."""

    def __call__(self, step):
        if not isinstance(step, int) or step < 0:
            raise AssertionError(
                "check step must be a step index")
        return None

    def equal(self, first, second, msg=None):
        if first != second:
            raise AssertionError(msg or "check equal failed")

    def contains(self, member, container, msg=None):
        if member not in container:
            raise AssertionError(
                msg or "check contains failed")


class _ConsumerReplay(twr.Replay):
    """Production replay bound to consumer-owned resources.

    Reuses every production driver method; only construction
    takes explicit per-instance config (no global ARGS) and
    close caches evidence so the core finally still reports
    verdicts after the default driver already closed.
    """

    def __init__(self, name, path, session, screen, build):
        self.name = name
        self.path = path
        self.original_fixture = path.read_bytes()
        self._screen = screen
        self.session = session
        self._bundle_build = build
        self._bound_binary_sha256 = None
        self.wire = bytearray()
        self.stderr_wire = bytearray()
        self.writes = []
        self._ops = []
        self.current = {"phase": "launch", "step": 0}
        self.accepted_step = None
        self._write_seq = 0
        self._record_mark = 0
        self._fed_seq = -1
        self._decoder_dims = (twr.COLUMNS, twr.ROWS)
        self._resize_seq = 0
        self._resize_history = []
        self._closed = False
        self._screen_closed = False
        self._help_opens = 0
        self._app_facts = {"available": False, "dimensions": None}
        self._evidence = None

    def close(self):
        try:
            if self._closed:
                return self._evidence
            self._closed = True
            self._evidence = self.session.close()
            return self._evidence
        finally:
            if not self._screen_closed:
                self._screen_closed = True
                self._screen.close()


def _default_spawn():
    from pty_session import PTYSession
    return PTYSession.spawn


def _default_screen_factory():
    from screen_bridge import Screen
    return Screen


def _default_driver():
    from test_window_replay import run_window_controls
    return run_window_controls


def _live_env_budgets():
    import test_window_replay as twr
    return dict(twr.APP_ENV), twr.replay_budgets()


def _bind_receipt(receipt, scenario, build_dir):
    if not isinstance(receipt, dict):
        raise BuildError("receipt must be a mapping")
    try:
        app = receipt["app"]
        expected = receipt["binary"]["sha256"]
    except (KeyError, TypeError):
        raise BuildError(
            "receipt lacks app/binary identity")
    if app != scenario["app"]:
        raise BuildError(
            "receipt app does not match scenario")
    if not isinstance(expected, str):
        raise BuildError(
            "receipt binary sha256 must be text")
    binary = Path(build_dir) / app
    verify_binary(binary, expected)
    return app, binary, expected


def _run_core(raw, receipt, build_dir, library, run_parent,
              bundle_dir, spawn, screen_factory, driver,
              prune):
    scenario = parse_scenario(raw)
    _, binary, expected = _bind_receipt(
        receipt, scenario, build_dir)
    run_dir = Path(tempfile.mkdtemp(prefix="run-",
                                    dir=str(run_parent)))
    fixture = reconstruct_fixture(scenario, run_dir)
    if screen_factory is None:
        screen_factory = _default_screen_factory()
    rows = scenario["dimensions"]["rows"]
    cols = scenario["dimensions"]["cols"]
    screen = screen_factory(library, rows, cols,
                            SCREEN_CAP)
    try:
        verify_binary(binary, expected)
    except BuildError:
        screen.close()
        raise
    try:
        if spawn is None:
            spawn = _default_spawn()
        env, budgets = _live_env_budgets()
    except Exception:
        screen.close()
        raise
    try:
        session = spawn([str(binary), str(fixture)],
                        cols=cols, rows=rows, env=env,
                        budgets=budgets)
    except Exception:
        screen.close()
        raise
    try:
        replay = _ConsumerReplay(scenario["app"], fixture,
                                 session, screen, build_dir)
    except Exception:
        try:
            session.close()
        finally:
            screen.close()
        raise
    replay._bound_binary_sha256 = expected
    try:
        if driver is None:
            driver = _default_driver()
    except Exception:
        replay.close()
        raise
    try:
        driver(replay, _Check(), str(bundle_dir),
               run_dir.name)
    finally:
        evidence = replay.close()
    status = session.poll()
    files = {}
    for path in sorted(run_dir.rglob("*")):
        if path.is_file():
            files[path.relative_to(run_dir).as_posix()] = \
                path.read_bytes()
    reaped = status is not None
    if prune and reaped:
        shutil.rmtree(run_dir)
    evidence = evidence or {}
    return {"files": files,
            "accepted_step": replay.accepted_step,
            "exit_status": status,
            "reaped": reaped,
            "cleanup": evidence.get("cleanup"),
            "close": evidence.get("close")}, run_dir


def consume_window_controls(raw, receipt, build_dir,
                            library, run_parent, bundle_dir,
                            spawn=None, screen_factory=None,
                            driver=None):
    """Replay one scenario against a provided receipt.

    Returns files, accepted step, exit status, reap
    state, and the session close verdicts. Prunes the
    owned run directory on driver success with a reaped
    child; any failure retains everything.
    """
    result, _ = _run_core(
        raw, receipt, build_dir, library, run_parent,
        bundle_dir, spawn, screen_factory, driver,
        prune=True)
    return result


def consume_fresh_window_controls(raw, repo_root,
                                  run_parent, library,
                                  bundle_dir, make_runner,
                                  spawn=None,
                                  screen_factory=None,
                                  driver=None,
                                  evidence=None):
    """Build fresh, replay, and validate completion.

    Measures a fresh receipt, replays through the
    provided-receipt core without pruning, verifies
    the exact final file map, then completes only on
    driver success at the final step with exit zero, a
    reaped leader, a clean initial group, and an
    in-budget close. Prunes the run directory only on
    completion; the measured build is always retained.
    Opaque caller evidence is forwarded unvalidated
    into the measured receipt.
    """
    scenario = parse_scenario(raw)
    output = Path(run_parent) / "fresh-build"
    receipt = fresh_make_receipt(
        scenario["app"], repo_root, output, make_runner,
        evidence=evidence)
    result, run_dir = _run_core(
        raw, receipt, str(output), library, run_parent,
        bundle_dir, spawn, screen_factory, driver,
        prune=False)
    expected = {scenario["fixture"]["name"]:
                bytes.fromhex(
                    scenario["fixture"]["data_hex"])}
    if result["files"] != expected:
        raise AssertionError(
            "final file map does not match scenario")
    cleanup = result["cleanup"] or {}
    close = result["close"] or {}
    completed = (result["accepted_step"] == FINAL_STEP
                 and result["exit_status"] == 0
                 and result["reaped"] is True
                 and cleanup.get("reaped") is True
                 and cleanup.get("group_alive") is False
                 and cleanup.get("within_budget") is True
                 and cleanup.get("descendant_coverage")
                 == "initial-group-only"
                 and "teardown_error" in cleanup
                 and cleanup.get("teardown_error") is None
                 and close.get("within_budget") is True)
    result["completed"] = completed
    if completed:
        shutil.rmtree(run_dir)
    return result
