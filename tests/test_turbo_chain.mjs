/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
// Chain menu (Borland IDE) — web CIP-30 wallet discovery/connect/submit
// tests: multi-wallet enumeration, session connect, witness merge +
// wallet/Kalxas submit transports, mainnet guardrail, disconnect,
// tx-file extraction, and the cabol_tools chain-* tool-host bridge.
// Run: node --test tests/test_turbo_chain.mjs  (www copies synced first)

import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";
import test from "node:test";
import {
  connectWalletSession, discoverWallets, disconnectWalletSession,
  extractTxHex, mergeWitnessSetIntoTx, signAndSubmitWithKalxas,
  truncateAddress, txHexFromBytes, walletStatusText,
} from "../www/turbo/kalxas_submit.js";
import { createCabolToolHost, pollToolRequest, readCString } from "../www/turbo/cabol_tools.js";

const root = join(dirname(fileURLToPath(import.meta.url)), "..");
const VALID_TXID = "cd".repeat(32);
const VKEY_WITNESS = "82" + "581c" + "aa".repeat(28) + "5840" + "bb".repeat(64);
const CIP_UNSIGNED = "84" + "42dead" + "a0" + "f5f6";
const CIP_WS_MAP = "a1" + "00" + "81" + VKEY_WITNESS;
const hexOf = bytes => Array.from(bytes).map(b => b.toString(16).padStart(2, "0")).join("");

function mockApi({ networkId = 0, magic = 1, address = "addr_test1q" + "a".repeat(48) } = {}) {
  const calls = { signTx: [], submitTx: [], enable: 0 };
  return {
    calls,
    async getNetworkId() { return networkId; },
    async getNetworkMagic() { return magic; },
    async getChangeAddress() { return address; },
    async signTx(hex, partial) { calls.signTx.push({ hex, partial }); return CIP_WS_MAP; },
    async submitTx(hex) { calls.submitTx.push(hex); return VALID_TXID; },
  };
}
function mockProvider(name, api, extra = {}) {
  const state = { enables: 0 };
  return {
    state,
    name, icon: "data:image/svg+xml,x", apiVersion: "1.0.0",
    async enable() { state.enables++; return api; },
    ...extra,
  };
}

test("chain discovery: enumerates all CIP-30 providers, filters non-wallets", () => {
  const eternl = mockProvider("Eternl", mockApi());
  const lace = mockProvider("Lace", mockApi());
  const cardano = {
    eternl,
    lace,
    typo: { name: "NoEnable" },
    nameless: { enable: async () => mockApi() },
    junk: null,
    str: "nope",
    nami: undefined,
  };
  const found = discoverWallets(cardano);
  assert.deepEqual(found.map(w => w.id), ["eternl", "lace", "nameless"]);
  assert.equal(found[0].name, "Eternl");
  assert.equal(found[2].name, "nameless", "name falls back to extension id");
  assert.equal(found[0].apiVersion, "1.0.0");
  assert.deepEqual(discoverWallets(null), []);
  assert.deepEqual(discoverWallets(undefined), []);
  assert.deepEqual(discoverWallets({}), []);
});

test("chain connect: enable() snapshot, status text, truncated address, disconnect", async () => {
  const api = mockApi({ networkId: 0 });
  const provider = mockProvider("Eternl", api);
  const session = await connectWalletSession({ id: "eternl", name: "Eternl", apiVersion: "1.0.0", provider });
  assert.equal(provider.state.enables, 1);
  assert.equal(session.api, api);
  assert.equal(session.networkId, 0);
  assert.match(session.address, /^addr_test1q/);
  const status = walletStatusText(session);
  assert.match(status, /Chain: connected Eternl \(eternl\) networkId=0/);
  assert.match(status, /testnet-family/);
  assert.ok(truncateAddress(session.address).includes("…"));
  assert.equal(truncateAddress("short"), "short");
  // No-wallet status, disconnect clears the session api handle.
  assert.match(walletStatusText(null), /no wallet connected/);
  assert.equal(disconnectWalletSession(session), null);
  assert.equal(session.api, null);
  // enable() rejection propagates; non-provider rejected pre-enable.
  await assert.rejects(connectWalletSession({
    id: "bad", name: "Bad",
    provider: { enable: async () => { throw new Error("user declined"); } },
  }), /user declined/);
  await assert.rejects(connectWalletSession({ id: "x", provider: {} }), /no enable\(\)/);
});

