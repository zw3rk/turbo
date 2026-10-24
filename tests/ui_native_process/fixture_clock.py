# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Private failure fixture: observe exact bytes before a logical timeout.

Only bridge.time is replaced. Child execution, subprocess reap, selector waits
and the setup cap use real time. This is not a production clock seam.
"""
from contextlib import contextmanager
import math
import os
import selectors
import tempfile
import time
from types import SimpleNamespace
from unittest.mock import patch

import bridge


def span(value):
    if type(value) is not bytes or len(value) > 4096:
        raise ValueError("bounded required bytes")
    return value


class CaptureClock:
    def __init__(self, stdout, stderr, *, setup_seconds=5,
                 real_monotonic=time.monotonic):
        self._required = {"stdout": span(stdout), "stderr": span(stderr)}
        if not stdout and not stderr:
            raise ValueError("required capture must be nonempty")
        if type(setup_seconds) not in (int, float) or not math.isfinite(setup_seconds) or not 0 < setup_seconds <= 30:
            raise ValueError("finite fixture time bound")
        self._real, self._origin = real_monotonic, real_monotonic()
        self._setup = setup_seconds
        self._captured = {"stdout": bytearray(), "stderr": bytearray()}
        self._first, self._advanced, self._overrun = True, False, False
        self.setup_expired, self._events = False, []

    @property
    def ready(self):
        return not self.setup_expired and not self._overrun and all(
            self._captured[name] == expected for name, expected in self._required.items())

    @property
    def events(self):
        return tuple(dict(item) for item in self._events)

    def _event(self, phase, **values):
        if len(self._events) < 32:
            self._events.append({"phase": phase, "real_ms": round((self._real() - self._origin) * 1000, 3), **values})

    def _expire_setup(self):
        if not self.ready and not self.setup_expired and self._real() - self._origin >= self._setup:
            self.setup_expired = True
            self._event("setup_expired")

    def monotonic(self):
        if self._first:
            # Anchor the sampled deadline even if setup was already slow.
            self._first = False
            self._event("logical_begin")
            return self._origin
        self._expire_setup()
        if self.ready or self.setup_expired:
            if not self._advanced:
                self._advanced = True
                self._event("logical_deadline")
            # run_case permits at most 30 seconds; expire every valid deadline.
            return self._origin + 31
        return self._origin

    def observe(self, stream, value):
        if stream not in self._captured or type(value) is not bytes:
            raise ValueError("registered byte stream required")
        self._expire_setup()
        captured = self._captured[stream]
        remaining = 4096 - len(captured)
        captured.extend(value[:remaining])
        self._overrun |= len(value) > remaining
        self._event(stream, bytes=len(value))
        if self.ready:
            self._event("ready")


@contextmanager
def after_capture(*, stdout=b"", stderr=b"", directory_stderr=False,
                  setup_seconds=5):
    if type(directory_stderr) is not bool or (directory_stderr and stderr):
        raise ValueError("one stderr expectation")
    # mkdtemp supplies the exact expected path before pump starts its clock.
    clock = CaptureClock(stdout, b"\0" if directory_stderr else stderr,
                         setup_seconds=setup_seconds)
    real_mkdtemp, real_read, real_selector = tempfile.mkdtemp, os.read, selectors.DefaultSelector
    names, owned_selectors = {}, []

    def mkdtemp(*args, **kwargs):
        directory = real_mkdtemp(*args, **kwargs)
        if directory_stderr:
            clock._required["stderr"] = span(os.fsencode(directory))
        return directory

    def selector():
        selected = real_selector()
        owned_selectors.append(selected)
        real_register = selected.register

        def register(stream, event, data=None):
            if data in ("stdout", "stderr"):
                names[stream.fileno()] = data
            return real_register(stream, event, data)

        selected.register = register
        return selected

    def read(fd, length):
        value = real_read(fd, length)
        if fd in names:
            clock.observe(names[fd], value)
        return value

    try:
        with patch.object(bridge, "time", SimpleNamespace(monotonic=clock.monotonic, sleep=time.sleep)), \
                patch.object(bridge.tempfile, "mkdtemp", side_effect=mkdtemp), \
                patch.object(bridge.selectors, "DefaultSelector", side_effect=selector), \
                patch.object(bridge.os, "read", side_effect=read):
            yield clock
    finally:
        for selected in owned_selectors:
            if selected.get_map() is not None:
                selected.close()
