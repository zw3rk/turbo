# turbo — Qualification record (exported repository)

Date: 2026-10-24. Repository: turbo at master `c6dbcba` (the export history;
working tree otherwise clean). Host: aarch64-darwin (macOS 25.5.0), Nix dev
shell as the sole entry point. Milestone: timui.h split plan S6,
turbo-repository side ("qualify the integrated extraction").

## Pinned dependency

- timui.h library: flake input `timui`, locked to
  `6745a999378012da9d70cc25724a4b92b7af627b` (revCount 2497,
  `sha256-My4dDloUn7Hb/PwgqjYFKA2JZW0hvy3AMwsI9eDH3eA=`) — `flake.lock`
  records rev and content hash together.
- Toolchain: nixpkgs `b5aa0fbd538984f6e3d201be0005b4463d8b09f8`
  (nixos-unstable) provides clang, emscripten, nodejs 24, esbuild and
  `playwright-driver` 1.60.0 with its Chromium browsers
  (`PLAYWRIGHT_BROWSERS_PATH`, `PLAYWRIGHT_MODULE` exported by the dev shell).
  The browser toolchain was already declared in `flake.nix` at the export; no
  dev-shell additions were needed for this qualification.

## What ran where

Artifacts first: `nix develop -c make www-turbo-single www-turbo-single-debug`
built the release standalone (`www/turbo/standalone.html`, 632991 bytes, with
`www/turbo/turbo_c.{js,wasm}`) and the debug preview
(`build/turbo-web/debug/turbo_c.{js,wasm}` + `standalone.html`).

Node unit lane (`make check-turbo-c-web-js`):

| Lane | Result |
|---|---|
| input / native-edit / render / storage / settings units | 57/57 pass |

Browser suites (`TURBO_BROWSER_SUITE=<suite> node tests/test_turbo_browser.mjs`
inside the dev shell; this is exactly what the `check-turbo-c-web*` Makefile
lanes drive):

| Suite | Result |
|---|---|
| `editing` | PASS (normal path + js/wasm/corrupt-wasm/no-wasm failure injection) |
| `native` | PASS (Korean native edits through real Wasm) |
| `qualification` | PASS (live C caret at DPR 1 and 2; frame-loop/listener teardown across restarts) |
| `settings` | PASS (Configure Ed persistence, session-only API keys) |
| `single` | PASS (served + file standalone, debug probes, and the release standalone request-log assertion) |
| `ui` | FAIL — pre-existing baseline failure, see Known limits |

Notes:

- `qualification` first run: every product assertion passed (both caret and
  lifecycle messages printed), then the Chromium browser-server teardown hit
  its 20 s bounded close timeout. A rerun with no other change passed clean.
  Treated as an environment flake in browser process cleanup; no product
  assertion was involved.
- There is no standalone `storage` browser suite in this repository's harness:
  the storage browser case (`checkWorkspacePersistence`) runs inside the `ui`
  lane, where it passed before the known resize failure, and the storage Node
  units pass in the JS lane above. The `single` suite additionally asserts the
  release standalone's workspace persistence end to end.
- The aggregate `make check-turbo-c-web` loops over all six suites and cannot
  pass while the pre-existing `ui` failure stands; each suite was run
  individually to record per-lane results.

## Standalone no-companion proof

Procedure: serve `www/` with the repository's own preview server
(`python3 tools/serve_turbo_preview.py --port 18321`, `no-store` assets), then
drive headless Chromium (nix playwright-driver) against
`http://127.0.0.1:18321/turbo/standalone.html`, recording every page request
event, every response status, every failed request and every page error. The
page was exercised beyond load: real keyboard input and an F2 save through the
embedded Wasm. The same assertion pattern is enforced in-tree by
`checkTurboReleaseSingle` (part of the passing `single` suite).

Output (page request log):

```
requests observed: ["document"]
urls: ["http://127.0.0.1:18321/turbo/standalone.html"]
NO-COMPANION PROOF PASSED: standalone.html is fully self-contained
```

Exactly one document request, no script/stylesheet/fetch/XHR/WebSocket
requests, no companion fetches, no non-200 responses on the page's request
path, no network failures, no uncaught page errors. Server access log for the
same run shows the document (200) plus Chromium's automatic `/favicon.ico`
convenience probe (404); `standalone.html` declares no favicon and issues no
such request — it is browser chrome behavior, not a page-issued fetch.

## Known limits

1. **Pre-existing `ui` suite failure (baseline, not introduced here).** The
   `ui` suite fails at `checkTurboResize`'s initial
   `fittedSource` `page.waitForFunction` (20 s timeout:
   `tests/turbo_resize_browser_case.mjs:9`) — the maximized source window
   never reports the expected fitted geometry at the test viewport. Earlier
   `ui` cases (render, glyphs, workspace persistence, window interactions)
   pass before the failure. Provenance: recorded during timui.h S3 against the
   same extracted runtime at the extraction base `6745a999` as failing
   identically at the branch base (responsive-sidebar resize baseline); the
   turbo tree here is unmodified export history (`c6dbcba`), so the failure is
   pre-existing by construction. Not fixed here by instruction.
2. **Fast-tier leftover artifacts (timui.h backlog, carried from the split
   pickup).** In the timui.h repository, `check-fast` in a truly fresh tree
   needs the default-tier artifacts `build/hello` and `build/vt_gif` because
   `tests/test_images_pty.c:2902` and
   `tests/regression/test_ditherkit_visual_fidelity_capture.py:834` hardcode
   `build/…` while the fast tier builds into `build/fast`; it passes only on
   trees with leftovers. This is library-side backlog, not a turbo defect.
3. **Hosted Windows probe not run.** The hosted Windows ConPTY visual probe
   (`check-hosted-visual-windows`, documented in timui.h `docs/timui.1.md`)
   remains documented-not-run: no Windows host was provided for this
   qualification. All evidence here is macOS host (darwin/aarch64) plus
   headless Chromium.
4. **Sanitizer and native PTY lanes not rerun here.** `make check-app-san` and
   the real-PTY application suites are unchanged-evidence from the export
   base; this S6 pass covered the web/browser and Node gates, which the split
   plan listed as "moved but not yet run in the turbo repository".

## Reproduction

```sh
nix develop -c make www-turbo-single www-turbo-single-debug
nix develop -c make check-turbo-c-web-js
nix develop -c env TURBO_BROWSER_SUITE=editing node tests/test_turbo_browser.mjs      # and: native qualification settings single ui
```
