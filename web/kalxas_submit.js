// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
//
// CIP-30 wallet signing + kalxas.rest transaction submission across
// the four supported networks (mainnet / preprod / preview / musashi).
// Fail-closed by construction:
//  - submit endpoints come only from the fixed allowlist below
//    (https://<network>.kalxas.rest/api/v0/tx/submit); arbitrary hosts,
//    http:, credentials, ports, query and fragment are rejected;
//  - the selected network is checked against the wallet's networkId
//    and, when the wallet exposes it, its network magic (164 for
//    Musashi) before anything is signed;
//  - signing/submitting requires an explicit confirm() callback, and
//    mainnet requires a second, prominent real-ADA confirmation;
//  - HTTP 404/503 (submit route not deployed), network errors and
//    wallet rejections resolve to a structured {ok:false,...} result
//    instead of throwing into the page.

export const KALXAS_NETWORKS = Object.freeze({
  mainnet: Object.freeze({ name: "mainnet", networkId: 1, networkMagic: 764824073 }),
  preprod: Object.freeze({ name: "preprod", networkId: 0, networkMagic: 1 }),
  preview: Object.freeze({ name: "preview", networkId: 0, networkMagic: 2 }),
  musashi: Object.freeze({ name: "musashi", networkId: 0, networkMagic: 164 }),
});

// Musashi is the custom-network (magic 164) deployment; keep the
// constant named so tests and callers cannot drift from the contract.
export const MUSASHI_NETWORK_MAGIC = 164;

const SUBMIT_PATH = "/api/v0/tx/submit";
const MAX_TX_HEX_CHARS = 512 * 1024;
export const MAINNET_CONFIRM_TEXT =
  "MAINNET — REAL ADA: sign and submit this transaction on Cardano mainnet?\n" +
  "It will spend real funds if the wallet signs it. Continue only if the " +
  "network, inputs and outputs are exactly what you intend.";

export function networkFor(name) {
  const network = KALXAS_NETWORKS[String(name || "").toLowerCase()];
  if (!network) {
    throw new Error(`kalxas submit: unknown network ${JSON.stringify(String(name))} (expected mainnet, preprod, preview or musashi)`);
  }
  return network;
}

export function submitUrlForNetwork(name) {
  const network = networkFor(name);
  return `https://${network.name}.kalxas.rest${SUBMIT_PATH}`;
}

const ALLOWED_HOSTS = new Map(
  Object.values(KALXAS_NETWORKS).map(n => [`${n.name}.kalxas.rest`, n.name]));

// Strict allowlist check for a fully-qualified submit URL. Returns the
// network descriptor on success; throws on any deviation.
export function validateKalxasSubmitUrl(value) {
  let url;
  try { url = new URL(String(value)); }
  catch { throw new Error(`kalxas submit: endpoint does not parse: ${JSON.stringify(String(value).slice(0, 80))}`); }
  if (url.protocol !== "https:") throw new Error("kalxas submit: endpoint must be https");
  if (url.username || url.password) throw new Error("kalxas submit: endpoint must not carry credentials");
  if (url.port && url.port !== "443") throw new Error("kalxas submit: endpoint must use the default HTTPS port");
  if (url.search || url.hash) throw new Error("kalxas submit: endpoint must not carry a query or fragment");
  if (url.pathname !== SUBMIT_PATH) throw new Error(`kalxas submit: endpoint path must be ${SUBMIT_PATH}`);
  const name = ALLOWED_HOSTS.get(url.hostname.toLowerCase());
  if (!name) throw new Error(`kalxas submit: host ${JSON.stringify(url.hostname)} is not on the kalxas.rest allowlist`);
  if (url.hostname.toLowerCase() !== `${name}.kalxas.rest`) throw new Error("kalxas submit: host mismatch");
  return networkFor(name);
}

function hexToBytes(hex) {
  const clean = String(hex).replace(/\s+/g, "");
  if (!clean || clean.length % 2 !== 0 || !/^[0-9a-fA-F]+$/.test(clean)) {
    throw new Error("kalxas submit: transaction CBOR must be non-empty even-length hex");
  }
  if (clean.length > MAX_TX_HEX_CHARS) throw new Error("kalxas submit: transaction CBOR exceeds size bound");
  const out = new Uint8Array(clean.length / 2);
  for (let i = 0; i < out.length; i++) out[i] = parseInt(clean.slice(i * 2, i * 2 + 2), 16);
  return out;
}

