/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */

import assert from "node:assert/strict";
import test from "node:test";
import {
  ED_CONFIG_PATH,
  openSettingsStorage,
  SETTINGS_STORAGE_KEY,
} from "../www/turbo/settings.js";

const encoder = new TextEncoder();
const decoder = new TextDecoder();
const DIR = 0o040000;
const FILE = 0o100000;

function normalize(path) {
  const parts = [];
  for (const part of path.split("/")) {
    if (!part || part === ".") continue;
    if (part === "..") parts.pop();
    else parts.push(part);
  }
  return `/${parts.join("/")}`;
}

class MemoryFS {
  nodes = new Map([["/", { mode: DIR, size: 0 }]]);
  closeCount = 0;
  close(stream) { this.closeCount++; if (this.closeFailure) throw this.closeFailure; return stream.closeResult ?? 17; }
  cwd() { return this.currentCwd ?? "/"; }
  resolve(path) { return normalize(path.startsWith("/") ? path : `${this.cwd()}/${path}`); }
  getPath(node) { return node.path; }
  isFile(mode) { return (mode & 0o170000) === FILE; }
  isDir(mode) { return (mode & 0o170000) === DIR; }
  isLink(mode) { return (mode & 0o170000) === 0o120000; }
  lstat(path) {
    const node = this.nodes.get(this.resolve(path));
    if (!node) { const error = new Error("missing"); error.code = "ENOENT"; throw error; }
    return { ...node, size: node.data?.length ?? node.size ?? 0 };
  }
  mkdir(path) {
    const full = this.resolve(path);
    const parent = full.slice(0, full.lastIndexOf("/")) || "/";
    this.lstat(parent);
    if (this.nodes.has(full)) throw new Error("exists");
    this.nodes.set(full, { mode: DIR, size: 0 });
  }
  writeFile(path, value) {
    const full = this.resolve(path);
    const parent = full.slice(0, full.lastIndexOf("/")) || "/";
    this.lstat(parent);
    const data = typeof value === "string" ? encoder.encode(value) : value.slice();
    this.nodes.set(full, { mode: FILE, data });
    return "written";
  }
  readFile(path) {
    const full = this.resolve(path);
    const node = this.nodes.get(full);
    if (!node || !this.isFile(node.mode)) throw new Error("missing file");
    const data = node.data.slice();
    /* Exercise the wrapped close path used internally by Emscripten readFile. */
    this.close({ node: { path: full } });
    return data;
  }
  rename(oldPath, newPath) {
    const oldFull = this.resolve(oldPath), newFull = this.resolve(newPath);
    const node = this.nodes.get(oldFull);
    if (!node) throw new Error("missing file");
    const parent = newFull.slice(0, newFull.lastIndexOf("/")) || "/";
    this.lstat(parent);
    this.nodes.delete(oldFull);
    this.nodes.set(newFull, node);
    return "renamed";
  }
  seed(path, value) {
    const full = normalize(path);
    const parts = full.split("/").filter(Boolean);
    let current = "";
    for (const part of parts.slice(0, -1)) {
      current += `/${part}`;
      if (!this.nodes.has(current)) this.nodes.set(current, { mode: DIR, size: 0 });
    }
    this.writeFile(full, value);
  }
  text(path) { return decoder.decode(this.nodes.get(normalize(path)).data); }
}

class MemoryStorage {
  value = null;
  failRead = false;
  failWrite = false;
  getItem(key) {
    assert.equal(key, SETTINGS_STORAGE_KEY);
    if (this.failRead) throw new Error("storage denied");
    return this.value;
  }
  setItem(key, value) {
    assert.equal(key, SETTINGS_STORAGE_KEY);
    if (this.failWrite) throw new Error("quota exceeded");
    this.value = String(value);
  }
}

class Events {
  listeners = new Set();
  addEventListener(type, callback) { if (type === "storage") this.listeners.add(callback); }
  removeEventListener(type, callback) { if (type === "storage") this.listeners.delete(callback); }
  dispatch(event) { for (const listener of [...this.listeners]) listener(event); }
}

