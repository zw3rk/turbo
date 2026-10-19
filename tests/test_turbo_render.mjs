// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.

import assert from "node:assert/strict";
import { readSnapshot } from "../../www/turbo/render.js";

function moduleWithSnapshot({ arena = new Uint8Array(), cellMeta = 1 << 16 } = {}) {
  const bytes = new Uint8Array(65536);
  const view = new DataView(bytes.buffer);
  const put = (word, value) => view.setUint32(word * 4, value >>> 0, true);
  const descriptor = 16, cells = 128, arenaPointer = 43000;
  put(descriptor / 4, 1); // ABI
  put(descriptor / 4 + 1, 17); // generation
  put(descriptor / 4 + 2, 80); put(descriptor / 4 + 3, 22);
  put(descriptor / 4 + 4, cells); put(descriptor / 4 + 5, 24); put(descriptor / 4 + 6, 80 * 22);
  put(descriptor / 4 + 7, arenaPointer); put(descriptor / 4 + 8, arena.length);
  put(descriptor / 4 + 9, 3); put(descriptor / 4 + 10, 4); put(descriptor / 4 + 11, 1);
  put(descriptor / 4 + 12, 0xffff55); put(descriptor / 4 + 13, 0x0000aa);
  put(cells / 4 + 0, 0x1f642); // U+1F642, used by first cell
  put(cells / 4 + 1, 0xffffffff); put(cells / 4 + 2, 0xffffffff); put(cells / 4 + 3, cellMeta);
  put(cells / 4 + 4, 0); put(cells / 4 + 5, 0);
  bytes.set(arena, arenaPointer);
  return { HEAPU8: bytes, pointer: descriptor };
}

const empty = readSnapshot(moduleWithSnapshot(), 16);
assert.equal(empty.cols, 80);
assert.equal(empty.rows, 22);
assert.equal(empty.generation, 17);
assert.equal(empty.cells[0].text, "🙂");
assert.equal(empty.cells[0].width, 1);
assert.equal(empty.cursor.visible, true);
assert.equal(empty.cursor.x, 3);

const grapheme = new TextEncoder().encode("👩‍💻");
const withGrapheme = moduleWithSnapshot({ arena: grapheme });
new DataView(withGrapheme.HEAPU8.buffer).setUint32(128 + 16, 0, true);
new DataView(withGrapheme.HEAPU8.buffer).setUint32(128 + 20, grapheme.length, true);
assert.equal(readSnapshot(withGrapheme, 16).cells[0].text, "👩‍💻");

assert.throws(() => readSnapshot(moduleWithSnapshot(), 65530), /descriptor is outside/);
const badDimensions = moduleWithSnapshot();
new DataView(badDimensions.HEAPU8.buffer).setUint32(24, 79, true);
assert.throws(() => readSnapshot(badDimensions, 16), /invalid grid dimensions/);
const badGrapheme = moduleWithSnapshot({ arena: grapheme });
new DataView(badGrapheme.HEAPU8.buffer).setUint32(128 + 16, 4090, true);
new DataView(badGrapheme.HEAPU8.buffer).setUint32(128 + 20, grapheme.length, true);
assert.throws(() => readSnapshot(badGrapheme, 16), /outside the snapshot text arena/);
const badScalar = moduleWithSnapshot();
new DataView(badScalar.HEAPU8.buffer).setUint32(128, 0xd800, true);
assert.throws(() => readSnapshot(badScalar, 16), /invalid Unicode scalar/);

console.log("Turbo snapshot decoder checks passed");