async function walletNetworkCheck(api, network) {
  if (typeof api?.getNetworkId !== "function") {
    throw new Error("kalxas submit: wallet does not expose getNetworkId(); refusing to sign");
  }
  const networkId = await api.getNetworkId();
  if (networkId !== network.networkId) {
    throw new Error(
      `kalxas submit: wallet is on networkId ${networkId} but ${network.name} requires networkId ${network.networkId}; switch the wallet network first`);
  }
  if (typeof api.getNetworkMagic === "function") {
    const magic = await api.getNetworkMagic();
    if (magic !== network.networkMagic) {
      throw new Error(
        `kalxas submit: wallet reports network magic ${magic} but ${network.name} requires ${network.networkMagic}; switch the wallet network first`);
    }
  }
}

function describeHttpFailure(status) {
  if (status === 404 || status === 503) {
    return `kalxas submit endpoint returned ${status}: /api/v0/tx/submit is not deployed on this network yet; nothing was submitted`;
  }
  return `kalxas submit endpoint returned HTTP ${status}; nothing was submitted`;
}

// --- Minimal fail-closed CBOR (CIP-30 witness-set merge) --------------------
// CIP-30 api.signTx() returns ONLY a CBOR transaction_witness_set (a map),
// not a complete signed transaction. mergeWitnessSetIntoTx() splices those
// witness entries into the unsigned tx's witness set (element 1) while
// preserving the tx_body element byte-for-byte, so the tx hash and the
// signatures computed over it stay valid. Some mock wallets instead return
// a full [body, witness_set, is_valid, aux] array; that shape is accepted
// only when its body bytes are byte-identical to the unsigned body.
// Anything malformed, truncated, trailing, indefinite at the tx/witness
// level, or body-mismatched is rejected (fail closed).

function cborToBytes(value, what) {
  if (value instanceof Uint8Array) return value;
  if (value instanceof ArrayBuffer) return new Uint8Array(value);
  if (ArrayBuffer.isView(value)) return new Uint8Array(value.buffer, value.byteOffset, value.byteLength);
  if (typeof value === "string") return hexToBytes(value);
  throw new Error(`kalxas submit: ${what} must be bytes or hex`);
}

