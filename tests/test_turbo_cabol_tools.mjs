/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */

import assert from "node:assert/strict";
import { createHash } from "node:crypto";
import test from "node:test";
import {
  CANON_VESTING_SOURCES, CabolEngineBridge, compileModel, createCabolToolHost,
  defaultWorkerUrl, fallbackErrors, formatEngineDiagnostics, isSafeSameOriginRelativeUrl, langOfRequest, lexicalErrors, metricsFor,
  pollToolRequest, runModel, SAMPLE_SOURCES, sanitizeWorkerUrl, seedSourceFor, SHOOTOUT_METRICS, TOOL_LANGS,
  uplcFor,
} from "../www/turbo/cabol_tools.js";

class FakeFS {
  files = new Map();
  constructor(seed = {}) { for (const [k, v] of Object.entries(seed)) this.files.set(k, v); }
  readFile(path) {
    if (!this.files.has(path)) { const e = new Error(`ENOENT ${path}`); e.code = "ENOENT"; throw e; }
    return this.files.get(path);
  }
  writeFile(path, data) { this.files.set(path, String(data)); }
}

function fakeModule() {
  const results = [];
  const metrics = [];
  const heap = new Uint32Array(64);
  return {
    results, metrics, heap,
    stringToNewUTF8: text => text,
    _free: () => {},
    _malloc: () => 40,
    _turbo_c_tool_result: (handle, id, code, ptr) => { results.push({ handle, id, code, text: ptr }); return 0; },
    _turbo_c_set_metrics: (handle, flat, cpu, mem, estimate) => { metrics.push({ flat, cpu, mem, estimate }); },
    _turbo_c_get_breakpoints: (handle, ptr, cap) => {
      heap.set([3, 7].slice(0, cap), ptr / 4);
      return 2;
    },
  };
}

test("metrics: pristine vesting is measured, edits are labelled estimates", () => {
  const source = CANON_VESTING_SOURCES.cabol;
  const pristine = metricsFor({ lang: "cabol", template: "vesting", source, mode: "checked" });
  assert.equal(pristine.estimate, false);
  assert.equal(pristine.flat, 266);
  assert.equal(pristine.cpu, 6027446);
  const u = uplcFor({ lang: "cabol", template: "vesting", source, mode: "checked" });
  assert.equal(u.provenance, "reference-build");
  assert.equal(u.deployable, true);
  assert.equal(createHash("sha256").update(u.text).digest("hex"), u.refSha256);
  const edited = metricsFor({ lang: "cabol", template: "vesting", source: source + "X", mode: "checked" });
  assert.equal(edited.estimate, true);
  const outline = uplcFor({ lang: "cabol", template: "vesting", source: source + "X", mode: "checked" });
  assert.equal(outline.provenance, "browser-preview");
  assert.equal(outline.deployable, false);
  const arrayLang = metricsFor({ lang: "karda", template: "escrow", source: "x", mode: "unchecked" });
  assert.equal(arrayLang.estimate, true);
  assert.ok(arrayLang.flat > 0 && arrayLang.cpu > 0);
});

