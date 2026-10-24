#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Relative-path fresh-build receipt guards (lane A, A11 slice 2).

Caller-based normalization contract, pinned RED-first:
repo_root/output_dir spellings resolve against the
caller cwd; the runner starts there, Make applies -C,
and BLDDIR/record destinations land under the make
dir. Coherent absolute root/output is the control
pair. Relative cases assert the intended physical
root/output, receipt bytes/hash, and absolute
cwd/-C/BLDDIR recipe normalization: caller-fresh
output succeeds using the caller output while a
repo-relative sentinel is preserved exactly, and
non-fresh caller output refuses before the runner
even when the repo mirror is fresh. Dot-root keeps
success semantics with normalized recipe spellings.
No verbatim relative argv/BLDDIR spelling is pinned,
so entry normalization needs no fixture correction.
Relative cases fail until the source normalizes
caller-relative spellings (root RED held before
the authorized source fix).
"""
import contextlib
import hashlib
import json
import os
import sys
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE))

from build_receipt import (BuildError, fresh_make_receipt,
                           SAMPLE_HEADERS)

APP = "borland_editor"
OTHER_APP = "turbo_c"
BINARY_BYTES = b"fake-binary-v1"
EXTERNAL = "/nix/store/fake-stdenv/include/stdio.h"


def plant_repo(root, dep):
    """Plant the required closure; return {path: bytes}.

    App sources and sample headers land at the fake repo root; the
    pinned library closure lands under a fake TIMUI_SRC dependency
    tree beside it (bound by the class's TIMUI_SRC setUp/tearDown).
    """
    root = Path(root)
    dep = Path(dep)
    files = [(root, relpath) for relpath in
             ["editor_profile.c", "turbo_c.c"] + list(SAMPLE_HEADERS)]
    files += [(dep, relpath) for relpath in
              ["include/timui.h", "include/timui_borland.h",
               "src/timui_a.c", "src/timui_b.c", "src/timui_int.h",
               "tools/vendor/stb_image.h", "src/borland/x.c",
               "src/borland/nested/y.c"]]
    planted = {}
    for base, relpath in files:
        data = (b"/* " + relpath.encode() + b" */\n")
        path = base / relpath
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
        planted[str(path)] = data
    (root / "notes.txt").write_text("stray\n")
    os.environ["TIMUI_SRC"] = str(dep)
    return planted



class FakeMakeCwd:
    """Model Popen cwd, Make -C, and BLDDIR destinations.

    Filesystem emission lands under the resolved build
    dir (caller/cwd, then -C, then BLDDIR); record -o,
    output, and depfile spellings join the verbatim
    BLDDIR spelling exactly as the wrapper records
    Make-joined paths. Resolved start/make/build dirs
    are kept per call for physical-path assertions.
    """

    def __init__(self, app):
        self.app = app
        self.calls = []

    def __call__(self, argv, cwd):
        caller = Path(os.getcwd())
        start = Path(cwd)
        if not start.is_absolute():
            start = caller / cwd
        parts = list(argv)
        c_value = parts[parts.index("-C") + 1]
        make_dir = Path(c_value)
        if not make_dir.is_absolute():
            make_dir = start / c_value
        blddir = None
        for part in parts:
            if part.startswith("BLDDIR="):
                blddir = part.split("=", 1)[1]
        build = Path(blddir)
        if not build.is_absolute():
            build = make_dir / blddir
        self.calls.append({
            "argv": parts,
            "cwd": str(cwd),
            "caller": str(caller),
            "start": str(start),
            "make_dir": str(make_dir),
            "build": str(build),
        })
        records = build / "cc-records"
        records.mkdir(parents=True, exist_ok=True)
        other = OTHER_APP if self.app == APP else APP
        for name in (self.app, other):
            self.write_record(records, blddir, name)
        (build / self.app).write_bytes(BINARY_BYTES)
        return (0, b"fake make stdout", b"")

    def write_record(self, records, blddir, name):
        binary = Path(blddir) / name
        depfile = (Path(blddir) / "cc-records"
                   / (name + ".d"))
        record = {
            "argv": ["cc", "-std=c99",
                     ("editor_profile.c" if name == "borland_editor"
                      else "turbo_c.c"), "-o",
                     str(binary), "-MMD", "-MF",
                     str(depfile)],
            "status": 0,
            "compiler": {"path": "/fake/cc",
                         "version": "fake 1.0"},
            "depfile": str(depfile),
            "output": str(binary),
        }
        (records / (name + ".json")).write_text(
            json.dumps(record, sort_keys=True))
        inputs = [("editor_profile.c" if name == "borland_editor"
                   else "turbo_c.c"),
                  "borland_sample.h", EXTERNAL]
        (records / (name + ".d")).write_text(
            "%s: %s \\\n %s\n"
            % (binary, inputs[0],
               " ".join(inputs[1:])))


class BuildReceiptRelativePaths(unittest.TestCase):
    def setUp(self):
        self._timui_src = os.environ.get("TIMUI_SRC")

    def tearDown(self):
        if self._timui_src is None:
            os.environ.pop("TIMUI_SRC", None)
        else:
            os.environ["TIMUI_SRC"] = self._timui_src

    def _same(self, first, second):
        return (os.path.realpath(first)
                == os.path.realpath(second))

    @contextlib.contextmanager
    def _at_caller(self, caller):
        original = os.getcwd()
        os.chdir(caller)
        try:
            yield
        finally:
            os.chdir(original)
        self.assertEqual(os.getcwd(), original)

    def _assert_original_inputs(self, receipt, planted):
        actual = sorted(entry["sha256"]
                        for entry in receipt["sources"])
        expected = sorted(
            hashlib.sha256(data).hexdigest()
            for data in planted.values())
        self.assertEqual(actual, expected)

    def _assert_inputs_untouched(self, root, planted):
        for path, data in planted.items():
            self.assertEqual(Path(path).read_bytes(),
                             data)

    def _assert_recipe(self, call, caller_physical,
                       root_physical, output_physical):
        argv = call["argv"]
        self.assertEqual(len(argv), 6)
        self.assertEqual(argv[0], "make")
        self.assertEqual(argv[1], "-C")
        self.assertTrue(os.path.isabs(argv[2]))
        self.assertTrue(
            self._same(argv[2], root_physical))
        self.assertEqual(argv[3], "build-borland-samples")
        self.assertTrue(argv[4].startswith("BLDDIR="))
        blddir = argv[4].split("=", 1)[1]
        self.assertTrue(os.path.isabs(blddir))
        self.assertTrue(
            self._same(blddir, output_physical))
        self.assertEqual(
            argv[5], "CC=" + str(HERE / "cc_wrapper.py"))
        self.assertTrue(os.path.isabs(call["cwd"]))
        self.assertTrue(
            self._same(call["cwd"], root_physical))
        self.assertTrue(
            self._same(call["caller"], caller_physical))
        self.assertTrue(
            self._same(call["start"], root_physical))
        self.assertTrue(
            self._same(call["make_dir"], root_physical))
        self.assertTrue(
            self._same(call["build"], output_physical))

    def _assert_receipt_evidence(self, receipt, call,
                                 output_physical):
        self.assertEqual(receipt["app"], APP)
        self.assertEqual(receipt["make_status"], 0)
        self.assertEqual(receipt["make_argv"],
                         call["argv"])
        self.assertEqual(receipt["compiler"],
                         {"path": "/fake/cc",
                          "version": "fake 1.0"})
        self.assertIsNone(receipt["evidence"])
        self.assertEqual(len(receipt["cc_records"]), 2)
        binary = receipt["binary"]
        self.assertTrue(os.path.isabs(binary["path"]))
        self.assertTrue(self._same(
            binary["path"],
            Path(output_physical) / APP))
        self.assertEqual(
            binary["sha256"],
            hashlib.sha256(BINARY_BYTES).hexdigest())
        self.assertEqual(binary["bytes"],
                         len(BINARY_BYTES))
        depfiles = receipt["depfiles"]
        self.assertEqual(len(depfiles), 1)
        key = next(iter(depfiles))
        self.assertTrue(os.path.isabs(key))
        self.assertTrue(self._same(
            key, Path(output_physical) / "cc-records"
            / (APP + ".d")))
        self.assertIn(("editor_profile.c" if APP == "borland_editor"
                       else "turbo_c.c"),
                      depfiles[key])
        self.assertIn("borland_sample.h",
                      depfiles[key])

    def test_absolute_paths_caller_at_root_ok(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-rel-paths-") as directory:
            root = Path(directory) / "root"
            dep = Path(directory) / "dep"
            planted = plant_repo(root, dep)
            output = Path(directory) / "out"
            runner = FakeMakeCwd(APP)
            with self._at_caller(root):
                receipt = fresh_make_receipt(
                    APP, root, output, runner)
            self.assertEqual(len(runner.calls), 1)
            call = runner.calls[0]
            self._assert_recipe(call, root, root,
                                output)
            self._assert_receipt_evidence(
                receipt, call, output)
            self._assert_original_inputs(receipt,
                                         planted)

    def test_absolute_paths_caller_elsewhere_ok(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-rel-paths-") as directory:
            root = Path(directory) / "root"
            dep = Path(directory) / "dep"
            planted = plant_repo(root, dep)
            caller = Path(directory) / "caller"
            caller.mkdir()
            output = Path(directory) / "out"
            runner = FakeMakeCwd(APP)
            with self._at_caller(caller):
                receipt = fresh_make_receipt(
                    APP, root, output, runner)
            self.assertEqual(len(runner.calls), 1)
            call = runner.calls[0]
            self._assert_recipe(call, caller, root,
                                output)
            self._assert_receipt_evidence(
                receipt, call, output)
            self._assert_original_inputs(receipt,
                                         planted)

    def test_relative_output_caller_at_root_ok(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-rel-paths-") as directory:
            root = Path(directory) / "root"
            dep = Path(directory) / "dep"
            planted = plant_repo(root, dep)
            runner = FakeMakeCwd(APP)
            with self._at_caller(root):
                receipt = fresh_make_receipt(
                    APP, root, "build/rel", runner)
            self.assertEqual(len(runner.calls), 1)
            call = runner.calls[0]
            physical = root / "build" / "rel"
            self._assert_recipe(call, root, root,
                                physical)
            self._assert_receipt_evidence(
                receipt, call, physical)
            self._assert_original_inputs(receipt,
                                         planted)

    def test_dot_root_caller_at_repo_ok(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-rel-paths-") as directory:
            root = Path(directory) / "root"
            dep = Path(directory) / "dep"
            planted = plant_repo(root, dep)
            runner = FakeMakeCwd(APP)
            with self._at_caller(root):
                receipt = fresh_make_receipt(
                    APP, ".", "build/dot", runner)
            self.assertEqual(len(runner.calls), 1)
            call = runner.calls[0]
            physical = root / "build" / "dot"
            self._assert_recipe(call, root, root,
                                physical)
            self._assert_receipt_evidence(
                receipt, call, physical)
            self._assert_original_inputs(receipt,
                                         planted)

    def test_caller_output_wins_over_repo_mirror(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-rel-paths-") as directory:
            root = Path(directory) / "root"
            dep = Path(directory) / "dep"
            planted = plant_repo(root, dep)
            caller = Path(directory) / "caller"
            caller.mkdir()
            mirror = root / "build" / "out"
            mirror.mkdir(parents=True)
            sentinel = mirror / "sentinel-keep"
            sentinel.write_bytes(b"sentinel-v1")
            runner = FakeMakeCwd(APP)
            with self._at_caller(caller):
                receipt = fresh_make_receipt(
                    APP, root, "build/out", runner)
            self.assertEqual(len(runner.calls), 1)
            call = runner.calls[0]
            physical = caller / "build" / "out"
            self._assert_recipe(call, caller, root,
                                physical)
            self._assert_receipt_evidence(
                receipt, call, physical)
            self._assert_original_inputs(receipt,
                                         planted)
            self.assertEqual(sentinel.read_bytes(),
                             b"sentinel-v1")
            self.assertEqual(
                sorted(path.name
                       for path in mirror.iterdir()),
                ["sentinel-keep"])

    def test_nonfresh_caller_output_refuses_before_runner(
            self):
        with tempfile.TemporaryDirectory(
                prefix="timui-rel-paths-") as directory:
            root = Path(directory) / "root"
            dep = Path(directory) / "dep"
            planted = plant_repo(root, dep)
            caller = Path(directory) / "caller"
            stale = caller / "build" / "out"
            stale.mkdir(parents=True)
            (stale / "stale.o").write_text("stale\n")
            self.assertFalse(
                (root / "build" / "out").exists())
            runner = FakeMakeCwd(APP)
            with self._at_caller(caller):
                with self.assertRaises(
                        BuildError) as caught:
                    fresh_make_receipt(
                        APP, root, "build/out", runner)
            self.assertIn("not fresh",
                          str(caught.exception))
            self.assertEqual(runner.calls, [])
            self.assertEqual(
                sorted(path.name
                       for path in stale.iterdir()),
                ["stale.o"])
            self._assert_inputs_untouched(root,
                                          planted)


if __name__ == "__main__":
    unittest.main()
