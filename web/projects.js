// SPDX-License-Identifier: Apache-2.0
/* Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */

import {
  WORKSPACE_STORAGE_KEY, WORKSPACE_MAX_FILES, WORKSPACE_MAX_FILE_BYTES,
  WORKSPACE_MAX_TOTAL_BYTES, decodeWorkspaceRecord, encodeWorkspaceRecord,
  validateWorkspacePath,
} from "./storage.js";

export const PROJECTS_INDEX_KEY = "timui.turbo-c.projects.v1";
export const PROJECT_DB_NAME = "timui-turbo-projects";
export const GIT_META_ENTRY = ".turbo-git.json";
export const AUTOSAVE_DEBOUNCE_MS = 800;

const te = new TextEncoder();
const td = new TextDecoder();

// ------------------------------------------------------------------ bytes
export function bytesToBase64(bytes) {
  if (typeof Buffer !== "undefined") return Buffer.from(bytes).toString("base64");
  let s = "";
  for (let i = 0; i < bytes.length; i += 0x8000) s += String.fromCharCode(...bytes.subarray(i, i + 0x8000));
  return btoa(s);
}
export function base64ToBytes(text) {
  if (typeof Buffer !== "undefined") return new Uint8Array(Buffer.from(text, "base64"));
  const bin = atob(text);
  const out = new Uint8Array(bin.length);
  for (let i = 0; i < bin.length; i++) out[i] = bin.charCodeAt(i);
  return out;
}
function toBytes(data, path) {
  if (data instanceof Uint8Array) return data.slice();
  if (typeof data === "string") return te.encode(data);
  if (data instanceof ArrayBuffer) return new Uint8Array(data).slice();
  throw new Error(`projects: file ${path} data must be bytes or text`);
}
export function validateProjectPath(path) { return validateWorkspacePath(path); }

// Pure-JS SHA-1 (FIPS 180-1), for Git blob ids: sha1("blob <n>\0" || data).
export function sha1Bytes(input) {
  const data = input instanceof Uint8Array ? input : te.encode(String(input));
  const bitLen = BigInt(data.length) * 8n;
  const padded = new Uint8Array((((data.length + 9 + 63) >> 6) << 6));
  padded.set(data);
  padded[data.length] = 0x80;
  const dv = new DataView(padded.buffer);
  dv.setUint32(padded.length - 4, Number(bitLen & 0xffffffffn));
  dv.setUint32(padded.length - 8, Number((bitLen >> 32n) & 0xffffffffn));
  const rotl = (x, n) => ((x << n) | (x >>> (32 - n))) >>> 0;
  let h = [0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0];
  const w = new Array(80);
  for (let off = 0; off < padded.length; off += 64) {
    for (let i = 0; i < 16; i++) w[i] = dv.getUint32(off + i * 4);
    for (let i = 16; i < 80; i++) w[i] = rotl(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    let [a, b, c, d, e] = h;
    for (let i = 0; i < 80; i++) {
      let f, k;
      if (i < 20) { f = (b & c) | (~b & d); k = 0x5a827999; }
      else if (i < 40) { f = b ^ c ^ d; k = 0x6ed9eba1; }
      else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8f1bbcdc; }
      else { f = b ^ c ^ d; k = 0xca62c1d6; }
      const t = (rotl(a, 5) + f + e + k + w[i]) >>> 0;
      e = d; d = c; c = rotl(b, 30); b = a; a = t;
    }
    h = [(h[0] + a) >>> 0, (h[1] + b) >>> 0, (h[2] + c) >>> 0, (h[3] + d) >>> 0, (h[4] + e) >>> 0];
  }
  const out = new Uint8Array(20);
  const odv = new DataView(out.buffer);
  h.forEach((v, i) => odv.setUint32(i * 4, v));
  return out;
}
const hexOf = bytes => Array.from(bytes, b => b.toString(16).padStart(2, "0")).join("");
export function gitBlobSha(data) {
  const bytes = data instanceof Uint8Array ? data : te.encode(String(data));
  const head = te.encode(`blob ${bytes.length}\0`);
  const all = new Uint8Array(head.length + bytes.length);
  all.set(head); all.set(bytes, head.length);
  return hexOf(sha1Bytes(all));
}
export function computeFileShas(files) {
  const out = {};
  for (const f of normalizeFileList(files)) out[f.path] = gitBlobSha(f.data);
  return out;
}

