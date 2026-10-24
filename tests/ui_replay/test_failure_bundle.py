#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Two-stage failure-bundle writer and provenance tests (lane A, A02/A03)."""
import json
import os
import stat
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))

from failure_bundle import (
    BUNDLE_SCHEMA_VERSION,
    BundleError,
    BundleWriter,
    verify_provenance,
)


def sample_trace():
    return {
        "version": 1,
        "profile": "borland",
        "clock_domain": "pty",
        "dimensions": {"cols": 100, "rows": 30},
        "fixtures": [{"name": "main.c", "byte_len": 5, "hex": b"int m".hex()}],
        "driver_chunks": [{"hex": b"\x1bOP".hex(), "byte_len": 3}],
        "actions": [
            {"op": "key", "t_ms": 0, "byte_len": 3, "hex": b"\x1bOP".hex()},
            {"op": "expect", "t_ms": 30, "name": "menu-visible"},
        ],
    }


def sample_provenance():
    return {
        "source_commit": "cce5d4cc-test",
        "source_dirty": False,
        "binary_sha256": "b" * 64,
        "driver_sha256": "d" * 64,
        "tool_versions": {"python": "3.9", "lane": "ui_replay-k0"},
        "environment": {"TERM": "xterm-256color"},
        "app_args": ["turbo_c", "main.c"],
        "key_mode": "borland",
        "dimensions": {"cols": 100, "rows": 30},
    }


def current_pins():
    return {
        "trace_version": 1,
        "binary_sha256": "b" * 64,
        "fixtures": {"main.c": "f" * 64},
    }


def make_writer(directory):
    return BundleWriter(directory, sample_trace(), sample_provenance())


def observe_all(writer):
    return writer.observe(
        failure_identity={"predicate": "menu-visible",
                          "step": 1, "state": "menu-open"},
        last_accepted_step=0,
        unmet_predicate="menu-visible",
        state={"geometry": {"cols": 100, "rows": 30}, "views": 1},
        stdout=b"\x1b[Hmenu",
        stderr=b"",
        fixtures={"main.c": b"int m"},
    )


def deep_state(depth):
    obj = 1
    for _ in range(depth):
        obj = {"a": obj}
    return obj


