// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.

import assert from "node:assert/strict";

const timeoutMs = 20_000;

async function boundedClose(context) {
  let timer;
  try {
    await Promise.race([
      context.close(),
      new Promise((_, reject) => { timer = setTimeout(() => reject(new Error(`Turbo large-grid context did not close within ${timeoutMs} ms`)), timeoutMs); })
    ]);
  } finally {
    clearTimeout(timer);
  }
}

async function waitForSize(page, width, height, expectedDocument, label, expectedGeometry) {
  const previous = await page.evaluate(() => ({
    geometry: window.__turboPreview.geometry,
    generation: window.__turboPreview.snapshotGeneration,
  }));
  await page.setViewportSize({ width, height });
  await page.waitForFunction(({ width, height, expectedDocument, expectedGeometry, previous }) => {
    const preview = window.__turboPreview;
    if (!preview?.ready || innerWidth !== width || innerHeight !== height || preview.pendingBytes !== 0 ||
        preview.snapshotGeneration <= previous.generation) return false;
    const state = preview.probe();
    if (state.document !== expectedDocument || state.input?.debt) return false;
    const geometry = preview.geometry;
    if (!expectedGeometry) return geometry.cols > 160 && geometry.rows > 60;
    if (expectedGeometry.direction === "grow") {
      return geometry.cols > expectedGeometry.from.cols && geometry.rows > expectedGeometry.from.rows;
    }
    if (expectedGeometry.direction === "shrink") {
      return geometry.cols < expectedGeometry.from.cols && geometry.rows < expectedGeometry.from.rows;
    }
    return geometry.cols === expectedGeometry.size.cols && geometry.rows === expectedGeometry.size.rows;
  }, { width, height, expectedDocument, expectedGeometry, previous }, { timeout: timeoutMs, polling: "raf" }).catch(error => {
    throw new Error(`${label}: viewport resize did not settle: ${error.message}`);
  });
  return page.evaluate(() => {
    const windowRect = document.querySelector(".window").getBoundingClientRect();
    const screen = document.querySelector("#screen"), canvas = document.querySelector("#terminal");
    const canvasRect = canvas.getBoundingClientRect();
    const probe = window.__turboPreview.probe();
    return {
      viewport: { width: innerWidth, height: innerHeight },
      window: { x: windowRect.x, y: windowRect.y, width: windowRect.width, height: windowRect.height },
      screen: { width: screen.clientWidth, height: screen.clientHeight },
      canvas: { width: canvasRect.width, height: canvasRect.height, backingWidth: canvas.width, backingHeight: canvas.height },
      deviceScaleFactor: window.devicePixelRatio,
      geometry: window.__turboPreview.geometry,
      document: probe.document,
      inputDebt: probe.input.debt,
      pendingBytes: window.__turboPreview.pendingBytes,
    };
  });
}

function assertCanvasFitsGrid(result, label) {
  const cellWidth = result.canvas.width / result.geometry.cols;
  const cellHeight = result.canvas.height / result.geometry.rows;
  const rightStrip = result.screen.width - result.canvas.width;
  const bottomStrip = result.screen.height - result.canvas.height;
  assert.ok(rightStrip >= -1 && rightStrip < cellWidth + 1, `${label}: no right-side unused strip beyond one cell (${rightStrip}px vs ${cellWidth}px)`);
  assert.ok(bottomStrip >= -1 && bottomStrip < cellHeight + 1, `${label}: no bottom unused strip beyond one cell (${bottomStrip}px vs ${cellHeight}px)`);
  assert.ok(result.canvas.backingWidth <= 16384 && result.canvas.backingHeight <= 16384, `${label}: backing canvas axes remain within the renderer limit`);
  assert.ok(result.canvas.backingWidth * result.canvas.backingHeight <= 64 * 1024 * 1024, `${label}: backing canvas area remains within the renderer limit`);
}

function assertRestingWindowFits(result, label) {
  assert.deepEqual([result.window.x, result.window.y, result.window.width, result.window.height],
    [48, 48, result.viewport.width - 96, result.viewport.height - 96], `${label}: resting IDE window follows viewport minus its 48px margins`);
}

