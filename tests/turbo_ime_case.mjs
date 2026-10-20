/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */

import assert from "node:assert/strict";

const probe = (page) => page.evaluate(() => window.__turboPreview.probe());

function occurrences(text, needle) {
  return text.split(needle).length - 1;
}

export async function checkIme(page) {
  /* This covers Chromium's native IME protocol path, not a physical OS IME. */
  const editor = page.locator("#editor-input");
  await editor.focus();
  assert.equal(await editor.evaluate((element) => document.activeElement === element), true,
    "the browser IME path needs the real editor textarea focused");

  const initial = await probe(page);
  const nonce = Date.now().toString(36);
  const committed = `日本語IME-${nonce}`;
  const draftOne = `候補一-${nonce}`;
  const draftTwo = `候補二-${nonce}`;
  const enterDraft = `確定候補-${nonce}`;
  const session = await page.context().newCDPSession(page);

  await page.evaluate(() => {
    const editorElement = document.querySelector("#editor-input");
    const audit = { composing: false, events: [] };
    const start = () => { audit.composing = true; };
    const end = () => { audit.composing = false; };
    const keydown = (event) => {
      if (event.key === "Enter") {
        audit.events.push({
          key: event.key,
          isComposing: event.isComposing,
          composing: audit.composing,
        });
      }
    };
    editorElement.addEventListener("compositionstart", start, true);
    editorElement.addEventListener("compositionend", end, true);
    editorElement.addEventListener("keydown", keydown, true);
    window.__turboImeAudit = { audit, editorElement, start, end, keydown };
  });

  try {
    const baseDocument = initial.document;
    await session.send("Input.imeSetComposition", {
      text: draftOne, selectionStart: draftOne.length, selectionEnd: draftOne.length,
    });
    await session.send("Input.imeSetComposition", {
      text: draftTwo, selectionStart: draftTwo.length, selectionEnd: draftTwo.length,
    });

    const whileComposing = await probe(page);
    assert.equal(whileComposing.document, baseDocument,
      "IME candidate updates must stay in the textarea until committed");
    assert.equal(occurrences(whileComposing.document, draftOne), 0);
    assert.equal(occurrences(whileComposing.document, draftTwo), 0);

    await session.send("Input.imeSetComposition", {
      text: committed, selectionStart: committed.length, selectionEnd: committed.length,
    });
    await session.send("Input.insertText", { text: committed });
    await page.waitForFunction((text) => {
      return window.__turboPreview.probe().document.includes(text);
    }, committed);
    let afterCommit = await probe(page);
    assert.equal(occurrences(afterCommit.document, committed), 1,
      "the committed Japanese text must reach the C editor exactly once");
    assert.equal(occurrences(afterCommit.document, draftOne), 0);
    assert.equal(occurrences(afterCommit.document, draftTwo), 0);

    /* An independent browser text insertion with identical contents must not
     * be mistaken for a delayed duplicate from the preceding composition. */
    await session.send("Input.dispatchKeyEvent", {
      type: "keyDown", key: "Shift", code: "ShiftLeft", modifiers: 8,
    });
    await session.send("Input.dispatchKeyEvent", {
      type: "keyUp", key: "Shift", code: "ShiftLeft", modifiers: 0,
    });
    await session.send("Input.insertText", { text: committed });
    await page.waitForFunction(({ text, count }) => {
      const documentText = window.__turboPreview.probe().document;
      return documentText.split(text).length - 1 === count;
    }, { text: committed, count: 2 });
    afterCommit = await probe(page);
    assert.equal(occurrences(afterCommit.document, committed), 2,
      "a later identical browser text insertion must be accepted as new input");

    /* This is Chromium's CDP IME composition/commit protocol, not a physical
     * keyboard or OS IME. It exercises real browser events and the real C
     * document while preserving the literal Unicode committed by the protocol. */
    const latinCommitted = "éπåçñ";
    const beforeLatin = await probe(page);
    const beforeLatinGeneration = await page.evaluate(() => window.__turboPreview.snapshotGeneration);
    await session.send("Input.imeSetComposition", {
      text: latinCommitted, selectionStart: latinCommitted.length, selectionEnd: latinCommitted.length,
    });
    await session.send("Input.insertText", { text: latinCommitted });
    await page.waitForFunction(({ beforeDocument, beforeGeneration }) => {
      const preview = window.__turboPreview;
      const state = preview.probe();
      return (state.document !== beforeDocument || preview.snapshotGeneration > beforeGeneration) &&
        !state.input.debt && preview.pendingBytes === 0;
    }, { beforeDocument: beforeLatin.document, beforeGeneration: beforeLatinGeneration });
    const afterLatin = await probe(page);
    const latinIndex = afterLatin.document.indexOf(latinCommitted);
    assert.equal(occurrences(afterLatin.document, latinCommitted), 1,
      "the committed Latin composition must appear literally and exactly once in the C document");
    assert.equal(afterLatin.document.slice(0, latinIndex) + afterLatin.document.slice(latinIndex + latinCommitted.length),
      beforeLatin.document, "the literal composition is the only change to the C document");
    assert.equal(afterLatin.input.debt, false, "the literal composition leaves no C input debt");
    assert.equal(await page.evaluate(() => window.__turboPreview.pendingBytes), 0,
      "the literal composition leaves no pending browser input bytes");

    const beforeEnter = await probe(page);
    await session.send("Input.imeSetComposition", {
      text: enterDraft, selectionStart: enterDraft.length, selectionEnd: enterDraft.length,
    });
    const beforeEnterKey = await probe(page);
    assert.equal(beforeEnterKey.document, beforeEnter.document,
      "the Enter scenario must begin with an uncommitted composition");

    /* Leave nativeVirtualKeyCode unset: Return's native key code is platform-specific. */
    await session.send("Input.dispatchKeyEvent", {
      type: "keyDown", key: "Enter", code: "Enter",
      windowsVirtualKeyCode: 13,
    });
    await session.send("Input.dispatchKeyEvent", {
      type: "keyUp", key: "Enter", code: "Enter",
      windowsVirtualKeyCode: 13,
    });
    await page.waitForFunction(() => window.__turboImeAudit.audit.events.length > 0);
    const enterEvents = await page.evaluate(() => window.__turboImeAudit.audit.events);
    assert.ok(enterEvents.some((event) => event.isComposing || event.composing),
      "Chromium must deliver Enter while its textarea composition is active");

    const afterEnter = await probe(page);
    assert.equal(afterEnter.document.replaceAll(enterDraft, ""), beforeEnterKey.document,
      "Enter during composition must not run an editor command or insert a newline");
    assert.ok(occurrences(afterEnter.document, enterDraft) <= 1,
      "Enter may commit the active candidate at most once");
    assert.deepEqual(afterEnter.jobs, beforeEnterKey.jobs,
      "Enter during composition must not trigger a C editor job");
    assert.equal(afterEnter.status, beforeEnterKey.status,
      "Enter during composition must not change the editor status");
  } finally {
    const compositionActive = await page.evaluate(() =>
      Boolean(window.__turboImeAudit?.audit.composing));
    if (compositionActive) {
      await session.send("Input.imeSetComposition", {
        text: "", selectionStart: 0, selectionEnd: 0,
      });
    }
    await page.evaluate(() => {
      const tracked = window.__turboImeAudit;
      if (!tracked) return;
      tracked.editorElement.removeEventListener("compositionstart", tracked.start, true);
      tracked.editorElement.removeEventListener("compositionend", tracked.end, true);
      tracked.editorElement.removeEventListener("keydown", tracked.keydown, true);
      delete window.__turboImeAudit;
    });
    await session.detach();
  }
}
