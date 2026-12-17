#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Package the real preview into one HTML file, with no runtime asset fetches."""

import argparse
import base64
import json
from pathlib import Path
import shutil
import subprocess
import tempfile


def build(root, wasm_dir, output, esbuild):
    web = root / "www/turbo"
    wasm = (wasm_dir / "turbo_c.wasm").read_bytes()
    if wasm[:8] != b"\0asm\x01\0\0\0":
        raise ValueError("The preview Wasm is missing or has an invalid header")
    flags = [esbuild, "--target=es2022", "--charset=utf8", "--legal-comments=inline", "--minify"]
    with tempfile.TemporaryDirectory(prefix="turbo-single-") as temporary:
        metadata = Path(temporary) / "bundle.json"
        bundle = Path(temporary) / "terminal.js"
        subprocess.run(
            flags + [str(web / "terminal.js"), "--bundle", "--format=esm",
                     "--platform=browser", f"--metafile={metadata}", f"--outfile={bundle}"],
            check=True, capture_output=True, text=True, timeout=30,
        )
        app = bundle.read_text()
        graph = json.loads(metadata.read_text())
        if any(item.get("imports") for item in graph["outputs"].values()):
            raise ValueError("The frontend bundle still imports companion modules")
    # Transform without wrapping: the generated global TurboC factory must be
    # available before the inline frontend module starts. esbuild also escapes
    # closing script tags inside JavaScript string literals for HTML embedding.
    factory = subprocess.run(
        flags + ["--loader=js"], input=(wasm_dir / "turbo_c.js").read_text(),
        check=True, capture_output=True, text=True, timeout=30,
    ).stdout
    css = (web / "terminal.css").read_text()
    for text, sentinel in [(factory, "</script"), (app, "</script"), (css, "</style")]:
        if sentinel in text.lower():
            raise ValueError(f"Unsafe HTML raw-text terminator {sentinel!r}")
    html = (web / "index.html").read_text()
    favicon = web / "favicon.svg"
    if favicon.is_file():
        encoded_favicon = base64.b64encode(favicon.read_bytes()).decode("ascii")
        html = html.replace(
            'href="favicon.svg"',
            f'href="data:image/svg+xml;base64,{encoded_favicon}"',
            1,
        )
    # The standalone artifact inlines its scripts/styles by design, so
    # the served page's strict script-src 'self' CSP cannot apply to it;
    # strip the CSP meta (a single-file artifact's trust boundary is the
    # file itself) rather than weakening the served page's policy.
    html = "\n".join(
        line for line in html.splitlines()
        if "Content-Security-Policy" not in line
    )
    style_line = next((line for line in html.splitlines() if 'href="./terminal.css?' in line), None)
    script_line = next((line for line in html.splitlines() if 'src="./terminal.js?' in line), None)
    if not style_line or not script_line:
        raise ValueError("The preview template has no recognized stylesheet/entry module")
    html = html.replace(style_line, f"    <style>\n{css}\n    </style>", 1)
    encoded = base64.b64encode(wasm).decode("ascii")
    inline = (
        f'    <script id="turbo-embedded-wasm" type="application/octet-stream">{encoded}</script>\n'
        f"    <script>\n{factory}\n    </script>\n"
        f'    <script type="module">\n{app}\n    </script>'
    )
    html = html.replace(script_line, inline, 1)
    output.parent.mkdir(parents=True, exist_ok=True)
    # Never replace a previously usable artifact with partial output.
    with tempfile.NamedTemporaryFile(mode="w", encoding="utf-8", dir=output.parent,
                                     prefix=f".{output.name}.", delete=False) as pending:
        temporary_output = Path(pending.name)
        try:
            pending.write(html)
        except BaseException:
            temporary_output.unlink(missing_ok=True)
            raise
    try:
        temporary_output.replace(output)
    finally:
        temporary_output.unlink(missing_ok=True)
    print(f"Turbo C standalone: {output} ({output.stat().st_size} bytes)")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--wasm-dir", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--esbuild", default="esbuild")
    args = parser.parse_args()
    compiler = shutil.which(args.esbuild)
    if not compiler:
        parser.error("esbuild not found; use nix develop .#web -c make www-turbo-single")
    try:
        build(Path(__file__).resolve().parents[1], args.wasm_dir.resolve(),
              args.output.resolve(), compiler)
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        if isinstance(error, subprocess.CalledProcessError):
            parser.exit(1, f"{error.stderr}\nTurbo standalone packaging failed.\n")
        parser.exit(1, f"Turbo standalone packaging failed: {error}\n")


if __name__ == "__main__":
    main()
