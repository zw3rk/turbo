/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */

export const SETTINGS_STORAGE_KEY = "timui.turbo-c.settings.v1";
export const ED_CONFIG_PATH = "/home/web_user/.config/timui/ed.conf";

const MAX_RECORD_CHARS = 2048;
const MAX_CONFIG_BYTES = 4096;
const PARENT_DIRS = ["/home", "/home/web_user", "/home/web_user/.config", "/home/web_user/.config/timui"];
const FIELDS = Object.freeze(["provider", "endpoint", "model", "borders", "theme", "crt"]);
const THEMES = Object.freeze(["cobalt", "amber", "emerald"]);
const encoder = new TextEncoder();
const decoder = new TextDecoder("utf-8", { fatal: true });

function defaultStorage() {
  try { return globalThis.localStorage; } catch { return null; }
}

function defaultEventTarget() {
  try { return globalThis.window; } catch { return null; }
}

function emitStatus(callback, value) {
  try { callback({ ...value }); } catch { /* Status observers cannot break persistence. */ }
}

function utf8Length(value) {
  return encoder.encode(value).length;
}

function validString(value, maxBytes) {
  if (typeof value !== "string" || utf8Length(value) > maxBytes) return false;
  for (const scalar of value) {
    const cp = scalar.codePointAt(0);
    if (cp < 0x20 || (cp >= 0x7f && cp <= 0x9f) ||
        (cp >= 0xd800 && cp <= 0xdfff) || cp > 0x10ffff) return false;
  }
  return true;
}

function validateSettings(value) {
  /* theme/crt are optional in older records and default to cobalt/off;
   * when present they must be a known scheme and a boolean. */
  if (!value || typeof value !== "object" || Array.isArray(value) ||
      Object.keys(value).some(key => !FIELDS.includes(key)) ||
      !["provider", "endpoint", "model", "borders"].every(key => Object.hasOwn(value, key)) ||
      !validString(value.provider, 31) || !validString(value.endpoint, 255) ||
      !validString(value.model, 127) || typeof value.borders !== "boolean" ||
      (Object.hasOwn(value, "theme") && !THEMES.includes(value.theme)) ||
      (Object.hasOwn(value, "crt") && typeof value.crt !== "boolean")) {
    throw new Error("Saved Ed preferences have an invalid format.");
  }
  return {
    provider: value.provider,
    endpoint: value.endpoint,
    model: value.model,
    borders: value.borders,
    theme: Object.hasOwn(value, "theme") ? value.theme : "cobalt",
    crt: Object.hasOwn(value, "crt") ? value.crt : false,
  };
}

function decodeRecord(raw) {
  if (typeof raw !== "string" || raw.length > MAX_RECORD_CHARS) {
    throw new Error("Saved Ed preferences exceed the size limit.");
  }
  let record;
  try { record = JSON.parse(raw); }
  catch { throw new Error("Saved Ed preferences are not valid JSON."); }
  if (!record || typeof record !== "object" || Array.isArray(record) ||
      Object.keys(record).length !== 2 || Object.keys(record).some(key => !["version", "settings"].includes(key)) ||
      record.version !== 1) {
    throw new Error("Saved Ed preferences use an unsupported format.");
  }
  return validateSettings(record.settings);
}

function encodeRecord(settings) {
  return JSON.stringify({ version: 1, settings: validateSettings(settings) });
}

function pathOf(FS, stream) {
  try {
    if (stream?.node && typeof FS.getPath === "function") return FS.getPath(stream.node);
    if (typeof stream?.path === "string") return stream.path;
  } catch { /* A stream without a usable path is not the settings file. */ }
  return null;
}

function normalizePath(FS, path) {
  if (typeof path !== "string" || !path) return null;
  let cwd = "/";
  try {
    cwd = typeof FS.cwd === "function" ? FS.cwd() : (typeof FS.cwd === "string" ? FS.cwd : "/");
  } catch { /* Use root if the virtual cwd is unavailable. */ }
  const parts = (path.startsWith("/") ? path : `${cwd}/${path}`).split("/");
  const normalized = [];
  for (const part of parts) {
    if (!part || part === ".") continue;
    if (part === "..") normalized.pop();
    else normalized.push(part);
  }
  return `/${normalized.join("/")}`;
}

