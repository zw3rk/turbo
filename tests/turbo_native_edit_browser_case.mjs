// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.

import assert from "node:assert/strict";
import { safariKoreanNative } from "./fixtures/turbo_korean_native.mjs";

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
  await bounded(context.close(), "Turbo native-edit context cleanup");
}

async function waitForIdle(page, expectedDocument, generation, label) {
  await bounded(page.waitForFunction(({ documentText, previousGeneration }) => {
    const preview = window.__turboPreview;
    const state = preview?.probe();
    return preview?.ready === true && preview.snapshotGeneration > previousGeneration &&
      preview.pendingBytes === 0 && state?.input?.debt === false &&
      state.document === documentText && Object.values(state.jobs || {}).every(value => value === "idle");
  }, { documentText: expectedDocument, previousGeneration: generation },
  { timeout: timeoutMs, polling: "raf" }), `${label} exact C edit and input drain`);
  const state = await bounded(page.evaluate(() => window.__turboPreview.probe()), `${label} final C probe`);
  assert.equal(state.document, expectedDocument, `${label}: exact C document`);
  assert.equal(state.input.debt, false, `${label}: no C input debt`);
  for (const [job, status] of Object.entries(state.jobs || {})) {
    assert.equal(status, "idle", `${label}: C job ${job} is idle`);
  }
  assert.equal(await bounded(page.evaluate(() => window.__turboPreview.pendingBytes), `${label} browser input queue`), 0,
    `${label}: browser input queue is empty`);
  return state;
}

async function prepareCursor(page, mode) {
  const editor = page.locator("#editor-input");
  await bounded(editor.focus(), `${mode} textarea focus`);
  const press = async key => {
    const before = await bounded(page.evaluate(() => ({
      generation: window.__turboPreview.snapshotGeneration,
      document: window.__turboPreview.probe().document
    })), `${mode} pre-${key} state`);
    await bounded(page.keyboard.press(key), `${mode} ${key} key`);
    await waitForIdle(page, before.document, before.generation, `${mode} ${key}`);
  };
  await press("Home");
  if (mode === "selection") {
    for (let index = 0; index < 3; index++) await press("Shift+ArrowRight");
  } else if (mode === "overwrite") {
    await press("Insert");
  }
}

function expectedDocument(source, mode, nativeValue, consumed) {
  const suffix = mode === "insert" ? source : source.slice(consumed);
  return `${nativeValue}${suffix}`;
}

