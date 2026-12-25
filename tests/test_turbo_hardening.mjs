/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
//
// Hardening regression suite for the turbo.cabol.dev web shell:
// same-origin ?engine= enforcement, HTML escaping / turbo:// parsing,
// bounded zip-slip-safe bundle import with manifest validation,
// worker timeout/crash/restart recovery, and the 4-network
// kalxas.rest CIP-30 submit path (allowlist, Musashi magic 164,
// mainnet guardrail, graceful 404/503).

import assert from "node:assert/strict";
import { readFileSync, readdirSync } from "node:fs";
import { dirname, join } from "node:path";
import test from "node:test";
import { fileURLToPath } from "node:url";
import {
  CabolEngineBridge, defaultWorkerUrl, sanitizeWorkerUrl,
} from "../www/turbo/cabol_engine_bridge.js";
import {
  MAX_ZIP_ENTRIES, bundleZipFor, crc32, parseBundleZip, validateBundleEntryName,
  validateBundleManifest, zipStore,
} from "../www/turbo/cabol_bundle.js";
import {
  assertSafeSameOriginRelativeUrl, escapeHtml, isSafeSameOriginRelativeUrl, parseTurboOpenUrl,
} from "../www/turbo/security.js";
import {
  KALXAS_NETWORKS, MAINNET_CONFIRM_TEXT, MUSASHI_NETWORK_MAGIC, mergeWitnessSetIntoTx,
  signAndSubmitWithKalxas, submitUrlForNetwork, validateKalxasSubmitUrl,
} from "../www/turbo/kalxas_submit.js";
import { CANON_VESTING_SOURCES, createCabolToolHost, seedSourceFor, uplcFor } from "../www/turbo/cabol_tools.js";

const here = dirname(fileURLToPath(import.meta.url));
const root = join(here, "..");
const enc = new TextEncoder();

// --- same-origin worker URL enforcement ------------------------------------

test("engine URL override: same-origin relative accepted, everything else rejected", () => {
  for (const ok of ["./cabol_browser_worker.bc.js", "cabol_browser_worker.bc.js", "workers/engine.js", "./a-b_c.js?v=1"]) {
    assert.equal(isSafeSameOriginRelativeUrl(ok), true, ok);
    assert.equal(sanitizeWorkerUrl(ok), ok);
  }
  const bad = [
    "https://evil.example/engine.js", "http://evil.example/e.js", "//evil.example/e.js",
    "javascript:alert(1)", "data:text/javascript,alert(1)", "blob:https://x/123",
    "/absolute/engine.js", "../engine.js", "./../engine.js", "a/../../b.js",
    "%2e%2e/engine.js", ".%2e/engine.js", " ..\\engine.js", "engine.js ", " eng.js",
    "java\tscript:alert(1)", "eng\nine.js", "\\\\evil\\e.js", "http:evil", "",
  ];
  for (const value of bad) {
    assert.equal(isSafeSameOriginRelativeUrl(value), false, JSON.stringify(value));
    assert.equal(sanitizeWorkerUrl(value), null, JSON.stringify(value));
    assert.throws(() => assertSafeSameOriginRelativeUrl(value), /same-origin relative/);
  }
});

test("defaultWorkerUrl: ?engine=/CABOL_ENGINE_URL overrides are restricted", () => {
  const fake = search => ({ location: { search }, CABOL_ENGINE_URL: undefined });
  assert.equal(defaultWorkerUrl(fake("?engine=./mine.js")), "./mine.js");
  assert.match(defaultWorkerUrl(fake("?engine=https://evil.example/e.js")), /cabol_browser_worker\.bc\.js$/);
  assert.match(defaultWorkerUrl(fake("?engine=//evil.example/e.js")), /cabol_browser_worker\.bc\.js$/);
  assert.match(defaultWorkerUrl({ CABOL_ENGINE_URL: "data:,x", location: { search: "" } }), /cabol_browser_worker\.bc\.js$/);
  assert.match(defaultWorkerUrl({ location: { search: "?engine=%2e%2e%2fevil.js" } }), /cabol_browser_worker\.bc\.js$/);
});

test("bridge constructor rejects an unsafe workerUrl instead of spawning it", () => {
  const bridge = new CabolEngineBridge({ workerUrl: "https://evil.example/e.js" });
  assert.equal(bridge.workerUrl, null);
  assert.equal(bridge.rejectedWorkerUrl, "https://evil.example/e.js");
  const okBridge = new CabolEngineBridge({ workerUrl: "./local.js" });
  assert.equal(okBridge.workerUrl, "./local.js");
});

// --- escaping + turbo:// parsing + sink scan --------------------------------

test("escapeHtml escapes markup metacharacters exactly", () => {
  assert.equal(escapeHtml(`<a href="x">&'hi'</a>`), "&lt;a href=&quot;x&quot;&gt;&amp;&#39;hi&#39;&lt;/a&gt;");
  assert.equal(escapeHtml("plain"), "plain");
  assert.equal(escapeHtml(null), "");
});

