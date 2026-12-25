// SPDX-License-Identifier: Apache-2.0
/* Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
//
// Pure-JS Conway (Plutus V3) sponsor tx builder for BEAN testnet lanes.
// Zero npm dependencies: Blake2b + SHA-512 + Ed25519 are vendored from
// the proven uplc-dev/doom/midgard_tx.js primitives (byte-identical in
// Node and Cloudflare Workers); CBOR/Bech32/tx shapes mirror the proven
// web/cardano_contract.js builders (live testnet E2E). Testnet ONLY:
// mainnet is hard-rejected here and no mainnet key ever reaches a Worker.

import { PLUTUS_V3_COST_MODEL } from "../web/cardano_contract.js";

const te = new TextEncoder();
export function fail(message, status = 400, code = null) {
  const e = new Error(message);
  e.status = status;
  if (code) e.code = code;
  return e;
}

// ------------------------------------------------------------------- hex
export function hexToBytes(hex) {
  if (hex instanceof Uint8Array) return hex.slice();
  const h = String(hex ?? "").replace(/\s+/g, "").replace(/^0x/, "").toLowerCase();
  if (h.length % 2 || !/^[0-9a-f]*$/.test(h)) throw fail("tx_builder: invalid hex string", 400);
  const out = new Uint8Array(h.length / 2);
  for (let i = 0; i < out.length; i++) out[i] = parseInt(h.slice(i * 2, i * 2 + 2), 16);
  return out;
}
export function bytesToHex(bytes) { return Array.from(bytes, b => b.toString(16).padStart(2, "0")).join(""); }
export function concatBytes(parts) {
  let n = 0;
  for (const p of parts) n += p.length;
  const out = new Uint8Array(n);
  let o = 0;
  for (const p of parts) { out.set(p, o); o += p.length; }
  return out;
}
const toBytes = (v, what = "bytes") => {
  if (v instanceof Uint8Array) return v;
  if (typeof v === "string") return hexToBytes(v);
  throw fail(`tx_builder: ${what} must be bytes or hex`, 400);
};

// --------------------------------------------------------------- Blake2b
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
  const h = [...B2_IV];
  h[0] ^= 0x01010000n ^ BigInt(outLen);
  const compress = (block, t, last) => {
    const m = new Array(16);
    for (let i = 0; i < 16; i++) { let w = 0n; for (let j = 0; j < 8; j++) w |= BigInt(block[i * 8 + j]) << (8n * BigInt(j)); m[i] = w; }
    const v = [...h, ...B2_IV];
    v[12] ^= t & M64;
    if (last) v[14] ^= M64;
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
  let t = 0n, off = 0;
  while (data.length - off > 128) { t += 128n; compress(data.subarray(off, off + 128), t, false); off += 128; }
  const lastBlock = new Uint8Array(128);
  const rem = data.length - off;
  lastBlock.set(data.subarray(off));
  t += BigInt(rem);
  compress(lastBlock, t, true);
  const full = new Uint8Array(64);
  for (let i = 0; i < 8; i++) { let w = h[i]; for (let j = 0; j < 8; j++) { full[i * 8 + j] = Number(w & 0xffn); w >>= 8n; } }
  return full.slice(0, outLen);
}
export const blake2b256 = d => blake2b(d, 32);
export const blake2b224 = d => blake2b(d, 28);

// ---------------------------------------------------------------- SHA-512
const S512_K = [
  0x428a2f98d728ae22n, 0x7137449123ef65cdn, 0xb5c0fbcfec4d3b2fn, 0xe9b5dba58189dbbcn,
  0x3956c25bf348b538n, 0x59f111f1b605d019n, 0x923f82a4af194f9bn, 0xab1c5ed5da6d8118n,
  0xd807aa98a3030242n, 0x12835b0145706fben, 0x243185be4ee4b28cn, 0x550c7dc3d5ffb4e2n,
  0x72be5d74f27b896fn, 0x80deb1fe3b1696b1n, 0x9bdc06a725c71235n, 0xc19bf174cf692694n,
  0xe49b69c19ef14ad2n, 0xefbe4786384f25e3n, 0x0fc19dc68b8cd5b5n, 0x240ca1cc77ac9c65n,
  0x2de92c6f592b0275n, 0x4a7484aa6ea6e483n, 0x5cb0a9dcbd41fbd4n, 0x76f988da831153b5n,
  0x983e5152ee66dfabn, 0xa831c66d2db43210n, 0xb00327c898fb213fn, 0xbf597fc7beef0ee4n,
  0xc6e00bf33da88fc2n, 0xd5a79147930aa725n, 0x06ca6351e003826fn, 0x142929670a0e6e70n,
  0x27b70a8546d22ffcn, 0x2e1b21385c26c926n, 0x4d2c6dfc5ac42aedn, 0x53380d139d95b3dfn,
  0x650a73548baf63den, 0x766a0abb3c77b2a8n, 0x81c2c92e47edaee6n, 0x92722c851482353bn,
  0xa2bfe8a14cf10364n, 0xa81a664bbc423001n, 0xc24b8b70d0f89791n, 0xc76c51a30654be30n,
  0xd192e819d6ef5218n, 0xd69906245565a910n, 0xf40e35855771202an, 0x106aa07032bbd1b8n,
  0x19a4c116b8d2d0c8n, 0x1e376c085141ab53n, 0x2748774cdf8eeb99n, 0x34b0bcb5e19b48a8n,
  0x391c0cb3c5c95a63n, 0x4ed8aa4ae3418acbn, 0x5b9cca4f7763e373n, 0x682e6ff3d6b2b8a3n,
  0x748f82ee5defb2fcn, 0x78a5636f43172f60n, 0x84c87814a1f0ab72n, 0x8cc702081a6439ecn,
  0x90befffa23631e28n, 0xa4506cebde82bde9n, 0xbef9a3f7b2c67915n, 0xc67178f2e372532bn,
  0xca273eceea26619cn, 0xd186b8c721c0c207n, 0xeada7dd6cde0eb1en, 0xf57d4f7fee6ed178n,
  0x06f067aa72176fban, 0x0a637dc5a2c898a6n, 0x113f9804bef90daen, 0x1b710b35131c471bn,
  0x28db77f523047d84n, 0x32caab7b40c72493n, 0x3c9ebe0a15c9bebcn, 0x431d67c49c100d4cn,
  0x4cc5d4becb3e42b6n, 0x597f299cfc657e2an, 0x5fcb6fab3ad6faecn, 0x6c44198c4a475817n,
];
const S512_H0 = [
  0x6a09e667f3bcc908n, 0xbb67ae8584caa73bn, 0x3c6ef372fe94f82bn, 0xa54ff53a5f1d36f1n,
  0x510e527fade682d1n, 0x9b05688c2b3e6c1fn, 0x1f83d9abfb41bd6bn, 0x5be0cd19137e2179n,
];
export function sha512Pure(input) {
  const data = toBytes(input, "sha512 input");
  const bitLen = BigInt(data.length) * 8n;
  const padded = new Uint8Array((((data.length + 17 + 127) >> 7) << 7));
  padded.set(data);
  padded[data.length] = 0x80;
  const dv = new DataView(padded.buffer);
  dv.setUint32(padded.length - 4, Number(bitLen & 0xffffffffn));
  dv.setUint32(padded.length - 8, Number((bitLen >> 32n) & 0xffffffffn));
  const H = [...S512_H0];
  const w = new Array(80);
  for (let off = 0; off < padded.length; off += 128) {
    for (let i = 0; i < 16; i++) w[i] = dv.getBigUint64(off + i * 8);
    for (let i = 16; i < 80; i++) {
      const s0 = rotr64(w[i - 15], 1) ^ rotr64(w[i - 15], 8) ^ (w[i - 15] >> 7n);
      const s1 = rotr64(w[i - 2], 19) ^ rotr64(w[i - 2], 61) ^ (w[i - 2] >> 6n);
      w[i] = (w[i - 16] + s0 + w[i - 7] + s1) & M64;
    }
    let [a, b, c, d, e, f, g, h] = H;
    for (let i = 0; i < 80; i++) {
      const S1 = rotr64(e, 14) ^ rotr64(e, 18) ^ rotr64(e, 41);
      const ch = (e & f) ^ (~e & M64 & g);
      const t1 = (h + S1 + ch + S512_K[i] + w[i]) & M64;
      const S0 = rotr64(a, 28) ^ rotr64(a, 34) ^ rotr64(a, 39);
      const maj = (a & b) ^ (a & c) ^ (b & c);
      const t2 = (S0 + maj) & M64;
      h = g; g = f; f = e; e = (d + t1) & M64;
      d = c; c = b; b = a; a = (t1 + t2) & M64;
    }
    H[0] = (H[0] + a) & M64; H[1] = (H[1] + b) & M64; H[2] = (H[2] + c) & M64; H[3] = (H[3] + d) & M64;
    H[4] = (H[4] + e) & M64; H[5] = (H[5] + f) & M64; H[6] = (H[6] + g) & M64; H[7] = (H[7] + h) & M64;
  }
  const out = new Uint8Array(64);
  const odv = new DataView(out.buffer);
  for (let i = 0; i < 8; i++) odv.setBigUint64(i * 8, H[i]);
  return out;
}

// --------------------------------------------------------------- Ed25519
// Pure-JS RFC 8032 (vendored pattern from midgard_tx.js): twisted Edwards
// -x^2 + y^2 = 1 + d x^2 y^2 over GF(2^255-19), affine BigInt.
const ED_Q = 2n ** 255n - 19n;
const ED_L = 2n ** 252n + 27742317777372353535851937790883648493n;
const modQ = x => ((x % ED_Q) + ED_Q) % ED_Q;
function modPowQ(base, exp) {
  let b = modQ(base), r = 1n, e = exp;
  while (e > 0n) { if (e & 1n) r = (r * b) % ED_Q; b = (b * b) % ED_Q; e >>= 1n; }
  return r;
}
const invQ = x => modPowQ(x, ED_Q - 2n);
const ED_D = modQ(-121665n * invQ(121666n));
const ED_I = modPowQ(2n, (ED_Q - 1n) / 4n);
function xRecover(y) {
  const xx = modQ((y * y - 1n) * invQ(modQ(ED_D * y * y + 1n)));
  let x = modPowQ(xx, (ED_Q + 3n) / 8n);
  if (modQ(x * x - xx) !== 0n) x = modQ(x * ED_I);
  if (modQ(x * x - xx) !== 0n) throw fail("tx_builder: invalid Ed25519 point", 500);
  return x;
}
function decodePoint(bytes) {
  if (bytes.length !== 32) throw fail("tx_builder: Ed25519 point must be 32 bytes", 500);
  let y = 0n;
  for (let i = 31; i >= 0; i--) y = (y << 8n) | BigInt(bytes[i]);
  const sign = (y >> 255n) & 1n;
  y &= (1n << 255n) - 1n;
  let x = xRecover(y);
  if ((x & 1n) !== sign) x = modQ(-x);
  return { x, y };
}
function encodePoint(P) {
  const out = new Uint8Array(32);
  let y = modQ(P.y) | ((modQ(P.x) & 1n) << 255n);
  for (let i = 0; i < 32; i++) { out[i] = Number(y & 0xffn); y >>= 8n; }
  return out;
}
function pointAdd(P, R) {
  const a = modQ(P.x * R.x), b = modQ(P.y * R.y), c = modQ(P.x * R.y), d = modQ(P.y * R.x);
  const t = modQ(ED_D * a * b);
  return { x: modQ((c + d) * invQ(modQ(1n + t))), y: modQ((b + a) * invQ(modQ(1n - t))) };
}
function scalarMult(P, e) {
  let r = { x: 0n, y: 1n }, b = P, k = e;
  while (k > 0n) { if (k & 1n) r = pointAdd(r, b); b = pointAdd(b, b); k >>= 1n; }
  return r;
}
const ED_BASE = decodePoint(new Uint8Array([0x58, ...new Array(31).fill(0x66)]));
function clampScalar(h32) {
  const a = new Uint8Array(h32);
  a[0] &= 248; a[31] &= 63; a[31] |= 64;
  let v = 0n;
  for (let i = 31; i >= 0; i--) v = (v << 8n) | BigInt(a[i]);
  return v;
}
function leInt(bytes) { let v = 0n; for (let i = bytes.length - 1; i >= 0; i--) v = (v << 8n) | BigInt(bytes[i]); return v; }
function intToLE(v, len) { const out = new Uint8Array(len); let x = v; for (let i = 0; i < len; i++) { out[i] = Number(x & 0xffn); x >>= 8n; } return out; }
function checkSeed(seed) {
  const s = toBytes(seed, "Ed25519 seed");
  if (s.length !== 32) throw fail("tx_builder: Ed25519 seed must be 32 bytes", 400);
  return s;
}
export function ed25519PublicKeyPure(seed) {
  const h = sha512Pure(checkSeed(seed));
  return encodePoint(scalarMult(ED_BASE, clampScalar(h.subarray(0, 32))));
}
export function ed25519SignPure(seed, msg) {
  const s = checkSeed(seed);
  const m = toBytes(msg, "Ed25519 message");
  const h = sha512Pure(s);
  const a = clampScalar(h.subarray(0, 32));
  const prefix = h.subarray(32, 64);
  const A = encodePoint(scalarMult(ED_BASE, a));
  const r = leInt(sha512Pure(concatBytes([prefix, m]))) % ED_L;
  const R = encodePoint(scalarMult(ED_BASE, r));
  const k = leInt(sha512Pure(concatBytes([R, A, m]))) % ED_L;
  const S = (r + k * a) % ED_L;
  return concatBytes([R, intToLE(S, 32)]);
}
export function ed25519VerifyPure(pub, msg, sig) {
  try {
    const p = toBytes(pub), m = toBytes(msg), s = toBytes(sig);
    if (p.length !== 32 || s.length !== 64) return false;
    const A = decodePoint(p);
    const R = decodePoint(s.subarray(0, 32));
    const S = leInt(s.subarray(32, 64));
    if (S >= ED_L) return false;
    const k = leInt(sha512Pure(concatBytes([s.subarray(0, 32), p, m]))) % ED_L;
    return bytesToHex(encodePoint(scalarMult(ED_BASE, S))) === bytesToHex(encodePoint(pointAdd(R, scalarMult(A, k))));
  } catch { return false; }
}
// WebCrypto Ed25519 first (fast), pure-JS fallback (identical, slower).
export async function signerFromSeed(seed) {
  const s = checkSeed(seed);
  const subtle = globalThis.crypto?.subtle;
  if (subtle?.importKey && subtle?.sign) {
    try {
      const pkcs8 = concatBytes([
        new Uint8Array([0x30, 0x2e, 0x02, 0x01, 0x00, 0x30, 0x05, 0x06, 0x03, 0x2b, 0x65, 0x70, 0x04, 0x22, 0x04, 0x20]),
        s,
      ]);
      const priv = await subtle.importKey("pkcs8", pkcs8, { name: "Ed25519" }, true, ["sign"]);
      let pubkeyBytes;
      try { pubkeyBytes = new Uint8Array(await subtle.exportKey("raw", priv.publicKey)); }
      catch {
        const jwk = await subtle.exportKey("jwk", priv.publicKey);
        let b64 = String(jwk.x).replaceAll("-", "+").replaceAll("_", "/");
        while (b64.length % 4) b64 += "=";
        pubkeyBytes = typeof Buffer !== "undefined" ? new Uint8Array(Buffer.from(b64, "base64")) : Uint8Array.from(atob(b64), c => c.charCodeAt(0));
      }
      if (pubkeyBytes.length === 32) {
        return { pubkeyBytes, signFn: async msg => new Uint8Array(await subtle.sign("Ed25519", priv, msg)) };
      }
    } catch { /* pure-JS fallback below */ }
  }
  return { pubkeyBytes: ed25519PublicKeyPure(s), signFn: msg => ed25519SignPure(s, msg) };
}
export function deriveEnterprise(seed) {
  const pubkeyBytes = ed25519PublicKeyPure(seed);
  const pkhBytes = blake2b224(pubkeyBytes);
  return { pubkeyBytes, pkhBytes, addressBytes: concatBytes([new Uint8Array([0x60]), pkhBytes]) };
}

