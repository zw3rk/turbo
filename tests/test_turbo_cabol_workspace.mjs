/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */

import assert from "node:assert/strict";
import test from "node:test";
import {
  MIGRATED_WORKSPACE_KEY, META_KEY, PROTOTYPE_WORKSPACE_KEY, WORKSPACE_V1_KEY,
  SETTINGS_V1_KEY, normalizeThemeId,
  buildMetaRecord, migrateCabolWorkspace, readBreakpointsFromC,
  applyMetaBreakpoints,
} from "../www/turbo/cabol_workspace.js";
import { decodeWorkspaceRecord } from "../www/turbo/storage.js";

class MemoryStorage {
  values = new Map();
  getItem(key) { return this.values.has(key) ? this.values.get(key) : null; }
  setItem(key, value) { this.values.set(key, String(value)); }
  removeItem(key) { this.values.delete(key); }
}

function prototypeFile(name, extra = {}) {
  return {
    id: `id-${name}`, name, lang: "karda", template: "escrow",
    source: `source of ${name}\n`, breakpoints: [3, 7],
    cursor: { line: 2, col: 5 }, scriptHash: null, ...extra,
  };
}
function prototypeWorkspace(files) {
  return {
    schema: "cabol-turbo-workspace/1", version: 1,
    activeId: files[1]?.id || files[0]?.id, activeLang: "karda",
    checkMode: "checked", theme: "borland", crt: false, files,
  };
}

test("migration converts 5 prototype files into the v1 snapshot and renames the source key", () => {
  const storage = new MemoryStorage();
  const files = ["a.karda", "b.cabol", "c.pascard", "d.abas", "e.clog"].map(n => prototypeFile(n));
  const raw = JSON.stringify(prototypeWorkspace(files));
  storage.setItem(PROTOTYPE_WORKSPACE_KEY, raw);
  const notes = [];
  const result = migrateCabolWorkspace({ storage, onNote: m => notes.push(m) });
  assert.equal(result.migrated, true);
  assert.equal(result.count, 5);
  assert.deepEqual(result.overflow, []);
  assert.equal(storage.getItem(PROTOTYPE_WORKSPACE_KEY), null);
  assert.equal(storage.getItem(MIGRATED_WORKSPACE_KEY), raw);
  const decoded = decodeWorkspaceRecord(storage.getItem(WORKSPACE_V1_KEY));
  assert.deepEqual([...decoded.files.keys()].sort(), ["a.karda", "b.cabol", "c.pascard", "d.abas", "e.clog"]);
  assert.equal(new TextDecoder().decode(decoded.files.get("b.cabol")), "source of b.cabol\n");
  const meta = JSON.parse(storage.getItem(META_KEY));
  assert.equal(meta.version, 1);
  assert.equal(meta.active, "/workspace/b.cabol");
  assert.deepEqual(meta.files["/workspace/b.cabol"].breakpoints, [3, 7]);
  assert.deepEqual(meta.files["/workspace/b.cabol"].cursor, { line: 2, col: 5 });
  assert.equal(meta.files["/workspace/b.cabol"].template, "escrow");
  assert.ok(notes.length >= 1 && notes[0].includes("Migrated 5"));
  // Idempotent: a second run finds the v1 record and does nothing.
  const again = migrateCabolWorkspace({ storage });
  assert.equal(again.migrated, false);
});

test("migration reports overflow instead of dropping files silently", () => {
  const storage = new MemoryStorage();
  const many = Array.from({ length: 65 }, (_, i) => prototypeFile(`f${i}.karda`));
  storage.setItem(PROTOTYPE_WORKSPACE_KEY, JSON.stringify(prototypeWorkspace(many)));
  const notes = [];
  const result = migrateCabolWorkspace({ storage, onNote: m => notes.push(m) });
  assert.equal(result.migrated, true);
  assert.equal(result.count, 64);
  assert.deepEqual(result.overflow, ["f64.karda"]);
  assert.ok(notes.some(m => m.includes("f64.karda") && m.includes(MIGRATED_WORKSPACE_KEY)));
  // The overflowed file survives only in the preserved .migrated record.
  assert.ok(storage.getItem(MIGRATED_WORKSPACE_KEY).includes("f64.karda"));
});