test("13 editions: TOOL_LANGS, vesting canon and sample templates for uplc/cardaql/spada/forthano/lamada/linada/adatalk/objuplc", () => {
  assert.deepEqual(Object.keys(TOOL_LANGS).sort(),
    ["adabasic", "adatalk", "cabol", "cardalog", "cardaql", "forthano", "karda", "lamada", "linada", "objuplc", "pascard", "spada", "uplc"]);
  assert.deepEqual(TOOL_LANGS.uplc, { cli: "uplcc", ext: ".upc", edition: "TurboUplC" });
  assert.deepEqual(TOOL_LANGS.cardaql, { cli: "cardaql", ext: ".upql", edition: "TurboCardaQL" });
  assert.deepEqual(TOOL_LANGS.spada, { cli: "spada", ext: ".ada", edition: "TurboSPADA" });
  assert.equal(langOfRequest({ cli: "spada", file: "/workspace/vesting.ada" }), "spada");
  assert.equal(langOfRequest({ file: "/workspace/vesting.ada" }), "spada");
  assert.ok(CANON_VESTING_SOURCES.spada.includes("package Vesting is"));
  assert.ok(CANON_VESTING_SOURCES.spada.includes("Validator_Entry => (Purpose => Spending)"));
  for (const name of ["vesting", "escrow", "minting"])
    assert.ok(SAMPLE_SOURCES.spada[name].length > 0, `spada ${name}`);
  const spadaMade = compileModel(
    { cli: "spada", verb: "compile", argv: ["spada", "compile", "/workspace/vesting.ada"], file: "/workspace/vesting.ada" },
    CANON_VESTING_SOURCES.spada);
  assert.equal(spadaMade.ok, true);
  assert.equal(spadaMade.lang, "spada");
  assert.ok(spadaMade.out.endsWith(".uplc"));
  assert.deepEqual(TOOL_LANGS.forthano, { cli: "forthano", ext: ".4th", edition: "TurboForthano" });
  assert.deepEqual(TOOL_LANGS.lamada, { cli: "lamada", ext: ".lama", edition: "TurboLamAda" });
  assert.deepEqual(TOOL_LANGS.linada, { cli: "linada", ext: ".lina", edition: "TurboLinAda" });
  assert.deepEqual(TOOL_LANGS.adatalk, { cli: "adatalk", ext: ".atalk", edition: "TurboAdaTalk" });
  assert.deepEqual(TOOL_LANGS.objuplc, { cli: "objuplc", ext: ".m", edition: "TurboObjUplC", color: "#ff4d6d" });
  const NEW5 = [
    ["forthano", ".4th", "RECORD VESTING-DATUM", "ENTRY SPENDING VALIDATE"],
    ["lamada", ".lama", "(define-validator vesting spending", "define-record vesting-datum"],
    ["linada", ".lina", "validator Vesting", "starts_strictly_after"],
    ["adatalk", ".atalk", "Validator subclass: Vesting [", "startsStrictlyAfter"],
    ["objuplc", ".m", "@record VestingDatum", "validityStartsAfter"],
  ];
  for (const [lang, ext, needle1, needle2] of NEW5) {
    assert.equal(langOfRequest({ cli: lang, file: `/workspace/vesting${ext}` }), lang);
    assert.equal(langOfRequest({ file: `/workspace/vesting${ext}` }), lang);
    assert.ok(CANON_VESTING_SOURCES[lang].includes(needle1), `${lang} vesting needle1`);
    assert.ok(CANON_VESTING_SOURCES[lang].includes(needle2), `${lang} vesting needle2`);
    for (const name of ["vesting", "escrow", "minting"])
      assert.ok(SAMPLE_SOURCES[lang][name].length > 0, `${lang} ${name}`);
    const made = compileModel(
      { cli: lang, verb: "compile", argv: [lang, "compile", `/workspace/vesting${ext}`], file: `/workspace/vesting${ext}` },
      CANON_VESTING_SOURCES[lang]);
    assert.equal(made.ok, true, lang);
    assert.equal(made.lang, lang);
    assert.ok(made.out.endsWith(".uplc"), lang);
    const pristine = metricsFor({ lang, template: "vesting", source: CANON_VESTING_SOURCES[lang], mode: "checked" });
    // Real pinned-pluc shootout rows for the new four (synced with cabol.dev).
    assert.equal(pristine.estimate, false, lang);
    assert.equal(pristine.flat, SHOOTOUT_METRICS[lang].vesting.flat, lang);
    assert.equal(pristine.fee, SHOOTOUT_METRICS[lang].vesting.fee, lang);
    assert.ok(!(pristine.flat === 266 && pristine.cpu === 6027446 && pristine.mem === 25856), lang);
    const unmeasured = metricsFor({ lang, template: "auction", source: "x", mode: "checked" });
    assert.equal(unmeasured.estimate, true, `${lang} auction`);
    // Auction now has a measured shootout row; a non-pristine buffer scales from it.
    assert.equal(unmeasured.basis, "estimate · edited buffer", `${lang} auction`);
  }
  assert.equal(langOfRequest({ cli: "uplcc", file: "/workspace/new.upc" }), "uplc");
  assert.equal(langOfRequest({ cli: "cardaql", file: "/workspace/new.upql" }), "cardaql");
  assert.equal(langOfRequest({ file: "/workspace/new.upc" }), "uplc");
  assert.equal(langOfRequest({ file: "/workspace/new.upql" }), "cardaql");
  const upc = CANON_VESTING_SOURCES.uplc;
  assert.ok(upc.includes("[[plutus::validator(spending)]]"));
  assert.ok(upc.includes("bytes28_t") || upc.includes("pkh_t"));
  assert.ok(upc.includes("plutus_starts_after"));
  // G14: strict shootout canon (starts strictly after deadline), synced with cabol.dev.
  // R2-H2: templates are self-contained — no ledger.uph include (the
  // browser engine has no include search path); helpers are inlined.
  assert.ok(!upc.includes('#include "ledger.uph"'));
  assert.ok(upc.includes("static bool signed_by"));
  assert.ok(upc.includes("plutus_int_t deadline;"));
  assert.ok(upc.includes("plutus_starts_after(ctx, d->deadline)"));
  const upql = CANON_VESTING_SOURCES.cardaql;
  assert.ok(upql.includes("CREATE VALIDATOR"));
  assert.ok(upql.includes("VALIDITY_STARTS_AT_OR_AFTER"));
  assert.ok(upql.includes("deadline INT"));
  assert.ok(upql.includes("VALIDITY_STARTS_AT_OR_AFTER(d.deadline + 1)"));
  for (const lang of ["uplc", "cardaql"]) {
    const pristine = metricsFor({ lang, template: "vesting", source: CANON_VESTING_SOURCES[lang], mode: "checked" });
    assert.equal(pristine.estimate, false, lang);
    const srow2 = SHOOTOUT_METRICS[lang].vesting;
    assert.deepEqual(
      { flat: pristine.flat, cpu: pristine.cpu, mem: pristine.mem, fee: pristine.fee },
      { flat: srow2.flat, cpu: srow2.cpu, mem: srow2.mem, fee: srow2.fee }, lang);
    assert.match(pristine.basis, /shootout/, lang);
    assert.ok(pristine.flat > 0 && pristine.cpu > 0 && pristine.mem > 0, lang);
    const made = compileModel(
      { cli: TOOL_LANGS[lang].cli, verb: "compile", argv: [TOOL_LANGS[lang].cli, "compile", "/workspace/new" + TOOL_LANGS[lang].ext], file: "/workspace/new" + TOOL_LANGS[lang].ext },
      CANON_VESTING_SOURCES[lang]);
    assert.equal(made.ok, true, lang);
    assert.ok(made.out.endsWith(".uplc"), lang);
  }
  for (const name of ["vesting", "escrow", "minting", "auction", "uplcrane"])
    assert.ok(SAMPLE_SOURCES.uplc[name].length > 0, `uplc ${name}`);
  assert.ok(SAMPLE_SOURCES.uplc.uplcrane.includes("uplcrane-v1"));
  assert.ok(SAMPLE_SOURCES.uplc.uplcrane.includes("extern \"raylib\""));
  for (const name of ["vesting", "escrow", "minting", "auction", "sell_nft"])
    assert.ok(SAMPLE_SOURCES.cardaql[name].length > 0, `cardaql ${name}`);
  assert.ok(SAMPLE_SOURCES.cardaql.sell_nft.includes("PAYS_PKH"));
  assert.ok(SAMPLE_SOURCES.cardaql.sell_nft.includes("tx_outputs"));
});

