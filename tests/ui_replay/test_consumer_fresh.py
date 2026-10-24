#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Closed fresh consumer entry (lane A, A11 slice 3).

Fast tests only, no live apps: parse-before-builder order,
measured binding through a fake Make, exact final-map
verification, separate exit/reap/completion evidence, and the
shared nine-step helper re-resolution controls with scripted
paints. Only this measured workflow qualifies fresh-build A11;
consume_window_controls stays the provided-receipt lower helper.
"""
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

from consumer_v1 import consume_fresh_window_controls
from build_receipt import BuildError
from scenario_v1 import ScenarioError
from test_build_receipt import FakeMake, plant_root
from test_scenario_v1 import encode, golden_document
from test_window_replay import run_window_controls

ALPHA = b"alpha\r\n"


class _StubSession:
    def __init__(self, poll_result=None):
        self._poll = poll_result
        self.closed = False

    def write(self, payload):
        pass

    def pump(self, timeout=0.0):
        return None

    def records(self):
        return {"records": []}

    def poll(self):
        return self._poll

    def close(self):
        self.closed = True
        return {"cleanup": {"descendant_coverage": "initial-group-only",
                            "reaped": self._poll is not None,
                            "group_alive": False,
                            "within_budget": True,
                            "teardown_error": None},
                "close": {"within_budget": True}}


class _StubScreen:
    def __init__(self, library, rows, cols, cap):
        self.closed = False

    def lines(self):
        return []

    def feed(self, chunk):
        pass

    def close(self):
        self.closed = True


def make_spawn(session, calls):
    def spawn(argv, cols=0, rows=0, env=None, budgets=None):
        calls.append({"argv": [str(part) for part in argv]})
        return session
    return spawn


def make_screen_factory(screens):
    def factory(library, rows, cols, cap):
        screen = _StubScreen(library, rows, cols, cap)
        screens.append(screen)
        return screen
    return factory


def trivial_driver(replay, check, bundle_dir, tag):
    replay.accepted_step = 8


class FreshEntry(unittest.TestCase):
    def test_builder_spy_order_malformed_first(self):
        def spy(argv, cwd):
            raise AssertionError("builder called")

        with tempfile.TemporaryDirectory(
                prefix="timui-consume-fresh-") as parent:
            with self.assertRaises(ScenarioError) as caught:
                consume_fresh_window_controls(
                    b"not json{", repo_root=parent,
                    run_parent=parent, library="stub",
                    bundle_dir=str(Path(parent) / "bundles"),
                    make_runner=spy)
            self.assertEqual(caught.exception.raw, b"not json{")
            self.assertEqual(list(Path(parent).iterdir()), [])

    def test_full_measured_binding(self):
        raw = encode(golden_document())
        with tempfile.TemporaryDirectory(
                prefix="timui-consume-fresh-") as parent:
            root = Path(parent) / "root"
            plant_root(root)
            runner = FakeMake("borland_editor")
            session = _StubSession(poll_result=0)
            screens = []
            calls = []
            result = consume_fresh_window_controls(
                raw, repo_root=str(root), run_parent=parent,
                library="stub",
                bundle_dir=str(Path(parent) / "bundles"),
                make_runner=runner,
                spawn=make_spawn(session, calls),
                screen_factory=make_screen_factory(screens),
                driver=trivial_driver)
            self.assertEqual(result["files"],
                             {"controls.c": ALPHA})
            self.assertEqual(result["accepted_step"], 8)
            self.assertTrue(result["reaped"])
            self.assertTrue(result["completed"])
            self.assertEqual(result["exit_status"], 0)
            make_argv = runner.calls[0]["argv"]
            self.assertIn("build-borland-samples", make_argv)
            build_dirs = [part.split("=", 1)[1] for part in
                          make_argv if part.startswith(
                              "BLDDIR=")]
            self.assertEqual(len(build_dirs), 1)
            self.assertEqual(
                calls[0]["argv"][0],
                str(Path(build_dirs[0]) / "borland_editor"))
            self.assertEqual(runner.calls[0]["cwd"], str(root))

    def test_builder_failure_no_spawn_no_fixture(self):
        raw = encode(golden_document())
        with tempfile.TemporaryDirectory(
                prefix="timui-consume-fresh-") as parent:
            root = Path(parent) / "root"
            plant_root(root)
            runner = FakeMake("borland_editor", status=1)
            calls = []
            with self.assertRaises(BuildError):
                consume_fresh_window_controls(
                    raw, repo_root=str(root),
                    run_parent=parent, library="stub",
                    bundle_dir=str(Path(parent) / "bundles"),
                    make_runner=runner,
                    spawn=make_spawn(_StubSession(), calls),
                    screen_factory=make_screen_factory([]),
                    driver=trivial_driver)
            self.assertEqual(calls, [])
            fixtures = list(Path(parent).rglob("controls.c"))
            self.assertEqual(fixtures, [])

    def test_unreaped_never_completes(self):
        raw = encode(golden_document())
        with tempfile.TemporaryDirectory(
                prefix="timui-consume-fresh-") as parent:
            root = Path(parent) / "root"
            plant_root(root)
            runner = FakeMake("borland_editor")
            session = _StubSession(poll_result=None)
            result = consume_fresh_window_controls(
                raw, repo_root=str(root),
                run_parent=parent, library="stub",
                bundle_dir=str(Path(parent) / "bundles"),
                make_runner=runner,
                spawn=make_spawn(session, []),
                screen_factory=make_screen_factory([]),
                driver=trivial_driver)
            self.assertEqual(result["accepted_step"], 8)
            self.assertFalse(result["reaped"])
            self.assertFalse(result["completed"])
            self.assertIsNone(result["exit_status"])
            fixtures = list(Path(parent).rglob("controls.c"))
            self.assertEqual(len(fixtures), 1)
            self.assertEqual(fixtures[0].read_bytes(), ALPHA)

    def test_reaped_success_completes_and_prunes(self):
        raw = encode(golden_document())
        with tempfile.TemporaryDirectory(
                prefix="timui-consume-fresh-") as parent:
            root = Path(parent) / "root"
            plant_root(root)
            runner = FakeMake("borland_editor")
            result = consume_fresh_window_controls(
                raw, repo_root=str(root),
                run_parent=parent, library="stub",
                bundle_dir=str(Path(parent) / "bundles"),
                make_runner=runner,
                spawn=make_spawn(_StubSession(poll_result=0),
                                 []),
                screen_factory=make_screen_factory([]),
                driver=trivial_driver)
            self.assertTrue(result["completed"])
            self.assertEqual(
                sorted(entry.name
                       for entry in Path(parent).iterdir()
                       if entry.name not in ("root", "root-dep")),
                ["fresh-build"])

    def test_mutated_final_map_refused_and_retained(self):
        def mutating(replay, check, bundle_dir, tag):
            Path(replay.path).write_bytes(b"corrupt!")
            replay.accepted_step = 8

        raw = encode(golden_document())
        with tempfile.TemporaryDirectory(
                prefix="timui-consume-fresh-") as parent:
            root = Path(parent) / "root"
            plant_root(root)
            runner = FakeMake("borland_editor")
            with self.assertRaises(AssertionError):
                consume_fresh_window_controls(
                    raw, repo_root=str(root),
                    run_parent=parent, library="stub",
                    bundle_dir=str(Path(parent) / "bundles"),
                    make_runner=runner,
                    spawn=make_spawn(
                        _StubSession(poll_result=0), []),
                    screen_factory=make_screen_factory([]),
                    driver=mutating)
            fixtures = list(Path(parent).rglob("controls.c"))
            self.assertEqual(len(fixtures), 1)
            self.assertEqual(fixtures[0].read_bytes(),
                             b"corrupt!")
            self.assertFalse((Path(parent) / "bundles").exists())

    def test_extra_file_refused_and_retained(self):
        def planting(replay, check, bundle_dir, tag):
            (Path(replay.path).parent / "extra.txt").write_text(
                "stray\n")
            replay.accepted_step = 8

        raw = encode(golden_document())
        with tempfile.TemporaryDirectory(
                prefix="timui-consume-fresh-") as parent:
            root = Path(parent) / "root"
            plant_root(root)
            runner = FakeMake("borland_editor")
            with self.assertRaises(AssertionError):
                consume_fresh_window_controls(
                    raw, repo_root=str(root),
                    run_parent=parent, library="stub",
                    bundle_dir=str(Path(parent) / "bundles"),
                    make_runner=runner,
                    spawn=make_spawn(
                        _StubSession(poll_result=0), []),
                    screen_factory=make_screen_factory([]),
                    driver=planting)
            fixtures = list(Path(parent).rglob("controls.c"))
            self.assertEqual(len(fixtures), 1)
            extras = list(Path(parent).rglob("extra.txt"))
            self.assertEqual(len(extras), 1)


def _seg(indent):
    return (" " * indent
            + "\u250c\u2500 controls.c [\u25cf] \u2500\u2510")


def _paint(segments, status="INS Saved", zalpha=False):
    lines = [""] * 81
    for row, indent in segments:
        lines[row] = _seg(indent)
    if zalpha:
        lines[30] = "Zalpha body text"
    lines[80] = status
    return lines


_STAGE_0 = _paint([(10, 2), (20, 2)])
_STAGE_0B = _paint([(10, 2), (20, 6)])
_STAGE_1 = _paint([(20, 2)])
_STAGE_2 = _paint([(20, 2)], status="INS Modified", zalpha=True)
_STAGE_2B = _paint([(20, 6)], status="INS Modified", zalpha=True)


class _ScriptReplay:
    # Re-pinned for the single-view launch reconciliation, I07:
    # the driver's two-view setup write lands before any click
    # (writes=1) and the typed write makes writes=2, so the
    # (clicks, writes) stage keys shift accordingly.
    STAGES = {(0, 1): _STAGE_0, (1, 1): _STAGE_0B,
              (2, 1): _STAGE_1, (2, 2): _STAGE_2,
              (3, 2): _STAGE_2B}

    def __init__(self, path):
        self.name = "borland_editor"
        self.path = path
        self.current = {}
        self._accepted_step = None
        self.accepted_log = []
        self.calls = []
        self.clicks = 0
        self.writes = 0
        self.session = SimpleNamespace(poll=lambda: 0)
        self.closed = False

    @property
    def accepted_step(self):
        return self._accepted_step

    @accepted_step.setter
    def accepted_step(self, value):
        self._accepted_step = value
        self.accepted_log.append(value)

    def _paint(self):
        return list(self.STAGES.get((self.clicks, self.writes),
                                    _STAGE_2B))

    def screen(self):
        return self._paint()

    def lines(self):
        return self._paint()

    def pump(self):
        return 0

    def is_alive(self):
        return True

    def wait_count(self, count, budget_s=10.0):
        self.calls.append(("wait_count", count))

    def wait_text(self, text, budget_s=10.0):
        self.calls.append(("wait_text", text))

    def wait_anchored(self, title, count, budget_s=10.0):
        self.calls.append(("wait_anchored", title, count))

    def live_help(self):
        self.calls.append(("live_help",))

    def drag(self, title, dy, expect_row, label, outside=False,
             budget_s=10.0):
        self.calls.append(("drag", title, dy, expect_row,
                           label, outside))
        return expect_row

    def click(self, col, row, expect, label, release_row=None,
              require_alive=True, budget_s=10.0):
        self.calls.append(("click", col, row, label))
        self.clicks += 1

    def write(self, payload, ops=()):
        self.calls.append(("write", bytes(payload)))
        self.writes += 1

    def close(self):
        self.closed = True
        return {"cleanup": {"descendant_coverage":
                            "initial-group-only"}}


class _Check:
    def __init__(self, case):
        self.case = case
        self.equal_calls = []
        self.contains_calls = []

    def equal(self, first, second, msg=None):
        self.equal_calls.append((first, second, msg))
        self.case.assertEqual(first, second, msg)

    def contains(self, member, container, msg=None):
        self.contains_calls.append((member, container, msg))
        self.case.assertIn(member, container, msg)


def run_scripted(case, directory):
    path = Path(directory) / "controls.c"
    path.write_bytes(ALPHA)
    replay = _ScriptReplay(path)
    check = _Check(case)
    run_window_controls(replay, check,
                        Path(directory) / "bundles",
                        "fresh-test-tag")
    return replay, check


class SharedHelperFreshness(unittest.TestCase):
    def test_close_reresolved_between_step4_and_step5(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-shared-helper-") as directory:
            replay, _ = run_scripted(self, directory)
            clicks = [(call[1], call[2]) for call in
                      replay.calls if call[0] == "click"]
            self.assertEqual(clicks[0], (17, 20))
            self.assertEqual(clicks[1], (21, 20))

    def test_circle_reresolved_between_step7_and_step8(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-shared-helper-") as directory:
            replay, _ = run_scripted(self, directory)
            clicks = [(call[1], call[2]) for call in
                      replay.calls if call[0] == "click"]
            self.assertEqual(clicks[2], (17, 20))
            self.assertEqual(clicks[3], (21, 20))

    def test_acceptance_sequence_and_assert_inventory(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-shared-helper-") as directory:
            replay, check = run_scripted(self, directory)
            self.assertEqual(replay.accepted_log,
                             [0, 1, 3, 5, 6, 8])
            self.assertEqual(len(check.equal_calls), 27)
            self.assertEqual(len(check.contains_calls), 1)
            self.assertTrue(replay.closed)


if __name__ == "__main__":
    unittest.main()
