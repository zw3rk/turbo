// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.

import assert from "node:assert/strict";
import { readSnapshot } from "../../../www/turbo/render.js";

function moduleWithSnapshot({ cols = 80, rows = 22, arena = new Uint8Array(), cellMeta = 1 << 16, links = [] } = {}) {
  const count = cols * rows;
  const cells = 128, cellsBytes = count * 24;
  const arenaPointer = cells + cellsBytes + 16;
  const linkPointer = arenaPointer + arena.length + 16;
  const bytes = new Uint8Array(Math.max(65536, linkPointer + links.length * 20 + 16));
  const view = new DataView(bytes.buffer);
  const put = (word, value) => view.setUint32(word * 4, value >>> 0, true);
  const descriptor = 16;
  put(descriptor / 4, 1); // ABI
  put(descriptor / 4 + 1, 17); // generation
  put(descriptor / 4 + 2, cols); put(descriptor / 4 + 3, rows);
  put(descriptor / 4 + 4, cells); put(descriptor / 4 + 5, 24); put(descriptor / 4 + 6, count);
  put(descriptor / 4 + 7, arenaPointer); put(descriptor / 4 + 8, arena.length);
  put(descriptor / 4 + 9, 3); put(descriptor / 4 + 10, 4); put(descriptor / 4 + 11, 1);
  put(descriptor / 4 + 12, 0xffff55); put(descriptor / 4 + 13, 0x0000aa);
  put(descriptor / 4 + 14, links.length ? linkPointer : 0);
  put(descriptor / 4 + 15, links.length);
  put(cells / 4 + 0, 0x1f642); // U+1F642, used by first cell
  put(cells / 4 + 1, 0xffffffff); put(cells / 4 + 2, 0xffffffff); put(cells / 4 + 3, cellMeta);
  put(cells / 4 + 4, 0); put(cells / 4 + 5, 0);
  bytes.set(arena, arenaPointer);
  links.forEach((link, i) => {
    const at = linkPointer + i * 20;
    view.setUint32(at, link.row, true); view.setUint32(at + 4, link.col, true);
    view.setUint32(at + 8, link.length, true); view.setUint32(at + 12, link.uriOffset ?? 0, true);
    view.setUint32(at + 16, link.uriLength ?? arena.length, true);
  });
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
assert.deepEqual(empty.links, []);

const largerThanLegacyGrid = readSnapshot(moduleWithSnapshot({ cols: 161, rows: 61 }), 16);
assert.equal(largerThanLegacyGrid.cols, 161, "snapshot decoder accepts grids wider than the former 160-column clamp");
assert.equal(largerThanLegacyGrid.rows, 61, "snapshot decoder accepts grids taller than the former 60-row clamp");
assert.equal(largerThanLegacyGrid.cells.length, 161 * 61);
const atCellBudget = readSnapshot(moduleWithSnapshot({ cols: 4096, rows: 64 }), 16);
assert.equal(atCellBudget.cells.length, 262144, "snapshot decoder accepts the supported cell budget");

const grapheme = new TextEncoder().encode("👩‍💻");
const withGrapheme = moduleWithSnapshot({ arena: grapheme });
new DataView(withGrapheme.HEAPU8.buffer).setUint32(128 + 16, 0, true);
new DataView(withGrapheme.HEAPU8.buffer).setUint32(128 + 20, grapheme.length, true);
assert.equal(readSnapshot(withGrapheme, 16).cells[0].text, "👩‍💻");

const uri = new TextEncoder().encode("https://example.test/");
const linked = moduleWithSnapshot({ arena: uri, links: [{ row: 2, col: 4, length: 3 }] });
assert.deepEqual(readSnapshot(linked, 16).links, [{ row: 2, col: 4, length: 3, uri: "https://example.test/" }]);

const linkCase = (link, bytes = uri) => moduleWithSnapshot({ arena: bytes, links: [link] });
assert.throws(() => readSnapshot(linkCase({ row: 22, col: 0, length: 1 }), 16), /invalid or overlapping link run/);
assert.throws(() => readSnapshot(linkCase({ row: 0, col: 79, length: 2 }), 16), /invalid or overlapping link run/);
const overlap = moduleWithSnapshot({ arena: uri, links: [
  { row: 0, col: 1, length: 3 }, { row: 0, col: 3, length: 1 }
] });
assert.throws(() => readSnapshot(overlap, 16), /invalid or overlapping link run/);
const unsorted = moduleWithSnapshot({ arena: uri, links: [
  { row: 1, col: 1, length: 1 }, { row: 0, col: 1, length: 1 }
] });
assert.throws(() => readSnapshot(unsorted, 16), /invalid or overlapping link run/);
assert.throws(() => readSnapshot(linkCase({ row: 0, col: 0, length: 1, uriOffset: 20, uriLength: 2 }), 16), /invalid link URI span/);
assert.throws(() => readSnapshot(linkCase({ row: 0, col: 0, length: 1, uriLength: 1025 }, new Uint8Array(1025)), 16), /invalid link URI span/);
assert.throws(() => readSnapshot(linkCase({ row: 0, col: 0, length: 1 }, new Uint8Array([0xff])), 16), /encoded data/);
const badLinkTable = moduleWithSnapshot({ arena: uri, links: [{ row: 0, col: 0, length: 1 }] });
new DataView(badLinkTable.HEAPU8.buffer).setUint32(16 + 14 * 4, 65530, true);
assert.throws(() => readSnapshot(badLinkTable, 16), /link table is outside/);
const excessiveLinks = moduleWithSnapshot();
new DataView(excessiveLinks.HEAPU8.buffer).setUint32(16 + 15 * 4, 80 * 22 + 1, true);
assert.throws(() => readSnapshot(excessiveLinks, 16), /invalid link table/);

assert.throws(() => readSnapshot(moduleWithSnapshot(), 65530), /descriptor is outside/);
const badDimensions = moduleWithSnapshot();
new DataView(badDimensions.HEAPU8.buffer).setUint32(24, 79, true);
assert.throws(() => readSnapshot(badDimensions, 16), /invalid grid dimensions/);
const excessiveAxis = moduleWithSnapshot();
new DataView(excessiveAxis.HEAPU8.buffer).setUint32(24, 4097, true);
new DataView(excessiveAxis.HEAPU8.buffer).setUint32(16 + 6 * 4, 4097 * 22, true);
assert.throws(() => readSnapshot(excessiveAxis, 16), /invalid grid dimensions/);
const excessiveCells = moduleWithSnapshot();
const excessiveCellsView = new DataView(excessiveCells.HEAPU8.buffer);
excessiveCellsView.setUint32(24, 4096, true);
excessiveCellsView.setUint32(28, 65, true);
excessiveCellsView.setUint32(16 + 6 * 4, 4096 * 65, true);
assert.throws(() => readSnapshot(excessiveCells, 16), /invalid grid dimensions/);
const badGrapheme = moduleWithSnapshot({ arena: grapheme });
new DataView(badGrapheme.HEAPU8.buffer).setUint32(128 + 16, 4090, true);
new DataView(badGrapheme.HEAPU8.buffer).setUint32(128 + 20, grapheme.length, true);
assert.throws(() => readSnapshot(badGrapheme, 16), /outside the snapshot text arena/);
const badScalar = moduleWithSnapshot();
new DataView(badScalar.HEAPU8.buffer).setUint32(128, 0xd800, true);
assert.throws(() => readSnapshot(badScalar, 16), /invalid Unicode scalar/);

console.log("Turbo snapshot decoder checks passed");
