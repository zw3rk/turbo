// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.

import assert from "node:assert/strict";
import { isAbsolute } from "node:path";
import { pathToFileURL } from "node:url";

const timeoutMs = 20_000;
const workspaceKey = "timui.turbo-c.workspace.v1";
const settingsKey = "timui.turbo-c.settings.v1";
const pasteShortcut = process.platform === "darwin" ? "Meta+V" : "Control+V";

async function bounded(operation, label) {
  let timer;
  try {
    return await Promise.race([
      operation(),
      new Promise((_, reject) => {
        timer = setTimeout(() => reject(new Error(`${label} exceeded ${timeoutMs} ms`)), timeoutMs);
      })
    ]);
  } finally {
    clearTimeout(timer);
  }
}

async function closeContext(context) {
  await bounded(() => context.close(), "Turbo single-file context cleanup");
}

async function waitReady(page, label) {
  await bounded(() => page.waitForFunction(() => window.__turboPreview?.ready === true, null,
    { timeout: timeoutMs, polling: "raf" }), `${label} real C startup`);
  await waitIdle(page, label);
}

async function waitIdle(page, label) {
  await bounded(() => page.waitForFunction(() => {
    const preview = window.__turboPreview;
    const state = preview?.probe();
    return preview?.ready && preview.pendingBytes === 0 && state?.input?.debt === false &&
      Object.values(state.jobs || {}).every(value => value === "idle");
  }, null, { timeout: timeoutMs, polling: "raf" }), `${label} C input and jobs idle`);
}

async function probe(page, label) {
  return bounded(() => page.evaluate(() => window.__turboPreview.probe()), label);
}

function assertSingleHtmlRequest(requests, label) {
  assert.ok(requests.length > 0, `${label}: navigation was observed`);
  for (const request of requests) {
    const url = new URL(request.url);
    assert.equal(request.type, "document", `${label}: no script, stylesheet, Wasm, or other asset request`);
    assert.equal(url.pathname, "/turbo/standalone.html", `${label}: request stays on the standalone HTML artifact`);
  }
}

