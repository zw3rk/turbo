// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
//
// Pure-JS Cardano Conway Plutus V3 contract & transaction builder for
// the in-IDE Chain dialog (Deploy / Interact). Zero external runtime
// dependencies, CSP-safe (no eval, no network), fail-closed:
//  - Blake2b-224/256 (RFC 7693) and Bech32 (BIP-173) implemented here;
//  - Plutus V3 script hash = blake2b_224(0x03 || cborBytes(flatBytes))
//    (cardano-ledger Conway: PlutusV3 tag byte 0x03 over the
//    single-CBOR-wrapped flat program, i.e. the inner byte string of
//    the cardano-cli TextEnvelope);
//  - CIP-30 UTxO decoding (Shelley array + Babbage/Conway map outputs);
//  - canonical-CBOR Conway tx builders (lock / CIP-33 ref script /
//    script spend with redeemers, script_data_hash, collateral).
// All money amounts are BigInt lovelace. Malformed input throws.

export const CONTRACT_NETWORKS = Object.freeze({
  mainnet: Object.freeze({ name: "mainnet", networkId: 1, networkMagic: 764824073 }),
  preprod: Object.freeze({ name: "preprod", networkId: 0, networkMagic: 1 }),
  preview: Object.freeze({ name: "preview", networkId: 0, networkMagic: 2 }),
  musashi: Object.freeze({ name: "musashi", networkId: 0, networkMagic: 164 }),
});

// Conway protocol parameters (defaults; callers may override per tx).
// priceMemory/priceSteps/exec prices + ref-script fee + collateral
// percentage are pinned in comparison/v3-bench/protocol-parameters.json
// of the cabol repo (PlutusV3 cost model below, 350 ints).
export const DEFAULT_TX_PARAMS = Object.freeze({
  minFeeA: 44n, minFeeB: 155381n,
  coinsPerUTxOByte: 4310n,
  priceMemory: 0.0577, priceSteps: 0.0000721,
  refScriptFeePerByte: 15n,
  collateralPercentage: 150n,
  feeSizePadBytes: 16n,
});

// PlutusV3 (PV11) cost model, 350 integers, index order per
// scripts/cost/costmodel_index.json in the cabol repo. Used verbatim
// in the Conway script_data_hash language view
// {2: costModel} for Plutus V3 redeemers (0=V1, 1=V2, 2=V3).
export const PLUTUS_V3_COST_MODEL = Object.freeze([100788,420,1,1,1000,173,0,1,1000,59957,4,1,11183,32,201305,8356,4,16000,100,16000,100,16000,100,16000,100,16000,100,16000,100,100,100,16000,100,94375,32,132994,32,61462,4,72010,178,0,1,22151,32,91189,769,4,2,85848,123203,7305,-900,1716,960,57,85848,0,1,1,1000,42921,4,2,30623,28755,75,1,898148,27279,1,51775,558,1,39184,1000,60594,1,141895,32,83150,32,15299,32,76049,1,13169,4,22100,10,28999,74,1,28999,74,1,43285,552,1,44749,541,1,33852,32,68246,32,72362,32,7243,32,7391,32,11546,32,85848,123203,7305,-900,1716,960,57,85848,0,1,90434,519,0,1,74433,32,85848,123203,7305,-900,1716,960,57,85848,0,1,1,85848,123203,7305,-900,1716,960,57,85848,0,1,955506,213312,0,2,270652,22588,4,1457325,64566,4,20467,1,4,0,141992,32,100788,420,1,1,81663,32,59498,32,20142,32,24588,32,20744,32,25933,32,24623,32,43053543,10,53384111,14333,10,43574283,26308,10,16000,100,16000,100,962335,18,2780678,6,442008,1,52538055,3756,18,267929,18,76433006,8868,18,52948122,18,1995836,36,3227919,12,901022,1,166917843,4307,36,284546,36,158221314,26549,36,74698472,36,333849714,1,254006273,72,2174038,72,2261318,64571,4,207616,8310,4,1293828,28716,63,0,1,1006041,43623,251,0,1,100181,726,719,0,1,100181,726,719,0,1,100181,726,719,0,1,107878,680,0,1,95336,1,281145,18848,0,1,180194,159,1,1,158519,8942,0,1,159378,8813,0,1,107490,3298,1,106057,655,1,1964219,24520,3,607153,231697,53144,0,1,116711,1957,4,231883,10,1000,24838,7,1,232010,32,321837444,25087669,18,617887431,67302824,36,356924,18413,45,21,219951,9444,1,1000,172116,183150,6,24,21,213283,618401,1998,28258,1,1000,38159,2,22,1000,95933,1,1,11,1000,277577,12,21]);

export function networkForName(name) {
  const net = CONTRACT_NETWORKS[String(name || "").toLowerCase()];
  if (!net) throw new Error(`cardano_contract: unknown network ${JSON.stringify(String(name))} (expected mainnet, preprod, preview or musashi)`);
  return net;
}
export function networkForId(networkId) {
  return networkId === 1 ? CONTRACT_NETWORKS.mainnet : CONTRACT_NETWORKS.preprod;
}

// --- hex / bytes -----------------------------------------------------------
export function hexToBytes(hex, what = "hex") {
  const clean = String(hex ?? "").replace(/\s+/g, "").toLowerCase().replace(/^0x/, "");
  if (!clean || clean.length % 2 !== 0 || !/^[0-9a-f]+$/.test(clean)) {
    throw new Error(`cardano_contract: ${what} must be non-empty even-length hex`);
  }
  const out = new Uint8Array(clean.length / 2);
  for (let i = 0; i < out.length; i++) out[i] = parseInt(clean.slice(i * 2, i * 2 + 2), 16);
  return out;
}
export function bytesToHex(bytes) {
  return Array.from(bytes, b => b.toString(16).padStart(2, "0")).join("");
}
export function concatBytes(parts) {
  let total = 0;
  for (const p of parts) total += p.length;
  const out = new Uint8Array(total);
  let off = 0;
  for (const p of parts) { out.set(p, off); off += p.length; }
  return out;
}
function toBytes(value, what) {
  if (value instanceof Uint8Array) return value;
  if (value instanceof ArrayBuffer) return new Uint8Array(value);
  if (ArrayBuffer.isView(value)) return new Uint8Array(value.buffer, value.byteOffset, value.byteLength);
  if (typeof value === "string") return hexToBytes(value, what);
  throw new Error(`cardano_contract: ${what} must be bytes or hex`);
}

// --- Blake2b (RFC 7693), unkeyed, 1..64 byte output -----------------------
const B2_IV = [0x6a09e667f3bcc908n, 0xbb67ae8584caa73bn, 0x3c6ef372fe94f82bn, 0xa54ff53a5f1d36f1n,
  0x510e527fade682d1n, 0x9b05688c2b3e6c1fn, 0x1f83d9abfb41bd6bn, 0x5be0cd19137e2179n];
