/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */

import assert from "node:assert/strict";
import test from "node:test";
import {
  WORKSPACE_STORAGE_KEY, decodeWorkspaceRecord, encodeWorkspaceRecord,
} from "./storage.js";
import {
  createProjectStore, createMemoryBackend, createLocalStorageBackend,
  resolveProjectsBackend, normalizeWorkspace, normalizeGitMeta,
  gitBlobSha, computeFileShas, gitStatusLabel, projectStatus,
  exportProjectZip, importProjectZip, zipStoreEntries, parseZipEntries,
  crc32, GIT_META_ENTRY,
} from "./projects.js";

const te = new TextEncoder();
class FakeStorage {
  values = new Map();
  getItem(k) { return this.values.has(k) ? this.values.get(k) : null; }
  setItem(k, v) { this.values.set(k, String(v)); }
  removeItem(k) { this.values.delete(k); }
}
const ws = files => ({ directories: [], files: files.map(([path, data]) => ({ path, data })) });
const BASE_SHA = "a".repeat(40);

test("git blob sha matches known vectors", () => {
  assert.equal(gitBlobSha(new Uint8Array(0)), "e69de29bb2d1d6434b8b29ae775ad8c2e48c5391");
  assert.equal(gitBlobSha(te.encode("hello world\n")), "3b18e512dba79e4c8300dd08aeb37f8e728b8dad");
  assert.deepEqual(computeFileShas(ws([["a.cabol", "x"]])), { "a.cabol": gitBlobSha(te.encode("x")) });
});

test("fast snapshot format stays backward compatible", () => {
  const raw = encodeWorkspaceRecord({ directories: [], files: [{ path: "a.cabol", data: te.encode("hi") }] });
  const decoded = decodeWorkspaceRecord(raw);
  assert.equal(decoded.files.get("a.cabol") instanceof Uint8Array, true);
  assert.equal(new TextDecoder().decode(decoded.files.get("a.cabol")), "hi");
  const parsed = JSON.parse(raw);
  assert.deepEqual(Object.keys(parsed).sort(), ["directories", "files", "version"]);
  assert.equal(parsed.version, 1);
});

test("backend resolution falls back to localStorage, then memory (no IndexedDB)", async () => {
  const storage = new FakeStorage();
  const lsBackend = resolveProjectsBackend({ storage, indexedDB: null });
  assert.equal(lsBackend.kind, "localStorage");
  await lsBackend.set("k", "v");
  assert.equal(storage.getItem("k"), "v");
  const mem = resolveProjectsBackend({ storage: null, indexedDB: null });
  assert.equal(mem.kind, "memory");
  await mem.set("k", "v2");
  assert.equal(await mem.get("k"), "v2");
  const explicit = createLocalStorageBackend(storage);
  assert.equal(explicit.kind, "localStorage");
  const memory = createMemoryBackend();
  assert.equal(memory.kind, "memory");
});

test("multi-project CRUD, switch mirrors the fast snapshot, seed from snapshot", async () => {
  const storage = new FakeStorage();
  storage.setItem(WORKSPACE_STORAGE_KEY, encodeWorkspaceRecord({
    directories: [], files: [{ path: "seed.cabol", data: te.encode("seeded") }],
  }));
  const store = createProjectStore({ backend: createMemoryBackend(), storage, debounceMs: 5 });
  const first = await store.init();
  assert.equal(first.name, "My Project");
  assert.deepEqual(first.workspace.files.map(f => f.path), ["seed.cabol"]);

  const second = await store.create("Escrow", ws([["escrow.cabol", "body"]]), { activate: true });
  assert.equal((await store.getActive()).id, second.id);
  const snap = decodeWorkspaceRecord(storage.getItem(WORKSPACE_STORAGE_KEY));
  assert.deepEqual([...snap.files.keys()], ["escrow.cabol"]);

  const renamed = await store.rename(second.id, "Escrow V2");
  assert.equal(renamed.name, "Escrow V2");
  assert.equal((await store.list()).length, 2);

  await store.switchTo(first.id);
  assert.deepEqual([...decodeWorkspaceRecord(storage.getItem(WORKSPACE_STORAGE_KEY)).files.keys()], ["seed.cabol"]);

  await store.remove(second.id);
  assert.equal((await store.list()).length, 1);
  await assert.rejects(store.switchTo(second.id), /unknown project/);
  await assert.rejects(store.create("  "), /must not be empty/);
});

test("800ms-style debounce collapses saves; flushPending settles every waiter", async () => {
  const store = createProjectStore({ backend: createMemoryBackend(), storage: new FakeStorage(), debounceMs: 20 });
  const p = await store.init();
  const w1 = store.scheduleSave(p.id, ws([["a.cabol", "one"]]));
  const w2 = store.scheduleSave(p.id, ws([["a.cabol", "two"]]));
  const [s1, s2] = await Promise.all([w1, w2]);
  assert.equal(s1.id, p.id);
  assert.equal(new TextDecoder().decode(s2.workspace.files[0].data), "two");
  const w3 = store.scheduleSave(p.id, ws([["a.cabol", "three"]]));
  const flushed = await store.flushPending();
  assert.equal(new TextDecoder().decode((await w3).workspace.files[0].data), "three");
  assert.equal(new TextDecoder().decode(flushed.workspace.files[0].data), "three");
});

