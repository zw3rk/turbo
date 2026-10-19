// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.

import assert from "node:assert/strict";
import { createRequire } from "node:module";
import { createServer } from "node:http";
import { mkdir, readFile, stat } from "node:fs/promises";
import { extname, resolve, sep } from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";
import { checkIme } from "./turbo_ime_case.mjs";
import { checkBrowserInput } from "./turbo_input_browser_case.mjs";

const root = resolve(fileURLToPath(new URL("../..", import.meta.url)));
const webRoot = resolve(root, "www");
const debugRoot = resolve(process.env.TURBO_DEBUG_DIR || resolve(root, "build/turbo-web/debug"));
const timeoutMs = 20_000;
const screenshotDir = resolve(process.env.TURBO_SCREENSHOT_DIR || resolve(root, "build/turbo-web/browser-shots"));
const pasteShortcut = process.platform === "darwin" ? "Meta+V" : "Control+V";

async function boundedClose(close, label) {
  let timer;
  try {
    await Promise.race([close(), new Promise((_, reject) => { timer = setTimeout(() => reject(new Error(`${label} did not close within ${timeoutMs} ms`)), timeoutMs); })]);
  } finally { clearTimeout(timer); }
}

async function closeBrowser(browser, browserServer) {
  let failure;
  if (browser) {
    try { await boundedClose(() => browser.close(), "Chromium browser connection"); }
    catch (error) { failure = error; }
  }
  try { await boundedClose(() => browserServer.close(), "Chromium browser server"); }
  catch (error) {
    failure ||= error;
    const child = browserServer.process();
    try {
      await boundedClose(() => browserServer.kill(), "Chromium browser server kill");
      if (child.exitCode === null && child.signalCode === null) {
        await boundedClose(() => new Promise(resolveExit => {
          if (child.exitCode !== null || child.signalCode !== null) return resolveExit();
          child.once("exit", resolveExit);
        }), "Chromium process after forced cleanup");
      }
    } catch (cleanupError) {
      throw new AggregateError([failure, cleanupError], "Chromium teardown timed out and forced cleanup did not finish.");
    }
  }
  if (failure) throw failure;
}

async function loadPlaywright() {
  const requested = process.env.PLAYWRIGHT_MODULE;
  const candidates = requested ? [requested] : ["playwright", "playwright-core"];
  const require = createRequire(import.meta.url);
  let lastError;
  for (const candidate of candidates) {
    try {
      const path = require.resolve(candidate);
      const loaded = await import(pathToFileURL(path).href);
      const api = loaded.chromium?.launch ? loaded : loaded.default;
      if (api?.chromium?.launch) return api;
      throw new Error(`Resolved ${candidate} at ${path}, but it does not expose chromium.launch through either ESM or CommonJS exports.`);
    } catch (error) {
      lastError = error;
      if (requested) throw error;
    }
  }
  const detail = lastError ? ` Last resolution error: ${lastError.message}` : "";
  throw new Error(`Playwright is unavailable. Run this check inside the pinned web Nix shell or set PLAYWRIGHT_MODULE to its Node entry point.${detail}`);
}

function contentType(path) {
  return ({ ".html": "text/html; charset=utf-8", ".css": "text/css; charset=utf-8", ".js": "text/javascript; charset=utf-8", ".wasm": "application/wasm" })[extname(path)] || "application/octet-stream";
}

