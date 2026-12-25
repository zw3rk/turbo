/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */

export const WORKSPACE_STORAGE_KEY = "timui.turbo-c.workspace.v1";
export const WORKSPACE_ROOT = "/workspace";

const LOCK_NAME = `${WORKSPACE_STORAGE_KEY}.lock`;
const MAX_FILES = 64;
const MAX_FILE_BYTES = 1024 * 1024;
const MAX_TOTAL_BYTES = 2 * 1024 * 1024;
const MAX_DIRECTORIES = 128;
const MAX_DEPTH = 8;
export const WORKSPACE_MAX_FILES = MAX_FILES;
export const WORKSPACE_MAX_FILE_BYTES = MAX_FILE_BYTES;
export const WORKSPACE_MAX_TOTAL_BYTES = MAX_TOTAL_BYTES;
export const WORKSPACE_MAX_DIRECTORIES = MAX_DIRECTORIES;
export const WORKSPACE_MAX_DEPTH = MAX_DEPTH;
const MAX_RECORD_CHARS = 4 * 1024 * 1024;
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

function decodeBase64(text) {
  if (typeof text !== "string" || text.length % 4 !== 0 || !/^(?:[A-Za-z0-9+/]{4})*(?:[A-Za-z0-9+/]{2}==|[A-Za-z0-9+/]{3}=)?$/.test(text)) {
    throw new Error("Workspace snapshot contains invalid base64 data.");
  }
  const size = text.length ? (text.length / 4) * 3 - (text.endsWith("==") ? 2 : text.endsWith("=") ? 1 : 0) : 0;
  const output = new Uint8Array(size);
  let offset = 0;
  for (let i = 0; i < text.length; i += 4) {
    const a = B64.indexOf(text[i]), b = B64.indexOf(text[i + 1]);
    const c = text[i + 2] === "=" ? 0 : B64.indexOf(text[i + 2]);
    const d = text[i + 3] === "=" ? 0 : B64.indexOf(text[i + 3]);
    if (offset < size) output[offset++] = (a << 2) | (b >> 4);
    if (offset < size) output[offset++] = ((b & 15) << 4) | (c >> 2);
    if (offset < size) output[offset++] = ((c & 3) << 6) | d;
  }
  return output;
}

export function validateWorkspacePath(path) {
  validatePath(path);
  return path;
}

function validatePath(path) {
  if (typeof path !== "string" || !path || path.length > 1024 || path.includes("\0") ||
      path.startsWith("/") || path.includes("\\")) throw new Error("Workspace snapshot contains a non-canonical path.");
  const parts = path.split("/");
  if (parts.length > MAX_DEPTH || parts.some(part => !part || part === "." || part === "..")) {
    throw new Error("Workspace snapshot contains a non-canonical path.");
  }
  return parts;
}

export function decodeWorkspaceRecord(raw) {
  if (typeof raw !== "string" || raw.length > MAX_RECORD_CHARS) throw new Error("Workspace snapshot exceeds the 4 MiB record limit.");
  let record;
  try { record = JSON.parse(raw); } catch { throw new Error("Workspace snapshot is not valid JSON."); }
  if (!record || record.version !== 1 || !Array.isArray(record.directories) || !Array.isArray(record.files) ||
      Object.keys(record).some(key => !["version", "directories", "files"].includes(key))) {
    throw new Error("Workspace snapshot has an unsupported format.");
  }
  if (record.files.length > MAX_FILES || record.directories.length > MAX_DIRECTORIES) {
    throw new Error("Workspace snapshot exceeds the file or directory limit.");
  }
  const directories = new Set();
  const files = new Map();
  for (const path of record.directories) {
    validatePath(path);
    if (directories.has(path)) throw new Error("Workspace snapshot contains duplicate paths.");
    directories.add(path);
  }
  let total = 0;
  for (const item of record.files) {
    if (!item || Object.keys(item).some(key => !["path", "data"].includes(key)) || typeof item.path !== "string") {
      throw new Error("Workspace snapshot contains an invalid file entry.");
    }
    validatePath(item.path);
    if (files.has(item.path)) throw new Error("Workspace snapshot contains duplicate paths.");
    const encodedLimit = Math.ceil(MAX_FILE_BYTES / 3) * 4;
    if (typeof item.data !== "string" || item.data.length > encodedLimit) throw new Error("Workspace file exceeds the 1 MiB limit.");
    const data = decodeBase64(item.data);
    if (data.length > MAX_FILE_BYTES) throw new Error("Workspace file exceeds the 1 MiB limit.");
    total += data.length;
    if (total > MAX_TOTAL_BYTES) throw new Error("Workspace snapshot exceeds the 2 MiB total file limit.");
    files.set(item.path, data);
  }
  const allDirectories = new Set();
  for (const dir of directories) {
    const parts = dir.split("/");
    for (let i = 1; i <= parts.length; i++) allDirectories.add(parts.slice(0, i).join("/"));
  }
  for (const path of files.keys()) {
    const parts = path.split("/");
    for (let i = 1; i < parts.length; i++) {
      const parent = parts.slice(0, i).join("/");
      if (files.has(parent)) throw new Error("Workspace snapshot has a file and directory path conflict.");
      allDirectories.add(parent);
    }
    if (allDirectories.has(path)) throw new Error("Workspace snapshot has a file and directory path conflict.");
  }
  if (allDirectories.size > MAX_DIRECTORIES) throw new Error("Workspace snapshot exceeds the 128 directory limit.");
  return { directories: [...allDirectories].sort(), files };
}