// ---------------------------------------------------------------- networks
export const SPONSOR_NETWORKS = Object.freeze({
  preprod: Object.freeze({ name: "preprod", networkId: 0, networkMagic: 1 }),
  preview: Object.freeze({ name: "preview", networkId: 0, networkMagic: 2 }),
});
export function sponsorNetwork(name) {
  const key = String(name || "").toLowerCase();
  if (key === "mainnet") throw fail("Sponsor relayer: mainnet is forbidden (preprod/preview testnets only)", 403, "MAINNET_FORBIDDEN");
  const net = SPONSOR_NETWORKS[key];
  if (!net) throw fail(`tx_builder: unknown sponsor network ${JSON.stringify(String(name))} (expected preprod or preview)`, 400);
  return net;
}
export const MAX_SCRIPT_BYTES = 16 * 1024;
export const MAX_MEM = 4000000;
export const MAX_STEPS = 2000000000;
export const LOCK_LOVELACE = 2000000n;
export function assertScriptSize(flatBytes) {
  const len = flatBytes instanceof Uint8Array ? flatBytes.length : String(flatBytes || "").length / 2;
  if (!Number.isInteger(len) || len <= 0) throw fail("tx_builder: script must be non-empty flat bytes", 400);
  if (len > MAX_SCRIPT_BYTES) throw fail(`tx_builder: script is ${len} bytes, exceeding the ${MAX_SCRIPT_BYTES}-byte sponsor cap`, 413, "SCRIPT_TOO_LARGE");
  return len;
}
export function assertExUnits(exUnits) {
  const mem = Number(exUnits?.mem), steps = Number(exUnits?.steps ?? exUnits?.cpu);
  if (!Number.isInteger(mem) || !Number.isInteger(steps) || mem <= 0 || steps <= 0) throw fail("tx_builder: exUnits {mem, steps} must be positive integers", 400);
  if (mem > MAX_MEM || steps > MAX_STEPS) throw fail(`tx_builder: exUnits mem=${mem} steps=${steps} exceed caps (mem <= ${MAX_MEM}, steps <= ${MAX_STEPS})`, 422, "EXUNITS_TOO_LARGE");
  return { mem, steps };
}