test("parseTurboOpenUrl accepts a well-formed handoff and rejects abuse", () => {
  const good = parseTurboOpenUrl("turbo://open?lang=karda&file=escrow.karda&line=3&col=5&mode=unchecked&bp=3,7&bundle=abc123");
  assert.deepEqual(good, {
    lang: "karda", file: "escrow.karda", bundle: "abc123", line: 3, col: 5, mode: "unchecked", breakpoints: [3, 7],
  });
  assert.deepEqual(parseTurboOpenUrl("turbo://open?lang=uplc&file=vesting.upc&line=2"), {
    lang: "uplc", file: "vesting.upc", bundle: null, line: 2, col: 1, mode: "checked", breakpoints: [],
  });
  assert.deepEqual(parseTurboOpenUrl("turbo://open?lang=cardaql&file=vesting.upql"), {
    lang: "cardaql", file: "vesting.upql", bundle: null, line: 1, col: 1, mode: "checked", breakpoints: [],
  });
  assert.deepEqual(parseTurboOpenUrl("turbo://open?lang=spada&file=vesting.ada"), {
    lang: "spada", file: "vesting.ada", bundle: null, line: 1, col: 1, mode: "checked", breakpoints: [],
  });
  for (const [lang, file] of [["forthano", "vesting.4th"], ["lamada", "vesting.lama"], ["linada", "vesting.lina"], ["adatalk", "vesting.atalk"], ["objuplc", "vesting.m"]]) {
    assert.deepEqual(parseTurboOpenUrl(`turbo://open?lang=${lang}&file=${file}`), {
      lang, file, bundle: null, line: 1, col: 1, mode: "checked", breakpoints: [],
    });
  }
  for (const mismatch of [
    "turbo://open?lang=forthano&file=vesting.lama",
    "turbo://open?lang=lamada&file=vesting.lina",
    "turbo://open?lang=linada&file=vesting.atalk",
    "turbo://open?lang=adatalk&file=vesting.4th",
    "turbo://open?lang=objuplc&file=vesting.atalk",
    "turbo://open?lang=adatalk&file=vesting.m",
    "turbo://open?lang=forthano&file=vesting.ada",
  ]) assert.throws(() => parseTurboOpenUrl(mismatch), /turbo:\/\/open/, mismatch);
  const bad = [
    "javascript:alert(1)", "https://evil.example/?lang=cabol",
    "turbo://open?lang=evil&file=x.cabol",
    "turbo://open?lang=cabol&file=../secret.cabol",
    "turbo://open?lang=cabol&file=/etc/passwd.cabol",
    "turbo://open?lang=cabol&file=x.karda",
    "turbo://open?lang=uplc&file=x.upql",
    "turbo://open?lang=cardaql&file=x.upc",
    "turbo://open?lang=cabol&file=x.cabol&line=abc",
    "turbo://open?lang=cabol&file=x.cabol&line=0",
    "turbo://open?lang=cabol&file=x.cabol&mode=bogus",
    "turbo://open?lang=cabol&file=x.cabol&bp=1,x",
    "turbo://open?lang=cabol&file=x.cabol&extra=1",
    "turbo://open?lang=cabol&file=x.cabol#frag",
    " turbo://open?lang=cabol&file=x.cabol",
    "turbo://open?lang=cabol&file=x.cabol&bundle=ZZZ!",
  ];
  for (const value of bad) assert.throws(() => parseTurboOpenUrl(value), /turbo:\/\/open/, value);
});

