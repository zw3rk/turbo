#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Drive the painted native title/circle from the 2026-10-03 user report."""
import argparse
import os
from pathlib import Path
import tempfile
import unittest

import test_sample_terminal_resize as native


class WindowControls(unittest.TestCase):
    def test_downward_drag_and_circle_keep_input_and_document(self):
        fixture = native.TerminalResize()
        for name in ("borland_editor", "turbo_c"):
            with self.subTest(sample=name), tempfile.TemporaryDirectory(
                    prefix="timui-window-controls-") as directory:
                path = Path(directory) / "controls.c"
                original = b"alpha\r\n"
                path.write_bytes(original)
                with fixture.app(name, path) as (child, fd, wire):
                    self.assertTrue(fixture.wait(fd, wire, lambda:
                        fixture.status_visible(wire, 299, 81, False)))

                    def screen():
                        lines = fixture.screen(wire, 299, 81)
                        self.assertNotIn("Input reduction refused", "\n".join(lines))
                        self.assertIsNone(child.poll())
                        return lines

                    def circles():
                        return [(line.index("[●]") + 1, y)
                                for y, line in enumerate(screen()) if "[●]" in line]

                    def mouse(code, x, y, release=False):
                        return f"\x1b[<{code};{x + 1};{y + 1}{'m' if release else 'M'}".encode()

                    def drag(dy, outside=False, expected=None):
                        lines = screen()
                        x, y = [(line.index("[●]") + 1, row)
                                for row, line in enumerate(lines) if "[●]" in line][-1]
                        x = lines[y].index(path.name) + len(path.name) // 2
                        release_y = 100 if outside else y + dy
                        os.write(fd, mouse(0, x, y) + mouse(32, x, y + dy)
                                 + mouse(0, x, release_y, True))
                        if expected is not None:
                            self.assertTrue(fixture.wait(
                                fd, wire, lambda: circles()[-1][1] == expected))
                        fixture.settle(fd, wire)
                        return circles()[-1][1]

                    def live_help():
                        os.write(fd, b"\x1bOP")
                        self.assertTrue(fixture.wait(fd, wire, lambda:
                            "Help: Esc/F1 closes" in "\n".join(screen())))
                        os.write(fd, b"\x1b[27u")
                        self.assertTrue(fixture.wait(fd, wire, lambda:
                            "Help: Esc/F1 closes" not in "\n".join(screen())))

                    fixture.settle(fd, wire)
                    # This drag/close case requires two overlapping source views.
                    # Open the same document, then apply Window > Stack.
                    os.write(fd, b"\x1bOR" + os.fsencode(path)
                             + b"\r\x1b[21~\x1b[Aws")
                    self.assertTrue(fixture.wait(fd, wire, lambda:
                        len(circles()) == 2
                        and sum("[●]" in line and path.name in line
                            for line in screen()) == 2))
                    self.assertEqual(len(circles()), 2)
                    initial_y = circles()[-1][1]
                    print(f"{name} 299x81: circle={circles()[-1]}, "
                          f"drag=({screen()[initial_y].index(path.name) + len(path.name) // 2}, "
                          f"{initial_y})", flush=True)
                    self.assertEqual(drag(5), initial_y)
                    self.assertEqual(drag(-2, expected=initial_y - 2), initial_y - 2)
                    self.assertEqual(drag(2, expected=initial_y), initial_y)
                    for _ in range(16):
                        self.assertEqual(drag(5, outside=True), initial_y)
                    self.assertEqual(path.read_bytes(), original)
                    live_help()

                    x, y = circles()[-1]
                    os.write(fd, mouse(0, x, y) + mouse(0, x, y + 2, True))
                    fixture.settle(fd, wire)
                    self.assertEqual(len(circles()), 2)
                    os.write(fd, mouse(0, x, y) + mouse(0, x, y, True))
                    self.assertTrue(fixture.wait(fd, wire, lambda: len(circles()) == 1))
                    self.assertEqual(path.read_bytes(), original)
                    live_help()
                    os.write(fd, b"Z")
                    self.assertTrue(fixture.wait(fd, wire, lambda:
                        fixture.status_visible(wire, 299, 81, True)))
                    self.assertIn("Zalpha", "\n".join(screen()))
                    x, y = circles()[0]
                    os.write(fd, mouse(0, x, y) + mouse(0, x, y, True))
                    fixture.settle(fd, wire)
                    self.assertEqual(len(circles()), 1)
                    self.assertEqual(path.read_bytes(), original)
                    os.write(fd, mouse(0, x, y) + mouse(0, x, y, True))
                    self.assertTrue(fixture.wait(fd, wire, lambda: child.poll() is not None))
                    self.assertEqual(child.returncode, 0)
                self.assertEqual(path.read_bytes(), original)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--build", required=True)
    parser.add_argument("--renderer", required=True)
    native.ARGS, rest = parser.parse_known_args()
    unittest.main(argv=[__file__, *rest])