// ------------------------------------------------------------------- CBOR
export class CborTag { constructor(tag, value) { this.tag = tag; this.value = value; } }
export class RawCbor { constructor(bytes) { this.bytes = toBytes(bytes); } }
function cborHead(major, arg) {
  const m = major << 5;
  const a = typeof arg === "bigint" ? arg : BigInt(arg);
  if (a < 24n) return new Uint8Array([m | Number(a)]);
  if (a < 256n) return new Uint8Array([m | 24, Number(a)]);
  if (a < 65536n) { const b = new Uint8Array(3); new DataView(b.buffer).setUint16(1, Number(a)); b[0] = m | 25; return b; }
  if (a < 4294967296n) { const b = new Uint8Array(5); new DataView(b.buffer).setUint32(1, Number(a)); b[0] = m | 26; return b; }
  const b = new Uint8Array(9);
  b[0] = m | 27;
  for (let i = 0; i < 8; i++) b[8 - i] = Number((a >> BigInt(i * 8)) & 0xffn);
  return b;
}
export const cborUint = n => cborHead(0, n);
export const cborInt = n => { const v = typeof n === "bigint" ? n : BigInt(n); return v >= 0n ? cborHead(0, v) : cborHead(1, -1n - v); };
export const cborBytes = b => { const bytes = toBytes(b); return concatBytes([cborHead(2, bytes.length), bytes]); };
export const cborText = s => { const b = te.encode(String(s)); return concatBytes([cborHead(3, b.length), b]); };
export const cborArrayHeader = n => cborHead(4, n);
export const cborMapHeader = n => cborHead(5, n);
export const cborTagBytes = (tag, encoded) => concatBytes([cborHead(6, tag), toBytes(encoded)]);
export const cborSet = itemsEncoded => cborTagBytes(258, concatBytes([cborArrayHeader(itemsEncoded.length), ...itemsEncoded]));
export function encodeCbor(v) {
  if (v instanceof RawCbor) return v.bytes;
  if (v instanceof CborTag) return concatBytes([cborHead(6, v.tag), encodeCbor(v.value)]);
  if (v === null || v === undefined) return new Uint8Array([0xf6]);
  if (v === true) return new Uint8Array([0xf5]);
  if (v === false) return new Uint8Array([0xf4]);
  if (typeof v === "bigint" || (typeof v === "number" && Number.isInteger(v))) return cborInt(v);
  if (v instanceof Uint8Array) return cborBytes(v);
  if (typeof v === "string") return cborText(v);
  if (Array.isArray(v)) return concatBytes([cborArrayHeader(v.length), ...v.map(encodeCbor)]);
  if (v instanceof Map) {
    const parts = [cborMapHeader(v.size)];
    for (const [k, val] of v) parts.push(encodeCbor(k), encodeCbor(val));
    return concatBytes(parts);
  }
  throw fail(`tx_builder: cannot CBOR-encode ${typeof v}`, 500);
}
export function decodeCbor(bytes) {
  const data = toBytes(bytes);
  let pos = 0;
  const failAt = m => { throw fail(`tx_builder: cbor decode: ${m}`, 400); };
  function readArg(ai) {
    if (ai < 24) return ai;
    if (ai === 24) { if (pos >= data.length) failAt("truncated"); return data[pos++]; }
    if (ai === 25) { if (pos + 2 > data.length) failAt("truncated"); const v = (data[pos] << 8) | data[pos + 1]; pos += 2; return v; }
    if (ai === 26) { if (pos + 4 > data.length) failAt("truncated"); const v = ((data[pos] * 16777216 + data[pos + 1] * 65536 + data[pos + 2] * 256 + data[pos + 3]) >>> 0); pos += 4; return v; }
    if (ai === 27) { if (pos + 8 > data.length) failAt("truncated"); let v = 0n; for (let i = 0; i < 8; i++) v = (v << 8n) | BigInt(data[pos++]); return v; }
    if (ai === 31) return -1;
    return failAt("bad additional info");
  }
  function readValue() {
    if (pos >= data.length) failAt("truncated");
    const ib = data[pos++];
    const major = ib >> 5, ai = ib & 31;
    if (major === 0) return readArg(ai);
    if (major === 1) { const a = readArg(ai); return typeof a === "bigint" ? -1n - a : -1 - a; }
    if (major === 2) {
      const len = readArg(ai);
      if (len === -1) { const chunks = []; for (;;) { if (pos >= data.length) failAt("unterminated bytes"); if (data[pos] === 0xff) { pos++; break; } chunks.push(readValue()); } return concatBytes(chunks); }
      if (pos + len > data.length) failAt("truncated bytes");
      const out = data.slice(pos, pos + len); pos += len; return out;
    }
    if (major === 3) {
      const len = readArg(ai);
      if (len === -1 || pos + len > data.length) failAt("truncated text");
      const s = new TextDecoder().decode(data.subarray(pos, pos + len)); pos += len; return s;
    }
    if (major === 4) {
      const len = readArg(ai); const arr = [];
      if (len === -1) { for (;;) { if (pos >= data.length) failAt("unterminated list"); if (data[pos] === 0xff) { pos++; break; } arr.push(readValue()); } }
      else for (let i = 0; i < len; i++) arr.push(readValue());
      return arr;
    }
    if (major === 5) {
      const len = readArg(ai); const map = new Map();
      if (len === -1) { for (;;) { if (pos >= data.length || data[pos] === 0xff) { pos++; break; } const k = readValue(); map.set(k, readValue()); } }
      else for (let i = 0; i < len; i++) { const k = readValue(); map.set(k, readValue()); }
      return map;
    }
    if (major === 6) { const tag = readArg(ai); return new CborTag(typeof tag === "bigint" ? Number(tag) : tag, readValue()); }
    if (ai === 20) return false;
    if (ai === 21) return true;
    if (ai === 22) return null;
    if (ai === 23) return undefined;
    return failAt("unsupported simple/float");
  }
  const v = readValue();
  if (pos !== data.length) failAt("trailing bytes");
  return v;
}
export function assertValidCbor(bytes, what = "CBOR") {
  decodeCbor(bytes);
  return toBytes(bytes);
}