export async function checkTurboSingle(browser, base) {
  const context = await bounded(() => browser.newContext({ viewport: { width: 1100, height: 760 } }),
    "Turbo single-file context creation");
  let failure = null;
  try {
    const page = await bounded(() => context.newPage(), "Turbo single-file page creation");
    const requests = [];
    page.on("request", request => requests.push({ url: request.url(), type: request.resourceType() }));
    const url = `${base}/turbo/standalone.html?test=1`;
    const response = await bounded(() => page.goto(url, { waitUntil: "domcontentloaded", timeout: timeoutMs }),
      "standalone HTML navigation");
    assert.equal(response?.status(), 200, "standalone one-file preview responds successfully");
    await waitReady(page, "standalone initial load");
    assertSingleHtmlRequest(requests, "standalone initial load");
    const original = (await probe(page, "standalone initial C probe")).document;
    assert.match(original, /IDENTIFICATION DIVISION|END CONTRACT/, "standalone ?test=1 runs the seeded CABOL source");
    const settingsBefore = await bounded(() => page.evaluate(key => localStorage.getItem(key), settingsKey),
      "standalone initial settings record");

    const typed = `\n/* standalone-edit-${Date.now().toString(36)} */\n`;
    await bounded(() => page.locator("#editor-input").focus(), "standalone editor focus");
    await bounded(() => page.keyboard.press("Control+End"), "standalone move to source end");
    await bounded(() => page.keyboard.insertText(typed), "standalone real source edit");
    const afterTyped = `${original}${typed}`;
    await bounded(() => page.waitForFunction(expected => {
      const preview = window.__turboPreview, state = preview?.probe();
      return state?.document === expected && preview.pendingBytes === 0 && state.input?.debt === false;
    }, afterTyped, { timeout: timeoutMs, polling: "raf" }), "standalone source edit reaches real C");

    const pasted = `/* standalone-paste-${Date.now().toString(36)} */`;
    await bounded(() => context.grantPermissions(["clipboard-read", "clipboard-write"], {
      origin: new URL(base).origin
    }), "standalone clipboard permission");
    await bounded(() => page.evaluate(text => navigator.clipboard.writeText(text), pasted),
      "standalone real clipboard write");
    await bounded(() => page.keyboard.press(pasteShortcut), "standalone real paste shortcut");
    const expected = `${afterTyped}${pasted}`;
    await bounded(() => page.waitForFunction(documentText => {
      const preview = window.__turboPreview, state = preview?.probe();
      return state?.document === documentText && preview.pendingBytes === 0 && state.input?.debt === false;
    }, expected, { timeout: timeoutMs, polling: "raf" }), "standalone clipboard paste reaches real C");

    const previousWorkspace = await bounded(() => page.evaluate(key => localStorage.getItem(key), workspaceKey),
      "standalone pre-save workspace record");
    await bounded(() => page.locator("#editor-input").focus(), "standalone F2 editor focus");
    await bounded(() => page.keyboard.press("F2"), "standalone F2 save command");
    await bounded(() => page.waitForFunction(() => window.__turboPreview?.probe().status === "Saved exact requested snapshot",
      null, { timeout: timeoutMs, polling: "raf" }), "standalone exact F2 save receipt");
    const savedWorkspace = await bounded(() => page.evaluate(key => localStorage.getItem(key), workspaceKey),
      "standalone saved workspace record");
    assert.ok(savedWorkspace && savedWorkspace !== previousWorkspace,
      "standalone F2 persists the exact requested source snapshot");
    assert.equal((await probe(page, "standalone post-save C probe")).document, expected,
      "standalone F2 leaves the exact edited and pasted document live");

    const beforeResize = await bounded(() => page.evaluate(() => window.__turboPreview.geometry),
      "standalone pre-resize geometry");
    await bounded(() => page.setViewportSize({ width: 720, height: 540 }), "standalone shell resize");
    await bounded(() => page.waitForFunction(previous => {
      const preview = window.__turboPreview;
      return preview?.ready && preview.geometry &&
        (preview.geometry.cols !== previous.cols || preview.geometry.rows !== previous.rows);
    }, beforeResize, { timeout: timeoutMs, polling: "raf" }), "standalone accepted shell resize");
    await waitIdle(page, "standalone after shell resize");
    assert.equal((await probe(page, "standalone post-resize probe")).document, expected,
      "standalone resize preserves real C source");

    requests.length = 0;
    await bounded(() => page.reload({ waitUntil: "domcontentloaded", timeout: timeoutMs }),
      "standalone saved page reload");
    await waitReady(page, "standalone reload");
    assertSingleHtmlRequest(requests, "standalone reload");
    assert.equal((await probe(page, "standalone restored C probe")).document, expected,
      "standalone reload restores exact saved C bytes");
    assert.equal(await bounded(() => page.evaluate(key => localStorage.getItem(key), settingsKey),
      "standalone reloaded settings record"), settingsBefore,
    "standalone reload preserves the settings record exactly");

    await bounded(() => page.locator("#editor-input").focus(), "standalone Quit editor focus");
    await bounded(() => page.keyboard.press("Alt+x"), "standalone Quit command");
    await bounded(() => page.waitForFunction(() => window.__turboPreview?.running === false &&
      window.__turboPreview.ready === false && !document.querySelector("#restart").hidden,
    null, { timeout: timeoutMs, polling: "raf" }), "standalone Quit teardown");
    await bounded(() => page.locator("#restart").click(), "standalone Restart preview click");
    await waitReady(page, "standalone restart");
    assert.equal((await probe(page, "standalone restarted C probe")).document, expected,
      "standalone restart restores exact saved C bytes");
    assert.equal(await bounded(() => page.evaluate(key => localStorage.getItem(key), settingsKey),
      "standalone restarted settings record"), settingsBefore,
    "standalone restart preserves settings");
    assertSingleHtmlRequest(requests, "standalone reload and restart");
  } catch (error) {
    failure = error;
    throw error;
  } finally {
    try {
      await closeContext(context);
    } catch (cleanupError) {
      if (failure) throw new AggregateError([failure, cleanupError],
        "Turbo single-file assertions and context cleanup both failed");
      throw cleanupError;
    }
  }
}

