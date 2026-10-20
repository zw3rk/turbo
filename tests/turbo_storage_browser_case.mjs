// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.

import assert from "node:assert/strict";

const timeoutMs = 20_000;
const storageKey = "timui.turbo-c.workspace.v1";
const noteSelector = "#session-note";
const savedStatus = "Saved exact requested snapshot";

async function bounded(operation, label) {
  let timer;
  try {
    return await Promise.race([
      operation(),
      new Promise((_, reject) => { timer = setTimeout(() => reject(new Error(`${label} exceeded ${timeoutMs} ms`)), timeoutMs); })
    ]);
  } finally {
    clearTimeout(timer);
  }
}

async function waitForReady(page) {
  await page.waitForFunction(() => window.__turboPreview?.ready === true, null, { timeout: timeoutMs });
}

async function probe(page) {
  return page.evaluate(() => window.__turboPreview.probe());
}

async function waitForStatus(page, status = savedStatus) {
  await page.waitForFunction(expected => window.__turboPreview?.ready === true &&
    window.__turboPreview.probe().status === expected, status, { timeout: timeoutMs });
}

async function readRaw(page) {
  return page.evaluate(key => localStorage.getItem(key), storageKey);
}

async function waitForNote(page, { kind, warning = false } = {}) {
  await page.waitForFunction(({ selector, expectedKind, needsWarning }) => {
    const note = document.querySelector(selector);
    return note && note.textContent.trim() && getComputedStyle(note).display !== "none" &&
      (!expectedKind || note.dataset.storageKind === expectedKind) &&
      (!needsWarning || note.classList.contains("is-warning"));
  }, { selector: noteSelector, expectedKind: kind, needsWarning: warning }, { timeout: timeoutMs });
}

async function openPreview(page, base) {
  const response = await page.goto(`${base}/turbo/?test=1`, { waitUntil: "domcontentloaded", timeout: timeoutMs });
  assert.equal(response?.status(), 200, "Turbo persistence page loads successfully");
  await waitForReady(page);
  await page.waitForFunction(selector => Boolean(document.querySelector(selector)), noteSelector, { timeout: timeoutMs });
}

async function editAtEnd(page, marker) {
  const textarea = page.locator("#editor-input");
  await textarea.focus();
  await page.keyboard.press("Control+End");
  await page.keyboard.insertText(marker);
  await page.waitForFunction(value => window.__turboPreview?.ready === true &&
    window.__turboPreview.probe().document.includes(value) && window.__turboPreview.pendingBytes === 0 &&
    window.__turboPreview.probe().input.debt === false,
  marker, { timeout: timeoutMs });
  const state = await probe(page);
  assert.equal(state.input.debt, false, "real editor input leaves no C input debt");
  return state.document;
}

async function pressF2(page) {
  await page.locator("#editor-input").focus();
  await page.keyboard.press("F2");
}

async function save(page, previousRaw) {
  await pressF2(page);
  await waitForStatus(page);
  await page.waitForFunction(({ key, previous }) => {
    const current = localStorage.getItem(key);
    return current !== null && current !== previous;
  }, { key: storageKey, previous: previousRaw }, { timeout: timeoutMs });
  return readRaw(page);
}

async function withContext(browser, body) {
  const context = await browser.newContext({ viewport: { width: 900, height: 620 } });
  let failure;
  try {
    await body(context);
  } catch (error) {
    failure = error;
  }
  try {
    await bounded(() => context.close(), "Turbo persistence context cleanup");
  } catch (error) {
    failure = failure ? new AggregateError([failure, error], "Persistence check and context cleanup both failed.") : error;
  }
  if (failure) throw failure;
}

