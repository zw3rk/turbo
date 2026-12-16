// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
//
// Storage alignment (TURBO_UI_ADAPTATIONS §4): one-time migration from the
// prototype's `cabol-turbo-workspace-v1` JSON record into the real build's
// FS snapshot (`timui.turbo-c.workspace.v1`), plus the
// `cabol-turbo-meta-v1` sidecar (active file, per-file breakpoints/cursor/
// template/scriptHash). The FS snapshot stays the store of record; this
// module only converts and reports. Overflow is never dropped silently:
// skipped names are returned and reported via onNote, and the source record
// is preserved verbatim under the `.migrated` key.

export const PROTOTYPE_WORKSPACE_KEY = "cabol-turbo-workspace-v1";
export const MIGRATED_WORKSPACE_KEY = "cabol-turbo-workspace-v1.migrated";
export const WORKSPACE_V1_KEY = "timui.turbo-c.workspace.v1";
export const META_KEY = "cabol-turbo-meta-v1";
export const WORKSPACE_ROOT = "/workspace";
// Must match SETTINGS_STORAGE_KEY in settings.js.
export const SETTINGS_V1_KEY = "timui.turbo-c.settings.v1";

// Prototype scheme ids map onto the §9 scheme names.
export function normalizeThemeId(value) {
  if (value === "borland") return "cobalt";
  if (value === "green") return "emerald";
  if (value === "cobalt" || value === "amber" || value === "emerald") return value;
  return null;
}
export const MAX_FILES = 64;
export const MAX_FILE_BYTES = 1024 * 1024;
export const MAX_TOTAL_BYTES = 2 * 1024 * 1024;

const B64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
function encodeBase64(input) {
  let output = "";
  for (let i = 0; i < input.length; i += 3) {
    const a = input[i], hasB = i + 1 < input.length, hasC = i + 2 < input.length;
    const b = hasB ? input[i + 1] : 0, c = hasC ? input[i + 2] : 0;
    output += B64[a >> 2] + B64[((a & 3) << 4) | (b >> 4)] +
      (hasB ? B64[((b & 15) << 2) | (c >> 6)] : "=") +
      (hasC ? B64[c & 63] : "=");
  }
  return output;
}

function defaultStorage() {
  try { return globalThis.localStorage; } catch { return null; }
}

// Snapshot-record paths are relative to /workspace (see storage.js
// validatePath); the restored absolute path is /workspace/<name>.
function snapshotPath(name) {
  if (typeof name !== "string") return null;
  const clean = name.replace(/^\/+/, "");
  if (!clean || clean.length > 1024 || clean.includes("\0") || clean.includes("\\")) return null;
  const parts = clean.split("/");
  if (parts.length > 8 || parts.some(p => !p || p === "." || p === "..")) return null;
  return clean;
}

export function buildMetaRecord(workspace) {
  const files = Array.isArray(workspace?.files) ? workspace.files : [];
  const byId = new Map(files.map(f => [f.id, f]));
  const activeFile = byId.get(workspace?.activeId) || files[0] || null;
  const metaFiles = {};
  for (const f of files) {
    const rel = snapshotPath(f.name);
    if (!rel) continue;
    metaFiles[`${WORKSPACE_ROOT}/${rel}`] = {
      breakpoints: Array.isArray(f.breakpoints) ? f.breakpoints.filter(n => Number.isInteger(n) && n > 0) : [],
      cursor: f.cursor && Number.isInteger(f.cursor.line) && Number.isInteger(f.cursor.col)
        ? { line: f.cursor.line, col: f.cursor.col } : { line: 1, col: 1 },
      template: f.template || null,
      scriptHash: f.scriptHash || null,
    };
  }
  const activeRel = activeFile ? snapshotPath(activeFile.name) : null;
  return {
    version: 1,
    active: activeRel ? `${WORKSPACE_ROOT}/${activeRel}` : null,
    files: metaFiles,
  };
}