test("chain submit via wallet api.submitTx: signTx + witness merge + submitTx", async () => {
  const api = mockApi({ networkId: 0, magic: 1 });
  const seen = [];
  const result = await signAndSubmitWithKalxas({
    api, txCborHex: CIP_UNSIGNED, network: "preprod",
    confirm: msg => { seen.push(msg); return true; },
    submitViaWallet: true,
  });
  assert.equal(result.ok, true, JSON.stringify(result));
  assert.equal(result.via, "wallet");
  assert.equal(result.txId, VALID_TXID);
  assert.equal(api.calls.signTx.length, 1);
  assert.equal(api.calls.signTx[0].partial, true);
  // Wallet received merged bytes: body preserved, witness spliced in.
  const submitted = api.calls.submitTx[0];
  assert.equal(submitted, "84" + "42dead" + CIP_WS_MAP + "f5f6");
  assert.equal(hexOf(mergeWitnessSetIntoTx(CIP_UNSIGNED, CIP_WS_MAP)), submitted);
});

test("chain submit via Kalxas REST: posts merged CBOR to allowlisted host", async () => {
  const api = mockApi({ networkId: 0, magic: 164 });
  const calls = [];
  const result = await signAndSubmitWithKalxas({
    api, txCborHex: CIP_UNSIGNED, network: "musashi",
    fetchImpl: async (url, init) => {
      calls.push({ url, init });
      return {
        status: 200,
        headers: { get: () => "application/json" },
        text: async () => JSON.stringify({ txId: VALID_TXID }),
        json: async () => ({ txId: VALID_TXID }),
      };
    },
    confirm: () => true,
  });
  assert.equal(result.ok, true, JSON.stringify(result));
  assert.equal(result.via, "kalxas");
  assert.equal(calls[0].url, "https://musashi.kalxas.rest/api/v0/tx/submit");
  assert.equal(hexOf(calls[0].init.body), "84" + "42dead" + CIP_WS_MAP + "f5f6");
});

test("chain witness merge: 3-element tx upgraded to Conway 4-element, keys sorted, sets preserved", () => {
  // Legacy 3-element unsigned tx merges into a 4-element Conway tx.
  const legacy = "83" + "42dead" + "a0" + "f4";
  assert.equal(hexOf(mergeWitnessSetIntoTx(legacy, CIP_WS_MAP)), "84" + "42dead" + CIP_WS_MAP + "f4f6");
  // Full signed-tx array (3-element) with identical body is upgraded too.
  const full3 = "83" + "42dead" + CIP_WS_MAP + "f4";
  assert.equal(hexOf(mergeWitnessSetIntoTx(legacy, full3)), "84" + "42dead" + CIP_WS_MAP + "f4f6");
  // Spend witness set {5: redeemers, 7: scripts} + wallet {0: vkeys}
  // merge without clobbering, canonical key order 0,5,7.
  const spendUnsigned = "84" + "42dead" + "a2" + "05" + "a0" + "07" + "a0" + "f5f6";
  assert.equal(
    hexOf(mergeWitnessSetIntoTx(spendUnsigned, CIP_WS_MAP)),
    "84" + "42dead" + "a3" + "00" + "81" + VKEY_WITNESS + "05" + "a0" + "07" + "a0" + "f5f6");
  // Tag-258 set on the unsigned side merges with a plain-array wallet
  // set under the same key, preserving the tag-258 encoding.
  const taggedUnsigned = "84" + "42dead" + "a1" + "00" + "d90102" + "81" + VKEY_WITNESS + "f5f6";
  assert.equal(
    hexOf(mergeWitnessSetIntoTx(taggedUnsigned, CIP_WS_MAP)),
    "84" + "42dead" + "a1" + "00" + "d90102" + "82" + VKEY_WITNESS + VKEY_WITNESS + "f5f6");
});