test("compile model: edited buffer gives the estimate success log; empty source errors", () => {
  const made = compileModel(
    { cli: "karda", verb: "compile", argv: ["karda", "compile", "-O3", "/workspace/new.karda", "-o", "/workspace/new.uplc"], file: "/workspace/new.karda", out: "/workspace/new.uplc" },
    "validator: PlutusV3.export[`validator];\n");
  assert.equal(made.ok, true);
  assert.ok(made.log.some(l => l.includes("estimated buffer") || l.includes("estimates")));
  const bad = compileModel({ cli: "karda", verb: "compile", argv: ["karda"], file: "/workspace/new.karda" }, "  \n");
  assert.equal(bad.ok, false);
  assert.ok(bad.log.some(l => l.includes("No .uplc written")));
  const ran = runModel({ file: "/workspace/new.karda" }, made);
  assert.equal(ran.ok, true);
  assert.ok(ran.log.some(l => l.includes("ACCEPT")));
  assert.equal(runModel({ file: "/workspace/new.karda" }, null).ok, false);
});

test("tool host: compile writes .uplc/.uplc.map via FS, sets metrics, delivers result", async () => {
  const fs = new FakeFS({ "/workspace/new.karda": "validator: PlutusV3.export[`validator];\n" });
  const mod = fakeModule();
  const host = createCabolToolHost({ FS: fs, module: mod, handle: 77 });
  const handled = await host.handleRequest(JSON.stringify({
    id: 5, cli: "karda", verb: "compile",
    argv: ["karda", "compile", "-O3", "/workspace/new.karda", "-o", "/workspace/new.uplc"],
    file: "/workspace/new.karda", out: "/workspace/new.uplc",
  }));
  assert.equal(handled, true);
  assert.ok(fs.files.get("/workspace/new.uplc").includes("(program 1.1.0"));
  const map = JSON.parse(fs.files.get("/workspace/new.uplc.map"));
  assert.equal(map.version, 3);
  assert.equal(map.sources[0], "new.karda");
  assert.equal(mod.metrics.length, 1);
  assert.equal(mod.metrics[0].estimate, 1);
  assert.equal(mod.results[0].id, 5);
  assert.equal(mod.results[0].code, 0);
  assert.ok(mod.results[0].text.includes("Success: 0 errors"));
});

test("tool host: cost returns parseable metrics; run accepts after compile", async () => {
  const fs = new FakeFS({ "/workspace/vesting.karda": CANON_VESTING_SOURCES.karda });
  const mod = fakeModule();
  const host = createCabolToolHost({ FS: fs, module: mod, handle: 3 });
  await host.handleRequest(JSON.stringify({
    id: 1, cli: "karda", verb: "compile", argv: ["karda", "compile", "/workspace/vesting.karda", "-o", "/workspace/vesting.uplc"],
    file: "/workspace/vesting.karda", out: "/workspace/vesting.uplc",
  }));
  assert.equal(mod.metrics.at(-1).estimate, 0); // pristine reference build.
  await host.handleRequest(JSON.stringify({
    id: 2, cli: "karda", verb: "cost", argv: ["karda", "cost", "/workspace/vesting.karda"],
    file: "/workspace/vesting.karda", out: null,
  }));
  assert.match(mod.results[1].text, /flat_bytes=~\d+ cpu=~\d+ mem=~\d+/);
  await host.handleRequest(JSON.stringify({
    id: 3, cli: "karda", verb: "run", argv: ["karda", "run", "/workspace/vesting.karda"],
    file: "/workspace/vesting.karda", out: null,
  }));
  assert.equal(mod.results[2].code, 0);
  assert.ok(mod.results[2].text.includes("ACCEPT"));
  await host.handleRequest(JSON.stringify({
    id: 4, cli: "karda", verb: "frobnicate", argv: ["karda"], file: "/workspace/vesting.karda", out: null,
  }));
  assert.equal(mod.results[3].code, 1);
});

// --- Phase B: live engine bridge -----------------------------------------

function mockEngine({ failCompile = false, failInternal = false } = {}) {
  const calls = [];
  return {
    calls,
    compile(lang, source, opts) {
      calls.push({ method: "compile", lang, opts });
      if (failInternal) return { ok: false, diagnostics: [{
        code: "BE-INTERNAL", severity: "error", message: "internal compiler error: unexpected exception during backend compile",
        loc: null, origin: "backend",
      }] };
      if (failCompile) return { ok: false, diagnostics: [{
        code: "E_BAD", severity: "error", message: "bad syntax",
        loc: { file: "bad.cabol", lineStart: 3, lineEnd: 3, columnStart: 7, columnEnd: 9 },
      }] };
      return { ok: true, uplc: "(program 1.1.0 (con unit ()))",
        sourceMap: JSON.stringify({ version: 3, sources: ["live"], names: [], mappings: "" }),
        flatBytes: 42, diagnostics: [] };
    },
    eval(lang, source, opts) {
      calls.push({ method: "eval", lang, opts });
      return { ok: true, verdict: "accept", cpu: 12345, mem: 678,
        trace: "(con unit ())", diagnostics: [] };
    },
    check(lang, source) {
      calls.push({ method: "check", lang });
      if (source.includes("BAD")) return { ok: false, symbols: [], diagnostics: [{
        code: "E_BAD", severity: "error", message: "nope",
        loc: { file: "bad.cabol", lineStart: 2, lineEnd: 2, columnStart: 5, columnEnd: 6 } }] };
      return { ok: true, diagnostics: [], symbols: ["main", "helper"] };
    },
    test(lang, source, opts) {
      calls.push({ method: "test", lang, opts });
      return { ok: true, passed: 2, failed: 0, seed: opts?.seed ?? 42, counterexample: null,
        results: [{ name: "t1", status: "pass" }, { name: "t2", status: "pass", detail: "ok" }] };
    },
    dapStep(req) { calls.push({ method: "dapStep", req }); return { ok: true, session: 9, stopped: true }; },
  };
}

