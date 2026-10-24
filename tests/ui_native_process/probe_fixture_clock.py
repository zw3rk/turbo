#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Bounded setup chronology; diagnostic only, no original-failure host claim."""
import json
import sys

import bridge
from fixture_clock import after_capture

PATH = ("import pathlib,sys,time; p=pathlib.Path(sys.argv[-1]); "
        "(p/'owned').write_bytes(b'x'); "
        "sys.stderr.write(str(p)); sys.stderr.flush(); time.sleep(20)")
LIVE = ("import os,pathlib,sys,time; sys.stdin.buffer.read(); "
        "(pathlib.Path(sys.argv[-1])/'owned').write_bytes(b'live'); "
        "os.write(1,b'partial'); os.write(2,b'owned'); "
        "os.close(1); os.close(2); time.sleep(20)")

for repetition in range(2):
    for name, script, requirements in (("path", PATH, {"directory_stderr": True}),
                                        ("live", LIVE, {"stdout": b"partial", "stderr": b"owned"})):
        with after_capture(**requirements) as clock:
            try:
                bridge.run_case((sys.executable, "-c", script), b"abc", [], timeout=0.2)
                raise AssertionError("sleeping helper unexpectedly completed")
            except bridge.BridgeFailure as failure:
                assert failure.kind == "timeout" and clock.ready and not clock.setup_expired
                if name == "path":
                    assert failure.stderr.decode() == failure.fixture_directory
                else:
                    assert (failure.stdout, failure.stderr) == (b"partial", b"owned")
                print(json.dumps({"case": name, "repetition": repetition,
                                  "kind": failure.kind, "ready": clock.ready,
                                  "setup_expired": clock.setup_expired,
                                  "stdout_bytes": len(failure.stdout), "stderr_bytes": len(failure.stderr),
                                  "events": clock.events}), flush=True)