function parseCborItem(bytes, offset, depth = 0) {
  if (depth > 64) throw new Error("kalxas submit: CBOR nesting too deep");
  const start = offset;
  if (offset >= bytes.length) throw new Error("kalxas submit: truncated CBOR");
  const initial = bytes[offset++];
  const major = initial >> 5;
  const info = initial & 0x1f;
  let arg;
  let indefinite = false;
  if (info < 24) arg = info;
  else if (info === 24) {
    if (offset >= bytes.length) throw new Error("kalxas submit: truncated CBOR");
    arg = bytes[offset++];
  } else if (info === 25) {
    if (major === 7) { // float16 payload
      if (offset + 2 > bytes.length) throw new Error("kalxas submit: truncated CBOR");
      offset += 2; arg = 0;
    } else {
      if (offset + 2 > bytes.length) throw new Error("kalxas submit: truncated CBOR");
      arg = (bytes[offset] << 8) | bytes[offset + 1]; offset += 2;
    }
  } else if (info === 26) {
    if (major === 7) {
      if (offset + 4 > bytes.length) throw new Error("kalxas submit: truncated CBOR");
      offset += 4; arg = 0;
    } else {
      if (offset + 4 > bytes.length) throw new Error("kalxas submit: truncated CBOR");
      arg = ((bytes[offset] * 0x1000000) + ((bytes[offset + 1] << 16) | (bytes[offset + 2] << 8) | bytes[offset + 3])) >>> 0;
      offset += 4;
    }
  } else if (info === 27) {
    if (major === 7) {
      if (offset + 8 > bytes.length) throw new Error("kalxas submit: truncated CBOR");
      offset += 8; arg = 0;
    } else {
      if (offset + 8 > bytes.length) throw new Error("kalxas submit: truncated CBOR");
      let v = 0n;
      for (let i = 0; i < 8; i++) v = (v << 8n) | BigInt(bytes[offset + i]);
      arg = v; offset += 8;
    }
  } else if (info === 31) {
    if (major === 7) { // break
      return { major, arg: null, start, end: offset, indefinite: false, items: null, pairs: null };
    }
    indefinite = true; arg = null;
  } else {
    throw new Error("kalxas submit: malformed CBOR (reserved additional information)");
  }
  const node = { major, arg, start, end: offset, indefinite, items: null, pairs: null };
  if (major === 2 || major === 3) {
    if (indefinite) {
      node.items = [];
      for (;;) {
        if (offset >= bytes.length) throw new Error("kalxas submit: truncated CBOR (unterminated indefinite string)");
        if (bytes[offset] === 0xff) { offset++; break; }
        const chunk = parseCborItem(bytes, offset, depth + 1);
        if (chunk.major !== major) throw new Error("kalxas submit: malformed CBOR (indefinite string chunk type)");
        node.items.push(chunk); offset = chunk.end;
      }
    } else {
      const len = typeof arg === "bigint" ? Number(arg) : arg;
      if (!Number.isSafeInteger(len) || len < 0 || offset + len > bytes.length) {
        throw new Error("kalxas submit: truncated CBOR (byte/text string overruns input)");
      }
      offset += len;
    }
  } else if (major === 4) {
    node.items = [];
    if (indefinite) {
      for (;;) {
        if (offset >= bytes.length) throw new Error("kalxas submit: truncated CBOR (unterminated indefinite array)");
        if (bytes[offset] === 0xff) { offset++; break; }
        const item = parseCborItem(bytes, offset, depth + 1);
        node.items.push(item); offset = item.end;
      }
    } else {
      const len = typeof arg === "bigint" ? Number(arg) : arg;
      if (!Number.isSafeInteger(len) || len < 0) throw new Error("kalxas submit: malformed CBOR (array length)");
      for (let i = 0; i < len; i++) {
        const item = parseCborItem(bytes, offset, depth + 1);
        node.items.push(item); offset = item.end;
      }
    }
  } else if (major === 5) {
    node.pairs = [];
    if (indefinite) {
      for (;;) {
        if (offset >= bytes.length) throw new Error("kalxas submit: truncated CBOR (unterminated indefinite map)");
        if (bytes[offset] === 0xff) { offset++; break; }
        const key = parseCborItem(bytes, offset, depth + 1); offset = key.end;
        const val = parseCborItem(bytes, offset, depth + 1); offset = val.end;
        node.pairs.push([key, val]);
      }
    } else {
      const len = typeof arg === "bigint" ? Number(arg) : arg;
      if (!Number.isSafeInteger(len) || len < 0) throw new Error("kalxas submit: malformed CBOR (map length)");
      for (let i = 0; i < len; i++) {
        const key = parseCborItem(bytes, offset, depth + 1); offset = key.end;
        const val = parseCborItem(bytes, offset, depth + 1); offset = val.end;
        node.pairs.push([key, val]);
      }
    }
  } else if (major === 6) {
    const inner = parseCborItem(bytes, offset, depth + 1);
    node.items = [inner]; offset = inner.end;
  }
  node.end = offset;
  return node;
}

function parseWholeCbor(bytes, what) {
  const node = parseCborItem(bytes, 0);
  if (node.end !== bytes.length) {
    throw new Error(`kalxas submit: ${what} has trailing bytes after the CBOR item`);
  }
  return node;
}

function encodeCborHeader(major, arg) {
  const mt = major << 5;
  const n = typeof arg === "bigint" ? arg : BigInt(arg);
  if (n < 24n) return Uint8Array.of(mt | Number(n));
  if (n < 0x100n) return Uint8Array.of(mt | 24, Number(n));
  if (n < 0x10000n) return Uint8Array.of(mt | 25, Number(n >> 8n), Number(n & 0xffn));
  if (n < 0x100000000n) {
    return Uint8Array.of(mt | 26, Number(n >> 24n), Number((n >> 16n) & 0xffn), Number((n >> 8n) & 0xffn), Number(n & 0xffn));
  }
  const out = new Uint8Array(9); out[0] = mt | 27;
  for (let i = 0; i < 8; i++) out[8 - i] = Number((n >> BigInt(i * 8)) & 0xffn);
  return out;
}

function concatBytes(parts) {
  let total = 0;
  for (const p of parts) total += p.length;
  const out = new Uint8Array(total);
  let off = 0;
  for (const p of parts) { out.set(p, off); off += p.length; }
  return out;
}

