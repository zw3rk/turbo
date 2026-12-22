// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
//
// Production-CSP browser regression test for the CABOL browser worker
// (F1 C-1/M-3): serves the staged cabol.dev deploy tree
// (cabol/site/deploy/public/turbo/, or the freshly built
// cabol_browser_worker.bc.js when nothing is staged yet) under the
// EXACT HTTP Content-Security-Policy header extracted from
// cabol/site/deploy/worker.js, then drives a real headless-Chrome Web
// Worker through ping + compile for every shipped sample in all 13
// languages (checked and unchecked, each language on a FRESH worker so
// first-compile failures such as the obj-uplC `auction` BE-INTERNAL
// cannot hide behind a warm worker).
//
// Asserts: zero EvalError/CSP console or worker errors; every valid
// sample compiles live (ok=true, uplc present, no BE-INTERNAL);
// deliberately broken CABOL/LamAda/SPADA/Obj-uplC/Karda sources fail
// with a real located diagnostic (the worker-level form of exit 1);
// and a recompile after an edit succeeds (second F9).
//
// Run (Playwright/Chromium come from the turbo nix shell):
//   nix develop -c node tests/test_worker_csp_browser.mjs
// Exits non-zero on any failure; prints one PASS/FAIL line per check.

import assert from "node:assert/strict";
import { createServer } from "node:http";
import { existsSync } from "node:fs";
import { readFile, stat } from "node:fs/promises";
import { createRequire } from "node:module";
import { extname, join, resolve } from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";
import { SAMPLE_SOURCES, CANON_VESTING_SOURCES } from "../web/cabol_tools.js";

const turboRoot = resolve(fileURLToPath(new URL("..", import.meta.url)));
const cabolRoot = resolve(turboRoot, "..", "cabol");

// --- exact production CSP, parsed out of cabol/site/deploy/worker.js ---
const workerJs = await readFile(join(cabolRoot, "site/deploy/worker.js"), "utf8");
const cspBlock = workerJs.match(/const CSP = \[([\s\S]*?)\]\.join/);
assert.ok(cspBlock, "worker.js CSP block not found");
const CSP = [...cspBlock[1].matchAll(/"([^"]+)"/g)].map(m => m[1]).join("; ");
assert.match(CSP, /'wasm-unsafe-eval'/);
assert.doesNotMatch(CSP.split("script-src")[1].split(";")[0], /'unsafe-eval'/,
  "production script-src must not allow 'unsafe-eval'");

// --- staged tree (preferred) or freshly built bundle (fallback) ---
const stagedTurbo = join(cabolRoot, "site/deploy/public/turbo");
const stagedBundle = join(stagedTurbo, "cabol_browser_worker.bc.js");
const builtBundle = process.env.CABOL_BROWSER_BUNDLE ||
  [join(cabolRoot, "_build/default/src/wasm/cabol_browser_worker.bc.js"),
   join(cabolRoot, "_build/browser/src/wasm/cabol_browser_worker.bc.js")]
    .find(p => existsSync(p));
const useStaged = existsSync(stagedBundle);
const bundlePath = useStaged ? stagedBundle : builtBundle;
assert.ok(bundlePath && existsSync(bundlePath),
  "cabol_browser_worker.bc.js not found (build it: nix develop .#wasm -c dune build --profile=browser -j 1 src/wasm/cabol_browser_worker.bc.js)");
console.log(`bundle: ${bundlePath} (${useStaged ? "staged deploy tree" : "fresh _build bundle"})`);
console.log(`CSP: ${CSP}`);

const MIME = { ".js": "application/javascript; charset=utf-8", ".mjs": "application/javascript; charset=utf-8",
  ".wasm": "application/wasm", ".html": "text/html; charset=utf-8", ".css": "text/css; charset=utf-8",
  ".svg": "image/svg+xml", ".png": "image/png", ".json": "application/json; charset=utf-8" };

