#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Fresh-build companion receipt (lane A, A11 slice 2).

Bounded deterministic fakes only: a planted fake repo root and a
fake Make run simulating wrapper records, depfiles and binaries.
The real Make smoke lives in test_build_smoke.py; the wrapper
itself is covered by test_cc_wrapper.py.
"""
import hashlib
import json
import os
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

from build_receipt import (BuildError, closure_inputs,
                           fresh_make_receipt, run_command,
                           SAMPLE_HEADERS, verify_binary)

BINARY_BYTES = b"fake-binary-v1"

# The app sources and sample headers live at the fake repo root; the pinned
# library closure lives under a fake TIMUI_SRC dependency tree beside it.
ROOT_FILES = ["editor_profile.c", "turbo_c.c"]
DEP_FILES = ["include/timui.h", "include/timui_borland.h",
             "src/timui_a.c", "src/timui_b.c", "src/timui_int.h",
             "tools/vendor/stb_image.h", "src/borland/x.c",
             "src/borland/nested/y.c"]


def plant_root(root, dep=None):
    if dep is None:
        # Consumer-suite helper shape: the dependency tree lands beside the
        # fake repo root and TIMUI_SRC stays bound to it for the process.
        dep = Path(root).parent / (Path(root).name + "-dep")
    root = Path(root)
    dep = Path(dep)
    files = [(root, relpath) for relpath in
             ROOT_FILES + list(SAMPLE_HEADERS)]
    files += [(dep, relpath) for relpath in DEP_FILES]
    for base, relpath in files:
        path = base / relpath
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(b"/* " + relpath.encode() + b" */\n")
    (root / "notes.txt").write_text("stray\n")
    original = os.environ.get("TIMUI_SRC")
    os.environ["TIMUI_SRC"] = str(dep)
    if original is None:
        def restore():
            del os.environ["TIMUI_SRC"]
    else:
        def restore():
            os.environ["TIMUI_SRC"] = original
    return sorted(str(base / relpath) for base, relpath in files), restore


class FakeMake:
    """Simulate a Make run with wrapper records, depfiles, binaries."""

    def __init__(self, app, status=0, mutate=None, emit=True,
                 records="ok", depfile="ok", extra_inputs=None,
                 record_hook=None):
        self.app = app
        self.status = status
        self.mutate = mutate
        self.emit = emit
        self.records = records
        self.depfile = depfile
        self.extra_inputs = list(extra_inputs or [])
        self.record_hook = record_hook
        self.calls = []

    def __call__(self, argv, cwd):
        self.calls.append({"argv": list(argv), "cwd": str(cwd)})
        output = None
        for part in argv:
            if part.startswith("BLDDIR="):
                output = Path(part.split("=", 1)[1])
        if self.mutate is not None:
            self.mutate()
        if self.status != 0:
            return (self.status, b"fake make stdout", b"")
        records_dir = output / "cc-records"
        if self.records != "missing":
            records_dir.mkdir(parents=True, exist_ok=True)
            apps = [self.app, "turbo_c" if self.app
                    == "borland_editor" else "borland_editor"]
            if self.records == "other-app":
                apps = apps[1:]
            for name in apps:
                self.write_record(records_dir, output, name)
        if self.emit:
            (output / self.app).write_bytes(BINARY_BYTES)
        if self.record_hook is not None:
            self.record_hook(output)
        return (0, b"fake make stdout", b"")

    def write_record(self, records_dir, output, name):
        binary = output / name
        depfile = records_dir / (name + ".d")
        record = {
            "argv": ["cc", "-std=c99",
                     ("editor_profile.c" if name == "borland_editor"
                      else "turbo_c.c"),
                     "-o", str(binary),
                     "-MMD", "-MF", str(depfile)],
            "status": 1 if self.records == "nonzero" else 0,
            "compiler": {"path": "/fake/cc",
                         "version": "fake 1.0"},
            "depfile": str(depfile),
            "output": str(binary),
        }
        if self.records == "malformed":
            del record["status"]
        (records_dir / (name + ".json")).write_text(
            json.dumps(record, sort_keys=True))
        if self.records == "no-depfile":
            return
        inputs = [("editor_profile.c" if name == "borland_editor"
                   else "turbo_c.c"),
                  "borland_sample.h",
                  "/nix/store/fake-stdenv/include/stdio.h"]
        if self.depfile == "surprise":
            inputs.append("src/borland/surprise.c")
        inputs.extend(self.extra_inputs)
        depfile.write_text("%s: %s \\\n %s\n"
                           % (binary, inputs[0],
                              " ".join(inputs[1:])))


def rewrite_app_record(output, app, mutate):
    path = Path(output) / "cc-records" / (app + ".json")
    record = json.loads(path.read_text())
    mutate(record)
    path.write_text(json.dumps(record, sort_keys=True))


def rewrite_app_depfile_target(output, app, target):
    depfile = Path(output) / "cc-records" / (app + ".d")
    _, sep, rest = depfile.read_text().partition(":")
    depfile.write_text(target + sep + rest)


class BuildReceipt(unittest.TestCase):
    def test_receipt_ok(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-build-receipt-") as directory:
            root = Path(directory) / "root"
            dep = Path(directory) / "dep"
            expected, restore = plant_root(root, dep)
            self.addCleanup(restore)
            output = Path(directory) / "out"
            runner = FakeMake("borland_editor")
            evidence = {"head": "fakehead", "dirty": " M x"}
            receipt = fresh_make_receipt(
                "borland_editor", root, output, runner,
                evidence=evidence)
            self.assertEqual(receipt["app"], "borland_editor")
            self.assertEqual(receipt["make_status"], 0)
            self.assertEqual(len(runner.calls), 1)
            self.assertEqual(receipt["make_argv"],
                             runner.calls[0]["argv"])
            self.assertEqual(
                receipt["make_argv"],
                ["make", "-C", str(root), "build-borland-samples",
                 "BLDDIR=" + str(output),
                 "CC=" + str(HERE / "cc_wrapper.py")])
            self.assertEqual(runner.calls[0]["cwd"], str(root))
            records = receipt["cc_records"]
            self.assertEqual(len(records), 2)
            app_records = [
                record for record in records
                if "editor_profile.c" in record["argv"]]
            self.assertEqual(len(app_records), 1)
            self.assertEqual(app_records[0]["status"], 0)
            self.assertEqual(receipt["compiler"],
                             {"path": "/fake/cc",
                              "version": "fake 1.0"})
            sources = receipt["sources"]
            self.assertEqual(
                sorted(entry["path"] for entry in sources),
                list(expected))
            for entry in sources:
                self.assertEqual(sorted(entry), ["bytes", "path",
                                                 "sha256"])
            depfiles = receipt["depfiles"]
            self.assertEqual(len(depfiles), 1)
            self.assertIn("editor_profile.c",
                          list(depfiles.values())[0])
            self.assertIn("borland_sample.h",
                          list(depfiles.values())[0])
            self.assertEqual(
                receipt["binary"]["sha256"],
                hashlib.sha256(BINARY_BYTES).hexdigest())
            self.assertEqual(receipt["evidence"], evidence)

    def test_nonfresh_output_refused(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-build-receipt-") as directory:
            root = Path(directory) / "root"
            dep = Path(directory) / "dep"
            plant_root(root, dep)
            output = Path(directory) / "out"
            output.mkdir()
            (output / "junk.o").write_text("stale\n")
            runner = FakeMake("borland_editor")
            with self.assertRaises(BuildError):
                fresh_make_receipt("borland_editor", root,
                                   output, runner)
            self.assertEqual(runner.calls, [])

    def test_existing_binary_refused(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-build-receipt-") as directory:
            root = Path(directory) / "root"
            dep = Path(directory) / "dep"
            plant_root(root, dep)
            output = Path(directory) / "out"
            output.mkdir()
            (output / "borland_editor").write_bytes(b"stale\n")
            runner = FakeMake("borland_editor")
            with self.assertRaises(BuildError):
                fresh_make_receipt("borland_editor", root,
                                   output, runner)
            self.assertEqual(runner.calls, [])

    def test_missing_source_refused(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-build-receipt-") as directory:
            root = Path(directory) / "root"
            dep = Path(directory) / "dep"
            plant_root(root, dep)
            (dep / "include" / "timui.h").unlink()
            runner = FakeMake("borland_editor")
            with self.assertRaises(BuildError):
                fresh_make_receipt(
                    "borland_editor", root,
                    Path(directory) / "out", runner)
            self.assertEqual(runner.calls, [])

    def test_make_failure_refused(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-build-receipt-") as directory:
            root = Path(directory) / "root"
            dep = Path(directory) / "dep"
            plant_root(root, dep)
            runner = FakeMake("borland_editor", status=2)
            with self.assertRaises(BuildError) as caught:
                fresh_make_receipt(
                    "borland_editor", root,
                    Path(directory) / "out", runner)
            self.assertIn("fake make stdout",
                          str(caught.exception))

    def test_missing_records_refused(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-build-receipt-") as directory:
            root = Path(directory) / "root"
            dep = Path(directory) / "dep"
            plant_root(root, dep)
            runner = FakeMake("borland_editor",
                              records="missing")
            with self.assertRaises(BuildError):
                fresh_make_receipt(
                    "borland_editor", root,
                    Path(directory) / "out", runner)

    def test_other_app_records_refused(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-build-receipt-") as directory:
            root = Path(directory) / "root"
            dep = Path(directory) / "dep"
            plant_root(root, dep)
            runner = FakeMake("borland_editor",
                              records="other-app")
            with self.assertRaises(BuildError):
                fresh_make_receipt(
                    "borland_editor", root,
                    Path(directory) / "out", runner)

    def test_malformed_record_refused(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-build-receipt-") as directory:
            root = Path(directory) / "root"
            dep = Path(directory) / "dep"
            plant_root(root, dep)
            runner = FakeMake("borland_editor",
                              records="malformed")
            with self.assertRaises(BuildError):
                fresh_make_receipt(
                    "borland_editor", root,
                    Path(directory) / "out", runner)

    def test_nonzero_record_refused(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-build-receipt-") as directory:
            root = Path(directory) / "root"
            dep = Path(directory) / "dep"
            plant_root(root, dep)
            runner = FakeMake("borland_editor",
                              records="nonzero")
            with self.assertRaises(BuildError):
                fresh_make_receipt(
                    "borland_editor", root,
                    Path(directory) / "out", runner)

    def test_missing_depfile_refused(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-build-receipt-") as directory:
            root = Path(directory) / "root"
            dep = Path(directory) / "dep"
            plant_root(root, dep)
            runner = FakeMake("borland_editor",
                              records="no-depfile")
            with self.assertRaises(BuildError):
                fresh_make_receipt(
                    "borland_editor", root,
                    Path(directory) / "out", runner)

    def test_surprise_depfile_input_refused(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-build-receipt-") as directory:
            root = Path(directory) / "root"
            dep = Path(directory) / "dep"
            plant_root(root, dep)
            runner = FakeMake("borland_editor",
                              depfile="surprise")
            with self.assertRaises(BuildError):
                fresh_make_receipt(
                    "borland_editor", root,
                    Path(directory) / "out", runner)

    def test_changed_inputs_refused(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-build-receipt-") as directory:
            root = Path(directory) / "root"
            dep = Path(directory) / "dep"
            plant_root(root, dep)

            def mutate():
                (dep / "src" / "timui_a.c").write_bytes(
                    b"changed\n")

            runner = FakeMake("borland_editor", mutate=mutate)
            with self.assertRaises(BuildError):
                fresh_make_receipt(
                    "borland_editor", root,
                    Path(directory) / "out", runner)

    def test_missing_binary_despite_success_refused(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-build-receipt-") as directory:
            root = Path(directory) / "root"
            dep = Path(directory) / "dep"
            plant_root(root, dep)
            runner = FakeMake("borland_editor", emit=False)
            with self.assertRaises(BuildError):
                fresh_make_receipt(
                    "borland_editor", root,
                    Path(directory) / "out", runner)

    def test_unknown_app_refused(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-build-receipt-") as directory:
            root = Path(directory) / "root"
            dep = Path(directory) / "dep"
            plant_root(root, dep)
            runner = FakeMake("vim")
            with self.assertRaises(BuildError):
                fresh_make_receipt("vim", root,
                                   Path(directory) / "out",
                                   runner)
            self.assertEqual(runner.calls, [])

    def test_closure_discovery_exact(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-build-receipt-") as directory:
            root = Path(directory) / "root"
            dep = Path(directory) / "dep"
            expected, restore = plant_root(root, dep)
            self.addCleanup(restore)
            for app in ("borland_editor", "turbo_c"):
                with self.subTest(app=app):
                    found = closure_inputs(root, app)
                    self.assertEqual(
                        [str(path) for path in found],
                        list(expected))

    def test_generated_release_header_accepted(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-build-receipt-") as directory:
            root = Path(directory) / "root"
            dep = Path(directory) / "dep"
            plant_root(root, dep)
            output = Path(directory) / "out"
            generated = str(output / "timui-release" / "timui.h")
            runner = FakeMake("borland_editor",
                              extra_inputs=[generated])
            receipt = fresh_make_receipt(
                "borland_editor", root, output, runner)
            self.assertEqual(receipt["make_status"], 0)
            self.assertNotIn(generated,
                             receipt["external_inputs"])

    def test_verify_binary_ok(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-build-receipt-") as directory:
            path = Path(directory) / "app"
            path.write_bytes(BINARY_BYTES)
            identity = verify_binary(
                path, hashlib.sha256(BINARY_BYTES).hexdigest())
            self.assertEqual(identity["bytes"], len(BINARY_BYTES))

    def test_verify_binary_mismatch_refused(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-build-receipt-") as directory:
            path = Path(directory) / "app"
            path.write_bytes(b"something else")
            with self.assertRaises(BuildError):
                verify_binary(
                    path,
                    hashlib.sha256(BINARY_BYTES).hexdigest())

    def test_verify_binary_missing_refused(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-build-receipt-") as directory:
            with self.assertRaises(BuildError):
                verify_binary(Path(directory) / "absent",
                              "0" * 64)

    def test_absolute_known_project_input_accepted(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-build-receipt-") as directory:
            root = Path(directory) / "root"
            dep = Path(directory) / "dep"
            plant_root(root, dep)
            known = str(root / "borland_sample.h")
            runner = FakeMake("borland_editor",
                              extra_inputs=[known])
            receipt = fresh_make_receipt(
                "borland_editor", root,
                Path(directory) / "out", runner)
            self.assertEqual(receipt["make_status"], 0)
            listed = [entry
                      for inputs in receipt["depfiles"].values()
                      for entry in inputs]
            self.assertIn(known, listed)

    def test_absolute_surprise_project_input_refused(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-build-receipt-") as directory:
            root = Path(directory) / "root"
            dep = Path(directory) / "dep"
            plant_root(root, dep)
            runner = FakeMake(
                "borland_editor",
                extra_inputs=[str(root / "notes.txt")])
            with self.assertRaises(BuildError):
                fresh_make_receipt(
                    "borland_editor", root,
                    Path(directory) / "out", runner)

    def test_classified_external_recorded_unverified(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-build-receipt-") as directory:
            root = Path(directory) / "root"
            dep = Path(directory) / "dep"
            plant_root(root, dep)
            runner = FakeMake("borland_editor")
            receipt = fresh_make_receipt(
                "borland_editor", root,
                Path(directory) / "out", runner)
            self.assertEqual(
                receipt["external_inputs"],
                ["/nix/store/fake-stdenv/include/stdio.h"])

    def test_unclassified_absolute_refused(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-build-receipt-") as directory:
            root = Path(directory) / "root"
            dep = Path(directory) / "dep"
            plant_root(root, dep)
            runner = FakeMake(
                "borland_editor",
                extra_inputs=["/opt/unknown/x.h"])
            with self.assertRaises(BuildError):
                fresh_make_receipt(
                    "borland_editor", root,
                    Path(directory) / "out", runner)

    def test_depfile_dotslash_spelling_accepted(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-build-receipt-") as directory:
            root = Path(directory) / "root"
            dep = Path(directory) / "dep"
            plant_root(root, dep)
            runner = FakeMake(
                "borland_editor",
                extra_inputs=["./turbo_c.c"])
            receipt = fresh_make_receipt(
                "borland_editor", root,
                Path(directory) / "out", runner)
            self.assertEqual(receipt["make_status"], 0)

    def test_depfile_dotdot_spelling_accepted(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-build-receipt-") as directory:
            root = Path(directory) / "root"
            dep = Path(directory) / "dep"
            plant_root(root, dep)
            runner = FakeMake(
                "borland_editor",
                extra_inputs=["editor_profile.c/../editor_profile.c"])
            receipt = fresh_make_receipt(
                "borland_editor", root,
                Path(directory) / "out", runner)
            self.assertEqual(receipt["make_status"], 0)

    def test_depfile_absolute_dotdot_accepted(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-build-receipt-") as directory:
            root = Path(directory) / "root"
            dep = Path(directory) / "dep"
            plant_root(root, dep)
            runner = FakeMake(
                "borland_editor",
                extra_inputs=[str(dep / "src" / ".." / "src"
                                  / "timui_b.c")])
            receipt = fresh_make_receipt(
                "borland_editor", root,
                Path(directory) / "out", runner)
            self.assertEqual(receipt["make_status"], 0)

    def test_depfile_escaped_unknown_refuses_cleanly(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-build-receipt-") as directory:
            root = Path(directory) / "root"
            dep = Path(directory) / "dep"
            plant_root(root, dep)
            runner = FakeMake(
                "borland_editor",
                extra_inputs=["src/borland/we\\ ird.c"])
            with self.assertRaises(BuildError):
                fresh_make_receipt(
                    "borland_editor", root,
                    Path(directory) / "out", runner)

    def test_post_inventory_addition_refused(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-build-receipt-") as directory:
            root = Path(directory) / "root"
            dep = Path(directory) / "dep"
            plant_root(root, dep)

            def mutate():
                (dep / "src" / "timui_new.c").write_bytes(
                    b"new\n")

            runner = FakeMake("borland_editor", mutate=mutate)
            with self.assertRaises(BuildError):
                fresh_make_receipt(
                    "borland_editor", root,
                    Path(directory) / "out", runner)

    def test_post_inventory_deletion_refused(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-build-receipt-") as directory:
            root = Path(directory) / "root"
            dep = Path(directory) / "dep"
            plant_root(root, dep)

            def mutate():
                (dep / "include" / "timui.h").unlink()

            runner = FakeMake("borland_editor", mutate=mutate)
            with self.assertRaises(BuildError):
                fresh_make_receipt(
                    "borland_editor", root,
                    Path(directory) / "out", runner)

    def test_record_output_mismatch_refused(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-build-receipt-") as directory:
            root = Path(directory) / "root"
            dep = Path(directory) / "dep"
            plant_root(root, dep)

            def hook(output):
                rewrite_app_record(
                    output, "borland_editor",
                    lambda record: record.update(
                        {"output": str(Path(directory)
                                       / "elsewhere"
                                       / "borland_editor")}))

            runner = FakeMake("borland_editor",
                              record_hook=hook)
            with self.assertRaises(BuildError):
                fresh_make_receipt(
                    "borland_editor", root,
                    Path(directory) / "out", runner)

    def test_record_output_outside_build_refused(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-build-receipt-") as directory:
            root = Path(directory) / "root"
            dep = Path(directory) / "dep"
            plant_root(root, dep)

            def hook(output):
                stale = str(Path(directory) / "stale"
                            / "borland_editor")

                def mutate(record):
                    argv = record["argv"]
                    argv[argv.index("-o") + 1] = stale
                    record["output"] = stale

                rewrite_app_record(output, "borland_editor",
                                   mutate)

            runner = FakeMake("borland_editor",
                              record_hook=hook)
            with self.assertRaises(BuildError):
                fresh_make_receipt(
                    "borland_editor", root,
                    Path(directory) / "out", runner)

    def test_record_multiple_output_flags_refused(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-build-receipt-") as directory:
            root = Path(directory) / "root"
            dep = Path(directory) / "dep"
            plant_root(root, dep)

            def hook(output):
                def mutate(record):
                    record["argv"] += ["-o", "/tmp/other.o"]

                rewrite_app_record(output, "borland_editor",
                                   mutate)

            runner = FakeMake("borland_editor",
                              record_hook=hook)
            with self.assertRaises(BuildError):
                fresh_make_receipt(
                    "borland_editor", root,
                    Path(directory) / "out", runner)

    def test_record_missing_output_flag_refused(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-build-receipt-") as directory:
            root = Path(directory) / "root"
            dep = Path(directory) / "dep"
            plant_root(root, dep)

            def hook(output):
                def mutate(record):
                    argv = record["argv"]
                    at = argv.index("-o")
                    del argv[at:at + 2]

                rewrite_app_record(output, "borland_editor",
                                   mutate)

            runner = FakeMake("borland_editor",
                              record_hook=hook)
            with self.assertRaises(BuildError):
                fresh_make_receipt(
                    "borland_editor", root,
                    Path(directory) / "out", runner)

    def test_depfile_target_mismatch_refused(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-build-receipt-") as directory:
            root = Path(directory) / "root"
            dep = Path(directory) / "dep"
            plant_root(root, dep)

            def hook(output):
                rewrite_app_depfile_target(
                    output, "borland_editor",
                    str(Path(directory) / "stale"
                        / "borland_editor"))

            runner = FakeMake("borland_editor",
                              record_hook=hook)
            with self.assertRaises(BuildError):
                fresh_make_receipt(
                    "borland_editor", root,
                    Path(directory) / "out", runner)


class RunCommand(unittest.TestCase):
    def test_echo_ok(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-run-command-") as directory:
            status, stdout, stderr = run_command(
                [sys.executable, "-c", "print('hi')"],
                directory, 30)
            self.assertEqual((status, stdout, stderr),
                             (0, b"hi\n", b""))

    def test_nonzero_passthrough(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-run-command-") as directory:
            status, stdout, stderr = run_command(
                [sys.executable, "-c",
                 "import sys; sys.exit(3)"],
                directory, 30)
            self.assertEqual(status, 3)

    def test_output_cap_kills_and_refuses(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-run-command-") as directory:
            with self.assertRaises(BuildError):
                run_command(
                    [sys.executable, "-c",
                     "import sys; sys.stdout.write("
                     "'x' * 3000000)"],
                    directory, 30, output_cap=1024)

    def test_timeout_kills_group_no_survivors(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-run-command-") as directory:
            pidfile = Path(directory) / "grandchild.pid"
            script = (
                "import subprocess, sys, time; "
                "p = subprocess.Popen([sys.executable, '-c', "
                "'import time; time.sleep(30)']); "
                "open(r'%s', 'w').write(str(p.pid)); "
                "time.sleep(30)" % pidfile)
            start = time.monotonic()
            with self.assertRaises(subprocess.TimeoutExpired):
                run_command([sys.executable, "-c", script],
                            directory, 2)
            self.assertLess(time.monotonic() - start, 20)
            grandchild = int(pidfile.read_text())
            deadline = time.monotonic() + 5
            while True:
                try:
                    os.kill(grandchild, 0)
                except ProcessLookupError:
                    break
                if time.monotonic() > deadline:
                    self.fail("runaway grandchild survived")
                time.sleep(0.05)

    # Supersedes test_isolated_false_requires_no_timeout per the
    # same-group deadline correction: real deadlines are allowed
    # without isolation, killing only the exact direct child.
    # Survival of this test process proves the caller group was
    # untouched (a group kill would take the runner with it).
    def test_same_group_deadline_kills_direct_child_only(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-run-command-") as directory:
            pidfile = Path(directory) / "child.pid"
            script = (
                "import os, time; "
                "open(r'%s', 'w').write(str(os.getpid())); "
                "time.sleep(30)" % pidfile)
            start = time.monotonic()
            with self.assertRaises(subprocess.TimeoutExpired):
                run_command([sys.executable, "-c", script],
                            directory, 2, isolated=False)
            self.assertLess(time.monotonic() - start, 20)
            child = int(pidfile.read_text())
            deadline = time.monotonic() + 5
            while True:
                try:
                    os.kill(child, 0)
                except ProcessLookupError:
                    break
                if time.monotonic() > deadline:
                    self.fail("timed-out child survived")
                time.sleep(0.05)

    def test_same_group_cap_kills_direct_child(self):
        with tempfile.TemporaryDirectory(
                prefix="timui-run-command-") as directory:
            with self.assertRaises(BuildError):
                run_command(
                    [sys.executable, "-c",
                     "import sys; sys.stdout.write("
                     "'x' * 3000000)"],
                    directory, 30, output_cap=1024,
                    isolated=False)


if __name__ == "__main__":
    unittest.main()
