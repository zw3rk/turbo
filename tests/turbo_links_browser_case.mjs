// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.

import assert from "node:assert/strict";

const timeoutMs = 20_000;
const licenseUrl = "https://www.apache.org/licenses/LICENSE-2.0";

async function boundedClose(context) {
  let timer;
  try {
    await Promise.race([
      context.close(),
      new Promise((_, reject) => { timer = setTimeout(() => reject(new Error(`Turbo link context did not close within ${timeoutMs} ms`)), timeoutMs); })
    ]);
  } finally { clearTimeout(timer); }
}

async function boundedEvaluate(locator, fn, label) {
  let timer;
  try {
    return await Promise.race([
      locator.evaluate(fn),
      new Promise((_, reject) => { timer = setTimeout(() => reject(new Error(`${label} exceeded ${timeoutMs} ms`)), timeoutMs); })
    ]);
  } finally { clearTimeout(timer); }
}

async function idle(page, label) {
  await page.waitForFunction(() => {
    const preview = window.__turboPreview;
    return preview?.ready && preview.pendingBytes === 0 && preview.probe().input.debt === false;
  }, null, { timeout: timeoutMs, polling: "raf" }).catch(error => {
    throw new Error(`${label}: preview input did not settle: ${error.message}`);
  });
}

async function press(page, key) {
  const before = await page.evaluate(() => window.__turboPreview.snapshotGeneration);
  await page.keyboard.press(key);
  await idle(page, `after ${key}`);
  await page.waitForFunction(generation => window.__turboPreview.snapshotGeneration > generation,
    before, { timeout: timeoutMs, polling: "raf" });
}

