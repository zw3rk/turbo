// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.

// Generic cell-snapshot decoder and canvas renderer for timui web sessions.
// Applications bind their own geometry minima, theme fallback colours and
// font through the manifest objects below; the resource ceilings are hard
// limits of this runtime and cannot be raised by a manifest.

import { drawTerminalGlyph } from "./glyphs.js?v=20261023.1";

const ABI_VERSION = 1;
const DESCRIPTOR_WORDS = 16;
const CELL_WORDS = 6;
const CELL_STRIDE = 24;
const DEFAULT_COLOR = 0xffffffff;
// Hard allocation/canvas safety ceilings (plan contract 2). Apps may lower
// them through their manifest bounds; they can never exceed them.
const HARD_MAX_COLS = 4096, HARD_MAX_ROWS = 4096;
const HARD_MAX_GRID_CELLS = 262144;
const HARD_MAX_CANVAS_AXIS = 16384, HARD_MAX_CANVAS_PIXELS = 64 * 1024 * 1024;
const DEFAULT_FONT_SIZE = 16;
const DEFAULT_FONT_FAMILY =
  '"Menlo", "SFMono-Regular", Consolas, "Liberation Mono", monospace';
// Blink is rendered steadily so the screen remains legible without a second timer.

// App manifest bounds: only the minima are pure app policy. Maxima default to
// the hard ceilings and are clamped down to them.
export function resolveBounds(bounds) {
  const minCols = clampAxis(bounds?.minCols, 1);
  const minRows = clampAxis(bounds?.minRows, 1);
  return {
    minCols, minRows,
    maxCols: Math.max(minCols, clampAxis(bounds?.maxCols, HARD_MAX_COLS)),
    maxRows: Math.max(minRows, clampAxis(bounds?.maxRows, HARD_MAX_ROWS)),
  };
}

function clampAxis(value, fallback) {
  if (!Number.isInteger(value) || value < 1) return fallback;
  return Math.min(value, fallback === 1 ? HARD_MAX_COLS : fallback);
}

export function canvasSizeWithinBudget(bounds, cols, rows, cellWidth, cellHeight, dpr) {
  if (cols < bounds.minCols || cols > bounds.maxCols || rows < bounds.minRows || rows > bounds.maxRows ||
      cols * rows > HARD_MAX_GRID_CELLS) return false;
  const width = Math.round(cols * cellWidth * dpr), height = Math.round(rows * cellHeight * dpr);
  return Number.isSafeInteger(width) && Number.isSafeInteger(height) && width > 0 && height > 0 &&
    width <= HARD_MAX_CANVAS_AXIS && height <= HARD_MAX_CANVAS_AXIS && width <= HARD_MAX_CANVAS_PIXELS / height;
}