// ------------------------------------------------------- workspace shaping
export function normalizeFileList(input) {
  if (!input) return [];
  const entries = [];
  if (input instanceof Map) for (const [path, data] of input) entries.push({ path, data: toBytes(data, path) });
  else if (Array.isArray(input)) for (const f of input) entries.push({ path: f.path, data: toBytes(f.data, f.path) });
  else if (Array.isArray(input.files)) for (const f of input.files) entries.push({ path: f.path, data: toBytes(f.data, f.path) });
  else if (typeof input === "object") for (const [path, data] of Object.entries(input)) entries.push({ path, data: toBytes(data, path) });
  else throw new Error("projects: unsupported workspace file input");
  entries.sort((a, b) => a.path.localeCompare(b.path));
  return entries;
}

export function normalizeWorkspace(input) {
  const files = normalizeFileList(input);
  for (const f of files) {
    validateProjectPath(f.path);
    if (f.path === GIT_META_ENTRY) throw new Error(`projects: ${GIT_META_ENTRY} is reserved for git metadata`);
  }
  const directories = new Set(Array.isArray(input?.directories) ? input.directories : []);
  for (const f of files) {
    const parts = f.path.split("/");
    for (let i = 1; i < parts.length; i++) directories.add(parts.slice(0, i).join("/"));
  }
  const workspace = { directories: [...directories].sort(), files };
  // Canonical caps validation goes through the storage.js record codec:
  // 64 files / 1 MiB per file / 2 MiB total / canonical paths.
  decodeWorkspaceRecord(encodeWorkspaceRecord(workspace));
  return workspace;
}
function serializeWorkspace(workspace) {
  return {
    directories: workspace.directories,
    files: workspace.files.map(f => ({ path: f.path, data: bytesToBase64(f.data) })),
  };
}
function deserializeWorkspace(raw) {
  if (!raw || typeof raw !== "object") return { directories: [], files: [] };
  return normalizeWorkspace({
    directories: raw.directories || [],
    files: (raw.files || []).map(f => ({ path: f.path, data: base64ToBytes(f.data) })),
  });
}

// ------------------------------------------------------------- git metadata
export function normalizeGitMeta(meta) {
  if (meta === null || meta === undefined) return null;
  if (typeof meta !== "object" || Array.isArray(meta)) throw new Error("projects: .turbo-git.json must be an object");
  const allowed = ["owner", "repo", "branch", "rootDir", "baseCommitSha", "fileShas"];
  for (const k of Object.keys(meta)) if (!allowed.includes(k)) throw new Error(`projects: .turbo-git.json has unknown key ${k}`);
  const str = (v, name) => {
    if (v === undefined || v === null) return "";
    if (typeof v !== "string") throw new Error(`projects: .turbo-git.json ${name} must be a string`);
    return v;
  };
  const fileShas = {};
  if (meta.fileShas !== undefined && meta.fileShas !== null) {
    if (typeof meta.fileShas !== "object" || Array.isArray(meta.fileShas)) throw new Error("projects: .turbo-git.json fileShas must be an object");
    for (const [path, sha] of Object.entries(meta.fileShas)) {
      validateProjectPath(path);
      if (!/^[0-9a-f]{40}$/.test(String(sha))) throw new Error(`projects: .turbo-git.json fileShas[${path}] must be a 40-hex git blob sha`);
      fileShas[path] = String(sha).toLowerCase();
    }
  }
  const baseCommitSha = str(meta.baseCommitSha, "baseCommitSha");
  if (baseCommitSha && !/^[0-9a-f]{40}$/.test(baseCommitSha)) throw new Error("projects: .turbo-git.json baseCommitSha must be 40-hex");
  return {
    owner: str(meta.owner, "owner"), repo: str(meta.repo, "repo"),
    branch: str(meta.branch, "branch") || "main", rootDir: str(meta.rootDir, "rootDir"),
    baseCommitSha: baseCommitSha.toLowerCase(), fileShas,
  };
}
export function gitStatusLabel(gitMeta, currentFileShas) {
  const meta = normalizeGitMeta(gitMeta);
  if (!meta?.baseCommitSha) return "SAVED";
  const cur = currentFileShas || {};
  const keys = new Set([...Object.keys(meta.fileShas), ...Object.keys(cur)]);
  for (const k of keys) if ((meta.fileShas[k] || "") !== (cur[k] || "")) return "MODIFIED";
  return `SYNCED @${meta.baseCommitSha.slice(0, 7)}`;
}
export function projectStatus(project, currentFiles) {
  const files = currentFiles !== undefined ? currentFiles : project?.workspace;
  return gitStatusLabel(project?.git || null, computeFileShas(files));
}