class FailureBundle(unittest.TestCase):
    def test_schema_version_is_one(self):
        self.assertEqual(BUNDLE_SCHEMA_VERSION, 1)

    def test_observe_persists_before_finalize(self):
        with tempfile.TemporaryDirectory(prefix="timui-bundle-") as directory:
            root = str(Path(directory) / "bundle")
            writer = make_writer(root)
            observe_all(writer)
            # Stage 1 must exist on disk before any recovery/cleanup runs:
            # no generic Esc/Help may run before this save point.
            manifest_path = Path(root) / "manifest.json"
            self.assertTrue(manifest_path.is_file())
            manifest = json.loads(manifest_path.read_text())
            self.assertEqual(manifest["stage"], "observed")
            self.assertEqual(manifest["last_accepted_step"], 0)
            self.assertEqual(manifest["unmet_predicate"], "menu-visible")
            self.assertEqual(manifest["failure_identity"]["predicate"],
                             "menu-visible")
            self.assertNotIn("exit_status", manifest)
            self.assertNotIn("cleanup", manifest)
            self.assertTrue((Path(root) / "trace.json").is_file())
            self.assertTrue((Path(root) / "streams" / "stdout.raw").is_file())
            self.assertTrue((Path(root) / "fixtures" / "main.c").is_file())
            self.assertEqual((Path(root) / "fixtures" / "main.c").read_bytes(),
                             b"int m")
            writer.finalize(outcome={"child_state": "exited", "exit_status": 0,
                                     "cleanup": {"closed": True},
                                     "termios": {"restored": True}})
            manifest = json.loads(manifest_path.read_text())
            self.assertEqual(manifest["stage"], "final")
            self.assertEqual(manifest["stage2"]["exit_status"], 0)
            self.assertTrue(manifest["stage2"]["cleanup"]["closed"])

    def test_finalize_never_fabricates_exit_while_running(self):
        with tempfile.TemporaryDirectory(prefix="timui-bundle-") as directory:
            root = str(Path(directory) / "bundle")
            writer = make_writer(root)
            observe_all(writer)
            writer.finalize(outcome={"child_state": "running",
                                     "cleanup": {"closed": False}})
            manifest = json.loads((Path(root) / "manifest.json").read_text())
            self.assertEqual(manifest["stage2"]["child_state"], "running")
            self.assertNotIn("exit_status", manifest["stage2"])

    def test_no_recovery_hook_on_writer(self):
        with tempfile.TemporaryDirectory(prefix="timui-bundle-") as directory:
            writer = make_writer(str(Path(directory) / "bundle"))
            self.assertTrue(callable(writer.observe))
            self.assertTrue(callable(writer.finalize))
            self.assertFalse(hasattr(writer, "recover"))

    def test_verify_provenance_ok(self):
        with tempfile.TemporaryDirectory(prefix="timui-bundle-") as directory:
            root = str(Path(directory) / "bundle")
            observe_all(make_writer(root))
            self.assertEqual(verify_provenance(root, current_pins()), [])

    def test_changed_binary_detected(self):
        with tempfile.TemporaryDirectory(prefix="timui-bundle-") as directory:
            root = str(Path(directory) / "bundle")
            observe_all(make_writer(root))
            pins = current_pins()
            pins["binary_sha256"] = "0" * 64
            mismatches = verify_provenance(root, pins)
            self.assertTrue(any("binary" in item for item in mismatches),
                            mismatches)

    def test_missing_fixture_detected(self):
        with tempfile.TemporaryDirectory(prefix="timui-bundle-") as directory:
            root = str(Path(directory) / "bundle")
            observe_all(make_writer(root))
            (Path(root) / "fixtures" / "main.c").unlink()
            mismatches = verify_provenance(root, current_pins())
            self.assertTrue(any("main.c" in item for item in mismatches),
                            mismatches)

    def test_incompatible_trace_version_detected(self):
        with tempfile.TemporaryDirectory(prefix="timui-bundle-") as directory:
            root = str(Path(directory) / "bundle")
            observe_all(make_writer(root))
            pins = current_pins()
            pins["trace_version"] = 999
            mismatches = verify_provenance(root, pins)
            self.assertTrue(any("version" in item for item in mismatches),
                            mismatches)

    def test_failed_write_fails_visibly(self):
        with tempfile.TemporaryDirectory(prefix="timui-bundle-") as directory:
            root = Path(directory) / "bundle"
            root.mkdir()
            os.chmod(root, stat.S_IRUSR | stat.S_IXUSR)
            try:
                with self.assertRaises(BundleError):
                    observe_all(make_writer(str(root)))
            finally:
                os.chmod(root, stat.S_IRUSR | stat.S_IWUSR | stat.S_IXUSR)

    def test_partial_data_preserved_on_mid_write_failure(self):
        with tempfile.TemporaryDirectory(prefix="timui-bundle-") as directory:
            root = Path(directory) / "bundle"
            root.mkdir()
            # A file where the fixtures directory belongs: streams land first,
            # then the writer must fail loudly instead of losing them silently.
            (root / "fixtures").write_bytes(b"blocker")
            with self.assertRaises(BundleError):
                observe_all(make_writer(str(root)))
            self.assertTrue((root / "streams" / "stdout.raw").is_file())

    def test_missing_mandatory_evidence_lists_fields(self):
        with tempfile.TemporaryDirectory(prefix="timui-bundle-") as directory:
            root = str(Path(directory) / "bundle")
            writer = make_writer(root)
            with self.assertRaises(BundleError) as ctx:
                writer.observe(
                    failure_identity={"predicate": "menu-visible"},
                    last_accepted_step=0,
                    unmet_predicate="menu-visible",
                    state={}, stdout=b"", stderr=b"", fixtures={})
            self.assertIn("step", str(ctx.exception))
            self.assertIn("state", str(ctx.exception))

    def test_empty_predicate_rejected(self):
        with tempfile.TemporaryDirectory(prefix="timui-bundle-") as directory:
            root = str(Path(directory) / "bundle")
            writer = make_writer(root)
            with self.assertRaises(BundleError):
                writer.observe(
                    failure_identity={"predicate": "", "step": 0,
                                      "state": "s"},
                    last_accepted_step=0,
                    unmet_predicate="",
                    state={}, stdout=b"", stderr=b"", fixtures={})

    def test_finalize_before_observe_rejected(self):
        with tempfile.TemporaryDirectory(prefix="timui-bundle-") as directory:
            root = str(Path(directory) / "bundle")
            writer = make_writer(root)
            with self.assertRaises(BundleError) as ctx:
                writer.finalize(outcome={"child_state": "exited",
                                         "exit_status": 0})
            self.assertIn("observe", str(ctx.exception))