export function readSnapshot(module, pointer, bounds) {
  const limits = resolveBounds(bounds);
  if (!Number.isInteger(pointer) || pointer <= 0) throw new Error("The screen snapshot returned an invalid pointer.");
  const heap = module.HEAPU8;
  const wordsEnd = pointer + DESCRIPTOR_WORDS * 4;
  if (wordsEnd < pointer || wordsEnd > heap.byteLength) throw new Error("The screen snapshot descriptor is outside WebAssembly memory.");
  const words = new DataView(heap.buffer, heap.byteOffset + pointer, DESCRIPTOR_WORDS * 4);
  const word = (i) => words.getUint32(i * 4, true);
  const signed = (i) => words.getInt32(i * 4, true);
  if (word(0) !== ABI_VERSION) throw new Error(`Unsupported screen snapshot version ${word(0)}.`);
  const cols = word(2), rows = word(3), cellsPointer = word(4), stride = word(5), count = word(6);
  const arenaPointer = word(7), arenaLength = word(8);
  if (cols < limits.minCols || cols > limits.maxCols || rows < limits.minRows || rows > limits.maxRows ||
      cols * rows > HARD_MAX_GRID_CELLS || stride !== CELL_STRIDE || count !== cols * rows) {
    throw new Error("The screen snapshot has invalid grid dimensions.");
  }
  const linksPointer = word(14), linksCount = word(15);
  const cellsBytes = count * stride;
  const end = (ptr, size) => ptr + size;
  if (!Number.isSafeInteger(cellsBytes) || cellsPointer < 0 || end(cellsPointer, cellsBytes) > heap.byteLength ||
      arenaPointer < 0 || end(arenaPointer, arenaLength) > heap.byteLength) {
    throw new Error("The screen snapshot contains a span outside WebAssembly memory.");
  }
  if (linksCount > count || (linksCount === 0 ? linksPointer !== 0 : linksPointer === 0)) {
    throw new Error("The screen snapshot contains an invalid link table.");
  }
  const linksBytes = linksCount * 20;
  if (!Number.isSafeInteger(linksBytes) || (linksCount && (linksPointer + linksBytes > heap.byteLength || linksPointer + linksBytes < linksPointer))) {
    throw new Error("The screen snapshot link table is outside WebAssembly memory.");
  }
  const cellView = new DataView(heap.buffer, heap.byteOffset + cellsPointer, cellsBytes);
  const arena = new Uint8Array(heap.buffer, heap.byteOffset + arenaPointer, arenaLength);
  const decoder = new TextDecoder("utf-8", { fatal: true });
  const cells = new Array(count);
  for (let i = 0; i < count; i++) {
    const at = i * stride;
    const codepoint = cellView.getUint32(at, true);
    const fg = cellView.getUint32(at + 4, true), bg = cellView.getUint32(at + 8, true);
    const meta = cellView.getUint32(at + 12, true);
    const graphemeOffset = cellView.getUint32(at + 16, true), graphemeLength = cellView.getUint32(at + 20, true);
    let text;
    if ((meta & 0xfe000000) !== 0) throw new Error("A cell contains unsupported metadata bits.");
    if (graphemeLength) {
      if (graphemeOffset + graphemeLength > arenaLength) throw new Error("A grapheme span is outside the snapshot text arena.");
      text = decoder.decode(arena.subarray(graphemeOffset, graphemeOffset + graphemeLength));
    } else {
      if (codepoint > 0x10ffff || (codepoint >= 0xd800 && codepoint <= 0xdfff)) throw new Error("A cell contains an invalid Unicode scalar.");
      text = String.fromCodePoint(codepoint);
    }
    cells[i] = { text, fg, bg, attrs: meta & 0xffff, width: (meta >>> 16) & 0xff, continuation: Boolean(meta & 0x01000000) };
  }
  const links = [];
  if (linksCount) {
    const linkView = new DataView(heap.buffer, heap.byteOffset + linksPointer, linksBytes);
    let previousEnd = -1;
    for (let i = 0; i < linksCount; i++) {
      const at = i * 20;
      const row = linkView.getUint32(at, true), col = linkView.getUint32(at + 4, true);
      const length = linkView.getUint32(at + 8, true), uriOffset = linkView.getUint32(at + 12, true);
      const uriLength = linkView.getUint32(at + 16, true);
      const start = row * cols + col;
      if (row >= rows || col >= cols || length === 0 || length > cols - col || start <= previousEnd) {
        throw new Error("The screen snapshot contains an invalid or overlapping link run.");
      }
      if (uriLength === 0 || uriLength > 1024 || uriOffset + uriLength > arenaLength || uriOffset + uriLength < uriOffset) {
        throw new Error("The screen snapshot contains an invalid link URI span.");
      }
      links.push({ row, col, length, uri: decoder.decode(arena.subarray(uriOffset, uriOffset + uriLength)) });
      previousEnd = start + length - 1;
    }
  }
  const visible = word(11);
  if (visible > 1) throw new Error("The screen snapshot contains an invalid cursor state.");
  return {
    generation: word(1), cols, rows, cells, links,
    cursor: { x: signed(9), y: signed(10), visible: visible === 1 },
    defaultFg: word(12), defaultBg: word(13)
  };
}

