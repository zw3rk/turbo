/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */

import assert from "node:assert/strict";
import test from "node:test";
import {
  WORKSPACE_ROOT, WORKSPACE_STORAGE_KEY, decodeWorkspaceRecord, openWorkspaceStorage,
} from "../../www/turbo/storage.js";

const DIR = 0o040755;
const FILE = 0o100644;

class FakeFS {
  nodes = new Map([[WORKSPACE_ROOT, { mode: DIR }]]);
  cwd = "/";
  lstat(path) {
    const node = this.nodes.get(path);
    if (!node) { const error = new Error("missing"); error.code = "ENOENT"; throw error; }
    return { mode: node.mode };
  }
  isDir(mode) { return (mode & 0o170000) === 0o040000; }
  isFile(mode) { return (mode & 0o170000) === 0o100000; }
  isLink(mode) { return (mode & 0o170000) === 0o120000; }
  readdir(path) {
    this.lstat(path);
    const prefix = `${path}/`;
    const names = new Set();
    for (const candidate of this.nodes.keys()) {
      if (!candidate.startsWith(prefix)) continue;
      const rest = candidate.slice(prefix.length);
      if (rest && !rest.includes("/")) names.add(rest);
    }
    return [".", "..", ...names];
  }
  readFile(path) { const node = this.nodes.get(path); if (!node || node.mode !== FILE) throw new Error("not file"); return node.data.slice(); }
  mkdir(path) { if (this.nodes.has(path)) throw new Error("exists"); this.nodes.set(path, { mode: DIR }); }
  writeFile(path, data) {
    const slash = path.lastIndexOf("/");
    if (!this.nodes.has(path.slice(0, slash))) throw new Error("missing parent");
    this.nodes.set(path, { mode: FILE, data: data instanceof Uint8Array ? data.slice() : new TextEncoder().encode(data) });
  }
  unlink(path) { if (!this.nodes.delete(path)) throw new Error("missing"); }
  rmdir(path) {
    const prefix = `${path}/`;
    if ([...this.nodes.keys()].some(candidate => candidate.startsWith(prefix))) throw new Error("not empty");
    if (!this.nodes.delete(path)) throw new Error("missing");
  }
  rename(from, to) { const node = this.nodes.get(from); if (!node) throw new Error("missing"); this.nodes.delete(from); this.nodes.set(to, node); }
  close(stream) { stream.closed = true; }
  truncate(path, size) { const node = this.nodes.get(path); node.data = node.data.slice(0, size); }
  chdir(path) { this.lstat(path); this.cwd = path; }
}

class MemoryStorage {
  values = new Map();
  quota = false;
  getItem(key) { return this.values.has(key) ? this.values.get(key) : null; }
  setItem(key, value) { if (this.quota) throw new Error("quota exceeded"); this.values.set(key, value); }
}

class MemoryLocks {
  held = false;
  async request(_name, _options, callback) {
    if (this.held) return callback(null);
    this.held = true;
    try { return await callback({ name: "lock" }); }
    finally { this.held = false; }
  }
}

class Events {
  listeners = new Map();
  addEventListener(type, listener) { this.listeners.set(type, listener); }
  removeEventListener(type, listener) { if (this.listeners.get(type) === listener) this.listeners.delete(type); }
  storage(event) { this.listeners.get("storage")?.(event); }
}

function seededFS() {
  const FS = new FakeFS();
  FS.writeFile(`${WORKSPACE_ROOT}/.timui-turbo-c-seeded`, new Uint8Array([1]));
  FS.mkdir(`${WORKSPACE_ROOT}/src`);
  FS.writeFile(`${WORKSPACE_ROOT}/src/main.c`, new Uint8Array([0, 255, 12]));
  return FS;
}

test("workspace snapshots preserve binary files and restore them on reopen", async () => {
  const storage = new MemoryStorage();
  const locks = new MemoryLocks();
  const FS = seededFS();
  const events = new Events();
  const controller = await openWorkspaceStorage({ FS, storage, lockManager: locks, eventTarget: events });
  assert.equal(controller.status.kind, "persistent");
  assert.equal(FS.cwd, WORKSPACE_ROOT);
  const record = storage.getItem(WORKSPACE_STORAGE_KEY);
  assert.ok(record.includes(".timui-turbo-c-seeded"));

  FS.writeFile(`${WORKSPACE_ROOT}/src/bytes.bin`, new Uint8Array([0, 10, 128, 255]));
  FS.writeFile(`${WORKSPACE_ROOT}/src/.save.tmp`, new Uint8Array([5, 6]));
  FS.close({ path: `${WORKSPACE_ROOT}/src/.save.tmp` });
  FS.rename(`${WORKSPACE_ROOT}/src/.save.tmp`, `${WORKSPACE_ROOT}/src/renamed.bin`);
  await Promise.resolve();
  const saved = storage.getItem(WORKSPACE_STORAGE_KEY);
  assert.notEqual(saved, record);
  assert.match(saved, /renamed\.bin/);
  assert.doesNotMatch(saved, /\.save\.tmp/);
  assert.equal(controller.flush(), true);
  assert.equal(controller.dispose(), true);
  assert.equal(FS.close.name, "close");
  assert.equal(events.listeners.has("storage"), false);

  const reopened = new FakeFS();
  const next = await openWorkspaceStorage({ FS: reopened, storage, lockManager: locks });
  assert.deepEqual([...reopened.readFile(`${WORKSPACE_ROOT}/src/bytes.bin`)], [0, 10, 128, 255]);
  assert.deepEqual([...reopened.readFile(`${WORKSPACE_ROOT}/src/main.c`)], [0, 255, 12]);
  next.dispose();
});