class FakeWorker {
  constructor() { this.listeners = { message: [], error: [] }; this.sent = []; }
  addEventListener(type, fn) { this.listeners[type].push(fn); }
  postMessage(text) {
    const req = JSON.parse(text); this.sent.push(req);
    let response;
    if (req.method === "ping") response = { id: req.id, ok: true, engine: "cabol-browser-worker",
      languages: ["cabol", "pascard", "adabasic", "cardalog", "karda"] };
    else if (req.method === "compile") response = { id: req.id, ok: true,
      uplc: "(program 1.1.0 (con unit ()))", sourceMap: "{\"version\":3}", flatBytes: 42, diagnostics: [] };
    else if (req.method === "eval") response = { id: req.id, ok: true, verdict: "accept", cpu: 111, mem: 222, trace: "()", diagnostics: [] };
    else response = { id: req.id, ok: true, diagnostics: [] };
    queueMicrotask(() => this.listeners.message.forEach(fn => fn({ data: JSON.stringify(response) })));
  }
  terminate() {}
}

test("fallback: no engine in Node keeps Phase A estimates with a status note", async () => {
  const fs = new FakeFS({ "/workspace/new.karda": "validator: edited;\n" });
  const mod = fakeModule();
  const host = createCabolToolHost({ FS: fs, module: mod, handle: 1 });
  await host.handleRequest(JSON.stringify({
    id: 1, cli: "karda", verb: "compile", argv: ["karda", "compile", "/workspace/new.karda"],
    file: "/workspace/new.karda", out: "/workspace/new.uplc",
  }));
  assert.equal(mod.metrics[0].estimate, 1);
  assert.match(mod.results[0].text, /live CABOL engine unavailable/);
  assert.match(mod.results[0].text, /Success: 0 errors/);
});

test("live direct engine: compile writes real uplc/map, metrics estimate=0, run/check/test/cost live", async () => {
  const engine = mockEngine();
  const fs = new FakeFS({ "/workspace/contract.cabol": "CONTRACT X\n" });
  const mod = fakeModule();
  const host = createCabolToolHost({ FS: fs, module: mod, handle: 2, engine });
  const base = { cli: "cabol", file: "/workspace/contract.cabol", out: "/workspace/contract.uplc" };
  await host.handleRequest(JSON.stringify({ ...base, id: 1, verb: "compile", argv: ["cabol", "compile", "-O3", "/workspace/contract.cabol"] }));
  assert.equal(fs.files.get("/workspace/contract.uplc"), "(program 1.1.0 (con unit ()))");
  assert.equal(JSON.parse(fs.files.get("/workspace/contract.uplc.map")).version, 3);
  assert.deepEqual(mod.metrics.at(-1), { flat: 42, cpu: 12345, mem: 678, estimate: 0 });
  assert.match(mod.results[0].text, /live CABOL engine/);
  assert.equal(mod.results[0].code, 0);
  const compileCall = engine.calls.find(c => c.method === "compile");
  assert.equal(compileCall.lang, "cabol");
  assert.equal(compileCall.opts.optLevel, 3);

  await host.handleRequest(JSON.stringify({ ...base, id: 2, verb: "run", argv: ["cabol", "run", "/workspace/contract.cabol"] }));
  assert.equal(mod.results[1].code, 0);
  assert.match(mod.results[1].text, /ACCEPT/);
  assert.match(mod.results[1].text, /cpu 12,345/);

  await host.handleRequest(JSON.stringify({ ...base, id: 3, verb: "check", argv: ["cabol", "check", "/workspace/contract.cabol"] }));
  assert.equal(mod.results[2].code, 0);
  assert.match(mod.results[2].text, /check: ok/);
  assert.match(mod.results[2].text, /main, helper/);

  await host.handleRequest(JSON.stringify({ ...base, id: 4, verb: "test", argv: ["cabal", "test"],
    cases: 20, seed: 7 }));
  assert.equal(mod.results[3].code, 0);
  assert.match(mod.results[3].text, /2 passed, 0 failed/);
  assert.match(mod.results[3].text, /PASS t1/);

  await host.handleRequest(JSON.stringify({ ...base, id: 5, verb: "cost", argv: ["cabol", "cost", "/workspace/contract.cabol"] }));
  assert.match(mod.results[4].text, /^flat_bytes=42 cpu=12345 mem=678\n$/);
  assert.equal(mod.metrics.at(-1).estimate, 0);

  const dap = await host.dapStep({ op: "init", lang: "cabol", source: "x" });
  assert.equal(dap.session, 9);
});

test("live direct engine: compile failure formats located diagnostics, writes nothing", async () => {
  const fs = new FakeFS({ "/workspace/bad.cabol": "BAD\n" });
  const mod = fakeModule();
  const host = createCabolToolHost({ FS: fs, module: mod, handle: 3, engine: mockEngine({ failCompile: true }) });
  await host.handleRequest(JSON.stringify({
    id: 9, cli: "cabol", verb: "compile", argv: ["cabol", "compile", "/workspace/bad.cabol"],
    file: "/workspace/bad.cabol", out: "/workspace/bad.uplc",
  }));
  assert.equal(mod.results[0].code, 1);
  assert.match(mod.results[0].text, /bad\.cabol:3:7: error \[E_BAD\] bad syntax/);
  assert.equal(fs.files.has("/workspace/bad.uplc"), false);
  // L-4: stale metrics are cleared (zeroed), not left on screen.
  assert.deepEqual(mod.metrics.at(-1), { flat: 0, cpu: 0, mem: 0, estimate: 0 });
});

