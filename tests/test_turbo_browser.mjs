// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.

import assert from "node:assert/strict";
import { createRequire } from "node:module";
import { createServer } from "node:http";
import { mkdir, readFile, stat, writeFile } from "node:fs/promises";
import { extname, resolve, sep } from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";

const root = resolve(fileURLToPath(new URL("../..", import.meta.url)));
const webRoot = resolve(root, "www");
const debugRoot = resolve(process.env.TURBO_DEBUG_DIR || resolve(root, "build/turbo-web/debug"));
const timeoutMs = 20_000;
const screenshotDir = resolve(process.env.TURBO_SCREENSHOT_DIR || resolve(root, "build/turbo-web/browser-shots"));

async function boundedClose(close, label) {
  let timer;
  try {
    await Promise.race([close(), new Promise((_, reject) => { timer = setTimeout(() => reject(new Error(`${label} did not close within ${timeoutMs} ms`)), timeoutMs); })]);
  } finally { clearTimeout(timer); }
}

async function loadPlaywright() {
  const requested = process.env.PLAYWRIGHT_MODULE;
  const candidates = requested ? [requested] : ["playwright", "playwright-core"];
  const require = createRequire(import.meta.url);
  for (const candidate of candidates) {
    try {
      const path = require.resolve(candidate);
      return await import(pathToFileURL(path).href);
    } catch {}
  }
  throw new Error("Playwright is unavailable. Run this check inside the pinned web Nix shell or set PLAYWRIGHT_MODULE to its Node entry point.");
}

function contentType(path) {
  return ({ ".html": "text/html; charset=utf-8", ".css": "text/css; charset=utf-8", ".js": "text/javascript; charset=utf-8", ".wasm": "application/wasm" })[extname(path)] || "application/octet-stream";
}