const B2_SIGMA = [
  [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15],
  [14, 10, 4, 8, 9, 15, 13, 6, 1, 12, 0, 2, 11, 7, 5, 3],
  [11, 8, 12, 0, 5, 2, 15, 13, 10, 14, 3, 6, 7, 1, 9, 4],
  [7, 9, 3, 1, 13, 12, 11, 14, 2, 6, 5, 10, 4, 0, 15, 8],
  [9, 0, 5, 7, 2, 4, 10, 15, 14, 1, 11, 12, 6, 8, 3, 13],
  [2, 12, 6, 10, 0, 11, 8, 3, 4, 13, 7, 5, 15, 14, 1, 9],
  [12, 5, 1, 15, 14, 13, 4, 10, 0, 7, 6, 3, 9, 2, 8, 11],
  [13, 11, 7, 14, 12, 1, 3, 9, 5, 0, 15, 4, 8, 6, 2, 10],
  [6, 15, 14, 9, 11, 3, 0, 8, 12, 2, 13, 7, 1, 4, 10, 5],
  [10, 2, 8, 4, 7, 6, 1, 5, 15, 11, 9, 14, 3, 12, 13, 0],
];
const M64 = (1n << 64n) - 1n;
const rotr64 = (x, n) => ((x >> BigInt(n)) | (x << BigInt(64 - n))) & M64;
export function blake2b(input, outLen = 32) {
  const data = toBytes(input, "blake2b input");
  if (!Number.isInteger(outLen) || outLen < 1 || outLen > 64) throw new Error("cardano_contract: blake2b output length must be 1..64");
  const h = B2_IV.slice();
  h[0] ^= 0x01010000n ^ BigInt(outLen); // keylen 0, fanout/depth 1
  const compress = (block, t0, t1, last) => {
    const m = [];
    for (let i = 0; i < 16; i++) {
      let v = 0n;
      for (let j = 7; j >= 0; j--) v = (v << 8n) | BigInt(block[i * 8 + j]);
      m.push(v);
    }
    const v = h.slice();
    v.push(...B2_IV.slice(0, 8));
    v[12] ^= t0; v[13] ^= t1;
    if (last) v[14] = ~v[14] & M64;
    const G = (a, b, c, d, x, y) => {
      v[a] = (v[a] + v[b] + x) & M64; v[d] = rotr64(v[d] ^ v[a], 32);
      v[c] = (v[c] + v[d]) & M64; v[b] = rotr64(v[b] ^ v[c], 24);
      v[a] = (v[a] + v[b] + y) & M64; v[d] = rotr64(v[d] ^ v[a], 16);
      v[c] = (v[c] + v[d]) & M64; v[b] = rotr64(v[b] ^ v[c], 63);
    };
    for (let r = 0; r < 12; r++) {
      const s = B2_SIGMA[r % 10];
      G(0, 4, 8, 12, m[s[0]], m[s[1]]); G(1, 5, 9, 13, m[s[2]], m[s[3]]);
      G(2, 6, 10, 14, m[s[4]], m[s[5]]); G(3, 7, 11, 15, m[s[6]], m[s[7]]);
      G(0, 5, 10, 15, m[s[8]], m[s[9]]); G(1, 6, 11, 12, m[s[10]], m[s[11]]);
      G(2, 7, 8, 13, m[s[12]], m[s[13]]); G(3, 4, 9, 14, m[s[14]], m[s[15]]);
    }
    for (let i = 0; i < 8; i++) h[i] ^= v[i] ^ v[i + 8];
  };
  let offset = 0;
  let consumed = 0;
  if (data.length === 0) {
    compress(new Uint8Array(128), 0n, 0n, true);
  } else {
    while (offset < data.length) {
      const remaining = data.length - offset;
      if (remaining > 128) {
        consumed += 128;
        compress(data.subarray(offset, offset + 128), BigInt(consumed), 0n, false);
        offset += 128;
      } else {
        const block = new Uint8Array(128);
        block.set(data.subarray(offset));
        consumed += remaining;
        compress(block, BigInt(consumed), 0n, true);
        offset = data.length;
      }
    }
  }
  const full = new Uint8Array(64);
  for (let i = 0; i < 8; i++) for (let j = 0; j < 8; j++) full[i * 8 + j] = Number((h[i] >> BigInt(j * 8)) & 0xffn);
  return full.slice(0, outLen);
}
export const blake2b224 = data => blake2b(data, 28);
export const blake2b256 = data => blake2b(data, 32);

// --- Bech32 (BIP-173) -------------------------------------------------------
const B32_CHARSET = "qpzry9x8gf2tvdw0s3jn54khce6mua7l";
const B32_REV = new Map(Array.from(B32_CHARSET, (c, i) => [c, i]));
function bech32Polymod(values) {
  const GEN = [0x3b6a57b2, 0x26508e6d, 0x1ea119fa, 0x3d4233dd, 0x2a1462b3];
  let chk = 1;
  for (const v of values) {
    const top = chk >> 25;
    chk = ((chk & 0x1ffffff) << 5) ^ v;
    for (let i = 0; i < 5; i++) if ((top >> i) & 1) chk ^= GEN[i];
  }
  return chk;
}
function hrpExpand(hrp) {
  const out = [];
  for (const c of hrp) out.push(c.charCodeAt(0) >> 5);
  out.push(0);
  for (const c of hrp) out.push(c.charCodeAt(0) & 31);
  return out;
}
export function convertBits(data, fromBits, toBits, pad = true) {
  let acc = 0, bits = 0;
  const out = [];
  const maxv = (1 << toBits) - 1;
  for (const value of data) {
    if (value < 0 || (value >> fromBits)) throw new Error("cardano_contract: convertBits value out of range");
    acc = (acc << fromBits) | value;
    bits += fromBits;
    while (bits >= toBits) { bits -= toBits; out.push((acc >> bits) & maxv); }
  }
  if (pad) { if (bits) out.push((acc << (toBits - bits)) & maxv); }
  else if (bits >= fromBits || ((acc << (toBits - bits)) & maxv)) throw new Error("cardano_contract: convertBits invalid padding");
  return Uint8Array.from(out);
}
export function bech32Encode(hrp, payloadBytes) {
  const data = convertBits(toBytes(payloadBytes, "bech32 payload"), 8, 5, true);
  const values = [...hrpExpand(hrp), ...data];
  const polymod = bech32Polymod([...values, 0, 0, 0, 0, 0, 0]) ^ 1;
  const checksum = [];
  for (let i = 0; i < 6; i++) checksum.push((polymod >> (5 * (5 - i))) & 31);
  return hrp + "1" + [...data, ...checksum].map(v => B32_CHARSET[v]).join("");
}
export function bech32Decode(address) {
  const str = String(address || "").trim();
  if (!str || str.length < 8 || str.length > 512) throw new Error("cardano_contract: bech32 string length invalid");
  const lower = str.toLowerCase();
  if (str !== lower && str !== str.toUpperCase()) throw new Error("cardano_contract: bech32 mixed case rejected");
  const pos = lower.lastIndexOf("1");
  if (pos < 1 || pos + 7 > lower.length) throw new Error("cardano_contract: bech32 separator invalid");
  const hrp = lower.slice(0, pos);
  const dataPart = lower.slice(pos + 1);
  for (const c of dataPart) if (!B32_REV.has(c)) throw new Error(`cardano_contract: bech32 invalid character ${JSON.stringify(c)}`);
  const values = Array.from(dataPart, c => B32_REV.get(c));
  if (bech32Polymod([...hrpExpand(hrp), ...values]) !== 1) throw new Error("cardano_contract: bech32 checksum mismatch");
  const payload5 = values.slice(0, -6);
  return { hrp, data: convertBits(payload5, 5, 8, false) };
}
export function addressToBytes(address, what = "address") {
  if (typeof address !== "string") return toBytes(address, what);
  const text = address.trim();
  if (/^[0-9a-fA-F]+$/.test(text) && text.length % 2 === 0 && text.length >= 56) return hexToBytes(text, what);
  return bech32Decode(text).data;
}
export function bytesToAddress(bytes, networkId) {
  const hrp = Number(networkId) === 1 ? "addr" : "addr_test";
  // Stake/reward addresses (header type 14/15) use the stake hrp.
  const type = bytes[0] >> 4;
  if (type === 14 || type === 15) return bech32Encode(Number(networkId) === 1 ? "stake" : "stake_test", bytes);
  return bech32Encode(hrp, bytes);
}
export function paymentKeyHashFromAddress(addressBytes) {
  const bytes = toBytes(addressBytes, "address");
  const type = bytes[0] >> 4;
  if (bytes.length < 29) throw new Error("cardano_contract: address too short for payment key hash");
  if (type <= 7 || type === 14 || type === 15) return bytes.slice(1, 29);
  throw new Error(`cardano_contract: unsupported address header type ${type}`);
}

