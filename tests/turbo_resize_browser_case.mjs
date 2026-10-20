// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.

import assert from "node:assert/strict";

const timeout = 20_000;

async function fittedSource(page) {
  await page.waitForFunction(() => {
    const preview = window.__turboPreview;
    if (!preview?.ready) return false;
    const state = preview.probe(), source = state.windows.find(w => w.scope === 1);
    return state.cols === preview.geometry.cols && state.rows === preview.geometry.rows &&
      source?.maximized && source.x === 20 && source.y === 1 &&
      source.w === state.cols - 20 && source.h === state.rows - 2 && !state.input.debt;
  }, null, { timeout });
}

export async function checkTurboResize(browser, base) {
  const context = await browser.newContext({ viewport: { width: 900, height: 620 } });
  try {
    const page = await context.newPage();
    await page.goto(`${base}/turbo/?test=1`, { waitUntil: "domcontentloaded", timeout });
    await fittedSource(page);
    const before = await page.evaluate(() => window.__turboPreview.probe().document);
    await page.locator("#fullscreen").click();
    await page.mouse.move(300, 200);
    for (const size of [{ width: 1200, height: 800 }, { width: 600, height: 460 }, { width: 1500, height: 1000 }]) {
      await page.setViewportSize(size);
      await fittedSource(page);
      assert.equal(await page.evaluate(() => window.__turboPreview.probe().document), before,
        "viewport resize preserves the real source document");
    }
    await page.keyboard.press("Escape"); // Restore the outer window.
    await fittedSource(page);
    await page.locator("#editor-input").focus();
    await page.keyboard.press("F3");
    await page.waitForFunction(() => window.__turboPreview.probe().windows.some(w => w.scope !== 1), null, { timeout });
    const count = await page.evaluate(() => window.__turboPreview.probe().windows.length);
    await page.setViewportSize({ width: 1000, height: 700 });
    await fittedSource(page);
    assert.equal(await page.evaluate(() => window.__turboPreview.probe().windows.length), count,
      "resizing preserves the open C file dialog");
    await page.keyboard.insertText("resize-modal-check.c");
    await page.keyboard.press("Escape");
    await page.waitForFunction(() => window.__turboPreview.probe().windows.length === 1, null, { timeout });
    assert.equal(await page.evaluate(() => window.__turboPreview.probe().document), before,
      "typing in the resized modal never reaches the source");
    await page.keyboard.press("F5");
    await page.waitForFunction(() => window.__turboPreview.probe().windows[0].maximized === false, null, { timeout });
    await page.setViewportSize({ width: 1400, height: 1000 });
    await page.waitForFunction(() => window.__turboPreview.ready && !window.__turboPreview.probe().input.debt, null, { timeout });
    assert.equal(await page.evaluate(() => window.__turboPreview.probe().windows[0].maximized), false,
      "browser resize respects a deliberate source-window restore");
  } finally {
    let timer;
    try { await Promise.race([context.close(), new Promise((_, reject) => { timer = setTimeout(() => reject(new Error("Resize context cleanup timed out")), timeout); })]); }
    finally { clearTimeout(timer); }
  }
}
