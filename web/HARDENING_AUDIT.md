<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. -->

# turbo.cabol.dev hardening audit (Lane G1)

Scope: `web/` shell, `web/runtime/` binding surfaces, `web/index.html`
CSP, the CABOL browser-engine bridge/tools host, bundle zip
import/export, and the CIP-30 + kalxas.rest submit path. Every finding
below names the file(s) changed and the test that pins it. Verified
line-by-line against the pre-change tree at `d07e08d`.

## 1. `?engine=` worker-URL override allowed arbitrary code load — FIXED

- **Before:** `defaultWorkerUrl()` returned any `?engine=` /
  `CABOL_ENGINE_URL` value verbatim, and the bridge constructor used
  any `workerUrl` verbatim. `?engine=https://evil/x.js`, `//evil/x`,
  `data:…`, `javascript:…`, backslash and traversal shapes all spawned
  as Workers.
- **Fix:** `web/security.js` `isSafeSameOriginRelativeUrl()` is the
  single allowlist: plain relative references only (`./x.js`, `x.js`,
  `workers/x.js`), rejecting schemes, `//`, leading `/`, backslashes,
  whitespace/control characters, `#`, %-encoded traversal and any
  `..` segment. `web/cabol_engine_bridge.js` applies it in
  `defaultWorkerUrl()`, `sanitizeWorkerUrl()` and the constructor
  (unsafe values are dropped to the bundled default and recorded as
  `rejectedWorkerUrl`); `web/cabol_tools.js` re-exports the helpers
  and passes `workerUrl` through the same gate.
- **Tests:** `tests/test_turbo_hardening.mjs` (URL matrix,
  `defaultWorkerUrl`, constructor rejection),
  `tests/test_turbo_cabol_tools.mjs` (re-export surface).

## 2. No Content-Security-Policy on the served page — FIXED

- **Before:** `web/index.html` had no CSP; any future markup sink
  would execute with full page privileges, and `connect-src` was
  unbounded.
- **Fix:** strict meta CSP in `web/index.html`: `default-src 'self'`,
  `script-src 'self' 'wasm-unsafe-eval'` (no inline script on the
  served page; `wasm-unsafe-eval` is the narrow CSP3 allowance
  Chromium requires for `WebAssembly.instantiate`, verified against
  the browser suite — plain `'unsafe-eval'` is *not* granted),
  `worker-src 'self' blob:` (emcc/CABOL workers), `connect-src 'self'`
  plus exactly the four `*.kalxas.rest` submit hosts, `object-src
  'none'`, `base-uri 'self'`, `form-action 'self'`, `style-src 'self'
  'unsafe-inline'` (the runtime injects a `<style>` element and sets
  style properties). The static `cabol.dev` link gained
  `rel="noopener noreferrer"`.
- **Standalone caveat:** `tools/build_turbo_single.py` inlines
  scripts/styles by design, so it now strips the CSP meta from the
  single-file artifact instead of weakening the served policy. The
  served page and the standalone artifact therefore carry exactly the
  policy each can honour.
- **Tests:** hardening sink scan asserts CSP presence and that
  `script-src` never gains `'unsafe-inline'`; `make
  check-turbo-c-web` (browser suites) exercises the page under CSP.

## 3. XSS / markup sinks — audited, none present, now pinned by test

- **Audit:** no `innerHTML`, `insertAdjacentHTML`, `outerHTML`,
  `document.write` or bare `eval()` anywhere in `web/*.js` or
  `web/index.html`. `web/terminal.js` renders status via
  `textContent`/`replaceChildren` + `createElement`; diagnostics,
  filenames and UPLC text flow into the C canvas/tool log as text.
  The one anchor opener (`web/runtime/links.js`, vendored) accepts
  only absolute `http:`/`https:` URLs and sets
  `rel="noopener noreferrer"`; app bindings (`web/links.js`,
  `web/render.js`, `web/input.js`) add no sinks.
- **Fix:** added `escapeHtml()` to `web/security.js` as the sanctioned
  primitive for any future markup sink, and a source-scan regression
  test that fails if an HTML sink or bare `eval(` appears in `web/`.
- **Tests:** `tests/test_turbo_hardening.mjs` sink scan +
  `escapeHtml` exact-output cases.

## 4. `turbo://open` intent parsing — FIXED (JS side)

- **Before:** the C handoff parser (`borland_sample_handoff.h`) is
  strict, but the JS shell had no parser at all — a future consumer
  of `turbo://` URLs would have parsed ad hoc.