export async function checkTurboLargeGrid(browser, base) {
  const context = await browser.newContext({ viewport: { width: 1200, height: 800 }, deviceScaleFactor: 2 });
  try {
    await context.addInitScript(() => {
      let ratio = window.devicePixelRatio;
      Object.defineProperty(window, "devicePixelRatio", { configurable: true, get: () => ratio });
      Object.defineProperty(window, "__setTestDevicePixelRatio", { value: value => {
        ratio = value;
        window.dispatchEvent(new Event("resize"));
      } });
    });
    const page = await context.newPage();
    const response = await page.goto(`${base}/turbo/?test=1`, { waitUntil: "domcontentloaded", timeout: timeoutMs });
    assert.equal(response?.status(), 200, "Turbo preview page responds successfully");
    await page.waitForFunction(() => window.__turboPreview?.ready === true, null, { timeout: timeoutMs, polling: "raf" });
    const documentBefore = await page.evaluate(() => window.__turboPreview.probe().document);

    const medium = await waitForSize(page, 2400, 1600, documentBefore, "medium large viewport");
    assert.ok(medium.geometry.cols > 160 && medium.geometry.rows > 60, "2400×1600 viewport expands both axes beyond the former 160×60 clamp");
    assertRestingWindowFits(medium, "2400×1600");
    assertCanvasFitsGrid(medium, "2400×1600");

    const large = await waitForSize(page, 3600, 2200, documentBefore, "large viewport", { direction: "grow", from: medium.geometry });
    assert.ok(large.geometry.cols > medium.geometry.cols && large.geometry.rows > medium.geometry.rows, "3600×2200 viewport grows the accepted grid on both axes");
    assert.ok(large.geometry.cols > 160 && large.geometry.rows > 60, "large viewport remains beyond the former grid clamp");
    assertRestingWindowFits(large, "3600×2200");
    assertCanvasFitsGrid(large, "3600×2200");

    const shrunken = await waitForSize(page, 1200, 800, documentBefore, "shrunken viewport", { direction: "shrink", from: large.geometry });
    assert.ok(shrunken.geometry.cols < large.geometry.cols && shrunken.geometry.rows < large.geometry.rows, "shrinking the viewport reduces the accepted grid");
    assert.equal(shrunken.document, documentBefore, "shrinking preserves the C source");
    assert.equal(shrunken.pendingBytes, 0, "shrinking leaves no pending browser input");
    assert.equal(shrunken.inputDebt, false, "shrinking leaves no C input debt");

    const regrown = await waitForSize(page, 3600, 2200, documentBefore, "regrown viewport", { direction: "same", size: large.geometry });
    assert.deepEqual(regrown.geometry, large.geometry, "growing again restores the large accepted grid");
    assertRestingWindowFits(regrown, "regrown 3600×2200");
    assertCanvasFitsGrid(regrown, "regrown 3600×2200");
    assert.equal(regrown.document, documentBefore, "growing preserves the C source");
    assert.equal(regrown.pendingBytes, 0, "growing leaves no pending browser input");
    assert.equal(regrown.inputDebt, false, "growing leaves no C input debt");

    const accepted = regrown.geometry;
    await page.evaluate(() => window.__setTestDevicePixelRatio(1));
    await page.waitForFunction(() => window.__turboPreview.ready && window.devicePixelRatio === 1 &&
      window.__turboPreview.snapshotGeneration > 0, null, { timeout: timeoutMs, polling: "raf" });
    await page.locator("#screen").evaluate(node => { node.style.width = "8500px"; });
    await page.waitForFunction(cols => window.__turboPreview.geometry.cols > cols, accepted.cols,
      { timeout: timeoutMs, polling: "raf" });
    const wideAccepted = await page.evaluate(() => ({ geometry: window.__turboPreview.geometry,
      canvas: { width: document.querySelector("#terminal").width, height: document.querySelector("#terminal").height },
      document: window.__turboPreview.probe().document }));
    const generationBeforeDprRefusal = await page.evaluate(() => window.__turboPreview.snapshotGeneration);
    await page.evaluate(() => window.__setTestDevicePixelRatio(2));
    await page.waitForFunction(() => {
      const status = document.querySelector("#status");
      return !status.hidden && status.classList.contains("notice") && status.textContent.includes("too large to render safely");
    }, null, { timeout: timeoutMs, polling: "raf" });
    const refusedCanvas = await page.evaluate(() => ({ geometry: window.__turboPreview.geometry,
      canvas: { width: document.querySelector("#terminal").width, height: document.querySelector("#terminal").height },
      document: window.__turboPreview.probe().document, inputDebt: window.__turboPreview.probe().input.debt,
      pendingBytes: window.__turboPreview.pendingBytes, generation: window.__turboPreview.snapshotGeneration }));
    assert.deepEqual(refusedCanvas.geometry, wideAccepted.geometry, "DPR-scaled canvas-axis refusal preserves the accepted cell mapping");
    assert.deepEqual(refusedCanvas.canvas, wideAccepted.canvas, "DPR refusal preserves the previous canvas backing dimensions");
    assert.ok(refusedCanvas.generation > generationBeforeDprRefusal, "the accepted frame continues rendering after DPR refusal");
    assert.equal(refusedCanvas.document, documentBefore, "DPR-scaled canvas refusal preserves the C source");
    assert.equal(refusedCanvas.inputDebt, false, "DPR-scaled canvas refusal leaves no C input debt");
    assert.equal(refusedCanvas.pendingBytes, 0, "DPR-scaled canvas refusal emits no terminal bytes");

    const previousLimitNotice = await page.locator("#status").textContent();
    const beforeGridRefusalGeneration = await page.evaluate(() => window.__turboPreview.snapshotGeneration);
    await page.locator("#screen").evaluate(node => { node.style.width = "50000px"; });
    await page.waitForFunction(({ previousNotice, generation }) => {
      const status = document.querySelector("#status");
      return !status.hidden && status.classList.contains("notice") && status.textContent === previousNotice &&
        window.__turboPreview.snapshotGeneration > generation;
    }, { previousNotice: previousLimitNotice, generation: beforeGridRefusalGeneration }, { timeout: timeoutMs, polling: "raf" });
    const refused = await page.evaluate(() => ({
      geometry: window.__turboPreview.geometry,
      document: window.__turboPreview.probe().document,
      inputDebt: window.__turboPreview.probe().input.debt,
      pendingBytes: window.__turboPreview.pendingBytes,
    }));
    assert.deepEqual(refused.geometry, wideAccepted.geometry, "over-budget geometry preserves the last accepted cell mapping");
    assert.equal(refused.document, documentBefore, "over-budget geometry preserves the C source");
    assert.equal(refused.inputDebt, false, "over-budget geometry leaves no C input debt");
    assert.equal(refused.pendingBytes, 0, "over-budget geometry produces no terminal input bytes");

    await page.locator("#screen").evaluate(node => { node.style.width = ""; });
    await page.evaluate(() => window.__setTestDevicePixelRatio(2));
    await page.waitForFunction(size => window.__turboPreview.ready &&
      window.__turboPreview.geometry.cols === size.cols && window.__turboPreview.geometry.rows === size.rows,
    accepted, { timeout: timeoutMs, polling: "raf" });
    await page.waitForFunction(() => document.querySelector("#status").hidden, null,
      { timeout: timeoutMs, polling: "raf" });
    const final = await page.evaluate(() => ({ geometry: window.__turboPreview.geometry, document: window.__turboPreview.probe().document }));
    assert.deepEqual(final.geometry, accepted, "returning under the grid budget retains the accepted viewport mapping");
    assert.equal(final.document, documentBefore, "returning under the grid budget preserves the C source");
    return { medium, large, shrunken, regrown, wideAccepted, refusedCanvas };
  } finally {
    await boundedClose(context);
  }
}
