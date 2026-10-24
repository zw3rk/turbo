# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Copied screen queries through the tested libvterm adapter, without emulation.

Feed output and resizes in capture order. Own sessions with a context manager
or close(). Only single-codepoint cells are supported at this checkpoint;
unsupported clusters fail visibly instead of disappearing from comparisons.
"""
import ctypes as c
from dataclasses import dataclass


class ScreenError(ValueError):
    """Invalid, exhausted or unsupported independent screen observation."""


@dataclass(frozen=True)
class Cell:
    codepoint: int
    width: int
    foreground: int
    background: int
    attributes: int


class _Cell(c.Structure):
    _fields_ = [("codepoint", c.c_uint32), ("width", c.c_int),
                ("foreground", c.c_uint32), ("background", c.c_uint32),
                ("attributes", c.c_uint)]


def _dimension(value, maximum):
    if type(value) is not int or not 1 <= value <= maximum:
        raise ScreenError("invalid screen dimension: %r" % (value,))
    return value


class Screen:
    def __init__(self, library, rows, columns, byte_budget=4 << 20):
        _dimension(rows, 200)
        _dimension(columns, 400)
        if type(byte_budget) is not int or not 1 <= byte_budget <= 16 << 20:
            raise ScreenError("invalid screen byte budget")
        try:
            self._lib = c.CDLL(str(library))
            signatures = {
                "ui_vterm_create": ([c.c_int, c.c_int, c.c_size_t], c.c_void_p),
                "ui_vterm_destroy": ([c.POINTER(c.c_void_p)], None),
                "ui_vterm_feed": ([c.c_void_p, c.c_void_p, c.c_size_t], c.c_bool),
                "ui_vterm_resize": ([c.c_void_p, c.c_int, c.c_int], c.c_bool),
                "ui_vterm_read_cell": ([c.c_void_p, c.c_int, c.c_int,
                                        c.POINTER(_Cell), c.c_void_p, c.c_size_t],
                                       c.c_bool),
                "ui_vterm_read_cursor": ([c.c_void_p, c.POINTER(c.c_int),
                                          c.POINTER(c.c_int)], c.c_bool),
            }
            for name, (args, result) in signatures.items():
                function = getattr(self._lib, name)
                function.argtypes, function.restype = args, result
        except (OSError, AttributeError) as failure:
            raise ScreenError("cannot load screen adapter: %s" % failure) from failure
        self._handle = c.c_void_p(self._lib.ui_vterm_create(rows, columns, byte_budget))
        if not self._handle.value:
            raise ScreenError("cannot create independent screen session")
        self._dimensions = (rows, columns)

    @property
    def dimensions(self):
        return self._dimensions

    def _live(self):
        if not self._handle.value:
            raise ScreenError("screen session is closed")
        return self._handle

    def feed(self, payload):
        if not isinstance(payload, bytes):
            raise ScreenError("screen payload must be bytes")
        if not self._lib.ui_vterm_feed(self._live(), payload, len(payload)):
            raise ScreenError("screen feed refused or byte budget exhausted")

    def resize(self, rows, columns):
        _dimension(rows, 200)
        _dimension(columns, 400)
        if not self._lib.ui_vterm_resize(self._live(), rows, columns):
            raise ScreenError("screen resize refused")
        self._dimensions = (rows, columns)

    def cell(self, row, column):
        if type(row) is not int or type(column) is not int:
            raise ScreenError("cell coordinates must be integers")
        rows, columns = self._dimensions
        if not 0 <= row < rows or not 0 <= column < columns:
            raise ScreenError("cell coordinates are outside the accepted screen")
        cell = _Cell()
        diagnostic = c.create_string_buffer(160)
        if not self._lib.ui_vterm_read_cell(self._live(), row, column,
                                           c.byref(cell), diagnostic,
                                           len(diagnostic)):
            raise ScreenError(diagnostic.value.decode("utf-8", errors="replace"))
        return Cell(cell.codepoint, cell.width, cell.foreground, cell.background,
                    cell.attributes)

    def cursor(self):
        row, column = c.c_int(), c.c_int()
        if not self._lib.ui_vterm_read_cursor(self._live(), c.byref(row), c.byref(column)):
            raise ScreenError("screen cursor unavailable")
        return row.value, column.value

    def snapshot(self):
        self._live()
        rows, columns = self._dimensions
        return tuple(tuple(self.cell(row, column) for column in range(columns))
                     for row in range(rows))

    def lines(self):
        return tuple("".join(chr(cell.codepoint) for cell in row)
                     for row in self.snapshot())

    def close(self):
        self._lib.ui_vterm_destroy(c.byref(self._handle))

    def __enter__(self):
        self._live()
        return self

    def __exit__(self, *_exception):
        self.close()
