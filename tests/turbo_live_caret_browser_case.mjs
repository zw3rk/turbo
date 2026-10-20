// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.

import assert from "node:assert/strict";

const timeoutMs = 20_000;

async function bounded(promise, label) {
  let timer;
  try {
    return await Promise.race([
      promise,
      new Promise((_, reject) => {
        timer = setTimeout(() => reject(new Error(`${label} exceeded ${timeoutMs} ms`)), timeoutMs);
      })
    ]);
  } finally {
    clearTimeout(timer);
  }
}

async function closeContext(context) {
  await bounded(context.close(), "Turbo live-caret context cleanup");
}

async function readCaret(page) {
  return bounded(page.evaluate(() => {
    const preview = window.__turboPreview;
    const cursor = preview?.cursor;
    const canvas = document.querySelector("#terminal");
    const screen = document.querySelector("#screen");
    const textarea = document.querySelector("#editor-input");
    if (!cursor?.visible || !cursor.cell || !canvas || !screen || !textarea) return null;

    const canvasRect = canvas.getBoundingClientRect();
    const screenRect = screen.getBoundingClientRect();
    const originX = canvasRect.left - screenRect.left + screen.scrollLeft;
    const originY = canvasRect.top - screenRect.top + screen.scrollTop;
    const scaleX = canvas.width / canvasRect.width;
    const scaleY = canvas.height / canvasRect.height;
    const image = canvas.getContext("2d").getImageData(0, 0, canvas.width, canvas.height);
    const yellowCount = (cssLeft, cssTop, cssWidth, cssHeight) => {
      const left = Math.max(0, Math.floor((cssLeft - originX) * scaleX));
      const top = Math.max(0, Math.floor((cssTop - originY) * scaleY));
      const right = Math.min(canvas.width, Math.ceil((cssLeft - originX + cssWidth) * scaleX));
      const bottom = Math.min(canvas.height, Math.ceil((cssTop - originY + cssHeight) * scaleY));
      let count = 0;
      for (let y = top; y < bottom; y++) for (let x = left; x < right; x++) {
        const at = (y * canvas.width + x) * 4;
        if (image.data[at] === 255 && image.data[at + 1] === 255 && image.data[at + 2] === 85 && image.data[at + 3] === 255) count++;
      }
      return { count, pixels: Math.max(0, right - left) * Math.max(0, bottom - top) };
    };

    const cell = cursor.cell;
    const proxy = textarea.getBoundingClientRect();
    const expectedLeft = canvasRect.left + cell.left - originX;
    const expectedTop = canvasRect.top + cell.top - originY;
    return {
      cursor: { x: cursor.x, y: cursor.y, visible: cursor.visible, generation: cursor.generation },
      snapshotGeneration: preview.snapshotGeneration,
      cell: { left: cell.left, top: cell.top, width: cell.width, height: cell.height },
      current: yellowCount(cell.left, cell.top, cell.width, cell.height),
      previous: yellowCount(cell.left - cell.width, cell.top, cell.width, cell.height),
      next: yellowCount(cell.left + cell.width, cell.top, cell.width, cell.height),
      stripePixels: Math.floor(cell.width * scaleX),
      proxy: { left: proxy.left, top: proxy.top, expectedLeft, expectedTop },
      canvas: { width: canvas.width, height: canvas.height, scaleX, scaleY },
      scroll: { left: screen.scrollLeft, top: screen.scrollTop }
    };
  }), "read actual C caret pixels and proxy geometry");
}

async function waitForLiveCaret(page) {
  await bounded(page.waitForFunction(() => {
    const cursor = window.__turboPreview?.cursor;
    return window.__turboPreview?.ready === true && cursor?.visible === true && cursor.cell !== null;
  }, null, { timeout: timeoutMs, polling: "raf" }), "initial real-Wasm caret");
}

