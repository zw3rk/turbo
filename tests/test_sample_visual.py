#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Capture real native sample cells with the project's existing VT tools."""
import argparse
import errno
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
import sys
import tempfile
import termios
import time
from PIL import Image, ImageDraw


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
    assert (callable(getattr(os, "waitid", None)) and
            all(hasattr(os, name) for name in ("P_PID", "WEXITED", "WNOHANG", "WNOWAIT"))), \
        "native capture requires waitid/WNOWAIT (qualified pinned Nix Python)"
    master, slave = pty.openpty()
    try:
        fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack("HHHH", rows, cols, 0, 0))
        child = subprocess.Popen(command, stdin=slave, stdout=slave,
                                 stderr=subprocess.PIPE, env=env, start_new_session=True)
    except BaseException:
        os.close(slave)
        os.close(master)
        raise
    os.close(slave)
    wire = bytearray()
    error = bytearray()
    streams = {master: wire, child.stderr.fileno(): error}
    started = time.monotonic()
    sent_keys = False
    signalled = False
    settled = False
    leader_done = False
    try:
        for descriptor in streams:
            os.set_blocking(descriptor, False)
        while time.monotonic() - started < 6:
            elapsed = time.monotonic() - started
            # WNOWAIT holds the leader identity until owned-group cleanup. Do
            # not poll/wait (or Popen.send_signal, which polls) before cleanup.
            leader_done = os.waitid(os.P_PID, child.pid,
                                    os.WEXITED | os.WNOHANG | os.WNOWAIT) is not None
            if leader_done and not streams:
                settled = True
                break
            if not leader_done and not sent_keys and elapsed >= 0.2 and wire:
                assert os.write(master, keys) == len(keys)
                sent_keys = True
            if not leader_done and not signalled and elapsed >= 1.8:
                os.kill(child.pid, signal.SIGTERM)
                signalled = True
            # One bounded read per ready stream keeps PTY and final stderr
            # fair under the same deadline, including inherited descriptors.
            for descriptor in select.select(list(streams), [], [], 0.01)[0]:
                try:
                    data = os.read(descriptor, 65536)
                except BlockingIOError:
                    continue
                except OSError as failure:
                    if descriptor != master or failure.errno != errno.EIO:
                        raise
                    data = b""
                if data:
                    streams[descriptor].extend(data)
                else:
                    del streams[descriptor]
        if not settled:
            raise AssertionError((command, "native streams did not finish bounded close"))
    finally:
        try:
            try:
                os.killpg(child.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
            except PermissionError as failure:
                # Darwin reports EPERM for a held group with only zombies.
                # Cleanup was still attempted; live/other-platform refusal
                # remains an error. The leader has not been reaped or reused.
                if sys.platform != "darwin" or failure.errno != errno.EPERM or not leader_done:
                    raise
        finally:
            try:
                child.wait(timeout=1)
            finally:
                child.stderr.close()
                os.close(master)
    assert child.returncode == 0, (command, child.returncode, bytes(error))
    return bytes(wire), bytes(error), child.returncode


def contact_sheet(output, entries):
    columns = min(5, len(entries))
    card_width, card_height = 336, 224
    sheet = Image.new("RGB", (columns * card_width,
                              ((len(entries) + columns - 1) // columns) * card_height),
                      (24, 24, 24))
    labels = ImageDraw.Draw(sheet)
    for i, entry in enumerate(entries):
        x, y = (i % columns) * card_width, (i // columns) * card_height
        labels.text((x + 8, y + 6), entry["case"], fill=(235, 235, 235))
        with Image.open(output / f'{entry["case"]}.png') as original:
            thumbnail = original.convert("RGB")
            thumbnail.thumbnail((card_width - 16, card_height - 32), Image.Resampling.NEAREST)
            sheet.paste(thumbnail, (x + (card_width - thumbnail.width) // 2, y + 26))
    path = output / "contact-sheet.png"
    sheet.save(path)
    return {"file": path.name, "sha256": digest(path), "pixels": list(sheet.size)}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--build", required=True)
    parser.add_argument("--out", required=True)
    parser.add_argument("--root", default=".")
    parser.add_argument("--timui-src", default=os.environ.get("TIMUI_SRC"),
                        help="Pinned timui.h source providing library headers, "
                             "sections and the retained borland_editor example")
    parser.add_argument("--case", choices=("normal", "readonly", "three", "modal", "tool", "help"))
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
            for case in ("normal", "readonly", "three", "modal", "tool", "help"):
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
                keys = (b"\x1bOR" + os.fsencode(path) + b"\r"
                        b"\x1bOR" + os.fsencode(path) + b"\r\x1b[15;5~"
                        if case == "three" else b"\x1bOR" if case == "modal"
                        else b"\x1b[20~" if case == "tool"
                        else b"\x1bOP" if case == "help" else b"")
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
                    assert b"File  Edit  Search  LSP  Compile  Window  Help" in grid, (name, grid)
                    assert b"qa-source.c" in grid, (name, grid)
                    assert (b"RO Saved" if case in ("readonly", "help") else b"INS Saved") in grid, (name, grid)
                    if case == "readonly":
                        assert b"Read-only" in grid, (name, grid)
                    elif case == "three":
                        # Number 10 leaves eight title cells in its 80x25 pane.
                        assert lines[1][20:].count("qa-sourc") == 3, (name, lines[1])
                        assert sum(line[:20].strip() == "qa-source.c" for line in lines) == 1, (name, grid)
                    elif case == "modal":
                        assert b"Open file: Enter accepts" in grid, (name, grid)
                    elif case == "tool":
                        assert b"compiler:" in grid and b"^[]52" in grid, (name, grid)
                    elif case == "help":
                        assert b"Help: Esc/F1 closes" in grid and b"F1  Help" in grid, (name, grid)
                        assert b"F4  Reopen" not in grid and b"F8  Cancel" not in grid, (name, grid)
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
    if not args.timui_src:
        parser.error("--timui-src or TIMUI_SRC is required: the pinned timui.h "
                     "dependency provides the library sources and the harness example")
    timui = Path(args.timui_src).resolve()
    source_paths = [timui / "include/timui.h", timui / "include/timui_borland.h"]
    source_paths += sorted((timui / "src").glob("timui_*.c"))
    source_paths += sorted((timui / "src/borland").glob("*.[ch]"))
    source_paths += [timui / "examples/borland_editor.c"]
    source_paths += sorted(root.glob("borland_sample*.h"))
    source_paths += [root / "turbo_c.c", root / "turbo_c_adapter.h"]

    def source_label(path):
        base = timui if path.is_relative_to(timui) else root
        return f"timui:{path.relative_to(base)}" if base is timui else str(path.relative_to(base))

    provenance = {"scope": "Real native sample/VT cell and bundled-font raster QA",
                  "producer_commit": run(["git", "-C", str(root), "rev-parse", "HEAD"]).stdout.decode().strip(),
                  "source_sha256": hashlib.sha256(source).hexdigest(),
                  "producer_sources": {source_label(path): digest(path) for path in source_paths},
                  "tools": {name: digest(build / name) for name in ("vt_render", "vt_gif")},
                  "capture_script_sha256": digest(__file__),
                  "compiler_fixture_sha256": digest(build / "borland/samples/sample_fake_compiler"),
                  "samples": {name: digest(build / "borland/samples" / name) for name in ("borland_editor", "turbo_c")},
                  "cases": entries,
                  "contact_sheet": contact_sheet(output, entries)}
    (output / "manifest.json").write_text(json.dumps(provenance, indent=2) + "\n")
    print(f"native sample VT cells + rasters: {len(entries)} cases PASS")


if __name__ == "__main__":
    main()