// --- CBOR encode (canonical, definite lengths) ------------------------------
// Value vocabulary: BigInt/number = uint (negative via cborNeg), Uint8Array
// wrapped by cborBytes(), string via cborText(), Array, Map (int keys),
// {tag, value} for CBOR tags, {raw} for pre-encoded bytes spliced verbatim.
export function cborHeader(major, arg) {
  const mt = major << 5;
  const n = typeof arg === "bigint" ? arg : BigInt(arg);
  if (n < 0n) throw new Error("cardano_contract: cborHeader negative argument");
  if (n < 24n) return Uint8Array.of(mt | Number(n));
  if (n < 0x100n) return Uint8Array.of(mt | 24, Number(n));
  if (n < 0x10000n) return Uint8Array.of(mt | 25, Number(n >> 8n), Number(n & 0xffn));
  if (n < 0x100000000n) return Uint8Array.of(mt | 26, Number(n >> 24n), Number((n >> 16n) & 0xffn), Number((n >> 8n) & 0xffn), Number(n & 0xffn));
  const out = new Uint8Array(9);
  out[0] = mt | 27;
  for (let i = 0; i < 8; i++) out[8 - i] = Number((n >> BigInt(i * 8)) & 0xffn);
  return out;
}
export const cborUint = n => cborHeader(0, n);
export const cborNegInt = n => { const v = typeof n === "bigint" ? n : BigInt(n); return cborHeader(1, v < 0n ? -1n - v : v); };
export const cborInt = n => { const v = typeof n === "bigint" ? n : BigInt(n); return v >= 0n ? cborUint(v) : cborNegInt(v); };
export const cborBytes = b => { const bytes = toBytes(b, "cbor bytes"); return concatBytes([cborHeader(2, bytes.length), bytes]); };
export function cborText(s) { const bytes = new TextEncoder().encode(String(s)); return concatBytes([cborHeader(3, bytes.length), bytes]); }
export const cborArrayHeader = n => cborHeader(4, n);
export const cborMapHeader = n => cborHeader(5, n);
export const cborTag = (tag, encoded) => concatBytes([cborHeader(6, tag), toBytes(encoded, "cbor tag value")]);
export const cborSet = items => cborTag(258, concatBytes([cborArrayHeader(items.length), ...items.map(i => toBytes(i, "cbor set item"))]));
const cborBool = b => Uint8Array.of(b ? 0xf5 : 0xf4);
export function cborEncode(value) {
  if (value === null || value === undefined) return Uint8Array.of(0xf6);
  if (value === true || value === false) return cborBool(value);
  if (typeof value === "bigint" || typeof value === "number") return cborInt(value);
  if (value instanceof Uint8Array) return cborBytes(value);
  if (typeof value === "string") return cborText(value);
  if (Array.isArray(value)) return concatBytes([cborArrayHeader(value.length), ...value.map(cborEncode)]);
  if (value instanceof Map) {
    const parts = [cborMapHeader(value.size)];
    for (const [k, v] of value) parts.push(cborEncode(k), cborEncode(v));
    return concatBytes(parts);
  }
  if (typeof value === "object") {
    if (value.raw) return toBytes(value.raw, "cbor raw");
    if (value.tag !== undefined) return cborTag(value.tag, cborEncode(value.value));
    const entries = Object.entries(value);
    const parts = [cborMapHeader(entries.length)];
    for (const [k, v] of entries) parts.push(cborText(k), cborEncode(v));
    return concatBytes(parts);
  }
  throw new Error("cardano_contract: unsupported CBOR value");
}

// --- CBOR decode (definite + indefinite, returns {value, next}) -------------
export function cborDecode(bytes, offset = 0) {
  const data = toBytes(bytes, "cbor input");
  const readArg = (pos, info) => {
    if (info < 24) return [BigInt(info), pos];
    if (info === 24) { if (pos >= data.length) throw new Error("cardano_contract: truncated CBOR"); return [BigInt(data[pos]), pos + 1]; }
    if (info === 25) { if (pos + 2 > data.length) throw new Error("cardano_contract: truncated CBOR"); return [BigInt((data[pos] << 8) | data[pos + 1]), pos + 2]; }
    if (info === 26) { if (pos + 4 > data.length) throw new Error("cardano_contract: truncated CBOR"); let v = 0n; for (let i = 0; i < 4; i++) v = (v << 8n) | BigInt(data[pos + i]); return [v, pos + 4]; }
    if (info === 27) { if (pos + 8 > data.length) throw new Error("cardano_contract: truncated CBOR"); let v = 0n; for (let i = 0; i < 8; i++) v = (v << 8n) | BigInt(data[pos + i]); return [v, pos + 8]; }
    if (info === 31) return [null, pos];
    throw new Error("cardano_contract: malformed CBOR additional information");
  };
  const parse = (pos, depth) => {
    if (depth > 64) throw new Error("cardano_contract: CBOR nesting too deep");
    if (pos >= data.length) throw new Error("cardano_contract: truncated CBOR");
    const start = pos;
    const initial = data[pos++];
    const major = initial >> 5, info = initial & 0x1f;
    if (major === 7) {
      if (info === 20) return { value: false, next: pos };
      if (info === 21) return { value: true, next: pos };
      if (info === 22) return { value: null, next: pos };
      if (info === 25) { if (pos + 2 > data.length) throw new Error("cardano_contract: truncated CBOR"); return { value: { float16: data.subarray(pos, pos + 2) }, next: pos + 2 }; }
      if (info === 26) { if (pos + 4 > data.length) throw new Error("cardano_contract: truncated CBOR"); return { value: { float32Bits: data.subarray(pos, pos + 4) }, next: pos + 4 }; }
      if (info === 27) { if (pos + 8 > data.length) throw new Error("cardano_contract: truncated CBOR"); return { value: { float64Bits: data.subarray(pos, pos + 8) }, next: pos + 8 }; }
      if (info === 31) return { value: { break: true }, next: pos };
      throw new Error("cardano_contract: unsupported CBOR simple value");
    }
    const [arg, afterArg] = readArg(pos, info);
    pos = afterArg;
    if (major === 0) return { value: arg, next: pos };
    if (major === 1) return { value: -1n - arg, next: pos };
    if (major === 2 || major === 3) {
      if (arg === null) {
        const parts = [];
        for (;;) {
          if (pos >= data.length) throw new Error("cardano_contract: unterminated indefinite CBOR string");
          if (data[pos] === 0xff) { pos++; break; }
          const chunk = parse(pos, depth + 1);
          parts.push(chunk.value); pos = chunk.next;
        }
        if (major === 3) return { value: parts.join(""), next: pos };
        return { value: concatBytes(parts.map(p => toBytes(p, "cbor chunk"))), next: pos };
      }
      const len = Number(arg);
      if (!Number.isSafeInteger(len) || pos + len > data.length) throw new Error("cardano_contract: CBOR string overruns input");
      const payload = data.slice(pos, pos + len);
      return { value: major === 2 ? payload : new TextDecoder().decode(payload), next: pos + len, start };
    }
    if (major === 4) {
      const items = [];
      if (arg === null) {
        for (;;) {
          if (pos >= data.length) throw new Error("cardano_contract: unterminated indefinite CBOR array");
          if (data[pos] === 0xff) { pos++; break; }
          const item = parse(pos, depth + 1); items.push(item.value); pos = item.next;
        }
      } else {
        const len = Number(arg);
        if (!Number.isSafeInteger(len)) throw new Error("cardano_contract: CBOR array length invalid");
        for (let i = 0; i < len; i++) { const item = parse(pos, depth + 1); items.push(item.value); pos = item.next; }
      }
      return { value: items, next: pos };
    }
    if (major === 5) {
      const map = new Map();
      const put = () => { const k = parse(pos, depth + 1); const ks = k.next; const v = parse(ks, depth + 1); map.set(k.value, v.value); return v.next; };
      if (arg === null) {
        for (;;) {
          if (pos >= data.length) throw new Error("cardano_contract: unterminated indefinite CBOR map");
          if (data[pos] === 0xff) { pos++; break; }
          pos = put();
        }
      } else {
        const len = Number(arg);
        if (!Number.isSafeInteger(len)) throw new Error("cardano_contract: CBOR map length invalid");
        for (let i = 0; i < len; i++) pos = put();
      }
      return { value: map, next: pos };
    }
    // major 6 tag
    const inner = parse(pos, depth + 1);
    return { value: { tag: Number(arg), value: inner.value }, next: inner.next };
  };
  return parse(offset, 0);
}
export function cborDecodeWhole(bytes, what = "CBOR") {
  const b = toBytes(bytes, what);
  const { value, next } = cborDecode(b, 0);
  if (next !== b.length) throw new Error(`cardano_contract: ${what} has trailing bytes`);
  return value;
}

