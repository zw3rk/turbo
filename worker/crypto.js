// SPDX-License-Identifier: Apache-2.0
/* Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
//
// Worker crypto + cookie + request-guard helpers. Pure WebCrypto, zero
// npm dependencies (identical in Node >= 19 and Cloudflare Workers).
// GitHub OAuth tokens exist only inside the AES-256-GCM sealed
// __Host-turbo_session cookie; browser JS never receives them.

export const SESSION_COOKIE = "__Host-turbo_session";
export const OAUTH_COOKIE = "__Host-turbo_oauth";
const te = new TextEncoder();

export function bytesToBase64Url(bytes) {
  let s = "";
  if (typeof Buffer !== "undefined") s = Buffer.from(bytes).toString("base64");
  else {
    for (let i = 0; i < bytes.length; i += 0x8000) s += String.fromCharCode(...bytes.subarray(i, i + 0x8000));
    s = btoa(s);
  }
  return s.replaceAll("+", "-").replaceAll("/", "_").replace(/=+$/, "");
}
export function base64UrlToBytes(text) {
  let b64 = String(text).replaceAll("-", "+").replaceAll("_", "/");
  while (b64.length % 4) b64 += "=";
  if (typeof Buffer !== "undefined") return new Uint8Array(Buffer.from(b64, "base64"));
  const bin = atob(b64);
  const out = new Uint8Array(bin.length);
  for (let i = 0; i < bin.length; i++) out[i] = bin.charCodeAt(i);
  return out;
}
export function hexToBytes(hex) {
  const h = String(hex).replace(/^0x/, "");
  if (h.length % 2 || !/^[0-9a-fA-F]*$/.test(h)) throw new Error("crypto: invalid hex");
  const out = new Uint8Array(h.length / 2);
  for (let i = 0; i < out.length; i++) out[i] = parseInt(h.slice(i * 2, i * 2 + 2), 16);
  return out;
}
export function bytesToHex(bytes) {
  return Array.from(bytes, b => b.toString(16).padStart(2, "0")).join("");
}
export function randomBytes(n) {
  const out = new Uint8Array(n);
  globalThis.crypto.getRandomValues(out);
  return out;
}
export function randomHex(nBytes = 32) { return bytesToHex(randomBytes(nBytes)); }

export function timingSafeEqual(a, b) {
  const ab = typeof a === "string" ? te.encode(a) : a instanceof Uint8Array ? a : te.encode(String(a));
  const bb = typeof b === "string" ? te.encode(b) : b instanceof Uint8Array ? b : te.encode(String(b));
  let diff = ab.length ^ bb.length;
  const len = Math.max(ab.length, bb.length);
  for (let i = 0; i < len; i++) diff |= (ab[i % Math.max(ab.length, 1)] || 0) ^ (bb[i % Math.max(bb.length, 1)] || 0);
  return diff === 0 && ab.length === bb.length;
}

// ------------------------------------------------------------ AES-256-GCM
const keyCache = new Map();
async function resolveKey(material) {
  if (!material) throw new Error("crypto: SESSION_AEAD_KEY is not configured");
  if (material instanceof Object && material.type === "secret" && material.algorithm) return material;
  const cacheKey = String(material);
  if (keyCache.has(cacheKey)) return keyCache.get(cacheKey);
  let raw = null;
  const m = cacheKey.trim();
  if (/^[0-9a-fA-F]{64}$/.test(m)) raw = hexToBytes(m);
  else {
    try { const d = base64UrlToBytes(m); if (d.length === 32) raw = d; } catch { /* derive below */ }
  }
  if (!raw) {
    // Any other secret material is normalized through SHA-256 so a
    // passphrase-style SESSION_AEAD_KEY still yields a 32-byte key.
    raw = new Uint8Array(await globalThis.crypto.subtle.digest("SHA-256", te.encode(m)));
  }
  const key = await globalThis.crypto.subtle.importKey("raw", raw, { name: "AES-GCM" }, false, ["encrypt", "decrypt"]);
  keyCache.set(cacheKey, key);
  return key;
}
export async function sealJson(material, value) {
  const key = await resolveKey(material);
  const iv = randomBytes(12);
  const pt = te.encode(JSON.stringify(value));
  const ct = new Uint8Array(await globalThis.crypto.subtle.encrypt({ name: "AES-GCM", iv }, key, pt));
  const all = new Uint8Array(iv.length + ct.length);
  all.set(iv); all.set(ct, iv.length);
  return bytesToBase64Url(all);
}
export async function unsealJson(material, sealed) {
  const key = await resolveKey(material);
  const all = base64UrlToBytes(sealed);
  if (all.length <= 12) throw new Error("crypto: sealed value too short");
  const pt = await globalThis.crypto.subtle.decrypt({ name: "AES-GCM", iv: all.subarray(0, 12) }, key, all.subarray(12));
  return JSON.parse(new TextDecoder().decode(pt));
}
export function sealAvailable(env) { return Boolean(env?.SESSION_AEAD_KEY); }

