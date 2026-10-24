#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Owned CC recording wrapper (lane A, A11 slice 2).

Validates exactly one -o, resolves REAL_CC (default cc),
captures --version, appends -MMD -MF depfile flags, runs
the real compiler in the inherited group, and records
{argv, status, compiler, depfile, output} beside the
output under cc-records/. Any fault fails closed with
exit 1 without compiling or writing a record; completed
compiles exit with the compiler status.
"""
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

from build_receipt import BuildError, run_command

VERSION_TIMEOUT_DEFAULT = 30
COMPILE_TIMEOUT_DEFAULT = 600


class _FailClosed(Exception):
    """A wrapper fault that exits nonzero without compiling."""


def _timeout_seconds(name, default):
    raw = os.environ.get(name)
    if raw is None:
        return default
    try:
        return int(raw)
    except ValueError:
        raise _FailClosed("invalid %s: %r" % (name, raw))


def _outputs(args):
    found = []
    for index, part in enumerate(args):
        if part != "-o":
            continue
        if index + 1 >= len(args):
            raise _FailClosed("dangling -o without output")
        found.append(args[index + 1])
    return found


def _run():
    args = sys.argv[1:]
    outputs = _outputs(args)
    if len(outputs) != 1:
        raise _FailClosed("need exactly one -o output")
    output = outputs[0]
    resolved = shutil.which(os.environ.get("REAL_CC", "cc"))
    if resolved is None:
        raise _FailClosed("cannot resolve REAL_CC")
    try:
        status, out, _ = run_command(
            [resolved, "--version"], os.getcwd(),
            _timeout_seconds("CC_VERSION_TIMEOUT",
                             VERSION_TIMEOUT_DEFAULT),
            isolated=False)
    except (subprocess.TimeoutExpired, BuildError) as failure:
        raise _FailClosed("version capture failed: %s"
                          % (failure,))
    if status != 0:
        raise _FailClosed("version capture status %d"
                          % (status,))
    try:
        version = out.decode("utf-8").strip()
    except UnicodeDecodeError as failure:
        raise _FailClosed("version undecodable: %s"
                          % (failure,))
    if not version:
        raise _FailClosed("version capture empty")
    records = Path(output).parent / "cc-records"
    depfile = records / (Path(output).name + ".d")
    compile_argv = [resolved, *args, "-MMD", "-MF",
                    str(depfile)]
    records.mkdir(parents=True, exist_ok=True)
    try:
        status, out, err = run_command(
            compile_argv, os.getcwd(),
            _timeout_seconds("CC_COMPILE_TIMEOUT",
                             COMPILE_TIMEOUT_DEFAULT),
            isolated=False)
    except (subprocess.TimeoutExpired, BuildError) as failure:
        raise _FailClosed("compile failed: %s" % (failure,))
    name = Path(output).name
    record = {"argv": [str(part) for part in compile_argv],
              "status": status,
              "compiler": {"path": resolved,
                           "version": version},
              "depfile": str(depfile),
              "output": output}
    (records / (name + ".json")).write_text(
        json.dumps(record, sort_keys=True))
    (records / (name + ".stdout")).write_bytes(out)
    (records / (name + ".stderr")).write_bytes(err)
    for stream, chunk in ((sys.stdout.buffer, out),
                          (sys.stderr.buffer, err)):
        try:
            stream.write(chunk)
        except OSError:
            pass
    return status


def main():
    try:
        return _run()
    except _FailClosed as failure:
        sys.stderr.write("cc_wrapper: %s\n" % (failure,))
        return 1


if __name__ == "__main__":
    sys.exit(main())