// --- Plutus Data -------------------------------------------------------------
// Constructors: tag<128 -> 121+tag (121..127), tag>=128 -> 1280+(tag-128).
export function plutusConstrTagBytes(tag) {
  if (!Number.isInteger(tag) || tag < 0) throw new Error("cardano_contract: Plutus constructor tag must be a non-negative integer");
  const cborTagNum = tag < 128 ? 121 + tag : 1280 + (tag - 128);
  return cborHeader(6, cborTagNum);
}
export function encodePlutusDataJson(node) {
  if (node === null || typeof node !== "object") throw new Error("cardano_contract: Plutus Data JSON must be an object");
  if (Object.hasOwn(node, "constructor")) {
    const fields = node.fields ?? [];
    if (!Array.isArray(fields)) throw new Error("cardano_contract: Plutus Data fields must be an array");
    const parts = [plutusConstrTagBytes(node.constructor), cborArrayHeader(fields.length)];
    for (const f of fields) parts.push(encodePlutusDataJson(f));
    return concatBytes(parts);
  }
  if (Object.hasOwn(node, "int")) return cborInt(typeof node.int === "bigint" ? node.int : BigInt(node.int));
  if (Object.hasOwn(node, "bytes")) return cborBytes(hexToBytes(node.bytes, "Plutus Data bytes"));
  if (Object.hasOwn(node, "list")) {
    if (!Array.isArray(node.list)) throw new Error("cardano_contract: Plutus Data list must be an array");
    return concatBytes([cborArrayHeader(node.list.length), ...node.list.map(encodePlutusDataJson)]);
  }
  if (Object.hasOwn(node, "map")) {
    if (!Array.isArray(node.map)) throw new Error("cardano_contract: Plutus Data map must be an array of {k,v}");
    const parts = [cborMapHeader(node.map.length)];
    for (const pair of node.map) {
      if (!pair || typeof pair !== "object" || !("k" in pair)) throw new Error("cardano_contract: Plutus Data map entries need k/v");
      parts.push(encodePlutusDataJson(pair.k), encodePlutusDataJson(pair.v ?? { int: 0 }));
    }
    return concatBytes(parts);
  }
  throw new Error("cardano_contract: Plutus Data JSON needs constructor/int/bytes/list/map");
}
export function plutusDataFromSpec(spec) {
  if (spec === null || spec === undefined) return encodePlutusDataJson({ constructor: 0, fields: [] });
  if (typeof spec !== "string") return encodePlutusDataJson(spec);
  const text = spec.trim();
  if (!text) throw new Error("cardano_contract: empty Plutus Data spec");
  if (text.toLowerCase() === "unit") return encodePlutusDataJson({ constructor: 0, fields: [] });
  if (text.startsWith("{")) {
    let parsed;
    try { parsed = JSON.parse(text); } catch { throw new Error("cardano_contract: Plutus Data JSON does not parse"); }
    return encodePlutusDataJson(parsed);
  }
  if (text.startsWith("bytes:")) return cborBytes(hexToBytes(text.slice(6), "Plutus Data bytes:"));
  if (text.startsWith("constr:")) {
    const m = /^constr:(\d+):([\s\S]*)$/.exec(text);
    if (!m) throw new Error("cardano_contract: constr spec must look like constr:<tag>:<comma-separated fields>");
    const fieldsText = m[2].trim();
    const fields = fieldsText ? splitTopLevel(fieldsText).map(f => JSON.parse(f.trim())) : [];
    return encodePlutusDataJson({ constructor: Number(m[1]), fields });
  }
  if (/^-?\d+$/.test(text)) return cborInt(BigInt(text));
  if (/^[0-9a-fA-F]+$/.test(text) && text.length % 2 === 0 && text.length >= 2) {
    const bytes = hexToBytes(text, "Plutus Data CBOR hex");
    cborDecodeWhole(bytes, "Plutus Data CBOR");
    return bytes;
  }
  throw new Error("cardano_contract: unrecognised Plutus Data spec (expected CBOR hex, unit, integer, bytes:<hex>, constr:<tag>:<json-fields> or a JSON object)");
}
function splitTopLevel(text) {
  const parts = [];
  let depth = 0, inStr = false, cur = "";
  for (let i = 0; i < text.length; i++) {
    const c = text[i];
    if (inStr) { cur += c; if (c === "\\") { cur += text[++i] ?? ""; } else if (c === '"') inStr = false; continue; }
    if (c === '"') { inStr = true; cur += c; continue; }
    if (c === "{" || c === "[" || c === "(") depth++;
    if (c === "}" || c === "]" || c === ")") depth--;
    if (c === "," && depth === 0) { parts.push(cur); cur = ""; continue; }
    cur += c;
  }
  if (cur.trim()) parts.push(cur);
  return parts;
}

// --- Plutus V3 script artifacts from flatHex --------------------------------
export function flatBytesFromHex(flatHex) { return hexToBytes(flatHex, "flatHex"); }
export function singleCborScript(flatHex) { return cborBytes(flatBytesFromHex(flatHex)); }
export function doubleCborHex(flatHex) { return bytesToHex(cborBytes(singleCborScript(flatHex))); }
export function plutusScriptTextEnvelope(flatHex) {
  return { type: "PlutusScriptV3", description: "", cborHex: doubleCborHex(flatHex) };
}
export function plutusV3ScriptHash(flatHex) {
  // Conway / Cardano ledger: plutus_v3_script on wire is double-CBOR
  // cborBytes(singleCborScript(flatHex)); the ledger unwraps the outer bytes
  // to get singleCborScript(flatHex) and hashes blake2b_224(0x03 || single).
  const single = singleCborScript(flatHex);
  return bytesToHex(blake2b224(concatBytes([Uint8Array.of(0x03), single])));
}
export function enterpriseScriptAddress(flatHexOrHash, network) {
  const net = typeof network === "object" && network !== null && "networkId" in network ? network : networkForName(network);
  let hashBytes;
  if (typeof flatHexOrHash === "string" && /^[0-9a-fA-F]{56}$/.test(flatHexOrHash.trim())) hashBytes = hexToBytes(flatHexOrHash, "script hash");
  else if (flatHexOrHash instanceof Uint8Array && flatHexOrHash.length === 28) hashBytes = flatHexOrHash;
  else hashBytes = hexToBytes(plutusV3ScriptHash(flatHexOrHash), "script hash");
  const addrBytes = concatBytes([Uint8Array.of(0x70 | net.networkId), hashBytes]);
  return { address: bytesToAddress(addrBytes, net.networkId), addressBytes: addrBytes, scriptHash: bytesToHex(hashBytes), networkId: net.networkId };
}
export function cip57Blueprint(flatHex, network) {
  const { scriptHash, address } = enterpriseScriptAddress(flatHex, network);
  return {
    $comment: "CIP-57 blueprint (preview) generated by TurboCABOL Chain dialog",
    preamble: { title: "TurboCABOL contract", description: "Plutus V3 script compiled in TurboCABOL", version: "1.0.0" },
    validators: [{
      title: "validator", datum: null, redeemer: null,
      compiledCode: doubleCborHex(flatHex), hash: scriptHash, parameters: [],
    }],
    scriptAddress: address,
  };
}

