// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.

import assert from "node:assert/strict";

const timeoutMs = 20_000;

async function waitIdle(page, label) {
  await page.waitForFunction(() => {
    const preview = window.__turboPreview;
    const state = preview?.probe();
    return preview?.ready && preview.pendingBytes === 0 && state?.input?.debt === false &&
      Array.isArray(preview.screen);
  }, null, { timeout: timeoutMs, polling: "raf" }).catch(error => {
    throw new Error(`${label}: input or frame did not settle: ${error.message}`);
  });
}

async function probe(page) {
  return page.evaluate(() => ({
    ...window.__turboPreview.probe(),
    screen: window.__turboPreview.screen,
  }));
}

async function press(page, key, label = key) {
  const generation = await page.evaluate(() => window.__turboPreview.snapshotGeneration);
  await page.locator("#editor-input").focus();
  await page.keyboard.press(key);
  await waitIdle(page, label);
  await page.waitForFunction(previous =>
    window.__turboPreview?.snapshotGeneration > previous, generation,
  { timeout: timeoutMs, polling: "raf" });
}

async function waitModal(page, sourceId) {
  await page.waitForFunction(id => {
    const preview = window.__turboPreview;
    if (!preview?.ready) return false;
    const state = preview.probe();
    return !state.input.debt && Array.isArray(preview.screen) &&
      state.windows.some(window => window.view_id !== id) &&
      preview.screen.join("\n").includes("F1");
  }, sourceId, { timeout: timeoutMs, polling: "raf" });
    const state = await probe(page);
  const modal = state.windows.find(window => window.view_id !== sourceId);
  assert.ok(modal, "F1 created a real C Help window");
  return { state, modal, text: state.screen.join("\n") };
}

async function cellPoint(page, col, row) {
  return page.evaluate(({ col, row }) => {
    const canvas = document.querySelector("#terminal");
    const rect = canvas.getBoundingClientRect();
    const { cols, rows } = window.__turboPreview.geometry;
    return {
      x: rect.left + (col + 0.5) * rect.width / cols,
      y: rect.top + (row + 0.5) * rect.height / rows,
    };
  }, { col, row });
}

function visibleRightArrow(screen, modal) {
  const row = Array.from(screen[modal.y + modal.h - 1] ?? "");
  for (let col = modal.x + modal.w - 1; col >= modal.x; col--) {
    if (row[col] === "▶" || row[col] === ">") return col;
  }
  throw new Error("The rendered Help bottom row has no visible horizontal-scroll right arrow");
}

function assertDesktopFit(state, modal) {
  assert.ok(modal.x >= 0 && modal.y >= 1 && modal.w > 0 && modal.h > 0,
    "Help has a nonempty rectangle inside the desktop origin");
  assert.ok(modal.x + modal.w <= state.cols && modal.y + modal.h <= state.rows - 1,
    "the complete modal stays inside the desktop below the menu/status rows");
}

async function closeWithin(context) {
  let timer;
  try {
    await Promise.race([
      context.close(),
      new Promise((_, reject) => {
        timer = setTimeout(() => reject(new Error("Help browser context cleanup timed out")), timeoutMs);
      }),
    ]);
  } finally {
    clearTimeout(timer);
  }
}

