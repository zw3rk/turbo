#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Regression: malformed prelaunch environments must close both owned PTY fds.

Issue: source review at ce6a4b9c found dictionary-update errors outside the
prelaunch cleanup handlers. Check closure before fallback fixture teardown.
See docs/handoff/2026-10-03-turbo-testing-implementation.md.
"""
import sys
import unittest
from contextlib import ExitStack
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from pty_session import PTYSession, SessionError
from test_pty_review_setup import BUDGETS, CHILD, OwnedLaunch
from test_pty_startup_ownership import assert_fds_closed, exception_chain


class PTYEnvironmentOwnership(unittest.TestCase):
    def test_malformed_environments_close_before_any_launch(self):
        for method in ("spawn", "spawn_controlling"):
            for env in (object(), [("incomplete",)]):
                with self.subTest(method=method, env=type(env).__name__):
                    owner = OwnedLaunch()
                    caught = None
                    try:
                        with ExitStack() as stack:
                            stack.enter_context(mock.patch(
                                "pty_session.pty.openpty", side_effect=owner.openpty))
                            popen = stack.enter_context(mock.patch(
                                "pty_session.subprocess.Popen",
                                side_effect=AssertionError("unexpected launch")))
                            fork = stack.enter_context(mock.patch(
                                "pty_session.os.fork",
                                side_effect=AssertionError("unexpected fork")))
                            try:
                                getattr(PTYSession, method)(
                                    owner.argv, raw=True, budgets=BUDGETS, env=env)
                            except Exception as failure:
                                caught = failure
                            popen.assert_not_called()
                            fork.assert_not_called()
                        self.assertEqual(len(owner.fds), 2)
                        self.assertEqual(owner.pids, [])
                        assert_fds_closed(self, owner)
                        self.assertIsInstance(caught, SessionError)
                        self.assertTrue(any(isinstance(error, (TypeError, ValueError))
                                            for error in exception_chain(caught)))
                    finally:
                        owner.close()

    def test_valid_environment_reaches_child_and_closes_cleanly(self):
        for method in ("spawn", "spawn_controlling"):
            with self.subTest(method=method):
                owner = OwnedLaunch()
                owner.argv[2] = CHILD.replace(
                    "time.sleep(30)",
                    "print(os.environ['TIMUI_PTY_ENV_TEST'], flush=True)\ntime.sleep(30)")
                try:
                    with ExitStack() as stack:
                        stack.enter_context(mock.patch(
                            "pty_session.pty.openpty", side_effect=owner.openpty))
                        stack.enter_context(mock.patch(
                            "pty_session.subprocess.Popen", side_effect=owner.popen))
                        stack.enter_context(mock.patch(
                            "pty_session.os.fork", side_effect=owner.fork))
                        session = getattr(PTYSession, method)(
                            owner.argv, raw=True, budgets=BUDGETS,
                            env={"TIMUI_PTY_ENV_TEST": "kept"})
                        owner.sessions.append(session)
                    owner.wait_ready()
                    self.assertEqual(session.read_until(b"kept", timeout=3), b"kept")
                    self.assertIsNone(session.poll())
                    evidence = session.close()
                    self.assertTrue(evidence["cleanup"]["reaped"])
                    owner.assert_reaped_and_closed(self)
                finally:
                    owner.close()


if __name__ == "__main__":
    unittest.main()
