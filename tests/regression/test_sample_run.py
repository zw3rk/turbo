#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Exercise the actual Turbo sample with an authored child on a controlling PTY.

Issue: docs/research/borland-editor-0.4/REVIEW.md, Run reconciliation.
No user source program is executed: the fixture compiler copies its own
authored, Make-built executable into the requested fresh output path.
"""
import argparse
import contextlib
import fcntl
import os
from pathlib import Path
import pty
import select
import signal
import struct
import subprocess
import tempfile
import termios
import time
import unittest

ARGS = None
RUN = b"\x1b[20;5~"


class Process:
    def __init__(self, pid):
        self.pid, self.returncode = pid, None

    def poll(self):
        if self.returncode is None:
            result, status = os.waitpid(self.pid, os.WNOHANG)
            if result == self.pid:
                self.returncode = os.waitstatus_to_exitcode(status)
        return self.returncode


class RunSample(unittest.TestCase):
    @staticmethod
    def size(fd, columns, rows):
        fcntl.ioctl(fd, termios.TIOCSWINSZ,
                    struct.pack("HHHH", rows, columns, columns * 8, rows * 16))

    @staticmethod
    def pump(fd, wire, seconds=0.02):
        if select.select([fd], [], [], seconds)[0]:
            until = time.monotonic() + 0.02
            while True:
                try:
                    data = os.read(fd, 65536)
                except OSError:
                    break
                if not data:
                    break
                wire.extend(data)
                if time.monotonic() >= until or not select.select([fd], [], [], 0)[0]:
                    break

    def wait(self, fd, wire, predicate, seconds=4):
        until = time.monotonic() + seconds
        while time.monotonic() < until:
            if predicate():
                return True
            self.pump(fd, wire)
        return predicate()

    def screen(self, wire, columns=80, rows=25):
        if not wire:
            return ""
        result = subprocess.run(
            [str(Path(ARGS.renderer).resolve()), "--cols", str(columns),
             "--rows", str(rows)], input=bytes(wire), stdout=subprocess.PIPE,
            stderr=subprocess.PIPE, timeout=2, check=False)
        self.assertEqual(result.returncode, 0, result.stderr)
        return result.stdout.decode("utf-8")

    def workspace_dirty_marker(self, wire, columns=80, rows=25):
        """Read this file's dirty marker on its Workspace sidebar row."""
        basename = "two space.c"
        for line in self.screen(wire, columns, rows).splitlines():
            title = line.find(basename)
            border = line.find("║")
            marker = border - 2
            if title >= 0 and marker >= title + len(basename):
                return line[marker]
        return None

    def help_modal_visible(self, wire):
        screen = self.screen(wire)
        return "╔[●] Help" in screen and "--- File & Workspace ---" in screen

    def open_file_modal_visible(self, wire, columns=80, rows=25):
        return "Open file: Enter accepts / Esc cancels" in self.screen(
            wire, columns, rows)

    @contextlib.contextmanager
    def app(self, directory, compile_mode="success", program_mode="input",
            name="turbo_c", extra=()):
        directory = Path(directory)
        path = directory / "two space.c"
        path.write_bytes(b"alpha\r\n")
        record = directory / "compiled-source"
        executed = directory / "executed-path"
        entered = directory / "program-input"
        env = os.environ.copy()
        env.update(TERM="xterm-256color", TERM_PROGRAM="Apple_Terminal",
                   CC=f"'{Path(ARGS.fixture).resolve()}' --compile-fixture",
                   CFLAGS="", RUN_TEST_SOURCE_RECORD=str(record),
                   RUN_TEST_EXEC_RECORD=str(executed), RUN_TEST_INPUT_RECORD=str(entered),
                   RUN_TEST_COMPILE_MODE=compile_mode, RUN_TEST_PROGRAM_MODE=program_mode)
        master, slave = pty.openpty()
        self.size(slave, 80, 25)
        before = termios.tcgetattr(slave)
        pid = os.fork()
        if pid == 0:
            try:
                os.close(master)
                os.setsid()
                fcntl.ioctl(slave, termios.TIOCSCTTY, 0)
                for number in (0, 1, 2):
                    os.dup2(slave, number)
                if slave > 2:
                    os.close(slave)
                executable = str(Path(ARGS.build).resolve() / name)
                os.execve(executable, [executable, str(path), *extra], env)
            except BaseException:
                os._exit(99)
        os.close(slave)
        child, wire = Process(pid), bytearray()
        try:
            self.assertTrue(self.wait(master, wire, lambda:
                self.workspace_dirty_marker(wire) == " "))
            self.assertEqual(path.read_bytes(), b"alpha\r\n")
            yield child, master, wire, path, record, executed, entered, before
        finally:
            if child.poll() is None:
                os.kill(child.pid, signal.SIGTERM)
                if not self.wait(master, wire, lambda: child.poll() is not None):
                    os.kill(child.pid, signal.SIGKILL)
                    os.waitpid(child.pid, 0)
            os.close(master)

    def ready(self, fd, wire, executed):
        self.assertTrue(self.wait(fd, wire, lambda: b"RUN_READY" in wire), bytes(wire[-1200:]))
        self.assertIn(b"canon=1 echo=1 signals=1 blocking=1 foreground=1 argc=1 sigint=1 unmasked=1", wire)
        self.assertTrue(executed.is_file())
        output = Path(executed.read_text().splitlines()[1])
        self.assertTrue(output.is_absolute())
        self.assertNotEqual(output.name, "two space.c.out")
        return output

    def resumed(self, child, fd, wire, status, columns=80, rows=25):
        self.assertTrue(self.wait(fd, wire, lambda:
            status.encode() + b"; press Enter to return to the IDE" in wire),
            bytes(wire[-1500:]))
        self.pump(fd, wire, 0.12)
        self.assertEqual(wire.count(b"\x1b[?1049h"), 1,
                         "Run hid the user screen before acknowledgement")
        self.assertIsNone(child.poll())
        os.write(fd, b"\n")
        self.assertTrue(self.wait(fd, wire, lambda:
            wire.count(b"\x1b[?1049h") >= 2
            and status in self.screen(wire, columns, rows)), bytes(wire[-1500:]))
        self.assertIsNone(child.poll())
        # F10 starts on the Sys root item; Right selects File, then Enter
        # chooses Open. Alt-F is Emacs word-forward.
        os.write(fd, b"\x1b[21~\x1b[C\r")
        self.assertTrue(self.wait(fd, wire, lambda:
            self.open_file_modal_visible(wire, columns, rows)),
            self.screen(wire, columns, rows))
        os.write(fd, b"\x1b[27u\x1b[27u")
        self.assertTrue(self.wait(fd, wire, lambda:
            not self.open_file_modal_visible(wire, columns, rows)
            and "Saved exact requested snapshot" in self.screen(wire, columns, rows)
            and self.workspace_dirty_marker(wire, columns, rows) == " "),
            self.screen(wire, columns, rows))
        self.assertEqual(self.workspace_dirty_marker(wire, columns, rows), " ")

    def quit(self, child, fd, wire, before):
        os.write(fd, b"\x1bx")
        self.assertTrue(self.wait(fd, wire, lambda: child.poll() is not None))
        self.assertEqual(child.returncode, 0)
        self.assertEqual(termios.tcgetattr(fd), before)

    def test_input_resize_clipboard_history_and_exact_save_survive(self):
        with tempfile.TemporaryDirectory(prefix="timui-run-input-") as directory:
            with self.app(directory) as (child, fd, wire, path, record, executed, entered, before):
                os.write(fd, b"Z")
                self.assertTrue(self.wait(fd, wire, lambda:
                    self.workspace_dirty_marker(wire) == "*"), self.screen(wire))
                os.write(fd, b"\x1b[1;2D\x1b[2;5~" + RUN)
                output = self.ready(fd, wire, executed)
                self.assertEqual(record.read_bytes(), b"Zalpha\r\n")
                self.assertEqual(path.read_bytes(), b"Zalpha\r\n")
                self.size(fd, 92, 29)
                os.write(fd, b"forty_two\n")
                self.resumed(child, fd, wire, "Run exited: 7", 92, 29)
                self.assertEqual(entered.read_bytes(), b"forty_two")
                self.assertFalse(output.exists(), "owned program artifact was retained")
                self.assertIn("Saved exact requested snapshot", self.screen(wire, 92, 29))
                os.write(fd, b"\x1b[F\x1b[2;2~\x1bOQ")
                self.assertTrue(self.wait(fd, wire, lambda: path.read_bytes() == b"ZalphaZ\r\n"))
                os.write(fd, b"\x1b[23~\x1b[23~\x1bOQ")
                self.assertTrue(self.wait(fd, wire, lambda: path.read_bytes() == b"alpha\r\n"))
                self.quit(child, fd, wire, before)

    def test_ctrl_c_and_stopped_child_return_to_live_editor(self):
        for key, status in ((b"\x03", "Run signal: 2"), (b"\x1a", "Run cancelled")):
            with self.subTest(key=key), tempfile.TemporaryDirectory(prefix="timui-run-signal-") as directory:
                with self.app(directory, program_mode="hang") as (child, fd, wire, path, record, executed, entered, before):
                    os.write(fd, RUN)
                    self.ready(fd, wire, executed)
                    os.write(fd, key)
                    self.resumed(child, fd, wire, status)
                    self.assertEqual(path.read_bytes(), b"alpha\r\n")
                    self.quit(child, fd, wire, before)

    def test_child_terminal_changes_are_restored(self):
        with tempfile.TemporaryDirectory(prefix="timui-run-modes-") as directory:
            with self.app(directory, program_mode="mutate") as (child, fd, wire, path, record, executed, entered, before):
                os.write(fd, RUN)
                self.ready(fd, wire, executed)
                self.resumed(child, fd, wire, "Run exited: 7")
                self.quit(child, fd, wire, before)

    def test_child_stdin_eof_returns_to_editor(self):
        with tempfile.TemporaryDirectory(prefix="timui-run-eof-") as directory:
            with self.app(directory) as (child, fd, wire, path, record, executed, entered, before):
                os.write(fd, RUN)
                self.ready(fd, wire, executed)
                os.write(fd, b"\x04")
                self.resumed(child, fd, wire, "Run exited: 96")
                self.assertFalse(entered.exists())
                self.quit(child, fd, wire, before)

    def test_first_mouse_click_after_run_has_no_old_capture(self):
        with tempfile.TemporaryDirectory(prefix="timui-run-mouse-") as directory:
            with self.app(directory) as (child, fd, wire, path, record, executed, entered, before):
                os.write(fd, RUN)
                self.ready(fd, wire, executed)
                os.write(fd, b"word\n")
                self.assertTrue(self.wait(fd, wire, lambda:
                    b"Run exited: 7; press Enter to return to the IDE" in wire))
                os.write(fd, b"\n")
                self.assertTrue(self.wait(fd, wire, lambda:
                    wire.count(b"\x1b[?1049h") == 2
                    and "Run exited: 7" in self.screen(wire)
                    and "alpha" in self.screen(wire)))
                lines = self.screen(wire).splitlines()
                row = max(i for i, line in enumerate(lines) if "alpha" in line)
                column = lines[row].index("alpha") + 2
                press = f"\x1b[<0;{column + 1};{row + 1}M".encode()
                release = f"\x1b[<0;{column + 1};{row + 1}m".encode()
                os.write(fd, press)
                self.pump(fd, wire, 0.08)
                os.write(fd, release + b"Z\x1bOQ")
                self.assertTrue(self.wait(fd, wire, lambda:
                    path.read_bytes() == b"alZpha\r\n"), bytes(wire[-1600:]))
                # Wheel down/up must not steal a later content click.
                os.write(fd, f"\x1b[<65;{column + 1};{row + 1}M".encode())
                os.write(fd, f"\x1b[<64;{column + 1};{row + 1}M".encode())
                os.write(fd, press + release + b"Y\x1bOQ")
                self.assertTrue(self.wait(fd, wire, lambda:
                    path.read_bytes() == b"alYZpha\r\n"))
                self.quit(child, fd, wire, before)

    def test_run_during_held_mouse_cancels_old_gesture(self):
        with tempfile.TemporaryDirectory(prefix="timui-run-held-mouse-") as directory:
            with self.app(directory) as (child, fd, wire, path, record, executed, entered, before):
                lines = self.screen(wire).splitlines()
                row = max(i for i, line in enumerate(lines) if "alpha" in line)
                column = lines[row].index("alpha") + 2
                os.write(fd, f"\x1b[<0;{column + 1};{row + 1}M".encode() + RUN)
                self.ready(fd, wire, executed)
                os.write(fd, b"held\n")
                self.assertTrue(self.wait(fd, wire, lambda:
                    b"Run exited: 7; press Enter to return to the IDE" in wire))
                os.write(fd, b"\n")
                self.assertTrue(self.wait(fd, wire, lambda:
                    wire.count(b"\x1b[?1049h") == 2
                    and "Run exited: 7" in self.screen(wire)
                    and "alpha" in self.screen(wire)))
                lines = self.screen(wire).splitlines()
                row = max(i for i, line in enumerate(lines) if "alpha" in line)
                column = lines[row].index("alpha") + 2
                press = f"\x1b[<0;{column + 1};{row + 1}M".encode()
                release = f"\x1b[<0;{column + 1};{row + 1}m".encode()
                os.write(fd, press + release + b"Y\x1bOQ")
                self.assertTrue(self.wait(fd, wire, lambda:
                    path.read_bytes() == b"alYpha\r\n"), bytes(wire[-1600:]))
                self.quit(child, fd, wire, before)

    def test_save_refusal_keeps_document_dirty_and_does_not_build(self):
        with tempfile.TemporaryDirectory(prefix="timui-run-save-fail-") as directory:
            with self.app(directory) as (child, fd, wire, path, record, executed, entered, before):
                path.unlink()
                path.mkdir()
                os.write(fd, b"Z" + RUN)
                self.assertTrue(self.wait(fd, wire, lambda:
                    "Save failed" in self.screen(wire)))
                self.assertIn("Save failed (dirty=1)", self.screen(wire))
                self.assertEqual(self.workspace_dirty_marker(wire), "*")
                self.assertFalse(record.exists())
                self.assertFalse(executed.exists())
                self.assertTrue(path.is_dir())
                path.rmdir()
                path.write_bytes(b"alpha\r\n")
                os.write(fd, b"\x1bOQ")
                self.assertTrue(self.wait(fd, wire, lambda: path.read_bytes() == b"Zalpha\r\n"))
                self.quit(child, fd, wire, before)

    def test_failed_build_never_runs_an_old_executable(self):
        with tempfile.TemporaryDirectory(prefix="timui-run-build-fail-") as directory:
            with self.app(directory, compile_mode="fail") as (child, fd, wire, path, record, executed, entered, before):
                old = Path(str(path) + ".out")
                old.write_bytes(b"OLDER_ARTIFACT")
                os.write(fd, b"Z" + RUN)
                self.assertTrue(self.wait(fd, wire, lambda:
                    "Run build failed: 4" in self.screen(wire)))
                self.assertEqual(record.read_bytes(), b"Zalpha\r\n")
                self.assertEqual(path.read_bytes(), b"Zalpha\r\n")
                self.assertFalse(executed.exists())
                self.assertEqual(old.read_bytes(), b"OLDER_ARTIFACT")
                self.assertEqual(wire.count(b"\x1b[?1049h"), 1)
                self.quit(child, fd, wire, before)

    def test_exec_error_has_no_shell_fallback_and_reopens_editor(self):
        with tempfile.TemporaryDirectory(prefix="timui-run-exec-fail-") as directory:
            with self.app(directory, compile_mode="badexec") as (child, fd, wire, path, record, executed, entered, before):
                os.write(fd, RUN)
                self.resumed(child, fd, wire, "Run execution failed")
                self.assertNotIn(b"UNEXPECTED_SHELL_EXEC", wire)
                self.assertFalse(executed.exists())
                self.quit(child, fd, wire, before)

    def test_changed_source_cancels_completed_run_build(self):
        with tempfile.TemporaryDirectory(prefix="timui-run-stale-") as directory:
            with self.app(directory, compile_mode="delay") as (child, fd, wire, path, record, executed, entered, before):
                os.write(fd, RUN)
                self.assertTrue(self.wait(fd, wire, record.exists))
                os.write(fd, b"Z")
                self.assertTrue(self.wait(fd, wire, lambda:
                    "Run cancelled: source changed" in self.screen(wire)))
                self.assertFalse(executed.exists())
                os.write(fd, b"\x1bOQ")
                self.assertTrue(self.wait(fd, wire, lambda: path.read_bytes() == b"Zalpha\r\n"))
                self.quit(child, fd, wire, before)

    def test_emacs_profile_and_function_keys_survive_run(self):
        with tempfile.TemporaryDirectory(prefix="timui-run-emacs-") as directory:
            with self.app(directory, extra=("--keys", "emacs")) as (child, fd, wire, path, record, executed, entered, before):
                os.write(fd, b"\x05!\x01\x0b\x19\x05\x1bOQ")
                self.assertTrue(self.wait(fd, wire, lambda:
                    path.read_bytes() == b"alpha!\r\n"))
                os.write(fd, b"\x1bOP")
                self.assertTrue(self.wait(fd, wire, lambda:
                    self.help_modal_visible(wire)))
                os.write(fd, b"\x1b[27u" + RUN)
                output = self.ready(fd, wire, executed)
                self.assertEqual(record.read_bytes(), b"alpha!\r\n")
                os.write(fd, b"emacs\n")
                self.resumed(child, fd, wire, "Run exited: 7")
                self.assertEqual(entered.read_bytes(), b"emacs")
                self.assertFalse(output.exists())
                os.write(fd, b"\x01\x0b\x19\x05?\x1bOQ")
                self.assertTrue(self.wait(fd, wire, lambda:
                    path.read_bytes() == b"alpha!?\r\n"))
                self.quit(child, fd, wire, before)

    def test_optional_emacs_help_describes_its_subset(self):
        for extra in ((), ("--keys", "emacs")):
            with self.subTest(keys=extra), tempfile.TemporaryDirectory(prefix="timui-run-key-help-") as directory:
                with self.app(directory, extra=extra) as (child, fd, wire, path, record, executed, entered, before):
                    os.write(fd, b"\x1bOP")
                    self.assertTrue(self.wait(fd, wire, lambda:
                        self.help_modal_visible(wire)))
                    os.write(fd, b"\x1b[1;5F")
                    if extra:
                        self.assertTrue(self.wait(fd, wire, lambda:
                            "One clipboard; no kill ring." in self.screen(wire)))
                        screen = self.screen(wire)
                        self.assertIn("Ctrl-A/E line start/end", screen)
                        self.assertIn("Ctrl-B/F left/right", screen)
                        self.assertIn("Ctrl-P/N up/down", screen)
                        self.assertIn("Ctrl-D delete; Ctrl-K kill line", screen)
                        self.assertIn("Ctrl-Y paste; Ctrl-W/Alt-W cut/copy", screen)
                        self.assertIn("Alt-B/F words", screen)
                    else:
                        self.assertTrue(self.wait(fd, wire, lambda:
                            "Use arrows/PgUp/PgDn" in self.screen(wire)))
                        self.assertNotIn("One clipboard; no kill ring", self.screen(wire))
                    self.assertEqual(path.read_bytes(), b"alpha\r\n")
                    os.write(fd, b"\x1b[27u")
                    self.quit(child, fd, wire, before)

    def test_readonly_and_editor_do_not_run(self):
        for name, extra in (("turbo_c", ("--read-only",)), ("borland_editor", ())):
            with self.subTest(sample=name), tempfile.TemporaryDirectory(prefix="timui-run-disabled-") as directory:
                with self.app(directory, name=name, extra=extra) as (child, fd, wire, path, record, executed, entered, before):
                    os.write(fd, RUN + b"\x1bOP")
                    self.assertTrue(self.wait(fd, wire, lambda:
                        self.help_modal_visible(wire)))
                    self.assertFalse(record.exists())
                    self.assertFalse(executed.exists())
                    self.assertEqual(path.read_bytes(), b"alpha\r\n")
                    os.write(fd, b"\x1b[27u")
                    self.quit(child, fd, wire, before)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--build", required=True)
    parser.add_argument("--fixture", required=True)
    parser.add_argument("--renderer", required=True)
    ARGS, rest = parser.parse_known_args()
    unittest.main(argv=[__file__, *rest])
