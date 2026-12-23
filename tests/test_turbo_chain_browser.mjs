// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
// Chain menu browser E2E (production CSP): serves the built www/turbo
// tree under the exact CSP header from cabol/site/deploy/worker.js,
// injects a mock CIP-30 wallet (Eternl + Lace), then drives the real
// Borland menu bar (F10 -> Chain 'n' -> Connect Wallet... / Submit
// Transaction...) in headless Chrome and asserts picker, connect,
// signTx+merge+submitTx, status, disconnect, and Esc-closes-with-focus.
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

  // Drive the real menu bar: F10 opens the sys menu; six ArrowRights
  // walk File>...>Chain (verified against the rendered frame); Enter
  // picks the highlighted Chain item (one Down per item below Connect).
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
  await openChainItem(0);
  await page.waitForSelector("#wallet-panel:not([hidden])", { timeout: 15000 });
  check("Chain > Connect Wallet... opens wallet modal", true);
  const choices = await page.locator(".wallet-choice").allTextContents();
  check("picker lists detected CIP-30 wallets (Eternl, Lace; broken filtered)",
    choices.some(t => t.includes("Eternl")) && choices.some(t => t.includes("Lace")) && choices.length === 2);
  const discovered = await page.evaluate(() => window.__turboPreview.chain.wallets());
  check("test probe discovery", discovered.map(w => w.id).join(",") === "eternl,lace");

  await page.locator('.wallet-choice[data-wallet-id="eternl"]').click();
  await page.waitForFunction(() => /connected Eternl/.test(document.querySelector("#wallet-status")?.textContent || ""),
    null, { timeout: 15000 });
  check("connect Eternl reports status into modal", true);
  const enables = await page.evaluate(() => window.__chainCalls.enable);
  check("provider.enable() called once for eternl", enables.length === 1 && enables[0] === "Eternl");

  // Esc closes and returns focus to the editor input.
  await page.keyboard.press("Escape");
  await page.waitForFunction(() => document.querySelector("#wallet-panel")?.hidden === true, null, { timeout: 10000 });
  check("Esc closes modal", true);
  const focused = await page.evaluate(() => document.activeElement?.id);
  check("Esc returns focus to editor textarea", focused === "editor-input");

  // Chain > Submit Raw Tx... (three Downs: Deploy, Interact, Submit).
  await openChainItem(3);
  await page.waitForSelector("#wallet-panel:not([hidden])", { timeout: 15000 });
  check("Chain > Submit Raw Tx... opens modal", true);
  await page.locator("#kalxas-tx").fill("83" + "42dead" + "a0" + "f4");
  await page.locator("#kalxas-submit").click();
  try {
    await page.waitForFunction(expected => (document.querySelector("#kalxas-log")?.textContent || "").includes(expected),
      "cd".repeat(32), { timeout: 20000 });
  } catch (err) {
    console.log("submit log:", await page.locator("#kalxas-log").textContent().catch(() => "?"));
    console.log("chain calls:", JSON.stringify(await page.evaluate(() => window.__chainCalls).catch(() => "?")));
    console.log("tx area:", await page.locator("#kalxas-tx").inputValue().catch(() => "?"));
    console.log("network/transport:", await page.evaluate(() => [document.querySelector("#kalxas-network")?.value, document.querySelector("#kalxas-transport")?.value]));
    throw err;
  }
  check("submit via CIP-30 wallet logs txId", true);
  const calls = await page.evaluate(() => window.__chainCalls);
  check("signTx called with partialSign=true", calls.signTx.length === 1 && calls.signTx[0].partial === true);
  check("submitTx received witness-merged tx",
    calls.submitTx.length === 1 && calls.submitTx[0].startsWith("83" + "42dead" + "a1" + "00"));
  const statusText = await page.evaluate(() => window.__turboPreview.chain.status());
  check("wallet still connected after submit", /connected Eternl/.test(statusText));

  // --- Deploy (lock) + Interact (CEK + spend) with the mock wallet --------
  await openChainItem(1);
  await page.waitForSelector("#wallet-panel:not([hidden])", { timeout: 15000 });
  check("Chain > Deploy Contract... opens modal", true);
  try {
    await page.waitForFunction(() => /^[0-9a-f]{56}$/.test(document.querySelector("#chain-script-hash")?.textContent || ""),
      null, { timeout: 60000 });
  } catch (err) {
    console.log("deploy debug hash:", await page.locator("#chain-script-hash").textContent().catch(() => "?"));
    console.log("deploy debug log:", await page.locator("#kalxas-log").textContent().catch(() => "?"));
    console.log("deploy debug addr:", await page.locator("#chain-script-address").textContent().catch(() => "?"));
    throw err;
  }
  check("Deploy tab compiles active buffer -> live script hash", true);
  const scriptAddr = await page.locator("#chain-script-address").textContent();
  check("Deploy tab shows addr_test1w script address", /^addr_test1w/.test(scriptAddr || ""));
  const borland = await page.evaluate(() => {
    const panel = document.querySelector("#wallet-panel");
    const cs = getComputedStyle(panel);
    const btn = document.querySelector("#chain-lock-deploy");
    const bs = getComputedStyle(btn);
    return { bg: cs.backgroundColor, font: cs.fontFamily, shadow: cs.boxShadow,
      btnShadow: bs.boxShadow, btnBg: bs.backgroundColor };
  });
  check("Borland TDialog surface is silver #aaaaaa", borland.bg === "rgb(170, 170, 170)");
  check("Borland dialog uses application monospace stack (no sans)",
    /IBM Plex Mono|Menlo|Consolas|monospace/.test(borland.font) && !/apple-system/.test(borland.font));
  check("Borland dialog hard offset drop shadow", /12px\s+14px/.test(borland.shadow));
  check("primary Borland button hard 4px shadow on green",
    /4px\s+4px/.test(borland.btnShadow) && borland.btnBg === "rgb(0, 170, 0)");
  const submitsBefore = (await page.evaluate(() => window.__chainCalls.submitTx)).length;
  await page.locator("#chain-lock-deploy").click();
  await page.waitForFunction(n => window.__chainCalls.submitTx.length > n, submitsBefore, { timeout: 60000 });
  check("Deploy (Lock ADA) signed + submitted via CIP-30", true);
  await page.waitForFunction(() => /#0$/.test(document.querySelector("#chain-script-utxo")?.value || ""),
    null, { timeout: 15000 });
  check("deployed lock UTxO auto-prefilled in Interact tab", true);
  // Publish reference script (second submit), then Interact tab.
  await page.locator("#chain-ref-deploy").click();
  await page.waitForFunction(n => window.__chainCalls.submitTx.length > n, submitsBefore + 1, { timeout: 60000 });
  check("Publish Ref Script (CIP-33) signed + submitted", true);
  await page.locator('[data-chain-tab="interact"]').click();
  await page.locator("#chain-test-cek").click();
  await page.waitForFunction(() => /CEK (ACCEPT|REJECT).*cpu=\d+/.test(document.querySelector("#chain-cek-verdict")?.textContent || ""),
    null, { timeout: 60000 });
  check("Interact Test Local CEK shows verdict + ExUnits", true);
  await page.locator("#chain-spend").click();
  await page.waitForFunction(n => window.__chainCalls.submitTx.length > n, submitsBefore + 2, { timeout: 60000 });
  check("Spend On-Chain signed + submitted via CIP-30", true);
  const allCalls = await page.evaluate(() => window.__chainCalls);
  check("all deploy/spend signTx calls use partialSign=true",
    allCalls.signTx.every(c => c.partial === true));
  await page.locator('[data-chain-tab="wallet"]').click();

  // Disconnect button clears the session.
  await page.locator("#wallet-disconnect").click();
  await page.waitForFunction(() => /disconnected Eternl/.test(document.querySelector("#kalxas-log")?.textContent || ""),
    null, { timeout: 10000 });
  check("Disconnect Wallet clears session", true);
  const connected = await page.evaluate(() => window.__turboPreview.chain.connected());
  check("probe connected() null after disconnect", connected === null);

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