function bytesEqual(a, b) {
  if (a.length !== b.length) return false;
  for (let i = 0; i < a.length; i++) if (a[i] !== b[i]) return false;
  return true;
}

function rawOf(bytes, node) { return bytes.slice(node.start, node.end); }

function keyId(bytes, node) {
  return BufferSourceHex(rawOf(bytes, node));
}

// Merge a CIP-30 signTx result into an unsigned transaction.
// Returns the complete signed transaction as Uint8Array bytes.
export function mergeWitnessSetIntoTx(unsignedTxBytes, witnessSetBytes) {
  const txBytes = cborToBytes(unsignedTxBytes, "unsigned transaction");
  const signedBytes = cborToBytes(witnessSetBytes, "wallet signTx result");
  if (!txBytes.length || !signedBytes.length) {
    throw new Error("kalxas submit: empty transaction or witness set");
  }
  const tx = parseWholeCbor(txBytes, "unsigned transaction");
  if (tx.major !== 4 || tx.indefinite || !tx.items || (tx.items.length !== 3 && tx.items.length !== 4)) {
    throw new Error("kalxas submit: unsigned transaction must be a CBOR array of 3 or 4 elements [body, witness_set, ...]");
  }
  const unsignedWs = tx.items[1];
  if (!unsignedWs || unsignedWs.major !== 5 || unsignedWs.indefinite) {
    throw new Error("kalxas submit: unsigned transaction witness_set (element 1) must be a definite CBOR map");
  }
  const signed = parseWholeCbor(signedBytes, "wallet signTx result");
  // Full signed-tx array (some mock wallets): accept only a byte-identical body.
  if (signed.major === 4 && !signed.indefinite && signed.items && (signed.items.length === 3 || signed.items.length === 4)) {
    const signedBody = rawOf(signedBytes, signed.items[0]);
    const unsignedBody = rawOf(txBytes, tx.items[0]);
    if (!bytesEqual(signedBody, unsignedBody)) {
      throw new Error("kalxas submit: signed transaction body differs from the unsigned transaction body; refusing to submit");
    }
    if (!signed.items[1] || signed.items[1].major !== 5) {
      throw new Error("kalxas submit: signed transaction witness_set (element 1) must be a CBOR map");
    }
    // Normalize a legacy 3-element array to the Conway 4-element
    // [body, witness_set, is_valid, aux=null] form (some Ogmios
    // endpoints reject the 3-element form outright).
    if (signed.items.length === 3) return concatBytes([Uint8Array.of(0x84), signedBytes.slice(1), Uint8Array.of(0xf6)]);
    return signedBytes.slice();
  }
  // Standard CIP-30: a transaction_witness_set map.
  if (signed.major !== 5 || signed.indefinite || !signed.pairs) {
    throw new Error("kalxas submit: wallet signTx result is neither a transaction_witness_set map nor a full signed transaction array");
  }
  // A witness-set value that is a plain definite array, or a
  // tag-258 set wrapping one, both merge as element lists; the
  // merged value keeps tag 258 when either side used it.
  const asArrayItems = (node) => {
    if (!node || node.indefinite) return null;
    if (node.major === 4) return { items: node.items, tagged: false, tagArg: null };
    if (node.major === 6 && node.items && node.items.length === 1 &&
        node.items[0].major === 4 && !node.items[0].indefinite) {
      return { items: node.items[0].items, tagged: true, tagArg: node.arg };
    }
    return null;
  };
  const keyArgOf = (node) => (typeof node.arg === "bigint" ? Number(node.arg) : node.arg);
  const entries = new Map(); // keyRawHex -> {keyRaw, valueRaw, keyArg}
  for (const [k, v] of unsignedWs.pairs) {
    const id = keyId(txBytes, k);
    if (entries.has(id)) throw new Error("kalxas submit: duplicate key in unsigned transaction witness_set");
    entries.set(id, { keyRaw: rawOf(txBytes, k), valueRaw: rawOf(txBytes, v), valueNode: v, valueBytes: txBytes, keyArg: keyArgOf(k) });
  }
  for (const [k, v] of signed.pairs) {
    if (k.major !== 0 || k.indefinite) {
      throw new Error("kalxas submit: transaction_witness_set keys must be CBOR unsigned integers");
    }
    const id = keyId(signedBytes, k);
    const existing = entries.get(id);
    if (!existing) {
      entries.set(id, { keyRaw: rawOf(signedBytes, k), valueRaw: rawOf(signedBytes, v), valueNode: v, valueBytes: signedBytes, keyArg: keyArgOf(k) });
      continue;
    }
    // Both sides arrays/sets (e.g. key 0 vkey witnesses): concatenate
    // elements, preserving existing entries (redeemers/scripts under
    // keys 5/7 are never wallet-returned, so they pass through).
    const a = asArrayItems(existing.valueNode);
    const b = asArrayItems(v);
    if (a && b) {
      const parts = [];
      if (a.tagged || b.tagged) parts.push(encodeCborHeader(6, (a.tagged ? a.tagArg : b.tagArg) ?? 258));
      parts.push(encodeCborHeader(4, a.items.length + b.items.length));
      for (const item of a.items) parts.push(rawOf(existing.valueBytes, item));
      for (const item of b.items) parts.push(rawOf(signedBytes, item));
      const merged = concatBytes(parts);
      entries.set(id, { keyRaw: existing.keyRaw, valueRaw: merged, valueNode: null, valueBytes: merged, keyArg: existing.keyArg });
      continue;
    }
    throw new Error(`kalxas submit: duplicate witness_set key ${String(k.arg)} with non-array values; refusing to merge`);
  }
  // Canonical witness-set key order (0 vkeys, 4 datums, 5 redeemers,
  // 7 scripts, ...), regardless of merge side.
  const sorted = Array.from(entries.values()).sort((x, y) => x.keyArg - y.keyArg);
  const wsParts = [encodeCborHeader(5, sorted.length)];
  for (const e of sorted) wsParts.push(e.keyRaw, e.valueRaw);
  const mergedWs = concatBytes(wsParts);
  // Emit the Conway 4-element form: a legacy 3-element unsigned tx
  // gains the trailing aux=null element.
  const outLen = Math.max(4, tx.items.length);
  const txParts = [encodeCborHeader(4, outLen), rawOf(txBytes, tx.items[0]), mergedWs];
  for (let i = 2; i < tx.items.length; i++) txParts.push(rawOf(txBytes, tx.items[i]));
  if (tx.items.length === 3) txParts.push(Uint8Array.of(0xf6));
  return concatBytes(txParts);
}