// --- CIP-30 UTxO decoding -----------------------------------------------------
function unwrapTag24(value) {
  if (value && typeof value === "object" && value.tag === 24) return value.value;
  return value;
}
// Conway datum_option: [0, hash32] (datum hash) or
// [1, #6.24(bytes .cbor plutus_data)] (inline datum). Legacy bare
// #6.24(bytes) and bare 32-byte hash forms are also accepted.
function decodeDatumOption(value) {
  if (value === undefined || value === null) return { datumHex: null, datumHash: null };
  if (Array.isArray(value) && value.length === 2 && typeof value[0] === "bigint") {
    if (value[0] === 0n) return { datumHex: null, datumHash: bytesToHex(toBytes(value[1], "datum hash")) };
    if (value[0] === 1n) return { datumHex: bytesToHex(toBytes(unwrapTag24(value[1]), "inline datum")), datumHash: null };
    throw new Error("cardano_contract: datum_option tag must be 0 or 1");
  }
  const inner = unwrapTag24(value);
  if (inner instanceof Uint8Array) {
    // Bare legacy tag24(bytes): that is an inline datum, unless a
    // bare 32-byte value in array-form output meant a datum hash
    // (Shelley); the caller tags that case separately.
    return { datumHex: bytesToHex(inner), datumHash: null };
  }
  throw new Error("cardano_contract: unsupported datum_option shape");
}
function decodeValue(value) {
  // Returns {lovelace:BigInt, assets:[{policy,name,amount}]}
  if (typeof value === "bigint") return { lovelace: value, assets: [] };
  if (Array.isArray(value) && value.length === 2 && typeof value[0] === "bigint") {
    const assets = [];
    const policies = value[1];
    if (policies instanceof Map) {
      for (const [policy, names] of policies) {
        if (!(names instanceof Map)) continue;
        for (const [name, amount] of names) {
          assets.push({ policy: bytesToHex(toBytes(policy, "policy id")), name: bytesToHex(toBytes(name, "asset name")), amount: typeof amount === "bigint" ? amount : BigInt(amount) });
        }
      }
    }
    return { lovelace: value[0], assets };
  }
  throw new Error("cardano_contract: unsupported UTxO value shape");
}
export function decodeUtxo(cborHexOrBytes) {
  const decoded = cborDecodeWhole(toBytes(cborHexOrBytes, "UTxO CBOR"), "UTxO CBOR");
  if (!Array.isArray(decoded) || decoded.length !== 2) throw new Error("cardano_contract: UTxO must be [input, output]");
  const [input, output] = decoded;
  if (!Array.isArray(input) || input.length !== 2) throw new Error("cardano_contract: UTxO input must be [txHash, index]");
  const txHashBytes = toBytes(input[0], "UTxO tx hash");
  if (txHashBytes.length !== 32) throw new Error("cardano_contract: UTxO tx hash must be 32 bytes");
  const index = typeof input[1] === "bigint" ? Number(input[1]) : Number(input[1]);
  let addrBytes, valueRaw, datum = null, datumHash = null, scriptRef = null;
  if (Array.isArray(output)) {
    // Shelley: [address, value, datumHash?]; Babbage array-style
    // outputs carry a full datum_option as element 2. A bare
    // Uint8Array element is the Shelley datum hash.
    addrBytes = toBytes(output[0], "UTxO address");
    valueRaw = output[1];
    if (output[2] !== undefined) {
      if (output[2] instanceof Uint8Array && !(output[2] && typeof output[2] === "object" && "tag" in output[2])) {
        datumHash = bytesToHex(output[2]);
      } else {
        ({ datumHex: datum, datumHash } = decodeDatumOption(output[2]));
      }
    }
  } else if (output instanceof Map) {
    // Babbage/Conway: {0: addr, 1: value, 2?: datum_option, 3?: script_ref}
    addrBytes = toBytes(output.get(0n) ?? output.get(0), "UTxO address");
    valueRaw = output.get(1n) ?? output.get(1);
    const d = output.get(2n) ?? output.get(2);
    if (d !== undefined) ({ datumHex: datum, datumHash } = decodeDatumOption(d));
    const s = output.get(3n) ?? output.get(3);
    if (s !== undefined) scriptRef = s;
  } else {
    throw new Error("cardano_contract: UTxO output must be array or map");
  }
  if (!addrBytes || valueRaw === undefined) throw new Error("cardano_contract: UTxO output missing address/value");
  const { lovelace, assets } = decodeValue(valueRaw);
  const networkId = addrBytes[0] & 0x0f;
  return {
    txHash: bytesToHex(txHashBytes), index, lovelace, assets,
    addressBytes: addrBytes, address: bytesToAddress(addrBytes, networkId),
    datumHex: datum, datumHash, inlineDatum: datum !== null, hasScriptRef: scriptRef !== null,
  };
}
export function decodeUtxos(list) {
  if (!Array.isArray(list)) throw new Error("cardano_contract: CIP-30 getUtxos() must return an array");
  return list.map(decodeUtxo);
}
export async function fetchWalletUtxos(api) {
  if (!api || typeof api.getUtxos !== "function") throw new Error("cardano_contract: wallet does not expose getUtxos(); cannot build deploy/spend transactions");
  const raw = await api.getUtxos();
  return decodeUtxos(raw || []);
}
export async function fetchCollateral(api) {
  if (!api || typeof api.getCollateral !== "function") return [];
  const raw = await api.getCollateral();
  return decodeUtxos(raw || []);
}
export async function fetchChangeAddressBytes(api) {
  if (!api || typeof api.getChangeAddress !== "function") throw new Error("cardano_contract: wallet does not expose getChangeAddress()");
  const addr = await api.getChangeAddress();
  return addressToBytes(addr, "change address");
}