function isMissing(error) {
  return error?.code === "ENOENT" || error?.errno === 44;
}

function fileKind(FS, stat) {
  if (!stat) return "missing";
  if (FS.isLink?.(stat.mode) || (stat.mode & 0o170000) === 0o120000) return "link";
  if (FS.isDir?.(stat.mode) || (stat.mode & 0o170000) === 0o040000) return "directory";
  if (FS.isFile?.(stat.mode) || (stat.mode & 0o170000) === 0o100000) return "file";
  return "other";
}

function lstatOrNull(FS, path) {
  try { return FS.lstat(path); }
  catch (error) { if (isMissing(error)) return null; throw error; }
}

function readText(FS, path) {
  const stat = FS.lstat(path);
  if (fileKind(FS, stat) !== "file" || !Number.isSafeInteger(stat.size) || stat.size < 0 || stat.size > MAX_CONFIG_BYTES) {
    throw new Error("Ed preferences file is not a bounded regular file.");
  }
  const data = FS.readFile(path);
  let text;
  try {
    if (typeof data === "string") text = data;
    else if (data instanceof Uint8Array && data.byteLength <= MAX_CONFIG_BYTES) text = decoder.decode(data);
    else throw new Error();
  } catch { throw new Error("Ed preferences file is not valid bounded UTF-8."); }
  if (utf8Length(text) > MAX_CONFIG_BYTES || utf8Length(text) !== stat.size) {
    throw new Error("Ed preferences file changed while it was read.");
  }
  return text;
}

function parseConfig(raw) {
  if (utf8Length(raw) > MAX_CONFIG_BYTES) throw new Error("Ed preferences file exceeds the size limit.");
  const values = Object.create(null);
  for (const line of raw.split("\n")) {
    const trimmed = line.endsWith("\r") ? line.slice(0, -1) : line;
    for (const key of FIELDS) {
      const prefix = `${key}=`;
      if (!trimmed.startsWith(prefix)) continue;
      if (Object.hasOwn(values, key)) throw new Error("Ed preferences file has duplicate fields.");
      values[key] = trimmed.slice(prefix.length);
    }
  }
  if (!["provider", "endpoint", "model", "borders"].every(key => Object.hasOwn(values, key))) throw new Error("Ed preferences file is incomplete.");
  if (values.borders !== "0" && values.borders !== "1" && values.borders !== "true" && values.borders !== "false") {
    throw new Error("Ed preferences file has an invalid borders setting.");
  }
  if (Object.hasOwn(values, "theme") && !THEMES.includes(values.theme)) {
    throw new Error("Ed preferences file has an invalid theme setting.");
  }
  if (Object.hasOwn(values, "crt") && values.crt !== "0" && values.crt !== "1" && values.crt !== "true" && values.crt !== "false") {
    throw new Error("Ed preferences file has an invalid crt setting.");
  }
  return validateSettings({
    ...values,
    borders: values.borders === "1" || values.borders === "true",
    crt: values.crt === "1" || values.crt === "true",
  });
}

function sessionKeyEnv(FS) {
  const stat = lstatOrNull(FS, ED_CONFIG_PATH);
  if (!stat) return null;
  if (fileKind(FS, stat) !== "file") throw new Error("Ed preferences path is not a regular file.");
  const text = readText(FS, ED_CONFIG_PATH);
  const lines = text.split("\n");
  const matches = lines.filter(line => line.startsWith("key_env="));
  return matches.length ? matches.at(-1).replace(/\r$/, "").slice(8) : null;
}