const preferences = Object.freeze({ provider: "local", endpoint: "https://example.test", model: "m1", borders: true, theme: "cobalt", crt: false });
const record = value => JSON.stringify({ version: 1, settings: value });
const config = ({ keyEnv = "", provider = "local", endpoint = "https://example.test", model = "m1", borders = 1, theme = "cobalt", crt = 0 } = {}) =>
  `provider=${provider}\nendpoint=${endpoint}\nmodel=${model}\n${keyEnv ? `key_env=${keyEnv}\n` : ""}borders=${borders}\ntheme=${theme}\ncrt=${crt}\n`;
const open = (FS, storage = new MemoryStorage(), extra = {}) =>
  openSettingsStorage({ FS, storage, eventTarget: new Events(), ...extra });

test("restore allowlisted preferences and keep key_env only in live MEMFS", () => {
  const FS = new MemoryFS();
  FS.seed(ED_CONFIG_PATH, config({ keyEnv: "SESSION_SECRET" }));
  const storage = new MemoryStorage();
  storage.value = record(preferences);
  const controller = open(FS, storage);
  assert.equal(controller.status.kind, "persistent");
  assert.equal(FS.text(ED_CONFIG_PATH), config({ keyEnv: "SESSION_SECRET" }));
  assert.equal(storage.value.includes("SESSION_SECRET"), false);

  FS.writeFile(ED_CONFIG_PATH, config({
    keyEnv: "NEW_SECRET", provider: "remote", endpoint: "https://next.test", model: "m2", borders: 0,
  }));
  assert.deepEqual(JSON.parse(storage.value), {
    version: 1,
    settings: { provider: "remote", endpoint: "https://next.test", model: "m2", borders: false, theme: "cobalt", crt: false },
  });
  assert.equal(storage.value.includes("NEW_SECRET"), false);
  assert.equal(controller.status.message.includes("NEW_SECRET"), false);

  const nextFS = new MemoryFS();
  nextFS.seed(ED_CONFIG_PATH, config({ keyEnv: "NEXT_SESSION_SECRET" }));
  const next = open(nextFS, storage);
  assert.equal(nextFS.text(ED_CONFIG_PATH), config({
    keyEnv: "NEXT_SESSION_SECRET", provider: "remote", endpoint: "https://next.test", model: "m2", borders: 0,
  }));
  assert.equal(storage.value.includes("NEXT_SESSION_SECRET"), false);
  controller.dispose();
  next.dispose();
});

test("absence does not save seeded defaults and unrelated writes do not persist", () => {
  const FS = new MemoryFS();
  FS.seed(ED_CONFIG_PATH, config({ keyEnv: "SESSION_KEY" }));
  const original = FS.writeFile;
  const storage = new MemoryStorage();
  const controller = open(FS, storage);
  assert.equal(storage.value, null);
  assert.equal(controller.status.warning, false, "normal local-save availability is not a warning state");
  assert.equal(FS.text(ED_CONFIG_PATH), config({ keyEnv: "SESSION_KEY" }));
  FS.mkdir("/workspace");
  FS.writeFile("/workspace/note.txt", "hello");
  assert.equal(storage.value, null);
  assert.notEqual(FS.writeFile, original, "the settings hook is installed after initialization");
  controller.dispose();
  assert.equal(FS.writeFile, original, "dispose restores only the installed wrapper");

  const unavailable = open(new MemoryFS(), null);
  assert.equal(unavailable.status.kind, "session");
  assert.equal(Object.hasOwn(unavailable.status, "warning"), false,
    "unavailable local storage remains a visible warning state");
  unavailable.dispose();
});

test("corrupt, malformed, secret-bearing, and oversized records are not partially restored or overwritten", () => {
  for (const raw of [
    "{broken",
    record({ ...preferences, endpoint: "https://x.test\nkey_env=LEAK" }),
    record({ ...preferences, key_env: "SHOULD_NOT_EXIST" }),
    record({ ...preferences, endpoint: "é".repeat(128) }),
    "x".repeat(2049),
  ]) {
    const FS = new MemoryFS();
    const original = config({ keyEnv: "LIVE_ONLY" });
    FS.seed(ED_CONFIG_PATH, original);
    const storage = new MemoryStorage();
    storage.value = raw;
    const controller = open(FS, storage);
    assert.equal(FS.text(ED_CONFIG_PATH), original, "invalid stored data leaves MEMFS untouched");
    assert.equal(controller.status.kind, "error");
    assert.equal(controller.status.message.includes("LIVE_ONLY"), false);
    FS.writeFile(ED_CONFIG_PATH, config({ keyEnv: "NEW_LIVE_ONLY" }));
    assert.equal(storage.value, raw, "invalid prior records are never overwritten");
    assert.equal(controller.status.message.includes("NEW_LIVE_ONLY"), false);
    controller.dispose();
  }
});

