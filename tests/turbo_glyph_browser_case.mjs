// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
import assert from "node:assert/strict";

async function closeContext(context) {
  let timer;
  try {
    await Promise.race([context.close(), new Promise((_, reject) => {
      timer = setTimeout(() => reject(new Error("Glyph context cleanup exceeded 20 seconds")), 20_000);
    })]);
  } finally { clearTimeout(timer); }
}

export async function checkTurboGlyphs(browser, base) {
  const failuresByScale = [];
  for (const dpr of [1, 1.25, 1.5, 2]) {
    const context = await browser.newContext({ viewport: { width: 1200, height: 800 }, deviceScaleFactor: dpr });
    try {
      const page = await context.newPage();
      await page.goto(`${base}/__hold`, { waitUntil: "domcontentloaded", timeout: 20_000 });
      const failures = await page.evaluate(async () => {
        const { createTerminalRenderer } = await import("/turbo/render.js");
        const screen = document.createElement("div"), canvas = document.createElement("canvas"), textarea = document.createElement("textarea");
        const measureContext = document.createElement("canvas").getContext("2d");
        measureContext.font = '16px "Menlo", "SFMono-Regular", Consolas, "Liberation Mono", monospace';
        const measuredCell = measureContext.measureText("M");
        const cellWidth = measuredCell.width || 9.6;
        const cellHeight = Math.ceil((measuredCell.actualBoundingBoxAscent || 12) + (measuredCell.actualBoundingBoxDescent || 4) + 3);
        screen.style.cssText = `position:absolute;left:0;top:0;width:${Math.ceil(80 * cellWidth)}px;height:${22 * cellHeight}px`;
        document.body.append(screen); screen.append(canvas, textarea);
        const resizeRequests = [];
        const renderer = createTerminalRenderer({ canvas, screen, textarea, report() {}, onResize(cols, rows, done) {
          resizeRequests.push({ cols, rows }); done(cols === 80 && rows === 22);
        } });
        if (renderer.requestedSize.cols !== 80 || renderer.requestedSize.rows !== 22) {
          throw new Error(`Renderer fixture requested ${renderer.requestedSize.cols}×${renderer.requestedSize.rows}, expected 80×22.`);
        }
        const frame = { cols: 80, rows: 22, defaultFg: 0xffffff, defaultBg: 0x777777,
          cursor: { visible: false, x: -1, y: -1 },
          cells: Array.from({ length: 1760 }, () => ({ text: " ", fg: 0xffffff, bg: 0x777777, width: 1, attrs: 0, continuation: false })) };
        const put = (x, y, text, attrs = 0) => { frame.cells[y * 80 + x] = { ...frame.cells[y * 80 + x], text, attrs }; };
        for (let y = 1; y <= 4; y++) { put(1, y, "│"); put(3, y, "║"); }
        put(6, 1, "▄"); put(6, 2, "▀");
        put(8, 1, "█"); put(10, 1, "▌"); put(11, 1, "▐");
        put(14, 1, "─\u0301"); put(16, 1, "A"); put(18, 1, "█", 16); put(20, 1, "┼", 2);
        const boxes = [["╭", "╮", "╰", "╯", "─", "│"], ["╔", "╗", "╚", "╝", "═", "║"], ["╒", "╕", "╘", "╛", "═", "│"], ["╓", "╖", "╙", "╜", "─", "║"], ["┏", "┓", "┗", "┛", "━", "┃"], ["┌", "┐", "└", "┘", "─", "│"]];
        boxes.forEach((g, i) => {
          const x = 1 + i * 8, y = 7;
          put(x, y, g[0]); put(x + 5, y, g[1]); put(x, y + 4, g[2]); put(x + 5, y + 4, g[3]);
          for (let dx = 1; dx < 5; dx++) { put(x + dx, y, g[4]); put(x + dx, y + 4, g[4]); }
          for (let dy = 1; dy < 4; dy++) { put(x, y + dy, g[5]); put(x + 5, y + dy, g[5]); }
        });
        renderer.accept(frame);
        const ctx = canvas.getContext("2d"), rect = canvas.getBoundingClientRect();
        ctx.font = '16px "Menlo", "SFMono-Regular", Consolas, "Liberation Mono", monospace';
        const metrics = ctx.measureText("M"), cw = metrics.width;
        const ch = Math.ceil((metrics.actualBoundingBoxAscent || 12) + (metrics.actualBoundingBoxDescent || 4) + 3);
        const X = n => Math.round(n * cw * canvas.width / rect.width), Y = n => Math.round(n * ch * canvas.height / rect.height);
        const pixels = ctx.getImageData(0, 0, canvas.width, canvas.height).data;
        const white = (x, y) => { const p = (y * canvas.width + x) * 4; return pixels[p] > 200 && pixels[p + 1] > 200 && pixels[p + 2] > 200; };
        const errors = [], check = (ok, message) => { if (!ok) errors.push(message); };
        for (const [col, glyph, count] of [[1, "│", 1], [3, "║", 2]]) {
          for (let y = Y(1); y < Y(5); y++) {
            let groups = 0, prior = false;
            for (let x = X(col); x < X(col + 1); x++) { const ink = white(x, y); if (ink && !prior) groups++; prior = ink; }
            if (groups !== count) { check(false, `${glyph} has ${groups} strokes at row pixel ${y}, expected ${count}`); break; }
          }
        }
        const middle = row => Y(row) + Math.floor((Y(row + 1) - Y(row)) / 2);
        for (let y = middle(1); y < middle(2); y++) for (let x = X(6); x < X(7); x++) {
          if (!white(x, y)) { check(false, `▄/▀ shadow gap at (${x},${y})`); y = middle(2); break; }
        }
        for (let y = Y(1); y < Y(2); y++) for (let x = X(8); x < X(9); x++) check(white(x, y), "full block has a gap");
        for (let y = Y(1); y < Y(2); y++) for (let x = X(18); x < X(19); x++) check(!white(x, y), "inverse block ignored foreground/background swap");
        const dimColors = new Set();
        for (let y = Y(1); y < Y(2); y++) for (let x = X(20); x < X(21); x++) {
          const value = pixels[(y * canvas.width + x) * 4];
          if (value !== 0x77) dimColors.add(value);
        }
        check(dimColors.size === 1 && [...dimColors][0] > 0x77 && [...dimColors][0] < 255,
          "dim junction overlaps change the stroke color");
        // Every straight-row join on all three real border families must retain
        // exactly the same foreground columns immediately above and below it.
        boxes.forEach((g, i) => {
          for (const col of [1 + i * 8, 6 + i * 8]) for (const row of [8, 9, 10, 11]) {
            const above = [], below = [];
            for (let x = X(col); x < X(col + 1); x++) { if (white(x, Y(row) - 1)) above.push(x); if (white(x, Y(row))) below.push(x); }
            check(above.length > 0 && JSON.stringify(above) === JSON.stringify(below), `${g[0]} border disconnected at column ${col}, row ${row}`);
          }
        });
        // Ordinary text and multi-scalar graphemes keep the font path. Canvas
        // instrumentation observes that path without replacing its pixel output.
        const drawn = [], original = ctx.fillText;
        ctx.fillText = function(text, ...args) { drawn.push(text); return original.call(this, text, ...args); };
        renderer.accept(frame);
        check(drawn.includes("A") && drawn.includes("─\u0301"), "ordinary text or grapheme bypassed the font path");
        renderer.dispose(); screen.remove();
        return { failures: [...new Set(errors)], resizeRequests };
      });
      if (failures.failures.length) failuresByScale.push({ dpr, failures: failures.failures });
      assert.ok(failures.resizeRequests.every(size => size.cols === 80 && size.rows === 22),
        `DPR ${dpr}: fixture accepts only the synthetic frame's 80×22 mapping`);
    } finally { await closeContext(context); }
  }
  assert.deepEqual(failuresByScale, [], "terminal glyph continuity across device scales");
}