// --- Conway encoding helpers --------------------------------------------------
function txParams(params = {}) {
  return { ...DEFAULT_TX_PARAMS, ...params };
}
function encodeValue(lovelace, assets = []) {
  const lov = typeof lovelace === "bigint" ? lovelace : BigInt(lovelace);
  if (!assets || !assets.length) return cborInt(lov < 0n ? 0n : lov);
  const byPolicy = new Map();
  for (const a of assets) {
    const pol = a.policy.toLowerCase();
    if (!byPolicy.has(pol)) byPolicy.set(pol, new Map());
    const names = byPolicy.get(pol);
    const name = (a.name || "").toLowerCase();
    names.set(name, (names.get(name) || 0n) + (typeof a.amount === "bigint" ? a.amount : BigInt(a.amount)));
  }
  const policyParts = [];
  const sortedPolicies = Array.from(byPolicy.keys()).sort();
  for (const pol of sortedPolicies) {
    const names = byPolicy.get(pol);
    const nameParts = [];
    for (const name of Array.from(names.keys()).sort()) nameParts.push(cborBytes(name ? hexToBytes(name, "asset name") : new Uint8Array(0)), cborInt(names.get(name)));
    // empty asset name encodes as empty bytes (h'')
    policyParts.push(cborBytes(hexToBytes(pol, "policy id")), concatBytes([cborMapHeader(names.size), ...nameParts]));
  }
  return concatBytes([cborArrayHeader(2), cborInt(lov), concatBytes([cborMapHeader(policyParts.length / 2), ...policyParts])]);
}
function encodeInput(utxo) {
  return concatBytes([cborArrayHeader(2), cborBytes(hexToBytes(utxo.txHash, "input tx hash")), cborUint(BigInt(utxo.index))]);
}
function sortUtxos(utxos) {
  return utxos.slice().sort((a, b) => {
    const ah = a.txHash.toLowerCase(), bh = b.txHash.toLowerCase();
    if (ah < bh) return -1;
    if (ah > bh) return 1;
    return a.index - b.index;
  });
}
// Canonical deduped sorted input list (txHash, then index).
export function canonicalInputs(utxos) {
  const sorted = sortUtxos(utxos);
  const out = []; const seen = new Set();
  for (const u of sorted) {
    const key = `${u.txHash.toLowerCase()}#${u.index}`;
    if (seen.has(key)) continue;
    seen.add(key); out.push(u);
  }
  return out;
}
function encodeOutput({ addressBytes, lovelace, assets = [], datumHex = null, datumHashHex = null, inlineDatum = false, scriptRefEncoded = null }) {
  const hasDatum = !!(datumHex || datumHashHex);
  const parts = [cborMapHeader(hasDatum || scriptRefEncoded ? (hasDatum && scriptRefEncoded ? 4 : 3) : 2)];
  parts.push(cborUint(0n), cborBytes(addressBytes));
  parts.push(cborUint(1n), encodeValue(lovelace, assets));
  if (hasDatum) {
    // key 2: Conway datum_option — [1, #6.24(bytes .cbor datum)] for
    // an inline datum, [0, hash32] for a datum hash. An explicit
    // datumHashHex (raw 32-byte hash) wins; otherwise a non-inline
    // datumHex is hashed with blake2b-256 over its Plutus Data CBOR.
    parts.push(cborUint(2n));
    if (datumHashHex) {
      const hashBytes = toBytes(datumHashHex, "datum hash");
      if (hashBytes.length !== 32) throw new Error("cardano_contract: datumHashHex must be 32 bytes");
      parts.push(concatBytes([cborArrayHeader(2), cborInt(0n), cborBytes(hashBytes)]));
    } else if (inlineDatum) {
      parts.push(concatBytes([cborArrayHeader(2), cborInt(1n), cborTag(24, cborBytes(plutusDataFromSpec(datumHex)))]));
    } else {
      parts.push(concatBytes([cborArrayHeader(2), cborInt(0n), cborBytes(blake2b256(plutusDataFromSpec(datumHex)))]));
    }
  }
  if (scriptRefEncoded) parts.push(cborUint(3n), scriptRefEncoded);
  return concatBytes(parts);
}
function minUtxoLovelace(outputEncoded, params) {
  return (160n + BigInt(outputEncoded.length)) * params.coinsPerUTxOByte;
}
function makeTx(txBodyEncoded, witnessSetEncoded) {
  // Conway transaction = [tx_body, transaction_witness_set, is_valid, aux_data]
  const tx = concatBytes([cborArrayHeader(4), txBodyEncoded, witnessSetEncoded, Uint8Array.of(0xf5, 0xf6)]);
  const txHash = bytesToHex(blake2b256(txBodyEncoded));
  return { txHex: bytesToHex(tx), txHash, txBodyHex: bytesToHex(txBodyEncoded) };
}
function linearFee(txSize, params) {
  return params.minFeeB + params.minFeeA * (BigInt(txSize) + params.feeSizePadBytes);
}
function selectUtxos(walletUtxos, needLovelace, { pureAdaOnly = false } = {}) {
  const sorted = walletUtxos.slice().sort((a, b) => (a.lovelace > b.lovelace ? -1 : a.lovelace < b.lovelace ? 1 : 0));
  const selected = [];
  let total = 0n;
  const assetPool = [];
  for (const u of sorted) {
    if (pureAdaOnly && u.assets && u.assets.length) continue;
    selected.push(u); total += u.lovelace;
    if (u.assets) assetPool.push(...u.assets);
    if (total >= needLovelace) break;
  }
  if (total < needLovelace) throw new Error("cardano_contract: insufficient wallet UTxOs for requested lovelace (plus fees/minUTxO)");
  return { selected, total, assets: assetPool };
}
function assetsTotal(selected) {
  const map = new Map();
  for (const u of selected) for (const a of (u.assets || [])) {
    const k = `${a.policy.toLowerCase()}#${a.name.toLowerCase()}`;
    map.set(k, { policy: a.policy.toLowerCase(), name: a.name.toLowerCase(), amount: (map.get(k)?.amount || 0n) + a.amount, key: k });
  }
  return Array.from(map.values());
}

function buildTxBody(entries) {
  // entries: array of [key, encodedValue] already in ascending key order.
  const parts = [cborMapHeader(entries.length)];
  for (const [k, v] of entries) parts.push(cborUint(BigInt(k)), v);
  return concatBytes(parts);
}
function inputsEncoded(utxos) {
  return cborSet(canonicalInputs(utxos).map(u => encodeInput(u)));
}
function outputsEncoded(outputs) {
  return concatBytes([cborArrayHeader(outputs.length), ...outputs]);
}
const EMPTY_WS = Uint8Array.of(0xa0);

// 1. Deploy — lock funds at the script address (optional inline datum).
export function buildLockTx({ walletUtxos, changeAddress, scriptAddress, lockLovelace, datumHex = null, datumHashHex = null, inlineDatum = true, params: p = {} }) {
  const params = txParams(p);
  const changeBytes = addressToBytes(changeAddress, "change address");
  const scriptBytes = addressToBytes(scriptAddress, "script address");
  const lock = typeof lockLovelace === "bigint" ? lockLovelace : BigInt(lockLovelace);
  if (lock <= 0n) throw new Error("cardano_contract: lockLovelace must be positive");
  const lockOutput = encodeOutput({ addressBytes: scriptBytes, lovelace: lock, datumHex, datumHashHex, inlineDatum });
  const minLock = minUtxoLovelace(lockOutput, params);
  if (lock < minLock) throw new Error(`cardano_contract: lockLovelace ${lock} below minUTxO ${minLock} for the script output`);
  const need = lock + linearFee(1024, params) + 2000000n;
  const { selected, total } = selectUtxos(walletUtxos, need);
  const assets = assetsTotal(selected);
  const inputs = canonicalInputs(selected);
  let fee = linearFee(512, params);
  let change = 0n; let changeOutput = null;
  for (let iter = 0; iter < 12; iter++) {
    change = total - lock - fee;
    changeOutput = change > 0n ? encodeOutput({ addressBytes: changeBytes, lovelace: change, assets }) : null;
    if (changeOutput) {
      const minChange = minUtxoLovelace(changeOutput, params);
      if (change < minChange) { fee += change; change = 0n; changeOutput = null; }
    }
    if (change < 0n) throw new Error("cardano_contract: insufficient funds after fee for lock transaction");
    const outputs = changeOutput ? [lockOutput, changeOutput] : [lockOutput];
    const body = buildTxBody([[0, inputsEncoded(inputs)], [1, outputsEncoded(outputs)], [2, cborInt(fee)]]);
    const size = body.length + 256;
    const next = linearFee(size, params);
    if (next === fee) {
      const made = makeTx(body, EMPTY_WS);
      return { ...made, fee, inputs, changeLovelace: change, lockedLovelace: lock, scriptAddressBytes: scriptBytes, txSize: body.length };
    }
    fee = next;
  }
  throw new Error("cardano_contract: lock transaction fee did not converge");
}