test("valid snapshots restore read-only when another tab owns the lock", async () => {
  const storage = new MemoryStorage();
  const locks = new MemoryLocks();
  const owner = await openWorkspaceStorage({ FS: seededFS(), storage, lockManager: locks });
  const raw = storage.getItem(WORKSPACE_STORAGE_KEY);
  const secondLocks = { request: async (_name, _options, callback) => callback(null) };
  const secondFS = new FakeFS();
  const second = await openWorkspaceStorage({ FS: secondFS, storage, lockManager: secondLocks });
  assert.equal(second.status.kind, "session");
  assert.deepEqual([...secondFS.readFile(`${WORKSPACE_ROOT}/src/main.c`)], [0, 255, 12]);
  secondFS.writeFile(`${WORKSPACE_ROOT}/src/main.c`, new Uint8Array([7]));
  assert.equal(second.flush(), false);
  assert.equal(storage.getItem(WORKSPACE_STORAGE_KEY), raw);
  second.dispose();
  owner.dispose();
});

test("valid snapshots restore in memory when Web Locks are unavailable", async () => {
  const storage = new MemoryStorage();
  const owner = await openWorkspaceStorage({ FS: seededFS(), storage, lockManager: new MemoryLocks() });
  owner.dispose();
  const FS = new FakeFS();
  const reader = await openWorkspaceStorage({ FS, storage, lockManager: null });
  assert.equal(reader.status.kind, "session");
  assert.deepEqual([...FS.readFile(`${WORKSPACE_ROOT}/src/main.c`)], [0, 255, 12]);
  assert.equal(reader.flush(), false);
  reader.dispose();
});

test("corrupt or conflicting records are rejected before workspace writes", async () => {
  for (const raw of [
    JSON.stringify({ version: 9, directories: [], files: [] }),
    JSON.stringify({ version: 1, directories: [], files: [{ path: "../escape", data: "AA==" }] }),
    JSON.stringify({ version: 1, directories: [], files: [
      { path: "a", data: "AQ==" }, { path: "a/b", data: "Ag==" },
    ] }),
  ]) {
    const storage = new MemoryStorage();
    storage.setItem(WORKSPACE_STORAGE_KEY, raw);
    const FS = new FakeFS();
    const controller = await openWorkspaceStorage({ FS, storage, lockManager: new MemoryLocks() });
    assert.equal(FS.nodes.has(`${WORKSPACE_ROOT}/a`), false);
    assert.equal(storage.getItem(WORKSPACE_STORAGE_KEY), raw);
    assert.equal(controller.status.kind, "error");
    controller.dispose();
  }
  const storage = new MemoryStorage();
  const conflicting = JSON.stringify({ version: 1, directories: [], files: [{ path: "blocked", data: "AQ==" }] });
  storage.setItem(WORKSPACE_STORAGE_KEY, conflicting);
  const FS = new FakeFS();
  FS.mkdir(`${WORKSPACE_ROOT}/blocked`);
  const controller = await openWorkspaceStorage({ FS, storage, lockManager: new MemoryLocks() });
  assert.equal(controller.status.kind, "conflict");
  assert.equal(FS.nodes.get(`${WORKSPACE_ROOT}/blocked`).mode, DIR);
  assert.equal(storage.getItem(WORKSPACE_STORAGE_KEY), conflicting);
  controller.dispose();
});

test("symlinks prevent snapshots from being persisted", async () => {
  const storage = new MemoryStorage();
  const FS = seededFS();
  FS.nodes.set(`${WORKSPACE_ROOT}/link`, { mode: 0o120777 });
  const controller = await openWorkspaceStorage({ FS, storage, lockManager: new MemoryLocks() });
  assert.equal(controller.status.kind, "error");
  assert.equal(storage.getItem(WORKSPACE_STORAGE_KEY), null);
  controller.dispose();
});

test("external changes while suspended and quota failures disable persistence", async () => {
  const storage = new MemoryStorage();
  const locks = new MemoryLocks();
  const events = new Events();
  const controller = await openWorkspaceStorage({ FS: seededFS(), storage, lockManager: locks, eventTarget: events });
  const accepted = storage.getItem(WORKSPACE_STORAGE_KEY);
  assert.equal(controller.suspend(), true);
  storage.setItem(WORKSPACE_STORAGE_KEY, `${accepted} `);
  assert.equal(await controller.resume(), false);
  assert.equal(controller.status.kind, "conflict");
  controller.dispose();

  const quota = new MemoryStorage();
  quota.quota = true;
  const failed = await openWorkspaceStorage({ FS: seededFS(), storage: quota, lockManager: new MemoryLocks() });
  assert.equal(failed.status.kind, "error");
  assert.match(failed.status.message, /storage may be full/);
  failed.dispose();
});

test("record validation enforces binary size and path grammar", () => {
  assert.throws(() => decodeWorkspaceRecord("x".repeat(4 * 1024 * 1024 + 1)), /4 MiB/);
  assert.throws(() => decodeWorkspaceRecord(JSON.stringify({ version: 1, directories: ["a//b"], files: [] })), /canonical path/);
  const deepPaths = Array.from({ length: 19 }, (_, i) => ({
    path: `d${i}/a/b/c/d/e/f/file`, data: "",
  }));
  assert.throws(() => decodeWorkspaceRecord(JSON.stringify({ version: 1, directories: [], files: deepPaths })), /128 directory/);
});
