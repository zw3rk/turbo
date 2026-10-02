#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Runtime controls for supported sample feature switches and explicit stubs."""
import argparse
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--build", required=True)
args = parser.parse_args()
build = Path(args.build).resolve()
with tempfile.TemporaryDirectory(prefix="timui-sample-config-") as directory:
    path = Path(directory) / "source.txt"
    path.write_bytes(b"untouched\r\n")
    for app in ("borland_editor", "turbo_c"):
        ordinary = subprocess.run([str(build / (app + "_lean")), "--frames", "2", str(path)],
                                  input=b"", capture_output=True, timeout=5, check=False)
        assert ordinary.returncode == 0, ordinary.stderr
        assert path.read_bytes() == b"untouched\r\n"
        excluded = subprocess.run([str(build / (app + "_no_editor"))],
                                 input=b"", capture_output=True, timeout=5, check=False)
        assert excluded.returncode == 1, excluded
        assert b"requires the optional editor" in excluded.stderr
        assert not excluded.stdout
print("sample configuration: lean native editor + excluded editor controls PASS")
