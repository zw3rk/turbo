#!/usr/bin/env python3
"""Capture real native sample cells with the project's existing VT tools."""
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
import argparse
import fcntl
import hashlib
import json
import os
from pathlib import Path
import pty
import select
import signal
import struct
import subprocess
import tempfile
import termios
import time


def digest(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def run(command, *, data=None, env=None):
    result = subprocess.run(command, input=data, stdout=subprocess.PIPE,
                            stderr=subprocess.PIPE, env=env, timeout=12,
                            check=False)
    if result.returncode:
        raise AssertionError((command, result.returncode, result.stderr))
    return result


def capture_native(command, keys, env, cols, rows):
    """Keep draining through actual close; a timeout is not a successful capture."""
    master, slave = pty.openpty()
    fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack("HHHH", rows, cols, 0, 0))
    child = subprocess.Popen(command, stdin=slave, stdout=slave,
                             stderr=subprocess.PIPE, env=env, start_new_session=True)
    os.close(slave)
    wire = bytearray()
    started = time.monotonic()
    sent_keys = False
    signalled = False
    try:
        while time.monotonic() - started < 6:
            elapsed = time.monotonic() - started
            if not sent_keys and elapsed >= 0.2 and wire:
                assert os.write(master, keys) == len(keys)
                sent_keys = True
            if not signalled and elapsed >= 1.8:
                child.send_signal(signal.SIGTERM)
                signalled = True
            if select.select([master], [], [], 0.01)[0]:
                try:
                    data = os.read(master, 65536)
                except OSError:
                    data = b""
                wire.extend(data)
                if not data and child.poll() is not None:
                    break
            if child.poll() is not None and not select.select([master], [], [], 0)[0]:
                break
        if child.poll() is None:
            raise AssertionError((command, "native child did not finish bounded close"))
        error = child.stderr.read()
        assert child.returncode == 0, (command, child.returncode, error)
        return bytes(wire), error, child.returncode
    finally:
        if child.poll() is None:
            os.killpg(child.pid, signal.SIGKILL)
            child.wait(timeout=1)
        child.stderr.close()
        os.close(master)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--build", required=True)
    parser.add_argument("--out", required=True)
    parser.add_argument("--root", default=".")
    parser.add_argument("--case", choices=("normal", "readonly", "three", "modal", "tool"))
    args = parser.parse_args()
    build = Path(args.build).resolve()
    output = Path(args.out).resolve()
    output.mkdir(parents=True, exist_ok=True)
    entries = []
    source = (b"/* Public native sample: shared views and safe compiler cells. */\n"
              b"int main(void) {\n\tconst char *s = \"caf\xc3\xa9 e\xcc\x81 \xe4\xb8\xad\";\n"
              b"\t(void)s;\n\treturn 0;\n}\n")
    with tempfile.TemporaryDirectory(prefix="timui-sample-visual-") as directory:
        path = Path(directory) / "qa-source.c"
        path.write_bytes(source)
        for cols, rows in ((80, 25), (100, 30), (140, 42), (3, 2)):
            for case in ("normal", "readonly", "three", "modal", "tool"):
                if args.case and case != args.case:
                    continue
                name = f"{case}-{cols}x{rows}"
                raw, text, png = [output / f"{name}.{suffix}" for suffix in ("raw", "txt", "png")]
                env = os.environ.copy()
                env["TERM"] = "xterm-256color"
                compiler_record = Path(directory) / f"{name}.argv"
                env["CC"] = (f"'{build / 'borland/samples/sample_fake_compiler'}' "
                             f"--record '{compiler_record}' --hang")
                env["CFLAGS"] = ""
                keys = (b"\x1bOR" + os.fsencode(path) + b"\r\x1b[15;5~"
                        if case == "three" else b"\x1bOR" if case == "modal"
                        else b"\x1b[20~" if case == "tool" else b"")
                program = build / "borland/samples" / ("turbo_c" if case == "tool" else "borland_editor")
                command = [str(program), str(path)]
                if case == "readonly":
                    command.append("--read-only")
                captured, capture_error, child_exit = capture_native(command, keys, env, cols, rows)
                raw.write_bytes(captured)
                rendered = run([str(build / "vt_render"), "--cols", str(cols), "--rows", str(rows), str(raw)])
                text.write_bytes(rendered.stdout)
                lines = rendered.stdout.decode("utf-8").splitlines()
                assert len(lines) == rows, (name, len(lines), rows)
                assert raw.stat().st_size and raw.stat().st_size < 4 * 1024 * 1024, name
                wire = raw.read_bytes()
                assert b"\x1b[?25h" in wire, (name, "missing final cursor restoration")
                assert b"\x1b[?1049l" in wire and b"\x1b[?2004l" in wire, (name, "missing final terminal mode restoration")
                assert path.read_bytes() == source, (name, "capture changed source bytes")
                if case == "tool":
                    assert compiler_record.is_file(), (name, "compiler was not launched")
                    record = compiler_record.read_bytes()
                    assert b"STDIN:EOF" in record and os.fsencode(path) in record, (name, record)
                if rows >= 25:
                    grid = rendered.stdout
                    assert b"File  Edit  Search  Window  Help" in grid, (name, grid)
                    assert b"qa-source.c" in grid, (name, grid)
                    assert b"INS Saved" in grid, (name, grid)
                    if case == "readonly":
                        assert b"Read-only" in grid, (name, grid)
                    elif case == "three":
                        assert grid.count(b"qa-source.c") == 3, (name, grid)
                    elif case == "modal":
                        assert b"Open file: Enter accepts" in grid, (name, grid)
                    elif case == "tool":
                        assert b"compiler:" in grid and b"^[]52" in grid, (name, grid)
                # Rasterize only after real-cell predicates pass. Bundled fonts,
                # captured application colours, and this tool's VT model are the
                # evidence scope; historical Turbo C font/RGB parity is not.
                raster = run([str(build / "vt_gif"), "--cols", str(cols), "--rows", str(rows),
                              "--cell-h", "20", "--png", str(png), str(raw)])
                header = png.read_bytes()[:24]
                assert header[:8] == b"\x89PNG\r\n\x1a\n", name
                width, height = struct.unpack(">II", header[16:24])
                assert width > 0 and height == rows * 20, (name, width, height)
                entries.append({"case": name, "columns": cols, "rows": rows,
                                "command": command, "input_hex": keys.hex(),
                                "environment": {key: env[key] for key in ("TERM", "CC", "CFLAGS")},
                                "compiler_record": compiler_record.read_text() if case == "tool" else None,
                                "capture": {"kind": "native PTY", "keys_after_seconds": 0.2,
                                            "termination_after_seconds": 1.8,
                                            "drain_deadline_seconds": 6, "child_exit": child_exit},
                                "raw_sha256": digest(raw), "cells_sha256": digest(text),
                                "png_sha256": digest(png), "png_pixels": [width, height],
                                "capture_stderr": capture_error.decode(errors="replace"),
                                "raster_stderr": raster.stderr.decode(errors="replace")})
    root = Path(args.root).resolve()
    source_paths = [root / "include/timui.h", root / "include/timui_borland.h"]
    source_paths += sorted((root / "src").glob("timui_*.c"))
    source_paths += sorted((root / "src/borland").glob("*.[ch]"))
    source_paths += sorted((root / "examples").glob("borland_sample*.h"))
    source_paths += [root / "examples/borland_editor.c", root / "examples/turbo_c.c", root / "examples/turbo_c_adapter.h"]
    provenance = {"scope": "Real native sample/VT cell and bundled-font raster QA",
                  "source_sha256": hashlib.sha256(source).hexdigest(),
                  "producer_sources": {str(path.relative_to(root)): digest(path) for path in source_paths},
                  "tools": {name: digest(build / name) for name in ("vt_render", "vt_gif")},
                  "capture_script_sha256": digest(__file__),
                  "compiler_fixture_sha256": digest(build / "borland/samples/sample_fake_compiler"),
                  "samples": {name: digest(build / "borland/samples" / name) for name in ("borland_editor", "turbo_c")},
                  "cases": entries}
    (output / "manifest.json").write_text(json.dumps(provenance, indent=2) + "\n")
    print(f"native sample VT cells + rasters: {len(entries)} cases PASS")


if __name__ == "__main__":
    main()
