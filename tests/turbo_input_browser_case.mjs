/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */

import assert from "node:assert/strict";

const timeoutMs = 20_000;

async function probe(page) {
  return page.evaluate(() => window.__turboPreview.probe());
}

async function waitForSnapshotAfter(page, generation, label) {
  await page.waitForFunction((previous) => {
    const preview = window.__turboPreview;
    return preview?.ready && preview.snapshotGeneration > previous;
  }, generation, { timeout: timeoutMs, polling: "raf" }).catch((error) => {
    throw new Error(`${label}: the C editor did not publish a fresh caret snapshot: ${error.message}`);
  });
}

async function closeWithin(close, label) {
  let timer;
  try {
    await Promise.race([
      close(),
      new Promise((_, reject) => {
        timer = setTimeout(() => reject(new Error(`${label} did not close within ${timeoutMs} ms`)), timeoutMs);
      }),
    ]);
  } finally {
    clearTimeout(timer);
  }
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

async function waitForCaptureActive(page, label) {
  await page.waitForFunction(() => {
    const preview = window.__turboPreview;
    const input = preview?.probe()?.input;
    return preview?.ready && preview.pendingBytes === 0 && input?.capture_active === true &&
      input.queued === false && input.ring === 0 && input.retry === false;
  }, null, { timeout: timeoutMs, polling: "raf" }).catch((error) => {
    throw new Error(`${label}: the C editor did not settle with an active gesture capture: ${error.message}`);
  });
}

async function press(page, key) {
  const generation = await page.evaluate(() => window.__turboPreview.snapshotGeneration);
  await page.keyboard.press(key);
  await waitForInputIdle(page, `input after ${key}`);
  await waitForSnapshotAfter(page, generation, `input after ${key}`);
}

async function insert(page, text) {
  const generation = await page.evaluate(() => window.__turboPreview.snapshotGeneration);
  await page.keyboard.insertText(text);
  await waitForInputIdle(page, `input after text ${JSON.stringify(text)}`);
  await waitForSnapshotAfter(page, generation, `input after text ${JSON.stringify(text)}`);
}

async function clickCell(page, x, y) {
  const generation = await page.evaluate(() => window.__turboPreview.snapshotGeneration);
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
  await waitForInputIdle(page, `canvas click at ${x},${y}`);
  await waitForSnapshotAfter(page, generation, `canvas click at ${x},${y}`);
}

async function caretCell(page, { click = true } = {}) {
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
  if (click) {
    const generation = await page.evaluate(() => window.__turboPreview.snapshotGeneration);
    await page.mouse.click(point.x, point.y);
    await waitForInputIdle(page, "canvas caret click");
    await waitForSnapshotAfter(page, generation, "canvas caret click");
  }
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
  await press(page, "Control+ArrowLeft");
  await insert(page, "W");
  state = await probe(page);
  assert.equal(state.document, `${baseline}\nindent alpha beta Wgamm`,
    "Control-Left moves by the parser's ASCII word boundary");
  await press(page, "Control+ArrowRight");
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
  await press(page, "Control+End");
  const endCell = await caretCell(page, { click: false });
  await press(page, "ArrowLeft");
  const generation = await page.evaluate(() => window.__turboPreview.snapshotGeneration);
  await page.mouse.click(endCell.x, endCell.y);
  await waitForInputIdle(page, "canvas click at the saved document-end cell");
  await waitForSnapshotAfter(page, generation, "canvas click at the saved document-end cell");
  await insert(page, "P");
  let state = await probe(page);
  assert.equal(state.document, `${baseline}P`,
    "clicking the canvas restores the known C caret at document end before typing");
  await press(page, "Control+Z");
  state = await probe(page);
  assert.equal(state.document, baseline, "undo restores the source after the pointer caret check");

  const rect = await canvas.boundingBox();
  assert.ok(rect, "the actual terminal canvas is laid out");
  const beforeMenu = await probe(page);
  await clickCell(page, 5, 0);
  await press(page, "ArrowDown");
  await page.keyboard.press("Enter");
  const saveReceipt = await page.waitForFunction(() => {
    const current = window.__turboPreview?.probe();
    return current?.status === "Saved exact requested snapshot" ? current : false;
  }, null, { timeout: timeoutMs, polling: "raf" }).then(handle => handle.jsonValue());
  await waitForInputIdle(page, "File menu save action");
  assert.equal(saveReceipt.document, baseline, "the canvas File menu Save action preserves the C document");
  assert.notEqual(saveReceipt.status, beforeMenu.status,
    "the pointer-opened File menu executes Save and reports its C save receipt");

  await editor.focus();
  await press(page, "Control+End");
  await insert(page, "\n".repeat(30));
  await press(page, "Control+End");
  for (let index = 0; index < 10; index++) await press(page, "ArrowUp");
  const wheelBefore = await editor.boundingBox();
  assert.ok(wheelBefore, "the editor caret remains visible in the long scroll fixture");
  const wheelGeometry = await page.evaluate(() => window.__turboPreview.geometry);
  const cellHeight = rect.height / wheelGeometry.rows;
  await page.mouse.move(rect.x + rect.width / 2, rect.y + rect.height / 2);
  const wheelGeneration = await page.evaluate(() => window.__turboPreview.snapshotGeneration);
  await page.mouse.wheel(0, -100);
  await waitForInputIdle(page, "wheel input");
  await waitForSnapshotAfter(page, wheelGeneration, "wheel input");
  await page.waitForFunction((expectedY) => {
    const caret = document.querySelector("#editor-input").getBoundingClientRect();
    return Math.abs(caret.top - expectedY) >= 1;
  }, wheelBefore.y, { timeout: timeoutMs, polling: 25 });
  const wheelAfter = await editor.boundingBox();
  assert.ok(Math.abs(wheelAfter.y - wheelBefore.y - cellHeight) < 1.5,
    "a real wheel report scrolls the editor by one row while retaining the caret");
  state = await probe(page);
  assert.equal(state.document, `${baseline}${"\n".repeat(30)}`,
    "wheel scrolling changes the editor viewport without changing document text");
  await press(page, "Control+End");
  for (let index = 0; index < 30; index++) await press(page, "Backspace");
  state = await probe(page);
  assert.equal(state.document, baseline, "the long wheel fixture is removed cleanly");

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

  /* Moving focus to another page in this browser context causes Chromium to
   * blur this page; no synthetic blur event is dispatched. */
  const browser = page.context().browser();
  assert.ok(browser);
  const otherPage = await page.context().newPage();
  let sourceSession;
  let otherSession;
  let blurObserverInstalled = false;
  let failed = false;
  try {
    await otherPage.goto("about:blank");
    sourceSession = await page.context().newCDPSession(page);
    otherSession = await page.context().newCDPSession(otherPage);
    await sourceSession.send("Emulation.setFocusEmulationEnabled", { enabled: false });
    await otherSession.send("Emulation.setFocusEmulationEnabled", { enabled: false });
    await page.bringToFront();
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
    let capture = await probe(page);
    assert.equal(capture.input.capture_kind, 0, "no C gesture capture is active before pointer down");
    assert.equal(capture.input.capture_active, false, "the C workbench starts without a gesture capture");
    await page.mouse.down();
    await waitForCaptureActive(page, "pointer down before browser blur");
    capture = await probe(page);
    assert.notEqual(capture.input.capture_kind, 0, "pointer down starts a C workbench gesture capture");
    await page.evaluate(() => {
      window.__turboInputBlurObservation = null;
      window.__turboInputBlurListener = (event) => {
        window.__turboInputBlurObservation = {
          blurred: true,
          trusted: event.isTrusted,
          focused: document.hasFocus(),
          visibility: document.visibilityState,
        };
      };
      window.addEventListener("blur", window.__turboInputBlurListener, { once: true });
    });
    blurObserverInstalled = true;
    await otherPage.bringToFront();
    await page.waitForFunction(() => window.__turboInputBlurObservation !== null,
      null, { timeout: timeoutMs, polling: 50 });
    const blurResult = await page.evaluate(() => window.__turboInputBlurObservation);
    assert.equal(blurResult.blurred, true,
      `switching to another page in the same browser context delivers the real blur event within the deadline; got ${JSON.stringify(blurResult)}`);
    assert.equal(blurResult.trusted, true, "the browser-generated blur event is trusted");
    await page.bringToFront();
    await waitForInputIdle(page, "trusted window blur release");
    capture = await probe(page);
    assert.equal(capture.input.capture_active, false,
      "trusted browser blur releases the C workbench gesture capture before physical mouse-up");
    assert.equal(capture.input.capture_kind, 0,
      "the C workbench has no active gesture after trusted browser blur");
    assert.equal(capture.input.debt, false,
      "the C input pipeline has no debt after blur and before physical mouse-up");
  } catch (error) {
    failed = true;
    throw error;
  } finally {
    let cleanupError;
    const clean = async (action, label) => {
      try {
        await closeWithin(action, label);
      } catch (error) {
        cleanupError ??= error;
      }
    };
    if (blurObserverInstalled) {
      await clean(() => page.evaluate(() => {
        window.removeEventListener("blur", window.__turboInputBlurListener);
        delete window.__turboInputBlurListener;
        delete window.__turboInputBlurObservation;
      }), "trusted blur observer cleanup");
    }
    if (sourceSession) {
      await clean(() => sourceSession.send("Emulation.setFocusEmulationEnabled", { enabled: true }),
        "source page focus emulation restore");
    }
    if (otherSession) {
      await clean(() => otherSession.send("Emulation.setFocusEmulationEnabled", { enabled: true }),
        "other page focus emulation restore");
    }
    await clean(() => page.mouse.up(), "held mouse release");
    if (otherSession) {
      await clean(() => otherSession.detach(), "blur watcher CDP session");
    }
    if (sourceSession) await clean(() => sourceSession.detach(), "source page CDP session");
    try {
      await closeWithin(() => otherPage.close(), "blur watcher page");
    } catch (error) {
      cleanupError ??= error;
    }
    if (!failed && cleanupError) throw cleanupError;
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
    let failed = false;
    try {
      const dprPage = await context.newPage();
      const response = await dprPage.goto(url, { waitUntil: "domcontentloaded", timeout: timeoutMs });
      assert.equal(response?.status(), 200, `the preview opens in a DPR ${deviceScaleFactor} context`);
      await dprPage.waitForFunction(() => window.__turboPreview?.ready === true,
        null, { timeout: timeoutMs });
      const actualDpr = await dprPage.evaluate(() => window.devicePixelRatio);
      assert.equal(actualDpr, deviceScaleFactor, `the isolated context actually uses DPR ${deviceScaleFactor}`);
      const baseline = (await probe(dprPage)).document;
      await dprPage.locator("#editor-input").focus();
      await press(dprPage, "Control+End");
      const endCell = await caretCell(dprPage, { click: false });
      await press(dprPage, "ArrowLeft");
      const generation = await dprPage.evaluate(() => window.__turboPreview.snapshotGeneration);
      await dprPage.mouse.click(endCell.x, endCell.y);
      await waitForInputIdle(dprPage, `DPR ${deviceScaleFactor} caret click`);
      await waitForSnapshotAfter(dprPage, generation, `DPR ${deviceScaleFactor} caret click`);
      await insert(dprPage, "D");
      let state = await probe(dprPage);
      assert.equal(state.document, `${baseline}D`,
        `canvas coordinates at DPR ${deviceScaleFactor} restore the known document-end caret`);
      await press(dprPage, "Control+Z");
      state = await probe(dprPage);
      assert.equal(state.document, baseline, `DPR ${deviceScaleFactor} caret editing can be undone exactly`);
    } catch (error) {
      failed = true;
      throw error;
    } finally {
      try {
        await closeWithin(() => context.close(), `DPR ${deviceScaleFactor} browser context`);
      } catch (error) {
        if (!failed) throw error;
      }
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