test("migration enforces per-file and total size limits with reporting", () => {
  const storage = new MemoryStorage();
  const big = prototypeFile("big.karda", { source: "x".repeat(1024 * 1024 + 1) });
  const ok = prototypeFile("ok.karda");
  storage.setItem(PROTOTYPE_WORKSPACE_KEY, JSON.stringify(prototypeWorkspace([big, ok])));
  const notes = [];
  const result = migrateCabolWorkspace({ storage, onNote: m => notes.push(m) });
  assert.equal(result.count, 1);
  assert.deepEqual(result.overflow, ["big.karda"]);
  assert.ok(notes.some(m => !m.includes("OK")));

  const storage2 = new MemoryStorage();
  const three = ["t1.karda", "t2.karda", "t3.karda"].map(n =>
    prototypeFile(n, { source: "y".repeat(800 * 1024) }));
  storage2.setItem(PROTOTYPE_WORKSPACE_KEY, JSON.stringify(prototypeWorkspace(three)));
  const result2 = migrateCabolWorkspace({ storage: storage2 });
  assert.equal(result2.count, 2);
  assert.deepEqual(result2.overflow, ["t3.karda"]);
});

test("migration is a no-op without a prototype record or when v1 exists", () => {
  const empty = new MemoryStorage();
  assert.equal(migrateCabolWorkspace({ storage: empty }).migrated, false);
  const storage = new MemoryStorage();
  const raw = JSON.stringify(prototypeWorkspace([prototypeFile("a.karda")]));
  storage.setItem(PROTOTYPE_WORKSPACE_KEY, raw);
  storage.setItem(WORKSPACE_V1_KEY, JSON.stringify({ version: 1, directories: [], files: [] }));
  const result = migrateCabolWorkspace({ storage });
  assert.equal(result.migrated, false);
  assert.equal(storage.getItem(PROTOTYPE_WORKSPACE_KEY), raw);
});

test("breakpoint sidecar sync round-trips through the wasm exports", () => {
  const meta = buildMetaRecord(prototypeWorkspace([prototypeFile("a.karda"), prototypeFile("b.karda")]));
  const heap = new Uint32Array(64);
  const calls = [];
  const fakeModule = {
    HEAPU32: heap,
    _malloc: n => 40,
    _free: () => {},
    _turbo_c_set_breakpoints: (handle, ptr, n) => { calls.push([...heap.subarray(ptr / 4, ptr / 4 + n)]); },
    _turbo_c_get_breakpoints: (handle, ptr, cap) => {
      const lines = [3, 7];
      heap.set(lines.slice(0, cap), ptr / 4);
      return lines.length;
    },
  };
  assert.equal(applyMetaBreakpoints(fakeModule, 9, meta), true);
  assert.deepEqual(calls[0], [3, 7]);
  assert.deepEqual(readBreakpointsFromC(fakeModule, 9), [3, 7]);
  assert.equal(applyMetaBreakpoints({}, 9, meta), false);
  assert.deepEqual(readBreakpointsFromC({}, 9), []);
});

test("normalizeThemeId maps prototype schemes onto §9 names", () => {
  assert.equal(normalizeThemeId("borland"), "cobalt");
  assert.equal(normalizeThemeId("green"), "emerald");
  assert.equal(normalizeThemeId("cobalt"), "cobalt");
  assert.equal(normalizeThemeId("amber"), "amber");
  assert.equal(normalizeThemeId("emerald"), "emerald");
  assert.equal(normalizeThemeId("foo"), null);
  assert.equal(normalizeThemeId(undefined), null);
});

test("migration carries theme/crt into a fresh settings record only", () => {
  const files = [prototypeFile("a.karda")];
  const storage = new MemoryStorage();
  storage.setItem(PROTOTYPE_WORKSPACE_KEY, JSON.stringify({
    ...prototypeWorkspace(files), theme: "green", crt: true,
  }));
  const result = migrateCabolWorkspace({ storage });
  assert.equal(result.migrated, true);
  assert.equal(result.theme, "emerald");
  assert.equal(result.crt, true);
  const settings = JSON.parse(storage.getItem(SETTINGS_V1_KEY));
  assert.equal(settings.version, 1);
  assert.equal(settings.settings.theme, "emerald");
  assert.equal(settings.settings.crt, true);

  const guarded = new MemoryStorage();
  const existing = JSON.stringify({
    version: 1,
    settings: { provider: "x", endpoint: "e", model: "m", borders: true, theme: "amber", crt: false },
  });
  guarded.setItem(SETTINGS_V1_KEY, existing);
  guarded.setItem(PROTOTYPE_WORKSPACE_KEY, JSON.stringify({
    ...prototypeWorkspace(files), theme: "borland", crt: true,
  }));
  const second = migrateCabolWorkspace({ storage: guarded });
  assert.equal(second.theme, "cobalt");
  assert.equal(guarded.getItem(SETTINGS_V1_KEY), existing);
});