export async function checkTurboSingleFile(browser, htmlPath) {
  assert.ok(isAbsolute(htmlPath), "direct-file smoke requires an absolute standalone HTML path");
  const fileURL = new URL(pathToFileURL(htmlPath));
  fileURL.searchParams.set("test", "1");
  const context = await bounded(() => browser.newContext({ viewport: { width: 1100, height: 760 } }),
    "Turbo direct-file context creation");
  let failure = null;
  try {
    const page = await bounded(() => context.newPage(), "Turbo direct-file page creation");
    const requests = [];
    page.on("request", request => requests.push({ url: request.url(), type: request.resourceType() }));
    await bounded(() => page.goto(fileURL.href, { waitUntil: "domcontentloaded", timeout: timeoutMs }),
      "standalone file URL navigation");
    await waitReady(page, "standalone direct-file startup");
    assert.equal(requests.filter(request => request.type !== "document").length, 0,
      "standalone file startup fetches no companion JavaScript, CSS, Wasm, or other assets");
    assert.ok(requests.length <= 1, "standalone file startup performs no companion document navigation");

    const initial = await probe(page, "standalone direct-file initial C probe");
    assert.match(initial.document, /IDENTIFICATION DIVISION|END CONTRACT/,
      "direct-file mode starts the real CABOL source editor");
    const marker = `\n/* direct-file-${Date.now().toString(36)} */\n`;
    await bounded(() => page.locator("#editor-input").focus(), "direct-file editor focus");
    await bounded(() => page.keyboard.press("Control+End"), "direct-file move to source end");
    await bounded(() => page.keyboard.insertText(marker), "direct-file source insertion");
    const expected = `${initial.document}${marker}`;
    await bounded(() => page.waitForFunction(documentText => {
      const preview = window.__turboPreview;
      const state = preview?.probe();
      return preview?.ready && state?.document === documentText && preview.pendingBytes === 0 &&
        state.input?.debt === false && Object.values(state.jobs || {}).every(value => value === "idle");
    }, expected, { timeout: timeoutMs, polling: "raf" }),
    "direct-file text edit reaches the real C document with idle input");
    const final = await probe(page, "standalone direct-file final C probe");
    assert.equal(final.document, expected, "direct-file editing inserts the exact requested C text");
    assert.equal(final.input.debt, false, "direct-file editing leaves no C input debt");
    assert.equal(await bounded(() => page.evaluate(() => window.__turboPreview.pendingBytes),
      "direct-file browser input queue"), 0, "direct-file editing drains browser input");

    await bounded(() => page.waitForFunction(() => {
      const note = document.querySelector("#session-note");
      return note && note.dataset.storageKind && note.textContent.trim() &&
        getComputedStyle(note).display !== "none" && note.getClientRects().length > 0;
    }, { timeout: timeoutMs, polling: "raf" }), "direct-file storage status readiness");
    const storage = await bounded(() => page.locator("#session-note").evaluate(element => ({
      kind: element.dataset.storageKind || "",
      warning: element.classList.contains("is-warning"),
      visible: getComputedStyle(element).display !== "none" && element.getClientRects().length > 0,
      text: element.textContent.trim()
    })), "direct-file storage status");
    assert.ok(storage.visible && storage.text, "direct-file mode exposes its storage status accessibly");
    if (storage.kind !== "persistent") {
      assert.ok(storage.warning, "unavailable direct-file storage is marked as a warning");
      assert.match(storage.text, /session|storage|persist/i,
        "direct-file storage warning explains the session-only or unavailable state");
      assert.equal(final.document, expected,
        "storage unavailability does not disable the real source editor");
    }
  } catch (error) {
    failure = error;
    throw error;
  } finally {
    try {
      await closeContext(context);
    } catch (cleanupError) {
      if (failure) throw new AggregateError([failure, cleanupError],
        "Turbo direct-file assertions and context cleanup both failed");
      throw cleanupError;
    }
  }
}