const HARNESS = `<!doctype html><html><head><meta charset="utf-8"></head><body><script>
window.__pageErrors = [];
window.addEventListener('error', e => window.__pageErrors.push(String(e.message || 'page error')));
function rpc(worker, method, params, timeoutMs = 180000) {
  const id = Math.floor(Math.random() * 1e9) + 1;
  return new Promise((resolve, reject) => {
    const timer = setTimeout(() => { cleanup(); reject(new Error(method + ' timed out')); }, timeoutMs);
    const cleanup = () => { clearTimeout(timer); worker.removeEventListener('message', onMsg); };
    const onMsg = (e) => {
      let r; try { r = JSON.parse(e.data); } catch { return; }
      if (r.id !== id) return;
      cleanup(); resolve(r);
    };
    worker.addEventListener('message', onMsg);
    worker.postMessage(JSON.stringify({ id, method, params }));
  });
}
function summarize(r) {
  const diags = Array.isArray(r.diagnostics) ? r.diagnostics : [];
  return {
    ok: r.ok === true,
    hasUplc: typeof r.uplc === 'string' && r.uplc.length > 0,
    flatBytes: r.flatBytes ?? r.flat ?? null,
    beInternal: diags.length > 0 && diags.every(d => d && d.code === 'BE-INTERNAL'),
    errorCodes: diags.filter(d => d && d.severity === 'error').map(d => d.code),
    hasLocatedError: diags.some(d => d && d.severity === 'error' && d.loc != null),
  };
}
// jobs: [{label, lang, steps: [{kind:'compile'|'broken', template, source, unchecked}]}]
// One FRESH worker per job (per language): ping handshake first (like
// the Turbo bridge), then every step as a first-class compile.
window.__runJobs = async (jobs, workerUrl) => {
  const out = { jobs: [], workerErrors: [] };
  for (const job of jobs) {
    const rec = { label: job.label, steps: [] };
    const w = new Worker(workerUrl);
    w.addEventListener('error', e => out.workerErrors.push(String(e.message || 'worker error')));
    try {
      const ping = await rpc(w, 'ping', {});
      rec.pingOk = ping.ok === true;
      for (const step of job.steps) {
        const r = await rpc(w, 'compile', {
          // Genuine unchecked: the engine's canonical form is the
          // string list ["all"] (--unchecked=all). A bare boolean
          // true was silently dropped by str_list_field and the
          // "unchecked" cases compiled as checked (same Flat bytes).
          lang: step.lang, source: step.source, optLevel: 3,
          unchecked: step.unchecked ? ["all"] : [],
        });
        rec.steps.push({ name: step.name, kind: step.kind, ...summarize(r) });
      }
    } catch (err) {
      rec.fatal = String(err && err.stack || err);
    } finally {
      w.terminate();
    }
    out.jobs.push(rec);
  }
  out.pageErrors = window.__pageErrors;
  return out;
};
</script></body></html>`;

const server = createServer(async (req, res) => {
  res.setHeader("Content-Security-Policy", CSP);
  const url = new URL(req.url, "http://127.0.0.1");
  try {
    if (url.pathname === "/favicon.ico") { res.statusCode = 204; return res.end(); }
    if (url.pathname === "/csp-harness.html") {
      res.setHeader("Content-Type", "text/html; charset=utf-8");
      return res.end(HARNESS);
    }
    if (url.pathname === "/cabol_browser_worker.bc.js") {
      res.setHeader("Content-Type", "application/javascript; charset=utf-8");
      return res.end(await readFile(bundlePath));
    }
    if (useStaged && url.pathname.startsWith("/turbo/")) {
      const rel = url.pathname.slice("/turbo/".length);
      const file = join(stagedTurbo, rel);
      if (file.startsWith(stagedTurbo) && existsSync(file) && (await stat(file)).isFile()) {
        res.setHeader("Content-Type", MIME[extname(file)] || "application/octet-stream");
        return res.end(await readFile(file));
      }
    }
    res.statusCode = 404; res.end("not found");
  } catch (err) { res.statusCode = 500; res.end(String(err)); }
});
await new Promise(r => server.listen(0, "127.0.0.1", r));
const port = server.address().port;
const base = `http://127.0.0.1:${port}`;
console.log(`serving ${base} (CSP header on every response)`);