// 2. Deploy — publish the Plutus V3 script as a CIP-33 reference script.
export function buildRefScriptTx({ walletUtxos, changeAddress, targetAddress = null, flatHex, params: p = {} }) {
  const params = txParams(p);
  const changeBytes = addressToBytes(changeAddress, "change address");
  const targetBytes = targetAddress ? addressToBytes(targetAddress, "target address") : changeBytes;
  const single = singleCborScript(flatHex);
  const plutusV3Script = cborBytes(single);
  // script_ref = tag24( CBOR([3, plutus_v3_script]) ) where plutus_v3_script
  // is double-CBOR cborBytes(singleCborScript(flatHex)) so the ledger unwraps
  // to single, hashes 0x03 || single, and CBOR-decodes single to flat_bytes.
  const scriptCbor = concatBytes([cborArrayHeader(2), cborInt(3n), plutusV3Script]);
  const scriptRefEncoded = cborTag(24, cborBytes(scriptCbor));
  const refFee = params.refScriptFeePerByte * BigInt(scriptRefEncoded.length + plutusV3Script.length);
  // Probe minUTxO with a 0-lovelace output of the same shape, then size exactly.
  const probe = encodeOutput({ addressBytes: targetBytes, lovelace: 0n, scriptRefEncoded });
  const minOut = minUtxoLovelace(probe, params);
  const need = minOut + linearFee(1024, params) + refFee + 2000000n;
  const { selected, total } = selectUtxos(walletUtxos, need);
  const assets = assetsTotal(selected);
  const inputs = canonicalInputs(selected);
  let fee = linearFee(512, params) + refFee;
  for (let iter = 0; iter < 12; iter++) {
    const change = total - minOut - fee;
    if (change < 0n) throw new Error("cardano_contract: insufficient funds for reference-script transaction");
    const changeOutput = encodeOutput({ addressBytes: changeBytes, lovelace: change, assets });
    if (change < minUtxoLovelace(changeOutput, params)) throw new Error("cardano_contract: reference-script change below minUTxO; lock more ADA");
    const refOutput = encodeOutput({ addressBytes: targetBytes, lovelace: minOut, scriptRefEncoded });
    const body = buildTxBody([[0, inputsEncoded(inputs)], [1, outputsEncoded([refOutput, changeOutput])], [2, cborInt(fee)]]);
    const size = body.length + 256;
    const next = linearFee(size, params) + refFee;
    if (next === fee) {
      const made = makeTx(body, EMPTY_WS);
      return { ...made, fee, refFee, inputs, refTxHash: made.txHash, refIndex: 0, scriptSize: scriptRefEncoded.length, changeLovelace: change };
    }
    fee = next;
  }
  throw new Error("cardano_contract: reference-script transaction fee did not converge");
}

// Conway script_data_hash: blake2b_256(redeemers || datums? || languages)
// redeemers: map {[tag,index]: [data, [mem,cpu]]} (tag 0 = spending);
// datums: set (tag 258) of datum CBOR, included ONLY when non-empty
// (an inline datum on the spent UTxO never enters witness_set[4], so
// it is omitted here too); languages: {2: PlutusV3 cost model} when
// any V3 redeemer is present (0=V1, 1=V2, 2=V3 — unlike script_ref,
// where V3 is 3).
export function computeScriptDataHash({ redeemerDataHex, redeemerIndex = 0, exUnits, datumHexes = [] }) {
  const redeemerCbor = concatBytes([
    cborMapHeader(1),
    concatBytes([cborArrayHeader(2), cborInt(0n), cborUint(BigInt(redeemerIndex))]),
    concatBytes([cborArrayHeader(2), plutusDataFromSpec(redeemerDataHex), concatBytes([cborArrayHeader(2), cborUint(BigInt(exUnits.mem)), cborUint(BigInt(exUnits.cpu))])]),
  ]);
  const datumBytesList = datumHexes.map(h => plutusDataFromSpec(h)).sort((a, b) => {
    const ah = bytesToHex(a), bh = bytesToHex(b);
    return ah < bh ? -1 : ah > bh ? 1 : 0;
  });
  const datumsCbor = datumBytesList.length ? cborSet(datumBytesList) : new Uint8Array(0);
  const languagesCbor = concatBytes([cborMapHeader(1), cborInt(2n), concatBytes([cborArrayHeader(PLUTUS_V3_COST_MODEL.length), ...PLUTUS_V3_COST_MODEL.map(n => cborInt(BigInt(n)))])]);
  return bytesToHex(blake2b256(concatBytes([redeemerCbor, datumsCbor, languagesCbor])));
}
export function exUnitsToFee(exUnits, params) {
  const mem = typeof exUnits.mem === "bigint" ? exUnits.mem : BigInt(exUnits.mem);
  const cpu = typeof exUnits.cpu === "bigint" ? exUnits.cpu : BigInt(exUnits.cpu);
  // ceil(mem*priceMemory + cpu*priceSteps) in lovelace.
  const memFee = Number(mem) * params.priceMemory;
  const cpuFee = Number(cpu) * params.priceSteps;
  return BigInt(Math.ceil(memFee + cpuFee));
}