async function startServer({ assetFailure = "" } = {}) {
  const requests = [];
  let currentAssetFailure = assetFailure;
  const server = createServer(async (request, response) => {
    const url = new URL(request.url || "/", "http://localhost");
    let pathname = decodeURIComponent(url.pathname);
    requests.push({ pathname, status: 0, assetFailure: currentAssetFailure });
    const record = requests.at(-1);
    if (pathname === "/__hold") {
      record.status = 200;
      response.writeHead(200, { "content-type": "text/html; charset=utf-8", "cache-control": "no-cache" });
      response.end("<!doctype html><title>Turbo test hold page</title><p>Hold page</p>");
      return;
    }
    if (currentAssetFailure === "js" && pathname === "/turbo/turbo_c.js" || currentAssetFailure === "wasm" && pathname === "/turbo/turbo_c.wasm") {
      record.status = 404; response.writeHead(404, { "content-type": "text/plain; charset=utf-8" }); response.end("preview asset intentionally unavailable"); return;
    }
    if (currentAssetFailure === "corrupt-wasm" && pathname === "/turbo/turbo_c.wasm") {
      const corrupt = "not a WebAssembly module";
      record.status = 200;
      response.writeHead(200, { "content-type": "application/wasm", "content-length": Buffer.byteLength(corrupt), "cache-control": "no-cache" });
      response.end(corrupt);
      return;
    }
    let file;
    if (pathname === "/turbo/turbo_c.js" || pathname === "/turbo/turbo_c.wasm") {
      file = resolve(debugRoot, pathname.endsWith(".js") ? "turbo_c.js" : "turbo_c.wasm");
    } else {
      if (pathname === "/") pathname = "/index.html";
      if (pathname.endsWith("/")) pathname += "index.html";
      file = resolve(webRoot, `.${pathname}`);
      if (file !== webRoot && !file.startsWith(webRoot + sep)) {
        record.status = 403; response.writeHead(403); response.end(); return;
      }
    }
    try {
      const info = await stat(file);
      if (!info.isFile()) throw new Error("not a regular file");
      response.writeHead(200, { "content-type": contentType(file), "content-length": info.size, "cache-control": "no-cache" });
      record.status = 200;
      response.end(await readFile(file));
    } catch {
      record.status = 404; response.writeHead(404, { "content-type": "text/plain; charset=utf-8" }); response.end("not found");
    }
  });
  await new Promise((resolveListen, reject) => {
    server.once("error", reject);
    server.listen(0, "127.0.0.1", () => { server.removeListener("error", reject); resolveListen(); });
  });
  const address = server.address();
  return {
    base: `http://127.0.0.1:${address.port}`,
    requests,
    setAssetFailure: value => { currentAssetFailure = value; },
    close: () => new Promise((resolveClose, reject) => {
      server.close(error => error ? reject(error) : resolveClose());
      server.closeAllConnections?.();
    })
  };
}

async function waitForProbe(page) {
  await page.waitForFunction(() => window.__turboPreview?.ready === true, null, { timeout: timeoutMs });
  return page.evaluate(() => window.__turboPreview.probe());
}

async function waitFor(page, predicate, message, argument = null) {
  await page.waitForFunction(predicate, argument, { timeout: timeoutMs, polling: 50 }).catch(error => {
    throw new Error(`${message}: ${error.message}`);
  });
}

