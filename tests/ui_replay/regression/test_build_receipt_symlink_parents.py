#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Symlink-parent receipt path guards (lane A, A11 slice 2).

Lexical `..` collapsing mis-redirects symlink-parent
spellings: for p/link -> q/leaf, p/link/../out names
q/out physically but abspath reports p/out. These
RED-first guards demand absolute and relative
caller-based root/output keep the physical
interpretation: the build resolves the intended
target, wrong lexical repo/output sentinels stay
exactly untouched, and receipt bytes/hash plus Make
cwd/path evidence name the physical paths. A plain
control plus an intended-output non-fresh refusal
round out the file. No exact spelling is pinned, so
absolutizing without collapsing `..` needs no
fixture correction. Symlink cases fail until the
source stops collapsing (root RED held before fix).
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


def plant_repo(root, dep, flavor=b"orig", bind=True):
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
        data = (b"/* " + flavor + b" "
                + relpath.encode() + b" */\n")
        path = base / relpath
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
        planted[str(path)] = data
    (root / "notes.txt").write_text("stray\n")
    if bind:
        os.environ["TIMUI_SRC"] = str(dep)
    return planted


class FakeMakePhysical:
    """Model kernel/Make physical path interpretation.

    Runner start, Make -C, and BLDDIR resolve with
    realpath (symlinks and `..` honored physically,
    exactly as Popen/Make/the kernel interpret them).
    Emission lands under the resolved build dir while
    record -o, output, and depfile spellings join the
    verbatim BLDDIR spelling as the wrapper records
    them. Resolved dirs are kept per call for
    physical-path assertions.
    """

    def __init__(self, app):
        self.app = app
        self.calls = []

    def __call__(self, argv, cwd):
        caller = os.getcwd()
        start = cwd
        if not os.path.isabs(start):
            start = os.path.join(caller, start)
        start = os.path.realpath(start)
        parts = list(argv)
        c_value = parts[parts.index("-C") + 1]
        make_dir = c_value
        if not os.path.isabs(make_dir):
            make_dir = os.path.join(start, make_dir)
        make_dir = os.path.realpath(make_dir)
        blddir = None
        for part in parts:
            if part.startswith("BLDDIR="):
                blddir = part.split("=", 1)[1]
        build = blddir
        if not os.path.isabs(build):
            build = os.path.join(make_dir, build)
        build = os.path.realpath(build)
        self.calls.append({
            "argv": parts,
            "cwd": str(cwd),
            "caller": caller,
            "start": start,
            "make_dir": make_dir,
            "build": build,
        })
        records = Path(build) / "cc-records"
        records.mkdir(parents=True, exist_ok=True)
        other = OTHER_APP if self.app == APP else APP
        for name in (self.app, other):
            self.write_record(records, blddir, name)
        (Path(build) / self.app).write_bytes(BINARY_BYTES)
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


class BuildReceiptSymlinkParents(unittest.TestCase):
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

    def _link_fixture(self, directory):
        leaf = Path(directory) / "q" / "leaf"
        leaf.mkdir(parents=True)
        link = Path(directory) / "p" / "link"
        link.parent.mkdir(parents=True, exist_ok=True)
        os.symlink(str(leaf), link)
        return leaf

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

    def test_plain_paths_control_ok(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-link-paths-") as directory:
            root = Path(directory) / "root"
            dep = Path(directory) / "dep"
            planted = plant_repo(root, dep)
            caller = Path(directory) / "caller"
            caller.mkdir()
            output = Path(directory) / "out"
            runner = FakeMakePhysical(APP)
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

    def _output_case(self, directory, spelling):
        root = Path(directory) / "root"
        dep = Path(directory) / "dep"
        planted = plant_repo(root, dep)
        self._link_fixture(directory)
        caller = Path(directory) / "caller"
        caller.mkdir()
        trap = Path(directory) / "p" / "out"
        trap.mkdir(parents=True)
        sentinel = trap / "sentinel-keep"
        sentinel.write_bytes(b"lexical-trap-v1")
        physical = Path(directory) / "q" / "out"
        runner = FakeMakePhysical(APP)
        with self._at_caller(caller):
            receipt = fresh_make_receipt(
                APP, root, spelling, runner)
        self.assertEqual(len(runner.calls), 1)
        call = runner.calls[0]
        self._assert_recipe(call, caller, root,
                            physical)
        self._assert_receipt_evidence(
            receipt, call, physical)
        self._assert_original_inputs(receipt, planted)
        self.assertEqual(sentinel.read_bytes(),
                         b"lexical-trap-v1")
        self.assertEqual(
            sorted(path.name
                   for path in trap.iterdir()),
            ["sentinel-keep"])

    def test_absolute_output_symlink_parent_ok(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-link-paths-") as directory:
            self._output_case(
                directory,
                str(Path(directory) / "p" / "link"
                    / ".." / "out"))

    def test_relative_output_symlink_parent_ok(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-link-paths-") as directory:
            self._output_case(
                directory, "../p/link/../out")

    def _root_case(self, directory, spelling):
        leaf = self._link_fixture(directory)
        dep = Path(directory) / "dep"
        planted = plant_repo(leaf, dep)
        decoy_root = Path(directory) / "p" / "leaf"
        decoy = plant_repo(decoy_root, Path(directory) / "decoy-dep",
                           b"decoy", bind=False)
        caller = Path(directory) / "caller"
        caller.mkdir()
        output = Path(directory) / "out"
        runner = FakeMakePhysical(APP)
        with self._at_caller(caller):
            receipt = fresh_make_receipt(
                APP, spelling, output, runner)
        self.assertEqual(len(runner.calls), 1)
        call = runner.calls[0]
        self._assert_recipe(call, caller, leaf,
                            output)
        self._assert_receipt_evidence(
            receipt, call, output)
        self._assert_original_inputs(receipt, planted)
        self._assert_inputs_untouched(decoy_root,
                                      decoy)

    def test_absolute_root_symlink_parent_ok(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-link-paths-") as directory:
            self._root_case(
                directory,
                str(Path(directory) / "p" / "link"
                    / ".." / "leaf"))

    def test_relative_root_symlink_parent_ok(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-link-paths-") as directory:
            self._root_case(
                directory, "../p/link/../leaf")

    def test_nonfresh_intended_output_refuses(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-link-paths-") as directory:
            root = Path(directory) / "root"
            dep = Path(directory) / "dep"
            planted = plant_repo(root, dep)
            self._link_fixture(directory)
            caller = Path(directory) / "caller"
            caller.mkdir()
            stale = Path(directory) / "q" / "out"
            stale.mkdir(parents=True)
            (stale / "stale.o").write_text("stale\n")
            lexical = Path(directory) / "p" / "out"
            self.assertFalse(lexical.exists())
            runner = FakeMakePhysical(APP)
            with self._at_caller(caller):
                with self.assertRaises(
                        BuildError) as caught:
                    fresh_make_receipt(
                        APP, root,
                        str(Path(directory) / "p"
                            / "link" / ".." / "out"),
                        runner)
            self.assertIn("not fresh",
                          str(caught.exception))
            self.assertEqual(runner.calls, [])
            self.assertEqual(
                sorted(path.name
                       for path in stale.iterdir()),
                ["stale.o"])
            self.assertFalse(lexical.exists())
            self._assert_inputs_untouched(root,
                                          planted)


if __name__ == "__main__":
    unittest.main()