// ----------------------------------------------------------------- bech32
const B32 = "qpzry9x8gf2tvdw0s3jn54khce6mua7l";
function convertBits(data, from, to, pad = true) {
  let acc = 0, bits = 0; const out = []; const maxv = (1 << to) - 1;
  for (const value of data) {
    acc = (acc << from) | value; bits += from;
    while (bits >= to) { bits -= to; out.push((acc >> bits) & maxv); }
  }
  if (pad) { if (bits) out.push((acc << (to - bits)) & maxv); }
  return Uint8Array.from(out);
}
function polymod(values) {
  const GEN = [0x3b6a57b2, 0x26508e6d, 0x1ea119fa, 0x3d4233dd, 0x2a1462b3];
  let chk = 1;
  for (const v of values) { const top = chk >> 25; chk = ((chk & 0x1ffffff) << 5) ^ v; for (let i = 0; i < 5; i++) if ((top >> i) & 1) chk ^= GEN[i]; }
  return chk;
}
function hrpExpand(hrp) { const out = []; for (const c of hrp) out.push(c.charCodeAt(0) >> 5); out.push(0); for (const c of hrp) out.push(c.charCodeAt(0) & 31); return out; }
export function bech32Encode(hrp, payload) {
  const data = convertBits(toBytes(payload), 8, 5, true);
  const values = [...hrpExpand(hrp), ...data];
  const pm = polymod([...values, 0, 0, 0, 0, 0, 0]) ^ 1;
  const checksum = [];
  for (let i = 0; i < 6; i++) checksum.push((pm >> (5 * (5 - i))) & 31);
  return hrp + "1" + [...data, ...checksum].map(v => B32[v]).join("");
}
export function bytesToAddress(bytes, networkId = 0) {
  return bech32Encode(Number(networkId) === 1 ? "addr" : "addr_test", toBytes(bytes));
}
export function addressToBytes(address) {
  if (address instanceof Uint8Array) return address;
  const text = String(address || "").trim();
  if (/^[0-9a-fA-F]+$/.test(text) && text.length % 2 === 0 && text.length >= 56) return hexToBytes(text);
  throw fail("tx_builder: address must be bytes or hex (bech32 decode not needed for sponsor lanes)", 400);
}

