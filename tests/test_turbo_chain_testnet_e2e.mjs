// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
// Live on-chain E2E walkthrough for the Borland Chain dialog on Cardano
// Preview / Preprod: a real software CIP-30 wallet (window.cardano.
// caboltest) is injected into headless Chrome driving www/turbo under
// the production CSP. The Ed25519 key stays strictly in Node (seed from
// the payment.skey TextEnvelope, PKCS8-wrapped for node:crypto); the
// page only reaches it through Playwright-exposed sign/submit/utxo
// bindings. The walkthrough connects the wallet, compiles the CABOL
// Plutus V3 vesting contract, locks 2.0 tADA with an inline datum
// (beneficiary = wallet pkh, deadline elapsed), waits for on-chain
// confirmation via Kupo, then CEK-tests and spends the script UTxO
// back to the wallet on-chain.
// Run: node tests/test_turbo_chain_testnet_e2e.mjs --network preview
//      node tests/test_turbo_chain_testnet_e2e.mjs --network preprod
// Submission tries, in order: the local Ogmios shim tunnel, the
// network's public Ogmios (TURBO_OGMIOS_URL override), then a local
// cardano-node socket via cardano-cli (TURBO_NODE_SOCKET +
// TURBO_CARDANO_CLI). The local bean shim rejects submitTransaction
// with -32601 (no submitter configured), so the public endpoint is
// what accepts transactions in practice; every attempt is logged.