- **Fix:** `parseTurboOpenUrl()` in `web/security.js`: exact
  `turbo://open` shape, allowlisted params only
  (`lang,file,bundle,line,col,mode,bp`), bare filename whose extension
  matches the language, bounded integers, no whitespace/control/
  backslash/fragment/credentials. Throws on anything else.
  `validateBundleManifest()` reuses it for manifest `handoff.protocol`.
- **Tests:** hardening `turbo://` matrix (valid record + 14 abuse
  shapes).

## 5. Bundle `.zip` import/export — FIXED (import added, export guarded)

- **Before:** export existed (`zipStore`) with unsanitised entry
  names; there was no import path in `web/` at all, so an import
  feature built naively on a generic unzipper would inherit
  zip-slip, zip-bomb and manifest-confusion risk.
- **Fix (export):** `zipStore()` now runs every entry name through
  `validateBundleEntryName()` and writes the normalised name;
  `slugOf()` also splits on backslashes.
- **Fix (import):** `parseBundleZip()` in `web/cabol_bundle.js`
  parses the central directory itself and fails closed:
  - archive ≤ 4 MiB, ≤ 16 entries, ≤ 2 MiB/entry and ≤ 4 MiB total
    uncompressed — all checked from declared sizes *before* inflation,
    and again during streaming inflation (`DecompressionStream`
    output is capped as it arrives);
  - names: no absolute paths, drive letters, backslashes, colons,
    NUL/control bytes, empty segments or `..` (raw or %-encoded);
    duplicates and case-colliding normalised names rejected;
    encrypted, zip64, multi-disk and non-store/deflate methods
    rejected; local/central name and method must agree;
  - CRC-32 and uncompressed length verified per entry;
  - `manifest.json` required, ≤ 256 KiB, parsed and structurally
    validated by `validateBundleManifest()` (exact `format`,
    generator/contract/compiler types, `PlutusScriptV3`, PV11,
    artifact paths as bare filenames with 64-hex sha256 and bounded
    byte counts, metrics integers, optional `turbo-bundle/1` handoff
    re-validated through `parseTurboOpenUrl()`); artifact byte
    counts and sha256 digests are then verified against the actual
    entry bytes.
  - The titlebar **Import .zip** control in `web/terminal.js` writes
    only flat validated entries into `/workspace/<basename>` and
    reports rejections as text.
- **Tests:** hardening zip suite (round-trip, slip/drive/absolute/
  backslash/encoded names, duplicates/collisions, count/size/total
  bounds, bad-JSON/wrong-type/hash/byte-mismatch manifests),
  `tests/test_turbo_cabol_bundle.mjs` export-guard cases.

## 6. WASM worker resilience — FIXED

- **Before:** a wedged/OOM worker was cached as permanently
  unavailable (`available=false` forever), pending timers were not
  cleared on failure, direct-engine calls had no timeout, and
  `messageerror` was unhandled — a hang or silent drop with no
  recovery short of reload.
- **Fix (`web/cabol_engine_bridge.js`):**
  - every RPC is bounded (worker requests via `timeoutMs`, direct
    engine calls via the new `_withTimeout` race; both clamped by
    `boundedTimeout`);
  - `error` and `messageerror` mark the engine unavailable, reject
    all pending RPCs and clear their timers;
  - new `restart()` (Restart engine): rejects pending RPCs with an
    actionable message, terminates a bridge-owned worker, resets
    probe state, and re-pings on the next request. Injected workers
    are kept and re-probed (single listener set preserved).
  - Exposed as `host.restartEngine()` in `web/cabol_tools.js` and
    wired to the titlebar **Restart engine** button in
    `web/terminal.js`.
  - `messageerror` registration is guarded so exotic worker surfaces
    without it keep working (caught by the existing mock-Worker
    tests).
- **Tests:** hardening worker suite (crash → pending rejects →
  restart recovers; hang → bounded timeout → restart recovers;
  `messageerror` note; direct-engine hang bound; tool-host helper),
  existing `tests/test_turbo_cabol_tools.mjs` timeout/bridge tests.

## 7. 4-network kalxas.rest submit — ADDED, fail-closed