function decodeCborValue(bytes, node) {
  if (node.major === 0) return typeof node.arg === "bigint" ? Number(node.arg) : node.arg;
  if (node.major === 1) return -1 - (typeof node.arg === "bigint" ? Number(node.arg) : node.arg);
  if (node.major === 2 || node.major === 3) {
    if (node.indefinite) {
      const parts = node.items.map(n => decodeCborValue(bytes, n));
      return node.major === 2 ? concatBytes(parts) : parts.join("");
    }
    const info = bytes[node.start] & 0x1f;
    const hdrLen = 1 + (info === 24 ? 1 : info === 25 ? 2 : info === 26 ? 4 : info === 27 ? 8 : 0);
    const payload = bytes.slice(node.start + hdrLen, node.end);
    return node.major === 2 ? payload : new TextDecoder().decode(payload);
  }
  if (node.major === 4) return node.items.map(n => decodeCborValue(bytes, n));
  if (node.major === 5) {
    const obj = {};
    for (const [k, v] of node.pairs) obj[String(decodeCborValue(bytes, k))] = decodeCborValue(bytes, v);
    return obj;
  }
  if (node.major === 6) return decodeCborValue(bytes, node.items[0]);
  return null;
}

const TX_ID_RE = /^[0-9a-fA-F]{64}$/;

function txIdFromCbor(bytes) {
  try {
    const node = parseWholeCbor(bytes, "submit response");
    if (node.major === 2 && !node.indefinite) {
      const hdrLen = 1 + ((bytes[node.start] & 0x1f) === 24 ? 1 : (bytes[node.start] & 0x1f) === 25 ? 2 : (bytes[node.start] & 0x1f) === 26 ? 4 : (bytes[node.start] & 0x1f) === 27 ? 8 : 0);
      const payload = bytes.slice(node.start + hdrLen, node.end);
      return payload.length === 32 ? BufferSourceHex(payload) : null;
    }
    if (node.major === 3) {
      const v = decodeCborValue(bytes, node);
      return typeof v === "string" && TX_ID_RE.test(v.trim()) ? v.trim() : null;
    }
    if (node.major === 5) {
      const v = decodeCborValue(bytes, node);
      const candidate = v?.txId ?? v?.tx_id ?? null;
      if (typeof candidate === "string" && TX_ID_RE.test(candidate)) return candidate;
      if (candidate instanceof Uint8Array && candidate.length === 32) return BufferSourceHex(candidate);
    }
  } catch { /* fall through to rejection */ }
  return null;
}