// ------------------------------------------------------------------- ZIP
const CRC_TABLE = (() => {
  const t = new Uint32Array(256);
  for (let n = 0; n < 256; n++) {
    let c = n;
    for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1;
    t[n] = c >>> 0;
  }
  return t;
})();
export function crc32(bytes) {
  let c = 0xffffffff;
  for (let i = 0; i < bytes.length; i++) c = CRC_TABLE[(c ^ bytes[i]) & 0xff] ^ (c >>> 8);
  return (c ^ 0xffffffff) >>> 0;
}
function zipEntryName(name) {
  if (typeof name !== "string" || !name || name.length > 512) throw new Error("projects zip: invalid entry name");
  validateProjectPath(name);
  return name;
}
export function zipStoreEntries(entries, when = new Date()) {
  const dosTime = (when.getHours() << 11) | (when.getMinutes() << 5) | (when.getSeconds() >> 1);
  const dosDate = ((Math.max(1980, when.getFullYear()) - 1980) << 9) | ((when.getMonth() + 1) << 5) | when.getDate();
  const locals = [], centrals = [];
  let offset = 0;
  for (const e of entries) {
    const name = te.encode(zipEntryName(e.name));
    const data = e.data instanceof Uint8Array ? e.data : te.encode(String(e.data));
    const crc = crc32(data);
    const lh = new DataView(new ArrayBuffer(30));
    lh.setUint32(0, 0x04034b50, true); lh.setUint16(4, 20, true);
    lh.setUint16(6, 0x0800, true); lh.setUint16(8, 0, true);
    lh.setUint16(10, dosTime, true); lh.setUint16(12, dosDate, true);
    lh.setUint32(14, crc, true); lh.setUint32(18, data.length, true); lh.setUint32(22, data.length, true);
    lh.setUint16(26, name.length, true); lh.setUint16(28, 0, true);
    const ch = new DataView(new ArrayBuffer(46));
    ch.setUint32(0, 0x02014b50, true); ch.setUint16(4, 0x0314, true);
    ch.setUint16(6, 20, true); ch.setUint16(8, 0x0800, true);
    ch.setUint16(10, 0, true); ch.setUint16(12, dosTime, true); ch.setUint16(14, dosDate, true);
    ch.setUint32(16, crc, true); ch.setUint32(20, data.length, true); ch.setUint32(24, data.length, true);
    ch.setUint16(28, name.length, true); ch.setUint16(30, 0, true); ch.setUint16(32, 0, true);
    ch.setUint16(34, 0, true); ch.setUint16(36, 0, true);
    ch.setUint32(38, (0o100644 << 16) >>> 0, true); ch.setUint32(42, offset, true);
    locals.push(new Uint8Array(lh.buffer), name, data);
    centrals.push(new Uint8Array(ch.buffer), name);
    offset += 30 + name.length + data.length;
  }
  const cdSize = centrals.reduce((s, x) => s + x.length, 0);
  const eo = new DataView(new ArrayBuffer(22));
  eo.setUint32(0, 0x06054b50, true); eo.setUint16(8, entries.length, true); eo.setUint16(10, entries.length, true);
  eo.setUint32(12, cdSize, true); eo.setUint16(16, offset, true); eo.setUint16(20, 0, true);
  const parts = [...locals, ...centrals, new Uint8Array(eo.buffer)];
  const out = new Uint8Array(parts.reduce((s, x) => s + x.length, 0));
  let p = 0;
  for (const x of parts) { out.set(x, p); p += x.length; }
  return out;
}
export function parseZipEntries(bytes) {
  const data = bytes instanceof Uint8Array ? bytes : new Uint8Array(bytes);
  if (data.length < 22) throw new Error("projects zip: too small");
  const dv = new DataView(data.buffer, data.byteOffset, data.byteLength);
  // Find End Of Central Directory by scanning backwards.
  let eocd = -1;
  for (let i = data.length - 22; i >= 0 && i >= data.length - 22 - 65536; i--) {
    if (dv.getUint32(i, true) === 0x06054b50) { eocd = i; break; }
  }
  if (eocd < 0) throw new Error("projects zip: missing end of central directory");
  const count = dv.getUint16(eocd + 10, true);
  const cdSize = dv.getUint32(eocd + 12, true);
  const cdOffset = dv.getUint32(eocd + 16, true);
  if (count > WORKSPACE_MAX_FILES + 1) throw new Error("projects zip: too many entries");
  if (cdOffset + cdSize !== eocd && cdOffset + cdSize > data.length) throw new Error("projects zip: corrupt central directory");
  const entries = [];
  let total = 0;
  let p = cdOffset;
  const names = new Set();
  for (let n = 0; n < count; n++) {
    if (p + 46 > data.length || dv.getUint32(p, true) !== 0x02014b50) throw new Error("projects zip: corrupt central directory entry");
    const method = dv.getUint16(p + 10, true);
    const crc = dv.getUint32(p + 16, true);
    const compSize = dv.getUint32(p + 20, true);
    const size = dv.getUint32(p + 24, true);
    const nameLen = dv.getUint16(p + 28, true);
    const extraLen = dv.getUint16(p + 30, true);
    const commentLen = dv.getUint16(p + 32, true);
    const localOff = dv.getUint32(p + 42, true);
    const name = td.decode(data.subarray(p + 46, p + 46 + nameLen));
    zipEntryName(name);
    if (names.has(name)) throw new Error("projects zip: duplicate entry");
    names.add(name);
    if (method !== 0) throw new Error("projects zip: only stored (method 0) entries are supported");
    if (compSize !== size) throw new Error("projects zip: stored entry size mismatch");
    if (size > WORKSPACE_MAX_FILE_BYTES) throw new Error("projects zip: entry exceeds the 1 MiB limit");
    total += size;
    if (total > WORKSPACE_MAX_TOTAL_BYTES) throw new Error("projects zip: exceeds the 2 MiB total limit");
    if (localOff + 30 > data.length || dv.getUint32(localOff, true) !== 0x04034b50) throw new Error("projects zip: corrupt local header");
    const lNameLen = dv.getUint16(localOff + 26, true);
    const lExtraLen = dv.getUint16(localOff + 28, true);
    const start = localOff + 30 + lNameLen + lExtraLen;
    if (start + size > data.length) throw new Error("projects zip: truncated entry data");
    const body = data.slice(start, start + size);
    if (crc32(body) !== crc) throw new Error(`projects zip: CRC mismatch for ${name}`);
    entries.push({ name, data: body });
    p += 46 + nameLen + extraLen + commentLen;
  }
  return entries;
}
export function exportProjectZip(project) {
  if (!project) throw new Error("projects: no project to export");
  const workspace = normalizeWorkspace(project.workspace);
  const meta = project.git ? normalizeGitMeta(project.git) : null;
  const entries = workspace.files.map(f => ({ name: f.path, data: f.data }));
  entries.push({ name: GIT_META_ENTRY, data: te.encode(JSON.stringify(meta || {})) });
  return zipStoreEntries(entries);
}
export function importProjectZip(bytes, name = "Imported project") {
  const entries = parseZipEntries(bytes);
  let git = null;
  const files = [];
  for (const e of entries) {
    if (e.name === GIT_META_ENTRY) {
      let parsed;
      try { parsed = JSON.parse(td.decode(e.data)); } catch { throw new Error("projects zip: .turbo-git.json is not valid JSON"); }
      git = parsed && Object.keys(parsed).length ? normalizeGitMeta(parsed) : null;
    } else files.push({ path: e.name, data: e.data });
  }
  return { name: String(name || "Imported project"), workspace: normalizeWorkspace(files), git };
}