test("web shell sources contain no HTML injection sinks", () => {
  const webDir = join(root, "web");
  const sources = readdirSync(webDir).filter(n => n.endsWith(".js"))
    .map(n => readFileSync(join(webDir, n), "utf8"));
  sources.push(readFileSync(join(webDir, "index.html"), "utf8"));
  for (const src of sources) {
    assert.ok(!/\.innerHTML|insertAdjacentHTML|document\.write|outerHTML/.test(src), "HTML sink found");
    const noEngineEval = src.replace(/async eval\(/g, "").replace(/\.eval\(/g, "");
    assert.ok(!/(?<![\w.])eval\s*\(/.test(noEngineEval), "eval sink found");
  }
  // The vendored link overlay is the one anchor opener: http(s) only.
  const links = readFileSync(join(webDir, "runtime", "links.js"), "utf8");
  assert.match(links, /uri\.protocol !== "http:" && uri\.protocol !== "https:"/);
  assert.match(links, /rel = "noopener noreferrer"/);
  // Served page carries the strict CSP; inline script is 'self' only.
  const html = readFileSync(join(webDir, "index.html"), "utf8");
  assert.match(html, /Content-Security-Policy/);
  assert.match(html, /script-src 'self' 'wasm-unsafe-eval';/);
  assert.match(html, /object-src 'none'/);
  assert.doesNotMatch(html, /script-src[^;]*'unsafe-inline'/);
});

// --- bundle zip import -------------------------------------------------------

function rawZip(entries) {
  // Independent STORE-zip writer (test-side oracle): intentionally does
  // NOT sanitise names, so tests can craft hostile archives.
  const locals = [], centrals = [];
  let offset = 0;
  for (const e of entries) {
    const name = enc.encode(e.name), data = typeof e.data === "string" ? enc.encode(e.data) : e.data;
    const crc = crc32(data);
    const lh = new DataView(new ArrayBuffer(30));
    lh.setUint32(0, 0x04034b50, true); lh.setUint16(4, 20, true); lh.setUint16(6, 0x0800, true);
    lh.setUint32(14, crc, true); lh.setUint32(18, data.length, true); lh.setUint32(22, data.length, true);
    lh.setUint16(26, name.length, true);
    const ch = new DataView(new ArrayBuffer(46));
    ch.setUint32(0, 0x02014b50, true); ch.setUint16(4, 0x0314, true); ch.setUint16(6, 20, true);
    ch.setUint16(8, 0x0800, true); ch.setUint32(16, crc, true);
    ch.setUint32(20, data.length, true); ch.setUint32(24, data.length, true);
    ch.setUint16(28, name.length, true); ch.setUint32(38, (0o100644 << 16) >>> 0, true);
    ch.setUint32(42, offset, true);
    locals.push(new Uint8Array(lh.buffer), name, data);
    centrals.push(new Uint8Array(ch.buffer), name);
    offset += 30 + name.length + data.length;
  }
  const cdSize = centrals.reduce((s, x) => s + x.length, 0);
  const eo = new DataView(new ArrayBuffer(22));
  eo.setUint32(0, 0x06054b50, true);
  eo.setUint16(8, entries.length, true); eo.setUint16(10, entries.length, true);
  eo.setUint32(12, cdSize, true); eo.setUint32(16, offset, true);
  const parts = locals.concat(centrals, [new Uint8Array(eo.buffer)]);
  const out = new Uint8Array(parts.reduce((s, x) => s + x.length, 0));
  let p = 0;
  for (const x of parts) { out.set(x, p); p += x.length; }
  return out;
}

async function validBundle() {
  const source = CANON_VESTING_SOURCES.cabol;
  const u = uplcFor({ lang: "cabol", template: "vesting", source, mode: "checked" });
  return bundleZipFor({
    name: "vesting.cabol", lang: "cabol", template: "vesting", source,
    uplcText: u.text, provenance: u.provenance, deployable: u.deployable, reference: u.reference,
    metrics: { flat: 266, cpu: 6027446, mem: 25856, fee: 13894, estimate: false, basis: "measured" },
    mode: "checked", breakpoints: [3], cursor: { line: 2, col: 1 }, pristine: true, scenario: "V1",
  });
}

test("zip import: a real exported bundle round-trips through parseBundleZip", async () => {
  const bundle = await validBundle();
  const parsed = await parseBundleZip(bundle.zip);
  assert.equal(parsed.manifest.format, "cabol-artifact-bundle/1");
  assert.deepEqual(parsed.entries.map(e => e.name),
    ["vesting.cabol", "vesting.uplc", "vesting.uplc.map", "manifest.json"]);
  assert.equal(parsed.entries[0].text, CANON_VESTING_SOURCES.cabol);
});

test("zip import: zip-slip, drive, absolute, backslash and encoded names rejected", async () => {
  for (const name of ["../evil.cabol", "a/../../evil", "/abs/path", "C:\\evil.cabol", "C:/evil",
    "..\\evil", "a//b", "dir/", "%2e%2e/evil", "bad\0name", "ctl\u0001name", "a:b"]) {
    assert.throws(() => validateBundleEntryName(name), /bundle import/, JSON.stringify(name));
  }
  assert.equal(validateBundleEntryName("./a/b.txt"), "a/b.txt");
  for (const name of ["../evil.cabol", "/abs", "C:\\evil", "..\\evil"]) {
    const zip = rawZip([{ name, data: "x" }, { name: "manifest.json", data: "{}" }]);
    await assert.rejects(parseBundleZip(zip), /bundle import/, name);
  }
  assert.throws(() => zipStore([{ name: "../evil.txt", data: enc.encode("x") }]), /bundle import/);
});

test("zip import: duplicate and case-colliding entries rejected", async () => {
  await assert.rejects(
    parseBundleZip(rawZip([{ name: "a.txt", data: "1" }, { name: "a.txt", data: "2" }])),
    /duplicate/);
  await assert.rejects(
    parseBundleZip(rawZip([{ name: "A.txt", data: "1" }, { name: "a.txt", data: "2" }])),
    /colliding/);
  await assert.rejects(
    parseBundleZip(rawZip([{ name: "./a.txt", data: "1" }, { name: "a.txt", data: "2" }])),
    /duplicate/);
});

test("zip import: entry-count, archive-size, per-entry and total bounds enforced", async () => {
  const many = Array.from({ length: MAX_ZIP_ENTRIES + 1 }, (_, i) => ({ name: `f${i}.txt`, data: "x" }));
  await assert.rejects(parseBundleZip(rawZip(many)), /entry count/);
  const big = rawZip([{ name: "big.txt", data: "x".repeat(4096) }]);
  await assert.rejects(parseBundleZip(big, { maxBytes: 1024 }), /archive exceeds/);
  await assert.rejects(parseBundleZip(big, { maxEntryBytes: 1024 }), /uncompressed size bound/);
  await assert.rejects(parseBundleZip(big, { maxTotalBytes: 1024, maxEntryBytes: 8192 }), /total uncompressed/);
  await assert.rejects(parseBundleZip(new Uint8Array([1, 2, 3])), /not a zip/);
});

test("zip import: bad manifest JSON, wrong types and hash/byte mismatches rejected", async () => {
  const bundle = await validBundle();
  const good = new Map(bundle.entries.map(e => [e.name, e.data]));
  const withManifest = manifestText => rawZip([
    { name: "vesting.cabol", data: good.get("vesting.cabol") },
    { name: "vesting.uplc", data: good.get("vesting.uplc") },
    { name: "vesting.uplc.map", data: good.get("vesting.uplc.map") },
    { name: "manifest.json", data: manifestText },
  ]);
  await assert.rejects(parseBundleZip(withManifest("{not json")), /not valid JSON/);
  await assert.rejects(parseBundleZip(withManifest(JSON.stringify({ format: "other/1" }))), /invalid manifest/);
  const wrongHash = JSON.parse(new TextDecoder().decode(good.get("manifest.json")));
  wrongHash.artifacts.source.sha256 = "0".repeat(64);
  await assert.rejects(parseBundleZip(withManifest(JSON.stringify(wrongHash))), /sha256 mismatch/);
  const wrongBytes = JSON.parse(new TextDecoder().decode(good.get("manifest.json")));
  wrongBytes.artifacts.uplc.bytes += 1;
  await assert.rejects(parseBundleZip(withManifest(JSON.stringify(wrongBytes))), /byte count mismatch/);
  const wrongType = JSON.parse(new TextDecoder().decode(good.get("manifest.json")));
  wrongType.metrics.flatBytes = "266";
  assert.throws(() => validateBundleManifest(wrongType), /invalid manifest/);
  await assert.rejects(
    parseBundleZip(rawZip([{ name: "vesting.cabol", data: "x" }])), /manifest\.json missing/);
});

// --- worker resilience --------------------------------------------------------

class ControllableWorker {
  constructor() {
    this.listeners = { message: [], error: [], messageerror: [] };
    this.sent = [];
    this.healthy = true;
    this.terminateCalls = 0;
  }
  addEventListener(type, fn) { this.listeners[type]?.push(fn); }
  emit(type, event) { (this.listeners[type] || []).forEach(fn => fn(event)); }
  postMessage(text) {
    const req = JSON.parse(text);
    this.sent.push(req);
    if (!this.healthy) return;
    let response;
    if (req.method === "ping") response = { id: req.id, ok: true };
    else if (req.method === "compile") response = { id: req.id, ok: true, uplc: "(program 1.1.0 ())", flatBytes: 3, diagnostics: [] };
    else response = { id: req.id, ok: true, diagnostics: [] };
    queueMicrotask(() => this.emit("message", { data: JSON.stringify(response) }));
  }
  terminate() { this.terminateCalls++; }
}

test("worker crash rejects pending work and Restart engine recovers", async () => {
  const worker = new ControllableWorker();
  const bridge = new CabolEngineBridge({ worker, pingTimeoutMs: 200, timeoutMs: 200 });
  assert.equal((await bridge.compile("cabol", "s")).ok, true);
  worker.healthy = false;
  const pending = bridge.compile("cabol", "s"); // will hang until crash/timeout
  worker.emit("error", { message: "OOM killed" });
  assert.equal(await pending, null); // crash -> unavailable -> null, never a hang
  assert.equal(bridge.isAvailable(), false);
  worker.healthy = true;
  bridge.restart();
  assert.equal((await bridge.compile("cabol", "s")).ok, true, "restart re-probes and recovers");
});

test("worker hang times out bounded; restart clears the wedged state", async () => {
  const worker = new ControllableWorker();
  const bridge = new CabolEngineBridge({ worker, pingTimeoutMs: 30, timeoutMs: 30 });
  worker.healthy = false;
  const started = Date.now();
  assert.equal(await bridge.compile("cabol", "s"), null);
  assert.ok(Date.now() - started < 2000, "bounded timeout");
  worker.healthy = true;
  bridge.restart("test restart");
  assert.equal((await bridge.compile("cabol", "s")).ok, true);
});

test("worker messageerror marks the engine unavailable with an actionable note", async () => {
  const worker = new ControllableWorker();
  const notes = [];
  const bridge = new CabolEngineBridge({ worker, pingTimeoutMs: 200, timeoutMs: 200, onStatus: m => notes.push(m) });
  assert.equal((await bridge.ping()).ok, true);
  worker.emit("messageerror", {});
  assert.equal(bridge.isAvailable(), false);
  assert.match(bridge.lastError, /Restart engine/);
  assert.ok(notes.some(n => n.includes("Restart engine") || n.includes("unavailable")));
});

test("direct-engine hang is bounded by the RPC timeout; tool host exposes restartEngine", async () => {
  const hanging = {
    compile: () => new Promise(() => {}),
    eval: () => ({ ok: true, verdict: "accept", cpu: 1, mem: 1 }),
  };
  const bridge = new CabolEngineBridge({ engine: hanging, timeoutMs: 30, pingTimeoutMs: 30 });
  const started = Date.now();
  assert.equal(await bridge.compile("cabol", "s"), null);
  assert.ok(Date.now() - started < 2000);

  const host = createCabolToolHost({ engine: hanging, timeoutMs: 30 });
  assert.equal(typeof host.restartEngine, "function");
  host.restartEngine();
  assert.equal(host.engineStatus().available, null);
});

// --- kalxas.rest 4-network submit ---------------------------------------------

function mockWallet({ networkId = 0, magic = 164, rejectSign = false, signResult = null } = {}) {
  const calls = { signTx: [], getNetworkId: 0, getNetworkMagic: 0 };
  return {
    calls,
    async getNetworkId() { calls.getNetworkId++; return networkId; },
    async getNetworkMagic() { calls.getNetworkMagic++; return magic; },
    async signTx(hex, partial) {
      calls.signTx.push({ hex, partial });
      if (rejectSign) throw new Error("user declined in wallet");
      return signResult ?? hex;
    },
    async submitTx(hex) { calls.submitTx = hex; return "wallettx"; },
  };
}
const VALID_TXID = "ab".repeat(32);
const okFetch = (status = 200, body = { txId: VALID_TXID }) => {
  const calls = [];
  const fn = async (url, init) => {
    calls.push({ url, init });
    return {
      status,
      headers: { get: name => (String(name).toLowerCase() === "content-type" ? "application/json" : null) },
      text: async () => JSON.stringify(body),
      json: async () => body,
    };
  };
  fn.calls = calls;
  return fn;
};
const TX = "84a4deadbeef";

test("kalxas endpoints: exact 4-network allowlist, Musashi magic 164", () => {
  assert.equal(submitUrlForNetwork("mainnet"), "https://mainnet.kalxas.rest/api/v0/tx/submit");
  assert.equal(submitUrlForNetwork("preprod"), "https://preprod.kalxas.rest/api/v0/tx/submit");
  assert.equal(submitUrlForNetwork("preview"), "https://preview.kalxas.rest/api/v0/tx/submit");
  assert.equal(submitUrlForNetwork("musashi"), "https://musashi.kalxas.rest/api/v0/tx/submit");
  assert.equal(KALXAS_NETWORKS.musashi.networkMagic, 164);
  assert.equal(MUSASHI_NETWORK_MAGIC, 164);
  for (const name of ["mainnet", "preprod", "preview", "musashi"]) {
    assert.equal(validateKalxasSubmitUrl(submitUrlForNetwork(name)).name, name);
  }
  assert.equal(validateKalxasSubmitUrl("https://musashi.kalxas.rest:443/api/v0/tx/submit").name, "musashi");
  const bad = [
    "http://musashi.kalxas.rest/api/v0/tx/submit",
    "https://evil.example/api/v0/tx/submit",
    "https://musashi.kalxas.rest.evil.example/api/v0/tx/submit",
    "https://x.musashi.kalxas.rest/api/v0/tx/submit",
    "https://musashi.kalxas.rest:8443/api/v0/tx/submit",
    "https://musashi.kalxas.rest/api/v0/tx/submit?x=1",
    "https://user@musashi.kalxas.rest/api/v0/tx/submit",
    "https://musashi.kalxas.rest/other/path",
    "javascript:alert(1)",
  ];
  for (const url of bad) assert.throws(() => validateKalxasSubmitUrl(url), /kalxas submit/, url);
  assert.throws(() => submitUrlForNetwork("staging"), /unknown network/);
});

test("kalxas submit: musashi happy path posts signed CBOR to the allowlisted host", async () => {
  const api = mockWallet({ networkId: 0, magic: 164 });
  const seen = [];
  const fetchImpl = okFetch(200);
  const result = await signAndSubmitWithKalxas({
    api, txCborHex: TX, network: "musashi", fetchImpl,
    confirm: msg => { seen.push(msg); return true; },
  });
  assert.equal(result.ok, true);
  assert.equal(result.network, "musashi");
  assert.equal(result.txId, VALID_TXID);
  assert.equal(seen.length, 1); // testnet: single confirmation
  assert.equal(api.calls.signTx.length, 1);
  assert.equal(fetchImpl.calls[0].url, "https://musashi.kalxas.rest/api/v0/tx/submit");
  assert.equal(fetchImpl.calls[0].init.method, "POST");
  assert.equal(fetchImpl.calls[0].init.headers["content-type"], "application/cbor");
});

test("kalxas submit: mainnet requires the extra real-ADA guardrail confirmation", async () => {
  const api = mockWallet({ networkId: 1, magic: 764824073 });
  const seen = [];
  const cancelled = await signAndSubmitWithKalxas({
    api, txCborHex: TX, network: "mainnet", fetchImpl: okFetch(),
    confirm: msg => { seen.push(msg); return seen.length === 1; }, // decline guardrail
  });
  assert.equal(cancelled.ok, false);
  assert.equal(cancelled.cancelled, true);
  assert.equal(seen.length, 2);
  assert.equal(seen[1], MAINNET_CONFIRM_TEXT);
  assert.match(seen[1], /REAL ADA/);
  assert.equal(api.calls.signTx.length, 0, "nothing signed when guardrail declined");

  const api2 = mockWallet({ networkId: 1, magic: 764824073 });
  const ok = await signAndSubmitWithKalxas({
    api: api2, txCborHex: TX, network: "mainnet", fetchImpl: okFetch(201), confirm: () => true,
  });
  assert.equal(ok.ok, true);
  assert.equal(api2.calls.signTx.length, 1);
});

test("kalxas submit: declined first confirm and missing confirm sign nothing", async () => {
  const api = mockWallet({ networkId: 0, magic: 2 }); // preview
  const declined = await signAndSubmitWithKalxas({
    api, txCborHex: TX, network: "preview", fetchImpl: okFetch(), confirm: () => false,
  });
  assert.equal(declined.cancelled, true);
  assert.equal(api.calls.signTx.length, 0);
  await assert.rejects(
    signAndSubmitWithKalxas({ api, txCborHex: TX, network: "preview", fetchImpl: okFetch() }),
    /explicit confirmation is required/);
  assert.equal(api.calls.signTx.length, 0);
});

test("kalxas submit: wallet networkId/magic mismatch refused before signing", async () => {
  const wrongId = mockWallet({ networkId: 1, magic: 764824073 });
  await assert.rejects(
    signAndSubmitWithKalxas({ api: wrongId, txCborHex: TX, network: "preprod", fetchImpl: okFetch(), confirm: () => true }),
    /networkId 1 but preprod requires networkId 0/);
  assert.equal(wrongId.calls.signTx.length, 0);
  const wrongMagic = mockWallet({ networkId: 0, magic: 1 });
  await assert.rejects(
    signAndSubmitWithKalxas({ api: wrongMagic, txCborHex: TX, network: "musashi", fetchImpl: okFetch(), confirm: () => true }),
    /magic 1 but musashi requires 164/);
  assert.equal(wrongMagic.calls.signTx.length, 0);
});

test("kalxas submit: 404/503 and network/wallet failures are graceful results", async () => {
  for (const status of [404, 503]) {
    const result = await signAndSubmitWithKalxas({
      api: mockWallet({}), txCborHex: TX, network: "musashi",
      fetchImpl: okFetch(status, {}), confirm: () => true,
    });
    assert.equal(result.ok, false);
    assert.equal(result.status, status);
    assert.match(result.error, new RegExp(`${status}.*not deployed`));
  }
  const netFail = await signAndSubmitWithKalxas({
    api: mockWallet({ networkId: 0, magic: 1 }), txCborHex: TX, network: "preprod",
    fetchImpl: async () => { throw new Error("socket hang up"); }, confirm: () => true,
  });
  assert.equal(netFail.ok, false);
  assert.match(netFail.error, /nothing was submitted/);
  const walletFail = await signAndSubmitWithKalxas({
    api: mockWallet({ networkId: 0, magic: 1, rejectSign: true }), txCborHex: TX, network: "preprod",
    fetchImpl: okFetch(), confirm: () => true,
  });
  assert.equal(walletFail.ok, false);
  assert.match(walletFail.error, /wallet rejected signing/);
});

test("kalxas submit: evil endpoint, cross-network endpoint and bad hex refused pre-signing", async () => {
  const api = mockWallet({});
  await assert.rejects(
    signAndSubmitWithKalxas({ api, txCborHex: TX, network: "musashi", endpoint: "https://evil.example/api/v0/tx/submit", fetchImpl: okFetch(), confirm: () => true }),
    /allowlist/);
  await assert.rejects(
    signAndSubmitWithKalxas({ api, txCborHex: TX, network: "musashi", endpoint: submitUrlForNetwork("mainnet"), fetchImpl: okFetch(), confirm: () => true }),
    /selected network is musashi/);
  await assert.rejects(
    signAndSubmitWithKalxas({ api, txCborHex: "xyz", network: "musashi", fetchImpl: okFetch(), confirm: () => true }),
    /even-length hex/);
  assert.equal(api.calls.signTx.length, 0);
});

// --- CIP-30 signTx witness-set merge (Bug A) --------------------------------
// Unsigned tx: [bstr(dead), {}, false]; wallet returns ONLY a witness-set
// map {0: [[vkey28, sig64]]} per CIP-30.
const CIP_UNSIGNED = "83" + "42dead" + "a0" + "f4";
const VKEY_WITNESS = "82" + "581c" + "aa".repeat(28) + "5840" + "bb".repeat(64);
const CIP_WS_MAP = "a1" + "00" + "81" + VKEY_WITNESS;
const hexOf = bytes => [...bytes].map(b => b.toString(16).padStart(2, "0")).join("");

test("CIP-30 merge: witness-set map spliced in, tx_body bytes byte-identical", () => {
  const merged = mergeWitnessSetIntoTx(CIP_UNSIGNED, CIP_WS_MAP);
  // Conway normalization (7c72824): legacy 3-element tx gains aux=null.
  assert.equal(hexOf(merged), "84" + "42dead" + CIP_WS_MAP + "f4" + "f6");
  // Body element (bytes 1..3) unchanged, so tx hash/signatures stay valid.
  assert.equal(hexOf(merged.slice(1, 4)), "42dead");
  // Existing unsigned entries are kept and array values concatenated.
  const unsignedWithWit = "83" + "42dead" + "a1" + "00" + "81" + VKEY_WITNESS + "f4";
  const merged2 = mergeWitnessSetIntoTx(unsignedWithWit, CIP_WS_MAP);
  assert.equal(hexOf(merged2), "84" + "42dead" + "a1" + "00" + "82" + VKEY_WITNESS + VKEY_WITNESS + "f4" + "f6");
  // Full-array mock result with identical body is accepted (normalized to Conway 4-element).
  const fullSigned = "83" + "42dead" + CIP_WS_MAP + "f4";
  assert.equal(hexOf(mergeWitnessSetIntoTx(CIP_UNSIGNED, fullSigned)), "84" + "42dead" + CIP_WS_MAP + "f4" + "f6");
  // Bytes input (not hex) works too.
  assert.equal(hexOf(mergeWitnessSetIntoTx(new Uint8Array(Buffer.from(CIP_UNSIGNED, "hex")), new Uint8Array(Buffer.from(CIP_WS_MAP, "hex")))), hexOf(merged));
});

test("CIP-30 merge: malformed CBOR and body mismatch are rejected fail-closed", () => {
  assert.throws(() => mergeWitnessSetIntoTx(CIP_UNSIGNED, "a100"), /truncated CBOR/, "truncated ws");
  assert.throws(() => mergeWitnessSetIntoTx(CIP_UNSIGNED, CIP_WS_MAP + "00"), /trailing bytes/, "trailing");
  assert.throws(() => mergeWitnessSetIntoTx(CIP_UNSIGNED, "00"), /neither a transaction_witness_set/, "bare int");
  assert.throws(() => mergeWitnessSetIntoTx(CIP_UNSIGNED, "bf" + "00" + "81" + "80" + "ff"), /transaction_witness_set map nor/, "indefinite map");
  assert.throws(() => mergeWitnessSetIntoTx(CIP_UNSIGNED, "a1" + "6161" + "80"), /unsigned integers/, "text key");
  assert.throws(() => mergeWitnessSetIntoTx(CIP_UNSIGNED, "83" + "42beef" + CIP_WS_MAP + "f4"), /body differs/, "body mismatch");
  assert.throws(() => mergeWitnessSetIntoTx("83" + "42dead" + "80" + "f4", CIP_WS_MAP), /witness_set \(element 1\) must be a definite/, "unsigned ws not map");
  assert.throws(() => mergeWitnessSetIntoTx(CIP_UNSIGNED, "not-hex!"), /even-length hex/, "non-hex");
});

test("CIP-30 submit: wallet witness map is merged before POST, body bytes posted unchanged", async () => {
  const api = mockWallet({ networkId: 0, magic: 164, signResult: CIP_WS_MAP });
  const fetchImpl = okFetch(200);
  const result = await signAndSubmitWithKalxas({
    api, txCborHex: CIP_UNSIGNED, network: "musashi", fetchImpl, confirm: () => true,
  });
  assert.equal(result.ok, true, JSON.stringify(result));
  assert.equal(hexOf(fetchImpl.calls[0].init.body), "84" + "42dead" + CIP_WS_MAP + "f4" + "f6");
});

test("CIP-30 submit: unmergeable wallet result submits nothing", async () => {
  const api = mockWallet({ networkId: 0, magic: 164, signResult: "a100" });
  const fetchImpl = okFetch(200);
  const result = await signAndSubmitWithKalxas({
    api, txCborHex: CIP_UNSIGNED, network: "musashi", fetchImpl, confirm: () => true,
  });
  assert.equal(result.ok, false);
  assert.match(result.error, /could not be merged/);
  assert.equal(fetchImpl.calls.length, 0);
});

// --- Fail-closed 2xx handling (Bug B) ----------------------------------------

test("kalxas submit: 200 text/plain catch-all banner is NOT acceptance", async () => {
  const banner = "preprod.kalxas.rest — Cardanoscan-compatible Kalxas API; use /api/v1/...";
  const fetchImpl = async () => ({
    status: 200,
    headers: { get: () => "text/plain; charset=utf-8" },
    text: async () => banner,
    json: async () => { throw new Error("not json"); },
  });
  const result = await signAndSubmitWithKalxas({
    api: mockWallet({ networkId: 0, magic: 1 }), txCborHex: TX, network: "preprod",
    fetchImpl, confirm: () => true,
  });
  assert.equal(result.ok, false);
  assert.equal(result.status, 200);
  assert.match(result.error, /did not accept transaction/);
  assert.match(result.error, /text\/plain/);
  assert.match(result.error, /not deployed on this host/);
});

test("kalxas submit: 2xx without a valid 64-hex txId is rejected; bare/cbor txId accepted", async () => {
  const noTxId = await signAndSubmitWithKalxas({
    api: mockWallet({ networkId: 0, magic: 1 }), txCborHex: TX, network: "preprod",
    fetchImpl: okFetch(200, {}), confirm: () => true,
  });
  assert.equal(noTxId.ok, false);
  assert.match(noTxId.error, /did not accept transaction/);
  const badTxId = await signAndSubmitWithKalxas({
    api: mockWallet({ networkId: 0, magic: 1 }), txCborHex: TX, network: "preprod",
    fetchImpl: okFetch(200, { txId: "tx-1" }), confirm: () => true,
  });
  assert.equal(badTxId.ok, false, "non-64-hex txId must not count as acceptance");
  const bare = await signAndSubmitWithKalxas({
    api: mockWallet({ networkId: 0, magic: 1 }), txCborHex: TX, network: "preprod",
    fetchImpl: async () => ({
      status: 200, headers: { get: () => "application/json" },
      text: async () => `"${VALID_TXID}"`, json: async () => VALID_TXID,
    }),
    confirm: () => true,
  });
  assert.equal(bare.ok, true);
  assert.equal(bare.txId, VALID_TXID);
  const cborBytes = new Uint8Array(Buffer.from("5820" + VALID_TXID, "hex"));
  const cborOk = await signAndSubmitWithKalxas({
    api: mockWallet({ networkId: 0, magic: 1 }), txCborHex: TX, network: "preprod",
    fetchImpl: async () => ({
      status: 201, headers: { get: () => "application/cbor" },
      arrayBuffer: async () => cborBytes.buffer,
    }),
    confirm: () => true,
  });
  assert.equal(cborOk.ok, true, JSON.stringify(cborOk));
  assert.equal(cborOk.txId, VALID_TXID);
});

// --- L-3: ?contract= fallback notice -----------------------------------------

test("L-3: contractSeedNotice names the unavailable template/language, null when seeded", async () => {
  const { contractSeedNotice } = await import("../www/turbo/cabol_tools.js");
  assert.equal(contractSeedNotice("objuplc", "treasury_split.m"), null);
  assert.equal(contractSeedNotice("uplc", "auction.upc"), null);
  assert.equal(contractSeedNotice("cabol", "vesting.cabol"), null);
  assert.match(contractSeedNotice("uplc", "treasury_split.upc"),
    /Contract "treasury_split" is not available for TurboUplC.*NOT loaded/);
  assert.match(contractSeedNotice("cabol", "auction.cabol"),
    /not available for TurboCABOL/);
  assert.match(contractSeedNotice("cabol", "bogus.cabol"), /Unknown contract "bogus"/);
  const terminal = readFileSync(join(root, "web", "terminal.js"), "utf8");
  assert.match(terminal, /contractSeedNotice\(activeLang, name\)/);
});

// --- G13/G23/G24: deep-link seeding + brand/version sync -------------------

test("G13: terminal seeds escrow/minting deep links for all 13 languages", () => {
  const terminal = readFileSync(join(root, "web", "terminal.js"), "utf8");
  assert.match(terminal, /SAMPLE_SOURCES/);
  assert.match(terminal, /seedSourceFor\(activeLang, name\)/);
  const exts = {
    cabol: ".cabol", pascard: ".pascard", adabasic: ".abas", cardalog: ".clog",
    karda: ".karda", uplc: ".upc", cardaql: ".upql", spada: ".ada",
    forthano: ".4th", lamada: ".lama", linada: ".lina", adatalk: ".atalk", objuplc: ".m",
  };
  for (const [lang, ext] of Object.entries(exts)) {
    assert.ok(seedSourceFor(lang, `escrow${ext}`)?.source.length > 0, `${lang} escrow`);
    assert.ok(seedSourceFor(lang, `minting${ext}`)?.source.length > 0, `${lang} minting`);
    assert.equal(seedSourceFor(lang, `mint_policy${ext}`)?.source,
      seedSourceFor(lang, `minting${ext}`)?.source, `${lang} mint_policy`);
  }
});

test("G24: new-five brand accents match cabol.dev", () => {
  const html = readFileSync(join(root, "web", "index.html"), "utf8");
  for (const [lang, accent] of [
    ["forthano", "#ffb300"], ["lamada", "#1e88e5"],
    ["linada", "#43a047"], ["adatalk", "#8e24aa"], ["objuplc", "#ff4d6d"],
  ]) {
    assert.ok(html.includes(`data-lang="${lang}"`) && html.includes(`--c:${accent}`),
      `${lang} ${accent}`);
  }
  assert.doesNotMatch(html, /--c:#f97316|--c:#10b981|--c:#38bdf8|--c:#a3e635/);
});

test("G23: web shell carries no stale version labels", () => {
  const bridge = readFileSync(join(root, "web", "cabol_engine_bridge.js"), "utf8");
  assert.doesNotMatch(bridge, /8-language|v0\.5\.0/);
  assert.match(bridge, /13-language CABOL v0\.9\.0/);
});