// ------------------------------------------------------------- tx plumbing
export const TX_PARAMS = Object.freeze({
  minFeeA: 44n, minFeeB: 155381n, coinsPerUTxOByte: 4310n,
  priceMemory: 0.0577, priceSteps: 0.0000721, refScriptFeePerByte: 15n,
  collateralPercentage: 150n, feeSizePadBytes: 16n,
});
const linearFee = size => TX_PARAMS.minFeeB + TX_PARAMS.minFeeA * (BigInt(size) + TX_PARAMS.feeSizePadBytes);
const minUtxoOf = encoded => (160n + BigInt(encoded.length)) * TX_PARAMS.coinsPerUTxOByte;
export function exUnitsToFee(exUnits) {
  const { mem, steps } = assertExUnits(exUnits);
  return BigInt(Math.ceil(mem * TX_PARAMS.priceMemory + steps * TX_PARAMS.priceSteps));
}
function encodeOutput({ addressBytes, lovelace, datumBytes = null, scriptRefEncoded = null }) {
  const hasDatum = datumBytes !== null && datumBytes !== undefined;
  const count = 2 + (hasDatum ? 1 : 0) + (scriptRefEncoded ? 1 : 0);
  const parts = [cborMapHeader(count), cborUint(0n), cborBytes(addressBytes), cborUint(1n), cborInt(BigInt(lovelace))];
  if (hasDatum) parts.push(cborUint(2n), concatBytes([cborArrayHeader(2), cborInt(1n), cborTagBytes(24, cborBytes(datumBytes))]));
  if (scriptRefEncoded) parts.push(cborUint(3n), scriptRefEncoded);
  return concatBytes(parts);
}
function encodeInputRef({ txHash, index }) {
  const hash = toBytes(txHash);
  if (hash.length !== 32) throw fail("tx_builder: input txHash must be 32 bytes", 400);
  return concatBytes([cborArrayHeader(2), cborBytes(hash), cborUint(BigInt(index))]);
}
function canonicalUtxos(utxos) {
  const sorted = utxos.slice().sort((a, b) => {
    const ah = bytesToHex(toBytes(a.txHash)).toLowerCase(), bh = bytesToHex(toBytes(b.txHash)).toLowerCase();
    return ah < bh ? -1 : ah > bh ? 1 : Number(a.index) - Number(b.index);
  });
  const out = [], seen = new Set();
  for (const u of sorted) {
    const k = `${bytesToHex(toBytes(u.txHash))}#${u.index}`;
    if (!seen.has(k)) { seen.add(k); out.push(u); }
  }
  return out;
}
const inputsSet = utxos => cborSet(canonicalUtxos(utxos).map(encodeInputRef));
function bodyMap(entries) {
  const sorted = entries.slice().sort((a, b) => a[0] - b[0]);
  const parts = [cborMapHeader(sorted.length)];
  for (const [k, v] of sorted) parts.push(cborUint(BigInt(k)), v);
  return concatBytes(parts);
}
function txFromParts(bodyBytes, witnessEntries) {
  const sorted = witnessEntries.slice().sort((a, b) => a[0] - b[0]);
  const parts = [cborMapHeader(sorted.length)];
  for (const [k, v] of sorted) parts.push(cborUint(BigInt(k)), v);
  const witness = concatBytes(parts);
  const txBytes = concatBytes([cborArrayHeader(4), bodyBytes, witness, new Uint8Array([0xf5, 0xf6])]);
  return { txBytes, witnessSetBytes: witness };
}
async function signTx(bodyBytes, witnessEntries, signFn, pubkeyBytes) {
  const txid = blake2b256(bodyBytes);
  const sig = new Uint8Array(await signFn(txid));
  if (sig.length !== 64) throw fail("tx_builder: signature must be 64 bytes", 500);
  const pub = toBytes(pubkeyBytes);
  if (pub.length !== 32) throw fail("tx_builder: pubkey must be 32 bytes", 500);
  const vkeySet = cborSet([encodeCbor([pub, sig])]);
  const { txBytes } = txFromParts(bodyBytes, [[0, vkeySet], ...witnessEntries]);
  return {
    txBytes, txHex: bytesToHex(txBytes), txHash: bytesToHex(txid), txidBytes: txid,
    txBodyHex: bytesToHex(bodyBytes), signatureHex: bytesToHex(sig),
  };
}
function flatBytesOf(flatHex) {
  const flat = toBytes(flatHex, "flatHex");
  assertScriptSize(flat);
  return flat;
}
export function plutusV3ScriptHash(flatHex) {
  const single = cborBytes(flatBytesOf(flatHex));
  return bytesToHex(blake2b224(concatBytes([Uint8Array.of(0x03), single])));
}
export function doubleCborScriptBytes(flatHex) { return cborBytes(cborBytes(flatBytesOf(flatHex))); }
export function enterpriseScriptAddress(flatHexOrHash, network) {
  const net = typeof network === "object" && network !== null && "networkId" in network ? network : sponsorNetwork(network);
  let hashBytes;
  if (typeof flatHexOrHash === "string" && /^[0-9a-fA-F]{56}$/.test(flatHexOrHash.trim())) hashBytes = hexToBytes(flatHexOrHash);
  else if (flatHexOrHash instanceof Uint8Array && flatHexOrHash.length === 28) hashBytes = flatHexOrHash;
  else hashBytes = hexToBytes(plutusV3ScriptHash(flatHexOrHash));
  const addressBytes = concatBytes([Uint8Array.of(0x70 | net.networkId), hashBytes]);
  return { addressBytes, scriptHash: bytesToHex(hashBytes), address: bytesToAddress(addressBytes, net.networkId), networkId: net.networkId };
}
function lovelaceOf(u) { return typeof u.lovelace === "bigint" ? u.lovelace : BigInt(u.lovelace); }
function sponsorAddrOf(opts) {
  if (opts.sponsorAddressBytes) return toBytes(opts.sponsorAddressBytes);
  if (opts.addressBytes) return toBytes(opts.addressBytes);
  if (opts.pubkeyBytes) return concatBytes([Uint8Array.of(0x60), blake2b224(toBytes(opts.pubkeyBytes))]);
  throw fail("tx_builder: sponsor address bytes (or pubkeyBytes) are required", 400);
}
export function computeScriptDataHash({ redeemerIndex = 0, exUnits, redeemerBytes, datumBytesList = [] }) {
  const { mem, steps } = assertExUnits(exUnits);
  const redeemers = concatBytes([
    cborMapHeader(1),
    concatBytes([cborArrayHeader(2), cborInt(0n), cborUint(BigInt(redeemerIndex))]),
    concatBytes([cborArrayHeader(2), toBytes(redeemerBytes), concatBytes([cborArrayHeader(2), cborUint(BigInt(mem)), cborUint(BigInt(steps))])]),
  ]);
  const datums = datumBytesList.length ? cborSet(datumBytesList.map(d => toBytes(d))) : new Uint8Array(0);
  const languages = concatBytes([
    cborMapHeader(1), cborInt(2n),
    concatBytes([cborArrayHeader(PLUTUS_V3_COST_MODEL.length), ...PLUTUS_V3_COST_MODEL.map(n => cborInt(BigInt(n)))]),
  ]);
  return bytesToHex(blake2b256(concatBytes([redeemers, datums, languages])));
}
export function estimateDeployFee(flatHex) {
  const flat = flatBytesOf(flatHex);
  return Number(linearFee(1024 + flat.length * 2) + TX_PARAMS.refScriptFeePerByte * BigInt(flat.length * 2 + 64) + 500000n);
}
export function estimateLockFee() { return Number(linearFee(1024) + 500000n); }
export function estimateSpendFee(exUnits, scriptBytes = 512) {
  return Number(linearFee(1536 + Number(scriptBytes || 0)) + exUnitsToFee(exUnits) + 500000n);
}