test("live engine BE-INTERNAL falls back to the measured model with metrics", async () => {
  const { CANON_VESTING_SOURCES } = await import("../web/cabol_tools.js");
  const source = CANON_VESTING_SOURCES.cabol;
  const fs = new FakeFS({ "/workspace/new.cabol": source });
  const mod = fakeModule();
  const host = createCabolToolHost({ FS: fs, module: mod, handle: 3, engine: mockEngine({ failInternal: true }) });
  await host.handleRequest(JSON.stringify({
    id: 11, cli: "cabol", verb: "compile", argv: ["cabol", "compile", "--source-map", "/workspace/new.cabol", "-o", "/workspace/new.uplc"],
    file: "/workspace/new.cabol", out: "/workspace/new.uplc",
  }));
  assert.equal(mod.results[0].code, 0);
  assert.equal(fs.files.has("/workspace/new.uplc"), true);
  assert.ok(mod.metrics.length >= 1 && mod.metrics.at(-1).flat > 0);
});

test("bridge over a mock Worker: ping handshake then correlated RPC", async () => {
  const worker = new FakeWorker();
  const bridge = new CabolEngineBridge({ worker, pingTimeoutMs: 500, timeoutMs: 500 });
  const ping = await bridge.ping();
  assert.equal(ping.ok, true);
  const compiled = await bridge.compile("karda", "src", { optLevel: 3 });
  assert.equal(compiled.ok, true);
  assert.equal(compiled.flatBytes, 42);
  assert.equal(worker.sent[0].method, "ping"); // handshake
  assert.ok(worker.sent.some(r => r.method === "compile"));

  const fs = new FakeFS({ "/workspace/w.karda": "validator: x\n" });
  const mod = fakeModule();
  const host = createCabolToolHost({ FS: fs, module: mod, handle: 4, engineBridge: bridge });
  await host.handleRequest(JSON.stringify({
    id: 1, cli: "karda", verb: "compile", argv: ["karda", "compile", "/workspace/w.karda"],
    file: "/workspace/w.karda", out: "/workspace/w.uplc",
  }));
  assert.equal(mod.metrics.at(-1).estimate, 0);
  assert.equal(mod.metrics.at(-1).flat, 42);
});

test("bridge: silent worker times out bounded and reports unavailable (null, never hangs)", async () => {
  const silent = { postMessage() {}, addEventListener() {} };
  const bridge = new CabolEngineBridge({ worker: silent, pingTimeoutMs: 25, timeoutMs: 25 });
  const started = Date.now();
  const response = await bridge.compile("cabol", "src");
  assert.equal(response, null);
  assert.equal(bridge.isAvailable(), false);
  assert.ok(Date.now() - started < 2000);
});

test("pollToolRequest: an in-flight async request is not re-dispatched per frame", async () => {
  let release;
  const engine = mockEngine();
  engine.compile = () => new Promise(resolve => {
    release = () => resolve({ ok: true, uplc: "(program 1.1.0 (con unit ()))",
      sourceMap: "{}", flatBytes: 7, diagnostics: [] });
  });
  const heap = new Uint8Array(4096);
  const json = JSON.stringify({ id: 11, verb: "compile", cli: "cabol",
    argv: ["cabol", "compile", "/workspace/a.cabol"], file: "/workspace/a.cabol", out: "/workspace/a.uplc" });
  heap.set(new TextEncoder().encode(json), 16);
  let toolRequestCalls = 0;
  const results = [];
  const mod = {
    HEAPU8: heap, stringToNewUTF8: t => t, _free: () => {},
    _turbo_c_tool_request: () => { toolRequestCalls++; return 16; },
    _turbo_c_tool_result: (h, id, code, ptr) => { results.push({ id, code, text: ptr }); return 0; },
    _turbo_c_set_metrics: () => {},
  };
  const host = createCabolToolHost({
    FS: new FakeFS({ "/workspace/a.cabol": "CONTRACT A\n" }), module: mod, handle: 5, engine });
  const first = pollToolRequest(host);
  assert.equal(await pollToolRequest(host), false);
  assert.equal(toolRequestCalls, 1);
  while (typeof release !== "function") await new Promise(r => setTimeout(r, 0));
  release();
  assert.equal(await first, true);
  assert.equal(results.length, 1);
  assert.equal(results[0].id, 11);
});

// --- Hardening: engine URL restriction + restart helper ----------------------

test("hardening: ?engine= override restricted to same-origin relative URLs", () => {
  assert.equal(isSafeSameOriginRelativeUrl("./cabol_browser_worker.bc.js"), true);
  assert.equal(isSafeSameOriginRelativeUrl("https://evil.example/e.js"), false);
  assert.equal(isSafeSameOriginRelativeUrl("//evil.example/e.js"), false);
  assert.equal(isSafeSameOriginRelativeUrl("data:text/javascript,x"), false);
  assert.equal(isSafeSameOriginRelativeUrl("javascript:alert(1)"), false);
  assert.equal(sanitizeWorkerUrl("../escape.js"), null);
  const fallback = defaultWorkerUrl({ location: { search: "?engine=https://evil.example/e.js" } });
  assert.match(fallback, /cabol_browser_worker\.bc\.js$/);
  const host = createCabolToolHost({
    FS: new FakeFS({ "/workspace/a.cabol": "x" }), module: fakeModule(), handle: 1,
    workerUrl: "https://evil.example/e.js",
  });
  assert.equal(host.engineBridge.workerUrl, null);
  assert.equal(host.engineBridge.rejectedWorkerUrl, "https://evil.example/e.js");
});