test("chain Kalxas 2xx banner (text/plain catch-all) fails closed, plain 64-hex accepted", async () => {
  const banner = {
    status: 200,
    headers: { get: () => "text/plain; charset=utf-8" },
    text: async () => "preview.kalxas.rest — Cardanoscan-compatible Kalxas API; use /api/v1/...",
    json: async () => { throw new Error("not json"); },
  };
  const rejected = await signAndSubmitWithKalxas({
    api: mockApi({ networkId: 0, magic: 2 }), txCborHex: CIP_UNSIGNED,
    network: "preview", fetchImpl: async () => banner, confirm: () => true,
  });
  assert.equal(rejected.ok, false, JSON.stringify(rejected));
  assert.match(rejected.error, /did not accept transaction/);
  assert.match(rejected.error, /nothing was submitted/);
  // Plain 64-hex body (bare or JSON string) IS a valid acceptance.
  for (const body of [VALID_TXID, JSON.stringify(VALID_TXID)]) {
    const ok = await signAndSubmitWithKalxas({
      api: mockApi({ networkId: 0, magic: 2 }), txCborHex: CIP_UNSIGNED,
      network: "preview", confirm: () => true,
      fetchImpl: async () => ({
        status: 200,
        headers: { get: () => "text/plain; charset=utf-8" },
        text: async () => body,
        json: async () => { throw new Error("not json"); },
      }),
    });
    assert.equal(ok.ok, true, JSON.stringify(ok));
    assert.equal(ok.txId, VALID_TXID);
  }
  // JSON 200 with no txId field also fails closed.
  const noId = await signAndSubmitWithKalxas({
    api: mockApi({ networkId: 0, magic: 2 }), txCborHex: CIP_UNSIGNED,
    network: "preview", confirm: () => true,
    fetchImpl: async () => ({
      status: 200,
      headers: { get: () => "application/json" },
      text: async () => JSON.stringify({ status: "ok" }),
      json: async () => ({ status: "ok" }),
    }),
  });
  assert.equal(noId.ok, false, JSON.stringify(noId));
});

test("chain mainnet guardrail: second REAL ADA confirmation required", async () => {
  const api = mockApi({ networkId: 1, magic: 764824073 });
  const seen = [];
  const cancelled = await signAndSubmitWithKalxas({
    api, txCborHex: CIP_UNSIGNED, network: "mainnet", submitViaWallet: true,
    confirm: msg => { seen.push(msg); return seen.length === 1; },
  });
  assert.equal(cancelled.ok, false);
  assert.equal(cancelled.cancelled, true);
  assert.match(seen[1], /REAL ADA/);
  assert.equal(api.calls.signTx.length, 0, "nothing signed when guardrail declined");
  const ok = await signAndSubmitWithKalxas({
    api: mockApi({ networkId: 1, magic: 764824073 }),
    txCborHex: CIP_UNSIGNED, network: "mainnet", submitViaWallet: true,
    confirm: () => true,
  });
  assert.equal(ok.ok, true);
});

test("chain tx extraction: bare hex, TextEnvelope JSON, binary bytes, rejects junk", () => {
  assert.equal(extractTxHex("  84A4DEAD "), "84a4dead");
  const envelope = JSON.stringify({ type: "TxUnsignedShelley", description: "", cborHex: "84a4dead" });
  assert.equal(extractTxHex(envelope), "84a4dead");
  assert.throws(() => extractTxHex(""), /no transaction CBOR/);
  assert.throws(() => extractTxHex("xyz"), /even-length hex/);
  assert.throws(() => extractTxHex(JSON.stringify({ type: "TxUnsignedShelley" })), /no cborHex/);
  assert.throws(() => extractTxHex("{not json"), /not valid JSON/);
  assert.equal(txHexFromBytes(new Uint8Array([0x84, 0xa4])), "84a4");
  assert.equal(txHexFromBytes(new Uint8Array([0x84, 0xa4]).buffer), "84a4");
  assert.throws(() => txHexFromBytes(new Uint8Array([])), /empty/);
});

