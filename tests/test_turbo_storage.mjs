/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */

import assert from "node:assert/strict";
import test from "node:test";
import {
  WORKSPACE_ROOT, WORKSPACE_STORAGE_KEY, decodeWorkspaceRecord, openWorkspaceStorage,
} from "../../../www/turbo/storage.js";

const DIR = 0o040755;
const FILE = 0o100644;

class FakeFS {
  nodes = new Map([["/", { mode: DIR }], [WORKSPACE_ROOT, { mode: DIR }]]);
  cwd = "/";
  closeCount = 0;
  readPaths = [];
  resolve(path) { return path.startsWith("/") ? path : `${this.cwd}/${path}`; }
  lstat(path) {
    path = this.resolve(path);
    const node = this.nodes.get(path);
    if (!node) { const error = new Error("missing"); error.code = "ENOENT"; throw error; }
    return { mode: node.mode, size: node.data?.byteLength ?? 0 };
  }
  isDir(mode) { return (mode & 0o170000) === 0o040000; }
  isFile(mode) { return (mode & 0o170000) === 0o100000; }
  isLink(mode) { return (mode & 0o170000) === 0o120000; }
  readdir(path) {
    path = this.resolve(path);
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
  readFile(path) {
    path = this.resolve(path);
    this.readPaths.push(path);
    const node = this.nodes.get(path);
    if (!node || node.mode !== FILE) throw new Error("not file");
    const bytes = node.data.slice();
    this.close({ path });
    return bytes;
  }
  mkdir(path) { path = this.resolve(path); if (this.nodes.has(path)) throw new Error("exists"); this.nodes.set(path, { mode: DIR }); }
  writeFile(path, data) {
    path = this.resolve(path);
    const slash = path.lastIndexOf("/");
    if (!this.nodes.has(slash === 0 ? "/" : path.slice(0, slash))) throw new Error("missing parent");
    this.nodes.set(path, { mode: FILE, data: data instanceof Uint8Array ? data.slice() : new TextEncoder().encode(data) });
  }
  unlink(path) { path = this.resolve(path); if (!this.nodes.delete(path)) throw new Error("missing"); }
  rmdir(path) {
    path = this.resolve(path);
    const prefix = `${path}/`;
    if ([...this.nodes.keys()].some(candidate => candidate.startsWith(prefix))) throw new Error("not empty");
    if (!this.nodes.delete(path)) throw new Error("missing");
  }
  rename(from, to) { from = this.resolve(from); to = this.resolve(to); const node = this.nodes.get(from); if (!node) throw new Error("missing"); this.nodes.delete(from); this.nodes.set(to, node); }
  close(stream) { this.closeCount++; stream.closed = true; }
  truncate(path, size) { path = this.resolve(path); const node = this.nodes.get(path); node.data = node.data.slice(0, size); }
  chdir(path) { path = this.resolve(path); this.lstat(path); this.cwd = path; }
}

class MemoryStorage {
  values = new Map();
  quota = false;
  writes = 0;
  getItem(key) { return this.values.has(key) ? this.values.get(key) : null; }
  setItem(key, value) { this.writes++; if (this.quota) throw new Error("quota exceeded"); this.values.set(key, value); }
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

class DelayedSecondLocks {
  held = false;
  requests = 0;
  pending = [];
  async request(_name, _options, callback) {
    this.requests++;
    if (this.requests === 1) {
      this.held = true;
      try { return await callback({ name: "initial" }); }
      finally { this.held = false; }
    }
    return new Promise((resolve, reject) => this.pending.push(async () => {
      this.held = true;
      try { resolve(await callback({ name: "delayed" })); }
      catch (error) { reject(error); }
      finally { this.held = false; }
    }));
  }
  grant() { return this.pending.shift()?.(); }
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

