// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.

import assert from "node:assert/strict";

const timeoutMs = 20_000;
function pixel(data, width, x, y) {
  const at = (y * width + x) * 4;
  return `#${[data[at], data[at + 1], data[at + 2]].map(value => value.toString(16).padStart(2, "0")).join("")}`;
}

export async function checkTurboRender(browser, base) {
  for (const dpr of [1, 1.25, 1.5, 2]) {
    const context = await browser.newContext({ viewport: { width: 1200, height: 800 }, deviceScaleFactor: dpr });
    try {
      const page = await context.newPage();
      await page.goto(`${base}/__hold`, { waitUntil: "domcontentloaded", timeout: timeoutMs });
      const result = await page.evaluate(async () => {
        const { createTerminalRenderer } = await import("/turbo/render.js");
        const screen = document.createElement("div"), canvas = document.createElement("canvas"), textarea = document.createElement("textarea");
        screen.style.cssText = "position:absolute;left:0;top:0;width:1800px;height:900px";
        document.body.append(screen); screen.append(canvas, textarea);
        const renderer = createTerminalRenderer({ canvas, screen, textarea, report() {}, onResize() {} });
        const capture = input => {
          renderer.accept(input);
          const ctx = canvas.getContext("2d");
          return { width: canvas.width, height: canvas.height, pixels: ctx.getImageData(0, 0, canvas.width, canvas.height).data,
            cssWidth: canvas.getBoundingClientRect().width, cssHeight: canvas.getBoundingClientRect().height,
            rect: { left: canvas.getBoundingClientRect().left, top: canvas.getBoundingClientRect().top }, textarea: { left: textarea.style.left, top: textarea.style.top } };
        };
        const base = { cols: 80, rows: 22, defaultFg: 0xffffff, defaultBg: 0x777777,
          cursor: { x: -1, y: -1, visible: false },
          cells: Array.from({ length: 80 * 22 }, () => ({ text: " ", fg: 0xffffff, bg: 0x777777, attrs: 0, width: 1, continuation: false })) };
        const uniform = capture(base);
        const boundary = structuredClone(base);
        for (let y = 0; y < boundary.rows; y++) for (let x = 40; x < boundary.cols; x++) boundary.cells[y * boundary.cols + x].bg = 0x2244cc;
        const split = capture(boundary);
        const span = structuredClone(base);
        span.cells[0] = { text: "界", fg: 0xff0000, bg: 0x777777, attrs: 0, width: 2, continuation: false };
        span.cells[1] = { text: "", fg: 0xff0000, bg: 0x777777, attrs: 0, width: 0, continuation: true };
        span.cells[2] = { text: " ", fg: 0xffffff, bg: 0x2244cc, attrs: 0, width: 1, continuation: false };
        span.cursor = { x: 2, y: 1, visible: true };
        const wide = capture(span);
        const snappedBoundary = Math.round(2 * (wide.cssWidth / 80) * window.devicePixelRatio) / window.devicePixelRatio;
        wide.hits = [renderer.hitTest(wide.rect.left + snappedBoundary - 0.01, wide.rect.top + 1)?.x,
          renderer.hitTest(wide.rect.left + snappedBoundary + 0.01, wide.rect.top + 1)?.x];
        const line = structuredClone(base);
        for (let x = 0; x < 24; x++) line.cells[3 * line.cols + x] = { text: "─", fg: 0x00ffff, bg: 0x777777, attrs: 0, width: 1, continuation: false };
        const boxLine = capture(line);
        renderer.dispose(); screen.remove();
        return { uniform, split, wide, boxLine };
      });

      const { uniform, split, wide, boxLine } = result;
      const expectedGray = "#777777", expectedBlue = "#2244cc", expectedYellow = "#ffff55";
      for (let y = 0; y < uniform.height; y++) for (let x = 0; x < uniform.width; x++) {
        assert.equal(pixel(uniform.pixels, uniform.width, x, y), expectedGray, `DPR ${dpr}: uniform backgrounds cover backing pixel (${x}, ${y})`);
      }
      for (let y = 0; y < split.height; y++) for (let x = 0; x < split.width; x++) {
        const actual = pixel(split.pixels, split.width, x, y);
        assert.ok(actual === expectedGray || actual === expectedBlue, `DPR ${dpr}: adjacent color boundary has no blended or uncovered pixel at (${x}, ${y}): ${actual}`);
      }
      const edge = Math.round(40 * (split.cssWidth / 80) * dpr);
      assert.equal(pixel(split.pixels, split.width, edge - 1, 10), expectedGray, `DPR ${dpr}: pixel left of cell 40 remains gray`);
      assert.equal(pixel(split.pixels, split.width, edge, 10), expectedBlue, `DPR ${dpr}: pixel at cell 40 starts blue`);
      const wideCellWidth = wide.cssWidth / 80;
      const wideStart = Math.round(2 * wideCellWidth * dpr);
      assert.equal(pixel(wide.pixels, wide.width, wideStart + 1, 5), expectedBlue, `DPR ${dpr}: wide glyph clip does not bleed into the adjacent cell`);
      assert.equal(pixel(wide.pixels, wide.width, Math.round(2 * wideCellWidth * dpr) + 1, Math.round((wide.cssHeight / 22 + wide.cssHeight / 22 - 1) * dpr)), expectedYellow,
        `DPR ${dpr}: cursor uses the shared snapped cell edge`);
      assert.ok(Math.abs(Number.parseFloat(wide.textarea.left) - (wide.rect.left + Math.round(2 * wideCellWidth * dpr) / dpr)) < 0.0001,
        `DPR ${dpr}: input proxy follows the painted cell boundary`);

      assert.deepEqual(wide.hits, [1, 2], `DPR ${dpr}: hit testing changes at the painted snapped boundary`);
      const lineY0 = Math.round(3 * (boxLine.cssHeight / 22) * dpr);
      let bestLine = { y: lineY0, count: -1 };
      for (let y = lineY0; y < Math.min(boxLine.height, lineY0 + Math.round(boxLine.cssHeight / 22 * dpr)); y++) {
        let count = 0;
        for (let x = 0; x < Math.round(24 * (boxLine.cssWidth / 80) * dpr); x++) {
          const at = (y * boxLine.width + x) * 4;
          if (boxLine.pixels[at] < 80 && boxLine.pixels[at + 1] > 180 && boxLine.pixels[at + 2] > 180) count++;
        }
        if (count > bestLine.count) bestLine = { y, count };
      }
      assert.ok(bestLine.count > 0, `DPR ${dpr}: box border glyphs draw a cyan horizontal line`);
      for (let column = 1; column < 24; column++) {
        const edge = Math.round(column * (boxLine.cssWidth / 80) * dpr);
        const connected = [edge - 1, edge].some(x => {
          const at = (bestLine.y * boxLine.width + x) * 4;
          return boxLine.pixels[at] < 80 && boxLine.pixels[at + 1] > 180 && boxLine.pixels[at + 2] > 180;
        });
        assert.ok(connected, `DPR ${dpr}: box line stays connected across cell boundary ${column}`);
      }
    } finally {
      await context.close({ timeout: timeoutMs }).catch(async () => context.browser()?.close());
    }
  }
}
