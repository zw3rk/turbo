// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.

import assert from "node:assert/strict";
import test from "node:test";
import {
  encodeNativeEdit, validUnicodeScalars, MAX_NATIVE_EDIT_BYTES,
  NATIVE_EDIT_HEADER_BYTES, NATIVE_EDIT_INSERT, NATIVE_EDIT_REPLACE,
} from "../../../www/turbo/native_edit.js";

const proposal = (overrides = {}) => ({
  runId: 1, sequence: 2, kind: NATIVE_EDIT_REPLACE,
  oldValue: "ㄱ", newValue: "가", ...overrides,
});

test("native edit bytes match the private little-endian wire contract", () => {
  assert.deepEqual([...encodeNativeEdit(proposal())], [
    0, 84, 67, 69, 68, 73, 84, 1,
    1, 0, 0, 0, 2, 0, 0, 0, 2, 0, 0, 0,
    3, 0, 0, 0, 3, 0, 0, 0, 0, 0, 0, 0,
    0xe3, 0x84, 0xb1, 0xea, 0xb0, 0x80,
  ]);
  const deletion = encodeNativeEdit(proposal({ oldValue: "😀", newValue: "" }));
  assert.equal(new DataView(deletion.buffer).getUint32(20, true), 4);
  assert.equal(deletion.length, NATIVE_EDIT_HEADER_BYTES + 4);
});

test("native edit identifiers and operation are checked before encoding", () => {
  for (const value of [0, -1, 1.5, 0x100000000, NaN, Infinity, "1"]) {
    assert.throws(() => encodeNativeEdit(proposal({ runId: value })), RangeError);
    assert.throws(() => encodeNativeEdit(proposal({ sequence: value })), RangeError);
  }
  for (const kind of [0, 3, undefined, "1"]) {
    assert.throws(() => encodeNativeEdit(proposal({ kind })), RangeError);
  }
  const maximal = encodeNativeEdit(proposal({ runId: 0xffffffff, sequence: 0xffffffff, kind: NATIVE_EDIT_INSERT }));
  assert.equal(new DataView(maximal.buffer).getUint32(8, true), 0xffffffff);
  assert.equal(new DataView(maximal.buffer).getUint32(12, true), 0xffffffff);
});

test("native edit limits count UTF-8 bytes on both expected and new values", () => {
  const exact = "x".repeat(MAX_NATIVE_EDIT_BYTES);
  assert.equal(encodeNativeEdit(proposal({ oldValue: exact, newValue: exact })).length,
    NATIVE_EDIT_HEADER_BYTES + 2 * MAX_NATIVE_EDIT_BYTES);
  const almost = "가".repeat(Math.floor(MAX_NATIVE_EDIT_BYTES / 3));
  assert.doesNotThrow(() => encodeNativeEdit(proposal({ oldValue: almost, newValue: almost })));
  for (const value of [exact + "x", almost + "가"]) {
    assert.throws(() => encodeNativeEdit(proposal({ oldValue: value })), RangeError);
    assert.throws(() => encodeNativeEdit(proposal({ newValue: value })), RangeError);
  }
});

test("native edits reject unsafe text without changing the caller's strings", () => {
  for (const value of ["x\0y", "x\x1by", "x\u0085y", "\ud800", "\udfff"]) {
    assert.equal(validUnicodeScalars(value), false);
    assert.throws(() => encodeNativeEdit(proposal({ oldValue: value })), TypeError);
    assert.throws(() => encodeNativeEdit(proposal({ newValue: value })), TypeError);
  }
  for (const value of [undefined, null, 3, {}]) {
    assert.throws(() => encodeNativeEdit(proposal({ oldValue: value })), TypeError);
  }
  assert.equal(validUnicodeScalars("가😀\t\n"), true,
    "source text permits tabs/newlines; single-line owners validate them in C");
  const input = proposal();
  encodeNativeEdit(input);
  assert.deepEqual(input, proposal());
});