export function encodeWorkspaceRecord(workspace) {
  const record = {
    version: 1,
    directories: workspace.directories,
    files: workspace.files.map(({ path, data }) => ({ path, data: encodeBase64(data) })),
  };
  const raw = JSON.stringify(record);
  if (raw.length > MAX_RECORD_CHARS) throw new Error("Workspace snapshot exceeds the 4 MiB record limit.");
  return raw;
}

function modeKind(FS, stat) {
  if (FS.isLink?.(stat.mode) || (stat.mode & 0o170000) === 0o120000) return "link";
  if (FS.isDir?.(stat.mode) || (stat.mode & 0o170000) === 0o040000) return "directory";
  if (FS.isFile?.(stat.mode) || (stat.mode & 0o170000) === 0o100000) return "file";
  return "other";
}

function exists(FS, path) {
  try { return FS.lstat(path); } catch (error) {
    if (error?.code === "ENOENT" || error?.errno === 44) return null;
    throw error;
  }
}

function absolutePath(FS, path) {
  if (typeof path !== "string" || !path) return null;
  const cwd = typeof FS.cwd === "function" ? FS.cwd() : typeof FS.cwd === "string" ? FS.cwd : "/";
  const parts = (path.startsWith("/") ? path : `${cwd}/${path}`).split("/");
  const normalized = [];
  for (const part of parts) {
    if (!part || part === ".") continue;
    if (part === "..") normalized.pop();
    else normalized.push(part);
  }
  return `/${normalized.join("/")}`;
}

function workspacePath(FS, path) {
  const absolute = absolutePath(FS, path);
  if (!absolute) return false;
  return absolute === WORKSPACE_ROOT || absolute.startsWith(`${WORKSPACE_ROOT}/`);
}

function writableStream(stream) {
  const access = Number.isInteger(stream?.flags) ? stream.flags & 3 : 0;
  return access === 1 || access === 2;
}

function snapshotFS(FS) {
  const directories = [];
  const files = [];
  let total = 0;
  function visit(directory, relative, depth) {
    if (depth > MAX_DEPTH) throw new Error("Workspace directory depth exceeds 8.");
    const names = FS.readdir(directory).filter(name => name !== "." && name !== "..").sort();
    for (const name of names) {
      if (!name || name.includes("/") || name.includes("\\") || name.includes("\0") || name === "." || name === "..") {
        throw new Error("Workspace contains a non-canonical path.");
      }
      const child = `${directory}/${name}`;
      const path = relative ? `${relative}/${name}` : name;
      validatePath(path);
      const stat = FS.lstat(child);
      const kind = modeKind(FS, stat);
      if (kind === "directory") {
        directories.push(path);
        if (directories.length > MAX_DIRECTORIES) throw new Error("Workspace exceeds the 128 directory limit.");
        visit(child, path, depth + 1);
      } else if (kind === "file") {
        if (files.length >= MAX_FILES) throw new Error("Workspace exceeds the 64 file limit.");
        if (!Number.isSafeInteger(stat.size) || stat.size < 0) throw new Error("Workspace file size could not be checked safely.");
        if (stat.size > MAX_FILE_BYTES) throw new Error("A workspace file exceeds the 1 MiB limit.");
        if (total + stat.size > MAX_TOTAL_BYTES) throw new Error("Workspace exceeds the 2 MiB total file limit.");
        total += stat.size;
        const data = FS.readFile(child);
        if (!(data instanceof Uint8Array)) throw new Error("Workspace file could not be read as binary data.");
        if (data.byteLength !== stat.size) throw new Error("Workspace file changed while it was being saved.");
        if (data.byteLength > MAX_FILE_BYTES || total - stat.size + data.byteLength > MAX_TOTAL_BYTES) {
          throw new Error("Workspace file data exceeded its validated size limits.");
        }
        files.push({ path, data: data.slice() });
      } else {
        throw new Error("Workspace contains a symlink or unsupported file type.");
      }
    }
  }
  const root = FS.lstat(WORKSPACE_ROOT);
  if (modeKind(FS, root) !== "directory") throw new Error("Workspace root is not a regular directory.");
  visit(WORKSPACE_ROOT, "", 0);
  return { directories, files };
}

