// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
//
// Shared hardening helpers for the Turbo web shell: same-origin-relative
// URL enforcement for worker overrides, HTML escaping for any future
// markup sink, and a strict turbo://open intent parser. Everything here
// fails closed: unsafe input is rejected, never sanitised into a
// different trusted value.

const CONTROL_RE = /[\u0000-\u001f\u007f-\u009f]/;

// A worker/engine override is trusted only when it is a plain relative
// reference inside this origin's tree: no scheme (http:, javascript:,
// data:, blob:, ...), no scheme-relative //host, no leading / or \,
// no backslash or whitespace/control tricks, no %-encoded traversal,
// and no ".." path segment. Bare names ("engine.js"), "./engine.js"
// and nested "workers/engine.js" are accepted.
export function isSafeSameOriginRelativeUrl(value) {
  if (typeof value !== "string" || !value || value.length > 512) return false;
  if (value !== value.trim()) return false;
  if (CONTROL_RE.test(value)) return false;
  if (/\s/.test(value) || value.includes("\\")) return false;
  if (value.startsWith("/") || value.startsWith("//")) return false;
  if (/^[a-zA-Z][a-zA-Z0-9+.-]*:/.test(value)) return false;
  if (value.includes("#")) return false;
  const pathPart = value.split("?")[0];
  for (const rawSegment of pathPart.split("/")) {
    let segment = rawSegment;
    if (/%/.test(segment)) {
      try { segment = decodeURIComponent(segment); } catch { return false; }
      if (CONTROL_RE.test(segment) || segment.includes("/") || segment.includes("\\")) return false;
    }
    if (segment === "..") return false;
  }
  return true;
}

export function assertSafeSameOriginRelativeUrl(value, what = "URL") {
  if (!isSafeSameOriginRelativeUrl(value)) {
    throw new Error(`${what} must be a same-origin relative URL: ${JSON.stringify(String(value).slice(0, 80))}`);
  }
  return value;
}

// Escaping for text interpolated into markup. The shell renders through
// textContent/canvas today; this exists so any future sink has a safe
// primitive and tests pin its behaviour.
export function escapeHtml(value) {
  return String(value ?? "")
    .replaceAll("&", "&amp;")
    .replaceAll("<", "&lt;")
    .replaceAll(">", "&gt;")
    .replaceAll('"', "&quot;")
    .replaceAll("'", "&#39;");
}

export const TURBO_OPEN_LANGS = Object.freeze(["cabol", "pascard", "adabasic", "cardalog", "karda", "uplc", "cardaql", "spada", "forthano", "lamada", "linada", "adatalk", "objuplc"]);
const TURBO_OPEN_EXTS = {
  cabol: ".cabol", pascard: ".pascard", adabasic: ".abas", cardalog: ".clog", karda: ".karda",
  uplc: ".upc", cardaql: ".upql", spada: ".ada", forthano: ".4th",
  lamada: ".lama", linada: ".lina", adatalk: ".atalk", objuplc: ".m",
};
const TURBO_OPEN_PARAMS = new Set(["lang", "file", "bundle", "line", "col", "mode", "bp"]);
const MAX_TURBO_URL_CHARS = 2048;

function openParamInt(params, name, fallback, min, max) {
  const raw = params.get(name);
  if (raw == null) return fallback;
  if (!/^\d+$/.test(raw)) throw new Error(`turbo://open: ${name} must be a non-negative integer`);
  const n = Number(raw);
  if (!Number.isSafeInteger(n) || n < min || n > max) {
    throw new Error(`turbo://open: ${name} out of range`);
  }
  return n;
}

// Strict parser for the native handoff intent produced by
// cabol_bundle.js (`turbo://open?lang=...&file=...&line=...`).
// Allowlisted params only, bounded integers, and a bare contract
// filename whose extension matches the language. Throws on anything
// else; never returns a partially trusted record.
export function parseTurboOpenUrl(value) {
  if (typeof value !== "string" || !value || value.length > MAX_TURBO_URL_CHARS) {
    throw new Error("turbo://open: URL missing or too long");
  }
  if (value !== value.trim() || CONTROL_RE.test(value) || value.includes("\\") || /\s/.test(value)) {
    throw new Error("turbo://open: URL contains whitespace or control characters");
  }
  let url;
  try { url = new URL(value); } catch { throw new Error("turbo://open: URL does not parse"); }
  if (url.protocol !== "turbo:" || url.host !== "open" || url.pathname !== "" ||
      url.username || url.password || url.hash) {
    throw new Error("turbo://open: expected turbo://open?... with no credentials or fragment");
  }
  for (const key of url.searchParams.keys()) {
    if (!TURBO_OPEN_PARAMS.has(key)) throw new Error(`turbo://open: unsupported parameter ${JSON.stringify(key)}`);
  }
  const lang = url.searchParams.get("lang") || "cabol";
  if (!TURBO_OPEN_LANGS.includes(lang)) throw new Error(`turbo://open: unsupported lang ${JSON.stringify(lang)}`);
  const file = url.searchParams.get("file") || `contract${TURBO_OPEN_EXTS[lang]}`;
  if (file.length > 255 || file.includes("/") || file.includes("\\") || CONTROL_RE.test(file) ||
      file === "." || file === ".." || file.startsWith(".")) {
    throw new Error("turbo://open: file must be a bare contract filename");
  }
  if (!file.toLowerCase().endsWith(TURBO_OPEN_EXTS[lang])) {
    throw new Error(`turbo://open: file extension does not match lang ${lang}`);
  }
  const bundle = url.searchParams.get("bundle");
  if (bundle != null && !/^[0-9a-f]{4,14}$/.test(bundle)) {
    throw new Error("turbo://open: bundle id must be 4-14 lowercase hex characters");
  }
  const mode = url.searchParams.get("mode") || "checked";
  if (mode !== "checked" && mode !== "unchecked") throw new Error("turbo://open: mode must be checked or unchecked");
  const line = openParamInt(url.searchParams, "line", 1, 1, 100000);
  const col = openParamInt(url.searchParams, "col", 1, 1, 10000);
  const breakpoints = [];
  const bp = url.searchParams.get("bp");
  if (bp) {
    const parts = bp.split(",");
    if (parts.length > 16) throw new Error("turbo://open: too many breakpoints");
    for (const part of parts) {
      if (!/^\d+$/.test(part)) throw new Error("turbo://open: breakpoint must be an integer");
      const n = Number(part);
      if (n < 1 || n > 100000) throw new Error("turbo://open: breakpoint out of range");
      breakpoints.push(n);
    }
  }
  return { lang, file, bundle: bundle || null, line, col, mode, breakpoints };
}