test("hardening: host.restartEngine resets bridge state for re-probe", async () => {
  const worker = new FakeWorker();
  const bridge = new CabolEngineBridge({ worker, pingTimeoutMs: 200, timeoutMs: 200 });
  const host = createCabolToolHost({
    FS: new FakeFS({ "/workspace/a.cabol": "x" }), module: fakeModule(), handle: 1, engineBridge: bridge,
  });
  assert.equal((await bridge.ping()).ok, true);
  host.restartEngine("hardening test restart");
  assert.equal(bridge.available, null);
  assert.equal((await bridge.ping()).ok, true);
  assert.ok(worker.sent.filter(r => r.method === "ping").length >= 2);
});

// --- G4: honest metrics, never CABOL-substituted "measured" rows -----------

test("G4: no language silently borrows CABOL's vesting numbers as measured", () => {
  const cabolRow = { flat: 266, cpu: 6027446, mem: 25856, fee: 13894 };
  for (const lang of ["uplc", "cardaql", "spada", "forthano", "lamada", "linada", "adatalk", "objuplc"]) {
    const pristine = metricsFor({ lang, template: "vesting", source: CANON_VESTING_SOURCES[lang], mode: "checked" });
    assert.equal(pristine.estimate, false, lang);
    const srow = SHOOTOUT_METRICS[lang].vesting;
    assert.deepEqual(
      { flat: pristine.flat, cpu: pristine.cpu, mem: pristine.mem, fee: pristine.fee },
      { flat: srow.flat, cpu: srow.cpu, mem: srow.mem, fee: srow.fee }, lang);
    assert.match(pristine.basis, /measured · shootout O3/, lang);
    const unc = metricsFor({ lang, template: "vesting", source: CANON_VESTING_SOURCES[lang], mode: "unchecked" });
    assert.equal(unc.estimate, false, `${lang} unchecked`);
    assert.deepEqual(
      { flat: unc.flat, cpu: unc.cpu, mem: unc.mem, fee: unc.fee },
      srow.unchecked, `${lang} unchecked row`);
    assert.match(unc.basis, /measured · shootout O3-unchecked/, `${lang} unchecked basis`);
    assert.ok(!(pristine.flat === cabolRow.flat && pristine.cpu === cabolRow.cpu), lang);
  }
  // SPADA/Forthano/LamAda/LinAda/AdaTalk/Obj-uplC now carry measured auction rows
  // (13x5 shootout); a non-pristine buffer is an honest scaled estimate.
  for (const lang of ["spada", "forthano", "lamada", "linada", "adatalk", "objuplc"]) {
    const auction = metricsFor({ lang, template: "auction", source: "x", mode: "checked" });
    assert.equal(auction.estimate, true, `${lang} auction`);
    assert.equal(auction.basis, "estimate · edited buffer", `${lang} auction`);
    assert.ok(Math.abs(auction.flat - SHOOTOUT_METRICS[lang].auction.flat) < 400, `${lang} auction scale`);
  }
  // Edited uplC vesting scales from its own shootout row, labelled estimate.
  const edited = metricsFor({ lang: "uplc", template: "vesting", source: CANON_VESTING_SOURCES.uplc + "X", mode: "checked" });
  assert.equal(edited.estimate, true);
  assert.equal(edited.basis, "estimate · edited buffer");
  assert.ok(Math.abs(edited.flat - SHOOTOUT_METRICS.uplc.vesting.flat) < 50);
});

// --- G5: Wave P0/P1 diagnostics render help/notes/related ------------------

test("G5: formatEngineDiagnostics renders code, help, notes and related spans", () => {
  const lines = formatEngineDiagnostics({ diagnostics: [{
    code: "TYPE001", severity: "error", message: "operand is alphanumeric", columnBase: 0,
    languageId: "cabol",
    loc: { file: "a.cabol", lineStart: 3, lineEnd: 3, columnStart: 7, columnEnd: 9 },
    notes: ["the operand must be numeric"],
    help: "declare the item with a numeric PIC",
    related: [{ file: "b.cabol", lineStart: 1, lineEnd: 1, columnStart: 2, columnEnd: 4, message: "declared here" }],
  }] }, "a.cabol");
  assert.deepEqual(lines, [
    "a.cabol:3:8: error [TYPE001] operand is alphanumeric",
    "  note: b.cabol:1:3: declared here",
    "  note: the operand must be numeric",
    "  help: declare the item with a numeric PIC",
  ]);
  // Legacy payloads without columnBase keep 1-based columns unchanged.
  const legacy = formatEngineDiagnostics({ diagnostics: [{
    severity: "warning", message: "careful",
    loc: { file: "x.karda", lineStart: 2, columnStart: 5 },
  }] }, "x.karda");
  assert.deepEqual(legacy, ["x.karda:2:5: warning careful"]);
  // No diagnostics at all still yields a single error line.
  assert.deepEqual(formatEngineDiagnostics({}, "x.karda"), ["x.karda: error: request failed"]);
});

// --- G13: escrow/minting deep links seed for all thirteen editions ----------

test("G13: seedSourceFor resolves vesting/escrow/minting/mint_policy for all 13 languages", () => {
  for (const [lang, meta] of Object.entries(TOOL_LANGS)) {
    for (const stem of ["vesting", "escrow", "minting", "mint_policy"]) {
      const seed = seedSourceFor(lang, `${stem}${meta.ext}`);
      assert.ok(seed, `${lang} ${stem}`);
      assert.ok(seed.source.length > 0, `${lang} ${stem}`);
    }
    assert.equal(seedSourceFor(lang, `mint_policy${meta.ext}`).source,
      seedSourceFor(lang, `minting${meta.ext}`).source, `${lang} mint_policy alias`);
    assert.equal(seedSourceFor(lang, `escrow${meta.ext}`).template, "escrow", lang);
    assert.equal(seedSourceFor(lang, "unknown" + meta.ext), null, lang);
  }
  // Obj-uplC additionally seeds treasury_split/auction verbatim.
  assert.equal(seedSourceFor("objuplc", "treasury_split.m").source,
    SAMPLE_SOURCES.objuplc.treasury_split);
  assert.equal(seedSourceFor("objuplc", "auction.m").source,
    SAMPLE_SOURCES.objuplc.auction);
  assert.deepEqual(
    { flat: SHOOTOUT_METRICS.objuplc.vesting.flat, cpu: SHOOTOUT_METRICS.objuplc.vesting.cpu, mem: SHOOTOUT_METRICS.objuplc.vesting.mem, fee: SHOOTOUT_METRICS.objuplc.vesting.fee },
    { flat: 252, cpu: 4597493, mem: 24867, fee: 13030 });
  assert.deepEqual(SHOOTOUT_METRICS.objuplc.auction.unchecked,
    { flat: 1466, cpu: 19404620, mem: 65244, fee: 69932 });
});