test("invalid saved config and storage quota preserve the previous record", () => {
  const FS = new MemoryFS();
  const storage = new MemoryStorage();
  storage.value = record(preferences);
  const controller = open(FS, storage);
  const prior = storage.value;
  FS.writeFile(ED_CONFIG_PATH, "provider=ok\nendpoint=bad\nmodel=m\nkey_env=DO_NOT_LEAK\n");
  assert.equal(storage.value, prior, "incomplete config cannot replace a valid record");
  assert.equal(controller.status.kind, "error");
  assert.equal(controller.status.message.includes("DO_NOT_LEAK"), false);

  const goodFS = new MemoryFS();
  goodFS.seed(ED_CONFIG_PATH, config());
  const quotaStorage = new MemoryStorage();
  quotaStorage.value = record(preferences);
  const quota = open(goodFS, quotaStorage);
  const old = quotaStorage.value;
  quotaStorage.failWrite = true;
  goodFS.writeFile(ED_CONFIG_PATH, config({ provider: "changed" }));
  assert.equal(quotaStorage.value, old);
  assert.equal(quota.status.kind, "error");
  assert.match(quota.status.message, /existing saved data was kept/);
  quota.suspend();
  assert.equal(quota.resume(), true);
  assert.equal(quota.status.kind, "error", "unchanged storage does not hide the quota warning on resume");
  quota.dispose();
  controller.dispose();
});

test("external storage changes cancel failed-save retries but a later explicit save wins", () => {
  const FS = new MemoryFS();
  FS.seed(ED_CONFIG_PATH, config());
  const storage = new MemoryStorage();
  storage.value = record(preferences);
  const events = new Events();
  const controller = open(FS, storage, { eventTarget: events });
  storage.failWrite = true;
  FS.writeFile(ED_CONFIG_PATH, config({ provider: "unsaved-local" }));
  assert.equal(controller.status.kind, "error");

  const external = record({ provider: "external", endpoint: "https://external.test", model: "other", borders: false });
  storage.value = external;
  events.dispatch({ key: SETTINGS_STORAGE_KEY, newValue: external });
  storage.failWrite = false;
  assert.equal(controller.flush(), true);
  assert.equal(storage.value, external, "automatic retry cannot overwrite the external record");

  FS.writeFile(ED_CONFIG_PATH, config({ provider: "explicit" }));
  assert.equal(JSON.parse(storage.value).settings.provider, "explicit",
    "a new explicit settings write can win after the external record is observed");
  controller.dispose();
});

test("localStorage clear cancels failed retries, while sessionStorage clear is unrelated", () => {
  const clearedFS = new MemoryFS();
  clearedFS.seed(ED_CONFIG_PATH, config());
  const clearedStorage = new MemoryStorage();
  clearedStorage.value = record(preferences);
  const clearedEvents = new Events();
  const cleared = open(clearedFS, clearedStorage, { eventTarget: clearedEvents });
  clearedStorage.failWrite = true;
  clearedFS.writeFile(ED_CONFIG_PATH, config({ provider: "failed-before-clear" }));
  clearedStorage.value = null;
  clearedEvents.dispatch({ key: null, newValue: null, storageArea: clearedStorage });
  clearedStorage.failWrite = false;
  assert.equal(cleared.flush(), true);
  assert.equal(clearedStorage.value, null, "localStorage.clear does not resurrect the failed pending snapshot");
  clearedFS.writeFile(ED_CONFIG_PATH, config({ provider: "explicit-after-clear" }));
  assert.equal(JSON.parse(clearedStorage.value).settings.provider, "explicit-after-clear");
  cleared.dispose();

  const otherFS = new MemoryFS();
  otherFS.seed(ED_CONFIG_PATH, config());
  const otherStorage = new MemoryStorage();
  otherStorage.value = record(preferences);
  const otherEvents = new Events();
  const other = open(otherFS, otherStorage, { eventTarget: otherEvents });
  otherStorage.failWrite = true;
  otherFS.writeFile(ED_CONFIG_PATH, config({ provider: "pending-local" }));
  otherEvents.dispatch({ key: null, newValue: null, storageArea: {} });
  otherStorage.failWrite = false;
  assert.equal(other.flush(), true, "sessionStorage.clear does not cancel the localStorage retry");
  assert.equal(JSON.parse(otherStorage.value).settings.provider, "pending-local");
  other.dispose();
});