function renderConfig(settings, keyEnv) {
  const lines = [
    `provider=${settings.provider}`,
    `endpoint=${settings.endpoint}`,
    `model=${settings.model}`,
  ];
  if (typeof keyEnv === "string") lines.push(`key_env=${keyEnv}`);
  lines.push(`borders=${settings.borders ? 1 : 0}`);
  lines.push(`theme=${settings.theme}`);
  lines.push(`crt=${settings.crt ? 1 : 0}`);
  return `${lines.join("\n")}\n`;
}

function ensureConfigParents(FS) {
  for (const path of PARENT_DIRS) {
    const stat = lstatOrNull(FS, path);
    if (!stat) FS.mkdir(path);
    else if (fileKind(FS, stat) !== "directory") throw new Error("Ed preferences path is not a regular directory.");
  }
}

function defaultStatus(storageAvailable) {
  return storageAvailable
    ? { kind: "session", message: "Ed preferences will be saved on this device after you save them.", warning: false }
    : { kind: "session", message: "Ed preferences stay in this session because local storage is unavailable." };
}

export function openSettingsStorage({
  FS, onStatus = () => {}, storage = defaultStorage(), eventTarget = defaultEventTarget(),
} = {}) {
  if (!FS || typeof FS.readFile !== "function" || typeof FS.writeFile !== "function" ||
      typeof FS.close !== "function" || typeof FS.lstat !== "function") {
    throw new TypeError("A compatible Emscripten FS is required.");
  }
  let readable = false;
  let writable = false;
  try {
    readable = typeof storage?.getItem === "function";
    writable = typeof storage?.setItem === "function";
  } catch { /* Host storage accessors can throw. */ }
  let state = defaultStatus(readable && writable);
  let alive = true;
  let busy = false;
  let suspended = false;
  let dirty = false;
  let conflict = false;
  let storageBlocked = false;
  let suspendRaw = null;
  let suspendBaselineValid = false;
  let reading = false;
  let wrappers = null;
  const removers = [];

  const setStatus = next => {
    state = next;
    emitStatus(onStatus, state);
  };

  function storageGet() {
    if (!readable) return null;
    try { return storage.getItem(SETTINGS_STORAGE_KEY); }
    catch { throw new Error("Local settings storage could not be read."); }
  }

  function storageSet(raw) {
    if (!writable) throw new Error("Local settings storage is unavailable.");
    try { storage.setItem(SETTINGS_STORAGE_KEY, raw); }
    catch { throw new Error("Local settings could not be saved; existing saved data was kept."); }
  }

  function notifyError(error, fallback = "Ed preferences could not be saved.") {
    setStatus({ kind: "error", message: error instanceof Error ? error.message : fallback });
  }

  function readCurrentSettings() {
    reading = true;
    try { return parseConfig(readText(FS, ED_CONFIG_PATH)); }
    finally { reading = false; }
  }

  function persistCurrent() {
    if (!alive) return false;
    if (conflict || suspended) return false;
    if (!dirty) return true;
    if (!readable || !writable) {
      setStatus({ kind: "session", message: "Ed preferences stay in this session because local storage is unavailable." });
      dirty = false;
      return false;
    }
    if (busy) return false;
    busy = true;
    try {
      const settings = readCurrentSettings();
      const raw = encodeRecord(settings);
      if (storageBlocked) return false;
      storageSet(raw);
      dirty = false;
      setStatus({ kind: "persistent", message: "Ed preferences are saved on this device." });
      return true;
    } catch (error) {
      notifyError(error);
      return false;
    } finally { busy = false; }
  }

  function markSavedPath(path) {
    if (!alive || reading || busy || normalizePath(FS, path) !== ED_CONFIG_PATH) return;
    dirty = true;
    persistCurrent();
  }

  function onStorageEvent(event) {
    if (!alive || (event?.key !== SETTINGS_STORAGE_KEY && event?.key !== null) ||
        (event.storageArea && event.storageArea !== storage)) return;
    if (suspended) return;
    dirty = false;
    if (event.key === null) {
      storageBlocked = false;
      setStatus({ kind: "session", message: "Saved Ed preferences were cleared in another session; reload to use defaults." });
      return;
    }
    if (event.newValue !== null) {
      try { decodeRecord(event.newValue); }
      catch (error) {
        storageBlocked = true;
        notifyError(error);
        return;
      }
    }
    storageBlocked = false;
    setStatus({ kind: "session", message: "Another session saved Ed preferences; reload to use those values." });
  }

  function restoreInitial() {
    let raw;
    try { raw = storageGet(); }
    catch (error) { storageBlocked = true; notifyError(error); return; }
    if (raw === null) {
      setStatus(defaultStatus(readable && writable));
      return;
    }
    let settings;
    try { settings = decodeRecord(raw); }
    catch (error) { storageBlocked = true; notifyError(error); return; }
    try {
      const keyEnv = sessionKeyEnv(FS);
      ensureConfigParents(FS);
      const existing = lstatOrNull(FS, ED_CONFIG_PATH);
      if (existing && fileKind(FS, existing) !== "file") throw new Error("Ed preferences path is not a regular file.");
      FS.writeFile(ED_CONFIG_PATH, renderConfig(settings, keyEnv));
      setStatus({ kind: "persistent", message: "Saved Ed preferences were restored from this device." });
    } catch {
      setStatus({ kind: "error", message: "Saved Ed preferences could not be restored into this session." });
    }
  }

  restoreInitial();

  const originals = { close: FS.close, writeFile: FS.writeFile, rename: FS.rename };
  const closeWrapper = function (stream, ...args) {
    const path = pathOf(FS, stream);
    const result = originals.close.call(this, stream, ...args);
    const access = Number.isInteger(stream?.flags) ? stream.flags & 3 : 0;
    if (access !== 0) markSavedPath(path);
    return result;
  };
  const writeFileWrapper = function (path, ...args) {
    const result = originals.writeFile.call(this, path, ...args);
    markSavedPath(path);
    return result;
  };
  const renameWrapper = function (oldPath, newPath, ...args) {
    const result = originals.rename?.call(this, oldPath, newPath, ...args);
    markSavedPath(newPath);
    return result;
  };
  FS.close = closeWrapper;
  FS.writeFile = writeFileWrapper;
  if (typeof originals.rename === "function") FS.rename = renameWrapper;
  wrappers = { closeWrapper, writeFileWrapper, renameWrapper };

  if (eventTarget && typeof eventTarget.addEventListener === "function") {
    eventTarget.addEventListener("storage", onStorageEvent);
    removers.push(() => eventTarget.removeEventListener?.("storage", onStorageEvent));
  }

  return {
    flush: persistCurrent,
    suspend() {
      if (!alive || suspended) return;
      persistCurrent();
      suspended = true;
      suspendBaselineValid = false;
      try {
        suspendRaw = storageGet();
        suspendBaselineValid = readable;
      } catch (error) { notifyError(error); suspendRaw = null; }
    },
    resume() {
      if (!alive || !suspended) return !conflict;
      suspended = false;
      if (!suspendBaselineValid) {
        conflict = true;
        storageBlocked = true;
        setStatus({ kind: "error", message: "Saved Ed preferences could not be checked while this session was suspended; reload before saving." });
        return false;
      }
      let current;
      try { current = storageGet(); }
      catch (error) { notifyError(error); storageBlocked = true; conflict = true; return false; }
      if (current !== suspendRaw) {
        conflict = true;
        storageBlocked = true;
        setStatus({ kind: "error", message: "Saved Ed preferences changed while this session was suspended; reload to use them." });
        return false;
      }
      suspendBaselineValid = false;
      return true;
    },
    dispose() {
      if (!alive) return;
      persistCurrent();
      alive = false;
      for (const remove of removers.splice(0)) remove();
      if (FS.close === wrappers.closeWrapper) FS.close = originals.close;
      if (FS.writeFile === wrappers.writeFileWrapper) FS.writeFile = originals.writeFile;
      if (typeof originals.rename === "function" && FS.rename === wrappers.renameWrapper) FS.rename = originals.rename;
    },
    get status() { return { ...state }; },
  };
}
