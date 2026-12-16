// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
//
// Artifact bundle export (TURBO_UI_ADAPTATIONS §6), ported unchanged from
// the cabol.dev prototype (turbo.html): zero-dependency STORE zip with
// CRC-32, line-level Source Map V3, manifest.json and the turbo-bundle/1
// handoff record. Pure except downloadBlob/hashBytes DOM/crypto seams.

const enc = new TextEncoder();
export const WEB_VERSION = "0.5.0";
export const COMPILER_VERSION = "0.4.0";
export const UNCHECKED = [
  "ledger-context", "fault-guards", "purpose", "payload-shape",
  "purpose-tag", "scriptinfo-payload", "txinfo-arity", "txoutref-walk",
  "field-kinds",
];
const PURPOSE = { vesting: "spend", escrow: "spend", minting: "mint", auction: "spend" };
const TNAME = { vesting: "Vesting", escrow: "Escrow", minting: "Minting policy", auction: "Auction" };
const LANG_META = {
  cabol: { name: "CABOL", edition: "TurboCABOL", ext: ".cabol", cli: "cabol" },
  pascard: { name: "PasCard", edition: "TurboPasCard", ext: ".pascard", cli: "pascard" },
  adabasic: { name: "AdaBasic", edition: "TurboAdaBasic", ext: ".abas", cli: "adabasic" },
  cardalog: { name: "CardaLog", edition: "TurboCardaLog", ext: ".clog", cli: "cardalog" },
  karda: { name: "Karda", edition: "TurboKarda", ext: ".karda", cli: "karda" },
  c: { name: "C", edition: "Turbo C", ext: ".c", cli: "cc" },
};

export function slugOf(file) {
  const rawName = typeof file === "string" ? file : (file.name || "contract");
  const name = rawName.split("/").pop();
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
    const name = enc.encode(e.name), data = e.data, crc = crc32(data);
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
    if (t && !/^(\*|\*>|\(\*|\{|'|REM\b|%|\/)/.test(t) && !/^ {6}\*/.test(l))code.push(i);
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
