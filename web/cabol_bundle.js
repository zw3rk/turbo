// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
//
// Artifact bundle export (TURBO_UI_ADAPTATIONS §6), ported unchanged from
// the cabol.dev prototype (turbo.html): zero-dependency STORE zip with
// CRC-32, line-level Source Map V3, manifest.json and the turbo-bundle/1
// handoff record. Pure except downloadBlob/hashBytes DOM/crypto seams.

// Bounded, zip-slip-safe bundle import (parseBundleZip below). Import
// is fail-closed: every entry name, size, CRC and manifest field is
// validated before any caller writes to the workspace.

import { parseTurboOpenUrl } from "./security.js";

const enc = new TextEncoder();
export const WEB_VERSION = "0.5.0";
export const COMPILER_VERSION = "0.4.0";
export const UNCHECKED = [
  "ledger-context", "fault-guards", "purpose", "payload-shape",
  "purpose-tag", "scriptinfo-payload", "txinfo-arity", "txoutref-walk",
  "field-kinds",
];
const PURPOSE = { vesting: "spend", escrow: "spend", minting: "mint", auction: "spend", sell_nft: "spend" };
const TNAME = { vesting: "Vesting", escrow: "Escrow", minting: "Minting policy", auction: "Auction", sell_nft: "Sell NFT" };
const LANG_META = {
  cabol: { name: "CABOL", edition: "TurboCABOL", ext: ".cabol", cli: "cabol" },
  pascard: { name: "PasCard", edition: "TurboPasCard", ext: ".pascard", cli: "pascard" },
  adabasic: { name: "AdaBasic", edition: "TurboAdaBasic", ext: ".abas", cli: "adabasic" },
  cardalog: { name: "CardaLog", edition: "TurboCardaLog", ext: ".clog", cli: "cardalog" },
  karda: { name: "Karda", edition: "TurboKarda", ext: ".karda", cli: "karda" },
  uplc: { name: "uplC", edition: "TurboUplC", ext: ".upc", cli: "uplcc" },
  cardaql: { name: "CardaQL", edition: "TurboCardaQL", ext: ".upql", cli: "cardaql" },
  spada: { name: "SPADA", edition: "TurboSPADA", ext: ".ada", cli: "spada" },
  forthano: { name: "Forthano", edition: "TurboForthano", ext: ".4th", cli: "forthano" },
  lamada: { name: "LamAda", edition: "TurboLamAda", ext: ".lama", cli: "lamada" },
  linada: { name: "LinAda", edition: "TurboLinAda", ext: ".lina", cli: "linada" },
  adatalk: { name: "AdaTalk", edition: "TurboAdaTalk", ext: ".atalk", cli: "adatalk" },
  objuplc: { name: "Obj-uplC", edition: "TurboObjUplC", ext: ".m", cli: "objuplc" },
  c: { name: "C", edition: "Turbo C", ext: ".c", cli: "cc" },
};

