/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */

import assert from "node:assert/strict";
import { createHash } from "node:crypto";
import test from "node:test";
import {
  CANON_VESTING_SOURCES, compileModel, createCabolToolHost, metricsFor,
  runModel, uplcFor,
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
  assert.match(mod.results[1].text, /flat_bytes=\d+ cpu=\d+ mem=\d+/);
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