// ---------------------------------------------------------------- backends
export function createMemoryBackend() {
  const map = new Map();
  return {
    kind: "memory",
    async get(k) { return map.has(k) ? map.get(k) : null; },
    async set(k, v) { map.set(k, String(v)); },
    async delete(k) { map.delete(k); },
    _map: map,
  };
}
export function createLocalStorageBackend(storage) {
  if (!storage || typeof storage.getItem !== "function") throw new Error("projects: localStorage backend needs a Storage-like object");
  return {
    kind: "localStorage",
    async get(k) { try { return storage.getItem(k); } catch { return null; } },
    async set(k, v) { storage.setItem(k, String(v)); },
    async delete(k) { storage.removeItem?.(k); },
  };
}
function idbRequest(req) {
  return new Promise((resolve, reject) => {
    req.onsuccess = () => resolve(req.result);
    req.onerror = () => reject(req.error || new Error("IndexedDB request failed"));
  });
}
export function createIndexedDBBackend(idb = globalThis.indexedDB, dbName = PROJECT_DB_NAME) {
  if (!idb?.open) throw new Error("projects: IndexedDB is not available in this environment");
  let dbPromise = null;
  const open = () => {
    dbPromise ||= new Promise((resolve, reject) => {
      const req = idb.open(dbName, 1);
      req.onupgradeneeded = () => { req.result.createObjectStore("kv"); };
      req.onsuccess = () => resolve(req.result);
      req.onerror = () => { dbPromise = null; reject(req.error || new Error("IndexedDB open failed")); };
    });
    return dbPromise;
  };
  async function tx(mode, fn) {
    const db = await open();
    return new Promise((resolve, reject) => {
      const t = db.transaction("kv", mode);
      let result;
      t.oncomplete = () => resolve(result);
      t.onerror = () => reject(t.error || new Error("IndexedDB transaction failed"));
      t.onabort = () => reject(t.error || new Error("IndexedDB transaction aborted"));
      Promise.resolve(fn(t.objectStore("kv"))).then(r => { result = r; }, reject);
    });
  }
  return {
    kind: "indexedDB",
    async get(k) { return (await tx("readonly", s => idbRequest(s.get(k)))) ?? null; },
    async set(k, v) { await tx("readwrite", s => idbRequest(s.put(String(v), k))); },
    async delete(k) { await tx("readwrite", s => idbRequest(s.delete(k))); },
  };
}
export function defaultStorage() {
  try { return globalThis.localStorage || null; } catch { return null; }
}
export function resolveProjectsBackend({ backend, storage = defaultStorage(), indexedDB = globalThis.indexedDB } = {}) {
  if (backend) return backend;
  if (indexedDB?.open) {
    try { return createIndexedDBBackend(indexedDB); } catch { /* fall through */ }
  }
  if (storage) return createLocalStorageBackend(storage);
  return createMemoryBackend();
}