// --- M-1: persistent PROTOTYPE fallback visibility + lexical surfacing ----

test("M-1: every no-engine fallback result carries [PROTOTYPE], suffix not duplicated", async () => {
  const fs = new FakeFS({ "/workspace/new.karda": "validator: edited;\n" });
  const mod = fakeModule();
  const host = createCabolToolHost({ FS: fs, module: mod, handle: 1 });
  const req = id => JSON.stringify({
    id, cli: "karda", verb: "compile", argv: ["karda", "compile", "/workspace/new.karda"],
    file: "/workspace/new.karda", out: "/workspace/new.uplc",
  });
  await host.handleRequest(req(1));
  await host.handleRequest(req(2));
  for (const r of mod.results) {
    assert.equal(r.code, 0);
    assert.match(r.text, /\[PROTOTYPE\] live CABOL engine unavailable/);
    assert.equal((r.text.match(/prototype model \(estimates\)/g) || []).length, 1);
    assert.doesNotMatch(r.text, /prototype model \(estimates\).*prototype model \(estimates\)/);
  }
});

test("M-1: BE-INTERNAL fallback reason has no duplicated prototype suffix", async () => {
  const fs = new FakeFS({ "/workspace/new.cabol": CANON_VESTING_SOURCES.cabol });
  const mod = fakeModule();
  const host = createCabolToolHost({ FS: fs, module: mod, handle: 3, engine: mockEngine({ failInternal: true }) });
  const req = id => JSON.stringify({
    id, cli: "cabol", verb: "compile", argv: ["cabol", "compile", "/workspace/new.cabol"],
    file: "/workspace/new.cabol", out: "/workspace/new.uplc",
  });
  await host.handleRequest(req(1));
  await host.handleRequest(req(2));
  for (const r of mod.results) {
    assert.equal(r.code, 0);
    assert.match(r.text, /\[PROTOTYPE\].*BE-INTERNAL/);
    assert.equal((r.text.match(/prototype model \(estimates\)/g) || []).length, 1);
  }
});

test("M-1: broken source with no live engine exits 1 (never quiet exit 0) and clears metrics", async () => {
  const fs = new FakeFS({ "/workspace/bad.lam": "(module vesting\n" });
  const mod = fakeModule();
  const host = createCabolToolHost({ FS: fs, module: mod, handle: 1 });
  await host.handleRequest(JSON.stringify({
    id: 1, cli: "lamada", verb: "compile", argv: ["lamada", "compile", "/workspace/bad.lam"],
    file: "/workspace/bad.lam", out: "/workspace/bad.uplc",
  }));
  assert.equal(mod.results[0].code, 1);
  assert.match(mod.results[0].text, /\[PROTOTYPE\]/);
  assert.match(mod.results[0].text, /bad\.lam:1: error: unbalanced '\('/);
  assert.equal(fs.files.has("/workspace/bad.uplc"), false);
  assert.deepEqual(mod.metrics.at(-1), { flat: 0, cpu: 0, mem: 0, estimate: 0 });

  const fs2 = new FakeFS({ "/workspace/bad2.m": "@validator(spending) X {\n" });
  const mod2 = fakeModule();
  const host2 = createCabolToolHost({ FS: fs2, module: mod2, handle: 1 });
  await host2.handleRequest(JSON.stringify({
    id: 2, cli: "objuplc", verb: "check", argv: ["objuplc", "check", "/workspace/bad2.m"],
    file: "/workspace/bad2.m", out: null,
  }));
  assert.equal(mod2.results[0].code, 1);
  assert.match(mod2.results[0].text, /\[PROTOTYPE\].*unbalanced '\{'/s);
});

test("L-4: failed compile clears stale metrics and invalidates the previous build", async () => {
  const fs = new FakeFS({ "/workspace/vest.lam": CANON_VESTING_SOURCES.lamada });
  const mod = fakeModule();
  const host = createCabolToolHost({ FS: fs, module: mod, handle: 1 });
  const compile = id => host.handleRequest(JSON.stringify({
    id, cli: "lamada", verb: "compile", argv: ["lamada", "compile", "/workspace/vest.lam"],
    file: "/workspace/vest.lam", out: "/workspace/vest.uplc",
  }));
  await compile(1);
  assert.equal(mod.results.at(-1).code, 0);
  assert.ok(mod.metrics.at(-1).flat > 0 && mod.metrics.at(-1).cpu > 0, "good compile sets metrics");
  assert.ok(host.madeByOut.get("/workspace/vest.uplc"), "good compile caches build");
  // Break the source: the next compile fails and must not keep stale numbers.
  fs.files.set("/workspace/vest.lam", "(module vesting\n");
  await compile(2);
  assert.equal(mod.results.at(-1).code, 1);
  assert.match(mod.results.at(-1).text, /COMPILE FAILED/);
  assert.deepEqual(mod.metrics.at(-1), { flat: 0, cpu: 0, mem: 0, estimate: 0 });
  assert.equal(host.madeByOut.get("/workspace/vest.uplc"), undefined, "stale build invalidated");
  assert.equal((mod.results.at(-1).text.match(/prototype model \(estimates\)/g) || []).length, 1);
  // A failing check after a good compile clears metrics too.
  fs.files.set("/workspace/vest.lam", CANON_VESTING_SOURCES.lamada);
  await compile(3);
  assert.ok(mod.metrics.at(-1).flat > 0);
  fs.files.set("/workspace/vest.lam", "(module vesting\n");
  await host.handleRequest(JSON.stringify({
    id: 4, cli: "lamada", verb: "check", argv: ["lamada", "check", "/workspace/vest.lam"],
    file: "/workspace/vest.lam", out: null,
  }));
  assert.equal(mod.results.at(-1).code, 1);
  assert.deepEqual(mod.metrics.at(-1), { flat: 0, cpu: 0, mem: 0, estimate: 0 });
  assert.equal(host.madeByOut.get("/workspace/vest.uplc"), undefined);
});