// --- jobs: every shipped sample, checked + unchecked, fresh worker per language ---
const BROKEN = {
  cabol: "garbage !!! not cobol",
  lamada: "(module broken (define-validator x",
  spada: "package Broken is\n   function Validate return Boolean is\n   begin\n      return Undefined_Name;\n   end Validate;\nend Broken;\n",
  objuplc: "@validator(spending) Broken\n@implementation Broken\n- (Bool)validate:(Int)datum {\n  return datum.unknownField;\n}\n@end\n",
  karda: "imports:`PlutusV3;\nbroken: {[x] x + };\n",
};
const jobs = [];
for (const [lang, templates] of Object.entries(SAMPLE_SOURCES)) {
  const steps = [];
  // M-3 regression shape: obj-uplC `auction` must be the FIRST compile
  // on its fresh worker, ahead of every other obj-uplC template.
  const entries = Object.entries(templates).sort(([a], [b]) =>
    lang === "objuplc" ? (a === "auction" ? -1 : b === "auction" ? 1 : 0) : 0);
  for (const [name, source] of entries) {
    for (const unchecked of [false, true]) {
      steps.push({ name: `${name}${unchecked ? "-unchecked" : "-checked"}`, kind: "compile", lang, source, unchecked });
    }
  }
  if (BROKEN[lang]) {
    steps.push({ name: "broken", kind: "broken", lang, source: BROKEN[lang], unchecked: false });
  }
  // M-1 live-engine form: arbitrary garbage must fail with a real
  // located diagnostic (worker-level exit 1), never compile.
  steps.push({ name: "garbage", kind: "broken", lang, source: "garbage words not valid", unchecked: false });
  if (lang === "cabol") {
    // Second F9 after an edit: valid -> broken -> valid again in one worker.
    const vesting = CANON_VESTING_SOURCES.cabol;
    steps.push({ name: "edit-retry", kind: "compile", lang, source: vesting + "\n      * edited comment\n", unchecked: false });
  }
  jobs.push({ label: lang, steps });
}
// M-3 fresh-worker stress: obj-uplC `auction` as the FIRST compile on
// 10 further fresh workers (alternating checked/unchecked), so a
// ~1/15 intermittent first-compile BE-INTERNAL cannot hide.
{
  const auctionSource = SAMPLE_SOURCES.objuplc.auction;
  for (let i = 1; i <= 10; i++) {
    const unchecked = i % 2 === 0;
    jobs.push({
      label: `objuplc-auction-fresh-${i}`,
      steps: [{ name: `auction${unchecked ? "-unchecked" : "-checked"}`, kind: "compile", lang: "objuplc", source: auctionSource, unchecked }],
    });
  }
}
const compileCount = jobs.reduce((n, j) => n + j.steps.filter(s => s.kind === "compile").length, 0);
console.log(`jobs: ${jobs.length} fresh workers, ${compileCount} valid compiles, ${Object.keys(BROKEN).length} broken-source compiles`);

// --- headless Chrome via Playwright (turbo nix shell) ---
async function loadChromium() {
  const require = createRequire(import.meta.url);
  const candidates = process.env.PLAYWRIGHT_MODULE ? [process.env.PLAYWRIGHT_MODULE] : ["playwright", "playwright-core"];
  let lastError;
  for (const cand of candidates) {
    try {
      const path = cand.startsWith("/") ? cand : require.resolve(cand);
      const loaded = await import(pathToFileURL(path).href);
      const api = loaded.chromium?.launch ? loaded : loaded.default;
      if (api?.chromium?.launch) return api.chromium;
      throw new Error(`${cand} does not expose chromium.launch`);
    } catch (e) { lastError = e; }
  }
  throw lastError;
}
const chromium = await loadChromium();
const browser = await chromium.launch({ headless: true, channel: "chromium", timeout: 120000 })
  .catch(() => chromium.launch({ headless: true, timeout: 120000 }));