// ------------------------------------------------------------------- store
const INDEX_KEY = "projects:index";
const projectKey = id => `project:${id}`;
function newId() {
  const c = globalThis.crypto;
  if (c?.randomUUID) return c.randomUUID();
  const b = new Uint8Array(16);
  (c?.getRandomValues || ((a) => { for (let i = 0; i < a.length; i++) a[i] = (Math.random() * 256) | 0; }))(b);
  return hexOf(b);
}
function cleanName(name) {
  const n = String(name || "").trim().slice(0, 120);
  if (!n) throw new Error("projects: project name must not be empty");
  return n;
}
export function createProjectStore({
  backend, storage = defaultStorage(), indexedDB = globalThis.indexedDB,
  debounceMs = AUTOSAVE_DEBOUNCE_MS, now = () => Date.now(),
  onStatus = () => {},
} = {}) {
  const store = resolveProjectsBackend({ backend, storage, indexedDB });
  let index = null;
  let pending = null;
  const persistIndex = async () => { await store.set(INDEX_KEY, JSON.stringify(index)); };
  async function loadIndex() {
    if (index) return index;
    const raw = await store.get(INDEX_KEY);
    index = raw ? JSON.parse(raw) : { version: 1, activeId: null, ids: [] };
    if (!Array.isArray(index.ids)) index.ids = [];
    return index;
  }
  async function readProject(id) {
    const raw = await store.get(projectKey(id));
    if (!raw) throw new Error(`projects: unknown project ${id}`);
    const rec = JSON.parse(raw);
    return { ...rec, workspace: deserializeWorkspace(rec.workspace) };
  }
  async function writeProject(rec) {
    const out = { ...rec, workspace: serializeWorkspace(rec.workspace) };
    await store.set(projectKey(rec.id), JSON.stringify(out));
    return readProject(rec.id);
  }
  function snapshotRaw(workspace) { return encodeWorkspaceRecord(workspace); }
  function mirrorFastSnapshot(workspace) {
    try { storage?.setItem?.(WORKSPACE_STORAGE_KEY, snapshotRaw(workspace)); } catch { /* fast snapshot is best-effort */ }
  }
  async function doSave(id, workspaceInput, git) {
    const rec = await readProject(id);
    rec.workspace = normalizeWorkspace(workspaceInput);
    if (git !== undefined) rec.git = normalizeGitMeta(git);
    rec.updatedAt = new Date(now()).toISOString();
    const saved = await writeProject(rec);
    const idx = await loadIndex();
    if (idx.activeId === id) mirrorFastSnapshot(saved.workspace);
    onStatus(projectStatus(saved));
    return saved;
  }
  const api = {
    backendKind: store.kind,
    async init({ seedFromFastSnapshot = true } = {}) {
      const idx = await loadIndex();
      if (idx.ids.length) {
        if (!idx.activeId || !idx.ids.includes(idx.activeId)) { idx.activeId = idx.ids[0]; await persistIndex(); }
        return api.getActive();
      }
      let workspace = { directories: [], files: [] };
      let name = "Untitled";
      if (seedFromFastSnapshot && storage?.getItem) {
        try {
          const raw = storage.getItem(WORKSPACE_STORAGE_KEY);
          if (raw) {
            workspace = normalizeWorkspace([...decodeWorkspaceRecord(raw).files].map(([path, data]) => ({ path, data })));
            name = "My Project";
          }
        } catch { /* corrupt fast snapshot: start empty, storage.js owns that error */ }
      }
      const created = await api.create(name, workspace);
      idx.activeId = created.id;
      await persistIndex();
      return created;
    },
    async list() {
      const idx = await loadIndex();
      const out = [];
      for (const id of idx.ids) {
        const p = await readProject(id);
        out.push({ id: p.id, name: p.name, createdAt: p.createdAt, updatedAt: p.updatedAt, git: p.git, active: idx.activeId === p.id, status: projectStatus(p) });
      }
      return out;
    },
    async get(id) { await loadIndex(); return readProject(id); },
    async getActive() {
      const idx = await loadIndex();
      if (!idx.activeId) return null;
      return readProject(idx.activeId);
    },
    async activeId() { return (await loadIndex()).activeId; },
    async create(name, workspaceInput = { directories: [], files: [] }, { git = null, activate = false } = {}) {
      const idx = await loadIndex();
      const ts = new Date(now()).toISOString();
      const rec = {
        version: 1, id: newId(), name: cleanName(name), createdAt: ts, updatedAt: ts,
        git: normalizeGitMeta(git), workspace: normalizeWorkspace(workspaceInput),
      };
      const saved = await writeProject(rec);
      idx.ids.push(rec.id);
      if (activate || !idx.activeId) idx.activeId = rec.id;
      await persistIndex();
      if (idx.activeId === rec.id) mirrorFastSnapshot(saved.workspace);
      return saved;
    },
    async rename(id, name) {
      const rec = await readProject(id);
      rec.name = cleanName(name);
      rec.updatedAt = new Date(now()).toISOString();
      return writeProject(rec);
    },
    async remove(id) {
      const idx = await loadIndex();
      if (!idx.ids.includes(id)) throw new Error(`projects: unknown project ${id}`);
      idx.ids = idx.ids.filter(x => x !== id);
      if (idx.activeId === id) idx.activeId = idx.ids[0] || null;
      await store.delete(projectKey(id));
      await persistIndex();
      if (idx.activeId) { const p = await readProject(idx.activeId); mirrorFastSnapshot(p.workspace); return p; }
      return null;
    },
    async switchTo(id) {
      const idx = await loadIndex();
      if (!idx.ids.includes(id)) throw new Error(`projects: unknown project ${id}`);
      idx.activeId = id;
      await persistIndex();
      const p = await readProject(id);
      mirrorFastSnapshot(p.workspace);
      onStatus(projectStatus(p));
      return p;
    },
    async save(id, workspaceInput, opts = {}) { await loadIndex(); return doSave(id, workspaceInput, opts.git); },
    scheduleSave(id, workspaceInput, opts = {}) {
      if (pending?.timer) clearTimeout(pending.timer);
      const waiters = pending?.id === id ? pending.waiters : [];
      let resolveFn, rejectFn;
      const promise = new Promise((res, rej) => { resolveFn = res; rejectFn = rej; });
      pending = {
        id, workspaceInput, git: opts.git, waiters: [...waiters, { resolve: resolveFn, reject: rejectFn }],
        timer: setTimeout(() => { void api.flushPending().catch(() => {}); }, debounceMs),
      };
      return promise;
    },
    async flushPending() {
      if (!pending) return null;
      const p = pending;
      pending = null;
      clearTimeout(p.timer);
      try {
        const saved = await doSave(p.id, p.workspaceInput, p.git);
        for (const w of p.waiters) w.resolve(saved);
        return saved;
      } catch (e) {
        for (const w of p.waiters) w.reject(e);
        throw e;
      }
    },
    async scheduleMirrorActive(rawRecord) {
      const idx = await loadIndex();
      if (!idx.activeId) return null;
      const decoded = decodeWorkspaceRecord(rawRecord);
      const workspace = [...decoded.files].map(([path, data]) => ({ path, data }));
      return api.scheduleSave(idx.activeId, workspace);
    },
    async setGitMeta(id, meta) {
      const rec = await readProject(id);
      rec.git = normalizeGitMeta(meta);
      rec.updatedAt = new Date(now()).toISOString();
      const saved = await writeProject(rec);
      onStatus(projectStatus(saved));
      return saved;
    },
    async exportZip(id) { return exportProjectZip(await readProject(id)); },
    async importZip(bytes, name) {
      const rec = importProjectZip(bytes, name);
      return api.create(rec.name, rec.workspace, { git: rec.git });
    },
    statusFor(project, currentFiles) { return projectStatus(project, currentFiles); },
  };
  return api;
}