function txIdFromJsonValue(body) {
  if (typeof body === "string") {
    const t = body.trim();
    return TX_ID_RE.test(t) ? t : null;
  }
  if (body && typeof body === "object") {
    const candidate = body.txId ?? body.tx_id ?? null;
    if (typeof candidate === "string" && TX_ID_RE.test(candidate)) return candidate;
    if (candidate instanceof Uint8Array && candidate.length === 32) return BufferSourceHex(candidate);
  }
  return null;
}

// Fail closed on 2xx: only a JSON/CBOR response carrying a valid 64-hex
// txId counts as acceptance. A 200 text/plain (or HTML) banner from a
// catch-all host that has no /api/v0/tx/submit route is NOT acceptance.
async function acceptedTxIdFromResponse(response) {
  let ctype = "";
  try { ctype = String(response?.headers?.get?.("content-type") || "").toLowerCase(); } catch { ctype = ""; }
  if (ctype.includes("text/plain") || ctype.includes("text/html")) {
    let body = "";
    try { if (typeof response.text === "function") body = String(await response.text()).trim(); } catch { /* ignore */ }
    // A plain-text endpoint is acceptable ONLY when the whole body is a
    // valid 64-hex tx hash (bare or as a JSON string/object). The
    // catch-all banner ("...use /api/v1/...") fails closed below.
    if (TX_ID_RE.test(body)) return { ok: true, txId: body };
    try {
      const txId = txIdFromJsonValue(JSON.parse(body));
      if (txId) return { ok: true, txId };
    } catch { /* not JSON: fall through to rejection */ }
    const snippet = body.slice(0, 160);
    return { ok: false, ctype, snippet,
      error: `kalxas submit endpoint did not accept transaction (returned unexpected ${ctype.includes("text/html") ? "text/html" : "text/plain"}${snippet ? ` banner: ${JSON.stringify(snippet)}` : ""} — /api/v0/tx/submit not deployed on this host); nothing was submitted` };
  }
  if (ctype.includes("application/cbor")) {
    let bytes = null;
    try {
      if (typeof response.arrayBuffer === "function") bytes = new Uint8Array(await response.arrayBuffer());
      else if (typeof response.text === "function") bytes = hexToBytes(String(await response.text()));
    } catch { bytes = null; }
    const txId = bytes ? txIdFromCbor(bytes) : null;
    return txId
      ? { ok: true, txId }
      : { ok: false, ctype, error: "kalxas submit endpoint did not accept transaction (application/cbor response carried no valid 64-hex txId — /api/v0/tx/submit not deployed on this host); nothing was submitted" };
  }
  // JSON (or headerless mock): require a valid 64-hex txId.
  let body = null;
  let parsed = false;
  if (typeof response?.text === "function") {
    try {
      const text = String(await response.text());
      const trimmed = text.trim();
      if (TX_ID_RE.test(trimmed)) return { ok: true, txId: trimmed };
      body = JSON.parse(trimmed); parsed = true;
    } catch { parsed = false; }
  }
  if (!parsed && typeof response?.json === "function") {
    try { body = await response.json(); parsed = true; } catch { parsed = false; }
  }
  const txId = parsed ? txIdFromJsonValue(body) : null;
  if (txId) return { ok: true, txId };
  return { ok: false, ctype,
    error: `kalxas submit endpoint did not accept transaction (unexpected ${ctype || "unrecognized"} response with no valid 64-hex txId — /api/v0/tx/submit not deployed on this host); nothing was submitted` };
}

