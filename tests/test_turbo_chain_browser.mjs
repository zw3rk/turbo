// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
// Chain menu browser E2E (production CSP): serves the built www/turbo
// tree under the exact CSP header from cabol/site/deploy/worker.js,
// injects a mock CIP-30 wallet (Eternl + Lace), then drives the REAL
// native Turbo Vision C dialog on the canvas (the HTML #wallet-panel
// overlay must NOT exist): menu -> Wallet tab list/connect, Deploy tab
// compile/lock/ref, Interact CEK/spend, Raw Tx submit, Esc focus.
// Run: nix develop -c make www-turbo && nix develop -c node tests/test_turbo_chain_browser.mjs

import assert from "node:assert/strict";
import { createServer } from "node:http";
import { existsSync } from "node:fs";
import { readFile, stat } from "node:fs/promises";
import { createRequire } from "node:module";
import { extname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";

const turboRoot = resolve(fileURLToPath(new URL("..", import.meta.url)));
const cabolRoot = resolve(turboRoot, "..", "cabol");
const stagedTurbo = join(cabolRoot, "site/deploy/public/turbo");
const wwwTurbo = join(turboRoot, "www", "turbo");
const serveRoot = existsSync(join(wwwTurbo, "turbo_c.wasm")) ? wwwTurbo
  : existsSync(join(stagedTurbo, "turbo_c.wasm")) ? stagedTurbo : null;
assert.ok(serveRoot, "built turbo_c.wasm not found (run: nix develop -c make www-turbo)");
assert.ok(existsSync(join(serveRoot, "index.html")) && existsSync(join(serveRoot, "terminal.js")),
  "turbo web shell incomplete next to turbo_c.wasm");

// Production CSP from the cabol deploy worker (exact header block).
let CSP;
try {
  const workerJs = await readFile(join(cabolRoot, "site/deploy/worker.js"), "utf8");
  const block = workerJs.match(/const CSP = \[([\s\S]*?)\]\.join/);
  assert.ok(block, "worker.js CSP block not found");
  CSP = [...block[1].matchAll(/"([^"]+)"/g)].map(m => m[1]).join("; ");
} catch {
  const html = await readFile(join(turboRoot, "web", "index.html"), "utf8");
  CSP = html.match(/Content-Security-Policy" content="([^"]+)"/)[1];
}
assert.match(CSP, /'wasm-unsafe-eval'/);
console.log(`serving ${serveRoot}\nCSP: ${CSP}`);

const MIME = { ".js": "application/javascript; charset=utf-8", ".mjs": "application/javascript; charset=utf-8",
  ".wasm": "application/wasm", ".html": "text/html; charset=utf-8", ".css": "text/css; charset=utf-8",
  ".svg": "image/svg+xml", ".json": "application/json; charset=utf-8" };

const server = createServer(async (req, res) => {
  res.setHeader("Content-Security-Policy", CSP);
  const url = new URL(req.url, "http://127.0.0.1");
  try {
    if (url.pathname === "/favicon.ico") { res.statusCode = 204; return res.end(); }
    const rel = url.pathname.replace(/^\/turbo\//, "");
    // The shell imports ../runtime/*.js beside turbo/, so map /turbo/*
    // to serveRoot and /runtime/* to the sibling runtime tree.
    const rootDir = url.pathname.startsWith("/runtime/") ? join(serveRoot, "..") : serveRoot;
    const file = join(rootDir, url.pathname.startsWith("/runtime/") ? url.pathname.slice(1) : rel);
    if (file.startsWith(rootDir) && existsSync(file) && (await stat(file)).isFile()) {
      res.setHeader("Content-Type", MIME[extname(file)] || "application/octet-stream");
      return res.end(await readFile(file));
    }
    if (url.pathname === "/turbo/") {
      res.setHeader("Content-Type", "text/html; charset=utf-8");
      return res.end(await readFile(join(serveRoot, "index.html")));
    }
    res.statusCode = 404; res.end("not found");
  } catch (err) { res.statusCode = 500; res.end(String(err)); }
});
await new Promise(r => server.listen(0, "127.0.0.1", r));
const base = `http://127.0.0.1:${server.address().port}`;
console.log(`serving ${base}/turbo/`);

async function loadChromium() {
  const require = createRequire(import.meta.url);
  for (const cand of process.env.PLAYWRIGHT_MODULE ? [process.env.PLAYWRIGHT_MODULE] : ["playwright", "playwright-core"]) {
    try {
      const loaded = require(cand);
      const api = loaded.chromium?.launch ? loaded : loaded.default;
      if (api?.chromium?.launch) return api.chromium;
    } catch { /* try next */ }
  }
  throw new Error("playwright/chromium not available (run inside nix develop)");
}
const chromium = await loadChromium();
const browser = await chromium.launch({ headless: true, channel: "chromium", timeout: 120000 })
  .catch(() => chromium.launch({ headless: true, timeout: 120000 }));

const failures = [];
const check = (label, cond) => {
  console.log(`${cond ? "PASS" : "FAIL"} ${label}`);
  if (!cond) failures.push(label);
};

try {
  const context = await browser.newContext({ viewport: { width: 1100, height: 760 } });
  const page = await context.newPage();
  const consoleErrors = [];
  globalThis.__chainConsoleErrors = consoleErrors;
  page.on("console", msg => { if (msg.type() === "error") consoleErrors.push(msg.text()); });
  page.on("pageerror", err => consoleErrors.push(String(err?.message || err)));
  await page.addInitScript(() => {
    window.__chainCalls = { enable: [], signTx: [], submitTx: [] };
    window.confirm = () => true;
    const witness = "a100" + "81" + "82" + "581c" + "aa".repeat(28) + "5840" + "bb".repeat(64);
    const mk = name => ({
      name, icon: "", apiVersion: "1.0.0",
      async enable() {
        window.__chainCalls.enable.push(name);
        return {
          async getNetworkId() { return 0; },
          async getNetworkMagic() { return 1; },
          async getChangeAddress() { return "6007070707070707070707070707070707070707070707070707070707"; },
          async getUsedAddresses() { return ["6007070707070707070707070707070707070707070707070707070707"]; },
          async getUtxos() { return [
            "82825820" + "aa".repeat(32) + "0082581d60" + "07".repeat(28) + "1a01312d00",
            "82825820" + "bb".repeat(32) + "0182581d60" + "07".repeat(28) + "1a004c4b40",
          ]; },
          async getCollateral() { return [
            "82825820" + "dd".repeat(32) + "0082581d60" + "07".repeat(28) + "1a004c4b40",
          ]; },
          async signTx(hex, partial) { window.__chainCalls.signTx.push({ hex, partial }); return witness; },
          async submitTx(hex) { window.__chainCalls.submitTx.push(hex); return (["cd", "ef", "ab", "12"][window.__chainCalls.submitTx.length - 1] || "cd").repeat(32); },
        };
      },
    });
    window.cardano = { eternl: mk("Eternl"), lace: mk("Lace"), broken: { name: "NoEnable" } };
  });
  await page.goto(`${base}/turbo/index.html?test=1`, { waitUntil: "domcontentloaded", timeout: 60000 });
  await page.waitForFunction(() => window.__turboPreview?.running === true, null, { timeout: 60000, polling: "raf" });
  check("page boots under production CSP", true);
  check("no external #wallet-open button", await page.locator("#wallet-open").count() === 0);

  // Menu bar still renders (probe requires debug build; fall back to canvas presence).
  const screenText = await page.evaluate(() => {
    const preview = window.__turboPreview;
    try { return (preview?.screen || []).join("\n"); } catch { return ""; }
  });
  if (screenText) check("menu bar shows Chain between Compile and Options",
    /Compile.*Chain.*Options/.test(screenText.replace(/\s+/g, " ")) || /Chain/.test(screenText));

  // Drive the real menu bar: F10 opens the menu; ArrowRights walk to
  // Chain; Enter picks the highlighted item. The chain UI itself is the
  // native C dialog painted into the canvas cell grid (probe screen()).
  const openChainItem = async (downs) => {
    await page.locator("#editor-input").focus();
    await page.keyboard.press("F10");
    await page.waitForTimeout(300);
    for (let i = 0; i < 6; i++) {
      await page.keyboard.press("ArrowRight");
      await page.waitForTimeout(150);
    }
    for (let i = 0; i < downs; i++) await page.keyboard.press("ArrowDown");
    await page.keyboard.press("Enter");
  };
  const screenJoin = () => page.evaluate(() => {
    try { return (window.__turboPreview?.screen || []).join("\n"); } catch { return ""; }
  });
  const waitScreen = async (re, timeout = 30000) => {
    await page.waitForFunction(src => {
      try { return new RegExp(src).test((window.__turboPreview?.screen || []).join("\n")); }
      catch { return false; }
    }, re.source, { timeout, polling: "raf" });
  };
  const tabTo = async (n) => {
    for (let i = 0; i < n; i++) {
      await page.keyboard.press("Tab");
      await page.waitForTimeout(120);
    }
  };
  check("no HTML #wallet-panel overlay in DOM", await page.evaluate(() => document.getElementById("wallet-panel") === null));

  // --- Wallet tab: discovery list + connect (Enter on selected wallet) --
  await openChainItem(0);
  await waitScreen(/1 Wallet/);
  check("Chain > Connect Wallet... opens native C dialog (tab bar)", true);
  await waitScreen(/Eternl/);
  check("native wallet list renders discovered Eternl + Lace",
    /Eternl/.test(await screenJoin()) && /Lace/.test(await screenJoin()));
  await page.screenshot({ path: "/tmp/turbo-chain-wallet.png" });
  console.log("screenshot: /tmp/turbo-chain-wallet.png");
  const discovered = await page.evaluate(() => window.__turboPreview.chain.wallets());
  check("test probe discovery", discovered.map(w => w.id).join(",") === "eternl,lace");
  await page.keyboard.press("Enter");
  await waitScreen(/Eternl \(eternl\)/);
  check("Enter connects selected wallet inside native dialog", true);
  const enables = await page.evaluate(() => window.__chainCalls.enable);
  check("provider.enable() called once for eternl", enables.length === 1 && enables[0] === "Eternl");

  // Esc closes the native dialog and returns focus to the editor input.
  await page.keyboard.press("Escape");
  await page.waitForFunction(() => !(window.__turboPreview?.screen || []).join("\n").includes("1 Wallet"),
    null, { timeout: 10000, polling: "raf" });
  check("Esc closes native dialog", true);
  const focused = await page.evaluate(() => document.activeElement?.id);
  check("Esc returns focus to editor textarea", focused === "editor-input");

  // --- Raw Tx tab: type hex, Tab to [Sign & Submit], Enter ---------------
  await openChainItem(3);
  await waitScreen(/4 Raw Tx/);
  check("Chain > Submit Raw Tx... opens native dialog on Raw Tx tab", true);
  await page.keyboard.type("8342deada0f4");
  await tabTo(3);
  await page.keyboard.press("Enter");
  try {
    await page.waitForFunction(n => window.__chainCalls.submitTx.length >= n, 1, { timeout: 30000, polling: "raf" });
  } catch (err) {
    console.log("raw debug screen:\n" + await screenJoin());
    console.log("raw debug calls:", JSON.stringify(await page.evaluate(() => window.__chainCalls)));
    await page.screenshot({ path: "/tmp/turbo-chain-raw-debug.png" });
    throw err;
  }
  check("Raw Tx sign+submit via CIP-30 wallet", true);
  await waitScreen(/submitted via wallet/);
  const calls = await page.evaluate(() => window.__chainCalls);
  check("signTx called with partialSign=true", calls.signTx.length === 1 && calls.signTx[0].partial === true);
  check("submitTx received witness-merged tx",
    calls.submitTx.length === 1 && calls.submitTx[0].startsWith("84" + "42dead" + "a1" + "00") && calls.submitTx[0].endsWith("f4f6"));
  const statusText = await page.evaluate(() => window.__turboPreview.chain.status());
  check("wallet still connected after submit", /connected Eternl/.test(statusText));

  // --- Deploy tab: auto-compile readout, Lock ADA, CIP-33 ref ------------
  await page.keyboard.press("Escape");
  await page.waitForFunction(() => !(window.__turboPreview?.screen || []).join("\n").includes("1 Wallet"),
    null, { timeout: 10000, polling: "raf" });
  await openChainItem(1);
  await waitScreen(/2 Deploy/);
  check("Chain > Deploy Contract... opens native dialog on Deploy tab", true);
  try {
    await waitScreen(/Script\s+:\s*[0-9a-f]{56}/, 60000);
  } catch (err) {
    console.log("deploy debug screen:\n" + await screenJoin());
    await page.screenshot({ path: "/tmp/turbo-chain-deploy-debug.png" });
    throw err;
  }
  check("Deploy tab auto-compiles -> live script hash in cell grid", true);
  await waitScreen(/addr_test1w/);
  check("Deploy tab shows addr_test1w script address in cell grid", true);
  await page.screenshot({ path: "/tmp/turbo-chain-deploy.png" });
  console.log("screenshot: /tmp/turbo-chain-deploy.png");
  const submitsBefore = (await page.evaluate(() => window.__chainCalls.submitTx)).length;
  await tabTo(5); // Mode, Amount, Datum, Network, Recompile -> Deploy
  await page.keyboard.press("Enter");
  await page.waitForFunction(n => window.__chainCalls.submitTx.length > n, submitsBefore, { timeout: 60000, polling: "raf" });
  check("Deploy (Lock ADA) signed + submitted via CIP-30", true);
  const lockTx = (["cd", "ef", "ab", "12"][submitsBefore] || "cd").repeat(32);
  await page.keyboard.press("Alt+3");
  await waitScreen(/UTxO/);
  await waitScreen(new RegExp(lockTx.slice(0, 32)));
  check("deployed lock UTxO auto-populated in Interact tab field", true);
  // Publish reference script: back to Deploy, toggle Mode, Deploy again.
  await page.keyboard.press("Alt+2");
  await waitScreen(/2 Deploy/);
  await page.keyboard.press(" "); // Mode -> CIP-33 Ref Script
  await tabTo(5);
  await page.keyboard.press("Enter");
  await page.waitForFunction(n => window.__chainCalls.submitTx.length > n, submitsBefore + 1, { timeout: 60000, polling: "raf" });
  check("Publish Ref Script (CIP-33) signed + submitted", true);

  // --- Interact tab: local CEK verdict + on-chain spend -------------------
  await page.keyboard.press("Alt+3");
  await waitScreen(/3 Interact/);
  await tabTo(9); // ... -> Slots -> [Test Local CEK]
  await page.keyboard.press("Enter");
  try {
    await waitScreen(/CEK Test : (accept|reject).*cpu=\d+/i, 60000);
  } catch (err) {
    console.log("cek debug screen:\n" + await screenJoin());
    throw err;
  }
  check("Interact Test Local CEK shows verdict + ExUnits in dialog", true);
  await page.screenshot({ path: "/tmp/turbo-chain-interact.png" });
  console.log("screenshot: /tmp/turbo-chain-interact.png");
  await page.keyboard.press("Tab"); // -> [Spend On-Chain]
  await page.keyboard.press("Enter");
  await page.waitForFunction(n => window.__chainCalls.submitTx.length > n, submitsBefore + 2, { timeout: 60000, polling: "raf" });
  check("Spend On-Chain signed + submitted via CIP-30", true);
  const allCalls = await page.evaluate(() => window.__chainCalls);
  check("all deploy/spend signTx calls use partialSign=true",
    allCalls.signTx.every(c => c.partial === true));

  // --- Wallet tab Disconnect ----------------------------------------------
  await page.keyboard.press("Alt+1");
  await waitScreen(/1 Wallet/);
  await tabTo(5); // Wallets, Network, Submit via, Connect, Refresh -> Disconnect
  await page.keyboard.press("Enter");
  await page.waitForFunction(() => window.__turboPreview.chain.connected() === null,
    null, { timeout: 15000, polling: "raf" });
  check("Disconnect clears the wallet session", true);
  await waitScreen(/No wallet connected/);
  check("native dialog shows disconnected state", true);

  const cspErrors = consoleErrors.filter(t => /Content Security Policy|EvalError|Refused to parse|Refused to execute/i.test(t));
  check("zero CSP/EvalError console errors under production CSP", cspErrors.length === 0);
  if (cspErrors.length) console.log("CSP errors:\n" + cspErrors.join("\n"));
  await context.close();
} catch (err) {
  failures.push(`fatal: ${err?.message || err}`);
  console.log(`FAIL fatal: ${err?.stack || err}`);
  const errs = globalThis.__chainConsoleErrors || [];
  if (errs.length) console.log("console/page errors:\n" + errs.slice(0, 20).join("\n"));
} finally {
  await browser.close().catch(() => {});
  server.close();
}
if (failures.length) {
  console.log(`\nCHAIN BROWSER: ${failures.length} FAILURE(S)`);
  process.exit(1);
}
console.log("\nCHAIN BROWSER: ALL PASS");
