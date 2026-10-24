#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Directory cleanup keeps this invocation's primary failure intact.

The constructor observer records this invocation's real bridge exceptions;
the deletion-boundary observer copies primary facts before the injected fault.
All assertions precede test fallback deletion.
Pump/validation are synthetic; these guards launch no native child.
See docs/handoff/2026-10-04-turbo-testing-fixture-cleanup.md.
"""
from contextlib import contextmanager
from pathlib import Path
import shutil
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import bridge

STDOUT = b"partial\x00stdout\xff"
STDERR = b"owned\x00stderr\xfe"
VALID_STDOUT = b'{"synthetic":"observation"}\n'
FIXTURE = b"owned fixture\x00\xff"
KINDS = ("launch", "timeout", "process", "observation")


def failure_facts(failure):
    return (failure.kind, failure.stdout, failure.stderr, failure.returncode,
            failure.initial_group_signal, failure.fixture_directory,
            failure.__cause__)


@contextmanager
def fixture_owner(parent, kind=None, cleanup_error=None):
    """Own bounded directories; observe the production deletion boundary."""
    real_mkdtemp, real_rmtree = tempfile.mkdtemp, shutil.rmtree
    origin = (OSError("launch refused") if kind == "launch" else
              ValueError("observation refused") if kind == "observation" else None)
    stdout = VALID_STDOUT if kind in (None, "observation") else STDOUT
    status = None if kind == "reap" else -9 if kind == "timeout" else 7 if kind == "process" else 0
    probe = SimpleNamespace(directory=None, before=[], failures=[], origin=origin,
                            request=None, stdout=stdout, status=status)
    original_init = bridge.BridgeFailure.__init__

    def remember_failure(failure, *args, **kwargs):
        original_init(failure, *args, **kwargs)
        probe.failures.append(failure)

    def owned_mkdtemp(*args, **kwargs):
        if kwargs.get("prefix") == "timui-native-process-":
            kwargs = dict(kwargs, dir=str(parent))
            directory = real_mkdtemp(*args, **kwargs)
            probe.directory = Path(directory)
            return directory
        return real_mkdtemp(*args, **kwargs)

    def pump(command, request, directory, timeout):
        probe.request = request
        if kind is not None:
            (Path(directory) / "owned.raw").write_bytes(FIXTURE)
        if kind == "launch":
            raise origin
        return stdout, STDERR, status, "timeout" if kind in ("timeout", "reap") else None, "sent"

    def remove(directory, *args, **kwargs):
        if Path(directory) != probe.directory:
            raise AssertionError("deletion escaped the owned native fixture")
        primary = probe.failures[0] if probe.failures else None
        probe.before.append({
            "primary": primary,
            "facts": failure_facts(primary) if primary is not None else None,
            "files": {path.name: path.read_bytes()
                      for path in Path(directory).iterdir()},
        })
        if cleanup_error is not None:
            raise cleanup_error
        return real_rmtree(directory, *args, **kwargs)

    with mock.patch.object(bridge.BridgeFailure, "__init__", new=remember_failure), \
         mock.patch.object(bridge.tempfile, "mkdtemp", side_effect=owned_mkdtemp), \
         mock.patch.object(bridge, "pump", side_effect=pump), \
         mock.patch.object(bridge, "validate_response", return_value=(),
                           side_effect=origin if kind == "observation" else None), \
         mock.patch.object(bridge.shutil, "rmtree", side_effect=remove), \
         mock.patch("subprocess.Popen", side_effect=AssertionError("no child launch")) as launch:
        yield probe
        launch.assert_not_called()


class FixtureCleanupPrimary(unittest.TestCase):
    def _failure(self, kind, cleanup_error):
        with tempfile.TemporaryDirectory(prefix="timui-fixture-primary-") as parent:
            with fixture_owner(parent, kind, cleanup_error) as probe:
                with self.assertRaises(bridge.BridgeFailure) as caught:
                    bridge.run_case("/synthetic/helper", b"abc", [])
            self.assertEqual(len(probe.before), 1)
            before = probe.before[0]
            primary = before["primary"]
            self.assertIs(caught.exception, primary)
            self.assertEqual(primary.kind, kind)
            self.assertEqual(failure_facts(primary), before["facts"])
            self.assertIs(primary.__cause__, probe.origin)
            self.assertEqual(primary.fixture_directory, str(probe.directory))
            if cleanup_error is None:
                self.assertIsNone(getattr(primary, "fixture_cleanup_error", None))
                self.assertFalse(probe.directory.exists())
            else:
                self.assertIs(primary.fixture_cleanup_error, cleanup_error)
                self.assertEqual({path.name: path.read_bytes()
                                  for path in probe.directory.iterdir()}, before["files"])
                self.assertEqual(before["files"], {"owned.raw": FIXTURE})

    def test_primary_failures_survive_successful_fixture_cleanup(self):
        for kind in KINDS:
            with self.subTest(kind=kind):
                self._failure(kind, None)

    def test_secondary_cleanup_fault_keeps_identical_primary(self):
        for kind in KINDS:
            with self.subTest(kind=kind):
                self._failure(kind, OSError("fixture removal refused"))

    def test_normal_success_removes_only_owned_fixture(self):
        with tempfile.TemporaryDirectory(prefix="timui-fixture-success-") as parent:
            with fixture_owner(parent) as probe:
                result = bridge.run_case("/synthetic/helper", b"abc", [])
            self.assertEqual((result.stdout, result.stderr, result.returncode),
                             (VALID_STDOUT, STDERR, 0))
            self.assertTrue(result.cleanup_ok)
            self.assertEqual(result.fixture_directory, str(probe.directory))
            self.assertEqual(result.initial_group_signal, "sent")
            self.assertFalse(probe.directory.exists())
            self.assertEqual(len(probe.before), 1)
            self.assertIsNone(probe.before[0]["primary"])

    def test_cleanup_only_fault_stays_visible_with_original_cause(self):
        with tempfile.TemporaryDirectory(prefix="timui-fixture-only-") as parent:
            error = OSError("fixture removal refused")
            with fixture_owner(parent, cleanup_error=error) as probe:
                with self.assertRaises(bridge.BridgeFailure) as caught:
                    bridge.run_case("/synthetic/helper", b"abc", [])
            failure = caught.exception
            self.assertEqual(failure.kind, "fixture_cleanup")
            self.assertIs(failure.__cause__, error)
            self.assertIsNone(getattr(failure, "fixture_cleanup_error", None))
            self.assertEqual((failure.stdout, failure.stderr, failure.returncode,
                              failure.initial_group_signal, failure.fixture_directory),
                             (VALID_STDOUT, STDERR, 0, "sent", str(probe.directory)))
            self.assertTrue(probe.directory.is_dir())

    def test_outer_handler_is_not_this_invocations_primary(self):
        outer = bridge.BridgeFailure("caller", b"unrelated", b"", 1, "/unrelated")
        with tempfile.TemporaryDirectory(prefix="timui-fixture-outer-") as parent:
            error = OSError("fixture removal refused")
            try:
                raise outer
            except bridge.BridgeFailure:
                with fixture_owner(parent, cleanup_error=error):
                    with self.assertRaises(bridge.BridgeFailure) as caught:
                        bridge.run_case("/synthetic/helper", b"abc", [])
            self.assertEqual(caught.exception.kind, "fixture_cleanup")
            self.assertIs(caught.exception.__cause__, error)
            self.assertIsNone(getattr(outer, "fixture_cleanup_error", None))

    def test_unknown_reap_retains_fixture_without_deletion_attempt(self):
        with tempfile.TemporaryDirectory(prefix="timui-fixture-reap-") as parent:
            with fixture_owner(parent, "reap", OSError("must not delete")) as probe:
                with self.assertRaises(bridge.BridgeFailure) as caught:
                    bridge.run_case("/synthetic/helper", b"abc", [])
            failure = caught.exception
            self.assertIs(failure, probe.failures[0])
            self.assertEqual(failure.kind, "reap")
            self.assertEqual((failure.stdout, failure.stderr, failure.returncode,
                              failure.initial_group_signal, failure.fixture_directory),
                             (STDOUT, STDERR, None, "sent", str(probe.directory)))
            self.assertIsNone(getattr(failure, "fixture_cleanup_error", None))
            self.assertEqual(probe.before, [])
            self.assertEqual((probe.directory / "owned.raw").read_bytes(), FIXTURE)


if __name__ == "__main__":
    unittest.main()