export async function checkTurboLinks(browser, base) {
  const context = await browser.newContext({ viewport: { width: 1200, height: 800 } });
  try {
    const page = await context.newPage();
    const errors = [];
    page.on("pageerror", error => errors.push(error.message));
    await context.route(licenseUrl, route => route.fulfill({
      status: 200, contentType: "text/html", body: "<!doctype html><title>License fixture</title><p>Routed license target</p>"
    }));
    const response = await page.goto(`${base}/turbo/?test=1`, { waitUntil: "domcontentloaded", timeout: timeoutMs });
    assert.equal(response?.status(), 200);
    await page.waitForFunction(() => window.__turboPreview?.ready, null, { timeout: timeoutMs, polling: "raf" });
    await idle(page, "initial page");
    const original = await page.evaluate(() => window.__turboPreview.probe().document);
    await page.locator("#editor-input").focus();
    await press(page, "F10");
    await press(page, "Enter");

    const link = page.locator(`.turbo-link-overlay a[href="${licenseUrl}"]`);
    await link.waitFor({ state: "attached", timeout: timeoutMs });
    assert.equal(await link.getAttribute("target"), "_blank");
    assert.match(await link.getAttribute("rel"), /noopener/);
    assert.match(await link.getAttribute("aria-label"), /Apache/i, "anchor has an accessible label from the visible About text");
    const before = await link.boundingBox();
    assert.ok(before && before.width > 0 && before.height > 0, "link covers the snapped About text run");
    await page.bringToFront();
    const stableWhileFocused = await boundedEvaluate(link, async anchor => {
      anchor.focus();
      const original = anchor;
      await new Promise(resolve => requestAnimationFrame(() => requestAnimationFrame(resolve)));
      return original.isConnected && document.activeElement === original;
    }, "focused About link frame check");
    assert.equal(stableWhileFocused, true, "new frames preserve the focused anchor node");

    // Observe context pages because rel=noopener intentionally removes the
    // popup's relationship to its source page.
    const popupPromise = context.waitForEvent("page", { timeout: timeoutMs });
    await page.bringToFront();
    await page.mouse.move(before.x + before.width / 2, before.y + before.height / 2);
    await page.mouse.down();
    const stableDuringPress = await boundedEvaluate(link, async anchor => {
      const original = anchor;
      await new Promise(resolve => requestAnimationFrame(() => requestAnimationFrame(resolve)));
      const rect = original.getBoundingClientRect();
      return original.isConnected && document.elementFromPoint(rect.left + rect.width / 2, rect.top + rect.height / 2) === original;
    }, "pressed About link frame check");
    assert.equal(stableDuringPress, true, "new frames preserve the pressed anchor under the pointer");
    await page.mouse.up();
    const popup = await popupPromise;
    await popup.waitForURL(licenseUrl, { waitUntil: "domcontentloaded", timeout: timeoutMs });
    assert.equal(await popup.evaluate(() => window.opener === null), true, "external link has no DOM opener reference");
    assert.equal(new URL(popup.url()).hostname, "www.apache.org");
    assert.equal(await popup.title(), "License fixture", "click opens the URI through the context's safe local route");
    await popup.close();
    await page.bringToFront();
    assert.equal(await page.evaluate(() => window.__turboPreview.probe().document), original, "opening the link leaves C source unchanged");

    const resizeGeneration = await page.evaluate(() => window.__turboPreview.snapshotGeneration);
    // Cross the responsive page-margin breakpoint so the canvas origin moves;
    // a wider desktop keeps the same origin and does not exercise link tracking.
    await page.setViewportSize({ width: 550, height: 420 });
    await page.waitForFunction(({ generation, x, y }) => {
      const preview = window.__turboPreview;
      const anchor = document.querySelector('.turbo-link-overlay a[href="https://www.apache.org/licenses/LICENSE-2.0"]');
      if (!preview?.ready || preview.snapshotGeneration <= generation || preview.pendingBytes !== 0 ||
          preview.probe().input.debt || !anchor?.isConnected) return false;
      const rect = anchor.getBoundingClientRect();
      return Math.abs(rect.left - x) > 1 || Math.abs(rect.top - y) > 1;
    }, { generation: resizeGeneration, x: before.x, y: before.y }, { timeout: timeoutMs, polling: "raf" });
    await idle(page, "after viewport resize");
    const moved = await link.boundingBox();
    assert.ok(moved && before && (Math.abs(moved.x - before.x) > 1 || Math.abs(moved.y - before.y) > 1),
      "link overlay follows the terminal after a viewport resize");

    await page.locator("#editor-input").focus();
    await press(page, "Escape");
    await page.waitForFunction(() => document.querySelectorAll(".turbo-link-overlay a").length === 0,
      null, { timeout: timeoutMs, polling: "raf" });
    await idle(page, "after closing About");
    assert.equal(await page.evaluate(() => window.__turboPreview.probe().document), original, "opening and closing About does not edit source");
    const rejected = await page.evaluate(async () => {
      const { createTerminalLinks } = await import("/turbo/links.js");
      const screen = document.createElement("div"), canvas = document.createElement("canvas");
      document.body.append(screen); screen.append(canvas);
      const links = createTerminalLinks({ screen, canvas, renderer: { cellRect: () => ({ left: 0, top: 0, width: 8, height: 16 }) } });
      const frame = { cols: 80, cells: [{ text: "bad", continuation: false }], links: [
        { row: 0, col: 0, length: 1, uri: "javascript:alert(1)" },
        { row: 0, col: 1, length: 1, uri: "data:text/html,unsafe" }
      ] };
      links.accept(frame);
      const count = screen.querySelectorAll("a").length;
      links.dispose(); screen.remove();
      return count;
    });
    assert.equal(rejected, 0, "overlay rejects unsafe link protocols");
    await page.locator("#editor-input").focus();
    await press(page, "F10");
    await press(page, "Enter");
    await link.waitFor({ state: "attached", timeout: timeoutMs });
    await page.evaluate(() => window.dispatchEvent(new PageTransitionEvent("pagehide", { persisted: false })));
    await page.waitForFunction(() => window.__turboPreview?.running === false &&
      document.querySelectorAll(".turbo-link-overlay a").length === 0,
    null, { timeout: timeoutMs, polling: "raf" });
    assert.deepEqual(errors, [], "page has no uncaught JavaScript errors");
  } finally {
    await boundedClose(context);
  }
}
