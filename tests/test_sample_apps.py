#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Drive the actual sample programs; no substitute editor or file effect."""
import argparse
import contextlib
import fcntl
import os
from pathlib import Path
import pty
import re
import select
import signal
import struct
import subprocess
import tempfile
import termios
import time
import unittest


ARGS = None


class Samples(unittest.TestCase):
    def bin_path(self, name):
        return Path(ARGS.build).resolve() / name

    @contextlib.contextmanager
    def interactive(self, name, path, env=None, args=()):
        master, slave = pty.openpty()
        child = subprocess.Popen(
            [str(self.bin_path(name)), str(path), *args],
            stdin=slave, stdout=slave, stderr=subprocess.PIPE,
            env=env, start_new_session=True,
        )
        os.close(slave)
        transcript = bytearray()

        def wait_for(predicate, seconds=5):
            until = time.monotonic() + seconds
            while not predicate() and time.monotonic() < until:
                if select.select([master], [], [], 0.02)[0]:
                    try:
                        transcript.extend(os.read(master, 65536))
                    except OSError:
                        pass
            return predicate()

        try:
            yield child, master, transcript, wait_for
        finally:
            if child.poll() is None:
                child.send_signal(signal.SIGTERM)
                try:
                    child.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    child.kill()
                    child.wait(timeout=1)
            if child.stderr:
                child.stderr.close()
            os.close(master)

    def run_app(self, name, *args, env=None):
        return subprocess.run(
            [str(Path(ARGS.build).resolve() / name), *map(str, args)],
            input=b"", stdout=subprocess.PIPE, stderr=subprocess.PIPE,
            env=env, timeout=12, check=False,
        )

    def screen_predicate(self, directory, previous, wire, present, absent=(),
                         cols=80, rows=24):
        last_size, cells = -1, b""

        def visible():
            nonlocal last_size, cells
            if last_size != len(wire):
                raw = Path(directory) / "search-screen.raw"
                raw.write_bytes(previous + wire)
                rendered = subprocess.run(
                    [str(Path(ARGS.build).resolve().parent.parent / "vt_render"),
                     "--cols", str(cols), "--rows", str(rows), str(raw)],
                    stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                    timeout=5, check=False,
                )
                self.assertEqual(rendered.returncode, 0, rendered.stderr)
                cells, last_size = rendered.stdout, len(wire)
            return (all(value in cells for value in present)
                    and all(value not in cells for value in absent))

        return visible

    def test_generic_roundtrip_and_shared_views(self):
        with tempfile.TemporaryDirectory(prefix="timui-borland-sample-") as d:
            path = Path(d) / "file with spaces;$.txt"
            path.write_bytes(b"alpha\r\n")
            for mode in ([], ["--ascii"]):
                path.write_bytes(b"alpha\r\n")
                p = self.run_app("borland_editor", "--demo", path, *mode)
                self.assertEqual(p.returncode, 0, p.stderr.decode(errors="replace"))
                self.assertEqual(path.read_bytes(), b"QZalpha\r\n")
                for receipt in (b"open=1", b"edit=2", b"undo=1", b"redo=1",
                                b"save=2", b"reopen=1", b"close=2",
                                b"shared=1", b"tiny=1"):
                    self.assertIn(receipt, p.stdout)

    def test_invalid_file_and_save_refusal(self):
        with tempfile.TemporaryDirectory(prefix="timui-borland-refusal-") as d:
            path = Path(d) / "invalid.txt"
            path.write_bytes(b"a\x00b")
            p = self.run_app("borland_editor", "--demo", path)
            self.assertNotEqual(p.returncode, 0)
            self.assertEqual(path.read_bytes(), b"a\x00b")
            link = Path(d) / "link.txt"
            link.symlink_to(path)
            p = self.run_app("borland_editor", "--demo", link)
            self.assertNotEqual(p.returncode, 0)
            self.assertTrue(link.is_symlink())
            missing = Path(d) / "absent-parent" / "new.txt"
            p = self.run_app("borland_editor", "--demo", missing)
            self.assertNotEqual(p.returncode, 0)
            self.assertFalse(missing.exists())
            self.assertNotIn(b"save=2", p.stdout)
            self.assertIn(b"dirty=1", p.stderr)

    def test_cli_and_bounded_headless(self):
        for name in ("borland_editor", "turbo_c"):
            p = self.run_app(name, "--help")
            self.assertEqual(p.returncode, 0)
            self.assertIn(b"--demo", p.stdout)
            p = self.run_app(name, "--frames", "2")
            self.assertEqual(p.returncode, 0, p.stderr.decode(errors="replace"))
            p = self.run_app(name, "--frames", "0")
            self.assertNotEqual(p.returncode, 0)
        with tempfile.TemporaryDirectory(prefix="timui-borland-capture-") as d:
            path = Path(d) / "unchanged.c"
            path.write_bytes(b"/* untouched */\r\n")
            for name in ("borland_editor", "turbo_c"):
                p = self.run_app(name, "--frames", "2", path)
                self.assertEqual(p.returncode, 0)
                self.assertEqual(path.read_bytes(), b"/* untouched */\r\n")
                p = self.run_app(name, "--demo", path, "--frames", "2")
                self.assertNotEqual(p.returncode, 0)
                self.assertIn(b"Demo incomplete", p.stderr)
                self.assertNotIn(b"close=2", p.stdout)
                self.assertEqual(path.read_bytes(), b"/* untouched */\r\n")

    def test_interactive_open_barrier_tail_and_save(self):
        with tempfile.TemporaryDirectory(prefix="timui-borland-open-") as d:
            first, second = Path(d) / "first.txt", Path(d) / "second file;$.txt"
            first.write_bytes(b"alpha\r\n")
            second.write_bytes(b"second\r\n")
            master, slave = pty.openpty()
            p = subprocess.Popen(
                [str(Path(ARGS.build).resolve() / "borland_editor"),
                 "--frames", "500", str(first)],
                stdin=slave, stdout=slave, stderr=subprocess.PIPE,
                start_new_session=True,
            )
            os.close(slave)
            transcript = bytearray()

            def pump():
                if select.select([master], [], [], 0.02)[0]:
                    try:
                        transcript.extend(os.read(master, 65536))
                    except OSError:
                        pass

            try:
                until = time.monotonic() + 3
                while b"alpha" not in transcript and time.monotonic() < until:
                    pump()
                self.assertIn(b"alpha", transcript)
                # One write crosses BOTH application barriers. Each retained
                # tail must route into the newly accepted modal/document.
                os.write(master, b"\x1bOR" + os.fsencode(second) + b"\rE\x1bOQ")
                until = time.monotonic() + 3
                while second.read_bytes() != b"Esecond\r\n" and time.monotonic() < until:
                    pump()
                self.assertEqual(second.read_bytes(), b"Esecond\r\n", bytes(transcript[-4096:]))
                self.assertEqual(first.read_bytes(), b"alpha\r\n")
                os.write(master, b"\x1bx")  # Borland Alt-X application Quit.
                until = time.monotonic() + 3
                while p.poll() is None and time.monotonic() < until:
                    pump()
                self.assertEqual(p.poll(), 0)
            finally:
                if p.poll() is None:
                    p.send_signal(signal.SIGTERM)
                    try:
                        p.wait(timeout=3)
                    except subprocess.TimeoutExpired:
                        p.kill()
                        p.wait(timeout=1)
                if p.stderr:
                    p.stderr.close()
                os.close(master)

    def compiler_env(self, record, *mode):
        env = os.environ.copy()
        compiler = Path(ARGS.build).resolve() / "sample_fake_compiler"
        env["CC"] = f"'{compiler}' --record '{record}' {' '.join(mode)}"
        env["CFLAGS"] = "-DNAME='two words' -O0"
        return env

    def test_dirty_quit_confirms_all_documents_and_rejects_changed_state(self):
        with tempfile.TemporaryDirectory(prefix="timui-borland-quit-") as d:
            first, second = Path(d) / "first.txt", Path(d) / "second.txt"
            first.write_bytes(b"alpha\r\n")
            second.write_bytes(b"second\r\n")
            with self.interactive("borland_editor", first) as (p, fd, wire, wait):
                self.assertTrue(wait(lambda: b"alpha" in wire))
                os.write(fd, b"A\x1bOR" + os.fsencode(second) + b"\rE")
                self.assertTrue(wait(lambda: b"Esecond" in wire))
                os.write(fd, b"\x1bx")
                self.assertTrue(wait(lambda: b"Unsaved" in wire and b"changes" in wire))
                self.assertIsNone(p.poll())
                # A new edit invalidates the prior all-document confirmation.
                previous_screen = bytes(wire)
                wire.clear()
                os.write(fd, b"B\x1bx")
                self.assertTrue(wait(self.screen_predicate(
                    d, previous_screen, wire,
                    (b"EBsecond", b"Unsaved changes"))))
                self.assertIsNone(p.poll())
                os.write(fd, b"\x1bx")
                self.assertTrue(wait(lambda: p.poll() is not None))
                self.assertEqual(p.returncode, 0)
            self.assertEqual(first.read_bytes(), b"alpha\r\n")
            self.assertEqual(second.read_bytes(), b"second\r\n")

    def test_terminal_paste_accepts_once_and_malformed_paste_keeps_tail(self):
        with tempfile.TemporaryDirectory(prefix="timui-borland-paste-") as d:
            path = Path(d) / "source.txt"
            path.write_bytes(b"alpha\r\n")
            with self.interactive("borland_editor", path) as (p, fd, wire, wait):
                self.assertTrue(wait(lambda: b"alpha" in wire))
                os.write(fd, b"\x1b[200~B\x1b[201~\x1bOQ")
                self.assertTrue(wait(lambda: path.read_bytes() == b"Balpha\r\n"))
                # The malformed terminal must not poison or replay its tail.
                os.write(fd, b"\x1b[H\x1b[200~\xff\x1b[201~X\x1bOQ")
                self.assertTrue(wait(lambda: path.read_bytes() == b"XBalpha\r\n"))
                self.assertIsNone(p.poll())
                os.write(fd, b"\x1bx")
                self.assertTrue(wait(lambda: p.poll() is not None))
                self.assertEqual(p.returncode, 0)

    def test_byte_limit_refusal_keeps_document_and_allows_quit_tail(self):
        with tempfile.TemporaryDirectory(prefix="timui-borland-cap-") as d:
            path = Path(d) / "full.txt"
            original = b"A" * (1024 * 1024)
            path.write_bytes(original)
            with self.interactive("borland_editor", path) as (p, fd, wire, wait):
                self.assertTrue(wait(lambda: b"AAAA" in wire))
                os.write(fd, b"Z\x1bx")
                self.assertTrue(wait(lambda: p.poll() is not None))
                self.assertEqual(p.returncode, 0)
            self.assertEqual(path.read_bytes(), original)

    def test_find_dialog_selection_and_cancel_keep_routed_tail(self):
        with tempfile.TemporaryDirectory(prefix="timui-borland-find-") as d:
            path = Path(d) / "source.txt"
            path.write_bytes(b"alpha beta alpha\r\n")
            with self.interactive("borland_editor", path) as (p, fd, wire, wait):
                self.assertTrue(wait(lambda: b"alpha" in wire))
                # Both modal barriers retain and reroute the following input.
                os.write(fd, b"\x06beta\rX\x1bOQ")
                self.assertTrue(wait(lambda: path.read_bytes() == b"alpha X alpha\r\n"))
                previous_screen = bytes(wire)
                wire.clear()
                os.write(fd, b"\x06ignored")
                self.assertTrue(wait(lambda: b"Find" in wire))
                os.write(fd, b"\x1b")
                self.assertTrue(wait(self.screen_predicate(
                    d, previous_screen, wire,
                    (b"Cancelled Search", b"alpha X alpha"), (b"Find:",))))
                self.assertIsNone(p.poll())
                self.assertEqual(path.read_bytes(), b"alpha X alpha\r\n")
                os.write(fd, b"\x1bOQ\x1bx")
                self.assertTrue(wait(lambda: p.poll() is not None))
                self.assertEqual(p.returncode, 0)
            self.assertEqual(path.read_bytes(), b"alpha X alpha\r\n")

    def test_byte_limit_refusal_remains_visible_below_app_status(self):
        with tempfile.TemporaryDirectory(prefix="timui-borland-cap-status-") as d:
            path = Path(d) / "full.txt"
            original = b"A" * (1024 * 1024)
            path.write_bytes(original)
            with self.interactive("borland_editor", path) as (p, fd, wire, wait):
                self.assertTrue(wait(lambda: b"AAAA" in wire))
                wire.clear()
                os.write(fd, b"Z")
                self.assertTrue(wait(lambda: b"limit" in wire.lower(),
                                     seconds=8 if ARGS.sanitizer else 3), bytes(wire[-512:]))
                self.assertIsNone(p.poll())
                self.assertEqual(path.read_bytes(), original)
                os.write(fd, b"\x1bx")
                self.assertTrue(wait(lambda: p.poll() is not None))
                self.assertEqual(p.returncode, 0)

    def test_replace_all_dialog_is_one_undo_unit_and_cancel_preserves_source(self):
        with tempfile.TemporaryDirectory(prefix="timui-borland-replace-") as d:
            path = Path(d) / "source.txt"
            original = b"alpha beta alpha\r\n"
            path.write_bytes(original)
            with self.interactive("borland_editor", path) as (p, fd, wire, wait):
                self.assertTrue(wait(lambda: b"alpha" in wire))
                os.write(fd, b"\x12alpha\romega\r\x1bOQ")
                self.assertTrue(wait(lambda: path.read_bytes() == b"omega beta omega\r\n"))
                os.write(fd, b"\x1b[23~\x1bOQ")  # F11: one undo restores all matches.
                self.assertTrue(wait(lambda: path.read_bytes() == original))
                previous_screen = bytes(wire)
                wire.clear()
                os.write(fd, b"\x12alpha\rdiscarded")
                self.assertTrue(wait(self.screen_predicate(
                    d, previous_screen, wire,
                    (b"Replacement: Enter replaces all", b"discarded"))))
                os.write(fd, b"\x1b")
                self.assertTrue(wait(self.screen_predicate(
                    d, previous_screen, wire,
                    (b"Cancelled Search", b"alpha beta alpha"), (b"Replacement:",))))
                self.assertIsNone(p.poll())
                self.assertEqual(path.read_bytes(), original)
                os.write(fd, b"\x1bOQ\x1bx")
                self.assertTrue(wait(lambda: p.poll() is not None))
                self.assertEqual(p.returncode, 0)
            self.assertEqual(path.read_bytes(), original)

    def test_compiler_result_stales_after_edit_and_save(self):
        with tempfile.TemporaryDirectory(prefix="timui-turbo-stale-") as d:
            path, record = Path(d) / "source.c", Path(d) / "argv.txt"
            path.write_bytes(b"alpha\r\n")
            env = self.compiler_env(record, "--hang")
            with self.interactive("turbo_c", path, env) as (p, fd, wire, wait):
                self.assertTrue(wait(lambda: b"alpha" in wire))
                os.write(fd, b"\x1b[20~")  # F9 saves then compiles.
                self.assertTrue(wait(lambda: record.exists() and b"compiler" in wire))
                self.assertNotIn(b"stale", wire)
                wire.clear()
                os.write(fd, b"B\x1bOQ")
                self.assertTrue(wait(lambda: path.read_bytes() == b"Balpha\r\n"))
                self.assertTrue(wait(lambda: b"stale" in wire))
                os.write(fd, b"\x1b[21~\x1b[Acc\x1bx")  # Compile > Cancel, then Alt-X.
                self.assertTrue(wait(lambda: p.poll() is not None))
                self.assertEqual(p.returncode, 0)

    def test_shutdown_cancels_and_reaps_active_compiler(self):
        with tempfile.TemporaryDirectory(prefix="timui-turbo-shutdown-") as d:
            path, record = Path(d) / "source.c", Path(d) / "argv.txt"
            path.write_bytes(b"alpha\r\n")
            with self.interactive("turbo_c", path, self.compiler_env(record, "--hang")) as (p, fd, wire, wait):
                self.assertTrue(wait(lambda: b"alpha" in wire))
                os.write(fd, b"\x1b[20~")
                self.assertTrue(wait(lambda: record.exists() and b"compiler" in wire))
                compiler_pid = int(next(line[4:] for line in record.read_text().splitlines()
                                        if line.startswith("PID:")))
                os.kill(compiler_pid, 0)
                p.send_signal(signal.SIGTERM)
                self.assertTrue(wait(lambda: p.poll() is not None, 2))
                self.assertEqual(p.returncode, 0)
                with self.assertRaises(ProcessLookupError):
                    os.kill(compiler_pid, 0)
            self.assertEqual(path.read_bytes(), b"alpha\r\n")
            # HUP follows the same normal-flow restoration/reap policy.
            record.unlink()
            with self.interactive("turbo_c", path, self.compiler_env(record, "--hang")) as (p, fd, wire, wait):
                self.assertTrue(wait(lambda: b"alpha" in wire))
                os.write(fd, b"\x1b[20~")
                self.assertTrue(wait(lambda: record.exists() and b"compiler" in wire))
                compiler_pid = int(next(line[4:] for line in record.read_text().splitlines()
                                        if line.startswith("PID:")))
                p.send_signal(signal.SIGHUP)
                self.assertTrue(wait(lambda: p.poll() is not None, 2))
                self.assertEqual(p.returncode, 0)
                with self.assertRaises(ProcessLookupError):
                    os.kill(compiler_pid, 0)

    def test_turbo_compile_argv_and_safe_output(self):
        with tempfile.TemporaryDirectory(prefix="timui-turbo-sample-") as d:
            path = Path(d) / "source file;$(touch marker).c"
            record = Path(d) / "argv.txt"
            path.write_bytes(b"alpha\r\n")
            p = self.run_app("turbo_c", "--demo", path,
                             env=self.compiler_env(record))
            self.assertEqual(p.returncode, 0, p.stderr.decode(errors="replace"))
            argv = record.read_text().splitlines()
            self.assertIn("-DNAME=two words", argv)
            self.assertIn(str(path), argv)
            self.assertIn("-o", argv)
            self.assertIn("STDIN:EOF", argv)
            self.assertEqual(path.read_bytes(), b"QZalpha\r\n")
            self.assertIn(b"compile=0", p.stdout)
            self.assertNotIn(b"\x1b]52;c;compiler", p.stdout)
            self.assertIn(b"compiler", p.stdout)
            self.assertFalse((Path(d) / "marker").exists())
            path.write_bytes(b"alpha\r\n")
            p = self.run_app("turbo_c", "--demo", path,
                             "--compile-timeout-ms", "80",
                             env=self.compiler_env(record, "--hang"))
            self.assertNotEqual(p.returncode, 0)
            self.assertIn(b"compile=timeout", p.stdout)

    def test_turbo_failure_and_cancel(self):
        with tempfile.TemporaryDirectory(prefix="timui-turbo-errors-") as d:
            path = Path(d) / "source.c"
            path.write_bytes(b"alpha\r\n")
            record = Path(d) / "argv.txt"
            p = self.run_app("turbo_c", "--demo", path,
                             env=self.compiler_env(record, "--fail"))
            self.assertNotEqual(p.returncode, 0)
            self.assertIn(b"compile=7", p.stdout)
            path.write_bytes(b"alpha\r\n")
            p = self.run_app("turbo_c", "--demo", path, "--cancel-compile",
                             env=self.compiler_env(record, "--hang"))
            self.assertEqual(p.returncode, 0, p.stderr.decode(errors="replace"))
            self.assertIn(b"compile=cancelled", p.stdout)
            env = self.compiler_env(record)
            env["CC"] = "cc; touch marker"
            p = self.run_app("turbo_c", "--demo", path, env=env)
            self.assertNotEqual(p.returncode, 0)
            self.assertFalse((Path(d) / "marker").exists())
            path.write_bytes(b"alpha\r\n")
            env["CC"] = str(Path(d) / "missing compiler")
            p = self.run_app("turbo_c", "--demo", path, env=env)
            self.assertNotEqual(p.returncode, 0)
            self.assertIn(b"Compile refused", p.stderr)
            self.assertNotIn(b"compile=0", p.stdout)
            self.assertEqual(path.read_bytes(), b"QZalpha\r\n")

    def test_turbo_output_cap_is_visible_and_job_finishes(self):
        with tempfile.TemporaryDirectory(prefix="timui-turbo-cap-") as d:
            path, record = Path(d) / "source.c", Path(d) / "argv.txt"
            path.write_bytes(b"alpha\r\n")
            p = self.run_app("turbo_c", "--demo", path,
                             env=self.compiler_env(record, "--flood"))
            self.assertEqual(p.returncode, 0, p.stderr.decode(errors="replace"))
            self.assertIn(b"compile=0", p.stdout)
            self.assertIn(b"truncated=1", p.stdout)
            self.assertLess(len(p.stdout), 128 * 1024)
            self.assertEqual(path.read_bytes(), b"QZalpha\r\n")

    def test_turbo_real_cc_compiles_original_saved_filename(self):
        with tempfile.TemporaryDirectory(prefix="timui-turbo-real-cc-") as d:
            path = Path(d) / "source with spaces;$.c"
            source = b"int main(void) { return 0; }\n"
            path.write_bytes(source)
            env = os.environ.copy()
            env["CC"] = os.environ.get("CC", "cc")
            env["CFLAGS"] = "-std=c11 -Wall -Wextra"
            with self.interactive("turbo_c", path, env) as (p, fd, wire, wait):
                self.assertTrue(wait(lambda: b"main" in wire))
                os.write(fd, b"\x1b[20~")
                self.assertTrue(wait(lambda: b"finished" in wire and b"exit 0" in wire, 8))
                self.assertTrue(Path(str(path) + ".out").is_file())
                self.assertEqual(path.read_bytes(), source)
                os.write(fd, b"\x1bx")
                self.assertTrue(wait(lambda: p.poll() is not None))
                self.assertEqual(p.returncode, 0)

    def test_read_only_files_keep_open_dialog_editable_and_quit_reachable(self):
        with tempfile.TemporaryDirectory(prefix="timui-borland-readonly-") as d:
            first, second, record = Path(d) / "first.c", Path(d) / "second.c", Path(d) / "argv.txt"
            first.write_bytes(b"alpha\r\n")
            second.write_bytes(b"second\r\n")
            for name in ("borland_editor", "turbo_c"):
                with self.interactive(name, first, self.compiler_env(record), args=("--read-only",)) as (p, fd, wire, wait):
                    self.assertTrue(wait(lambda: b"alpha" in wire))
                    self.assertTrue(wait(lambda: b"Read-only" in wire))
                    os.write(fd, b"E\x1bOQ\x1b[20~\x1bOR" + os.fsencode(second) + b"\rZ\x1bOQ")
                    self.assertTrue(wait(lambda: b"second" in wire))
                    self.assertEqual(first.read_bytes(), b"alpha\r\n")
                    self.assertEqual(second.read_bytes(), b"second\r\n")
                    self.assertFalse(record.exists())
                    os.write(fd, b"\x1bx")
                    self.assertTrue(wait(lambda: p.poll() is not None))
                    self.assertEqual(p.returncode, 0)

    def test_read_only_refuses_edit_save_compile_without_stalling_quit(self):
        with tempfile.TemporaryDirectory(prefix="timui-borland-readonly-tail-") as d:
            path, record = Path(d) / "source.c", Path(d) / "argv.txt"
            original = b"alpha\r\n"
            path.write_bytes(original)
            for name in ("borland_editor", "turbo_c"):
                with self.interactive(name, path, self.compiler_env(record), args=("--read-only",)) as (p, fd, wire, wait):
                    self.assertTrue(wait(lambda: b"Read-only" in wire))
                    os.write(fd, b"E\x1bOQ\x1b[20~\x1bx")
                    self.assertTrue(wait(lambda: p.poll() is not None), bytes(wire[-1024:]))
                    self.assertEqual(p.returncode, 0)
                    self.assertEqual(path.read_bytes(), original)
    def test_ask_ed_dialog_and_dock(self):
        with tempfile.TemporaryDirectory(prefix="timui-ed-") as d:
            path = Path(d) / "test.c"
            path.write_bytes(b"int main(void) { return 0; }\n")
            fake_ed = Path(d) / "fake_opencode"
            fake_ed.write_text("#!/bin/sh\necho 'Ed response: looks good!'\n")
            fake_ed.chmod(0o755)
            env = os.environ.copy()
            env["TIMUI_ED_BIN"] = str(fake_ed)
            for name in ("borland_editor", "turbo_c"):
                with self.interactive(name, path, env) as (p, fd, wire, wait):
                    fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack("HHHH", 30, 100, 0, 0))
                    self.assertTrue(wait(lambda: b"main" in wire))
                    # Open System Menu (Alt-Space) -> About... and verify License & no "Borland"
                    os.write(fd, b"\x1b ")
                    self.assertTrue(wait(lambda: b"bout" in wire))
                    wire.clear()
                    os.write(fd, b"a")
                    self.assertTrue(wait(lambda: b"zw3rk" in wire and b"Apache License 2.0" in wire and b"  OK  " in wire))
                    self.assertNotIn(b"Borland", bytes(wire))
                    wire.clear()
                    os.write(fd, b"\x1b")
                    self.assertTrue(wait(lambda: b"test.c" in wire))
                    # Open System Menu (Alt-Space) -> Configure Ed... and verify 3-field form
                    wire.clear()
                    os.write(fd, b"\x1b ")
                    self.assertTrue(wait(lambda: b"onfigure Ed" in wire))
                    wire.clear()
                    os.write(fd, b"c")
                    self.assertTrue(wait(lambda: b"ndpoint:" in wire and b"PI Key :" in wire and b"odel ID:" in wire))
                    # Switch to Model ID field (Tab twice), clear with Ctrl-U, test bracketed paste (Cmd-V) and Left/Right
                    wire.clear()
                    os.write(fd, b"\t\t\x15\x1b[200~opencode/deepseek-v4.1-flash-free\x1b[201~")
                    self.assertTrue(wait(lambda: b"deepseek-v4.1-flash-free" in wire))
                    os.write(fd, b"\x1b[D\x1b[D\x1b[C\x1b[C")
                    wire.clear()
                    os.write(fd, b"\r")
                    self.assertTrue(wait(lambda: b"test.c" in wire))
                    # Open Ask Ed inline dock input
                    os.write(fd, b"\x1ba")
                    self.assertTrue(wait(lambda: b"Ask Ed" in wire))
                    # Type a multi-word question using bracketed paste (Cmd-V) and cursor movement that auto-grows input box
                    os.write(fd, b"\x1b[200~how does memory management and formatting work across multiple lines\x1b[201~")
                    self.assertTrue(wait(lambda: b"memory" in wire))
                    os.write(fd, b"\x1b[D\x1b[D\x1b[C\x1b[C\r")
                    self.assertTrue(wait(lambda: b"looks" in wire and b"good" in wire))
                    self.assertTrue(wait(lambda: b"memory" in wire and b"\xe2\x95\xad" in wire))
                    self.assertTrue(wait(lambda: b"\xf0\x9f\xa4\x96" in wire and b"\xf0\x9f\x91\xa4" in wire))
                    # Test opening/closing the Drop-Down IRC Console (F12, \x1b[24~)
                    wire.clear()
                    os.write(fd, b"\x1b[24~")
                    self.assertTrue(wait(lambda: b"#c11" in wire or b"IRC" in wire))
                    wire.clear()
                    os.write(fd, b"\x1b[24~")
                    self.assertTrue(wait(lambda: b"test.c" in wire))
                    if name == "turbo_c":
                        os.write(fd, b"\xe2\x89\x88")  # macOS Option-X (≈)
                    else:
                        os.write(fd, b"\x1bx")
                    self.assertTrue(wait(lambda: p.poll() is not None))
                    self.assertEqual(p.returncode, 0)

    def test_macos_option_hotkeys(self):
        with tempfile.TemporaryDirectory(prefix="timui-opt-") as d:
            path = Path(d) / "test.c"
            path.write_bytes(b"int main(void) { return 0; }\n")
            with self.interactive("turbo_c", path) as (p, fd, wire, wait):
                fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack("HHHH", 30, 100, 0, 0))
                self.assertTrue(wait(lambda: b"main" in wire))
                # macOS Option-F (ƒ): opens File menu dropdown
                os.write(fd, "\u0192".encode("utf-8"))
                self.assertTrue(wait(lambda: b"Save" in wire and b"F3" in wire))
                # macOS Option-W (∑): switches from File dropdown to Window dropdown
                os.write(fd, "\u2211".encode("utf-8"))
                self.assertTrue(wait(lambda: b"Shift-F5" in wire))
                # macOS Option-F (ƒ): switches back to File dropdown
                os.write(fd, "\u0192".encode("utf-8"))
                self.assertTrue(wait(lambda: b"Save" in wire and b"F3" in wire))
                # macOS Option-X (≈): quits cleanly
                os.write(fd, "\u2248".encode("utf-8"))
                self.assertTrue(wait(lambda: p.poll() is not None))
                self.assertEqual(p.returncode, 0)

    def test_lsp_ast_and_debugger_features(self):
        with tempfile.TemporaryDirectory(prefix="timui-intel-") as d:
            path = Path(d) / "intel.c"
            path.write_bytes(
                b"#include <stdio.h>\n"
                b"int compute_sum(int a, int b) {\n"
                b"  return a + b;\n"
                b"}\n"
                b"int main(void) {\n"
                b"  int r = compute_sum(2, 3);\n"
                b"  printf(\"%d\\n\", r);\n"
                b"  return 0;\n"
                b"}\n"
            )
            fake_bin_dir = Path(d) / "bin"
            fake_bin_dir.mkdir()
            fake_clangd = fake_bin_dir / "clangd"
            fake_clangd.write_text(
                "#!/usr/bin/env python3\n"
                "import sys, json\n"
                "while True:\n"
                "    cl = 0\n"
                "    while True:\n"
                "        h = sys.stdin.buffer.readline().decode('ascii', errors='replace').strip()\n"
                "        if not h:\n"
                "            break\n"
                "        if h.lower().startswith('content-length:'):\n"
                "            cl = int(h.split(':', 1)[1].strip())\n"
                "    if cl <= 0:\n"
                "        break\n"
                "    msg = json.loads(sys.stdin.buffer.read(cl).decode('utf-8', errors='replace'))\n"
                "    method = msg.get('method', '')\n"
                "    if method == 'initialize':\n"
                "        resp = {'jsonrpc': '2.0', 'id': msg['id'], 'result': {'capabilities': {}}}\n"
                "    elif method == 'textDocument/hover':\n"
                "        resp = {'jsonrpc': '2.0', 'id': msg['id'], 'result': {'contents': {'value': 'clangd-hover: extern int external_api(int)'}}}\n"
                "    elif method == 'textDocument/definition':\n"
                "        resp = {'jsonrpc': '2.0', 'id': msg['id'], 'result': [{'uri': 'file:///usr/include/ext.h', 'range': {'start': {'line': 41, 'character': 0}}}]}\n"
                "    elif method == 'textDocument/didOpen':\n"
                "        uri = msg['params']['textDocument']['uri']\n"
                "        diags = [\n"
                "            {'range': {'start': {'line': 0, 'character': 0}, 'end': {'line': 0, 'character': 0}}, 'severity': 2, 'source': 'clang',\n"
                "             'message': 'ISO C requires a translation unit to contain at least one declaration [clang: -Wempty-translation-unit]'},\n"
                "            {'range': {'start': {'line': 1, 'character': 0}, 'end': {'line': 1, 'character': 4}}, 'severity': 2, 'source': 'clang',\n"
                "             'message': \"unused variable 'r' [-Wunused-variable]\"}]\n"
                "        note = {'jsonrpc': '2.0', 'method': 'textDocument/publishDiagnostics', 'params': {'uri': uri, 'diagnostics': diags}}\n"
                "        body = json.dumps(note).encode('utf-8')\n"
                "        sys.stdout.buffer.write(f'Content-Length: {len(body)}\\r\\n\\r\\n'.encode('ascii') + body)\n"
                "        sys.stdout.buffer.flush()\n"
                "        continue\n"
                "    else:\n"
                "        continue\n"
                "    body = json.dumps(resp).encode('utf-8')\n"
                "    sys.stdout.buffer.write(f'Content-Length: {len(body)}\\r\\n\\r\\n'.encode('ascii') + body)\n"
                "    sys.stdout.buffer.flush()\n"
            )
            fake_clangd.chmod(0o755)
            fake_lldb = fake_bin_dir / "lldb"
            fake_lldb.write_text(
                "#!/bin/sh\n"
                "echo '* thread #1, stop reason = step in'\n"
                "echo '    frame #0: 0x0000000100003f50 intel`compute_sum(a=2, b=3) at intel.c:3:10'\n"
                "echo '(int) a = 2'\n"
                "echo '(int) b = 3'\n"
            )
            fake_lldb.chmod(0o755)
            fake_cc = fake_bin_dir / "cc"
            fake_cc.write_text("#!/bin/sh\nexit 0\n")
            fake_cc.chmod(0o755)
            env = os.environ.copy()
            env["PATH"] = f"{fake_bin_dir}{os.pathsep}{env.get('PATH', '')}"
            with self.interactive("turbo_c", path, env) as (p, fd, wire, wait):
                fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack("HHHH", 30, 100, 0, 0))
                self.assertTrue(wait(lambda: b"compute_sum" in wire))
                # 1. Open Symbol Outline (Alt-Shift-O), verify symbols, and press Enter to jump to compute_sum
                wire.clear()
                os.write(fd, b"\x1b[111;4u")
                self.assertTrue(wait(lambda: b"Symbol Outline" in wire and b"compute_sum" in wire and b"main" in wire))
                wire.clear()
                os.write(fd, b"\r")
                self.assertTrue(wait(lambda: b"to compute_sum (line 2)" in wire))
                # 2. Toggle breakpoint on current line (line 2) via Ctrl-F8 (\x1b[19;5~)
                wire.clear()
                os.write(fd, b"\x1b[19;5~")
                self.assertTrue(wait(lambda: b"\xe2\x97\x8f" in wire and b"Breakpoint" in wire))
                # 3. Cursor is directly on "compute_sum" on line 2; press Alt-I (Hover Info)
                wire.clear()
                os.write(fd, b"\x1bi")
                self.assertTrue(wait(lambda: b"[fn] int compute_sum(int a," in wire))
                # 4. Press Alt-G (Go to Definition) on local symbol "compute_sum"
                wire.clear()
                os.write(fd, b"\x1bg")
                self.assertTrue(wait(lambda: b"Defined at intel.c:2" in wire))
                # 5. Press F7 (\x1b[18~) Trace Into debugger (DAP / LLDB) and verify active line & locals in Messages
                wire.clear()
                os.write(fd, b"\x1b[18~")
                self.assertTrue(wait(lambda: b"step complete" in wire and b"(int)" in wire, 10))
                # 6. Move to end of line 3, type "pri", then trigger Ctrl-Space (\x1b[32;5u)
                wire.clear()
                os.write(fd, b"\x1b[B\x1b[F\r  pri")
                self.assertTrue(wait(lambda: b"pri" in wire))
                wire.clear()
                os.write(fd, b"\x1b[32;5u")
                self.assertTrue(wait(lambda: b"Complete" in wire and b"printf" in wire))
                # Accept completion with Enter (\r), then test async clangd Hover & Go to Definition on unknown symbol
                wire.clear()
                os.write(fd, b"\r\r  external_api")
                self.assertTrue(wait(lambda: b"external_api" in wire))
                # 7. Press Alt-I on "external_api" -> queries clangd LSP hover asynchronously
                wire.clear()
                os.write(fd, b"\x1bi")
                self.assertTrue(wait(lambda: b"clangd-hover:" in wire and b"external_api(int)" in wire, 10))
                # 8. Press Alt-G on "external_api" -> queries clangd LSP definition asynchronously
                wire.clear()
                os.write(fd, b"\x1bg")
                self.assertTrue(wait(lambda: b"/usr/include/ext.h:42" in wire, 10))
                # 9. Auto-diagnostic panel: the fake clangd publishes one genuine
                # warning on editor line 2 plus the spurious content-independent
                # clangd -Wempty-translation-unit warning on line 1. The typed
                # space clears the transient definition status (an accepted edit
                # drops it), letting the cursor-line diagnostic claim the status
                # row; the reconstructed screen defeats diff elision.
                os.write(fd, b" ")
                previous_screen = bytes(wire)
                wire.clear()
                os.write(fd, b"\x1b[A" * 40 + b"\x1b[B")  # Editor line 2.
                self.assertTrue(wait(self.screen_predicate(
                    d, previous_screen, wire,
                    (b"L2: warning: unused variable 'r'",),
                    cols=100, rows=30), 20))
                previous_screen = bytes(wire)
                wire.clear()
                os.write(fd, b"\x1b[A")  # Editor line 1: the spurious warning's line.
                # The status row shows command help only when no diagnostic
                # claims the cursor line; either outcome proves the post-move
                # frame arrived.
                seen_help = self.screen_predicate(d, previous_screen, wire,
                                                  (b"Quit",), cols=100, rows=30)
                seen_spurious = self.screen_predicate(
                    d, previous_screen, wire, (b"ISO C requires",),
                    cols=100, rows=30)
                self.assertTrue(wait(lambda: seen_help() or seen_spurious(), 8),
                                bytes(wire[-1024:]))
                self.assertFalse(seen_spurious(), bytes(wire[-1024:]))
                self.assertNotIn(b"empty-translation-unit", bytes(wire))
                # Save with F2 (\x1bOQ), and quit with Alt-X (\x1bx)
                wire.clear()
                os.write(fd, b"\x1bOQ\x1bx")
                self.assertTrue(wait(lambda: p.poll() is not None))
                self.assertEqual(p.returncode, 0)
            self.assertIn(b"  printf\n", path.read_bytes())

    def test_public_facade_only(self):
        private_member = re.compile(r"->\s*(?:transport|frame|cells)\b")
        self.assertRegex("ui->frame", private_member)
        self.assertRegex("ui-> frame", private_member)
        self.assertNotRegex("app->frame_paint_ok", private_member)
        for name in ("editor_profile.c", "turbo_c.c", "borland_sample.h",
                     "borland_sample_dock.h", "borland_sample_help.h",
                     "borland_sample_effects.h", "borland_sample_search.h",
                     "borland_sample_demo.h", "borland_sample_intelligence.h",
                     "borland_sample_languages.h"):
            source = self.app_source(name).read_text()
            for forbidden in ("TimuiBorlandTextEdit", "timui_borland_workbench_pack(",
                              "timui_borland_editor_reduce(", "system(", "popen(",
                              "../src/"):
                self.assertNotIn(forbidden, source)
            self.assertNotRegex(source, private_member)

    def app_source(self, name):
        """Find an application source across the export layouts.

        The application sources, including the turbo-owned editor profile
        entry point (editor_profile.c), live at this repository's root; the
        TIMUI_SRC fallback covers export layouts that kept sources elsewhere.
        """
        bases = [Path(ARGS.root)]
        if ARGS.timui_src:
            bases.append(Path(ARGS.timui_src))
        for base in bases:
            for candidate in (base / "examples" / name, base / name):
                if candidate.is_file():
                    return candidate
        raise AssertionError(f"application source {name} not found under "
                             f"{ARGS.root} or TIMUI_SRC")

    def test_pluggable_languages_scheme_and_prolog(self):
        with tempfile.TemporaryDirectory(prefix="timui-pluggable-") as d:
            # 1. Opening a Chez Scheme file (test.ss)
            scheme_path = Path(d) / "test.ss"
            scheme_path.write_bytes(b"(define (fib-step n)\n  (call/cc (lambda (k) n)))\n")
            with self.interactive("borland_editor", scheme_path) as (p, fd, wire, wait):
                fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack("HHHH", 30, 100, 0, 0))
                self.assertTrue(wait(lambda: b"fib-step" in wire))
                # Verify Alt-Shift-O (\x1b[111;4u) Symbol Outline lists fib-step and pressing \r jumps to fib-step (line 1)
                wire.clear()
                os.write(fd, b"\x1b[111;4u")
                self.assertTrue(wait(lambda: b"Symbol Outline" in wire and b"fib-step" in wire))
                wire.clear()
                os.write(fd, b"\r")
                self.assertTrue(wait(lambda: b"to fib-step" in wire and b"1)" in wire))
                # Verify Alt-I (\x1bi) Hover on fib-step shows [fn] (define (fib-step n)
                wire.clear()
                os.write(fd, b"\x1bi")
                self.assertTrue(wait(lambda: b"[fn] (define (fib-step n)" in wire))
                # Move to call/cc (line 2, col 4) and press Alt-I (\x1bi) to verify Chez Scheme builtin doc (call/cc proc)
                wire.clear()
                os.write(fd, b"\x1b[B\x1b[H\x1b[C\x1b[C\x1b[C\x1b[C\x1bi")
                self.assertTrue(wait(lambda: b"(call/cc proc)" in wire))
                # Verify completion popup and acceptance in borland_editor
                wire.clear()
                os.write(fd, b"\x1b[F\r  cal")
                self.assertTrue(wait(lambda: b"cal" in wire))
                wire.clear()
                os.write(fd, b"\x1b[32;5u")
                self.assertTrue(wait(lambda: b"Complete" in wire and b"call/cc" in wire))
                wire.clear()
                os.write(fd, b"\r")
                self.assertTrue(wait(lambda: b"call/cc" in wire))
                # Save with F2 (\x1bOQ) and quit with Alt-X (\x1bx)
                wire.clear()
                os.write(fd, b"\x1bOQ\x1bx")
                self.assertTrue(wait(lambda: p.poll() is not None))
                self.assertEqual(p.returncode, 0)

            # 2. Opening a Prolog file (rules.pl)
            prolog_path = Path(d) / "rules.pl"
            prolog_path.write_bytes(b"ancestor(X, Y) :- parent(X, Y).\n")
            with self.interactive("borland_editor", prolog_path) as (p, fd, wire, wait):
                fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack("HHHH", 30, 100, 0, 0))
                self.assertTrue(wait(lambda: b"ancestor" in wire))
                # Verify Alt-Shift-O (\x1b[111;4u) Symbol Outline lists ancestor and pressing \r jumps to ancestor (line 1)
                wire.clear()
                os.write(fd, b"\x1b[111;4u")
                self.assertTrue(wait(lambda: b"Symbol Outline" in wire and b"ancestor" in wire))
                wire.clear()
                os.write(fd, b"\r")
                self.assertTrue(wait(lambda: b"to ancestor" in wire and b"1)" in wire))
                # Verify Alt-I (\x1bi) Hover on ancestor shows [fn] ancestor(X, Y) :- parent(X, Y).
                wire.clear()
                os.write(fd, b"\x1bi")
                self.assertTrue(wait(lambda: b"[fn] ancestor(X, Y) :- parent(" in wire and b"Y)." in wire))
                # Quit
                os.write(fd, b"\x1bx")
                self.assertTrue(wait(lambda: p.poll() is not None))
                self.assertEqual(p.returncode, 0)

            # 3. Verify that in turbo_c, opening a .hs file does NOT use Haskell syntax highlighting
            haskell_path = Path(d) / "test.hs"
            haskell_path.write_bytes(b"module Main where\n\nfib :: Int -> Int\nfib 0 = 0\n")
            with self.interactive("turbo_c", haskell_path) as (p, fd, wire, wait):
                fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack("HHHH", 30, 100, 0, 0))
                self.assertTrue(wait(lambda: b"test.hs" in wire))
                # Open About Turbo C dialog (Alt-Space, then 'a')
                wire.clear()
                os.write(fd, b"\x1b a")
                self.assertTrue(wait(lambda: b"About Turbo C" in wire))
                self.assertNotIn(b"Haskell", bytes(wire))
                wire.clear()
                os.write(fd, b"\x1b")
                self.assertTrue(wait(lambda: b"test.hs" in wire))
                # Symbol Outline on .hs file in turbo_c finds no top-level symbols (treated as C11)
                wire.clear()
                os.write(fd, b"\x1b[111;4u")
                self.assertTrue(wait(lambda: b"Symbol Outline" in wire and b"top-level" in wire and b"found" in wire))
                wire.clear()
                os.write(fd, b"\x1b")
                self.assertTrue(wait(lambda: b"test.hs" in wire))
                wire.clear()
                os.write(fd, b"\x1bx")
                self.assertTrue(wait(lambda: p.poll() is not None))
                self.assertEqual(p.returncode, 0)

            # 4. --lang CLI Override on a .txt File + language-specific compiler toolchain (SCHEME)
            notes_file = Path(d) / "notes.txt"
            notes_file.write_text("(define (cube x) (* x x x))\n(cube 3)\n")
            fake_scheme = Path(d) / "fake_scheme"
            fake_scheme.write_text("#!/bin/sh\necho 'SCHEME_BUILD_OK:' \"$@\"\nexit 0\n")
            fake_scheme.chmod(0o755)
            env = os.environ.copy()
            env["SCHEME"] = str(fake_scheme)
            with self.interactive("turbo_c", notes_file, env=env, args=("--lang", "scheme")) as (p, fd, wire, wait):
                fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack("HHHH", 30, 100, 0, 0))
                self.assertTrue(wait(lambda: b"cube" in wire and b"define" in wire))
                # Pressing Alt-Shift-O (\x1b[111;4u) opens the Symbol Outline containing cube even on a .txt file
                wire.clear()
                os.write(fd, b"\x1b[111;4u")
                self.assertTrue(wait(lambda: b"Symbol Outline" in wire and b"cube" in wire))
                wire.clear()
                os.write(fd, b"\x1b")
                self.assertTrue(wait(lambda: b"notes.txt" in wire))
                # Pressing F9 (\x1b[20~) invokes the Scheme profile's compiler ($SCHEME)
                wire.clear()
                os.write(fd, b"\x1b[20~")
                self.assertTrue(wait(lambda: b"SCHEME_BUILD_OK:" in wire))
                wire.clear()
                os.write(fd, b"\x1bx")
                self.assertTrue(wait(lambda: p.poll() is not None))
                self.assertEqual(p.returncode, 0)

            # 5. Invalid --lang CLI Rejection
            res = self.run_app("turbo_c", "--lang", "cobol")
            self.assertEqual(res.returncode, 1)
            self.assertIn(b"Invalid arguments", res.stderr)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--build", required=True)
    parser.add_argument("--root", default=".")
    parser.add_argument("--timui-src", default=os.environ.get("TIMUI_SRC"),
                        help="Optional fallback base for application sources "
                             "(the pinned timui.h dependency)")
    parser.add_argument("--sanitizer", action="store_true",
                        help="Allow the approved 8-second sanitized 1MiB status wait")
    ARGS, remaining = parser.parse_known_args()
    unittest.main(argv=[__file__, *remaining])