export async function checkTurboHelpDocks(browser, base) {
  const context = await browser.newContext({ viewport: { width: 1200, height: 800 } });
  try {
    const page = await context.newPage();
    await page.goto(`${base}/turbo/?test=1`, { waitUntil: "domcontentloaded", timeout: timeoutMs });
    await page.waitForFunction(() => window.__turboPreview?.ready === true,
      null, { timeout: timeoutMs, polling: "raf" });
    await waitIdle(page, "initial Turbo frame");
    let initial = await probe(page);
    assert.ok(initial.rows >= 24 && initial.cols >= 80,
      "large browser viewport activates the real Ed dock geometry");
    const sourceId = initial.windows[0]?.view_id;
    assert.ok(sourceId, "the source editor is present");
    const original = initial.document;

    await press(page, "Alt+1", "open Ed dock");
    await press(page, "Alt+a", "open Ask Ed");
    await press(page, "F1", "open Help over Ed");
    let opened = await waitModal(page, sourceId);
    assert.match(opened.text, /Help/);
    assert.equal(opened.state.document, original, "opening Help preserves the C source bytes");
    assertDesktopFit(opened.state, opened.modal);
    const edStart = opened.state.cols - 29; // 30-column dock including its separator.
    assert.ok(opened.modal.x < opened.state.cols && opened.modal.x + opened.modal.w > edStart,
      "the floating Help rectangle overlaps the open right-side Ed dock");

    const overlapLeft = Math.max(opened.modal.x + 2, edStart + 1);
    const overlapRight = Math.min(opened.modal.x + opened.modal.w - 2, opened.state.cols - 2);
    assert.ok(overlapLeft <= overlapRight, "Help covers an interior cell of the Ed dock");
    const blocked = await cellPoint(page, Math.floor((overlapLeft + overlapRight) / 2), opened.modal.y + 2);
    const clickGeneration = await page.evaluate(() => window.__turboPreview.snapshotGeneration);
    await page.mouse.click(blocked.x, blocked.y);
    await waitIdle(page, "click under floating Help");
    await page.waitForFunction(previous =>
      window.__turboPreview?.snapshotGeneration > previous, clickGeneration,
    { timeout: timeoutMs, polling: "raf" });
    opened = await waitModal(page, sourceId);
    assert.equal(opened.state.document, original, "a click through the modal does not edit Ed/source");

    // Use the real bottom-right resize handle to create horizontal content
    // extent before exercising Shift-wheel through the browser input path.
    const resizeStart = await cellPoint(page,
      opened.modal.x + opened.modal.w - 1, opened.modal.y + opened.modal.h - 1);
    const cellWidth = await page.evaluate(() => {
      const canvas = document.querySelector("#terminal");
      return canvas.getBoundingClientRect().width / window.__turboPreview.geometry.cols;
    });
    const resizeGeneration = await page.evaluate(() => window.__turboPreview.snapshotGeneration);
    await page.mouse.move(resizeStart.x, resizeStart.y);
    await page.mouse.down();
    await page.mouse.move(resizeStart.x - 22 * cellWidth, resizeStart.y, { steps: 8 });
    await page.mouse.up();
    await waitIdle(page, "resize Help narrower");
    await page.waitForFunction(({ generation, id }) => {
      const preview = window.__turboPreview;
      const state = preview?.probe();
      const modal = state?.windows.find(window => window.view_id !== id);
      return preview?.snapshotGeneration > generation && !state?.input?.debt && modal?.w < 72;
    }, { generation: resizeGeneration, id: sourceId }, { timeout: timeoutMs, polling: "raf" });
    let state = await probe(page);
    let modal = state.windows.find(window => window.view_id !== sourceId);
    assertDesktopFit(state, modal);
    const helpBodyPoint = await cellPoint(page, modal.x + 3, modal.y + 3);
    await page.mouse.move(helpBodyPoint.x, helpBodyPoint.y);
    const wheelGeneration = await page.evaluate(() => window.__turboPreview.snapshotGeneration);
    const yBeforeHorizontal = modal.scroll_y;
    await page.mouse.wheel(120, 0);
    await waitIdle(page, "horizontal wheel right");
    await page.waitForFunction(({ generation, id }) => {
      const preview = window.__turboPreview;
      const state = preview?.probe();
      const modal = state?.windows.find(window => window.view_id !== id);
      return preview?.snapshotGeneration > generation && modal?.scroll_x > 0;
    }, { generation: wheelGeneration, id: sourceId }, { timeout: timeoutMs, polling: "raf" });
    let scrolled = await probe(page);
    modal = scrolled.windows.find(window => window.view_id !== sourceId);
    const xAfterRight = modal.scroll_x, yBeforeVertical = modal.scroll_y;
    assert.equal(yBeforeVertical, yBeforeHorizontal,
      "horizontal wheel leaves Help vertical offset unchanged");
    await page.mouse.wheel(-120, 0);
    await waitIdle(page, "horizontal wheel left");
    state = await probe(page);
    modal = state.windows.find(window => window.view_id !== sourceId);
    assert.ok(modal.scroll_x < xAfterRight, "negative horizontal wheel moves Help back left");
    assert.equal(modal.scroll_y, yBeforeVertical,
      "both horizontal wheel directions leave vertical offset unchanged");
    const arrowCol = visibleRightArrow(state.screen, modal);
    const arrowPoint = await cellPoint(page, arrowCol, modal.y + modal.h - 1);
    const xBeforeArrow = modal.scroll_x;
    await page.mouse.click(arrowPoint.x, arrowPoint.y);
    await waitIdle(page, "click rendered Help horizontal scrollbar arrow");
    await page.waitForFunction(({ id, offset }) => {
      const preview = window.__turboPreview;
      const state = preview?.probe();
      const modal = state?.windows.find(window => window.view_id !== id);
      return modal?.scroll_x > offset && Array.isArray(preview.screen);
    }, { id: sourceId, offset: xBeforeArrow }, { timeout: timeoutMs, polling: "raf" });
    state = await probe(page);
    modal = state.windows.find(window => window.view_id !== sourceId);
    assert.ok(modal.scroll_x > xBeforeArrow,
      "clicking the visible scrollbar arrow advances Help horizontally");
    const verticalBodyPoint = await cellPoint(page, modal.x + 3, modal.y + 3);
    await page.mouse.move(verticalBodyPoint.x, verticalBodyPoint.y);
    const xBeforeVertical = modal.scroll_x;
    const verticalGeneration = await page.evaluate(() => window.__turboPreview.snapshotGeneration);
    await page.mouse.wheel(0, 120);
    await waitIdle(page, "ordinary vertical wheel");
    await page.waitForFunction(previous =>
      window.__turboPreview?.snapshotGeneration > previous, verticalGeneration,
    { timeout: timeoutMs, polling: "raf" });
    state = await probe(page);
    modal = state.windows.find(window => window.view_id !== sourceId);
    assert.equal(modal.scroll_x, xBeforeVertical,
      "ordinary vertical wheel does not change Help horizontal offset");
    assert.equal(state.document, original, "Help scrolling preserves the source bytes");

    // A real browser resize through minimum and larger grids preserves Help
    // and keeps all of its geometry inside the accepted desktop.
    for (const size of [{ width: 900, height: 650 }, { width: 1600, height: 1000 }]) {
      const previous = await page.evaluate(() => window.__turboPreview.snapshotGeneration);
      await page.setViewportSize(size);
      await page.waitForFunction(generation => {
        const preview = window.__turboPreview;
        return preview?.ready && preview.snapshotGeneration > generation &&
          preview.probe()?.input?.debt === false && Array.isArray(preview.screen);
      }, previous, { timeout: timeoutMs, polling: "raf" });
      state = await probe(page);
      modal = state.windows.find(window => window.view_id !== sourceId);
      assert.ok(modal, "viewport resize keeps the Help window alive");
      assertDesktopFit(state, modal);
      assert.equal(state.document, original, "viewport resize preserves the source bytes");
    }

    await press(page, "Escape", "close Help over Ed");
    state = await probe(page);
    assert.equal(state.windows.length, 1, "closing Help restores the source window");
    assert.equal(state.document, original);
    await press(page, "Alt+1", "close Ed dock");
    await press(page, "F1", "open Help without Ed");
    opened = await waitModal(page, sourceId);
    assert.match(opened.text, /Help/);
    assertDesktopFit(opened.state, opened.modal);
    assert.equal(opened.state.document, original, "Help also opens with Ed closed");
    await press(page, "Escape", "close Help without Ed");
    state = await probe(page);
    assert.equal(state.windows.length, 1);
    assert.equal(state.document, original);
    await waitIdle(page, "final Help cleanup");
  } finally {
    await closeWithin(context);
  }
}