import assert from "node:assert/strict";
import { createPrivateKey, createPublicKey, sign as cryptoSign } from "node:crypto";
import { execFileSync } from "node:child_process";
import { existsSync } from "node:fs";
import { readFile, stat, writeFile } from "node:fs/promises";
import { createRequire } from "node:module";
import { homedir } from "node:os";
import { extname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";
import {
  DEFAULT_TX_PARAMS, PLUTUS_V3_COST_MODEL, bech32Decode, blake2b224, blake2b256,
  bytesToHex, cborArrayHeader, cborBytes, cborInt, cborMapHeader, cborSet, cborUint,
  concatBytes, encodePlutusDataJson, enterpriseScriptAddress, hexToBytes,
} from "../web/cardano_contract.js";

const turboRoot = resolve(fileURLToPath(new URL("..", import.meta.url)));
const cabolRoot = resolve(turboRoot, "..", "cabol");
const stagedTurbo = join(cabolRoot, "site/deploy/public/turbo");
const wwwTurbo = join(turboRoot, "www", "turbo");
const serveRoot = existsSync(join(wwwTurbo, "turbo_c.wasm")) ? wwwTurbo
  : existsSync(join(stagedTurbo, "turbo_c.wasm")) ? stagedTurbo : null;
assert.ok(serveRoot, "built turbo_c.wasm not found (run: nix develop -c make www-turbo)");

const argNet = (() => {
  const i = process.argv.indexOf("--network");
  return i >= 0 ? String(process.argv[i + 1] || "").toLowerCase() : "preview";
})();
assert.ok(argNet === "preview" || argNet === "preprod", `--network must be preview|preprod (got ${argNet})`);

const NETWORKS = {
  preview: {
    name: "preview", networkMagic: 2,
    kupo: "http://127.0.0.1:1442", ogmiosLocal: "http://127.0.0.1:1337",
    ogmiosPublic: process.env.TURBO_OGMIOS_URL || "https://preview-ogmios.onprem.ethernal.work",
    walletDir: join(homedir(), ".config/cabol/test-wallets/preview"),
  },
  preprod: {
    name: "preprod", networkMagic: 1,
    kupo: "http://127.0.0.1:1452", ogmiosLocal: "http://127.0.0.1:1347",
    ogmiosPublic: process.env.TURBO_OGMIOS_URL || null,
    walletDir: join(homedir(), ".config/cabol/test-wallets/preprod"),
  },
};
const NET = NETWORKS[argNet];
const LOCK_LOVELACE = 2000000n;
const COLLATERAL_LOVELACE = 5000000n;
const DEADLINE_MS = "1700000000000"; // 2023-11-14: already elapsed, unlockable now

const failures = [];
const check = (label, cond, extra = "") => {
  console.log(`${cond ? "PASS" : "FAIL"} ${label}${extra ? ` (${extra})` : ""}`);
  if (!cond) failures.push(label);
};
const sleep = ms => new Promise(r => setTimeout(r, ms));

// --- Production CSP (exact header block from the cabol deploy worker) ----
let CSP;
try {
  const workerJs = await readFile(join(cabolRoot, "site/deploy/worker.js"), "utf8");
  const block = workerJs.match(/const CSP = \[([\s\S]*?)\]\.join/);
  assert.ok(block, "worker.js CSP block not found");
  CSP = [...block[1].matchAll(/"([^"]+)"/g)].map(m => m[1]).join("; ");
} catch {
  const html = await readFile(join(turboRoot, "web", "index.html"), "utf8");
  CSP = html.match(/Content-Security-Policy" content="([^"]+)"/)[1];
}
assert.match(CSP, /'wasm-unsafe-eval'/);

// --- Wallet key material (Node only; seed bytes are never logged) --------
const skeyText = await readFile(join(NET.walletDir, "payment.skey"), "utf8");
const skey = JSON.parse(skeyText);
assert.equal(skey.type, "PaymentSigningKeyShelley_ed25519", "unexpected skey type");
const skeyHex = String(skey.cborHex || "").toLowerCase();
let seedHex = skeyHex;
if (skeyHex.startsWith("5820") && skeyHex.length === 68) seedHex = skeyHex.slice(4);
else if (skeyHex.length === 128) seedHex = skeyHex.slice(0, 64);
assert.match(seedHex, /^[0-9a-f]{64}$/, "skey seed must be 32 bytes (5820+seed or raw seed)");
const PKCS8_PREFIX = Buffer.from("302e020100300506032b657004220420", "hex");
const privKey = createPrivateKey({
  key: Buffer.concat([PKCS8_PREFIX, Buffer.from(seedHex, "hex")]), format: "der", type: "pkcs8",
});
const pubDer = createPublicKey(privKey).export({ format: "der", type: "spki" });
const vkeyBytes = new Uint8Array(pubDer.subarray(pubDer.length - 32));
const pkhHex = bytesToHex(blake2b224(vkeyBytes));
const pkhFile = (await readFile(join(NET.walletDir, "payment.pkh"), "utf8")).trim().toLowerCase();
check("derived payment key hash matches payment.pkh", pkhHex === pkhFile, pkhHex);
const addrText = (await readFile(join(NET.walletDir, "payment.addr"), "utf8")).trim();
const addrBytes = bech32Decode(addrText).data;
const enterpriseBytes = concatBytes([Uint8Array.of(0x60), hexToBytes(pkhHex, "pkh")]);
const enterpriseHex = bytesToHex(enterpriseBytes);
console.log(`network=${argNet} magic=${NET.networkMagic} pkh=${pkhHex} addr=${addrText}`);

// --- Minimal CBOR walker: raw byte slice of tx element 0 (the body) ------
function cborItemEnd(bytes, offset) {
  const initial = bytes[offset];
  const major = initial >> 5, info = initial & 0x1f;
  let pos = offset + 1;
  if (major === 7) {
    if (info === 25) pos += 2; else if (info === 26) pos += 4; else if (info === 27) pos += 8;
    return pos;
  }
  let arg;
  if (info < 24) arg = info;
  else if (info === 24) { arg = bytes[pos]; pos += 1; }
  else if (info === 25) { arg = (bytes[pos] << 8) | bytes[pos + 1]; pos += 2; }
  else if (info === 26) { arg = bytes.readUInt32BE(pos); pos += 4; }
  else if (info === 27) { let v = 0n; for (let i = 0; i < 8; i++) v = (v << 8n) | BigInt(bytes[pos + i]); arg = Number(v); pos += 8; }
  else if (info === 31) arg = null;
  else throw new Error("cbor walker: reserved additional information");
  if (major === 0 || major === 1) return pos;
  if (major === 2 || major === 3) {
    if (arg === null) { while (bytes[pos] !== 0xff) pos = cborItemEnd(bytes, pos); return pos + 1; }
    return pos + arg;
  }
  if (major === 4) {
    if (arg === null) { while (bytes[pos] !== 0xff) pos = cborItemEnd(bytes, pos); return pos + 1; }
    for (let i = 0; i < arg; i++) pos = cborItemEnd(bytes, pos);
    return pos;
  }
  if (major === 5) {
    if (arg === null) { while (bytes[pos] !== 0xff) { pos = cborItemEnd(bytes, pos); pos = cborItemEnd(bytes, pos); } return pos + 1; }
    for (let i = 0; i < arg; i++) { pos = cborItemEnd(bytes, pos); pos = cborItemEnd(bytes, pos); }
    return pos;
  }
  return cborItemEnd(bytes, pos); // tag
}
function txBodyRaw(txHex) {
  const bytes = Buffer.from(txHex, "hex");
  assert.ok(bytes[0] === 0x84 || bytes[0] === 0x83, "tx must be a 3/4-element CBOR array");
  const bodyEnd = cborItemEnd(bytes, 1);
  return { body: bytes.subarray(1, bodyEnd), whole: bytes };
}
function txIdOf(txHex) {
  return bytesToHex(blake2b256(new Uint8Array(txBodyRaw(txHex).body)));
}
function signTxNode(txHex) {
  const { body } = txBodyRaw(String(txHex).toLowerCase());
  const digest = Buffer.from(blake2b256(new Uint8Array(body)));
  const sig = cryptoSign(null, digest, privKey);
  assert.equal(sig.length, 64);
  const witnessEntry = concatBytes([
    cborArrayHeader(2), cborBytes(vkeyBytes), cborBytes(new Uint8Array(sig)),
  ]);
  const witnessArray = concatBytes([cborArrayHeader(1), witnessEntry]);
  return bytesToHex(concatBytes([cborMapHeader(1), cborUint(0n), witnessArray]));
}

// --- Kupo reads (with live Ogmios queryLedgerState/utxo fallback) ---------
async function ogmiosMatches(address) {
  for (const url of [NET.ogmiosPublic, NET.ogmiosLocal].filter(Boolean)) {
    try {
      const utxos = await ogmiosCall(url, "queryLedgerState/utxo", { addresses: [address] }, 20000);
      if (!Array.isArray(utxos)) continue;
      const tip = await ogmiosCall(url, "queryNetwork/tip", {}, 10000).catch(() => null);
      return utxos.map(u => {
        const assets = {};
        for (const [pol, names] of Object.entries(u.value || {})) {
          if (pol === "ada") continue;
          for (const [name, qty] of Object.entries(names || {})) {
            assets[name ? `${pol}.${name}` : pol] = Number(qty);
          }
        }
        return {
          transaction_id: u.transaction?.id,
          output_index: Number(u.index),
          value: { coins: Number(u.value?.ada?.lovelace ?? 0), assets },
          created_at: { slot_no: tip?.slot ?? null, header_hash: tip?.id ?? null },
        };
      });
    } catch { /* try next */ }
  }
  return null;
}
async function kupoMatches(address) {
  // Prefer fast live Ogmios queryLedgerState/utxo if available, else local Kupo.
  const viaOgmios = await ogmiosMatches(address);
  if (viaOgmios !== null) return viaOgmios;
  let lastErr;
  for (let attempt = 1; attempt <= 3; attempt++) {
    try {
      const res = await fetch(`${NET.kupo}/matches/${address}?unspent`, { signal: AbortSignal.timeout(10000) });
      if (!res.ok) throw new Error(`Kupo matches failed HTTP ${res.status}`);
      return await res.json();
    } catch (e) {
      lastErr = e;
      if (attempt < 3) await sleep(1500 * attempt);
    }
  }
  throw lastErr;
}
function encodeUtxoCbor(u) {
  const input = concatBytes([
    cborArrayHeader(2), cborBytes(hexToBytes(u.txHash, "txid")), cborUint(BigInt(u.index)),
  ]);
  const output = concatBytes([
    cborMapHeader(2), cborUint(0n), cborBytes(addrBytes),
    cborUint(1n), cborInt(BigInt(u.lovelace)),
  ]);
  return bytesToHex(concatBytes([cborArrayHeader(2), input, output]));
}
async function walletUtxos() {
  const rows = await kupoMatches(addrText);
  return rows.map(r => {
    const assets = Object.keys(r.value?.assets || {});
    assert.equal(assets.length, 0, `wallet UTxO carries assets (unsupported in E2E encoder): ${r.transaction_id}`);
    return { txHash: r.transaction_id, index: r.output_index, lovelace: BigInt(r.value.coins), created: r.created_at };
  });
}
const pureAda = list => list.filter(u => u.lovelace > 0n);
function collateralCandidate(list) {
  return pureAda(list).find(u => u.lovelace >= 5000000n && u.lovelace <= 50000000n) || null;
}
async function pollKupo(label, fn, timeoutMs = 240000) {
  const start = Date.now();
  let lastErr = "";
  for (;;) {
    const v = await fn().catch(e => {
      const msg = String(e?.message || e).slice(0, 160);
      if (msg !== lastErr) { lastErr = msg; console.log(`  …poll error (${label}): ${msg}`); }
      return null;
    });
    if (v) return v;
    if (Date.now() - start > timeoutMs) throw new Error(`timeout waiting for ${label}`);
    console.log(`  …waiting: ${label} (${Math.round((Date.now() - start) / 1000)}s)`);
    await sleep(4000);
  }
}

// --- Ogmios calls, protocol-parameter verification, submission ------------
async function ogmiosCall(url, method, params = {}, timeoutMs = 20000) {
  const res = await fetch(url, {
    method: "POST", headers: { "content-type": "application/json" },
    body: JSON.stringify({ jsonrpc: "2.0", id: 1, method, params }),
    signal: AbortSignal.timeout(timeoutMs),
  });
  const text = await res.text();
  let parsed = null;
  try { parsed = JSON.parse(text); } catch { /* keep text */ }
  if (parsed?.error) {
    const err = new Error(`Ogmios ${method} @ ${url} failed: ${text.slice(0, 500)}`);
    err.ogmiosError = parsed.error;
    throw err;
  }
  if (!res.ok) throw new Error(`Ogmios ${method} @ ${url} HTTP ${res.status}: ${text.slice(0, 300)}`);
  return parsed?.result;
}
function lovelaceOf(v) {
  if (typeof v === "number") return BigInt(v);
  if (v && typeof v === "object") {
    if (v.ada?.lovelace !== undefined) return BigInt(v.ada.lovelace);
    if (v.lovelace !== undefined) return BigInt(v.lovelace);
  }
  return BigInt(String(v));
}
function rationalOf(v) {
  if (typeof v === "number") return v;
  const m = /^(\d+)\/(\d+)$/.exec(String(v || ""));
  return m ? Number(m[1]) / Number(m[2]) : NaN;
}
async function verifyProtocolParams() {
  const urls = [NET.ogmiosPublic, NET.ogmiosLocal].filter(Boolean);
  let live = null, usedUrl = null, lastErr = null;
  for (const url of urls) {
    try { live = await ogmiosCall(url, "queryLedgerState/protocolParameters"); usedUrl = url; break; }
    catch (e) { lastErr = e; console.log(`  params via ${url}: unavailable (${e.message.slice(0, 160)})`); }
  }
  if (!live) {
    console.log(`  params: SKIP live verification (${lastErr?.message?.slice(0, 160)}); pinned Conway values stand`);
    return;
  }
  const cm = live.plutusCostModels?.["plutus:v3"];
  let diffs = -1;
  if (Array.isArray(cm)) {
    diffs = 0;
    for (let i = 0; i < cm.length; i++) if (cm[i] !== PLUTUS_V3_COST_MODEL[i]) diffs++;
    if (cm.length !== PLUTUS_V3_COST_MODEL.length) diffs += Math.abs(cm.length - PLUTUS_V3_COST_MODEL.length);
  }
  check(`live ${argNet} params from ${usedUrl}: PlutusV3 cost model`, diffs === 0, `len=${cm?.length} diffs=${diffs}`);
  check("live minFeeCoefficient/minFeeConstant", Number(live.minFeeCoefficient) === Number(DEFAULT_TX_PARAMS.minFeeA)
    && lovelaceOf(live.minFeeConstant) === DEFAULT_TX_PARAMS.minFeeB,
    `${live.minFeeCoefficient}/${lovelaceOf(live.minFeeConstant)}`);
  check("live minUtxoDepositCoefficient", Number(live.minUtxoDepositCoefficient) === Number(DEFAULT_TX_PARAMS.coinsPerUTxOByte),
    `${live.minUtxoDepositCoefficient}`);
  check("live collateralPercentage", Number(live.collateralPercentage) === Number(DEFAULT_TX_PARAMS.collateralPercentage),
    `${live.collateralPercentage}`);
  const pm = rationalOf(live.scriptExecutionPrices?.memory), ps = rationalOf(live.scriptExecutionPrices?.cpu);
  check("live scriptExecutionPrices", pm === DEFAULT_TX_PARAMS.priceMemory && ps === DEFAULT_TX_PARAMS.priceSteps,
    `${pm}/${ps}`);
}
// Ogmios v7 (Ethernal) rejects the 3-element [body, witnesses, isValid]
// form ("Expected 3, but found 4") and accepts the canonical GenTx
// encoding [body, witnesses, isValid, aux=null] that cardano-cli emits.
// The ledger accepts both; normalize at the Ogmios boundary only.
function toGenTx4(txHex) {
  const bytes = Buffer.from(txHex, "hex");
  if (bytes[0] === 0x83) return bytesToHex(concatBytes([Uint8Array.of(0x84), bytes.subarray(1), Uint8Array.of(0xf6)]));
  return txHex;
}
async function submitViaOgmios(url, signedHex) {
  const result = await ogmiosCall(url, "submitTransaction", { transaction: { cbor: toGenTx4(signedHex) } }, 30000);
  const txId = result?.transaction?.id;
  assert.match(String(txId || ""), /^[0-9a-f]{64}$/, `Ogmios submit returned no tx id: ${JSON.stringify(result).slice(0, 200)}`);
  return txId;
}
async function submitViaLocalNode(signedHex) {
  const socket = process.env.TURBO_NODE_SOCKET;
  const cli = process.env.TURBO_CARDANO_CLI
    || "/nix/store/1q0xh35zp20pfdfccnm0myw9d9vvp2gl-cardano-cli-exe-cardano-cli-11.7.0.0/bin/cardano-cli";
  assert.ok(socket && existsSync(socket), "TURBO_NODE_SOCKET not set to a live node socket");
  assert.ok(existsSync(cli), `cardano-cli not found at ${cli}`);
  const file = `/tmp/turbo-e2e-signed-${argNet}.cbor`;
  await writeFile(file, Buffer.from(signedHex, "hex"));
  const out = execFileSync(cli, ["conway", "transaction", "submit", "--tx-file", file,
    "--testnet-magic", String(NET.networkMagic)],
    { env: { ...process.env, CARDANO_NODE_SOCKET_PATH: socket }, encoding: "utf8", timeout: 60000 });
  console.log(`  local node submit: ${String(out).trim().slice(0, 200)}`);
  return txIdOf(signedHex);
}
async function submitTxNode(signedHex) {
  const attempts = [];
  if (NET.ogmiosLocal) attempts.push(["local-shim", () => submitViaOgmios(NET.ogmiosLocal, signedHex)]);
  if (NET.ogmiosPublic) attempts.push(["public-ogmios", () => submitViaOgmios(NET.ogmiosPublic, signedHex)]);
  if (process.env.TURBO_NODE_SOCKET) attempts.push(["local-node", () => submitViaLocalNode(signedHex)]);
  const errors = [];
  for (const [via, fn] of attempts) {
    try {
      const txId = await fn();
      const local = txIdOf(signedHex);
      console.log(`submitted via ${via}: ${txId}${local !== txId ? ` (local txid ${local} MISMATCH)` : ""}`);
      return { txId, via };
    } catch (e) {
      console.log(`submit via ${via} rejected: ${e.message.slice(0, 400)}`);
      errors.push(`${via}: ${e.message.slice(0, 300)}`);
    }
  }
  // Dump the rejected signed tx for offline Ogmios evaluate/debug.
  const dump = `/tmp/turbo-e2e-rejected-${argNet}.cbor`;
  await writeFile(dump, signedHex).catch(() => {});
  console.log(`rejected signed tx dumped to ${dump} (${signedHex.length / 2} bytes, txId ${txIdOf(signedHex)})`);
  if (NET.ogmiosPublic) {
    try {
      const ev = await ogmiosCall(NET.ogmiosPublic, "evaluateTransaction", { transaction: { cbor: toGenTx4(signedHex) } }, 30000);
      console.log(`evaluateTransaction: ${JSON.stringify(ev).slice(0, 1500)}`);
    } catch (e) { console.log(`evaluateTransaction failed: ${e.message.slice(0, 800)}`); }
  }
  throw new Error(`all submission routes rejected the transaction -> ${errors.join(" | ")}`);
}
async function tipSlot() {
  for (const url of [NET.ogmiosPublic, NET.ogmiosLocal].filter(Boolean)) {
    try { const t = await ogmiosCall(url, "queryNetwork/tip"); if (t?.slot) return Number(t.slot); } catch { /* next */ }
  }
  const h = await (await fetch(`${NET.kupo}/health`, { signal: AbortSignal.timeout(10000) })).json();
  return Number(h.most_recent_checkpoint);
}

// --- One-time collateral split (plain self-transfer, Node-signed) ----------
function buildSplitTx(input) {
  const linearFee = size => DEFAULT_TX_PARAMS.minFeeB
    + DEFAULT_TX_PARAMS.minFeeA * (BigInt(size) + DEFAULT_TX_PARAMS.feeSizePadBytes);
  const out = lovelace => concatBytes([
    cborMapHeader(2), cborUint(0n), cborBytes(addrBytes), cborUint(1n), cborInt(lovelace),
  ]);
  const inputEnc = concatBytes([
    cborArrayHeader(2), cborBytes(hexToBytes(input.txHash, "txid")), cborUint(BigInt(input.index)),
  ]);
  let fee = linearFee(512);
  for (let i = 0; i < 12; i++) {
    const change = input.lovelace - COLLATERAL_LOVELACE - fee;
    assert.ok(change > 2000000n, "split change below minUTxO");
    const body = concatBytes([
      cborMapHeader(3),
      cborUint(0n), cborSet([inputEnc]),
      cborUint(1n), concatBytes([cborArrayHeader(2), out(COLLATERAL_LOVELACE), out(change)]),
      cborUint(2n), cborInt(fee),
    ]);
    const next = linearFee(body.length + 256);
    if (next === fee) {
      const tx = concatBytes([cborArrayHeader(4), body, Uint8Array.of(0xa0), Uint8Array.of(0xf5, 0xf6)]);
      return { txHex: bytesToHex(tx), fee };
    }
    fee = next;
  }
  throw new Error("split fee did not converge");
}
async function signedTxHex(unsignedHex) {
  const witness = signTxNode(unsignedHex);
  const { body } = txBodyRaw(unsignedHex);
  const tx = concatBytes([
    cborArrayHeader(4), new Uint8Array(body), hexToBytes(witness, "witness"), Uint8Array.of(0xf5, 0xf6),
  ]);
  return bytesToHex(tx);
}
async function ensureCollateral() {
  let list = await walletUtxos();
  const total = list.reduce((s, u) => s + u.lovelace, 0n);
  console.log(`wallet ${argNet}: ${list.length} UTxO(s), total ${total} lovelace`);
  assert.ok(total >= 100000000n, "wallet balance too low for E2E (need >= 100 ADA)");
  if (pureAda(list).length >= 2 && collateralCandidate(list)) {
    console.log("collateral already present, no split needed");
    return list;
  }
  const input = pureAda(list).sort((a, b) => (a.lovelace < b.lovelace ? 1 : -1))[0];
  assert.ok(input && input.lovelace > COLLATERAL_LOVELACE + 3000000n, "no single UTxO large enough to split");
  const { txHex } = buildSplitTx(input);
  const signed = await signedTxHex(txHex);
  const { txId } = await submitTxNode(signed);
  console.log(`collateral split tx: ${txId}`);
  list = await pollKupo("collateral split confirmed", async () => {
    const l = await walletUtxos();
    return (pureAda(l).length >= 2 && collateralCandidate(l)) ? l : null;
  });
  console.log(`after split: ${list.length} UTxO(s)`);
  return list;
}

// --- Static server for www/turbo under the production CSP ------------------
const MIME = { ".js": "application/javascript; charset=utf-8", ".mjs": "application/javascript; charset=utf-8",
  ".wasm": "application/wasm", ".html": "text/html; charset=utf-8", ".css": "text/css; charset=utf-8",
  ".svg": "image/svg+xml", ".json": "application/json; charset=utf-8" };
const { createServer } = await import("node:http");
const server = createServer(async (req, res) => {
  res.setHeader("Content-Security-Policy", CSP);
  const url = new URL(req.url, "http://127.0.0.1");
  try {
    if (url.pathname === "/favicon.ico") { res.statusCode = 204; return res.end(); }
    const rel = url.pathname.replace(/^\/turbo\//, "");
    const rootDir = url.pathname.startsWith("/runtime/") ? join(serveRoot, "..") : serveRoot;
    const file = join(rootDir, url.pathname.startsWith("/runtime/") ? url.pathname.slice(1) : rel);
    if (file.startsWith(rootDir) && existsSync(file) && (await stat(file)).isFile()) {
      res.setHeader("Content-Type", MIME[extname(file)] || "application/octet-stream");
      return res.end(await readFile(file));
    }
    if (url.pathname === "/turbo/") {
      res.setHeader("Content-Type", "text/html; charset=utf-8");
      return res.end(await readFile(join(serveRoot, "index.html")));
    }
    res.statusCode = 404; res.end("not found");
  } catch (err) { res.statusCode = 500; res.end(String(err)); }
});
await new Promise(r => server.listen(0, "127.0.0.1", r));
const base = `http://127.0.0.1:${server.address().port}`;
console.log(`serving ${base}/turbo/`);

async function loadChromium() {
  const require = createRequire(import.meta.url);
  for (const cand of process.env.PLAYWRIGHT_MODULE ? [process.env.PLAYWRIGHT_MODULE] : ["playwright", "playwright-core"]) {
    try {
      const loaded = require(cand);
      const api = loaded.chromium?.launch ? loaded : loaded.default;
      if (api?.chromium?.launch) return api.chromium;
    } catch { /* try next */ }
  }
  throw new Error("playwright/chromium not available (run inside nix develop)");
}

// --- Main walkthrough ---------------------------------------------------------
const datumHex = bytesToHex(encodePlutusDataJson({
  constructor: 0,
  fields: [{ bytes: pkhHex }, { int: DEADLINE_MS }],
}));
console.log(`vesting datum CBOR: ${datumHex}`);

let browser = null;
const summary = { network: argNet };
try {
  await verifyProtocolParams();
  await ensureCollateral();

  const chromium = await loadChromium();
  browser = await chromium.launch({ headless: true, channel: "chromium", timeout: 120000 })
    .catch(() => chromium.launch({ headless: true, timeout: 120000 }));
  const context = await browser.newContext({ viewport: { width: 1100, height: 760 } });
  const page = await context.newPage();
  const consoleErrors = [];
  page.on("console", msg => { if (msg.type() === "error") consoleErrors.push(msg.text()); });
  page.on("pageerror", err => consoleErrors.push(String(err?.message || err)));

  // Node-side wallet bindings (the seed never enters the page).
  await page.exposeFunction("__cabolSignTx", async (txHex) => signTxNode(txHex));
  await page.exposeFunction("__cabolSubmitTx", async (signedHex) => {
    const { txId } = await submitTxNode(signedHex);
    return txId;
  });
  await page.exposeFunction("__cabolGetUtxos", async () => (await walletUtxos()).map(encodeUtxoCbor));
  await page.exposeFunction("__cabolGetCollateral", async () => {
    const c = collateralCandidate(await walletUtxos());
    return c ? [encodeUtxoCbor(c)] : [];
  });

  await page.addInitScript(({ magic, enterprise, pkh }) => {
    window.confirm = () => true;
    window.__txLog = [];
    window.__signLog = [];
    const api = {
      async getNetworkId() { return 0; },
      async getNetworkMagic() { return magic; },
      async getChangeAddress() { return enterprise; },
      async getUsedAddresses() { return [enterprise]; },
      async getUtxos() { return await window.__cabolGetUtxos(); },
      async getCollateral() { return await window.__cabolGetCollateral(); },
      async getPaymentKeyHash() { return pkh; },
      async signTx(txHex, partial) {
        window.__signLog.push({ len: String(txHex).length, partial });
        return await window.__cabolSignTx(txHex, partial);
      },
      async submitTx(signedHex) {
        const txId = await window.__cabolSubmitTx(signedHex);
        window.__txLog.push(txId);
        return txId;
      },
    };
    window.cardano = {
      caboltest: {
        name: "CabolTest", icon: "", apiVersion: "1.0.0",
        async enable() { return api; },
      },
    };
  }, { magic: NET.networkMagic, enterprise: enterpriseHex, pkh: pkhHex });

  await page.goto(`${base}/turbo/index.html?test=1`, { waitUntil: "domcontentloaded", timeout: 60000 });
  await page.waitForFunction(() => window.__turboPreview?.running === true, null, { timeout: 60000, polling: "raf" });
  check("page boots under production CSP", true);

  const screenJoin = () => page.evaluate(() => {
    try { return (window.__turboPreview?.screen || []).join("\n"); } catch { return ""; }
  });
  const waitScreen = async (re, timeout = 30000) => {
    await page.waitForFunction(src => {
      try { return new RegExp(src).test((window.__turboPreview?.screen || []).join("\n")); }
      catch { return false; }
    }, re.source, { timeout, polling: "raf" });
  };
  const tabTo = async (n) => {
    for (let i = 0; i < n; i++) { await page.keyboard.press("Tab"); await page.waitForTimeout(120); }
  };
  const openChainItem = async (downs) => {
    await page.locator("#editor-input").focus();
    await page.keyboard.press("F10");
    await page.waitForTimeout(300);
    for (let i = 0; i < 6; i++) { await page.keyboard.press("ArrowRight"); await page.waitForTimeout(150); }
    for (let i = 0; i < downs; i++) await page.keyboard.press("ArrowDown");
    await page.keyboard.press("Enter");
  };
  const clearAndType = async (text) => {
    await page.keyboard.press("End");
    for (let i = 0; i < 16; i++) await page.keyboard.press("Backspace");
    if (text) await page.keyboard.type(text);
    await page.waitForTimeout(150);
  };
  const txLog = () => page.evaluate(() => window.__txLog || []);

  // 1. Wallet tab: connect caboltest, set network, verify session facts.
  await openChainItem(0);
  await waitScreen(/1 Wallet/);
  await waitScreen(/CabolTest/);
  check("native wallet list shows caboltest", true);
  await page.keyboard.press("Enter");
  await waitScreen(/CabolTest \(caboltest\)/);
  check("wallet connected in native dialog", true);
  const connected = await page.evaluate(() => window.__turboPreview.chain.connected());
  check("probe session is caboltest on testnet", connected?.id === "caboltest" && connected?.networkId === 0,
    JSON.stringify(connected));
  // Network control is index 1 on the Wallet tab; cycle order is
  // preprod -> preview -> musashi -> mainnet (dialog default preprod).
  await tabTo(1);
  if (argNet === "preview") await page.keyboard.press("ArrowRight");
  await page.waitForTimeout(400);
  const walletScreen = await screenJoin();
  console.log("wallet screen tail:", walletScreen.split("\n").filter(l => l.trim()).slice(-14).join(" | ").slice(0, 600));
  check(`dialog network is ${argNet}`, new RegExp(argNet).test(walletScreen));

  // 2. Deploy tab: compile, set vesting datum, lock 2.0 tADA.
  await page.keyboard.press("Alt+2");
  await waitScreen(/2 Deploy/);
  await waitScreen(/Script\s+:\s*[0-9a-f]{56}/, 90000);
  const deployScreen = await screenJoin();
  const scriptHash = deployScreen.match(/Script\s+:\s*([0-9a-f]{56})/)?.[1];
  assert.ok(scriptHash, "script hash not rendered on Deploy tab");
  // The dialog renders the script address truncated to the field
  // width (57 cols), which fails bech32 checksum at Kupo; derive
  // the full enterprise address from the rendered script hash.
  const scriptAddr = enterpriseScriptAddress(scriptHash, argNet).address;
  const screenAddr = deployScreen.match(/addr_test1w[0-9a-z]+/)?.[0];
  assert.ok(screenAddr && scriptAddr.startsWith(screenAddr.slice(0, 40)),
    "script address not rendered on Deploy tab (prefix mismatch)");
  summary.scriptHash = scriptHash; summary.scriptAddr = scriptAddr;
  check("Deploy auto-compiles vesting contract", true, `${scriptHash} ${scriptAddr}`);
  await tabTo(2); // Amount(1) -> Datum(2)
  await clearAndType(datumHex);
  await tabTo(3); // Network(3), Recompile(4), Deploy(5)
  await page.keyboard.press("Enter");
  await page.waitForFunction(() => (window.__txLog || []).length >= 1, null, { timeout: 120000, polling: "raf" })
    .catch(async () => {
      console.log("deploy debug screen:\n" + await screenJoin());
      console.log("sign log:", JSON.stringify(await page.evaluate(() => window.__signLog)));
      await page.screenshot({ path: `/tmp/turbo-e2e-${argNet}-deploy-debug.png` });
      throw new Error("lock transaction was not submitted by the dialog");
    });
  const lockTxHash = (await txLog())[0];
  assert.match(lockTxHash, /^[0-9a-f]{64}$/);
  summary.lockTxHash = lockTxHash;
  check("lock submitted, real tx hash captured", true, lockTxHash);
  const lockRow = await pollKupo(`lock UTxO ${lockTxHash}#0 confirmed`, async () => {
    const rows = await kupoMatches(scriptAddr);
    const hit = rows.find(r => r.transaction_id === lockTxHash && r.output_index === 0);
    return hit || null;
  });
  summary.lockSlot = lockRow.created_at?.slot_no;
  summary.lockBlock = lockRow.created_at?.header_hash;
  check("lockTxHash#0 confirmed on-chain", true, `slot=${summary.lockSlot} block=${summary.lockBlock}`);
  await page.screenshot({ path: `/tmp/turbo-e2e-${argNet}-locked.png` });

  // 3. Interact tab: datum + slots, CEK check, on-chain spend.
  await page.keyboard.press("Alt+3");
  await waitScreen(/3 Interact/);
  await waitScreen(/UTxO/);
  const interactScreen = await screenJoin();
  check("lock UTxO auto-populated in Interact", interactScreen.includes(lockTxHash.slice(0, 32)),
    interactScreen.includes(lockTxHash.slice(0, 32)) ? "found" : interactScreen.slice(-500));
  summary.lovelaceField = interactScreen.match(/Lovelace\s*:?\s*(\d+)/i)?.[1] || null;
  await tabTo(2); // Lovelace(1) -> Datum(2)
  await clearAndType(datumHex);
  const slot = await tipSlot();
  const slotsText = `${slot}..${slot + 3600}`;
  await tabTo(3); // Redeemer(3), Recipient(4), ReqSigner(5)
  await page.keyboard.press("Space"); // enable [X] Req Signer for vesting beneficiary
  await tabTo(3); // RefScript(6), RefUTxO(7), Slots(8)
  await clearAndType(slotsText);
  console.log(`validity slots: ${slotsText}`);
  await tabTo(1); // Test Local CEK(9)
  await page.keyboard.press("Enter");
  try {
    await waitScreen(/CEK Test : (accept|reject).*cpu=\d+/i, 90000);
    const cekLine = (await screenJoin()).match(/CEK Test :[^\n]*/i)?.[0];
    summary.cek = cekLine || null;
    check("CEK check ran in dialog", true, cekLine || "");
  } catch {
    console.log("cek debug screen:\n" + await screenJoin());
    check("CEK check ran in dialog", false, "no verdict rendered (spend still attempted)");
  }
  await page.keyboard.press("Tab"); // Spend On-Chain(10)
  await page.keyboard.press("Enter");
  await page.waitForFunction(() => (window.__txLog || []).length >= 2, null, { timeout: 120000, polling: "raf" })
    .catch(async () => {
      console.log("spend debug screen:\n" + await screenJoin());
      console.log("tx log:", JSON.stringify(await txLog()));
      await page.screenshot({ path: `/tmp/turbo-e2e-${argNet}-spend-debug.png` });
      throw new Error("spend transaction was not submitted by the dialog");
    });
  const spendTxHash = (await txLog())[1];
  assert.match(spendTxHash, /^[0-9a-f]{64}$/);
  summary.spendTxHash = spendTxHash;
  check("spend submitted, real tx hash captured", true, spendTxHash);
  const spendRow = await pollKupo(`spend ${spendTxHash} confirmed`, async () => {
    const rows = await kupoMatches(addrText);
    return rows.find(r => r.transaction_id === spendTxHash) || null;
  });
  summary.spendSlot = spendRow.created_at?.slot_no;
  summary.spendBlock = spendRow.created_at?.header_hash;
  check("spendTxHash confirmed on-chain", true, `slot=${summary.spendSlot} block=${summary.spendBlock}`);
  const lockSpent = await pollKupo(`lock ${lockTxHash}#0 spent`, async () => {
    const rows = await kupoMatches(scriptAddr);
    return rows.every(r => !(r.transaction_id === lockTxHash && r.output_index === 0)) ? true : null;
  });
  check("lockTxHash#0 spent by unlock", lockSpent === true);
  await page.screenshot({ path: `/tmp/turbo-e2e-${argNet}-spent.png` });
  await page.keyboard.press("Escape");
  const cspErrors = consoleErrors.filter(t => /Content Security Policy|EvalError|Refused to parse|Refused to execute/i.test(t));
  check("zero CSP/EvalError console errors", cspErrors.length === 0, cspErrors[0] || "");
  await context.close();
} catch (err) {
  failures.push(`fatal: ${err?.message || err}`);
  console.log(`FAIL fatal: ${err?.stack || err}`);
} finally {
  if (browser) await browser.close().catch(() => {});
  server.close();
}
console.log(`\n=== ${argNet.toUpperCase()} E2E SUMMARY ===`);
console.log(JSON.stringify(summary, null, 2));
if (failures.length) {
  console.log(`\nTESTNET E2E (${argNet}): ${failures.length} FAILURE(S)`);
  process.exit(1);
}
console.log(`\nTESTNET E2E (${argNet}): ALL PASS`);
