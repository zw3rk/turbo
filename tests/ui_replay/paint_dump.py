#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Render a retained failure-bundle wire through the accepted bridge.

Unqualified diagnostic, outside the accepted lane aggregate: feeds
a bundle's streams/stdout.raw into the lane Screen bridge and
prints exact painted rows plus border/circle hit coordinates. No
VT parser of its own; the bridge is the single renderer. Output
is diagnostic only, never acceptance evidence; inputs are not
bounded here, so oversized wires are the caller's problem.
"""
import argparse
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent / "ui_vterm"))

from screen_bridge import Screen

ROWS, COLUMNS = 81, 299


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--library", required=True)
    parser.add_argument("--bundle", required=True)
    parser.add_argument("--rows", default="0,12")
    args = parser.parse_args()
    bundle = Path(args.bundle)
    wire = (bundle / "streams" / "stdout.raw").read_bytes()
    start, end = (int(part) for part in args.rows.split(",", 1))
    screen = Screen(args.library, ROWS, COLUMNS, 16 << 20)
    try:
        screen.feed(wire)
        lines = list(screen.lines())
    finally:
        screen.close()
    print("wire bytes: %d painted rows: %d" % (len(wire), len(lines)))
    for y in range(start, min(end, len(lines))):
        print("%3d %r" % (y, lines[y]))
    print("--- border/circle hits ---")
    for y, line in enumerate(lines):
        for mark in ("┌", "┐", "╔", "╗", "[●]"):
            at = line.find(mark)
            while at >= 0:
                print("row=%d col=%d mark=%r" % (y, at, mark))
                at = line.find(mark, at + 1)


if __name__ == "__main__":
    main()