function preflightRestore(FS, workspace) {
  const requiredDirectories = new Set(workspace.directories);
  for (const path of workspace.files.keys()) {
    const parts = path.split("/");
    for (let i = 1; i < parts.length; i++) requiredDirectories.add(parts.slice(0, i).join("/"));
  }
  for (const path of requiredDirectories) {
    const stat = exists(FS, `${WORKSPACE_ROOT}/${path}`);
    if (stat && modeKind(FS, stat) !== "directory") throw new Error(`Workspace restore conflicts at ${path}.`);
  }
  for (const path of workspace.files.keys()) {
    const stat = exists(FS, `${WORKSPACE_ROOT}/${path}`);
    if (stat && modeKind(FS, stat) !== "file") throw new Error(`Workspace restore conflicts at ${path}.`);
  }
}

function restoreFS(FS, workspace) {
  const directories = new Set(workspace.directories);
  for (const path of workspace.files.keys()) {
    const parts = path.split("/");
    for (let i = 1; i < parts.length; i++) directories.add(parts.slice(0, i).join("/"));
  }
  for (const path of [...directories].sort((a, b) => a.split("/").length - b.split("/").length || a.localeCompare(b))) {
    const absolute = `${WORKSPACE_ROOT}/${path}`;
    if (!exists(FS, absolute)) FS.mkdir(absolute);
  }
  for (const [path, data] of workspace.files) FS.writeFile(`${WORKSPACE_ROOT}/${path}`, data);
}

function defaultStorage() {
  try { return globalThis.localStorage; } catch { return null; }
}

function defaultLocks() {
  try { return globalThis.navigator?.locks; } catch { return null; }
}