// ------------------------------------------------------------ deploy-ref
export async function buildDeployRefTx({ laneUtxo, flatHex, network = "preprod", sponsorAddressBytes, pubkeyBytes, signFn }) {
  sponsorNetwork(network);
  if (!laneUtxo) throw fail("tx_builder: laneUtxo is required", 400);
  if (typeof signFn !== "function") throw fail("tx_builder: signFn is required", 500);
  const flat = flatBytesOf(flatHex);
  const sponsorAddr = sponsorAddressBytes ? toBytes(sponsorAddressBytes) : sponsorAddrOf({ pubkeyBytes });
  const single = cborBytes(flat);
  const double = cborBytes(single);
  const scriptCbor = encodeCbor([3n, new RawCbor(double)]);
  const scriptRefEncoded = cborTagBytes(24, cborBytes(scriptCbor));
  const refFee = TX_PARAMS.refScriptFeePerByte * BigInt(scriptRefEncoded.length + double.length);
  let refLovelace = minUtxoOf(encodeOutput({ addressBytes: sponsorAddr, lovelace: 0n, scriptRefEncoded }));
  for (let i = 0; i < 4; i++) {
    const next = minUtxoOf(encodeOutput({ addressBytes: sponsorAddr, lovelace: refLovelace, scriptRefEncoded }));
    if (next === refLovelace) break;
    refLovelace = next;
  }
  const laneLov = lovelaceOf(laneUtxo);
  let fee = linearFee(1024) + refFee;
  for (let iter = 0; iter < 12; iter++) {
    let change = laneLov - refLovelace - fee;
    if (change < 0n) throw fail("tx_builder: sponsor lane insufficient for reference-script deployment", 400);
    const refOutput = encodeOutput({ addressBytes: sponsorAddr, lovelace: refLovelace, scriptRefEncoded });
    const outputs = [refOutput];
    let changeOutRef = null;
    if (change > 0n) {
      const changeOutput = encodeOutput({ addressBytes: sponsorAddr, lovelace: change });
      if (change < minUtxoOf(changeOutput)) { fee += change; change = 0n; }
      else outputs.push(changeOutput);
    }
    const body = bodyMap([[0, inputsSet([laneUtxo])], [1, concatBytes([cborArrayHeader(outputs.length), ...outputs])], [2, cborInt(fee)]]);
    const next = linearFee(body.length + 256) + refFee;
    if (next === fee) {
      const signed = await signTx(body, [], signFn, pubkeyBytes);
      if (change > 0n) changeOutRef = `${signed.txHash}#1`;
      const scriptAddr = enterpriseScriptAddress(flat, network);
      return {
        ...signed, feeLovelace: Number(fee), refFeeLovelace: Number(refFee),
        txHash: signed.txHash, refOutRef: `${signed.txHash}#0`, refIndex: 0,
        scriptHash: scriptAddr.scriptHash, scriptAddress: scriptAddr.address,
        scriptAddressBytes: scriptAddr.addressBytes, scriptSize: flat.length,
        refLovelace: Number(refLovelace), changeLovelace: Number(change), changeOutRef,
      };
    }
    fee = next;
  }
  throw fail("tx_builder: reference-script fee did not converge", 500);
}

