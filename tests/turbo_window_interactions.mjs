// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.

import assert from "node:assert/strict";

const timeoutMs = 20_000;

async function closeWithin(context) {
  let timer;
  try {
    await Promise.race([
      context.close(),
      new Promise((_, reject) => { timer = setTimeout(() => reject(new Error(`Turbo window context did not close within ${timeoutMs} ms`)), timeoutMs); })
    ]);
  } finally {
    clearTimeout(timer);
  }
}

async function viewportRect(page) {
  return page.evaluate(() => {
    const rect = document.querySelector(".window").getBoundingClientRect();
    return { x: rect.x, y: rect.y, width: rect.width, height: rect.height, viewportWidth: innerWidth, viewportHeight: innerHeight };
  });
}

function assertFillsViewport(rect, label) {
  assert.deepEqual([rect.x, rect.y, rect.width, rect.height], [0, 0, rect.viewportWidth, rect.viewportHeight], `${label}: expanded IDE follows browser content bounds`);
}

export async function checkTurboWindowInteractions(browser, base) {
  const context = await browser.newContext({ viewport: { width: 900, height: 620 } });
  try {
    const page = await context.newPage();
    const response = await page.goto(`${base}/turbo/?test=1`, { waitUntil: "domcontentloaded", timeout: timeoutMs });
    assert.equal(response?.status(), 200, "Turbo preview page responds successfully");
    await page.waitForFunction(() => window.__turboPreview?.ready === true, null, { timeout: timeoutMs });

    const window = page.locator(".window");
    const titlebar = page.locator(".titlebar");
    const expand = page.locator("#fullscreen");
    await expand.click();
    await page.mouse.move(700, 300);
    await page.waitForFunction(() => document.querySelector(".window").classList.contains("is-maximized"));
    await page.waitForFunction(() => document.querySelector(".titlebar").getBoundingClientRect().bottom <= 1);

    // The first IDE row remains clickable from its normal text baseline; it
    // does not trigger the titlebar reveal because it is below the 2px edge.
    await page.mouse.move(40, 16);
    assert.ok((await titlebar.boundingBox()).y < 0, "moving across the IDE menu row does not reveal the titlebar");
    const menuHit = await page.evaluate(() => {
      const element = document.elementFromPoint(40, 16);
      return element?.closest("#terminal")?.id || element?.closest("#screen")?.id;
    });
    assert.ok(menuHit, "the hidden titlebar leaves the IDE menu row exposed");
    const sourceBeforeMenu = await page.evaluate(() => window.__turboPreview.probe().document);
    await page.mouse.click(40, 16);
    assert.ok((await titlebar.boundingBox()).y < 0, "clicking the IDE menu row keeps the titlebar hidden");
    await page.keyboard.press("Enter");
    await page.waitForFunction(() => {
      const preview = window.__turboPreview;
      const state = preview?.probe();
      return state?.windows?.some(scope => scope.scope !== 1) && preview.pendingBytes === 0 && !state.input?.debt;
    }, null, { timeout: timeoutMs });
    const openedFileDialog = await page.evaluate(() => ({
      document: window.__turboPreview.probe().document,
      windows: window.__turboPreview.probe().windows,
      pendingBytes: window.__turboPreview.pendingBytes,
      inputDebt: window.__turboPreview.probe().input.debt,
    }));
    assert.equal(openedFileDialog.document, sourceBeforeMenu, "the actual File menu Open action preserves the editor source");
    assert.equal(openedFileDialog.pendingBytes, 0, "File menu activation drains browser input");
    assert.equal(openedFileDialog.inputDebt, false, "the Open dialog leaves no terminal input debt");
    assert.ok(openedFileDialog.windows.some(scope => scope.scope !== 1), "Enter on the actual File menu opens its scoped Open dialog");

    await page.mouse.move(40, 1);
    await page.waitForFunction(() => document.querySelector(".titlebar").getBoundingClientRect().top >= 0);
    await page.mouse.move(40, 17);
    assert.ok((await titlebar.boundingBox()).y >= 0, "edge reveal stays active across the full exposed titlebar");
    assert.equal(await page.evaluate(() => getComputedStyle(document.querySelector(".titlebar")).boxShadow), "none", "expanded titlebar has no floating shadow");
    const buttonBox = await expand.boundingBox();
    await page.mouse.click(buttonBox.x + buttonBox.width / 2, buttonBox.y + buttonBox.height / 2);
    await page.waitForFunction(() => !document.querySelector(".window").classList.contains("is-maximized"));
    await expand.click();
    await page.mouse.move(700, 300);
    await page.waitForFunction(() => document.querySelector(".window").classList.contains("is-maximized") && document.querySelector(".titlebar").getBoundingClientRect().bottom <= 1);

    for (const size of [{ width: 280, height: 360 }, { width: 1360, height: 920 }]) {
      await page.setViewportSize(size);
      await page.waitForFunction(({ width, height }) => innerWidth === width && innerHeight === height, size);
      assertFillsViewport(await viewportRect(page), `${size.width}×${size.height}`);
    }
    assert.equal(await window.evaluate(node => node.classList.contains("is-maximized")), true, "resizing preserves expanded state");
  } finally {
    await closeWithin(context);
  }
}
