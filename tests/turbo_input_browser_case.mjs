/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */

import assert from "node:assert/strict";

const timeoutMs = 20_000;

async function probe(page) {
  return page.evaluate(() => window.__turboPreview.probe());
}

async function waitForInputIdle(page, label) {
  await page.waitForFunction(() => {
    const preview = window.__turboPreview;
    const state = preview?.probe();
    return preview?.ready && preview.pendingBytes === 0 && state?.input?.debt === false;
  }, null, { timeout: timeoutMs, polling: 25 }).catch((error) => {
    throw new Error(`${label}: browser or C input debt did not clear: ${error.message}`);
  });
}

async function press(page, key) {
  await page.keyboard.press(key);
  await waitForInputIdle(page, `input after ${key}`);
}

async function insert(page, text) {
  await page.keyboard.insertText(text);
  await waitForInputIdle(page, `input after text ${JSON.stringify(text)}`);
}

async function clickCell(page, x, y) {
  const point = await page.evaluate(({ x, y }) => {
    const canvas = document.querySelector("#terminal");
    const geometry = window.__turboPreview.geometry;
    const rect = canvas.getBoundingClientRect();
    return {
      x: rect.left + (x + 0.5) * rect.width / geometry.cols,
      y: rect.top + (y + 0.5) * rect.height / geometry.rows,
    };
  }, { x, y });
  await page.mouse.click(point.x, point.y);
}

async function caretCell(page) {
  const point = await page.evaluate(() => {
    const canvas = document.querySelector("#terminal");
    const textarea = document.querySelector("#editor-input");
    const geometry = window.__turboPreview.geometry;
    const rect = canvas.getBoundingClientRect();
    const caret = textarea.getBoundingClientRect();
    const cellWidth = rect.width / geometry.cols;
    const cellHeight = rect.height / geometry.rows;
    return { x: caret.left + cellWidth / 2, y: caret.top + cellHeight / 2 };
  });
  await page.mouse.click(point.x, point.y);
  return point;
}

async function checkEditingPath(page) {
  const original = await probe(page);
  const baseline = original.document;
  assert.ok(baseline.length > 0, "the real C editor has a source document");

  await page.locator("#editor-input").focus();
  await press(page, "Control+End");
  const supplementary = "🧪";
  await insert(page, supplementary);
  let state = await probe(page);
  assert.equal(state.document, baseline + supplementary,
    "a supplementary Unicode scalar reaches the C document once at the caret");
  await press(page, "Backspace");
  state = await probe(page);
  assert.equal(state.document, baseline, "Backspace removes the complete supplementary scalar");

  await press(page, "Control+End");
  await press(page, "Enter");
  await press(page, "Tab");
  await insert(page, "indent alpha beta gamma");
  await press(page, "Shift+Tab");
  state = await probe(page);
  assert.equal(state.document, `${baseline}\nindent alpha beta gamma`,
    "Shift-Tab reaches the editor's unindent command on the current line");

  await press(page, "Shift+ArrowLeft");
  await insert(page, "X");
  state = await probe(page);
  assert.equal(state.document, `${baseline}\nindent alpha beta gammX`,
    "Shift-ArrowLeft selects the preceding grapheme and committed text replaces it");
  await press(page, "ArrowLeft");
  await press(page, "Delete");
  state = await probe(page);
  assert.equal(state.document, `${baseline}\nindent alpha beta gamm`,
    "ArrowLeft and Delete act at the C caret after selection replacement");

  await press(page, "Control+End");
  await press(page, "Control+Left");
  await insert(page, "W");
  state = await probe(page);
  assert.equal(state.document, `${baseline}\nindent alpha beta Wgamm`,
    "Control-Left moves by the parser's ASCII word boundary");
  await press(page, "Control+Right");
  await insert(page, "!");
  state = await probe(page);
  assert.equal(state.document, `${baseline}\nindent alpha beta Wgamm!`,
    "Control-Right moves over the current ASCII word to its end");

  await press(page, "Control+End");
  await press(page, "Shift+Home");
  await press(page, "Backspace");
  await press(page, "Backspace");
  state = await probe(page);
  assert.equal(state.document, baseline, "the keyboard fixture is removed without changing the hello source");
  await waitForInputIdle(page, "keyboard fixture cleanup");
  return baseline;
}