  const closeCount = FS.closeCount;
  let writeCount = storage.writes;
  FS.writeFile("relative.bin", new Uint8Array([3]));
  await Promise.resolve();
  assert.equal(FS.closeCount > closeCount, true);
  assert.equal(storage.writes, writeCount + 1);
  writeCount = storage.writes;
  FS.mkdir("relative-dir");
  await Promise.resolve();
  assert.equal(storage.writes, writeCount + 1);
  writeCount = storage.writes;
  FS.writeFile("relative-dir/temp", new Uint8Array([4]));
  FS.rename("relative-dir/temp", "relative-dir/final");
  await Promise.resolve();
  assert.equal(storage.writes, writeCount + 1);
  writeCount = storage.writes;
  FS.unlink("relative-dir/final");
  FS.rmdir("relative-dir");
  await Promise.resolve();
  assert.equal(storage.writes, writeCount + 1);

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
  const unsupported = new MemoryStorage();
  unsupported.setItem(WORKSPACE_STORAGE_KEY, JSON.stringify({ version: 99, directories: [], files: [] }));
  const readOnly = await openWorkspaceStorage({ FS: new FakeFS(), storage: unsupported, lockManager: null });
  assert.equal(readOnly.status.kind, "error", "missing Web Locks must not hide corrupt-record diagnostics");
  readOnly.dispose();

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

test("writable files outside the workspace warn without disabling workspace saves", async () => {
  const storage = new MemoryStorage();
  const FS = seededFS();
  FS.writeFile("/export.tmp", new Uint8Array([7]));
  const controller = await openWorkspaceStorage({ FS, storage, lockManager: new MemoryLocks() });
  FS.close({ path: "/export.tmp", flags: 1 });
  assert.equal(controller.status.kind, "session");
  assert.match(controller.status.message, /outside \/workspace/);
  FS.rename("/export.tmp", "/export.c");
  const before = storage.getItem(WORKSPACE_STORAGE_KEY);
  FS.writeFile(`${WORKSPACE_ROOT}/saved.c`, new Uint8Array([8]));
  await Promise.resolve();
  assert.notEqual(storage.getItem(WORKSPACE_STORAGE_KEY), before);
  assert.equal(controller.status.kind, "session");
  assert.match(controller.status.message, /outside \/workspace/);
  controller.dispose();
});

test("a separately persisted settings path avoids only its own outside-workspace warning", async () => {
  const FS = seededFS();
  FS.writeFile("/settings.conf", "model=test");
  FS.writeFile("/export.c", "source");
  const controller = await openWorkspaceStorage({
    FS, storage: new MemoryStorage(), lockManager: new MemoryLocks(),
    isManagedPath: path => path === "/settings.conf",
  });
  FS.close({ path: "/settings.conf", flags: 1 });
  assert.equal(controller.status.kind, "persistent");
  FS.close({ path: "/export.c", flags: 1 });
  assert.equal(controller.status.kind, "session");
  assert.match(controller.status.message, /outside \/workspace/);
  controller.dispose();
});

test("directory ancestors are checked for symlinks before restore", async () => {
  const storage = new MemoryStorage();
  const raw = JSON.stringify({ version: 1, directories: ["a/b"], files: [] });
  storage.setItem(WORKSPACE_STORAGE_KEY, raw);
  const FS = new FakeFS();
  FS.nodes.set(`${WORKSPACE_ROOT}/a`, { mode: 0o120777 });
  const controller = await openWorkspaceStorage({ FS, storage, lockManager: new MemoryLocks() });
  assert.equal(controller.status.kind, "conflict");
  assert.equal(FS.nodes.has(`${WORKSPACE_ROOT}/a/b`), false);
  assert.equal(storage.getItem(WORKSPACE_STORAGE_KEY), raw);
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

test("delayed lock grants are invalidated by suspend and dispose; concurrent resume is shared", async () => {
  for (const invalidation of ["suspend", "dispose"]) {
    const storage = new MemoryStorage();
    const locks = new DelayedSecondLocks();
    const controller = await openWorkspaceStorage({ FS: seededFS(), storage, lockManager: locks });
    controller.suspend();
    const first = controller.resume();
    const second = controller.resume();
    await new Promise(resolve => setImmediate(resolve));
    assert.equal(locks.requests, 2, "concurrent resume requests share one lock attempt");
    assert.equal(locks.pending.length, 1);
    if (invalidation === "dispose") controller.dispose();
    else controller.suspend();
    const grant = locks.grant();
    await grant;
    assert.equal(await first, false);
    assert.equal(await second, false);
    assert.equal(locks.held, false, "a stale grant never retains the lock");
    if (invalidation === "suspend") {
      const resumed = controller.resume();
      await new Promise(resolve => setImmediate(resolve));
      const secondGrant = locks.grant();
      assert.equal(await resumed, true);
      controller.dispose();
      await secondGrant;
    }
  }
});

test("oversized files are refused before readFile allocates their contents", async () => {
  const FS = seededFS();
  FS.writeFile(`${WORKSPACE_ROOT}/too-large.bin`, new Uint8Array(1024 * 1024 + 1));
  const controller = await openWorkspaceStorage({ FS, storage: new MemoryStorage(), lockManager: new MemoryLocks() });
  assert.equal(controller.status.kind, "error");
  assert.equal(FS.readPaths.includes(`${WORKSPACE_ROOT}/too-large.bin`), false);
  controller.dispose();
});

test("record validation enforces binary size and path grammar", () => {
  assert.throws(() => decodeWorkspaceRecord("x".repeat(4 * 1024 * 1024 + 1)), /4 MiB/);
  assert.throws(() => decodeWorkspaceRecord(JSON.stringify({ version: 1, directories: ["a//b"], files: [] })), /canonical path/);
  const deepPaths = Array.from({ length: 19 }, (_, i) => ({
    path: `d${i}/a/b/c/d/e/f/file`, data: "",
  }));
  assert.throws(() => decodeWorkspaceRecord(JSON.stringify({ version: 1, directories: [], files: deepPaths })), /128 directory/);
  const deepDirectories = Array.from({ length: 19 }, (_, i) => `d${i}/a/b/c/d/e/f`);
  assert.throws(() => decodeWorkspaceRecord(JSON.stringify({ version: 1, directories: deepDirectories, files: [] })), /128 directory/);
});

test("a valid 1 MiB file record decodes within the bounded record limit", () => {
  const encoded = `${"A".repeat(1_398_102)}==`;
  const record = JSON.stringify({ version: 1, directories: [], files: [{ path: "one-megabyte.bin", data: encoded }] });
  const decoded = decodeWorkspaceRecord(record);
  assert.equal(decoded.files.get("one-megabyte.bin").byteLength, 1024 * 1024);
});


test("outside saves never replace a failed or unavailable persistence warning", async () => {
  for (const failure of ["quota", "corrupt", "conflict", "no-locks"]) {
    const FS = seededFS(), storage = new MemoryStorage(), events = new Events();
    FS.writeFile("/export.tmp", new Uint8Array([7]));
    if (failure === "quota") storage.quota = true;
    if (failure === "corrupt") storage.setItem(WORKSPACE_STORAGE_KEY, "invalid JSON");
    const c = await openWorkspaceStorage({ FS, storage,
      lockManager: failure === "no-locks" ? null : new MemoryLocks(), eventTarget: events });
    if (failure === "conflict") events.storage({ key: WORKSPACE_STORAGE_KEY, newValue: "changed" });
    const before = c.status;
    FS.close({ path: "/export.tmp", flags: 1 });
    FS.rename("/export.tmp", "/export.c");
    assert.deepEqual(c.status, before, `${failure}: outside save preserves the actionable warning`);
    assert.doesNotMatch(c.status.message, /workspace files are stored on this device/);
    c.dispose();
  }
});

test("a stale resume cannot release a newer generation's acquired lock", async () => {
  let delayedGrant, requests = 0;
  const leases = new Set();
  const locks = { request(_name, _options, callback) {
    const id = ++requests;
    const invoke = async () => {
      leases.add(id);
      try { return await callback({ name: "generation lock" }); }
      finally { leases.delete(id); }
    };
    if (id !== 2) return invoke();
    return new Promise(resolve => { delayedGrant = () => resolve(invoke()); });
  } };
  const c = await openWorkspaceStorage({ FS: seededFS(), storage: new MemoryStorage(), lockManager: locks });
  c.suspend();
  const stale = c.resume();
  await new Promise(resolve => setImmediate(resolve));
  c.suspend();
  const current = c.resume();
  delayedGrant();
  assert.equal(await stale, false);
  assert.equal(await current, true);
  assert.deepEqual([...leases], [3], "only the current resume owns a lease");
  assert.equal(c.flush(), true, "the reported persistent state owns its write lock");
  c.dispose();
  await new Promise(resolve => setImmediate(resolve));
  assert.equal(leases.size, 0);
});