async function replayNativeTrace(browser, base, mode) {
  const context = await bounded(browser.newContext({ viewport: { width: 1100, height: 760 } }), `${mode} context creation`);
  let failure = null;
  try {
    const page = await bounded(context.newPage(), `${mode} page creation`);
    const response = await bounded(page.goto(`${base}/turbo/?test=1`, {
      waitUntil: "domcontentloaded", timeout: timeoutMs
    }), `${mode} real Wasm page load`);
    assert.equal(response?.status(), 200, `${mode}: real debug preview loads`);
    await bounded(page.waitForFunction(() => window.__turboPreview?.ready === true, null,
      { timeout: timeoutMs, polling: "raf" }), `${mode} live C preview`);
    const initial = await bounded(page.evaluate(() => window.__turboPreview.probe()), `${mode} initial C state`);
    const original = initial.document;
    assert.ok(original.startsWith("#include <stdio.h>"), `${mode}: C editor contains the real seeded source`);
    await prepareCursor(page, mode);
    const editor = page.locator("#editor-input");
    const fixtureEvents = safariKoreanNative.events.filter(event =>
      event.type === "beforeinput" || event.type === "input" || event.type === "keydown");
    let priorNativeValue = "";
    let consumed = mode === "selection" ? 3 : 0;
    let lastInputSeq = 0;
    let step = 0;

    for (const recorded of fixtureEvents) {
      if (recorded.type === "beforeinput") {
        const before = await bounded(editor.evaluate((element, { start, end }) => {
          element.setSelectionRange(start, end);
          return {
            value: element.value,
            start: element.selectionStart,
            end: element.selectionEnd
          };
        }, { start: recorded.selectionUtf16[0], end: recorded.selectionUtf16[1] }),
        `${mode} beforeinput ${recorded.seq} proxy preimage`);
        assert.equal(before.value, recorded.value, `${mode} beforeinput ${recorded.seq}: textarea value matches native observation`);
        assert.deepEqual([before.start, before.end], [...recorded.selectionUtf16],
          `${mode} beforeinput ${recorded.seq}: use recorded UTF-16 selection positions`);
        const result = await bounded(editor.evaluate((element, { inputType, data, selection }) => {
          element.setSelectionRange(selection[0], selection[1]);
          const event = new InputEvent("beforeinput", {
            bubbles: true, cancelable: true, inputType, data
          });
          const notCanceled = element.dispatchEvent(event);
          return { notCanceled, prevented: event.defaultPrevented, data: event.data, inputType: event.inputType };
        }, { inputType: recorded.inputType, data: recorded.data, selection: [...recorded.selectionUtf16] }),
        `${mode} synthetic beforeinput ${recorded.seq}`);
        assert.equal(result.notCanceled, true, `${mode} valid beforeinput ${recorded.seq} is not canceled`);
        assert.equal(result.prevented, false, `${mode} valid beforeinput ${recorded.seq} remains browser-owned`);
        assert.equal(result.inputType, recorded.inputType, `${mode} preserve native inputType`);
        assert.equal(result.data, recorded.data, `${mode} preserve native data, including null replacements`);
      } else if (recorded.type === "input") {
        assert.ok(recorded.seq > lastInputSeq, `${mode} native input trace order increases`);
        const before = await bounded(page.evaluate(() => ({
          generation: window.__turboPreview.snapshotGeneration,
          state: window.__turboPreview.probe()
        })), `${mode} input ${recorded.seq} preimage`);
        assert.equal(before.state.document, lastInputSeq === 0 ? original :
          expectedDocument(original, mode, priorNativeValue, consumed),
          `${mode} input ${recorded.seq}: prior native state is committed before the next input`);
        if (mode === "overwrite" && recorded.inputType === "insertText") {
          const added = [...recorded.value].length - [...priorNativeValue].length;
          if (added > 0) consumed += added;
        }
        const dispatch = await bounded(editor.evaluate((element, { value, inputType, data, selection }) => {
          element.value = value;
          element.setSelectionRange(selection[0], selection[1]);
          let observed = null;
          element.addEventListener("input", event => {
            observed = {
              value: element.value,
              start: element.selectionStart,
              end: element.selectionEnd,
              data: event.data,
              inputType: event.inputType
            };
          }, { capture: true, once: true });
          const event = new InputEvent("input", {
            bubbles: true, cancelable: false, inputType, data
          });
          element.dispatchEvent(event);
          return { observed, isTrusted: event.isTrusted };
        }, { value: recorded.value, inputType: recorded.inputType, data: recorded.data,
          selection: [...recorded.selectionUtf16] }), `${mode} synthetic native input ${recorded.seq}`);
        assert.deepEqual(dispatch.observed, {
          value: recorded.value,
          start: recorded.selectionUtf16[0],
          end: recorded.selectionUtf16[1],
          data: recorded.data,
          inputType: recorded.inputType
        }, `${mode} native input ${recorded.seq}: listener receives the recorded postmutation value and selection`);
        assert.equal(dispatch.isTrusted, false, `${mode}: replay events are explicitly synthetic, never trusted`);
        const expected = expectedDocument(original, mode, recorded.value, consumed);
        await waitForIdle(page, expected, before.generation, `${mode} native input ${recorded.seq}`);
        priorNativeValue = recorded.value;
        lastInputSeq = recorded.seq;
        step++;
      } else {
        assert.ok(lastInputSeq > 0 && recorded.seq > lastInputSeq,
          `${mode} keyCode-229 keydown follows native input in the recorded trace`);
        const preimage = await bounded(editor.evaluate(element => element.value),
          `${mode} keydown ${recorded.seq} textarea value`);
        assert.equal(preimage, recorded.value,
          `${mode} keydown ${recorded.seq}: textarea retains the recorded postinput value`);
        const result = await bounded(editor.evaluate((element, { key, code, keyCode }) => {
          const event = new KeyboardEvent("keydown", {
            key, code, keyCode, bubbles: true, cancelable: true
          });
          element.dispatchEvent(event);
          return { keyCode: event.keyCode, isTrusted: event.isTrusted };
        }, { key: recorded.key, code: recorded.code, keyCode: recorded.keyCode }),
        `${mode} synthetic keydown ${recorded.seq}`);
        assert.equal(result.keyCode, recorded.keyCode, `${mode} keydown ${recorded.seq}: recorded keyCode is preserved`);
        assert.equal(result.isTrusted, false, `${mode}: replay keydowns are synthetic`);
        if (recorded.keyCode === 229) {
          assert.ok(lastInputSeq < recorded.seq, `${mode} keyCode 229 is observed after its input event`);
        }
      }
    }
    const expected = expectedDocument(original, mode, "가나1", consumed);
    const expectedConsumed = mode === "insert" ? 0 : 3;
    const expectedTail = mode === "insert" ? original : original.slice(3);
    assert.equal(consumed, expectedConsumed, `${mode}: native run consumes only its owned original span`);
    assert.equal(expected, `가나1${expectedTail}`,
      `${mode}: native replacement run leaves the correct original tail`);
    const final = await bounded(page.evaluate(() => window.__turboPreview.probe()), `${mode} final state`);
    assert.equal(final.document, expected, `${mode}: committed Korean text appears once with the untouched original suffix`);
    assert.equal(final.document.split("가나1").length - 1, 1, `${mode}: final Korean run appears exactly once`);
    assert.equal(final.input.debt, false, `${mode}: no terminal input debt remains`);
    assert.equal(await bounded(page.evaluate(() => window.__turboPreview.pendingBytes), `${mode} final pending bytes`), 0,
      `${mode}: browser input queue is drained`);
    assert.equal(step, 7, `${mode}: every recorded native input event was replayed`);
  } catch (error) {
    failure = error;
    throw error;
  } finally {
    try {
      await closeContext(context);
    } catch (cleanupError) {
      if (failure) throw new AggregateError([failure, cleanupError], `${mode} test and context cleanup failed`);
      throw cleanupError;
    }
  }
}