// 3. Interact — spend a script UTxO (inline V3 witness or CIP-33 ref input).
export function buildSpendScriptTx({
  scriptUtxo, walletUtxos = [], collateralUtxos = [], changeAddress,
  destinationAddress = null, spendLovelace = null, flatHex = null,
  refInput = null, redeemerHex = "d87980", exUnits = { mem: 200000n, cpu: 10000000n },
  ttl = null, validityStart = null, requiredSigners = null,
  datumHex = null, inlineDatum = null, params: p = {},
}) {
  const params = txParams(p);
  if (!scriptUtxo || !scriptUtxo.txHash || scriptUtxo.index === undefined) throw new Error("cardano_contract: scriptUtxo {txHash,index} is required");
  const changeBytes = addressToBytes(changeAddress, "change address");
  const destBytes = destinationAddress ? addressToBytes(destinationAddress, "destination address") : changeBytes;
  const scriptInput = { txHash: scriptUtxo.txHash, index: scriptUtxo.index };
  const scriptLovelace = typeof scriptUtxo.lovelace === "bigint" ? scriptUtxo.lovelace
    : (scriptUtxo.lovelace !== undefined ? BigInt(scriptUtxo.lovelace) : 0n);
  const effectiveDatum = datumHex ?? scriptUtxo.datumHex ?? null;
  // Datum placement: an inline datum on the spent UTxO is read from
  // the output itself — it must NOT enter witness_set[4] nor the
  // script_data_hash preimage. Only a non-inline datum supplied for
  // a hash-locked UTxO goes into witness_set[4] (and the hash).
  // Inference: explicit inlineDatum wins; then scriptUtxo.inlineDatum
  // (decodeUtxo); then a lone datumHash means non-inline; otherwise
  // a known datumHex is treated as the inline datum decoded from
  // the UTxO (the dialog lock/spend flow).
  let isInlineDatum;
  if (inlineDatum !== null && inlineDatum !== undefined) isInlineDatum = !!inlineDatum;
  else if (scriptUtxo.inlineDatum !== undefined && scriptUtxo.inlineDatum !== null) isInlineDatum = !!scriptUtxo.inlineDatum;
  else if (scriptUtxo.datumHash) isInlineDatum = false;
  else isInlineDatum = !!effectiveDatum;
  if (!isInlineDatum && !effectiveDatum) {
    throw new Error("cardano_contract: spending a non-inline (hash-locked) UTxO requires its datum (datumHex) for witness_set[4]");
  }
  if (!isInlineDatum && scriptUtxo.datumHash && effectiveDatum) {
    const actual = bytesToHex(blake2b256(plutusDataFromSpec(effectiveDatum)));
    if (actual !== String(scriptUtxo.datumHash).toLowerCase()) {
      throw new Error("cardano_contract: datum hash mismatch: supplied datum does not hash to the script UTxO datum hash");
    }
  }
  const witnessDatumHexes = (!isInlineDatum && effectiveDatum) ? [effectiveDatum] : [];
  const useRef = !!refInput;
  if (!useRef && !flatHex) throw new Error("cardano_contract: spend needs either flatHex (inline V3 witness) or refInput (CIP-33 reference input)");
  // Collateral: CIP-30 collateral first, else a clean pure-ADA wallet UTxO.
  let collateral = null;
  const collPool = (collateralUtxos && collateralUtxos.length) ? collateralUtxos : walletUtxos;
  const collSorted = collPool.slice().sort((a, b) => (a.lovelace > b.lovelace ? -1 : 1));
  for (const c of collSorted) {
    if (c.assets && c.assets.length) continue;
    if (c.txHash.toLowerCase() === scriptUtxo.txHash.toLowerCase() && c.index === scriptUtxo.index) continue;
    collateral = c; break;
  }
  if (!collateral) throw new Error("cardano_contract: no pure-ADA collateral UTxO available (wallet getCollateral or a clean wallet UTxO is required)");
  const exFee = exUnitsToFee(exUnits, params);
  const refFee = useRef ? params.refScriptFeePerByte * 64n : 0n;
  const allInputs = canonicalInputs([scriptInput, ...walletUtxos.filter(u => !(u.txHash.toLowerCase() === collateral.txHash.toLowerCase() && u.index === collateral.index))]);
  const scriptIndex = allInputs.findIndex(u => u.txHash.toLowerCase() === scriptUtxo.txHash.toLowerCase() && u.index === scriptUtxo.index);
  if (scriptIndex < 0) throw new Error("cardano_contract: script input missing from canonical input list");
  const walletNonColl = walletUtxos.filter(u => !(u.txHash.toLowerCase() === collateral.txHash.toLowerCase() && u.index === collateral.index));
  const walletTotal = walletNonColl.reduce((s, u) => s + u.lovelace, 0n);
  const walletAssets = assetsTotal(walletUtxos.filter(u => !(u.txHash.toLowerCase() === collateral.txHash.toLowerCase() && u.index === collateral.index)));
  const spend = spendLovelace !== null && spendLovelace !== undefined ? (typeof spendLovelace === "bigint" ? spendLovelace : BigInt(spendLovelace)) : null;
  const scriptDataHash = computeScriptDataHash({
    redeemerDataHex: redeemerHex, redeemerIndex: scriptIndex, exUnits,
    datumHexes: witnessDatumHexes,
  });
  const totalCollateralFor = fee => (fee * params.collateralPercentage + 99n) / 100n;
  let fee = linearFee(1024, params) + exFee + refFee;
  for (let iter = 0; iter < 12; iter++) {
    const totalCollateral = totalCollateralFor(fee);
    if (collateral.lovelace < totalCollateral) throw new Error("cardano_contract: collateral UTxO too small for total collateral (150% of fee)");
    const collateralReturn = collateral.lovelace - totalCollateral;
    const destLovelace = spend !== null ? spend : scriptLovelace;
    const available = scriptLovelace + walletTotal;
    let change = available - destLovelace - fee;
    if (change < 0n) throw new Error("cardano_contract: insufficient funds for spend transaction");
    const destOutput = encodeOutput({ addressBytes: destBytes, lovelace: destLovelace, assets: [] });
    if (destLovelace < minUtxoLovelace(destOutput, params)) throw new Error("cardano_contract: spend destination below minUTxO");
    const outputs = [destOutput];
    let changeOutput = null;
    if (change > 0n) {
      changeOutput = encodeOutput({ addressBytes: changeBytes, lovelace: change, assets: walletAssets });
      if (change < minUtxoLovelace(changeOutput, params)) { fee += change; change = 0n; changeOutput = null; }
      else outputs.push(changeOutput);
    }
    const bodyEntries = [
      [0, inputsEncoded(allInputs)],
      [1, outputsEncoded(outputs)],
      [2, cborInt(fee)],
    ];
    if (ttl !== null && ttl !== undefined) bodyEntries.push([3, cborUint(BigInt(ttl))]);
    if (validityStart !== null && validityStart !== undefined) bodyEntries.push([8, cborUint(BigInt(validityStart))]);
    bodyEntries.push([11, cborBytes(hexToBytes(scriptDataHash, "script_data_hash"))]);
    bodyEntries.push([13, cborSet([encodeInput(collateral)])]);
    if (requiredSigners && requiredSigners.length) {
      // Conway required_signers (key 14) is a set (tag 258), canonically sorted.
      const signerItems = requiredSigners.map(sg => cborBytes(toBytes(sg, "required signer"))).sort((x, y) => {
        const hx = bytesToHex(x), hy = bytesToHex(y);
        return hx < hy ? -1 : hx > hy ? 1 : 0;
      });
      bodyEntries.push([14, cborSet(signerItems)]);
    }
    // Collateral return (key 16) is an output and must meet minUTxO;
    // a zero/sub-minUTxO return is omitted and the whole collateral
    // input is taken as total_collateral (key 17) instead.
    let effectiveTotalCollateral = totalCollateral;
    let effectiveCollateralReturn = collateralReturn;
    if (collateralReturn > 0n) {
      const collRetOutput = encodeOutput({ addressBytes: changeBytes, lovelace: collateralReturn, assets: [] });
      if (collateralReturn >= minUtxoLovelace(collRetOutput, params)) {
        bodyEntries.push([16, collRetOutput]);
      } else {
        effectiveTotalCollateral = collateral.lovelace;
        effectiveCollateralReturn = 0n;
      }
    } else {
      effectiveTotalCollateral = collateral.lovelace;
      effectiveCollateralReturn = 0n;
    }
    bodyEntries.push([17, cborInt(effectiveTotalCollateral)]);
    if (useRef) bodyEntries.push([18, cborSet([encodeInput({ txHash: refInput.txHash, index: refInput.index })])]);
    bodyEntries.sort((a, b) => a[0] - b[0]);
    const body = buildTxBody(bodyEntries);
    // Witness set keys ascending: 4 (datums, non-inline only),
    // 5 (redeemers), 7 (plutus V3 scripts, inline witness only).
    const witnessEntryCount = 1 + witnessDatumHexes.length + (useRef ? 0 : 1);
    const witnessParts = [cborMapHeader(witnessEntryCount)];
    if (witnessDatumHexes.length) {
      witnessParts.push(cborUint(4n), cborSet(witnessDatumHexes.map(h => plutusDataFromSpec(h))));
    }
    witnessParts.push(cborUint(5n), concatBytes([
      cborMapHeader(1),
      concatBytes([cborArrayHeader(2), cborInt(0n), cborUint(BigInt(scriptIndex))]),
      concatBytes([cborArrayHeader(2), plutusDataFromSpec(redeemerHex), concatBytes([cborArrayHeader(2), cborUint(BigInt(exUnits.mem)), cborUint(BigInt(exUnits.cpu))])]),
    ]));
    if (!useRef) {
      // plutus_v3_script on wire is double-CBOR cborBytes(singleCborScript(flatHex))
      // inside Conway nonempty_set (tag 258): ledger unwraps outer bytes to single,
      // hashes 0x03 || single, and CBOR-decodes single to flat_bytes.
      witnessParts.push(cborUint(7n), cborSet([cborBytes(singleCborScript(flatHex))]));
    }
    const witnessSet = concatBytes(witnessParts);
    // Pad for the signed VKey witness the wallet adds (~103 bytes:
    // 28-byte vkey + 64-byte signature under key 0), as in lock/ref.
    const size = body.length + witnessSet.length + 256;
    const next = linearFee(size, params) + exFee + refFee;
    if (next === fee) {
      const made = makeTx(body, witnessSet);
      return {
        ...made, fee, exFee, scriptIndex, scriptDataHash,
        totalCollateral: effectiveTotalCollateral, collateralReturn: effectiveCollateralReturn,
        collateralInput: collateral, inlineDatum: isInlineDatum,
        inputs: allInputs, changeLovelace: change,
      };
    }
    fee = next;
  }
  throw new Error("cardano_contract: spend transaction fee did not converge");
}

// Wallet-facing async wrappers (CIP-30 api in, unsigned tx hex out).
export async function buildLockTxForWallet(api, opts) {
  const walletUtxos = await fetchWalletUtxos(api);
  const changeAddress = await fetchChangeAddressBytes(api);
  return buildLockTx({ walletUtxos, changeAddress, ...opts });
}
export async function buildRefScriptTxForWallet(api, opts) {
  const walletUtxos = await fetchWalletUtxos(api);
  const changeAddress = await fetchChangeAddressBytes(api);
  return buildRefScriptTx({ walletUtxos, changeAddress, ...opts });
}
export async function buildSpendScriptTxForWallet(api, opts) {
  const walletUtxos = await fetchWalletUtxos(api);
  const collateralUtxos = await fetchCollateral(api);
  const changeAddress = await fetchChangeAddressBytes(api);
  return buildSpendScriptTx({ walletUtxos, collateralUtxos, changeAddress, ...opts });
}