test(".turbo-git.json tracking drives SAVED / MODIFIED / SYNCED @short", async () => {
  const store = createProjectStore({ backend: createMemoryBackend(), storage: new FakeStorage(), debounceMs: 5 });
  await store.init();
  const files = ws([["escrow.cabol", "hello"]]);
  const p = await store.create("Tracked", files);
  assert.equal(projectStatus(p), "SAVED");
  assert.equal(gitStatusLabel(null, {}), "SAVED");
  const meta = { owner: "me", repo: "contracts", branch: "main", rootDir: "", baseCommitSha: BASE_SHA, fileShas: computeFileShas(files) };
  const synced = await store.setGitMeta(p.id, meta);
  assert.equal(projectStatus(synced), `SYNCED @${BASE_SHA.slice(0, 7)}`);
  const modified = await store.save(p.id, ws([["escrow.cabol", "changed"]]));
  assert.equal(projectStatus(modified), "MODIFIED");
  assert.throws(() => normalizeGitMeta({ baseCommitSha: "zz" }), /40-hex/);
  assert.throws(() => normalizeGitMeta({ nope: 1 }), /unknown key/);
  assert.throws(() => normalizeGitMeta({ fileShas: { "a.cabol": "short" } }), /40-hex/);
});

test("zip round-trip preserves files and .turbo-git.json; corrupt/slip entries rejected", async () => {
  const store = createProjectStore({ backend: createMemoryBackend(), storage: new FakeStorage(), debounceMs: 5 });
  await store.init();
  const files = ws([["src/main.cabol", "body"], ["README.md", "# hi"]]);
  const meta = { owner: "me", repo: "r", branch: "dev", rootDir: "src", baseCommitSha: BASE_SHA, fileShas: {} };
  const p = await store.create("Zipped", files, { git: meta });
  const zip = await store.exportZip(p.id);
  const entries = parseZipEntries(zip);
  assert.ok(entries.some(e => e.name === GIT_META_ENTRY));
  const rec = importProjectZip(zip, "Restored");
  assert.equal(rec.git.repo, "r");
  assert.equal(rec.git.branch, "dev");
  assert.deepEqual(rec.workspace.files.map(f => f.path), ["README.md", "src/main.cabol"]);

  const corrupted = zip.slice();
  corrupted[40] ^= 0xff;
  assert.throws(() => parseZipEntries(corrupted), /CRC|corrupt|method|stored/);
  assert.throws(() => zipStoreEntries([{ name: "../evil.cabol", data: te.encode("x") }]), /non-canonical/);
  assert.throws(() => zipStoreEntries([{ name: "/abs.cabol", data: te.encode("x") }]), /non-canonical/);
  assert.equal(crc32(te.encode("123456789")), 0xcbf43926);
});

test("workspace caps: 64 files, 1 MiB per file, 2 MiB total, canonical paths, reserved meta", async () => {
  const many = Array.from({ length: 64 }, (_, i) => ({ path: `f${i}.cabol`, data: "x" }));
  assert.equal(normalizeWorkspace(many).files.length, 64);
  assert.throws(() => normalizeWorkspace([...many, { path: "one-more.cabol", data: "x" }]), /file or directory limit/);
  assert.throws(() => normalizeWorkspace([{ path: "big.cabol", data: new Uint8Array(1024 * 1024 + 1) }]), /1 MiB limit/);
  const bigTotal = [0, 1, 2].map(i => ({ path: `b${i}.cabol`, data: new Uint8Array(800 * 1024) }));
  assert.throws(() => normalizeWorkspace(bigTotal), /2 MiB/);
  assert.throws(() => normalizeWorkspace([{ path: "../escape.cabol", data: "x" }]), /non-canonical/);
  assert.throws(() => normalizeWorkspace([{ path: "a//b.cabol", data: "x" }]), /non-canonical/);
  assert.throws(() => normalizeWorkspace([{ path: GIT_META_ENTRY, data: "{}" }]), /reserved/);
  const store = createProjectStore({ backend: createMemoryBackend(), storage: new FakeStorage(), debounceMs: 5 });
  await store.init();
  await assert.rejects(store.create("too-big", bigTotal), /2 MiB/);
});

test("store persists across instances sharing one backend", async () => {
  const backend = createMemoryBackend();
  const storage = new FakeStorage();
  const a = createProjectStore({ backend, storage, debounceMs: 5 });
  await a.init();
  const p = await a.create("Durable", ws([["d.cabol", "data"]]));
  const b = createProjectStore({ backend, storage: new FakeStorage(), debounceMs: 5 });
  const got = await b.get(p.id);
  assert.equal(got.name, "Durable");
  assert.equal(new TextDecoder().decode(got.workspace.files[0].data), "data");
});
