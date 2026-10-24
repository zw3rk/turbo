# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Optional non-overlapping harness phases; totals are durations, not rates.

Use startup/reset/input/model/vt/artifact/cleanup around work owned by the
harness. Disabled timers never read the clock. Sub-clock-resolution durations
may be zero. Unmeasured gaps and app-internal work are not attributed here.
"""
from contextlib import contextmanager
from time import perf_counter_ns

PHASES = ("startup", "reset", "input", "model", "vt", "artifact", "cleanup")


class TimingError(ValueError):
    """Invalid timing input or accounting that cannot be reported honestly."""


class PhaseTimers:
    def __init__(self, enabled=False, clock=None):
        if type(enabled) is not bool:
            raise TimingError("enabled must be a bool")
        if clock is not None and not callable(clock):
            raise TimingError("clock must be callable")
        self._enabled = enabled
        self._clock = perf_counter_ns if clock is None else clock
        self._clock_name = "perf_counter_ns" if clock is None else "injected"
        self._active = False
        self._phases = {}

    def _stamp(self):
        value = self._clock()
        if type(value) is not int or value < 0:
            raise TimingError("clock must return non-negative integer nanoseconds")
        return value

    @contextmanager
    def phase(self, name):
        if not isinstance(name, str) or name not in PHASES:
            raise TimingError("unknown harness phase: %r" % (name,))
        if not self._enabled:
            yield
            return
        if self._active:
            raise TimingError("nested phases would double-count elapsed time")
        start = self._stamp()
        self._active = True
        try:
            yield
        finally:
            self._active = False
            end = self._stamp()
            if end < start:
                raise TimingError("phase clock moved backwards")
            previous = self._phases.get(name, {"calls": 0, "elapsed_ns": 0})
            self._phases[name] = {
                "calls": previous["calls"] + 1,
                "elapsed_ns": previous["elapsed_ns"] + end - start,
            }

    def snapshot(self):
        if self._active:
            raise TimingError("an active phase has not completed")
        return {
            "version": 1,
            "enabled": self._enabled,
            "clock": self._clock_name if self._enabled else None,
            "phases": {name: dict(value) for name, value in self._phases.items()},
            "phase_total_ns": sum(value["elapsed_ns"]
                                  for value in self._phases.values()),
        }