async function startServer({ assetFailure = "" } = {}) {
  const requests = [];
  const server = createServer(async (request, response) => {
    const url = new URL(request.url || "/", "http://localhost");
    let pathname = decodeURIComponent(url.pathname);
    requests.push({ pathname, status: 0 });
    const record = requests.at(-1);
    if (assetFailure === "js" && pathname === "/turbo/turbo_c.js" || assetFailure === "wasm" && pathname === "/turbo/turbo_c.wasm") {
      record.status = 404; response.writeHead(404, { "content-type": "text/plain; charset=utf-8" }); response.end("preview asset intentionally unavailable"); return;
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
      response.writeHead(200, { "content-type": contentType(file), "content-length": info.size, "cache-control": "no-store" });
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

async function waitFor(page, predicate, message) {
  await page.waitForFunction(predicate, null, { timeout: timeoutMs, polling: 50 }).catch(error => {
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
  for (const [name, state] of Object.entries(probe.jobs)) assert.match(String(state).toLowerCase(), /idle|none|stopped/, `${reason}: ${name} remains idle`);
  assert.equal(Number(probe.run_phase), 0, `${reason}: foreground run remains inactive`);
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

    const largeText = `/* PASTE_BEGIN */\n${"paste-row\n".repeat(1600)}/* PASTE_END */`;
    await page.evaluate(async text => navigator.clipboard.writeText(text), largeText);
    await textarea.focus(); await page.keyboard.press("Control+V");
    await waitFor(page, () => window.__turboPreview?.probe().document.includes("PASTE_END"), "large real paste commits across input ticks");
    await waitFor(page, () => {
      const input = window.__turboPreview?.probe().input;
      return input && Number(input.queued) === 0 && Number(input.ring) === 0 && Number(input.debt) === 0;
    }, "large paste debt drains");
    const afterPaste = await page.evaluate(() => window.__turboPreview.probe());
    assert.ok(afterPaste.document.includes("PASTE_BEGIN") && afterPaste.document.includes("PASTE_END"));
    assert.equal((afterPaste.document.match(/PASTE_BEGIN/g) || []).length, 1);
    await assertIdle(afterPaste, "paste");

    const beforeUnsafe = afterPaste.document;
    const beforeUnsafeNotice = await page.locator("#status").textContent();
    await page.evaluate(async () => navigator.clipboard.writeText("UNSAFE_PASTE\u001b[201~ALT+X"));
    await textarea.focus(); await page.keyboard.press("Control+V");
    await waitFor(page, () => { const node = document.querySelector("#status"); return !node.hidden && node.textContent !== beforeUnsafeNotice; }, "unsafe paste refusal is visible");
    const afterUnsafe = await page.evaluate(() => window.__turboPreview.probe());
    assert.equal(afterUnsafe.document, beforeUnsafe, "unsafe terminal controls are refused before any paste prefix reaches the editor");
    await assertIdle(afterUnsafe, "unsafe paste refusal");

    const beforeOversize = afterUnsafe.document;
    const beforeOversizeNotice = await page.locator("#status").textContent();
    await page.evaluate(async () => navigator.clipboard.writeText("x".repeat(262145)));
    await textarea.focus(); await page.keyboard.press("Control+V");
    await waitFor(page, () => { const node = document.querySelector("#status"); return !node.hidden && node.textContent !== beforeOversizeNotice; }, "oversize paste refusal is visible");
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
    await page.locator("#fullscreen").click();
    if (!await page.locator("#fullscreen").isDisabled()) {
      await waitFor(page, () => document.fullscreenElement !== null, "fullscreen becomes active");
      await waitFor(page, () => window.__turboPreview?.geometry.cols === 160 && window.__turboPreview.geometry.rows === 60, "fullscreen viewport clamps at maximum grid");
      await page.screenshot({ path: resolve(screenshotDir, "turbo-fullscreen.png"), fullPage: true, animations: "disabled", timeout: timeoutMs });
      const beforeEscape = (await page.evaluate(() => window.__turboPreview.probe())).document;
      await page.keyboard.press("Escape");
      await waitFor(page, () => document.fullscreenElement === null, "Escape exits browser fullscreen");
      assert.equal((await page.evaluate(() => window.__turboPreview.probe())).document, beforeEscape, "fullscreen Escape does not edit the document");
    }

    await textarea.focus();
    await page.keyboard.press("Alt+c");
    await page.keyboard.press("Enter");
    const afterCompile = await page.evaluate(() => window.__turboPreview.probe());
    assert.match(String(afterCompile.jobs.compile).toLowerCase(), /idle|none|stopped/, "Compile stays idle in the local preview");
    assertIdle(afterCompile, "Compile menu refusal");
    assert.match(`${afterCompile.status} ${afterCompile.error} ${await page.locator("#status").textContent()}`, /preview|unsupported|unavailable|browser|toolchain/i, "Compile refusal explains the preview boundary");
    for (const [key, job, action] of [["Control+F9", "run", "Run"], ["F8", "debugger", "debugger step"], ["Alt+a", "ed", "Ask Ed"]]) {
      await textarea.focus(); await page.keyboard.press(key);
      await waitFor(page, () => {
        const state = window.__turboPreview?.probe();
        return state && /preview|unsupported|unavailable|browser|toolchain/i.test(`${state.status} ${state.error}`);
      }, `${action} reports its preview refusal`);
      const refused = await page.evaluate(() => window.__turboPreview.probe());
      assert.match(String(refused.jobs[job]).toLowerCase(), /idle|none|stopped/, `${action} job stays idle`);
      assertIdle(refused, action);
    }

    // Grow a second real Wasm instance, then start and decode its packed frame
    // from freshly reacquired HEAPU8 without involving the visible session.
    const growth = await page.evaluate(async () => {
      const mod = await globalThis.TurboC();
      const oldHeap = mod.HEAPU8;
      const allocation = mod._malloc(32 * 1024 * 1024);
      if (!allocation) throw new Error("Could not allocate the heap-growth probe block.");
      const grew = mod.HEAPU8.buffer !== oldHeap.buffer;
      mod._free(allocation);
      if (!grew) throw new Error("The real Turbo C module did not grow its WebAssembly heap.");
      const { readSnapshot } = await import("/turbo/render.js");
      const handle = mod._turbo_c_start(80, 22);
      if (!handle) throw new Error("A second Turbo C session could not start after heap growth.");
      try {
        let result = 1, pointer = 0;
        for (let i = 0; i < 12 && result === 1; i++) {
          result = mod._turbo_c_frame(handle);
          if (result === 0) pointer = mod._turbo_c_snapshot(handle);
        }
        if (result !== 0 || !pointer) throw new Error(`A grown-heap frame failed (${result}).`);
        const frame = readSnapshot(mod, pointer);
        return { grew, cols: frame.cols, rows: frame.rows, generation: frame.generation };
      } finally { mod._turbo_c_stop(handle); }
    });
    assert.deepEqual([growth.grew, growth.cols, growth.rows], [true, 80, 22], "a fresh frame remains readable after real Wasm heap growth");

    // Save, quit, and restart in the same module filesystem. The controller
    // must start at the accepted grid even if ResizeObserver stays quiet.
    const beforeRestart = await page.evaluate(() => window.__turboPreview.probe());
    const oldGeometry = await page.evaluate(() => window.__turboPreview.geometry);
    await textarea.focus(); await page.keyboard.press("Alt+f"); await page.keyboard.press("ArrowDown"); await page.keyboard.press("Enter");
    await page.keyboard.press("Alt+x");
    await waitFor(page, () => window.__turboPreview?.running === false && !document.querySelector("#restart").hidden, "Quit returns to a restart state");
    await page.locator("#restart").click();
    await page.waitForFunction(() => window.__turboPreview?.ready === true, null, { timeout: timeoutMs });
    const restarted = await page.evaluate(() => window.__turboPreview.probe());
    assert.equal(restarted.document, beforeRestart.document, "restart reloads the saved MEMFS source");
    assert.deepEqual(await page.evaluate(() => window.__turboPreview.geometry), oldGeometry, "restart preserves the accepted grid without an observer event");
    await assertIdle(restarted, "restart");

    assert.ok(server.requests.some(item => item.pathname === "/turbo/terminal.css" && item.status === 200));
    for (const path of ["/turbo/terminal.js", "/turbo/render.js", "/turbo/input.js", "/turbo/turbo_c.js", "/turbo/turbo_c.wasm"]) {
      assert.ok(server.requests.some(item => item.pathname === path && item.status === 200), `nested asset served: ${path}`);
    }
    assert.deepEqual(failures, [], "the real browser page has no uncaught errors");
    assert.notEqual(baseline, edited.document, "the user editing path changed the hello source");
  } finally {
    if (context) await boundedClose(() => context.close(), "browser context").catch(() => {});
    await boundedClose(() => server.close(), "local HTTP server");
  }
}

async function failureSmoke(browser, assetFailure) {
  const server = await startServer({ assetFailure });
  let context;
  try {
    context = await browser.newContext({ viewport: { width: 900, height: 620 } });
    const page = await context.newPage();
    const response = await page.goto(`${server.base}/turbo/?test=1`, { waitUntil: "domcontentloaded", timeout: timeoutMs });
    assert.equal(response?.status(), 200);
    await page.waitForFunction(() => {
      const status = document.querySelector("#status");
      return status && !status.hidden && status.textContent.includes("Preview unavailable") && !document.querySelector("#restart").hidden;
    }, null, { timeout: timeoutMs });
    const target = assetFailure === "js" ? "/turbo/turbo_c.js" : "/turbo/turbo_c.wasm";
    assert.ok(server.requests.some(item => item.pathname === target && item.status === 404), `intentional ${assetFailure} failure reached the page`);
  } finally {
    if (context) await boundedClose(() => context.close(), "browser context").catch(() => {});
    await boundedClose(() => server.close(), "local HTTP server");
  }
}

const { chromium } = await loadPlaywright();
const browser = await chromium.launch({ headless: true, timeout: timeoutMs, ...(process.env.CHROMIUM_PATH ? { executablePath: process.env.CHROMIUM_PATH } : {}) });
try {
  await normalSmoke(browser);
  await failureSmoke(browser, "js");
  await failureSmoke(browser, "wasm");
  console.log("Turbo C real-module browser checks passed");
} finally {
  try { await boundedClose(() => browser.close(), "Chromium browser"); }
  catch (error) { browser.process?.()?.kill("SIGKILL"); throw error; }
}