// ------------------------------------------------------------------- lock
export async function buildLockTx({
  laneUtxo, flatHex = null, scriptAddressBytes = null, network = "preprod",
  datumHex = "d87980", lockLovelace = LOCK_LOVELACE,
  sponsorAddressBytes, pubkeyBytes, signFn,
}) {
  const net = sponsorNetwork(network);
  if (!laneUtxo) throw fail("tx_builder: laneUtxo is required", 400);
  if (typeof signFn !== "function") throw fail("tx_builder: signFn is required", 500);
  const sponsorAddr = sponsorAddressBytes ? toBytes(sponsorAddressBytes) : sponsorAddrOf({ pubkeyBytes });
  let scriptAddrBytes, scriptHash = null, scriptAddress = null;
  if (flatHex) {
    const sa = enterpriseScriptAddress(flatHex, net);
    scriptAddrBytes = sa.addressBytes; scriptHash = sa.scriptHash; scriptAddress = sa.address;
  } else if (scriptAddressBytes) {
    scriptAddrBytes = toBytes(scriptAddressBytes);
  } else throw fail("tx_builder: lock needs flatHex or scriptAddressBytes", 400);
  const datumBytes = datumHex === null || datumHex === undefined ? null : assertValidCbor(hexToBytes(datumHex), "datum");
  const lock = typeof lockLovelace === "bigint" ? lockLovelace : BigInt(lockLovelace);
  if (lock <= 0n) throw fail("tx_builder: lockLovelace must be positive", 400);
  const laneLov = lovelaceOf(laneUtxo);
  let fee = linearFee(1024);
  for (let iter = 0; iter < 12; iter++) {
    const lockOutput = encodeOutput({ addressBytes: scriptAddrBytes, lovelace: lock, datumBytes });
    if (lock < minUtxoOf(lockOutput)) throw fail(`tx_builder: lock ${lock} lovelace is below minUTxO ${minUtxoOf(lockOutput)}`, 400);
    let change = laneLov - lock - fee;
    if (change < 0n) throw fail("tx_builder: sponsor lane insufficient for lock transaction", 400);
    const outputs = [lockOutput];
    if (change > 0n) {
      const changeOutput = encodeOutput({ addressBytes: sponsorAddr, lovelace: change });
      if (change < minUtxoOf(changeOutput)) { fee += change; change = 0n; }
      else outputs.push(changeOutput);
    }
    const body = bodyMap([[0, inputsSet([laneUtxo])], [1, concatBytes([cborArrayHeader(outputs.length), ...outputs])], [2, cborInt(fee)]]);
    const next = linearFee(body.length + 256);
    if (next === fee) {
      const signed = await signTx(body, [], signFn, pubkeyBytes);
      return {
        ...signed, feeLovelace: Number(fee), lockedLovelace: Number(lock),
        lockOutRef: `${signed.txHash}#0`, scriptHash, scriptAddress,
        changeLovelace: Number(change), changeOutRef: change > 0n ? `${signed.txHash}#1` : null,
      };
    }
    fee = next;
  }
  throw fail("tx_builder: lock fee did not converge", 500);
}