// Sign with a CIP-30 wallet and submit. `confirm(message)` is mandatory
// and fail-closed: without it nothing is signed. Mainnet additionally
// requires a second confirmation carrying MAINNET_CONFIRM_TEXT.
// Network failures resolve to {ok:false, status?, error}; validation
// failures (bad network/hex/host/wallet mismatch/no confirm) throw
// before any signing request leaves the page.
export async function signAndSubmitWithKalxas({
  api, txCborHex, network, confirm = null, fetchImpl = null,
  endpoint = null, submitViaWallet = false, timeoutMs = 30000,
} = {}) {
  const net = networkFor(network);
  let url = submitUrlForNetwork(net.name);
  if (endpoint) {
    const expected = validateKalxasSubmitUrl(endpoint);
    if (expected.name !== net.name) {
      throw new Error(`kalxas submit: endpoint host is for ${expected.name} but selected network is ${net.name}`);
    }
    url = String(endpoint);
  }
  if (!api || typeof api.signTx !== "function") {
    throw new Error("kalxas submit: no CIP-30 wallet API with signTx() connected");
  }
  if (typeof confirm !== "function") {
    throw new Error("kalxas submit: explicit confirmation is required before signing (no confirm callback supplied)");
  }
  const txBytes = hexToBytes(txCborHex);
  await walletNetworkCheck(api, net);
  const baseMsg =
    `Sign this transaction with your wallet for ${net.name} (networkId ${net.networkId}, magic ${net.networkMagic})?`;
  if (!(await confirm(baseMsg))) return { ok: false, cancelled: true, error: "signing cancelled by user" };
  if (net.name === "mainnet" && !(await confirm(MAINNET_CONFIRM_TEXT))) {
    return { ok: false, cancelled: true, error: "mainnet submission cancelled at the real-ADA guardrail" };
  }
  let signedHex;
  try {
    signedHex = await api.signTx(BufferSourceHex(txBytes), true);
  } catch (error) {
    return { ok: false, error: `wallet rejected signing: ${error?.message || String(error)}` };
  }
  // CIP-30 signTx returns only a witness-set map: merge it into the
  // unsigned tx (body bytes preserved). A byte-identical echo (mock
  // wallets in tests) passes through; anything else unmergeable fails
  // closed before any submission attempt.
  let signedBytes;
  try {
    const rawSigned = hexToBytes(String(signedHex));
    signedBytes = bytesEqual(rawSigned, txBytes) ? txBytes : mergeWitnessSetIntoTx(txBytes, rawSigned);
  } catch (error) {
    return { ok: false, network: net.name, error: `wallet signTx result could not be merged into the unsigned transaction: ${error?.message || String(error)}; nothing was submitted` };
  }
  if (submitViaWallet) {
    if (typeof api.submitTx !== "function") {
      return { ok: false, error: "wallet does not expose submitTx(); submit via the kalxas endpoint instead" };
    }
    try {
      const txId = await api.submitTx(BufferSourceHex(signedBytes));
      return { ok: true, via: "wallet", txId: txId ?? null, network: net.name };
    } catch (error) {
      return { ok: false, error: `wallet submit failed: ${error?.message || String(error)}` };
    }
  }
  const doFetch = fetchImpl || (typeof fetch === "function" ? fetch : null);
  if (!doFetch) return { ok: false, error: "no fetch implementation available for kalxas submission" };
  let response;
  try {
    const signal = typeof AbortSignal !== "undefined" && typeof AbortSignal.timeout === "function"
      ? AbortSignal.timeout(timeoutMs) : undefined;
    response = await doFetch(url, {
      method: "POST",
      headers: { "content-type": "application/cbor" },
      body: signedBytes,
      signal,
    });
  } catch (error) {
    return { ok: false, network: net.name, error: `kalxas submit request failed (${error?.message || String(error)}); nothing was submitted` };
  }
  const status = Number(response?.status) || 0;
  if (status >= 200 && status < 300) {
    const accepted = await acceptedTxIdFromResponse(response);
    if (!accepted.ok) {
      return { ok: false, status, network: net.name, endpoint: url, error: accepted.error };
    }
    return { ok: true, via: "kalxas", status, txId: accepted.txId, network: net.name, endpoint: url };
  }
  return { ok: false, status, network: net.name, endpoint: url, error: describeHttpFailure(status) };
}

function BufferSourceHex(bytes) {
  return [...bytes].map(b => b.toString(16).padStart(2, "0")).join("");
}

// --- Multi-wallet CIP-30 discovery + session (Chain menu) -------------------
// Enumerates every injected provider on window.cardano that exposes
// enable() (CIP-30), keyed by its extension id (eternl, lace, nami, ...).
// Providers without enable() are not wallets and are filtered out.

