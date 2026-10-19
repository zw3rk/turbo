#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Regression: live sample output kept its old geometry after terminal resize.

Issue: docs/handoff/2026-10-02-borland-editor-0.4-implementation.md.
Change only the actual PTY size. Never call timui_ui_resize or signal the child.
"""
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


class TerminalResize(unittest.TestCase):
    @staticmethod
    def resize(fd, columns, rows):
        fcntl.ioctl(fd, termios.TIOCSWINSZ,
                    struct.pack("HHHH", rows, columns, columns * 8, rows * 16))

    @contextlib.contextmanager
    def app(self, name, path):
        master, slave = pty.openpty()
        self.resize(slave, 299, 81)
        env = os.environ.copy()
        env.update(TERM="xterm-256color", TERM_PROGRAM="Apple_Terminal")
        child = subprocess.Popen(
            [str(Path(ARGS.build).resolve() / name), str(path)],
            stdin=slave, stdout=slave, stderr=subprocess.PIPE,
            env=env, start_new_session=True,
        )
        os.close(slave)
        wire = bytearray()
        try:
            yield child, master, wire
        finally:
            if child.poll() is None:
                child.send_signal(signal.SIGTERM)
                deadline = time.monotonic() + 3
                while child.poll() is None and time.monotonic() < deadline:
                    self.pump(master, wire)
                if child.poll() is None:
                    child.kill()
                    child.wait(timeout=1)
            child.stderr.close()
            os.close(master)

    @staticmethod
    def pump(fd, wire, seconds=0.02):
        if select.select([fd], [], [], seconds)[0]:
            # Drain ready PTY chunks before invoking the screen renderer.
            deadline = time.monotonic() + 0.02
            while True:
                try:
                    chunk = os.read(fd, 65536)
                except OSError:
                    break
                if not chunk:
                    break
                wire.extend(chunk)
                if time.monotonic() >= deadline or not select.select([fd], [], [], 0)[0]:
                    break

    def wait(self, fd, wire, predicate, seconds=3):
        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            if predicate():
                return True
            self.pump(fd, wire)
        return predicate()

    def settle(self, fd, wire):
        # Idle frames still emit cursor updates. Drain for a bounded interval
        # after the complete semantic paint, without requiring byte silence.
        deadline = time.monotonic() + 0.2
        while time.monotonic() < deadline:
            self.pump(fd, wire)

    def screen(self, wire, columns, rows):
        rendered = subprocess.run(
            [str(Path(ARGS.renderer).resolve()), "--cols", str(columns),
             "--rows", str(rows)], input=bytes(wire), stdout=subprocess.PIPE,
            stderr=subprocess.PIPE, timeout=5, check=False,
        )
        self.assertEqual(rendered.returncode, 0, rendered.stderr)
        lines = rendered.stdout.decode("utf-8").splitlines()
        self.assertEqual(len(lines), rows)
        return lines

    def status_visible(self, wire, columns, rows, dirty):
        if f"\x1b[{rows};".encode() not in wire:
            return False
        lines = self.screen(wire, columns, rows)
        footer = lines[-1]
        text = "\n".join(lines)
        return (("F1 Help" in footer or "INS" in footer)
                and (("Modified" if dirty else "Saved") in footer or
                     ("Modified" if dirty else "Saved") in text)
                and "refused" not in text.lower())

    def assert_geometry(self, child, fd, wire, columns, rows, dirty):
        self.assertTrue(self.wait(
            fd, wire, lambda: self.status_visible(wire, columns, rows, dirty)),
            f"footer did not move to {columns}x{rows}: {bytes(wire[-2048:])!r}")
        self.assertIsNone(child.poll())
        # Inspect a paint requested only after the new footer was observed.
        # A frame already in flight when TIOCSWINSZ ran may use the old size.
        self.settle(fd, wire)
        boundary = len(wire)
        os.write(fd, b"\x1bOP")
        title = "Help: Esc/F1 closes"
        self.assertTrue(self.wait(fd, wire, lambda:
            title in "\n".join(self.screen(wire, columns, rows))))
        positions = re.findall(rb"\x1b\[(\d+);(\d+)H", bytes(wire[boundary:]))
        self.assertTrue(positions, "no cursor-position paint was emitted")
        self.assertTrue(all(1 <= int(y) <= rows and 1 <= int(x) <= columns
                            for y, x in positions),
                        f"paint exceeded {columns}x{rows}: {positions[-20:]!r}")
        os.write(fd, b"\x1b[27u")
        self.assertTrue(self.wait(fd, wire, lambda:
            title not in "\n".join(self.screen(wire, columns, rows))))

    def test_shrink_and_grow_keep_document_menu_save_and_quit(self):
        for name in ("borland_editor", "turbo_c"):
            with self.subTest(sample=name), tempfile.TemporaryDirectory(
                    prefix="timui-terminal-resize-") as directory:
                path = Path(directory) / "source.c"
                original = b"alpha\r\n"
                path.write_bytes(original)
                with self.app(name, path) as (child, fd, wire):
                    self.assert_geometry(child, fd, wire, 299, 81, False)
                    os.write(fd, b"Z")
                    self.assertTrue(self.wait(fd, wire, lambda:
                        self.status_visible(wire, 299, 81, True)
                        and "Zalpha" in "\n".join(self.screen(wire, 299, 81))))
                    self.assertEqual(path.read_bytes(), original)
                    for columns, rows in ((281, 82), (305, 85)):
                        self.settle(fd, wire)
                        wire.clear()
                        self.resize(fd, columns, rows)
                        self.assert_geometry(child, fd, wire, columns, rows, True)
                        self.assertIn("Zalpha", "\n".join(self.screen(wire, columns, rows)))
                        self.assertEqual(path.read_bytes(), original)
                    self.settle(fd, wire)
                    previous = bytes(wire)
                    wire.clear()
                    # The Sys menu owns F10's initial selection in this
                    # profile. Use File's Alt-F accelerator, then Open.
                    os.write(fd, b"\x1bf\r")
                    title = "Open file: Enter accepts / Esc cancels"
                    self.assertTrue(self.wait(fd, wire, lambda:
                        title in "\n".join(self.screen(previous + wire, 305, 85))))
                    lines = self.screen(previous + wire, 305, 85)
                    # Open cards are 60x7 (sample_dialog_); center their
                    # origin in the desktop below the menu/footer rows.
                    top, left = 1 + (85 - 3 - 7) // 2, (305 - 60) // 2
                    self.assertEqual(lines[top][left], "╔")
                    os.write(fd, b"\x1b[27u\x1bOQ")
                    self.assertTrue(self.wait(fd, wire, lambda: path.read_bytes() == b"Zalpha\r\n"))
                    os.write(fd, b"\x1bx")
                    self.assertTrue(self.wait(fd, wire, lambda: child.poll() is not None))
                    self.assertEqual(child.returncode, 0)
                self.assertEqual(path.read_bytes(), b"Zalpha\r\n")

    def test_zero_terminal_size_keeps_accepted_geometry(self):
        for name in ("borland_editor", "turbo_c"):
            with self.subTest(sample=name), tempfile.TemporaryDirectory(
                    prefix="timui-terminal-zero-") as directory:
                path = Path(directory) / "source.c"
                path.write_bytes(b"alpha\r\n")
                with self.app(name, path) as (child, fd, wire):
                    self.assert_geometry(child, fd, wire, 299, 81, False)
                    self.settle(fd, wire)
                    for columns, rows in ((0, 81), (299, 0), (0, 0)):
                        self.resize(fd, columns, rows)
                        os.write(fd, b"\x1bOP")
                        self.assertTrue(self.wait(fd, wire, lambda:
                            "Help: Esc/F1 closes" in "\n".join(self.screen(wire, 299, 81))))
                        self.assertIsNone(child.poll())
                        os.write(fd, b"\x1b[27u")
                        self.assertTrue(self.wait(fd, wire, lambda:
                            "Help: Esc/F1 closes" not in "\n".join(self.screen(wire, 299, 81))))
                    self.resize(fd, 299, 81)
                    os.write(fd, b"Z\x1bOQ\x1bx")
                    self.assertTrue(self.wait(fd, wire, lambda: child.poll() is not None))
                    self.assertEqual(child.returncode, 0)
                self.assertEqual(path.read_bytes(), b"Zalpha\r\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--build", required=True)
    parser.add_argument("--renderer", required=True)
    ARGS, rest = parser.parse_known_args()
    unittest.main(argv=[__file__, *rest])