// ------------------------------------------------------------------ spend
export async function buildSpendTx({
  scriptUtxo, collateralUtxo, feeUtxo, network = "preprod",
  flatHex = null, refInput = null, redeemerHex = "d87980",
  exUnits = { mem: 200000, steps: 10000000 }, datumHex = null,
  sponsorAddressBytes, pubkeyBytes, signFn = null, sign = true,
}) {
  sponsorNetwork(network);
  if (!scriptUtxo?.txHash || scriptUtxo.index === undefined) throw fail("tx_builder: scriptUtxo {txHash,index,lovelace} is required", 400);
  if (!collateralUtxo) throw fail("tx_builder: collateralUtxo (sponsor lane) is required", 400);
  if (!feeUtxo) throw fail("tx_builder: feeUtxo (sponsor lane) is required", 400);
  const units = assertExUnits(exUnits);
  const flat = flatHex ? flatBytesOf(flatHex) : null;
  if (!flat && !refInput) throw fail("tx_builder: spend needs flatHex (inline V3 witness) or refInput (CIP-33 reference input)", 400);
  const sponsorAddr = sponsorAddressBytes ? toBytes(sponsorAddressBytes) : sponsorAddrOf({ pubkeyBytes });
  const effectiveDatumHex = datumHex ?? scriptUtxo.datumHex ?? null;
  let isInlineDatum;
  if (scriptUtxo.inlineDatum !== undefined && scriptUtxo.inlineDatum !== null) isInlineDatum = Boolean(scriptUtxo.inlineDatum);
  else if (scriptUtxo.datumHash) isInlineDatum = false;
  else isInlineDatum = Boolean(effectiveDatumHex);
  const datumBytes = effectiveDatumHex ? assertValidCbor(hexToBytes(effectiveDatumHex), "datum") : null;
  if (!isInlineDatum && !datumBytes) throw fail("tx_builder: spending a non-inline UTxO requires its datum", 400);
  const witnessDatumList = !isInlineDatum && datumBytes ? [datumBytes] : [];
  const redeemerBytes = assertValidCbor(hexToBytes(redeemerHex), "redeemer");
  const allInputs = canonicalUtxos([scriptUtxo, feeUtxo]);
  const scriptIndex = allInputs.findIndex(u => bytesToHex(toBytes(u.txHash)).toLowerCase() === bytesToHex(toBytes(scriptUtxo.txHash)).toLowerCase() && Number(u.index) === Number(scriptUtxo.index));
  if (scriptIndex < 0) throw fail("tx_builder: script input missing from canonical input list", 500);
  const scriptDataHash = computeScriptDataHash({ redeemerIndex: scriptIndex, exUnits: units, redeemerBytes, datumBytesList: witnessDatumList });
  const exFee = exUnitsToFee(units);
  const refFee = refInput ? TX_PARAMS.refScriptFeePerByte * 64n : 0n;
  const scriptLov = lovelaceOf(scriptUtxo);
  const feeLov = lovelaceOf(feeUtxo);
  const collLov = lovelaceOf(collateralUtxo);
  let fee = linearFee(1536) + exFee + refFee;
  for (let iter = 0; iter < 12; iter++) {
    const totalCollateral = (fee * TX_PARAMS.collateralPercentage + 99n) / 100n;
    if (collLov < totalCollateral) throw fail("tx_builder: collateral lane too small for total collateral (150% of fee)", 400);
    let effTotalCollateral = totalCollateral;
    let collateralReturnLov = collLov - totalCollateral;
    let change = feeLov - fee;
    if (change < 0n) throw fail("tx_builder: sponsor fee lane insufficient for spend fee", 400);
    // Self-recycling: the unlocked script UTxO lovelace returns to the
    // BEAN sponsor pool address; only the real fee is consumed.
    const destOutput = encodeOutput({ addressBytes: sponsorAddr, lovelace: scriptLov });
    if (scriptLov < minUtxoOf(destOutput)) throw fail("tx_builder: recycled sponsor-pool output below minUTxO", 400);
    const outputs = [destOutput];
    if (change > 0n) {
      const changeOutput = encodeOutput({ addressBytes: sponsorAddr, lovelace: change });
      if (change < minUtxoOf(changeOutput)) { fee += change; change = 0n; }
      else outputs.push(changeOutput);
    }
    const entries = [
      [0, inputsSet(allInputs)],
      [1, concatBytes([cborArrayHeader(outputs.length), ...outputs])],
      [2, cborInt(fee)],
      [11, cborBytes(hexToBytes(scriptDataHash))],
      [13, cborSet([encodeInputRef(collateralUtxo)])],
    ];
    if (collateralReturnLov > 0n) {
      const collRet = encodeOutput({ addressBytes: sponsorAddr, lovelace: collateralReturnLov });
      if (collateralReturnLov >= minUtxoOf(collRet)) entries.push([16, collRet]);
      else { effTotalCollateral = collLov; collateralReturnLov = 0n; }
    } else { effTotalCollateral = collLov; collateralReturnLov = 0n; }
    entries.push([17, cborInt(effTotalCollateral)]);
    if (refInput) entries.push([18, cborSet([encodeInputRef(refInput)])]);
    const body = bodyMap(entries);
    const witnessEntries = [];
    if (witnessDatumList.length) witnessEntries.push([4, cborSet(witnessDatumList.map(d => toBytes(d)))]);
    const redeemers = concatBytes([
      cborMapHeader(1),
      concatBytes([cborArrayHeader(2), cborInt(0n), cborUint(BigInt(scriptIndex))]),
      concatBytes([cborArrayHeader(2), redeemerBytes, concatBytes([cborArrayHeader(2), cborUint(BigInt(units.mem)), cborUint(BigInt(units.steps))])]),
    ]);
    witnessEntries.push([5, redeemers]);
    if (flat && !refInput) witnessEntries.push([7, cborSet([cborBytes(cborBytes(flat))])]);
    const size = body.length + 512 + (flat ? flat.length : 0);
    const next = linearFee(size) + exFee + refFee;
    if (next === fee) {
      const base = {
        feeLovelace: Number(fee), exFeeLovelace: Number(exFee), scriptIndex, scriptDataHash,
        totalCollateral: Number(effTotalCollateral), collateralReturnLovelace: Number(collateralReturnLov),
        recycledLovelace: Number(scriptLov), inlineDatum: isInlineDatum,
        changeLovelace: Number(change), changeOutRef: null, txBodyHex: bytesToHex(body),
      };
      if (!sign) {
        const { txBytes } = txFromParts(body, witnessEntries);
        return { ...base, txBytes, txHex: bytesToHex(txBytes), txHash: bytesToHex(blake2b256(body)), unsigned: true };
      }
      if (typeof signFn !== "function") throw fail("tx_builder: signFn is required to sign the spend tx", 500);
      const signed = await signTx(body, witnessEntries, signFn, pubkeyBytes);
      if (change > 0n) base.changeOutRef = `${signed.txHash}#1`;
      return { ...base, ...signed, feeLovelace: base.feeLovelace };
    }
    fee = next;
  }
  throw fail("tx_builder: spend fee did not converge", 500);
}