test("chain tool host: chain-* verbs bridge to onChainRequest and deliver results", async () => {
  const results = [];
  const heap = new Uint8Array(65536);
  const module = {
    HEAPU8: heap,
    stringToNewUTF8: text => {
      const bytes = new TextEncoder().encode(text);
      heap.set(bytes, 128);
      heap[128 + bytes.length] = 0;
      return 128;
    },
    _free: () => {},
    _turbo_c_tool_result: (handle, id, code, ptr) => {
      results.push({ handle, id, code, text: readCString(module, ptr) });
      return 0;
    },
    _turbo_c_set_metrics: () => {},
    _turbo_c_get_breakpoints: () => 0,
  };
  let nextRequest = null;
  module._turbo_c_tool_request = () => {
    if (!nextRequest) return 0;
    const bytes = new TextEncoder().encode(nextRequest);
    heap.set(bytes, 512);
    heap[512 + bytes.length] = 0;
    return 512;
  };
  const verbs = [];
  const host = createCabolToolHost({
    FS: { readFile: () => "", writeFile: () => {} },
    module, handle: 7,
    onChainRequest: async verb => {
      verbs.push(verb);
      if (verb === "chain-status") return { ok: true, text: "Chain: connected Eternl (eternl) networkId=0" };
      if (verb === "chain-disconnect") return { ok: true, text: "Chain: disconnected Eternl (eternl)" };
      return { ok: false, text: "Chain: wallet dialog closed" };
    },
  });
  nextRequest = JSON.stringify({ id: 42, cli: "turbo-chain", verb: "chain-status", argv: ["turbo-chain", "chain-status", "x"], file: "x", out: null });
  assert.equal(await pollToolRequest(host), true);
  assert.deepEqual(verbs, ["chain-status"]);
  assert.equal(results[0].id, 42);
  assert.equal(results[0].code, 0);
  assert.match(results[0].text, /Chain: connected Eternl/);
  nextRequest = JSON.stringify({ id: 43, cli: "turbo-chain", verb: "chain-disconnect", argv: [], file: "x", out: null });
  assert.equal(await pollToolRequest(host), true);
  assert.equal(results[1].code, 0);
  assert.match(results[1].text, /Chain: disconnected/);
  nextRequest = JSON.stringify({ id: 44, cli: "turbo-chain", verb: "chain-connect", argv: [], file: "x", out: null });
  assert.equal(await pollToolRequest(host), true);
  assert.equal(results[2].code, 1, "cancelled connect delivers failure exit");
});

test("chain markup: NO HTML wallet overlay (native C dialog owns the UI)", () => {
  const html = readFileSync(join(root, "web", "index.html"), "utf8");
  assert.doesNotMatch(html, /id="wallet-open"/);
  assert.doesNotMatch(html, /id="wallet-panel"/);
  assert.doesNotMatch(html, /data-chain-tab=/);
  assert.doesNotMatch(html, /id="chain-lock-deploy"/);
  const css = readFileSync(join(root, "web", "terminal.css"), "utf8");
  assert.doesNotMatch(css, /\.wallet-panel/);
  assert.doesNotMatch(css, /\.tv-tab/);
  const terminal = readFileSync(join(root, "web", "terminal.js"), "utf8");
  assert.doesNotMatch(terminal, /querySelector\("#wallet-panel"\)/);
  assert.doesNotMatch(terminal, /#chain-script-hash/);
  assert.match(terminal, /handleChainVerb/);
  assert.match(terminal, /onChainRequest: handleChainVerb/);
  assert.match(terminal, /discoverWallets\(globalThis\.cardano\)/);
  assert.match(terminal, /chain-discover|chain-deploy-lock/);
  assert.match(terminal, /#submit\b/);
  assert.match(terminal, /openNativeChainDialog/);
});