export function discoverWallets(cardanoObj) {
  if (!cardanoObj || typeof cardanoObj !== "object") return [];
  const found = [];
  for (const [id, provider] of Object.entries(cardanoObj)) {
    if (!provider || typeof provider !== "object" || typeof provider.enable !== "function") continue;
    const name = typeof provider.name === "string" && provider.name.trim()
      ? provider.name.trim() : id;
    found.push({
      id,
      name,
      icon: typeof provider.icon === "string" ? provider.icon : null,
      apiVersion: typeof provider.apiVersion === "string" ? provider.apiVersion : null,
      provider,
    });
  }
  found.sort((a, b) => a.id.localeCompare(b.id));
  return found;
}

export function truncateAddress(address) {
  const text = String(address || "").trim();
  if (text.length <= 24) return text;
  return `${text.slice(0, 14)}…${text.slice(-8)}`;
}

async function walletAddress(api) {
  try {
    if (typeof api?.getChangeAddress === "function") {
      const addr = await api.getChangeAddress();
      if (typeof addr === "string" && addr) return addr;
    }
  } catch { /* fall through to used addresses */ }
  try {
    if (typeof api?.getUsedAddresses === "function") {
      const addrs = await api.getUsedAddresses();
      if (Array.isArray(addrs) && typeof addrs[0] === "string") return addrs[0];
    }
  } catch { /* address is informational only */ }
  return null;
}

// enable() a discovered provider and snapshot its session facts. Never
// throws for address/network probe failures (reported as null fields);
// a rejected enable() DOES throw so the caller can surface it cleanly.
export async function connectWalletSession(entry) {
  if (!entry?.provider || typeof entry.provider.enable !== "function") {
    throw new Error("kalxas submit: cannot connect: wallet provider has no enable()");
  }
  const api = await entry.provider.enable();
  if (!api || typeof api !== "object") {
    throw new Error(`kalxas submit: wallet ${entry.name || entry.id} returned no CIP-30 API`);
  }
  let networkId = null;
  try { networkId = typeof api.getNetworkId === "function" ? await api.getNetworkId() : null; }
  catch { networkId = null; }
  const address = await walletAddress(api);
  return {
    id: entry.id || "wallet",
    name: entry.name || entry.id || "Wallet",
    apiVersion: entry.apiVersion ?? null,
    api,
    networkId,
    address,
  };
}

export function walletStatusText(session) {
  if (!session) {
    return "Chain: no wallet connected — use Chain > Connect Wallet...";
  }
  const network = session.networkId === 1 ? "mainnet"
    : session.networkId === 0 ? "testnet-family (preprod/preview/musashi)"
    : "unknown network";
  const addr = session.address ? ` address=${truncateAddress(session.address)}` : "";
  return `Chain: connected ${session.name} (${session.id}) networkId=${session.networkId ?? "?"} [${network}]${addr}`;
}

export function disconnectWalletSession(session) {
  if (!session) return null;
  session.api = null;
  session.address = null;
  return null;
}

// Extract unsigned-tx CBOR hex from user input: bare hex, a TextEnvelope
// JSON ({type,cborHex}), or binary .cbor/.raw file bytes already decoded
// to hex by the caller. Throws on anything malformed (fail closed).
export function extractTxHex(input) {
  const text = String(input ?? "").trim();
  if (!text) throw new Error("kalxas submit: no transaction CBOR supplied");
  if (text.startsWith("{")) {
    let parsed;
    try { parsed = JSON.parse(text); }
    catch { throw new Error("kalxas submit: transaction file is not valid JSON or hex"); }
    const hex = parsed?.cborHex;
    if (typeof hex !== "string") {
      throw new Error("kalxas submit: JSON transaction has no cborHex field");
    }
    hexToBytes(hex); // validate even-length hex + size bound
    return hex.replace(/\s+/g, "").toLowerCase();
  }
  hexToBytes(text);
  return text.replace(/\s+/g, "").toLowerCase();
}

export function txHexFromBytes(bytes) {
  const view = bytes instanceof Uint8Array ? bytes
    : bytes instanceof ArrayBuffer ? new Uint8Array(bytes)
    : ArrayBuffer.isView(bytes) ? new Uint8Array(bytes.buffer, bytes.byteOffset, bytes.byteLength)
    : null;
  if (!view || !view.length) throw new Error("kalxas submit: transaction file is empty");
  if (view.length > MAX_TX_HEX_CHARS / 2) throw new Error("kalxas submit: transaction file exceeds size bound");
  return BufferSourceHex(view);
}