- **Before:** no wallet/submit code in `web/` (only the prototype
  drawer's proposed `kalxas.dev` pattern in the cabol scratch site).
- **Fix (`web/kalxas_submit.js`, panel in `web/index.html` +
  `web/terminal.js`):**
  - Networks are a fixed table: mainnet (networkId 1, magic
    764824073), preprod (0, 1), preview (0, 2), musashi (0, **164**).
    Submit endpoints are constructed, never taken from input:
    `https://{mainnet,preprod,preview,musashi}.kalxas.rest/api/v0/tx/submit`.
    `validateKalxasSubmitUrl()` additionally rejects http, non-443
    ports, credentials, query/fragment, wrong paths and any host
    outside the allowlist (including lookalike suffix hosts).
  - Before signing, the wallet's `getNetworkId()` must match the
    selected network and, when exposed, `getNetworkMagic()` must
    match (Musashi 164) — mismatches throw before any `signTx`.
  - Signing requires the `confirm` callback (fail-closed when
    absent); declining signs nothing. Mainnet requires a second
    confirmation (`MAINNET_CONFIRM_TEXT`, prominent REAL ADA
    guardrail) before `signTx` is called.
  - Transport is `POST application/cbor` of the signed bytes (or
    wallet `submitTx` when selected). HTTP 404/503 (“submit route
    not deployed”), other HTTP failures, network errors and wallet
    rejections resolve to structured `{ok:false,…}` results with
    “nothing was submitted” wording — the page never crashes on an
    un-deployed endpoint.
- **Tests:** hardening kalxas suite (allowlist matrix incl. Musashi
  164, musashi happy path, mainnet double-confirm + guardrail
  decline, declined/missing confirm, networkId/magic mismatch,
  404/503/network/wallet graceful failures, evil/cross-network
  endpoint and bad-hex refusals).

## 8. UI alignment bug — FIXED

- **Before:** `syncBrands()` in `web/terminal.js` registered a new
  `#bundle-export` click listener on every call (boot + every brand
  switch), on top of the boot registration — repeat bundle downloads.
- **Fix:** `syncBrands()` is now pure state sync; the single boot
  listener remains.
- **Audited, no change:** Borland Box `web/favicon.svg` (Cobalt box,
  yellow double-line monogram) is intact; Cobalt/Amber/Emerald +
  CRT scanlines (`Alt-O`), `Alt-Shift-O` Outline and `Alt-U` UPLC
  Inspector with `.uplc.map` sync are C-side features already covered
  by `check-borland-sample-uplc-inspector`; Window-menu checkmark
  alignment is likewise C-side and covered by the native suites.
  `web/settings.js` endpoint/theme validation and
  `web/cabol_workspace.js` path caps (`snapshotPath`) showed no JS
  sink or traversal hole; Ed endpoint strings are persisted to the
  virtual FS only and never opened as URLs by the shell.

## 9. Full-crypto engine refresh

- `www/turbo` rebuilt with
  `CABOL_WASM_WORKER=/Users/angerman/Projects/zw3rk/cabol/_build/default/src/wasm/cabol_browser_worker.bc.js`
  (4,801,378 bytes, embedded `cabol_crypto.wasm`); the served copy is
  byte-identical to the source bundle.
- `tests/test_cabol_live_engine.mjs` now also verifies, through
  `web/cabol_tools.js`, PasCard PV11 crypto programs end-to-end:
  `Sha256`/`Blake2b_256`, `VerifyEd25519` /
  `VerifyEcdsaSecp256k1` / `VerifySchnorrSecp256k1`, and BLS12-381
  G1/G2 hash-to-group, compress/uncompress, add/neg/scalar-mul,
  Miller loop, `mulMlResult` and final-verify — each must compile
  (UPLC names the builtin), evaluate to ACCEPT, and report live
  metrics (`estimate=0`). The canonical cabol bundle path was added
  to the test's candidate list so plain
  `node tests/test_cabol_live_engine.mjs` finds it without env vars.

## Verification summary

- `node --test tests/test_turbo_hardening.mjs` — 22 tests.
- `tests/test_turbo_cabol_bundle.mjs` +
  `tests/test_turbo_cabol_tools.mjs` — hardening cases appended.
- `tests/test_cabol_live_engine.mjs` — 5 languages ×
  compile/run/check/test plus 3 PV11 crypto programs.
- `make check-turbo-c-web-js`, `make check`, `make check-www-sync`,
  `node --check` over every `web/*.js` / `web/runtime/*.js`, and the
  `check-turbo-c-web` browser qualification (availability reported
  exactly in the lane report).