// Decode a cabol.dev share bundle from a location hash (#b=<packed>),
// mirroring readBundleFromHash in cabol.dev's index.html: the packed
// value is base64url(JSON) of a turbo-bundle/1 record. Returns the
// parsed record, or null for anything malformed / wrong-format /
// oversized. Callers still validate lang/file/source before writing
// anything to the workspace (see terminal.js handleHashRoute).
export function readBundleFromHash(hash) {
  const m = /[#&]b=([A-Za-z0-9_-]{1,32768})/.exec(hash || "");
  if (!m) return null;
  try {
    const bin = atob(m[1].replace(/-/g, "+").replace(/_/g, "/"));
    const bytes = Uint8Array.from(bin, c => c.charCodeAt(0));
    const parsed = JSON.parse(new TextDecoder().decode(bytes));
    if (!parsed || typeof parsed !== "object" || Array.isArray(parsed)) return null;
    if (parsed.format !== "turbo-bundle/1") return null;
    return parsed;
  } catch { return null; }
}

export function slugOf(file) {
  const rawName = typeof file === "string" ? file : (file.name || "contract");
  const name = rawName.split(/[\\/]/).pop();
  return name.replace(/\.[^.]+$/, "").toLowerCase()
    .replace(/[^a-z0-9._-]+/g, "-").replace(/^-+|-+$/g, "") || "contract";
}

export function hash53(str, seed) {
  let h1 = 0xdeadbeef ^ (seed || 0), h2 = 0x41c6ce57 ^ (seed || 0);
  for (let i = 0; i < str.length; i++) {
    const ch = str.charCodeAt(i);
    h1 = Math.imul(h1 ^ ch, 2654435761); h2 = Math.imul(h2 ^ ch, 1597334677);
  }
  h1 = Math.imul(h1 ^ (h1 >>> 16), 2246822507) ^ Math.imul(h2 ^ (h2 >>> 13), 3266489909);
  h2 = Math.imul(h2 ^ (h2 >>> 16), 2246822507) ^ Math.imul(h1 ^ (h1 >>> 13), 3266489909);
  return (4294967296 * (2097151 & h2) + (h1 >>> 0)).toString(16).padStart(14, "0");
}

export function feeScore(bytes, cpu, mem) {
  return bytes * 44 + mem * 0.0577 + cpu * 0.0000721;
}

const CRC = (() => {
  const t = new Uint32Array(256);
  for (let n = 0; n < 256; n++) {
    let c = n;
    for (let k = 0; k < 8; k++)c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1;
    t[n] = c >>> 0;
  }
  return t;
})();
export function crc32(b) {
  let c = 0xffffffff;
  for (let i = 0; i < b.length; i++)c = CRC[(c ^ b[i]) & 0xff] ^ (c >>> 8);
  return (c ^ 0xffffffff) >>> 0;
}

export function zipStore(entries, when) {
  const d = when || new Date();
  const dosTime = (d.getHours() << 11) | (d.getMinutes() << 5) | (d.getSeconds() >> 1);
  const dosDate = ((Math.max(1980, d.getFullYear()) - 1980) << 9) | ((d.getMonth() + 1) << 5) | d.getDate();
  const locals = [], centrals = [];
  let offset = 0;
  for (const e of entries) {
    // Export fails closed too: a bundle we write never carries a
    // traversal/absolute/drive entry name for a naive unzipper.
    const name = enc.encode(validateBundleEntryName(e.name)), data = e.data, crc = crc32(data);
    const lh = new DataView(new ArrayBuffer(30));
    lh.setUint32(0, 0x04034b50, true); lh.setUint16(4, 20, true);
    lh.setUint16(6, 0x0800, true); lh.setUint16(8, 0, true);
    lh.setUint16(10, dosTime, true); lh.setUint16(12, dosDate, true);
    lh.setUint32(14, crc, true);
    lh.setUint32(18, data.length, true); lh.setUint32(22, data.length, true);
    lh.setUint16(26, name.length, true); lh.setUint16(28, 0, true);
    const ch = new DataView(new ArrayBuffer(46));
    ch.setUint32(0, 0x02014b50, true); ch.setUint16(4, 0x0314, true);
    ch.setUint16(6, 20, true); ch.setUint16(8, 0x0800, true);
    ch.setUint16(10, 0, true); ch.setUint16(12, dosTime, true);
    ch.setUint16(14, dosDate, true); ch.setUint32(16, crc, true);
    ch.setUint32(20, data.length, true); ch.setUint32(24, data.length, true);
    ch.setUint16(28, name.length, true);
    ch.setUint16(30, 0, true); ch.setUint16(32, 0, true);
    ch.setUint16(34, 0, true); ch.setUint16(36, 0, true);
    ch.setUint32(38, (0o100644 << 16) >>> 0, true);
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
  eo.setUint16(20, 0, true);
  const parts = locals.concat(centrals, [new Uint8Array(eo.buffer)]);
  const out = new Uint8Array(parts.reduce((s, x) => s + x.length, 0));
  let p = 0;
  for (const x of parts) { out.set(x, p); p += x.length; }
  return out;
}

const B64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
function vlq(n) {
  let v = n < 0 ? ((-n) << 1) | 1 : n << 1, s = "";
  do { let d = v & 31; v >>>= 5; if (v) d |= 32; s += B64[d]; } while (v);
  return s;
}

export function sourceMap(file, uplcText, mode) {
  const name = typeof file === "string" ? file : file.name;
  const source = typeof file === "string" ? "" : (file.source || "");
  const srcLines = source.split("\n"), code = [];
  srcLines.forEach((l, i) => {
    const t = l.trim();
    if (t && !/^(\*|\*>|\(\*|\{|'|REM\b|%|\/|--)/.test(t) && !/^ {6}\*/.test(l))code.push(i);
  });
  if (!code.length)code.push(0);
  const out = (uplcText || "").split("\n");
  let prev = 0;
  const mappings = out.map((_, i) => {
    const s = code[Math.min(code.length - 1, Math.floor(i * code.length / out.length))];
    const seg = "AA" + vlq(s - prev) + "A";
    prev = s;
    return seg;
  }).join(";");
  return {
    version: 3, file: slugOf(name) + ".uplc", sourceRoot: "",
    sources: [name], sourcesContent: [source], names: [], mappings,
    unchecked: mode === "unchecked" ? UNCHECKED.slice() : [],
    x_cabol: {
      generator: `turbo.cabol.dev ${WEB_VERSION}`, granularity: "line",
      note: "Line-level preview map. Native compile --source-map writes term-level mappings.",
    },
  };
}

export function flagsFor(mode) {
  return mode === "unchecked"
    ? ["-O3", "--unchecked=" + UNCHECKED.join(","), "--source-map"]
    : ["-O3", "--source-map"];
}

export function bundleFor(input) {
  const L = LANG_META[input.lang] || LANG_META.cabol;
  const b = {
    format: "turbo-bundle/1", origin: "https://turbo.cabol.dev",
    edition: L.edition, lang: input.lang, cli: L.cli,
    file: input.name, workload: input.template || slugOf(input.name),
    source: input.source,
    cursor: Object.assign({ line: 1, col: 1 }, input.cursor || {}),
    breakpoints: (input.breakpoints || []).slice(),
    flags: flagsFor(input.mode || "checked"),
    checkMode: input.mode || "checked",
    toolchain: { cabol: COMPILER_VERSION, web: WEB_VERSION, lsp: "cabol-lsp", dap: "cabol-dap", evaluator: "pluc" },
    created: input.created || new Date().toISOString(),
  };
  b.id = hash53(b.lang + "\0" + b.source + "\0" + b.breakpoints.join(",") + "\0" + b.checkMode);
  return b;
}

export function handoffFor(input) {
  const b = bundleFor(input);
  const short = b.id.slice(0, 10);
  const slug = slugOf(input.name);
  const q = new URLSearchParams({
    lang: b.lang, file: b.file, bundle: short,
    line: String(b.cursor.line), col: String(b.cursor.col), mode: b.checkMode,
  });
  if (b.breakpoints.length)q.set("bp", b.breakpoints.join(","));
  return {
    bundle: b, short,
    zipName: `${slug}.${b.lang}.turbo.zip`,
    jsonName: `${slug}.${b.lang}.turbo.json`,
    protocol: `turbo://open?${q}`,
    shortUrl: `https://turbo.cabol.dev/b/${short}`,
    native: `turbo --lang=${b.lang} --import=./${slug}.${b.lang}.turbo.zip`,
    nativeUrl: `turbo --lang=${b.lang} --import=https://turbo.cabol.dev/b/${short}`,
  };
}

async function sha256Hex(bytes) {
  const subtle = globalThis.crypto?.subtle;
  if (!subtle) throw new Error("crypto.subtle unavailable for bundle hashing");
  const digest = await subtle.digest("SHA-256", bytes);
  return [...new Uint8Array(digest)].map(x => x.toString(16).padStart(2, "0")).join("");
}
function hex(bytes) { return [...bytes].map(x => x.toString(16).padStart(2, "0")).join(""); }

// input: {name, lang, template, source, uplcText, provenance, deployable,
//   reference, note, metrics:{flat,cpu,mem,fee,estimate,basis}, mode,
//   cursor, breakpoints, scriptHash, cmd}
export async function artifactFor(input) {
  const mode = input.mode || "checked";
  const L = LANG_META[input.lang] || LANG_META.cabol;
  const slug = slugOf(input.name);
  const m = input.metrics;
  const template = input.template || slug;
  const h = handoffFor(input);
  const srcB = enc.encode(input.source);
  const uplcB = enc.encode(input.uplcText || "");
  const map = sourceMap({ name: input.name, source: input.source }, input.uplcText || "", mode);
  const mapB = enc.encode(JSON.stringify(map, null, 1));
  const [sSrc, sUplc, sMap] = await Promise.all([sha256Hex(srcB), sha256Hex(uplcB), sha256Hex(mapB)]);
  const preview = sUplc ? sUplc.slice(0, 56) : null;
  const userHash = input.scriptHash && /^[0-9a-f]{56}$/.test(input.scriptHash) ? input.scriptHash : null;
  const purpose = PURPOSE[template] || "spend";
  const cmd = input.cmd || `${L.cli} compile ${flagsFor(mode).join(" ")} ${input.name} -o ${slug}.uplc`;
  const manifest = {
    format: "cabol-artifact-bundle/1",
    created: input.created || new Date().toISOString(),
    generator: { name: "turbo.cabol.dev", version: WEB_VERSION, build: "browser-tool-host" },
    contract: {
      slug, file: input.name, language: L === LANG_META.cabol ? "cabol" : input.lang,
      languageName: L.name, edition: L.edition, extension: L.ext,
      template, purpose, pristineTemplate: Boolean(input.pristine),
    },
    compiler: {
      cli: L.cli, version: COMPILER_VERSION, command: cmd,
      optimisation: "-O3", checkMode: mode,
      unchecked: mode === "unchecked" ? UNCHECKED.slice() : [],
      plutusVersion: "v3", protocolVersion: "PV11",
    },
    artifacts: {
      source: { path: input.name, bytes: srcB.length, sha256: sSrc },
      uplc: {
        path: slug + ".uplc", bytes: uplcB.length, sha256: sUplc,
        provenance: input.provenance || "browser-preview",
        deployable: Boolean(input.deployable),
        reference: input.reference || null,
        note: input.note || "Byte-identical to the measured v3-bench build (sha256 listed in RESULTS.md §8).",
      },
      sourceMap: {
        path: slug + ".uplc.map", format: "source-map-v3",
        granularity: "line", bytes: mapB.length, sha256: sMap,
      },
    },
    script: {
      type: "PlutusScriptV3", hashAlgorithm: "blake2b-224", hash: userHash,
      hashStatus: userHash ? "user-supplied" : "requires-native-build",
      previewId: preview,
      previewIdNote: "sha256(uplc text)[0..28]: identifies this bundle only; it is not a ledger script hash",
    },
    metrics: {
      flatBytes: m.flat, exBudget: { cpu: m.cpu, mem: m.mem },
      feeScoreLovelace: m.fee,
      scenario: input.scenario || null, evaluator: "pluc",
      basis: m.estimate ? "estimate" : "measured",
      source: m.estimate
        ? "deterministic estimate from the edited buffer"
        : (m.basis || "cabol comparison/v3-bench measured build"),
    },
    blueprint: {
      preamble: {
        title: slug, description: `${L.name} ${TNAME[template] || template} validator`,
        version: "0.0.0", plutusVersion: "v3",
        compiler: { name: L.cli, version: COMPILER_VERSION }, license: "Apache-2.0",
      },
      validators: [{
        title: `${slug}.${purpose}`, compiledCode: null, hash: userHash,
        note: `compiledCode comes from native \`${L.cli} blueprint\` / \`${L.cli} compile\`; the browser preview does not serialise Flat.`,
      }],
    },
    handoff: {
      format: "turbo-bundle/1", id: h.bundle.id, edition: L.edition,
      lang: input.lang === "c" ? "cabol" : input.lang, file: input.name,
      cursor: h.bundle.cursor, breakpoints: h.bundle.breakpoints,
      flags: h.bundle.flags, checkMode: mode,
      protocol: h.protocol, native: h.native, shortUrl: h.shortUrl,
    },
  };
  const manB = enc.encode(JSON.stringify(manifest, null, 2) + "\n");
  const entries = [
    { name: input.name, data: srcB },
    { name: slug + ".uplc", data: uplcB },
    { name: slug + ".uplc.map", data: mapB },
    { name: "manifest.json", data: manB },
  ];
  return { manifest, entries, zipName: `${slug}-${input.lang}-bundle.zip`, previewId: preview, userHash, sourceMap: map };
}

export async function bundleZipFor(input) {
  const a = await artifactFor(input);
  a.zip = zipStore(a.entries);
  return a;
}

export function downloadBlob(filename, bytes, mime = "application/zip") {
  const blob = bytes instanceof Blob ? bytes : new Blob([bytes], { type: mime });
  const a = document.createElement("a");
  a.href = URL.createObjectURL(blob);
  a.download = filename;
  document.body.appendChild(a);
  a.click();
  setTimeout(() => { URL.revokeObjectURL(a.href); a.remove(); }, 400);
}

export { hex as bytesToHex };

// --- Bounded bundle import -------------------------------------------------
// Default ceilings for untrusted .zip bundles. A real artifact bundle
// is four small text entries; these bounds leave ample headroom while
// making zip bombs and entry floods fail closed before extraction.
export const MAX_ZIP_BYTES = 4 * 1024 * 1024;
export const MAX_ZIP_ENTRIES = 16;
export const MAX_ZIP_ENTRY_BYTES = 2 * 1024 * 1024;
export const MAX_ZIP_TOTAL_BYTES = 4 * 1024 * 1024;
export const MAX_MANIFEST_BYTES = 256 * 1024;

const ZIP_CONTROL_RE = /[\u0000-\u001f\u007f-\u009f]/;

// Validate one entry name and return its normalised relative path.
// Rejects zip-slip shapes: absolute paths, drive letters, backslash
// separators, ".." segments (raw or %-encoded), empty segments
// (leading/trailing/doubled slashes, i.e. directory entries), NUL and
// control bytes, colon (ADS/drive tricks) and over-long names.
export function validateBundleEntryName(name) {
  if (typeof name !== "string" || !name || name.length > 512) {
    throw new Error(`bundle import: unsafe entry name ${JSON.stringify(String(name).slice(0, 60))}`);
  }
  if (ZIP_CONTROL_RE.test(name) || name.includes("\0") || name.includes("\\") || name.includes(":")) {
    throw new Error(`bundle import: unsafe entry name ${JSON.stringify(name.slice(0, 60))}`);
  }
  if (name.startsWith("/") || /^[a-zA-Z][a-zA-Z0-9+.-]*:/.test(name)) {
    throw new Error(`bundle import: absolute entry name rejected: ${JSON.stringify(name.slice(0, 60))}`);
  }
  const out = [];
  for (const segment of name.split("/")) {
    if (!segment) throw new Error(`bundle import: empty path segment in ${JSON.stringify(name.slice(0, 60))}`);
    if (/%/.test(segment)) {
      let decoded;
      try { decoded = decodeURIComponent(segment); } catch {
        throw new Error(`bundle import: bad %-encoding in ${JSON.stringify(name.slice(0, 60))}`);
      }
      if (decoded === "." || decoded === ".." || decoded.includes("/") || decoded.includes("\\") || ZIP_CONTROL_RE.test(decoded)) {
        throw new Error(`bundle import: encoded traversal in ${JSON.stringify(name.slice(0, 60))}`);
      }
    }
    if (segment === "..") throw new Error(`bundle import: path traversal rejected: ${JSON.stringify(name.slice(0, 60))}`);
    if (segment === ".") continue;
    if (segment.length > 255) throw new Error("bundle import: entry name segment too long");
    out.push(segment);
  }
  if (!out.length) throw new Error(`bundle import: unsafe entry name ${JSON.stringify(name.slice(0, 60))}`);
  return out.join("/");
}

function isPlainObject(v) { return v != null && typeof v === "object" && !Array.isArray(v); }
function boundedString(v, max) { return typeof v === "string" && v.length >= 1 && v.length <= max && !ZIP_CONTROL_RE.test(v); }
function nonNegInt(v) { return Number.isSafeInteger(v) && v >= 0; }

const MANIFEST_LANGS = new Set(["cabol", "pascard", "adabasic", "cardalog", "karda", "uplc", "cardaql", "spada", "forthano", "lamada", "linada", "adatalk", "objuplc", "c"]);

// Strict structural validation of a cabol-artifact-bundle/1 manifest.
// Unknown extra keys are tolerated for forward compatibility; every
// known field must carry the exact type/shape the exporter writes.
export function validateBundleManifest(manifest) {
  const fail = why => { throw new Error(`bundle import: invalid manifest.json (${why})`); };
  if (!isPlainObject(manifest)) fail("not an object");
  if (manifest.format !== "cabol-artifact-bundle/1") fail("format must be cabol-artifact-bundle/1");
  if (!isPlainObject(manifest.generator) || !boundedString(manifest.generator.name, 64) ||
      !boundedString(manifest.generator.version, 32)) fail("generator.name/version");
  const c = manifest.contract;
  if (!isPlainObject(c) || !boundedString(c.slug, 128) || !/^[a-z0-9._-]+$/.test(c.slug) ||
      !MANIFEST_LANGS.has(c.language) || !boundedString(c.extension, 16) || !c.extension.startsWith(".")) {
    fail("contract.slug/language/extension");
  }
  validateBundleEntryName(c.file);
  if (c.file.includes("/")) fail("contract.file must be a bare filename");
  const comp = manifest.compiler;
  if (!isPlainObject(comp) || !boundedString(comp.cli, 32) || !boundedString(comp.version, 32) ||
      comp.plutusVersion !== "v3" ||
      (comp.protocolVersion != null && comp.protocolVersion !== "PV11") ||
      (comp.checkMode != null && comp.checkMode !== "checked" && comp.checkMode !== "unchecked") ||
      (comp.command != null && !boundedString(comp.command, 512))) fail("compiler fields");
  const arts = manifest.artifacts;
  if (!isPlainObject(arts)) fail("artifacts missing");
  for (const key of ["source", "uplc", "sourceMap"]) {
    const a = arts[key];
    if (!isPlainObject(a)) fail(`artifacts.${key} missing`);
    const path = validateBundleEntryName(a.path);
    if (path.includes("/")) fail(`artifacts.${key}.path must be a bare filename`);
    if (!nonNegInt(a.bytes) || a.bytes > MAX_ZIP_ENTRY_BYTES) fail(`artifacts.${key}.bytes`);
    if (typeof a.sha256 !== "string" || !/^[0-9a-f]{64}$/.test(a.sha256)) fail(`artifacts.${key}.sha256`);
  }
  const script = manifest.script;
  if (!isPlainObject(script) || script.type !== "PlutusScriptV3" ||
      (script.hash != null && (typeof script.hash !== "string" || !/^[0-9a-f]{56}$/.test(script.hash)))) {
    fail("script.type/hash");
  }
  const m = manifest.metrics;
  if (!isPlainObject(m) || !nonNegInt(m.flatBytes) || !isPlainObject(m.exBudget) ||
      !nonNegInt(m.exBudget.cpu) || !nonNegInt(m.exBudget.mem) ||
      (m.feeScoreLovelace != null && !(typeof m.feeScoreLovelace === "number" && m.feeScoreLovelace >= 0))) {
    fail("metrics.flatBytes/exBudget");
  }
  if (manifest.handoff != null) {
    const h = manifest.handoff;
    if (!isPlainObject(h) || h.format !== "turbo-bundle/1") fail("handoff.format");
    if (h.protocol != null) {
      try { parseTurboOpenUrl(h.protocol); } catch { fail("handoff.protocol is not a valid turbo://open URL"); }
    }
    if (h.lang != null && !MANIFEST_LANGS.has(h.lang)) fail("handoff.lang");
    if (h.file != null) {
      validateBundleEntryName(h.file);
      if (h.file.includes("/")) fail("handoff.file must be a bare filename");
    }
    if (h.breakpoints != null &&
        (!Array.isArray(h.breakpoints) || h.breakpoints.length > 16 || !h.breakpoints.every(n => Number.isSafeInteger(n) && n > 0))) {
      fail("handoff.breakpoints");
    }
  }
  return manifest;
}

async function inflateRaw(data, maxBytes) {
  if (typeof DecompressionStream !== "function") {
    throw new Error("bundle import: deflate entries unsupported (no DecompressionStream)");
  }
  const stream = new Blob([data]).stream().pipeThrough(new DecompressionStream("deflate-raw"));
  const reader = stream.getReader();
  const chunks = [];
  let total = 0;
  for (;;) {
    const { done, value } = await reader.read();
    if (done) break;
    total += value.length;
    if (total > maxBytes) {
      try { await reader.cancel(); } catch { /* best effort */ }
      throw new Error("bundle import: entry exceeds uncompressed size bound during inflation");
    }
    chunks.push(value);
  }
  const out = new Uint8Array(total);
  let p = 0;
  for (const chunk of chunks) { out.set(chunk, p); p += chunk.length; }
  return out;
}

// Parse and fully validate an untrusted bundle .zip. Returns
// {manifest, entries:[{name, data, text}]} with normalised names.
// Declared sizes are bounded before any byte is inflated, duplicates
// (including case collisions) are rejected, CRCs and the manifest
// sha256/byte-count records are verified against the actual bytes.
// Nothing is written anywhere by this function.
export async function parseBundleZip(input, limits = {}) {
  const maxBytes = limits.maxBytes ?? MAX_ZIP_BYTES;
  const maxEntries = limits.maxEntries ?? MAX_ZIP_ENTRIES;
  const maxEntryBytes = limits.maxEntryBytes ?? MAX_ZIP_ENTRY_BYTES;
  const maxTotalBytes = limits.maxTotalBytes ?? MAX_ZIP_TOTAL_BYTES;
  const bytes = input instanceof Uint8Array ? input
    : ArrayBuffer.isView(input) ? new Uint8Array(input.buffer, input.byteOffset, input.byteLength)
    : new Uint8Array(input);
  if (bytes.length > maxBytes) throw new Error(`bundle import: archive exceeds ${maxBytes} byte bound`);
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  // Locate End Of Central Directory.
  let eocd = -1;
  const scan0 = Math.max(0, bytes.length - 65557);
  for (let i = bytes.length - 22; i >= scan0; i--) {
    if (view.getUint32(i, true) === 0x06054b50 && i + 22 + view.getUint16(i + 20, true) === bytes.length) { eocd = i; break; }
  }
  if (eocd < 0) throw new Error("bundle import: not a zip archive (no end of central directory)");
  const disk = view.getUint16(eocd + 4, true), cdDisk = view.getUint16(eocd + 6, true);
  const countDisk = view.getUint16(eocd + 8, true), count = view.getUint16(eocd + 10, true);
  const cdSize = view.getUint32(eocd + 12, true), cdOffset = view.getUint32(eocd + 16, true);
  if (disk !== 0 || cdDisk !== 0 || countDisk !== count) throw new Error("bundle import: multi-disk archives rejected");
  if (count === 0xffff || cdSize === 0xffffffff || cdOffset === 0xffffffff) throw new Error("bundle import: zip64 archives rejected");
  if (count > maxEntries) throw new Error(`bundle import: entry count ${count} exceeds bound ${maxEntries}`);
  if (cdOffset + cdSize > bytes.length || cdOffset + cdSize > eocd) throw new Error("bundle import: central directory out of bounds");
  const decoder = new TextDecoder("utf-8", { fatal: true });
  const centrals = [];
  const seenExact = new Set(), seenLower = new Set();
  let totalDeclared = 0;
  let p = cdOffset;
  for (let i = 0; i < count; i++) {
    if (p + 46 > bytes.length || view.getUint32(p, true) !== 0x02014b50) throw new Error("bundle import: corrupt central directory");
    const flags = view.getUint16(p + 8, true);
    const method = view.getUint16(p + 10, true);
    const crc = view.getUint32(p + 16, true);
    const compSize = view.getUint32(p + 20, true);
    const uncompSize = view.getUint32(p + 24, true);
    const nameLen = view.getUint16(p + 28, true);
    const extraLen = view.getUint16(p + 30, true);
    const commentLen = view.getUint16(p + 32, true);
    const localOffset = view.getUint32(p + 42, true);
    if (flags & 0x1) throw new Error("bundle import: encrypted entries rejected");
    if (method !== 0 && method !== 8) throw new Error(`bundle import: unsupported compression method ${method}`);
    if (uncompSize === 0xffffffff || compSize === 0xffffffff || localOffset === 0xffffffff) throw new Error("bundle import: zip64 entries rejected");
    if (uncompSize > maxEntryBytes) throw new Error("bundle import: entry exceeds uncompressed size bound (declared)");
    if (compSize > maxBytes) throw new Error("bundle import: entry exceeds archive size bound (declared)");
    totalDeclared += uncompSize;
    if (totalDeclared > maxTotalBytes) throw new Error("bundle import: total uncompressed size exceeds bound (declared)");
    if (p + 46 + nameLen + extraLen + commentLen > bytes.length) throw new Error("bundle import: corrupt central directory entry");
    let name;
    try { name = decoder.decode(bytes.subarray(p + 46, p + 46 + nameLen)); }
    catch { throw new Error("bundle import: entry name is not valid UTF-8"); }
    const normalised = validateBundleEntryName(name);
    if (seenExact.has(normalised)) throw new Error(`bundle import: duplicate entry ${JSON.stringify(normalised)}`);
    if (seenLower.has(normalised.toLowerCase())) throw new Error(`bundle import: colliding entry name ${JSON.stringify(normalised)}`);
    seenExact.add(normalised); seenLower.add(normalised.toLowerCase());
    centrals.push({ name, normalised, method, crc, compSize, uncompSize, localOffset });
    p += 46 + nameLen + extraLen + commentLen;
  }
  const entries = [];
  for (const c of centrals) {
    const off = c.localOffset;
    if (off + 30 > bytes.length || view.getUint32(off, true) !== 0x04034b50) throw new Error(`bundle import: corrupt local header for ${JSON.stringify(c.normalised)}`);
    const localMethod = view.getUint16(off + 8, true);
    const localNameLen = view.getUint16(off + 26, true);
    const localExtraLen = view.getUint16(off + 28, true);
    if (localMethod !== c.method) throw new Error(`bundle import: method mismatch for ${JSON.stringify(c.normalised)}`);
    const dataStart = off + 30 + localNameLen + localExtraLen;
    let localName;
    try { localName = decoder.decode(bytes.subarray(off + 30, off + 30 + localNameLen)); }
    catch { throw new Error("bundle import: local entry name is not valid UTF-8"); }
    if (localName !== c.name) throw new Error(`bundle import: local/central name mismatch for ${JSON.stringify(c.normalised)}`);
    if (dataStart + c.compSize > bytes.length) throw new Error(`bundle import: entry data out of bounds for ${JSON.stringify(c.normalised)}`);
    const raw = bytes.subarray(dataStart, dataStart + c.compSize);
    const data = c.method === 0 ? new Uint8Array(raw) : await inflateRaw(raw, c.uncompSize);
    if (data.length !== c.uncompSize) throw new Error(`bundle import: size mismatch for ${JSON.stringify(c.normalised)}`);
    if (crc32(data) !== c.crc) throw new Error(`bundle import: CRC mismatch for ${JSON.stringify(c.normalised)}`);
    let text;
    try { text = decoder.decode(data); }
    catch { throw new Error(`bundle import: entry ${JSON.stringify(c.normalised)} is not valid UTF-8 text`); }
    entries.push({ name: c.normalised, data, text });
  }
  const manifestEntry = entries.find(e => e.name === "manifest.json");
  if (!manifestEntry) throw new Error("bundle import: manifest.json missing");
  if (manifestEntry.data.length > (limits.maxManifestBytes ?? MAX_MANIFEST_BYTES)) {
    throw new Error("bundle import: manifest.json exceeds size bound");
  }
  let manifest;
  try { manifest = JSON.parse(manifestEntry.text); }
  catch { throw new Error("bundle import: manifest.json is not valid JSON"); }
  validateBundleManifest(manifest);
  const byName = new Map(entries.map(e => [e.name, e]));
  for (const key of ["source", "uplc", "sourceMap"]) {
    const a = manifest.artifacts[key];
    const entry = byName.get(a.path);
    if (!entry) throw new Error(`bundle import: manifest artifact ${key} (${a.path}) missing from archive`);
    if (entry.data.length !== a.bytes) throw new Error(`bundle import: manifest byte count mismatch for ${a.path}`);
    if (await sha256Hex(entry.data) !== a.sha256) throw new Error(`bundle import: manifest sha256 mismatch for ${a.path}`);
  }
  return { manifest, entries };
}