export async function checkWorkspacePersistence(browser, base) {
  let savedDocument = "";
  let savedRecord = "";

  await withContext(browser, async context => {
    const owner = await context.newPage();
    await openPreview(owner, base);
    await waitForNote(owner, { kind: "persistent" });

    const initial = await probe(owner);
    const savedMarker = `\n/* browser-persisted-${Date.now()} */\n`;
    savedDocument = await editAtEnd(owner, savedMarker);
    assert.notEqual(savedDocument, initial.document, "real C editor input changes the document before F2");
    savedRecord = await save(owner, await readRaw(owner));
    assert.ok(savedRecord, "F2 stores a workspace record");
    assert.equal((await probe(owner)).document, savedDocument, "F2 preserves the exact live document");
    await waitForNote(owner, { kind: "persistent" });

    const unsavedMarker = `\n/* browser-unsaved-${Date.now()} */\n`;
    const unsavedDocument = await editAtEnd(owner, unsavedMarker);
    assert.ok(unsavedDocument.includes(unsavedMarker), "the second edit exists only in the live C editor before reload");
    await bounded(() => owner.reload({ waitUntil: "domcontentloaded", timeout: timeoutMs }), "owner reload");
    await waitForReady(owner);
    await pageWaitForDocument(owner, savedDocument);
    assert.ok(!(await probe(owner)).document.includes(unsavedMarker), "reload restores the last F2 snapshot, not unsaved editor text");
    assert.equal(await readRaw(owner), savedRecord, "reload does not rewrite the saved record");
    await waitForNote(owner, { kind: "persistent" });

    const other = await context.newPage();
    await openPreview(other, base);
    await waitForNote(other, { kind: "session", warning: true });
    assert.ok((await other.locator(noteSelector).innerText()).trim().length >= 12,
      "a second tab explains why its workspace is session-only");
    const recordBeforeConflictSave = await readRaw(other);
    assert.equal(recordBeforeConflictSave, savedRecord, "same-origin tab sees the owner’s saved bytes");
    await pressF2(other);
    await waitForStatus(other);
    await waitForNote(other, { kind: "session", warning: true });
    assert.equal(await readRaw(other), savedRecord, "non-owner F2 does not replace the stored owner record");

    await bounded(() => owner.close(), "owner tab close");
    await bounded(() => other.reload({ waitUntil: "domcontentloaded", timeout: timeoutMs }), "non-owner reload after lock release");
    await waitForReady(other);
    await pageWaitForDocument(other, savedDocument);
    await waitForNote(other, { kind: "persistent" });
    const promotedMarker = `\n/* browser-lock-promoted-${Date.now()} */\n`;
    const promotedDocument = await editAtEnd(other, promotedMarker);
    const promotedRecord = await save(other, savedRecord);
    assert.notEqual(promotedRecord, savedRecord, "tab that acquires the released lock can save");
    assert.ok(promotedDocument.includes(promotedMarker), "the promoted owner saved its real editor input");
  });

  await withContext(browser, async context => {
    const page = await context.newPage();
    await page.addInitScript(({ key }) => {
      const originalSetItem = Storage.prototype.setItem;
      if (sessionStorage.getItem("__turbo_corrupt_seeded") !== "1") {
        originalSetItem.call(localStorage, key, "{malformed workspace record");
        sessionStorage.setItem("__turbo_corrupt_seeded", "1");
      }
    }, { key: storageKey });
    await openPreview(page, base);
    await waitForNote(page, { kind: "error", warning: true });
    assert.ok((await page.locator(noteSelector).innerText()).trim().length >= 12,
      "an unreadable record shows a useful recovery warning");
    assert.equal(await readRaw(page), "{malformed workspace record", "corrupt record remains available for recovery");
    await pressF2(page);
    await waitForStatus(page);
    assert.equal(await readRaw(page), "{malformed workspace record", "F2 does not overwrite an unreadable workspace record");
    await bounded(() => page.reload({ waitUntil: "domcontentloaded", timeout: timeoutMs }), "corrupt-record reload");
    await waitForReady(page);
    await waitForNote(page, { kind: "error", warning: true });
    assert.equal(await readRaw(page), "{malformed workspace record", "reload preserves the corrupt bytes for recovery");
  });

  await withContext(browser, async context => {
    const page = await context.newPage();
    await page.addInitScript(({ key, raw }) => {
      const originalSetItem = Storage.prototype.setItem;
      if (sessionStorage.getItem("__turbo_quota_seeded") !== "1") {
        originalSetItem.call(localStorage, key, raw);
        sessionStorage.setItem("__turbo_quota_seeded", "1");
      }
      Storage.prototype.setItem = function (candidate, value) {
        if (candidate === key) throw new DOMException("Storage quota is unavailable for this test.", "QuotaExceededError");
        return originalSetItem.call(this, candidate, value);
      };
    }, { key: storageKey, raw: savedRecord });
    await openPreview(page, base);
    await pageWaitForDocument(page, savedDocument);
    const before = await readRaw(page);
    assert.equal(before, savedRecord, "quota case starts from a real record produced by F2");
    const quotaMarker = `\n/* browser-quota-${Date.now()} */\n`;
    await editAtEnd(page, quotaMarker);
    await pressF2(page);
    await waitForStatus(page);
    await waitForNote(page, { warning: true });
    assert.ok((await page.locator(noteSelector).innerText()).trim().length >= 12,
      "a failed storage write shows a useful persistence warning");
    assert.notEqual(await page.locator(noteSelector).getAttribute("data-storage-kind"), "persistent",
      "a failed storage write is not reported as persistent");
    assert.equal(await readRaw(page), before, "quota failure leaves the prior record unchanged");

    await page.locator("#fullscreen").click();
    await page.waitForFunction(() => document.querySelector(".window")?.classList.contains("is-maximized"), null, { timeout: timeoutMs });
    assert.ok(await page.locator(noteSelector).isVisible(), "storage failure remains visible while the editor is expanded");
    assert.equal(await readRaw(page), before, "expanding does not alter the prior workspace record");
  });
}

async function pageWaitForDocument(page, expected) {
  await page.waitForFunction(value => window.__turboPreview?.ready === true &&
    window.__turboPreview.probe().document === value, expected, { timeout: timeoutMs });
}