async function open(page, base) {
  const failures = [];
  page.on("pageerror", error => failures.push(error.message));
  const response = await page.goto(`${base}/turbo/?test=1`, { waitUntil: "domcontentloaded", timeout: timeoutMs });
  assert.equal(response?.status(), 200, "nested preview page responds successfully");
  const initial = await waitForProbe(page);
  assert.match(initial.document, /#include|main\s*\(/, "real hello C source is loaded");
  return { initial, failures };
}

function assertIdle(probe, reason) {
  for (const [name, state] of Object.entries(probe.jobs)) assert.equal(state, "idle", `${reason}: ${name} remains idle`);
  assert.equal(Number(probe.run_phase), 0, `${reason}: foreground run remains inactive`);
}

const TOOLCHAIN_REFUSAL = "This preview has no toolchain.";
const ED_REFUSAL = "This preview has no network helper.";

async function waitForRefusal(page, expected) {
  await page.waitForFunction(message => {
    const state = window.__turboPreview?.probe();
    return state && state.status === message &&
      (message !== "This preview has no network helper." || state.ed_text?.includes(message));
  }, expected, { timeout: timeoutMs });
  const state = await page.evaluate(() => window.__turboPreview.probe());
  assert.equal(state.status, expected, "the expected refusal is current");
  if (expected === ED_REFUSAL) assert.ok(state.ed_text.includes(expected), "Ask Ed refusal is in the chat transcript");
  return state;
}

async function saveQuitRestart(page, textarea, expectedDocument) {
  const expectedGeometry = await page.evaluate(() => window.__turboPreview.geometry);
  await textarea.focus();
  await page.keyboard.press("F2");
  await waitFor(page, () => window.__turboPreview?.probe().status === "Saved exact requested snapshot", "F2 saves the current document to session MEMFS");
  await page.keyboard.press("Alt+x");
  await waitFor(page, () => window.__turboPreview?.running === false && !document.querySelector("#restart").hidden, "Quit returns to a restart state");
  await page.locator("#restart").click();
  await page.waitForFunction(() => window.__turboPreview?.ready === true, null, { timeout: timeoutMs });
  const state = await page.evaluate(() => window.__turboPreview.probe());
  assert.equal(state.document, expectedDocument, "restart reloads the saved MEMFS source");
  assert.deepEqual(await page.evaluate(() => window.__turboPreview.geometry), expectedGeometry, "restart reapplies the previously accepted grid");
  assertIdle(state, "restart");
  return state;
}

async function normalSmoke(browser) {
  const server = await startServer();
  let context;
  try {
    await stat(resolve(debugRoot, "turbo_c.js"));
    await stat(resolve(debugRoot, "turbo_c.wasm"));
    context = await browser.newContext({ viewport: { width: 900, height: 620 } });
    await context.grantPermissions(["clipboard-read", "clipboard-write"]);
    const page = await context.newPage();
    await page.addInitScript(() => {
      window.__turboPageshowStates = [];
      window.addEventListener("pageshow", event => window.__turboPageshowStates.push(event.persisted));
    });
    const { initial, failures } = await open(page, server.base);
    const baseline = initial.document;
    const initialGeometry = await page.evaluate(() => window.__turboPreview.geometry);
    assert.ok(initialGeometry.cols >= 80 && initialGeometry.cols <= 160 && initialGeometry.rows >= 22 && initialGeometry.rows <= 60, "initial viewport produces a bounded terminal grid");
    await mkdir(screenshotDir, { recursive: true });
    await page.screenshot({ path: resolve(screenshotDir, "turbo-resting.png"), fullPage: true, animations: "disabled", timeout: timeoutMs });
    const textarea = page.locator("#editor-input");
    await textarea.focus();
    await page.keyboard.insertText("/* browser-smoke-unique */");
    await waitFor(page, () => window.__turboPreview?.probe().document.includes("browser-smoke-unique"), "typed text reaches the C editor once");
    const edited = await page.evaluate(() => window.__turboPreview.probe());
    assert.equal((edited.document.match(/browser-smoke-unique/g) || []).length, 1);
    await assertIdle(edited, "ordinary text input");

    const lspBaseline = await page.evaluate(() => window.__turboPreview.probe());
    const waitForLocalHoverInput = async (expectedDocument, label) => {
      await waitFor(page, expected => {
        const preview = window.__turboPreview;
        const state = preview?.probe();
        return state?.document === expected && preview.pendingBytes === 0 && state.input?.debt === false;
      }, label, expectedDocument);
    };
    const assertLocalHoverState = async (state, expectedDocument, expectedStatus, label) => {
      assert.equal(state.document, expectedDocument, `${label} does not edit the document`);
      assert.equal(state.status, expectedStatus, `${label} sets the exact status`);
      assertIdle(state, label);
      assert.equal(state.input.debt, false, `${label} leaves no C input debt`);
      assert.equal(await page.evaluate(() => window.__turboPreview.pendingBytes), 0, `${label} leaves no browser input debt`);
    };
    const waitForLocalHoverStatus = async (expectedStatus, label) => {
      try {
        await waitFor(page, message => {
          const preview = window.__turboPreview;
          const state = preview?.probe();
          return state?.status === message && preview.pendingBytes === 0 && state.input?.debt === false;
        }, label, expectedStatus);
      } catch (error) {
        const observed = await page.evaluate(() => ({
          probeStatus: window.__turboPreview.probe().status,
          documentTail: window.__turboPreview.probe().document.slice(-80),
          inputDebt: window.__turboPreview.probe().input.debt,
          snapshotGeneration: window.__turboPreview.snapshotGeneration,
          keys: window.__localHoverKeys,
        }));
        throw new Error(`${error.message}; observed ${JSON.stringify(observed)}`);
      }
    };

    await textarea.focus(); await page.keyboard.press("Control+End");
    await page.keyboard.insertText("\nputs");
    const knownDocument = `${lspBaseline.document}\nputs`;
    await waitForLocalHoverInput(knownDocument, "known local symbol reaches the C document");
    await page.evaluate(() => {
      window.__localHoverKeys = [];
      document.querySelector("#editor-input").addEventListener("keydown", event => {
        window.__localHoverKeys.push({ key: event.key, code: event.code, alt: event.altKey, target: event.target.id, prevented: event.defaultPrevented });
      });
    });
    const knownArrowGeneration = await page.evaluate(() => window.__turboPreview.snapshotGeneration);
    await page.keyboard.press("ArrowLeft");
    await page.waitForFunction(generation => window.__turboPreview.snapshotGeneration > generation &&
      window.__turboPreview.probe().input.debt === false, knownArrowGeneration, { timeout: timeoutMs });
    await page.keyboard.press("Alt+i");
    const knownStatus = "int puts(const char *s) — <stdio.h> Write string and newline";
    await waitForLocalHoverStatus(knownStatus, "known local symbol hover completes");
    const knownHover = await page.evaluate(() => window.__turboPreview.probe());
    await assertLocalHoverState(knownHover, knownDocument, knownStatus, "known local symbol hover");

    await page.keyboard.press("Control+End");
    await page.keyboard.insertText("\nturbo_preview_missing_symbol");
    const unknownDocument = `${knownDocument}\nturbo_preview_missing_symbol`;
    await waitForLocalHoverInput(unknownDocument, "unknown local symbol reaches the C document");
    const unknownArrowGeneration = await page.evaluate(() => window.__turboPreview.snapshotGeneration);
    await page.keyboard.press("ArrowLeft");
    await page.waitForFunction(generation => window.__turboPreview.snapshotGeneration > generation &&
      window.__turboPreview.probe().input.debt === false, unknownArrowGeneration, { timeout: timeoutMs });
    await page.keyboard.press("Alt+i");
    const unknownStatus = "Hover: no local doc for 'turbo_preview_missing_symbol'";
    await waitForLocalHoverStatus(unknownStatus, "unknown local symbol hover completes");
    const unknownHover = await page.evaluate(() => window.__turboPreview.probe());
    await assertLocalHoverState(unknownHover, unknownDocument, unknownStatus, "unknown local symbol hover");

    await page.keyboard.press("Control+End"); await page.keyboard.press("Shift+Home");
    await page.keyboard.press("Backspace"); await page.keyboard.press("Backspace");
    await waitForLocalHoverInput(knownDocument, "unknown hover fixture is removed");
    await page.keyboard.press("Control+End"); await page.keyboard.press("Shift+Home");
    await page.keyboard.press("Backspace"); await page.keyboard.press("Backspace");
    await waitForLocalHoverInput(lspBaseline.document, "known hover fixture is removed");
    const restoredLspDocument = await page.evaluate(() => window.__turboPreview.probe());
    assert.equal(restoredLspDocument.document, lspBaseline.document, "local hover checks restore their temporary source fixture");
    await assertIdle(restoredLspDocument, "local hover fixture cleanup");

    await checkIme(page);
    await checkBrowserInput(page);


    const largeText = `/* PASTE_BEGIN */\n${"paste-row\n".repeat(1600)}/* PASTE_END */`;
    await textarea.focus(); await page.keyboard.press("Control+End");
    await waitFor(page, () => {
      const input = window.__turboPreview?.probe().input;
      return window.__turboPreview?.pendingBytes === 0 && input &&
        Number(input.queued) === 0 && Number(input.ring) === 0 && Number(input.debt) === 0;
    }, "editor input debt settles before the large paste");
    const beforePaste = await page.evaluate(() => window.__turboPreview.probe());
    await page.evaluate(async text => navigator.clipboard.writeText(text), largeText);
    await textarea.focus(); await page.keyboard.press(pasteShortcut);
    await waitFor(page, () => window.__turboPreview?.probe().document.includes("PASTE_END"), "large real paste commits across input ticks");
    await waitFor(page, () => {
      const input = window.__turboPreview?.probe().input;
      return input && Number(input.queued) === 0 && Number(input.ring) === 0 && Number(input.debt) === 0;
    }, "large paste debt drains");
    const afterPaste = await page.evaluate(() => window.__turboPreview.probe());
    assert.equal(afterPaste.document, beforePaste.document + largeText, "the real clipboard paste appends every character exactly once");
    assert.ok(afterPaste.document.includes("PASTE_BEGIN") && afterPaste.document.includes("PASTE_END"));
    assert.equal((afterPaste.document.match(/PASTE_BEGIN/g) || []).length, 1);
    await assertIdle(afterPaste, "paste");

    const beforeUnsafe = afterPaste.document;
    await waitFor(page, () => document.querySelector("#status").hidden, "previous notice clears before unsafe-paste probe");
    const beforeUnsafeNotice = await page.locator("#status").textContent();
    await page.evaluate(async () => navigator.clipboard.writeText("UNSAFE_PASTE\u001b[201~ALT+X"));
    await textarea.focus(); await page.keyboard.press(pasteShortcut);
    await waitFor(page, previous => { const node = document.querySelector("#status"); return !node.hidden && node.textContent !== previous; }, "unsafe paste refusal is visible", beforeUnsafeNotice);
    const afterUnsafe = await page.evaluate(() => window.__turboPreview.probe());
    assert.equal(afterUnsafe.document, beforeUnsafe, "unsafe terminal controls are refused before any paste prefix reaches the editor");
    await assertIdle(afterUnsafe, "unsafe paste refusal");

    const beforeOversize = afterUnsafe.document;
    await waitFor(page, () => document.querySelector("#status").hidden, "unsafe-paste notice clears before oversize-paste probe");
    const beforeOversizeNotice = await page.locator("#status").textContent();
    await page.evaluate(async () => navigator.clipboard.writeText("x".repeat(262145)));
    await textarea.focus(); await page.keyboard.press(pasteShortcut);
    await waitFor(page, previous => {
      const node = document.querySelector("#status");
      return !node.hidden && node.textContent !== previous;
    }, "oversize paste refusal is visible", beforeOversizeNotice);
    const afterOversize = await page.evaluate(() => window.__turboPreview.probe());
    assert.equal(afterOversize.document, beforeOversize, "oversize paste makes no partial edit");
    await assertIdle(afterOversize, "oversize paste refusal");

    // Exercise the same refusal route a denied fullscreen permission takes.
    if (!await page.locator("#fullscreen").isDisabled()) {
      await page.evaluate(() => { window.__savedRequestFullscreen = Element.prototype.requestFullscreen; Element.prototype.requestFullscreen = () => Promise.reject(new Error("denied by test")); });
      await page.locator("#fullscreen").click();
      await waitFor(page, () => document.querySelector("#status").textContent.includes("Fullscreen could not be changed"), "fullscreen denial is reported");
      await page.evaluate(() => { Element.prototype.requestFullscreen = window.__savedRequestFullscreen; delete window.__savedRequestFullscreen; });
    } else {
      assert.equal(await page.locator("#fullscreen").isDisabled(), true, "fullscreen is clearly unavailable when the browser lacks the API");
    }

    await page.setViewportSize({ width: 800, height: 500 });
    await waitFor(page, () => window.__turboPreview?.geometry.cols === 80 && window.__turboPreview.geometry.rows === 22, "below-minimum viewport scrolls at the minimum grid");
    assert.ok(await page.locator("#screen").evaluate(node => node.scrollWidth > node.clientWidth && node.scrollHeight > node.clientHeight), "minimum grid remains reachable by scrolling");
    await page.setViewportSize({ width: 2200, height: 1400 });
    if (!await page.locator("#fullscreen").isDisabled()) {
      await page.locator("#fullscreen").click();
      await waitFor(page, () => document.fullscreenElement !== null, "fullscreen becomes active");
      await waitFor(page, () => window.__turboPreview?.geometry.cols === 160 && window.__turboPreview.geometry.rows === 60, "fullscreen viewport clamps at maximum grid");
      await page.screenshot({ path: resolve(screenshotDir, "turbo-fullscreen.png"), fullPage: true, animations: "disabled", timeout: timeoutMs });
      const beforeEscape = await page.evaluate(() => ({
        probe: window.__turboPreview.probe(),
        pendingBytes: window.__turboPreview.pendingBytes,
        escaped: null,
      }));
      await page.evaluate(() => {
        window.__turboEscapeAudit = null;
        window.addEventListener("keydown", event => {
          if (event.key === "Escape") window.__turboEscapeAudit = {
            defaultPrevented: event.defaultPrevented,
            targetId: event.target?.id || "",
          };
        }, { once: true });
      });
      await page.keyboard.press("Escape");
      await waitFor(page, () => window.__turboEscapeAudit !== null, "the editor receives the fullscreen Escape key event");
      const escaped = await page.evaluate(() => ({
        audit: window.__turboEscapeAudit,
        probe: window.__turboPreview.probe(),
        pendingBytes: window.__turboPreview.pendingBytes,
      }));
      assert.equal(escaped.audit.defaultPrevented, false, "the page leaves Escape available to browser fullscreen handling");
      assert.equal(escaped.audit.targetId, "editor-input", "Escape remains routed through the real editor host");
      assert.equal(escaped.probe.document, beforeEscape.probe.document, "fullscreen Escape does not edit the document");
      assert.equal(escaped.pendingBytes, beforeEscape.pendingBytes, "fullscreen Escape is not queued as terminal input");
      if (await page.evaluate(() => document.fullscreenElement !== null)) {
        console.warn("Pinned headless Chromium delivered Escape without exiting fullscreen; physical desktop Escape behavior needs manual verification.");
      } else {
        await page.locator("#fullscreen").click();
        await waitFor(page, () => document.fullscreenElement !== null, "fullscreen button re-enters fullscreen after browser Escape");
      }
      await page.locator("#fullscreen").click();
      await waitFor(page, () => document.fullscreenElement === null, "fullscreen button exits fullscreen");
    }

    for (const [key, job, action] of [["F9", "compile", "Compile"], ["Control+F9", "run", "Run"], ["F8", "debugger", "debugger step"]]) {
      const before = await page.evaluate(() => window.__turboPreview.probe());
      assert.notEqual(before.status, TOOLCHAIN_REFUSAL, `${action} starts from a session without its refusal already set`);
      await textarea.focus(); await page.keyboard.press(key);
      const refused = await waitForRefusal(page, TOOLCHAIN_REFUSAL);
      assert.equal(refused.jobs[job], "idle", `${action} job stays idle`);
      assertIdle(refused, action);
      await saveQuitRestart(page, textarea, refused.document);
    }

    const beforeEd = await page.evaluate(() => window.__turboPreview.probe());
    assert.notEqual(beforeEd.status, ED_REFUSAL, "Ask Ed starts from a session without a stale network refusal");
    await textarea.focus(); await page.keyboard.press("Alt+a");
    await page.keyboard.insertText("Explain the hello C program in one sentence.");
    await page.keyboard.press("Enter");
    const refusedEd = await waitForRefusal(page, ED_REFUSAL);
    assert.equal(refusedEd.jobs.ed, "idle", "unsupported Ed request leaves its job idle");
    assertIdle(refusedEd, "Ask Ed submit");
    await page.keyboard.press("Escape");
    await saveQuitRestart(page, textarea, refusedEd.document);

    // Keep a second real session and its packed snapshot live across heap
    // growth, without involving the visible session.
    const growth = await page.evaluate(async () => {
      const mod = await globalThis.TurboC();
      const { readSnapshot } = await import("/turbo/render.js");
      const handle = mod._turbo_c_start(80, 22);
      if (!handle) throw new Error("A second Turbo C session could not start.");
      let allocation = 0;
      try {
        let result = 1, pointer = 0;
        for (let i = 0; i < 12 && result === 1; i++) {
          result = mod._turbo_c_frame(handle);
          if (result === 0) pointer = mod._turbo_c_snapshot(handle);
        }
        if (result !== 0 || !pointer) throw new Error(`The pre-growth frame failed (${result}).`);
        const initialFrame = readSnapshot(mod, pointer);
        const readProbe = () => {
          const probePointer = mod._turbo_c_probe(handle);
          if (!probePointer) throw new Error("The real module could not probe its live session.");
          const heap = mod.HEAPU8;
          if (probePointer < 0 || probePointer >= heap.byteLength) throw new Error("The C probe pointer is outside WebAssembly memory.");
          let end = probePointer;
          while (end < heap.byteLength && heap[end] !== 0) end++;
          if (end === heap.byteLength) throw new Error("The C probe was not NUL-terminated.");
          return JSON.parse(new TextDecoder("utf-8", { fatal: true }).decode(heap.slice(probePointer, end)));
        };
        const initialDocument = readProbe().document;
        if (typeof initialDocument !== "string" || !initialDocument.includes("main")) throw new Error("The live session did not retain its hello C document.");

        const oldHeap = mod.HEAPU8;
        allocation = mod._malloc(32 * 1024 * 1024);
        if (!allocation) throw new Error("Could not allocate the heap-growth probe block.");
        const grew = mod.HEAPU8.buffer !== oldHeap.buffer;
        if (!grew) throw new Error("The real Turbo C module did not grow its WebAssembly heap.");

        // The old view is detached after growth. Both reads below reacquire the
        // module's current heap and verify session-owned packed data survived.
        const retainedPointer = mod._turbo_c_snapshot(handle);
        if (!retainedPointer) throw new Error("The retained snapshot is unavailable after heap growth.");
        const retainedFrame = readSnapshot(mod, retainedPointer);
        const retainedSnapshotMatches = JSON.stringify(retainedFrame) === JSON.stringify(initialFrame);
        result = 1;
        pointer = 0;
        for (let i = 0; i < 12 && result === 1; i++) {
          result = mod._turbo_c_frame(handle);
          if (result === 0) pointer = mod._turbo_c_snapshot(handle);
        }
        if (result !== 0 || !pointer) throw new Error(`A post-growth frame failed (${result}).`);
        const frame = readSnapshot(mod, pointer);
        const document = readProbe().document;
        return { grew, cols: frame.cols, rows: frame.rows, generation: frame.generation, retainedSnapshotMatches, initialDocument, document };
      } finally {
        if (allocation) mod._free(allocation);
        mod._turbo_c_stop(handle);
      }
    });
    assert.deepEqual([growth.grew, growth.cols, growth.rows], [true, 80, 22], "a live session remains readable after real Wasm heap growth");
    assert.equal(growth.retainedSnapshotMatches, true, "the full pre-growth snapshot remains identical through heap growth");
    assert.equal(growth.document, growth.initialDocument, "the C session keeps its document intact through heap growth");

    // Back-forward cache may or may not be available in a headless build. If
    // used, persisted pageshow must re-open a live session and preserve MEMFS.
    const beforeHistory = await page.evaluate(() => window.__turboPreview.probe());
    const historyGeometry = await page.evaluate(() => window.__turboPreview.geometry);
    await page.goto(`${server.base}/__hold`, { waitUntil: "domcontentloaded", timeout: timeoutMs });
    await page.goBack({ waitUntil: "domcontentloaded", timeout: timeoutMs });
    await page.waitForFunction(() => window.__turboPreview?.ready === true, null, { timeout: timeoutMs });
    const restored = await page.evaluate(() => window.__turboPreview.probe());
    const pageshow = await page.evaluate(() => window.__turboPageshowStates);
    if (pageshow.includes(true)) {
      assert.equal(restored.document, beforeHistory.document, "bfcache restore keeps the current MEMFS document");
      assert.deepEqual(await page.evaluate(() => window.__turboPreview.geometry), historyGeometry, "bfcache restore remeasures the accepted grid");
    } else {
      assert.match(restored.document, /#include|main\s*\(/, "a non-bfcache history navigation still returns to a working hello C page");
    }
    await assertIdle(restored, "history restore");

    assert.ok(server.requests.some(item => item.pathname === "/turbo/terminal.css" && item.status === 200));
    for (const path of ["/turbo/terminal.js", "/turbo/render.js", "/turbo/input.js", "/turbo/turbo_c.js", "/turbo/turbo_c.wasm"]) {
      assert.ok(server.requests.some(item => item.pathname === path && item.status === 200), `nested asset served: ${path}`);
    }
    assert.deepEqual(failures, [], "the real browser page has no uncaught errors");
    assert.notEqual(baseline, edited.document, "the user editing path changed the hello source");
  } finally {
    try {
      if (context) await boundedClose(() => context.close(), "browser context");
    } finally {
      await boundedClose(() => server.close(), "local HTTP server");
    }
  }
}

async function failureSmoke(browser, assetFailure) {
  const server = await startServer({ assetFailure });
  let context;
  try {
    context = await browser.newContext({ viewport: { width: 900, height: 620 } });
    const page = await context.newPage();
    if (assetFailure === "no-wasm") {
      await page.addInitScript(() => {
        Object.defineProperty(window, "WebAssembly", { configurable: true, value: undefined });
      });
    }
    const response = await page.goto(`${server.base}/turbo/?test=1`, { waitUntil: "domcontentloaded", timeout: timeoutMs });
    assert.equal(response?.status(), 200);
    await page.waitForFunction(() => {
      const status = document.querySelector("#status");
      return status && !status.hidden && status.textContent.includes("Preview unavailable") && !document.querySelector("#restart").hidden;
    }, null, { timeout: timeoutMs });
    if (assetFailure === "corrupt-wasm") {
      assert.ok(server.requests.some(item => item.pathname === "/turbo/turbo_c.wasm" && item.status === 200 && item.assetFailure === "corrupt-wasm"), "the server returned corrupt Wasm with a successful HTTP status");
      const failureText = await page.locator("#status").innerText();
      assert.match(failureText, /WebAssembly|Wasm|instantiate|compile|expected magic|invalid module/i, "instantiation failure has useful visible context beyond the generic preview heading");
      server.setAssetFailure("");
      await page.locator("#restart").click();
      await page.waitForFunction(() => window.__turboPreview?.ready === true, null, { timeout: timeoutMs });
      const probe = await page.evaluate(() => window.__turboPreview.probe());
      assert.match(probe.document, /#include|main\s*\(/, "retry loads and starts the genuine Turbo C module");
      assertIdle(probe, "genuine module retry");
      assert.ok(server.requests.some(item => item.pathname === "/turbo/turbo_c.wasm" && item.status === 200 && item.assetFailure === ""), "retry fetched the genuine Wasm after the corrupt response");
    } else if (assetFailure === "no-wasm") {
      assert.match(await page.locator("#status").innerText(), /This browser does not support WebAssembly\./, "unsupported WebAssembly has a specific visible diagnostic");
      assert.ok(!server.requests.some(item => item.pathname === "/turbo/turbo_c.js" || item.pathname === "/turbo/turbo_c.wasm"), "unsupported feature detection avoids loading the generated module");
    } else {
      const target = assetFailure === "js" ? "/turbo/turbo_c.js" : "/turbo/turbo_c.wasm";
      assert.ok(server.requests.some(item => item.pathname === target && item.status === 404), `intentional ${assetFailure} failure reached the page`);
    }
  } finally {
    try {
      if (context) await boundedClose(() => context.close(), "browser context");
    } finally {
      await boundedClose(() => server.close(), "local HTTP server");
    }
  }
}

const { chromium } = await loadPlaywright();
const browserServer = await chromium.launchServer({ headless: true, channel: "chromium", timeout: timeoutMs, ...(process.env.CHROMIUM_PATH ? { executablePath: process.env.CHROMIUM_PATH } : {}) });
let browser;
try {
  browser = await chromium.connect(browserServer.wsEndpoint(), { timeout: timeoutMs });
  await normalSmoke(browser);
  await failureSmoke(browser, "js");
  await failureSmoke(browser, "wasm");
  await failureSmoke(browser, "corrupt-wasm");
  await failureSmoke(browser, "no-wasm");
} finally {
  await closeBrowser(browser, browserServer);
}
console.warn("Physical Escape-to-exit behavior is not qualified by the headless browser test; verify on a desktop browser.");
console.log("Turbo C real-module browser checks passed");