test("M-1: lexicalErrors accepts every shipped sample and canon source (13 languages)", () => {
  for (const [lang, templates] of Object.entries(SAMPLE_SOURCES)) {
    for (const [name, source] of Object.entries(templates)) {
      assert.deepEqual(lexicalErrors(lang, source), [], `${lang}/${name}`);
    }
  }
  for (const [lang, source] of Object.entries(CANON_VESTING_SOURCES)) {
    assert.deepEqual(lexicalErrors(lang, source), [], `canon ${lang}`);
  }
  assert.ok(lexicalErrors("cabol", "").length > 0);
  assert.ok(lexicalErrors("uplc", 'const char*s = "unterminated;').length > 0);
});

test("M-1: garbage exits 1 with no live engine in all 13 languages (never quiet exit 0)", async () => {
  for (const [lang, spec] of Object.entries(TOOL_LANGS)) {
    // fallbackErrors unit level: rejected with the honest diagnostic.
    const errs = fallbackErrors(lang, "garbage words not valid");
    assert.ok(errs.length > 0, lang);
    assert.match(errs[0].msg, /Live compiler engine unavailable/, lang);
    // host level: compile + check + cost all deliver exit 1, write nothing.
    const file = `/workspace/garbage${spec.ext}`;
    const fs = new FakeFS({ [file]: "garbage words not valid" });
    const mod = fakeModule();
    const host = createCabolToolHost({ FS: fs, module: mod, handle: 1 });
    for (const verb of ["compile", "check", "cost"]) {
      await host.handleRequest(JSON.stringify({
        id: 1, cli: lang, verb, argv: [spec.cli, verb, file],
        file, out: `/workspace/garbage.uplc`,
      }));
    }
    assert.equal(mod.results.length, 3, lang);
    for (const r of mod.results) {
      assert.equal(r.code, 1, `${lang}: ${r.text.slice(0, 120)}`);
      assert.match(r.text, /Live compiler engine unavailable/, lang);
      assert.match(r.text, /\[PROTOTYPE\]/, lang);
    }
    assert.equal(fs.files.has("/workspace/garbage.uplc"), false, lang);
  }
});

test("M-1: fallbackErrors accepts every shipped sample and canon source (13 languages)", () => {
  for (const [lang, templates] of Object.entries(SAMPLE_SOURCES)) {
    for (const [name, source] of Object.entries(templates)) {
      assert.deepEqual(fallbackErrors(lang, source), [], `${lang}/${name}`);
    }
  }
  for (const [lang, source] of Object.entries(CANON_VESTING_SOURCES)) {
    assert.deepEqual(fallbackErrors(lang, source), [], `canon ${lang}`);
  }
});

test("M-1: [PROTOTYPE] rides the final status line and fallback metrics carry ~", async () => {
  const fs = new FakeFS({ "/workspace/new.karda": "validator: edited;\n" });
  const mod = fakeModule();
  const host = createCabolToolHost({ FS: fs, module: mod, handle: 1 });
  await host.handleRequest(JSON.stringify({
    id: 1, cli: "karda", verb: "compile", argv: ["karda", "compile", "/workspace/new.karda"],
    file: "/workspace/new.karda", out: "/workspace/new.uplc",
  }));
  assert.equal(mod.results[0].code, 0);
  const compileLines = mod.results[0].text.trimEnd().split("\n");
  assert.match(compileLines.at(-1), /\[PROTOTYPE\]$/, "final compile line carries [PROTOTYPE]");
  assert.match(mod.results[0].text, /~\d[\d,]* B Flat/, "fallback Flat metric prefixed ~");
  await host.handleRequest(JSON.stringify({
    id: 2, cli: "karda", verb: "cost", argv: ["karda", "cost", "/workspace/new.karda"],
    file: "/workspace/new.karda", out: null,
  }));
  assert.equal(mod.results[1].code, 0);
  const costLines = mod.results[1].text.trimEnd().split("\n");
  assert.match(costLines.at(-1), /\[PROTOTYPE\]$/, "final cost line carries [PROTOTYPE]");
  assert.match(mod.results[1].text, /flat_bytes=~\d+ cpu=~\d+ mem=~\d+/, "fallback cost metrics prefixed ~");
  // runModel fallback metrics likewise (~cpu/~mem/~fee).
  const made = compileModel(
    { cli: "karda", verb: "compile", argv: ["karda", "compile", "/workspace/new.karda"], file: "/workspace/new.karda", out: "/workspace/new.uplc" },
    "validator: edited;\n");
  const ran = runModel({ file: "/workspace/new.karda" }, made);
  assert.match(ran.log.join("\n"), /cpu ~[\d,]+   mem ~[\d,]+/);
  assert.match(ran.log.join("\n"), /fee score  ~[\d,]+ lovelace/);
});