export async function openWorkspaceStorage({
  FS, onStatus = () => {}, storage = defaultStorage(), lockManager = defaultLocks(),
  eventTarget = globalThis.window, isManagedPath = () => false,
}) {
  if (!FS || typeof FS.readdir !== "function" || typeof FS.lstat !== "function") {
    throw new TypeError("A compatible Emscripten FS is required.");
  }
  let state = { kind: "session", message: "Files stay in this browser session." };
  let alive = true;
  let busy = false;
  let queued = false;
  let storageReadable = false;
  let storageWritable = false;
  let locksAvailable = false;
  try {
    storageReadable = typeof storage?.getItem === "function";
    storageWritable = typeof storage?.setItem === "function";
    locksAvailable = typeof lockManager?.request === "function";
  } catch { /* Broken host accessors are treated as unavailable storage. */ }
  let writesEnabled = storageReadable && storageWritable && locksAvailable;
  let lockHeld = false;
  let heldLockGeneration = null;
  let releaseHeldLock = null;
  let activeLockTask = null;
  let lifecycleGeneration = 0;
  let resumePromise = null;
  let lockFailure = null;
  let lastAcceptedRaw = null;
  let outsideWorkspaceSaved = false;
  const original = new Map();
  const setStatus = (kind, message) => {
    state = Object.freeze({ kind, message });
    try { onStatus(state); } catch { /* Status reporting cannot alter file ownership. */ }
  };
  const getRaw = () => {
    try { return storage.getItem(WORKSPACE_STORAGE_KEY); }
    catch (error) { storageReadable = false; throw new Error(`Local storage is unavailable: ${error?.message || "access failed"}`); }
  };
  const releaseLock = (generation = null) => {
    // An invalidated async attempt must never release a later owner's lease.
    if (!lockHeld || (generation !== null && generation !== heldLockGeneration)) return;
    lockHeld = false;
    heldLockGeneration = null;
    const release = releaseHeldLock;
    releaseHeldLock = null;
    release?.();
  };
  const savedStatus = () => outsideWorkspaceSaved
    ? setStatus("session", "Files saved outside /workspace stay in this browser session; workspace files are stored on this device.")
    : setStatus("persistent", "Saved workspace files are stored on this device.");
  const warnOutsideWorkspace = path => {
    const absolute = absolutePath(FS, path);
    if (!absolute || workspacePath(FS, path)) return;
    // Other explicit persistence controllers can own non-workspace files.
    // A broken classifier falls back to the ordinary session-only warning.
    try { if (isManagedPath(absolute)) return; } catch { /* Keep the warning. */ }
    let stat;
    try { stat = exists(FS, absolute); } catch { return; }
    if (stat && modeKind(FS, stat) === "file") {
      outsideWorkspaceSaved = true;
      // Preserve quota/corrupt/conflict/unavailable diagnostics. Only a current
      // writer may claim that workspace files are persisted; remember this path
      // even while paused so a later successful resume still warns about it.
      if (writesEnabled && lockHeld) savedStatus();
    }
  };
  async function acquireLock(generation = lifecycleGeneration) {
    if (!locksAvailable) return false;
    lockFailure = null;
    let resolveEntered;
    let entered = false;
    const enteredPromise = new Promise(resolve => { resolveEntered = resolve; });
    const signalEntered = value => { if (!entered) { entered = true; resolveEntered(value); } };
    let task;
    try {
      task = Promise.resolve(lockManager.request(LOCK_NAME, { mode: "exclusive", ifAvailable: true }, async lock => {
        if (!lock) { signalEntered(false); return; }
        if (!alive || generation !== lifecycleGeneration) { signalEntered(false); return; }
        lockHeld = true;
        heldLockGeneration = generation;
        await new Promise(resolve => { releaseHeldLock = resolve; signalEntered(true); });
      }));
    } catch (error) {
      signalEntered(false);
      lockFailure = error;
      writesEnabled = false;
      return false;
    }
    activeLockTask = task;
    task.then(() => { if (activeLockTask === task) activeLockTask = null; }, () => { if (activeLockTask === task) activeLockTask = null; });
    task.catch(error => {
      signalEntered(false);
      lockFailure = error;
      if (alive && generation === lifecycleGeneration) {
        writesEnabled = false;
        setStatus("session", `Local saving is unavailable: ${error?.message || "Web Locks failed"}.`);
      }
    });
    const acquired = await enteredPromise;
    if (!acquired) await task.catch(() => {});
    if (acquired && (!alive || generation !== lifecycleGeneration)) {
      releaseLock(generation);
      await task.catch(() => {});
      return false;
    }
    return acquired;
  }

  let raw = null;
  let decoded = null;
  if (storageReadable) {
    try {
      raw = getRaw();
      if (raw !== null) decoded = decodeWorkspaceRecord(raw);
    } catch (error) {
      writesEnabled = false;
      setStatus("error", `${error.message} Existing local data was left untouched.`);
    }
  } else {
    writesEnabled = false;
    setStatus("session", "Local storage is unavailable; files remain in this browser session.");
  }
  let owner = false;
  if (writesEnabled) {
    owner = await acquireLock();
    if (!owner) {
      writesEnabled = false;
      if (lockFailure) setStatus("session", `Local saving is unavailable: ${lockFailure?.message || "Web Locks failed"}; changes stay in this session.`);
      else if (state.kind !== "error") setStatus("session", "Another tab owns local saving; this tab can restore files but changes stay in this session.");
    } else {
      try {
        decoded = null;
        raw = null;
        raw = getRaw();
        decoded = raw === null ? null : decodeWorkspaceRecord(raw);
      } catch (error) {
        writesEnabled = false;
        setStatus("error", `${error.message} Existing local data was left untouched.`);
      }
    }
  } else if (state.kind !== "error") {
    if (!locksAvailable && storageReadable) setStatus("session", "This browser does not support cross-tab locks; files remain in this session.");
    else if (!storageWritable && storageReadable) setStatus("session", "Local storage is read-only; saved files can be restored but changes stay in this session.");
  }

  try {
    const rootStat = exists(FS, WORKSPACE_ROOT);
    if (rootStat && modeKind(FS, rootStat) !== "directory") throw new Error("Workspace root conflicts with a non-directory.");
    if (!rootStat) FS.mkdir(WORKSPACE_ROOT);
    if (decoded) {
      preflightRestore(FS, decoded);
      busy = true;
      try { restoreFS(FS, decoded); } finally { busy = false; }
      lastAcceptedRaw = raw;
    } else {
      lastAcceptedRaw = raw;
    }
    FS.chdir(WORKSPACE_ROOT);
  } catch (error) {
    writesEnabled = false;
    setStatus("conflict", `Workspace files could not be restored safely: ${error.message}`);
    releaseLock();
  }

  function disableForChange() {
    writesEnabled = false;
    setStatus("conflict", "Local files changed in another tab. Saving is disabled to protect both copies.");
    releaseLock();
  }

  function flush() {
    if (!alive || !writesEnabled || !lockHeld || busy) return false;
    let workspace;
    let next;
    let current;
    busy = true;
    try {
      workspace = snapshotFS(FS);
      next = encodeWorkspaceRecord(workspace);
      current = getRaw();
    } catch (error) {
      writesEnabled = false;
      setStatus("error", `Local saving stopped: ${error.message}`);
      releaseLock();
      return false;
    } finally {
      busy = false;
    }
    if (current !== lastAcceptedRaw) { disableForChange(); return false; }
    if (current === next) {
      savedStatus();
      return true;
    }
    try {
      storage.setItem(WORKSPACE_STORAGE_KEY, next);
      lastAcceptedRaw = next;
      savedStatus();
      return true;
    } catch (error) {
      writesEnabled = false;
      setStatus("error", `Local storage could not save workspace files (storage may be full): ${error?.message || "write failed"}`);
      releaseLock();
      return false;
    }
  }

  function queueFlush() {
    if (!alive || !writesEnabled || busy || queued) return;
    queued = true;
    queueMicrotask(() => { queued = false; if (alive) flush(); });
  }

  function scheduleFor(operation, args) {
    const paths = operation === "close"
      ? [args[0]?.path || (args[0]?.node?.name ? FS.getPath?.(args[0].node) : "")]
      : args.filter(value => typeof value === "string");
    if (paths.some(path => workspacePath(FS, path))) queueFlush();
    if (operation === "close" && writableStream(args[0])) warnOutsideWorkspace(paths[0]);
    else if (operation === "rename" && paths.length > 1) warnOutsideWorkspace(paths[1]);
  }

  for (const name of ["close", "rename", "unlink", "mkdir", "rmdir", "writeFile", "truncate", "symlink"]) {
    const method = FS[name];
    if (typeof method !== "function") continue;
    const wrapper = function (...args) {
      const result = method.apply(this, args);
      if (!busy) scheduleFor(name, args);
      return result;
    };
    original.set(name, { method, wrapper });
    FS[name] = wrapper;
  }

  const onStorage = event => {
    if (!alive || (event?.key !== WORKSPACE_STORAGE_KEY && event?.key !== null) || event.newValue === lastAcceptedRaw) return;
    disableForChange();
  };
  eventTarget?.addEventListener?.("storage", onStorage);

  if (owner && writesEnabled && raw === null) flush();
  else if (owner && writesEnabled && decoded) setStatus("persistent", "Saved workspace files are stored on this device.");
  else if (!state || state.kind === "session") {
    if (!storageReadable) setStatus("session", "Local storage is unavailable; files remain in this browser session.");
  }

  const controller = {
    flush,
    suspend() {
      const saved = flush();
      lifecycleGeneration++;
      resumePromise = null;
      releaseLock();
      if (saved) setStatus("session", outsideWorkspaceSaved
        ? "Files saved outside /workspace stay in this browser session; local saving is paused."
        : "Local saving is paused until this workspace resumes.");
      return saved;
    },
    async resume() {
      if (resumePromise) return resumePromise;
      const generation = lifecycleGeneration;
      const attempt = (async () => {
        if (!alive || lockHeld || !writesEnabled || !storageReadable || !storageWritable || !locksAvailable) return false;
        if (activeLockTask) await activeLockTask.catch(() => {});
        if (!alive || generation !== lifecycleGeneration) return false;
        const acquired = await acquireLock(generation);
        if (!alive || generation !== lifecycleGeneration) {
          releaseLock(generation);
          return false;
        }
        if (!acquired) {
          writesEnabled = false;
          if (lockFailure) setStatus("session", `Local saving is unavailable: ${lockFailure?.message || "Web Locks failed"}; changes stay in this session.`);
          else setStatus("session", "Another tab owns local saving; changes stay in this session.");
          return false;
        }
        let current;
        try { current = getRaw(); } catch (error) {
          writesEnabled = false;
          setStatus("error", error.message);
          releaseLock();
          return false;
        }
        if (current !== lastAcceptedRaw) { disableForChange(); return false; }
        savedStatus();
        return true;
      })();
      resumePromise = attempt;
      try { return await attempt; }
      finally { if (resumePromise === attempt) resumePromise = null; }
    },
    dispose() {
      if (!alive) return false;
      const saved = flush();
      lifecycleGeneration++;
      resumePromise = null;
      alive = false;
      eventTarget?.removeEventListener?.("storage", onStorage);
      for (const [name, { method, wrapper }] of original) if (FS[name] === wrapper) FS[name] = method;
      releaseLock();
      return saved;
    },
    get status() { return state; },
  };
  return controller;
}