async function checkCaptureRefusalAndRecovery(browser, base) {
  const context = await bounded(browser.newContext({ viewport: { width: 1100, height: 760 } }),
    "capture-refusal context creation");
  let failure = null;
  try {
    const page = await bounded(context.newPage(), "capture-refusal page creation");
    const response = await bounded(page.goto(`${base}/turbo/?test=1`, {
      waitUntil: "domcontentloaded", timeout: timeoutMs
    }), "capture-refusal real Wasm page load");
    assert.equal(response?.status(), 200, "capture-refusal: real debug preview loads");
    await bounded(page.waitForFunction(() => window.__turboPreview?.ready === true, null,
      { timeout: timeoutMs, polling: "raf" }), "capture-refusal live C preview");
    const initial = await bounded(page.evaluate(() => ({
      state: window.__turboPreview.probe(), cursor: window.__turboPreview.cursor,
      screen: window.__turboPreview.screen
    })), "capture-refusal initial real frame");
    const original = initial.state.document;
    assert.ok(initial.cursor?.visible && initial.cursor.cell,
      "capture-refusal: C publishes the actual source editor caret cell");
    assert.ok(initial.screen[initial.cursor.y]?.[initial.cursor.x]?.trim(),
      "capture-refusal: pointer target is a visible source text cell");

    const pointer = await bounded(page.evaluate(() => {
      const screen = document.querySelector("#screen");
      const cell = window.__turboPreview.cursor.cell;
      const rect = screen.getBoundingClientRect();
      return {
        x: rect.left - screen.scrollLeft + cell.left + cell.width / 2,
        y: rect.top - screen.scrollTop + cell.top + cell.height / 2
      };
    }), "capture-refusal source cell client coordinates");
    await bounded(page.locator("#editor-input").focus(), "capture-refusal editor focus");
    await bounded(page.mouse.move(pointer.x, pointer.y), "capture-refusal pointer move");
    await bounded(page.mouse.down(), "capture-refusal actual pointer down");
    await bounded(page.waitForFunction(() => {
      const preview = window.__turboPreview;
      const input = preview?.probe().input;
      return preview?.ready && input?.capture_active === true &&
        Number.isInteger(input.capture_kind) && input.capture_kind !== 0 &&
        preview.pendingBytes === 0;
    }, null, { timeout: timeoutMs, polling: "raf" }), "C source pointer capture becomes active");

    const editor = page.locator("#editor-input");
    const beforeInput = await bounded(editor.evaluate((element, data) => {
      element.value = "";
      element.setSelectionRange(0, 0);
      const event = new InputEvent("beforeinput", {
        bubbles: true, cancelable: true, inputType: "insertText", data
      });
      const notCanceled = element.dispatchEvent(event);
      return { notCanceled, prevented: event.defaultPrevented, value: element.value };
    }, "Q"), "captured native beforeinput");
    assert.equal(beforeInput.value, "", "capture-refusal: beforeinput starts from the real empty textarea preimage");
    assert.equal(beforeInput.notCanceled, true, "capture-refusal: supported beforeinput remains browser-owned");
    assert.equal(beforeInput.prevented, false, "capture-refusal: supported beforeinput is not canceled");

    await bounded(editor.evaluate((element, value) => {
      element.value = value;
      element.setSelectionRange(value.length, value.length);
      element.dispatchEvent(new InputEvent("input", {
        bubbles: true, cancelable: false, inputType: "insertText", data: value
      }));
    }, "Q"), "captured native postmutation input");
    await bounded(page.waitForFunction(documentText => {
      const preview = window.__turboPreview;
      const state = preview?.probe();
      const status = document.querySelector("#status")?.textContent || "";
      return state?.document === documentText && preview.pendingBytes === 0 &&
        state.input?.capture_active === true && /refused/i.test(status);
    }, original, { timeout: timeoutMs, polling: "raf" }), "C refusal is visible while pointer capture remains active");
    const refused = await bounded(page.evaluate(() => ({
      state: window.__turboPreview.probe(), pendingBytes: window.__turboPreview.pendingBytes,
      status: document.querySelector("#status")?.textContent || ""
    })), "capture-refusal result");
    assert.equal(refused.state.document, original, "capture-refusal: C source is unchanged");
    assert.ok(Number.isInteger(refused.state.input.capture_kind) && refused.state.input.capture_kind !== 0,
      "capture-refusal: a live gesture still owns C input");
    assert.equal(refused.pendingBytes, 0, "capture-refusal: rejected native packet drains from browser queue");
    assert.match(refused.status, /refused/i, "capture-refusal: user-visible status reports C rejection");

    await bounded(page.mouse.up(), "capture-refusal actual pointer up");
    await bounded(page.waitForFunction(documentText => {
      const preview = window.__turboPreview;
      const state = preview?.probe();
      return preview?.ready && state?.document === documentText && preview.pendingBytes === 0 &&
        state.input?.capture_active === false && state.input?.debt === false &&
        Object.values(state.jobs || {}).every(value => value === "idle");
    }, original, { timeout: timeoutMs, polling: "raf" }), "actual pointer release drains C capture and input debt");

    const beforeHome = await bounded(page.evaluate(() => ({
      generation: window.__turboPreview.snapshotGeneration,
      document: window.__turboPreview.probe().document
    })), "post-refusal Home preimage");
    await bounded(page.keyboard.press("Home"), "post-refusal Home key");
    await waitForIdle(page, original, beforeHome.generation, "post-refusal Home recovery");
    const beforeTyping = await bounded(page.evaluate(() => ({
      generation: window.__turboPreview.snapshotGeneration,
      document: window.__turboPreview.probe().document
    })), "post-refusal typing preimage");
    await bounded(page.keyboard.type("Z"), "post-refusal fresh native typing");
    await bounded(page.waitForFunction(({ expected, generation }) => {
      const preview = window.__turboPreview;
      const state = preview?.probe();
      return preview?.snapshotGeneration > generation && state?.document === expected &&
        preview.pendingBytes === 0 && state.input?.debt === false &&
        Object.values(state.jobs || {}).every(value => value === "idle");
    }, { expected: `Z${original}`, generation: beforeTyping.generation },
    { timeout: timeoutMs, polling: "raf" }), "fresh native typing succeeds after capture release");
    const recovered = await bounded(page.evaluate(() => window.__turboPreview.probe()),
      "post-refusal recovered C document");
    assert.equal(recovered.document, `Z${original}`, "capture refusal does not poison a later fresh native edit");
    assert.equal(recovered.input.debt, false, "post-refusal recovery leaves no C input debt");
    for (const [job, status] of Object.entries(recovered.jobs || {})) {
      assert.equal(status, "idle", `post-refusal recovery: C job ${job} is idle`);
    }
  } catch (error) {
    failure = error;
    throw error;
  } finally {
    try {
      await closeContext(context);
    } catch (cleanupError) {
      if (failure) throw new AggregateError([failure, cleanupError], "capture-refusal test and context cleanup failed");
      throw cleanupError;
    }
  }
}

/* This is synthetic replay of a retained Safari native trace through a real
 * debug Wasm page. It is not evidence of trusted events or physical IME input. */
export async function checkTurboNativeEdits(browser, base) {
  for (const mode of ["insert", "overwrite", "selection"]) {
    await replayNativeTrace(browser, base, mode);
  }
  await checkCaptureRefusalAndRecovery(browser, base);
}