const consoleErrors = [];
try {
  const page = await browser.newPage();
  page.on("console", msg => { if (msg.type() === "error") consoleErrors.push(msg.text()); });
  page.on("pageerror", err => consoleErrors.push(err.message));
  await page.goto(`${base}/csp-harness.html`);
  const result = await page.evaluate(
    async ([jobsArg, workerUrl]) => await window.__runJobs(jobsArg, workerUrl),
    [jobs, "/cabol_browser_worker.bc.js"]);
  await page.close();

  let failures = 0;
  const check = (name, cond, detail = "") => {
    console.log(`${cond ? "PASS" : "FAIL"} ${name}${cond ? "" : " :: " + detail}`);
    if (!cond) failures++;
  };
  const allErrors = [...(result.workerErrors || []), ...(result.pageErrors || []), ...consoleErrors];
  check("zero EvalError/CSP/worker errors under production CSP",
    !allErrors.some(t => /EvalError|unsafe-eval|Content Security Policy|Refused to execute|Illegal invocation/i.test(t)),
    JSON.stringify(allErrors).slice(0, 500));
  let validTotal = 0;
  for (const job of result.jobs) {
    check(`${job.label}: ping ok on fresh worker`, job.pingOk === true && !job.fatal, String(job.fatal || ""));
    for (const step of job.steps) {
      if (step.kind === "compile") {
        validTotal++;
        check(`${job.label}/${step.name}: live compile ok, 0 BE-INTERNAL`,
          step.ok === true && step.hasUplc && !step.beInternal,
          JSON.stringify(step).slice(0, 300));
      } else {
        check(`${job.label}/${step.name}: exit-1 form (ok=false, located error, not BE-INTERNAL)`,
          step.ok === false && step.hasLocatedError && step.errorCodes.length > 0 && !step.beInternal,
          JSON.stringify(step).slice(0, 300));
      }
    }
  }
  // obj-uplC auction first-compile regression (M-3), explicitly:
  const auctionSteps = (result.jobs.find(j => j.label === "objuplc")?.steps || [])
    .filter(s => s.name.startsWith("auction"));
  check("objuplc/auction: first compile on fresh worker passes (checked + unchecked)",
    auctionSteps.length === 2 && auctionSteps.every(s => s.ok && !s.beInternal),
    JSON.stringify(auctionSteps).slice(0, 300));
  // Genuine unchecked: --unchecked=all changes the emitted program
  // (checked auction Flat 1918 B vs unchecked 1466 B measured); equal
  // Flat bytes would mean the unchecked flag was dropped again.
  const auctionChecked = auctionSteps.find(s => s.name.endsWith("-checked"));
  const auctionUnchecked = auctionSteps.find(s => s.name.endsWith("-unchecked"));
  check("objuplc/auction: unchecked genuinely differs from checked (Flat bytes)",
    !!auctionChecked && !!auctionUnchecked
      && auctionChecked.flatBytes !== auctionUnchecked.flatBytes
      && auctionChecked.flatBytes > 0 && auctionUnchecked.flatBytes > 0,
    JSON.stringify({ checked: auctionChecked?.flatBytes, unchecked: auctionUnchecked?.flatBytes }));
  // M-3 stress: 10 further fresh workers, auction first-compile each.
  const stressJobs = result.jobs.filter(j => j.label.startsWith("objuplc-auction-fresh-"));
  const stressSteps = stressJobs.flatMap(j => (j.steps || []).map(s => ({ job: j.label, ...s })));
  check("objuplc/auction: 10x fresh-worker first-compiles pass, 0 BE-INTERNAL",
    stressJobs.length === 10 && stressSteps.length === 10
      && stressJobs.every(j => j.pingOk === true && !j.fatal)
      && stressSteps.every(s => s.ok && s.hasUplc && !s.beInternal),
    JSON.stringify(stressSteps).slice(0, 500));
  console.log(failures === 0
    ? `\nALL PASS: ${validTotal}/${validTotal} fresh-worker compiles, 0 BE-INTERNAL, 0 EvalError`
    : `\n${failures} FAILURE(S)`);
  if (failures > 0) process.exitCode = 1;
} finally {
  await browser.close().catch(() => {});
  server.close();
}