// ------------------------------------------------------------------- PKCE
export async function createPkce() {
  const verifier = bytesToBase64Url(randomBytes(32));
  const digest = new Uint8Array(await globalThis.crypto.subtle.digest("SHA-256", te.encode(verifier)));
  return { verifier, challenge: bytesToBase64Url(digest), method: "S256" };
}
export async function pkceChallenge(verifier) {
  const digest = new Uint8Array(await globalThis.crypto.subtle.digest("SHA-256", te.encode(String(verifier))));
  return bytesToBase64Url(digest);
}

// ---------------------------------------------------------------- cookies
export function parseCookies(headerOrRequest) {
  const header = typeof headerOrRequest === "string"
    ? headerOrRequest
    : headerOrRequest?.headers?.get?.("cookie") || "";
  const out = new Map();
  for (const part of String(header).split(";")) {
    const i = part.indexOf("=");
    if (i < 0) continue;
    const name = part.slice(0, i).trim();
    if (name) out.set(name, part.slice(i + 1).trim());
  }
  return out;
}
export function serializeCookie(name, value, {
  maxAge = 3600, path = "/", httpOnly = true, secure = true, sameSite = "Lax",
} = {}) {
  const parts = [`${name}=${value}`, `Path=${path}`];
  if (maxAge !== null && maxAge !== undefined) parts.push(`Max-Age=${Math.floor(maxAge)}`);
  if (httpOnly) parts.push("HttpOnly");
  if (secure) parts.push("Secure");
  if (sameSite) parts.push(`SameSite=${sameSite}`);
  return parts.join("; ");
}
export function clearCookie(name) {
  return serializeCookie(name, "", { maxAge: 0 });
}
export async function getSession(request, env) {
  const raw = parseCookies(request).get(SESSION_COOKIE);
  if (!raw || !env?.SESSION_AEAD_KEY) return null;
  try { return await unsealJson(env.SESSION_AEAD_KEY, raw); }
  catch { return null; }
}
export async function setSessionCookie(session, env, maxAgeSeconds = 8 * 3600) {
  const sealed = await sealJson(env.SESSION_AEAD_KEY, session);
  return serializeCookie(SESSION_COOKIE, sealed, { maxAge: maxAgeSeconds });
}

// ------------------------------------------------------------- JSON + guard
export function jsonResponse(body, status = 200, extraHeaders = {}) {
  return new Response(JSON.stringify(body), {
    status,
    headers: { "content-type": "application/json; charset=utf-8", ...extraHeaders },
  });
}
export function isAllowedOrigin(origin, env = {}) {
  if (!origin) return false;
  const extra = String(env.TURBO_ALLOWED_ORIGINS || "").split(",").map(s => s.trim()).filter(Boolean);
  if (extra.includes(origin)) return true;
  if (origin === "https://turbo.cabol.dev") return true;
  // Local development only.
  return /^http:\/\/(localhost|127\.0\.0\.1)(:\d{1,5})?$/.test(origin);
}
export function checkMutatingRequest(request, env = {}) {
  const origin = request.headers.get("origin") || "";
  if (!isAllowedOrigin(origin, env)) {
    return jsonResponse({ error: "forbidden_origin", detail: "Origin is not allowlisted for this endpoint." }, 403);
  }
  if (request.headers.get("x-turbo-csrf") !== "1") {
    return jsonResponse({ error: "missing_csrf", detail: "X-Turbo-CSRF: 1 header is required." }, 403);
  }
  return null;
}
export async function readJsonBody(request) {
  try { return await request.json(); }
  catch { return null; }
}

// -------------------------------------------------------------- account age
export function accountAgeDays(createdAtIso, nowMs = Date.now()) {
  const t = Date.parse(createdAtIso || "");
  if (!Number.isFinite(t)) return 0;
  return Math.max(0, Math.floor((nowMs - t) / 86400000));
}
export const SPONSOR_MIN_ACCOUNT_AGE_DAYS = 14;
export function isSponsorEligibleUser(user, env = {}, nowMs = Date.now()) {
  const age = accountAgeDays(user?.created_at, nowMs);
  const allow = String(env.SPONSOR_ALLOWLIST_IDS || "").split(",").map(s => s.trim()).filter(Boolean);
  const listed = user?.id !== undefined && allow.includes(String(user.id));
  return { eligible: listed || age >= SPONSOR_MIN_ACCOUNT_AGE_DAYS, accountAgeDays: age, allowlisted: listed };
}