async function checkPointerAndRecovery(page, baseline) {
  const editor = page.locator("#editor-input");
  const canvas = page.locator("#terminal");
  await editor.focus();

  /* The renderer positions its real input host at the C cursor. Clicking that
   * cell exercises CSS-pixel hit testing at the active DPR. */
  const caret = await editor.boundingBox();
  assert.ok(caret, "the real editor input host has a caret position");
  await caretCell(page);
  await insert(page, "P");
  let state = await probe(page);
  assert.notEqual(state.document, baseline, "a canvas pointer press moves the C caret before typing");
  assert.equal((state.document.match(/P/g) || []).length,
    (baseline.match(/P/g) || []).length + 1, "pointer-positioned typing inserts one character");
  await press(page, "Control+Z");
  state = await probe(page);
  assert.equal(state.document, baseline, "undo restores the source after the pointer caret check");

  const rect = await canvas.boundingBox();
  assert.ok(rect, "the actual terminal canvas is laid out");
  await clickCell(page, 2, 0);
  await press(page, "ArrowDown");
  await press(page, "Escape");
  state = await probe(page);
  assert.equal(state.document, baseline, "a canvas click opens and dismisses a menu without editing source");

  await page.mouse.move(rect.x + rect.width / 2, rect.y + rect.height / 2);
  await page.mouse.wheel(0, 120);
  await waitForInputIdle(page, "wheel input");
  state = await probe(page);
  assert.equal(state.document, baseline, "wheel reports scroll without editing source");

  /* Drag beyond the canvas, release there, then type at the resulting caret.
   * The later insertion and undo prove the capture was released and the editor
   * remains usable. */
  await editor.focus();
  await press(page, "Control+End");
  const dragStart = await editor.boundingBox();
  assert.ok(dragStart);
  const dragPoint = await page.evaluate(() => {
    const canvas = document.querySelector("#terminal");
    const textarea = document.querySelector("#editor-input");
    const geometry = window.__turboPreview.geometry;
    const rect = canvas.getBoundingClientRect();
    const caret = textarea.getBoundingClientRect();
    return {
      x: caret.left + rect.width / geometry.cols / 2,
      y: caret.top + rect.height / geometry.rows / 2,
    };
  });
  await page.mouse.move(dragPoint.x, dragPoint.y);
  await page.mouse.down();
  await page.mouse.move(rect.x + rect.width + 40, rect.y + rect.height / 2, { steps: 3 });
  await page.mouse.up();
  await waitForInputIdle(page, "outside-canvas drag release");
  await insert(page, "R");
  state = await probe(page);
  assert.notEqual(state.document, baseline, "editing continues after a captured drag releases outside the canvas");
  await press(page, "Control+Z");
  state = await probe(page);
  assert.equal(state.document, baseline, "undo removes the post-drag recovery edit");

  /* Moving focus to another real browser page causes Chromium to blur this
   * page; no synthetic blur event is dispatched. */
  const context = page.context();
  const otherPage = await context.newPage();
  try {
    await otherPage.goto("about:blank");
    await editor.focus();
    await press(page, "Control+End");
    const start = await page.evaluate(() => {
      const canvas = document.querySelector("#terminal");
      const textarea = document.querySelector("#editor-input");
      const geometry = window.__turboPreview.geometry;
      const rect = canvas.getBoundingClientRect();
      const caret = textarea.getBoundingClientRect();
      return {
        x: caret.left + rect.width / geometry.cols / 2,
        y: caret.top + rect.height / geometry.rows / 2,
      };
    });
    await page.mouse.move(start.x, start.y);
    await page.mouse.down();
    const blurred = page.evaluate(() => new Promise(resolve => {
      window.addEventListener("blur", () => resolve(true), { once: true });
    }));
    await otherPage.bringToFront();
    assert.equal(await blurred, true, "switching pages delivers the real browser blur event");
    await page.bringToFront();
    await waitForInputIdle(page, "window blur release");
  } finally {
    await otherPage.close();
  }
  await page.bringToFront();
  await editor.focus();
  await insert(page, "B");
  state = await probe(page);
  assert.notEqual(state.document, baseline, "editing resumes after blur recovery");
  await press(page, "Control+Z");
  state = await probe(page);
  assert.equal(state.document, baseline, "undo restores the source after blur recovery");
  await waitForInputIdle(page, "pointer recovery cleanup");
}

async function checkDprContexts(page) {
  const browser = page.context().browser();
  assert.ok(browser, "the Playwright page belongs to a browser that can create isolated contexts");
  const url = page.url();
  const viewport = page.viewportSize();
  assert.ok(viewport, "the browser page has an explicit viewport for DPR checks");

  for (const deviceScaleFactor of [1, 2]) {
    const context = await browser.newContext({ viewport, deviceScaleFactor });
    try {
      const dprPage = await context.newPage();
      const response = await dprPage.goto(url, { waitUntil: "domcontentloaded", timeout: timeoutMs });
      assert.equal(response?.status(), 200, `the preview opens in a DPR ${deviceScaleFactor} context`);
      await dprPage.waitForFunction(() => window.__turboPreview?.ready === true,
        null, { timeout: timeoutMs });
      const actualDpr = await dprPage.evaluate(() => window.devicePixelRatio);
      assert.equal(actualDpr, deviceScaleFactor, `the isolated context actually uses DPR ${deviceScaleFactor}`);
      const baseline = (await probe(dprPage)).document;
      const caret = await dprPage.locator("#editor-input").boundingBox();
      assert.ok(caret, `the DPR ${deviceScaleFactor} renderer publishes a caret mapping`);
      await caretCell(dprPage);
      await insert(dprPage, "D");
      let state = await probe(dprPage);
      assert.notEqual(state.document, baseline, `pointer coordinates at DPR ${deviceScaleFactor} reach the C editor`);
      assert.equal((state.document.match(/D/g) || []).length,
        (baseline.match(/D/g) || []).length + 1, `DPR ${deviceScaleFactor} pointer typing inserts once`);
      await press(dprPage, "Control+Z");
      state = await probe(dprPage);
      assert.equal(state.document, baseline, `DPR ${deviceScaleFactor} caret editing can be undone exactly`);
    } finally {
      await context.close();
    }
  }
}

export async function checkBrowserInput(page) {
  const baseline = await checkEditingPath(page);
  await checkPointerAndRecovery(page, baseline);
  await checkDprContexts(page);
  await waitForInputIdle(page, "browser input suite completion");
  const finalState = await probe(page);
  assert.equal(finalState.document, baseline, "browser input checks leave the original hello C document usable");
  assert.equal(finalState.input.debt, false, "the C input pipeline has no remaining debt");
}