export function migrateCabolWorkspace({ storage = defaultStorage(), onNote = () => {} } = {}) {
  const result = { migrated: false, count: 0, overflow: [], note: null, theme: null, crt: false };
  if (!storage || typeof storage.getItem !== "function") return result;
  let raw, existing;
  try {
    raw = storage.getItem(PROTOTYPE_WORKSPACE_KEY);
    existing = storage.getItem(WORKSPACE_V1_KEY);
  } catch { return result; }
  if (!raw || existing) return result;
  let workspace;
  try { workspace = JSON.parse(raw); } catch {
    result.note = "Prototype workspace record is not valid JSON; left untouched.";
    onNote(result.note);
    return result;
  }
  const files = Array.isArray(workspace?.files) ? workspace.files : [];
  const enc = new TextEncoder();
  const entries = [];
  let total = 0;
  for (const f of files) {
    const rel = snapshotPath(f?.name);
    const bytes = typeof f?.source === "string" ? enc.encode(f.source) : null;
    if (!rel || !bytes) { result.overflow.push(String(f?.name ?? "(unnamed file)")); continue; }
    if (entries.length >= MAX_FILES || bytes.length > MAX_FILE_BYTES || total + bytes.length > MAX_TOTAL_BYTES) {
      result.overflow.push(rel);
      continue;
    }
    total += bytes.length;
    entries.push({ path: rel, data: encodeBase64(bytes) });
  }
  // Duplicate names collapse in the snapshot record; keep the last entry.
  const deduped = [...new Map(entries.map(e => [e.path, e])).values()];
  const record = { version: 1, directories: [], files: deduped };
  try {
    storage.setItem(WORKSPACE_V1_KEY, JSON.stringify(record));
    storage.setItem(MIGRATED_WORKSPACE_KEY, raw);
    if (typeof storage.removeItem === "function") storage.removeItem(PROTOTYPE_WORKSPACE_KEY);
    else storage.setItem(PROTOTYPE_WORKSPACE_KEY, "");
  } catch (error) {
    result.note = `Workspace migration could not be saved: ${error?.message || "storage unavailable"}`;
    onNote(result.note);
    return result;
  }
  const meta = buildMetaRecord(workspace);
  try { storage.setItem(META_KEY, JSON.stringify(meta)); } catch { /* Sidecar is best-effort. */ }
  // Carry the prototype scheme/CRT choice into the settings record (only
  // when no settings record exists yet; an existing record wins). Empty
  // Ed fields keep the C defaults on load.
  const mappedTheme = normalizeThemeId(workspace.theme);
  result.theme = mappedTheme;
  result.crt = workspace.crt === true;
  if ((mappedTheme || typeof workspace.crt === "boolean") &&
      !storage.getItem(SETTINGS_V1_KEY)) {
    try {
      storage.setItem(SETTINGS_V1_KEY, JSON.stringify({
        version: 1,
        settings: {
          provider: "", endpoint: "", model: "", borders: false,
          theme: mappedTheme || "cobalt", crt: workspace.crt === true,
        },
      }));
    } catch { /* Settings migration is best-effort. */ }
  }
  result.migrated = true;
  result.count = deduped.length;
  if (result.overflow.length) {
    result.note = `Migrated ${deduped.length} file(s); ${result.overflow.length} exceeded workspace limits (kept in ${MIGRATED_WORKSPACE_KEY}): ${result.overflow.join(", ")}`;
  } else if (deduped.length) {
    result.note = `Migrated ${deduped.length} file(s) from the prototype workspace.`;
  }
  if (result.note) onNote(result.note);
  return result;
}

export function readMeta(storage = defaultStorage()) {
  try {
    const raw = storage?.getItem?.(META_KEY);
    if (!raw) return null;
    const meta = JSON.parse(raw);
    return meta && meta.version === 1 && meta.files && typeof meta.files === "object" ? meta : null;
  } catch { return null; }
}

export function writeMeta(meta, storage = defaultStorage()) {
  try {
    if (!storage?.setItem) return false;
    storage.setItem(META_KEY, JSON.stringify(meta));
    return true;
  } catch { return false; }
}

export function metaEntryFor(meta, path) {
  if (!meta || typeof path !== "string") return null;
  return meta.files[path] || null;
}

// Emscripten breakpoint sync (no-op when the exports are absent, e.g. an
// older preview module). Lines are 1-based; the C side caps at 16.
export function applyMetaBreakpoints(module, handle, meta) {
  if (!module || typeof module._turbo_c_set_breakpoints !== "function" ||
      typeof module._malloc !== "function" || typeof module._free !== "function" ||
      !meta?.active) return false;
  const entry = metaEntryFor(meta, meta.active);
  const lines = (entry?.breakpoints || []).filter(n => Number.isInteger(n) && n > 0).slice(0, 16);
  if (!lines.length) { module._turbo_c_set_breakpoints(handle, 0, 0); return true; }
  const ptr = module._malloc(lines.length * 4);
  if (!ptr) return false;
  try {
    module.HEAPU32.set(lines, ptr / 4);
    module._turbo_c_set_breakpoints(handle, ptr, lines.length);
    return true;
  } finally { module._free(ptr); }
}

export function readBreakpointsFromC(module, handle, cap = 16) {
  if (!module || typeof module._turbo_c_get_breakpoints !== "function" ||
      typeof module._malloc !== "function" || typeof module._free !== "function") return [];
  const ptr = module._malloc(Math.max(1, cap) * 4);
  if (!ptr) return [];
  try {
    const count = module._turbo_c_get_breakpoints(handle, ptr, cap);
    return [...module.HEAPU32.subarray(ptr / 4, ptr / 4 + Math.min(count, cap))];
  } finally { module._free(ptr); }
}