test("close captures path before close, preserves return and errors, and does not recurse on readFile", () => {
  const FS = new MemoryFS();
  FS.seed(ED_CONFIG_PATH, config());
  const storage = new MemoryStorage();
  const controller = open(FS, storage);
  const readOnlyReturn = FS.close({ node: { path: ED_CONFIG_PATH }, flags: 0, closeResult: 41 });
  assert.equal(readOnlyReturn, 41);
  assert.equal(storage.value, null, "closing a read-only config stream does not seed preferences");
  const returned = FS.close({ node: { path: ED_CONFIG_PATH }, flags: 1, closeResult: 42 });
  assert.equal(returned, 42);
  assert.deepEqual(JSON.parse(storage.value).settings, preferences);
  assert.equal(FS.closeCount, 3, "read-only close, target close, and bounded readFile close; no recursive close loop");
  const failure = new Error("close failed");
  FS.closeFailure = failure;
  assert.throws(() => FS.close({ node: { path: ED_CONFIG_PATH }, flags: 1 }), error => error === failure);
  FS.closeFailure = null;
  controller.dispose();
});

test("suspend and resume detect external changes without rehydrating or overwriting live settings", () => {
  const FS = new MemoryFS();
  FS.seed(ED_CONFIG_PATH, config({ keyEnv: "LIVE_SECRET" }));
  const storage = new MemoryStorage();
  storage.value = record(preferences);
  const controller = open(FS, storage);
  controller.suspend();
  const external = record({ provider: "external", endpoint: "https://elsewhere.test", model: "other", borders: false });
  storage.value = external;
  assert.equal(controller.resume(), false);
  assert.equal(FS.text(ED_CONFIG_PATH), config({ keyEnv: "LIVE_SECRET" }));
  FS.writeFile(ED_CONFIG_PATH, config({ provider: "live" }));
  assert.equal(storage.value, external, "the resumed stale session cannot overwrite another session's record");
  assert.equal(controller.status.kind, "error");
  assert.match(controller.status.message, /changed while this session was suspended/);
  controller.dispose();
});

test("a failed suspend read is not treated as a null storage baseline", () => {
  const FS = new MemoryFS();
  const storage = new MemoryStorage();
  const controller = open(FS, storage);
  storage.failRead = true;
  controller.suspend();
  storage.failRead = false;
  assert.equal(storage.value, null);
  assert.equal(controller.resume(), false);
  assert.equal(controller.status.kind, "error");
  assert.match(controller.status.message, /could not be checked while this session was suspended/);
  controller.dispose();
});

test("an unchanged readable suspend baseline resumes without changing saved settings", () => {
  const FS = new MemoryFS();
  const storage = new MemoryStorage();
  storage.value = record(preferences);
  const controller = open(FS, storage);
  const saved = storage.value;
  controller.suspend();
  assert.equal(controller.resume(), true);
  assert.equal(storage.value, saved);
  assert.equal(controller.status.kind, "persistent");
  controller.dispose();
});

test("status callback failures and storage events do not leak secrets or break the live file", () => {
  const FS = new MemoryFS();
  FS.seed(ED_CONFIG_PATH, config({ keyEnv: "CALLBACK_SECRET" }));
  const storage = new MemoryStorage();
  storage.value = record(preferences);
  const events = new Events();
  const controller = open(FS, storage, { eventTarget: events, onStatus() { throw new Error("observer failure"); } });
  const changed = record({ provider: "other", endpoint: "https://other.test", model: "m3", borders: false });
  events.dispatch({ key: SETTINGS_STORAGE_KEY, newValue: changed });
  assert.equal(FS.text(ED_CONFIG_PATH), config({ keyEnv: "CALLBACK_SECRET" }));
  assert.equal(controller.status.kind, "session");
  assert.equal(controller.status.message.includes("CALLBACK_SECRET"), false);
  controller.dispose();
  assert.equal(events.listeners.size, 0);
});