// App manifest for the renderer:
//   bounds: { minCols, minRows, maxCols?, maxRows? }      geometry policy
//   theme:  { fallbackFg, fallbackBg, cursorColor }       colours for snapshot defaults / caret
//   font:   { size?, family? }                            cell measurement and painting
// The report/onResize hooks and DOM elements stay caller-supplied.
export function createTerminalRenderer({ canvas, screen, textarea, report, onResize, bounds, theme, font }) {
  const limits = resolveBounds(bounds);
  const minCols = limits.minCols, minRows = limits.minRows;
  const fallbackFg = themeColor(theme?.fallbackFg, "#ffffff");
  const fallbackBg = themeColor(theme?.fallbackBg, "#000000");
  const cursorColor = themeColor(theme?.cursorColor, fallbackFg);
  const fontSize = positiveFont(font?.size) ? font.size : DEFAULT_FONT_SIZE;
  const fontFamily = typeof font?.family === "string" && font.family ? font.family : DEFAULT_FONT_FAMILY;
  const context = canvas.getContext("2d", { alpha: false });
  if (!context) throw new Error("This browser cannot create a 2D canvas.");
  let snapshot = null;
  let cellWidth = 9.6, cellHeight = 19, dpr = 1, deviceScaleX = 1, deviceScaleY = 1;
  let accepted = { cols: minCols, rows: minRows };
  let requested = { cols: minCols, rows: minRows };
  let resizeObserver, dprQuery;
  const color = (rgb, fallback) => rgb === DEFAULT_COLOR ? fallback : `#${(rgb & 0xffffff).toString(16).padStart(6, "0")}`;
  const measure = () => {
    context.font = `${fontSize}px ${fontFamily}`;
    const metrics = context.measureText("M");
    return {
      cellWidth: metrics.width || 9.6,
      cellHeight: Math.ceil((metrics.actualBoundingBoxAscent || 12) + (metrics.actualBoundingBoxDescent || 4) + 3)
    };
  };
  const setTextareaPosition = () => {
    if (!snapshot?.cursor.visible || !mapping()) return;
    const rect = canvas.getBoundingClientRect();
    textarea.style.left = `${rect.left + pixelX(snapshot.cursor.x) / deviceScaleX}px`;
    textarea.style.top = `${rect.top + pixelY(snapshot.cursor.y) / deviceScaleY}px`;
    textarea.style.height = `${cellHeight}px`;
  };
  const mapping = () => snapshot && ({ cols: snapshot.cols, rows: snapshot.rows, cellWidth, cellHeight, rect: canvas.getBoundingClientRect() });
  const pixelX = column => Math.round(column * cellWidth * deviceScaleX);
  const pixelY = row => Math.round(row * cellHeight * deviceScaleY);
  const draw = (frame) => {
    const width = frame.cols * cellWidth, height = frame.rows * cellHeight;
    const backingWidth = Math.round(width * dpr), backingHeight = Math.round(height * dpr);
    if (!canvasSizeWithinBudget(limits, frame.cols, frame.rows, cellWidth, cellHeight, dpr)) {
      throw new Error(`The ${frame.cols}×${frame.rows} screen snapshot exceeds the supported canvas allocation limit.`);
    }
    snapshot = frame;
    canvas.width = backingWidth; canvas.height = backingHeight;
    canvas.style.width = `${canvas.width / dpr}px`; canvas.style.height = `${canvas.height / dpr}px`;
    const rect = canvas.getBoundingClientRect();
    deviceScaleX = rect.width > 0 ? canvas.width / rect.width : dpr;
    deviceScaleY = rect.height > 0 ? canvas.height / rect.height : dpr;
    context.setTransform(deviceScaleX, 0, 0, deviceScaleY, 0, 0);
    const defaultFg = color(frame.defaultFg, fallbackFg), defaultBg = color(frame.defaultBg, fallbackBg);
    // Cell edges often land between backing-store pixels. Use the same rounded
    // edge for both neighbors and paint fills in backing-store coordinates so
    // antialiasing cannot leave a one-pixel gap between adjacent cells.
    context.setTransform(1, 0, 0, 1, 0, 0);
    context.fillStyle = defaultBg; context.fillRect(0, 0, canvas.width, canvas.height);
    for (let i = 0; i < frame.cells.length; i++) {
      const cell = frame.cells[i];
      let fg = color(cell.fg, defaultFg), bg = color(cell.bg, defaultBg);
      if (cell.attrs & 16) [fg, bg] = [bg, fg];
      if (cell.attrs & 2) fg = blend(fg, bg, 0.58);
      context.fillStyle = bg;
      context.fillRect(pixelX(i % frame.cols), pixelY(Math.floor(i / frame.cols)),
        pixelX((i % frame.cols) + Math.max(1, cell.width)) - pixelX(i % frame.cols),
        pixelY(Math.floor(i / frame.cols) + 1) - pixelY(Math.floor(i / frame.cols)));
    }
    context.setTransform(deviceScaleX, 0, 0, deviceScaleY, 0, 0);
    for (let i = 0; i < frame.cells.length; i++) {
      const cell = frame.cells[i];
      if (cell.continuation || !cell.text || cell.text === " ") continue;
      const x = (i % frame.cols) * cellWidth, y = Math.floor(i / frame.cols) * cellHeight;
      let fg = color(cell.fg, defaultFg), bg = color(cell.bg, defaultBg);
      if (cell.attrs & 16) [fg, bg] = [bg, fg];
      if (cell.attrs & 2) fg = blend(fg, bg, 0.58);
      const width = cellWidth * Math.max(1, cell.width);
      const style = (cell.attrs & 4) ? "italic " : "";
      const weight = (cell.attrs & 1) ? "bold " : "";
      context.save(); context.setTransform(1, 0, 0, 1, 0, 0); context.beginPath();
      context.rect(pixelX(i % frame.cols), pixelY(Math.floor(i / frame.cols)),
        pixelX((i % frame.cols) + Math.max(1, cell.width)) - pixelX(i % frame.cols),
        pixelY(Math.floor(i / frame.cols) + 1) - pixelY(Math.floor(i / frame.cols)));
      context.clip(); context.setTransform(deviceScaleX, 0, 0, deviceScaleY, 0, 0);
      context.font = `${style}${weight}${fontSize}px ${fontFamily}`;
      context.textBaseline = "top"; context.fillStyle = fg; context.globalAlpha = (cell.attrs & 2) ? 0.58 : 1;
      context.setTransform(1, 0, 0, 1, 0, 0);
      const geometric = drawTerminalGlyph(context, cell.text,
        pixelX(i % frame.cols), pixelY(Math.floor(i / frame.cols)),
        pixelX((i % frame.cols) + Math.max(1, cell.width)), pixelY(Math.floor(i / frame.cols) + 1),
        Math.min(deviceScaleX, deviceScaleY), Boolean(cell.attrs & 1));
      if (!geometric) {
        context.setTransform(deviceScaleX, 0, 0, deviceScaleY, 0, 0);
        context.fillText(cell.text, x, y + Math.max(0, (cellHeight - fontSize) / 2));
      }
      context.globalAlpha = 1;
      if (cell.attrs & (8 | 64)) {
        context.setTransform(1, 0, 0, 1, 0, 0);
        const left = pixelX(i % frame.cols), right = pixelX((i % frame.cols) + Math.max(1, cell.width));
        if (cell.attrs & 8) context.fillRect(left, pixelY(Math.floor(i / frame.cols) + 1) - Math.round(2 * deviceScaleY), right - left, Math.max(1, Math.round(deviceScaleY)));
        if (cell.attrs & 64) context.fillRect(left, pixelY(Math.floor(i / frame.cols)) + Math.floor(cellHeight * deviceScaleY / 2), right - left, Math.max(1, Math.round(deviceScaleY)));
      }
      context.restore();
    }
    if (frame.cursor.visible && frame.cursor.x >= 0 && frame.cursor.x < frame.cols && frame.cursor.y >= 0 && frame.cursor.y < frame.rows) {
      context.fillStyle = cursorColor;
      context.setTransform(1, 0, 0, 1, 0, 0);
      context.fillRect(pixelX(frame.cursor.x), pixelY(frame.cursor.y + 1) - Math.round(2 * deviceScaleY),
        pixelX(frame.cursor.x + 1) - pixelX(frame.cursor.x), Math.round(2 * deviceScaleY));
    }
    setTextareaPosition();
  };
  const remeasure = () => {
    const measured = measure();
    const rect = screen.getBoundingClientRect();
    const availableWidth = screen.clientWidth;
    const availableHeight = screen.clientHeight;
    if (rect.width <= 0 || rect.height <= 0 || availableWidth <= 0 || availableHeight <= 0) return;
    const nextDpr = Math.max(1, window.devicePixelRatio || 1);
    if (nextDpr !== dpr) watchDpr(nextDpr);
    const cols = Math.max(minCols, Math.floor(availableWidth / measured.cellWidth));
    const rows = Math.max(minRows, Math.floor(availableHeight / measured.cellHeight));
    requested = { cols, rows };
    const candidate = { ...measured, dpr: nextDpr };
    if (!canvasSizeWithinBudget(limits, cols, rows, candidate.cellWidth, candidate.cellHeight, candidate.dpr)) {
      report("This view is too large to render safely. Make the window smaller or zoom in; the previous size remains active.");
      return;
    }
    const applyGeometry = () => {
      cellWidth = candidate.cellWidth;
      cellHeight = candidate.cellHeight;
      dpr = candidate.dpr;
      canvas.style.minWidth = `${Math.round(minCols * cellWidth * dpr) / dpr}px`;
      canvas.style.minHeight = `${Math.round(minRows * cellHeight * dpr) / dpr}px`;
    };
    if (cols === accepted.cols && rows === accepted.rows) {
      if (snapshot) {
        const previous = { cellWidth, cellHeight, dpr };
        applyGeometry();
        try { draw(snapshot); }
        catch (error) {
          cellWidth = previous.cellWidth; cellHeight = previous.cellHeight; dpr = previous.dpr;
          try { draw(snapshot); } catch {}
          report(`The view could not be redrawn safely. ${error.message || "The previous size remains active."}`);
        }
      } else applyGeometry();
      return;
    }
    onResize(cols, rows, (ok) => {
      if (ok) { applyGeometry(); accepted = { cols, rows }; snapshot = null; }
      else report("The terminal could not be resized. Continuing at the previous size.");
    });
  };
  const hitTest = (clientX, clientY, { clamp = false } = {}) => {
    const map = mapping();
    if (!map) return null;
    const x = clientX - map.rect.left, y = clientY - map.rect.top;
    if (!clamp && (x < 0 || y < 0 || x >= map.rect.width || y >= map.rect.height)) return null;
    const nearestCell = (position, count, size, deviceScale) => {
      const devicePosition = position * deviceScale;
      let low = 0, high = count;
      while (low < high) {
        const middle = (low + high + 1) >>> 1;
        if (Math.round(middle * size * deviceScale) <= devicePosition) low = middle;
        else high = middle - 1;
      }
      return Math.max(0, Math.min(count - 1, low));
    };
    return { x: nearestCell(x, map.cols, cellWidth, deviceScaleX), y: nearestCell(y, map.rows, cellHeight, deviceScaleY), cols: map.cols, rows: map.rows };
  };
  const cellRect = (col, row, length = 1) => {
    if (!snapshot || !Number.isInteger(col) || !Number.isInteger(row) || !Number.isInteger(length) ||
        col < 0 || row < 0 || length < 1 || col + length > snapshot.cols || row >= snapshot.rows) return null;
    const canvasRect = canvas.getBoundingClientRect(), screenRect = screen.getBoundingClientRect();
    const left = pixelX(col) / deviceScaleX, right = pixelX(col + length) / deviceScaleX;
    const top = pixelY(row) / deviceScaleY, bottom = pixelY(row + 1) / deviceScaleY;
    return {
      left: canvasRect.left - screenRect.left + screen.scrollLeft + left,
      top: canvasRect.top - screenRect.top + screen.scrollTop + top,
      width: right - left,
      height: bottom - top
    };
  };
  const accept = (frame) => draw(frame);
  const onVisibilityChange = () => { if (document.visibilityState === "visible") remeasure(); };
  const watchDpr = (value) => {
    dprQuery?.removeEventListener?.("change", remeasure);
    dprQuery = window.matchMedia?.(`(resolution: ${value}dppx)`);
    dprQuery?.addEventListener?.("change", remeasure, { once: true });
  };
  const dispose = () => {
    resizeObserver?.disconnect();
    window.removeEventListener("resize", remeasure);
    document.removeEventListener("visibilitychange", onVisibilityChange);
    document.fonts?.removeEventListener?.("loadingdone", remeasure);
    dprQuery?.removeEventListener?.("change", remeasure);
  };
  resizeObserver = new ResizeObserver(remeasure); resizeObserver.observe(screen);
  window.addEventListener("resize", remeasure);
  document.addEventListener("visibilitychange", onVisibilityChange);
  document.fonts?.addEventListener?.("loadingdone", remeasure);
  document.fonts?.ready?.then(remeasure).catch(() => {});
  remeasure();
  const prepareRestart = () => {
    remeasure(); snapshot = null;
    const size = canvasSizeWithinBudget(limits, requested.cols, requested.rows, cellWidth, cellHeight, dpr) ? requested :
      canvasSizeWithinBudget(limits, accepted.cols, accepted.rows, cellWidth, cellHeight, dpr) ? accepted :
        { cols: minCols, rows: minRows };
    return { ...size };
  };
  const setAcceptedSize = (cols, rows) => { accepted = { cols, rows }; };
  return { accept, dispose, hitTest, cellRect, get mappingReady() { return Boolean(snapshot); }, get acceptedSize() { return { ...accepted }; }, get requestedSize() { return { ...requested }; }, prepareRestart, setAcceptedSize, remeasure };
}

function themeColor(value, fallback) {
  return typeof value === "string" && /^#[0-9a-fA-F]{6}$/.test(value) ? value : fallback;
}

function positiveFont(size) {
  return Number.isFinite(size) && size > 0;
}

function blend(foreground, background, alpha) {
  const f = Number.parseInt(foreground.slice(1), 16), b = Number.parseInt(background.slice(1), 16);
  const channel = shift => Math.round(((f >>> shift) & 255) * alpha + ((b >>> shift) & 255) * (1 - alpha));
  return `#${[channel(16), channel(8), channel(0)].map(v => v.toString(16).padStart(2, "0")).join("")}`;
}