export async function checkTurboLiveCaret(browser, base) {
  for (const dpr of [1, 2]) {
    const context = await bounded(browser.newContext({
      viewport: { width: 1100, height: 760 },
      deviceScaleFactor: dpr
    }), `DPR ${dpr} browser context creation`);
    try {
      const page = await bounded(context.newPage(), `DPR ${dpr} page creation`);
      await bounded(page.goto(`${base}/turbo/?test=1`, { waitUntil: "domcontentloaded", timeout: timeoutMs }), `DPR ${dpr} real Wasm page load`);
      await waitForLiveCaret(page);

      const initial = await bounded(page.evaluate(() => ({
        state: window.__turboPreview.probe(),
        screen: window.__turboPreview.screen,
        geometry: window.__turboPreview.geometry,
        dpr: devicePixelRatio
      })), `DPR ${dpr} initial C state`);
      assert.equal(initial.dpr, dpr, `DPR ${dpr}: browser context uses requested device scale`);
      assert.match(initial.state.document, /#include <stdio\.h>/, `DPR ${dpr}: live C document is the real seeded hello source`);
      assert.equal(initial.screen[1].trim(), "", `DPR ${dpr}: second C source line is blank`);
      const initialCaret = await readCaret(page);
      assert.ok(initialCaret, `DPR ${dpr}: real C cursor is visible after boot`);
      assert.equal(initialCaret.cursor.generation, initialCaret.snapshotGeneration, `DPR ${dpr}: cursor and pixels come from the same C snapshot`);
      assert.ok(initialCaret.current.count >= initialCaret.stripePixels,
        `DPR ${dpr}: boot caret paints bright yellow pixels in its snapshot cell`);

      const textarea = page.locator("#editor-input");
      await bounded(textarea.focus(), `DPR ${dpr} editor focus`);
      await bounded(page.keyboard.press("Home"), `DPR ${dpr} move to start of first source line`);
      const beforeDown = await bounded(page.evaluate(() => window.__turboPreview.snapshotGeneration), `DPR ${dpr} cursor generation read`);
      await bounded(page.keyboard.press("ArrowDown"), `DPR ${dpr} move to blank second source line`);
      await bounded(page.waitForFunction(({ generation, document }) => {
        const preview = window.__turboPreview, state = preview?.probe(), cursor = preview?.cursor;
        return preview?.snapshotGeneration > generation && preview.pendingBytes === 0 && state?.input?.debt === false &&
          state.document === document && cursor?.x === 0 && cursor?.y === 1 &&
          cursor.visible === true && preview.screen?.[1]?.trim() === "";
      }, { generation: beforeDown, document: initial.state.document }, { timeout: timeoutMs, polling: "raf" }),
      `DPR ${dpr} keyboard movement to blank second line`);

      const blankLine = await bounded(page.evaluate(() => ({
        state: window.__turboPreview.probe(), cursor: window.__turboPreview.cursor,
        screen: window.__turboPreview.screen
      })), `DPR ${dpr} blank-line state`);
      assert.equal(blankLine.state.document, initial.state.document, `DPR ${dpr}: cursor movement leaves source unchanged`);
      assert.equal(blankLine.cursor.x, 0);
      assert.equal(blankLine.cursor.y, 1);
      assert.equal(blankLine.screen[1].trim(), "");

      const generationBeforeX = await bounded(page.evaluate(() => window.__turboPreview.snapshotGeneration), `DPR ${dpr} pre-insertion generation`);
      await bounded(page.keyboard.press("X"), `DPR ${dpr} type ASCII X in blank line two`);
      const expectedDocument = initial.state.document.replace("\n\n", "\nX\n");
      assert.notEqual(expectedDocument, initial.state.document, `DPR ${dpr}: seeded source has the expected blank line`);
      await bounded(page.waitForFunction(({ generation, document }) => {
        const preview = window.__turboPreview, state = preview?.probe(), cursor = preview?.cursor;
        return preview?.snapshotGeneration > generation && preview.pendingBytes === 0 && state?.input?.debt === false &&
          state.document === document && cursor?.x === 1 && cursor?.y === 1 && cursor.visible === true &&
          cursor.generation === preview.snapshotGeneration;
      }, { generation: generationBeforeX, document: expectedDocument }, { timeout: timeoutMs, polling: "raf" }),
      `DPR ${dpr} exact C document and caret after insertion`);

      const afterX = await readCaret(page);
      assert.ok(afterX, `DPR ${dpr}: inserted text retains a live cursor mapping`);
      assert.equal(afterX.cursor.x, 1);
      assert.equal(afterX.cursor.y, 1);
      assert.equal(afterX.cursor.generation, afterX.snapshotGeneration);
      assert.ok(afterX.current.count >= afterX.stripePixels,
        `DPR ${dpr}: bright yellow C caret pixels cover the actual snapshot cell`);
      assert.equal(afterX.previous.count, 0, `DPR ${dpr}: the prior blank-line cell no longer carries the caret`);
      assert.equal(afterX.next.count, 0, `DPR ${dpr}: adjacent blank cell has no stray caret pixels`);
      assert.ok(Math.abs(afterX.proxy.left - afterX.proxy.expectedLeft) <= 1,
        `DPR ${dpr}: textarea proxy left tracks painted C cell (${afterX.proxy.left} vs ${afterX.proxy.expectedLeft})`);
      assert.ok(Math.abs(afterX.proxy.top - afterX.proxy.expectedTop) <= 1,
        `DPR ${dpr}: textarea proxy top tracks painted C cell (${afterX.proxy.top} vs ${afterX.proxy.expectedTop})`);

      const final = await bounded(page.evaluate(() => window.__turboPreview.probe()), `DPR ${dpr} final input-debt state`);
      assert.equal(final.document, expectedDocument, `DPR ${dpr}: exact real document bytes after keyboard input`);
      assert.equal(final.input.debt, false, `DPR ${dpr}: C input debt is drained`);
      assert.equal(await bounded(page.evaluate(() => window.__turboPreview.pendingBytes), `DPR ${dpr} pending browser input read`), 0,
        `DPR ${dpr}: browser input queue is drained`);
    } finally {
      await closeContext(context);
    }
  }
}