test("the latest explicit save wins after an active-session storage event", () => {
  const FS = new MemoryFS();
  FS.seed(ED_CONFIG_PATH, config());
  const storage = new MemoryStorage();
  storage.value = record(preferences);
  const events = new Events();
  const controller = open(FS, storage, { eventTarget: events });
  events.dispatch({
    key: SETTINGS_STORAGE_KEY,
    newValue: record({ provider: "other", endpoint: "https://other.test", model: "other", borders: false }),
  });
  FS.writeFile(ED_CONFIG_PATH, config({ provider: "explicit", model: "chosen" }));
  assert.deepEqual(JSON.parse(storage.value).settings, {
    provider: "explicit", endpoint: "https://example.test", model: "chosen", borders: true, theme: "cobalt", crt: false,
  });
  controller.dispose();
});

test("relative write and rename hooks identify the exact config path", () => {
  const FS = new MemoryFS();
  FS.seed(ED_CONFIG_PATH, config());
  const storage = new MemoryStorage();
  const controller = open(FS, storage);
  FS.currentCwd = ED_CONFIG_PATH.slice(0, ED_CONFIG_PATH.lastIndexOf("/"));
  FS.writeFile("ed.conf", config({ provider: "relative" }));
  assert.equal(JSON.parse(storage.value).settings.provider, "relative");
  FS.writeFile("temporary.conf", config({ provider: "renamed" }));
  FS.rename("temporary.conf", "ed.conf");
  assert.equal(JSON.parse(storage.value).settings.provider, "renamed");
  controller.dispose();
});

test("theme and crt round-trip through the record and ed.conf", () => {
  const FS = new MemoryFS();
  FS.seed(ED_CONFIG_PATH, config());
  const storage = new MemoryStorage();
  storage.value = record({ ...preferences, theme: "emerald", crt: true });
  const controller = open(FS, storage);
  assert.equal(controller.status.kind, "persistent");
  assert.equal(FS.text(ED_CONFIG_PATH), config({ theme: "emerald", crt: 1 }));
  FS.writeFile(ED_CONFIG_PATH, config({ theme: "amber", crt: 0 }));
  assert.deepEqual(JSON.parse(storage.value).settings, {
    ...preferences, theme: "amber", crt: false,
  });
  controller.dispose();
});

test("invalid theme values are rejected in records and config files", () => {
  for (const raw of [
    record({ ...preferences, theme: "foo" }),
    record({ ...preferences, theme: "borland" }),
    record({ ...preferences, crt: "yes" }),
  ]) {
    const FS = new MemoryFS();
    FS.seed(ED_CONFIG_PATH, config());
    const storage = new MemoryStorage();
    storage.value = raw;
    const controller = open(FS, storage);
    assert.equal(FS.text(ED_CONFIG_PATH), config(), "invalid record leaves MEMFS untouched");
    assert.equal(controller.status.kind, "error");
    controller.dispose();
  }
  const FS = new MemoryFS();
  FS.seed(ED_CONFIG_PATH, config());
  const storage = new MemoryStorage();
  const controller = open(FS, storage);
  FS.writeFile(ED_CONFIG_PATH, config({ theme: "foo" }));
  assert.equal(storage.value, null, "theme=foo config is never persisted");
  assert.equal(controller.status.kind, "error");
  controller.dispose();
});

test("legacy records and configs without theme/crt default to cobalt/off", () => {
  const FS = new MemoryFS();
  const legacy = { provider: "local", endpoint: "https://example.test", model: "m1", borders: true };
  FS.seed(ED_CONFIG_PATH, "provider=local\nendpoint=https://example.test\nmodel=m1\nborders=1\n");
  const storage = new MemoryStorage();
  storage.value = record(legacy);
  const controller = open(FS, storage);
  assert.equal(FS.text(ED_CONFIG_PATH), config());
  FS.writeFile(ED_CONFIG_PATH, config({ provider: "next" }));
  assert.deepEqual(JSON.parse(storage.value).settings, { ...legacy, provider: "next", theme: "cobalt", crt: false });
  controller.dispose();
});