class FailureBundleReview(unittest.TestCase):
    """K0 review regressions: containment, one-shot roots, corrupt metadata."""

    def test_dotdot_fixture_rejected_before_any_write(self):
        with tempfile.TemporaryDirectory(prefix="timui-bundle-") as directory:
            root = Path(directory) / "bundle"
            writer = make_writer(str(root))
            with self.assertRaises(BundleError) as ctx:
                writer.observe(
                    failure_identity={"predicate": "p", "step": 0,
                                      "state": "s"},
                    last_accepted_step=0, unmet_predicate="p", state={},
                    stdout=b"", stderr=b"", fixtures={"../outside.c": b"x"})
            self.assertIn("outside.c", str(ctx.exception))
            self.assertFalse((root / "streams").exists())
            self.assertFalse((Path(directory) / "outside.c").exists())

    def test_dot_and_nul_fixture_names_rejected(self):
        with tempfile.TemporaryDirectory(prefix="timui-bundle-") as directory:
            root = str(Path(directory) / "bundle")
            for name in (".", "a\x00b"):
                with self.subTest(name=name):
                    with self.assertRaises(BundleError):
                        make_writer(root).observe(
                            failure_identity={"predicate": "p", "step": 0,
                                              "state": "s"},
                            last_accepted_step=0, unmet_predicate="p",
                            state={}, stdout=b"", stderr=b"",
                            fixtures={name: b"x"})

    def test_missing_declared_fixture_rejected(self):
        with tempfile.TemporaryDirectory(prefix="timui-bundle-") as directory:
            root = str(Path(directory) / "bundle")
            trace = sample_trace()
            trace["fixtures"].append({"name": "extra.c", "byte_len": 1,
                                     "hex": b"q".hex()})
            writer = BundleWriter(root, trace, sample_provenance())
            with self.assertRaises(BundleError) as ctx:
                writer.observe(
                    failure_identity={"predicate": "p", "step": 0,
                                      "state": "s"},
                    last_accepted_step=0, unmet_predicate="p", state={},
                    stdout=b"", stderr=b"", fixtures={"main.c": b"int m"})
            self.assertIn("extra.c", str(ctx.exception))

    def test_observe_is_one_shot(self):
        with tempfile.TemporaryDirectory(prefix="timui-bundle-") as directory:
            root = str(Path(directory) / "bundle")
            writer = make_writer(root)
            observe_all(writer)
            with self.assertRaises(BundleError) as ctx:
                observe_all(writer)
            self.assertIn("once", str(ctx.exception))

    def test_existing_bundle_root_reuse_rejected(self):
        with tempfile.TemporaryDirectory(prefix="timui-bundle-") as directory:
            root = str(Path(directory) / "bundle")
            observe_all(make_writer(root))
            with self.assertRaises(BundleError) as ctx:
                observe_all(make_writer(root))
            self.assertIn("manifest", str(ctx.exception))

    def test_finalize_corrupt_manifest_raises_bundle_error(self):
        with tempfile.TemporaryDirectory(prefix="timui-bundle-") as directory:
            root = Path(directory) / "bundle"
            writer = make_writer(str(root))
            observe_all(writer)
            (root / "manifest.json").write_bytes(b'{"stage": "obs')
            with self.assertRaises(BundleError):
                writer.finalize(outcome={"child_state": "exited",
                                         "exit_status": 0})

    def test_finalize_non_object_manifest_raises_bundle_error(self):
        with tempfile.TemporaryDirectory(prefix="timui-bundle-") as directory:
            root = Path(directory) / "bundle"
            writer = make_writer(str(root))
            observe_all(writer)
            (root / "manifest.json").write_bytes(b"[1, 2]")
            with self.assertRaises(BundleError):
                writer.finalize(outcome={"child_state": "exited",
                                         "exit_status": 0})

    def test_verify_corrupt_bundle_returns_mismatch(self):
        with tempfile.TemporaryDirectory(prefix="timui-bundle-") as directory:
            root = Path(directory) / "bundle"
            observe_all(make_writer(str(root)))
            (root / "manifest.json").write_bytes(b'{"stage": "obs')
            mismatches = verify_provenance(str(root), current_pins())
            self.assertEqual(len(mismatches), 1)
            self.assertIn("unreadable", mismatches[0])

    def test_verify_non_object_manifest_returns_mismatch(self):
        with tempfile.TemporaryDirectory(prefix="timui-bundle-") as directory:
            root = Path(directory) / "bundle"
            observe_all(make_writer(str(root)))
            (root / "manifest.json").write_bytes(b"[1, 2]")
            mismatches = verify_provenance(str(root), current_pins())
            self.assertTrue(any("object" in item for item in mismatches),
                            mismatches)

    def test_verify_non_object_trace_returns_mismatch(self):
        with tempfile.TemporaryDirectory(prefix="timui-bundle-") as directory:
            root = Path(directory) / "bundle"
            observe_all(make_writer(str(root)))
            (root / "trace.json").write_bytes(b"[1]")
            mismatches = verify_provenance(str(root), current_pins())
            self.assertTrue(any("object" in item for item in mismatches),
                            mismatches)

    def test_verify_missing_declared_fixture_file(self):
        with tempfile.TemporaryDirectory(prefix="timui-bundle-") as directory:
            root = Path(directory) / "bundle"
            trace = sample_trace()
            trace["fixtures"].append({"name": "extra.c", "byte_len": 1,
                                     "hex": b"q".hex()})
            writer = BundleWriter(root, trace, sample_provenance())
            writer.observe(
                failure_identity={"predicate": "p", "step": 0, "state": "s"},
                last_accepted_step=0, unmet_predicate="p", state={},
                stdout=b"", stderr=b"",
                fixtures={"main.c": b"int m", "extra.c": b"q"})
            (root / "fixtures" / "extra.c").unlink()
            mismatches = verify_provenance(str(root), current_pins())
            self.assertTrue(any("extra.c" in item for item in mismatches),
                            mismatches)

    def test_non_json_state_rejected(self):
        with tempfile.TemporaryDirectory(prefix="timui-bundle-") as directory:
            root = str(Path(directory) / "bundle")
            with self.assertRaises(BundleError):
                make_writer(root).observe(
                    failure_identity={"predicate": "p", "step": 0,
                                      "state": "s"},
                    last_accepted_step=0, unmet_predicate="p",
                    state={"frame": object()}, stdout=b"", stderr=b"",
                    fixtures={"main.c": b"int m"})

    def test_non_json_trace_rejected(self):
        with tempfile.TemporaryDirectory(prefix="timui-bundle-") as directory:
            root = str(Path(directory) / "bundle")
            trace = sample_trace()
            trace["dimensions"] = {"cols", "rows"}
            with self.assertRaises(BundleError):
                BundleWriter(root, trace, sample_provenance()).observe(
                    failure_identity={"predicate": "p", "step": 0,
                                      "state": "s"},
                    last_accepted_step=0, unmet_predicate="p", state={},
                    stdout=b"", stderr=b"", fixtures={"main.c": b"int m"})

    def test_non_json_provenance_rejected(self):
        with tempfile.TemporaryDirectory(prefix="timui-bundle-") as directory:
            root = str(Path(directory) / "bundle")
            provenance = sample_provenance()
            provenance["tool_versions"] = {"lane": object()}
            with self.assertRaises(BundleError):
                BundleWriter(root, sample_trace(), provenance).observe(
                    failure_identity={"predicate": "p", "step": 0,
                                      "state": "s"},
                    last_accepted_step=0, unmet_predicate="p", state={},
                    stdout=b"", stderr=b"", fixtures={"main.c": b"int m"})

    def test_non_json_outcome_rejected(self):
        with tempfile.TemporaryDirectory(prefix="timui-bundle-") as directory:
            root = str(Path(directory) / "bundle")
            writer = make_writer(root)
            observe_all(writer)
            with self.assertRaises(BundleError):
                writer.finalize(outcome={"child_state": "exited",
                                         "exit_status": 0,
                                         "cleanup": object()})

    def test_verify_missing_state_artifact(self):
        with tempfile.TemporaryDirectory(prefix="timui-bundle-") as directory:
            root = Path(directory) / "bundle"
            observe_all(make_writer(str(root)))
            (root / "observed_state.json").unlink()
            mismatches = verify_provenance(str(root), current_pins())
            self.assertTrue(any("observed_state.json" in item
                                for item in mismatches), mismatches)

    def test_verify_missing_stdout_artifact(self):
        with tempfile.TemporaryDirectory(prefix="timui-bundle-") as directory:
            root = Path(directory) / "bundle"
            observe_all(make_writer(str(root)))
            (root / "streams" / "stdout.raw").unlink()
            mismatches = verify_provenance(str(root), current_pins())
            self.assertTrue(any("stdout.raw" in item for item in mismatches),
                            mismatches)

    def test_verify_malformed_provenance(self):
        with tempfile.TemporaryDirectory(prefix="timui-bundle-") as directory:
            root = Path(directory) / "bundle"
            observe_all(make_writer(str(root)))
            manifest_path = root / "manifest.json"
            manifest = json.loads(manifest_path.read_text())
            manifest["provenance"] = "oops"
            manifest_path.write_text(json.dumps(manifest))
            mismatches = verify_provenance(str(root), current_pins())
            self.assertTrue(any("provenance" in item for item in mismatches),
                            mismatches)

    def test_verify_corrupt_state_file(self):
        with tempfile.TemporaryDirectory(prefix="timui-bundle-") as directory:
            root = Path(directory) / "bundle"
            observe_all(make_writer(str(root)))
            (root / "observed_state.json").write_bytes(b'{"geometry": ')
            mismatches = verify_provenance(str(root), current_pins())
            self.assertTrue(any("observed_state.json" in item
                                for item in mismatches), mismatches)

    def test_none_last_accepted_step_allowed(self):
        with tempfile.TemporaryDirectory(prefix="timui-bundle-") as directory:
            root = Path(directory) / "bundle"
            writer = make_writer(str(root))
            writer.observe(
                failure_identity={"predicate": "startup", "step": 0,
                                  "state": "boot"},
                last_accepted_step=None, unmet_predicate="startup",
                state={}, stdout=b"", stderr=b"",
                fixtures={"main.c": b"int m"})
            manifest = json.loads((root / "manifest.json").read_text())
            self.assertIsNone(manifest["last_accepted_step"])

    def test_stage1_manifest_atomic(self):
        with tempfile.TemporaryDirectory(prefix="timui-bundle-") as directory:
            root = Path(directory) / "bundle"
            root.mkdir()
            (root / "manifest.json.tmp").mkdir()
            with self.assertRaises(BundleError):
                observe_all(make_writer(str(root)))
            self.assertFalse((root / "manifest.json").exists())
            self.assertTrue((root / "streams" / "stdout.raw").is_file())

    def test_failed_finalize_preserves_observed_manifest(self):
        with tempfile.TemporaryDirectory(prefix="timui-bundle-") as directory:
            root = Path(directory) / "bundle"
            writer = make_writer(str(root))
            observe_all(writer)
            os.chmod(root, stat.S_IRUSR | stat.S_IXUSR)
            try:
                with self.assertRaises(BundleError):
                    writer.finalize(outcome={"child_state": "exited",
                                             "exit_status": 0})
            finally:
                os.chmod(root, stat.S_IRUSR | stat.S_IWUSR | stat.S_IXUSR)
            manifest = json.loads((root / "manifest.json").read_text())
            self.assertEqual(manifest["stage"], "observed")
            self.assertFalse((root / "manifest.json.tmp").exists())

    def test_moderately_nested_state_roundtrips(self):
        with tempfile.TemporaryDirectory(prefix="timui-bundle-") as directory:
            root = Path(directory) / "bundle"
            writer = make_writer(str(root))
            writer.observe(
                failure_identity={"predicate": "menu-visible",
                                  "step": 1, "state": "menu-open"},
                last_accepted_step=0,
                unmet_predicate="menu-visible",
                state=deep_state(16),
                stdout=b"\x1b[Hmenu",
                stderr=b"",
                fixtures={"main.c": b"int m"},
            )
            self.assertEqual(verify_provenance(str(root), current_pins()),
                             [])

    def test_bounded_deep_state_observe_roundtrips(self):
        with tempfile.TemporaryDirectory(prefix="timui-bundle-") as directory:
            root = Path(directory) / "bundle"
            writer = make_writer(str(root))
            writer.observe(
                failure_identity={"predicate": "menu-visible",
                                  "step": 1, "state": "menu-open"},
                last_accepted_step=0,
                unmet_predicate="menu-visible",
                state=deep_state(500),
                stdout=b"\x1b[Hmenu",
                stderr=b"",
                fixtures={"main.c": b"int m"},
            )
            self.assertEqual(verify_provenance(str(root), current_pins()),
                             [])

    def test_recursion_error_at_dump_is_typed_error(self):
        with tempfile.TemporaryDirectory(prefix="timui-bundle-") as directory:
            root = Path(directory) / "bundle"
            writer = make_writer(str(root))
            with mock.patch("failure_bundle.json.dumps",
                            side_effect=RecursionError("depth")):
                with self.assertRaises(BundleError):
                    writer.observe(
                        failure_identity={"predicate": "menu-visible",
                                          "step": 1, "state": "menu-open"},
                        last_accepted_step=0,
                        unmet_predicate="menu-visible",
                        state={"views": 1},
                        stdout=b"",
                        stderr=b"",
                        fixtures={"main.c": b"int m"})

    def test_recursion_error_at_finalize_load_is_typed_error(self):
        with tempfile.TemporaryDirectory(prefix="timui-bundle-") as directory:
            root = Path(directory) / "bundle"
            writer = make_writer(str(root))
            observe_all(writer)
            with mock.patch("failure_bundle.json.loads",
                            side_effect=RecursionError("depth")):
                with self.assertRaises(BundleError):
                    writer.finalize(outcome={"child_state": "exited",
                                             "exit_status": 0})

    def test_recursion_error_at_verify_returns_mismatch(self):
        with tempfile.TemporaryDirectory(prefix="timui-bundle-") as directory:
            root = Path(directory) / "bundle"
            observe_all(make_writer(str(root)))
            with mock.patch("failure_bundle.json.loads",
                            side_effect=RecursionError("depth")):
                mismatches = verify_provenance(str(root), current_pins())
            self.assertEqual(len(mismatches), 1)
            self.assertIn("unreadable", mismatches[0])

    def test_recursion_error_at_state_load_returns_mismatch(self):
        real_loads = json.loads
        calls = []

        def flaky_loads(text, *args, **kwargs):
            calls.append(text)
            if len(calls) == 3:
                raise RecursionError("depth")
            return real_loads(text, *args, **kwargs)

        with tempfile.TemporaryDirectory(prefix="timui-bundle-") as directory:
            root = Path(directory) / "bundle"
            observe_all(make_writer(str(root)))
            with mock.patch("failure_bundle.json.loads",
                            side_effect=flaky_loads):
                mismatches = verify_provenance(str(root), current_pins())
            self.assertTrue(any("unreadable" in item for item in mismatches),
                            mismatches)


if __name__ == "__main__":
    unittest.main()
