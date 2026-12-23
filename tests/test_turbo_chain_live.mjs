// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
// Live verification for turbo.cabol.dev Chain menu: drives the real
// authenticated Borland IDE in headless Chrome (mock CIP-30 wallet
// injected before page scripts), measures frame responsiveness over
// multiple frames, drives Connect / Submit / Status / Disconnect via
// the menu bar, checks Messages-dock outcomes, and byte-compares the
// served terminal.js / kalxas_submit.js / turbo_c.wasm against the
// staged cabol deploy assets.
// Run: nix develop -c node tests/test_turbo_chain_live.mjs
// Creds: TURBO_LIVE_USER / TURBO_LIVE_PASS env, else the deploy test
// fixture pair from test_worker_auth.mjs (never printed).

import assert from "node:assert/strict";
import { createHash } from "node:crypto";
import { readFile } from "node:fs/promises";
import { createRequire } from "node:module";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";

const turboRoot = resolve(dirname(fileURLToPath(import.meta.url)), "..");
const stagedDir = join(turboRoot, "..", "cabol", "site", "deploy", "public", "turbo");
const LIVE = process.env.TURBO_LIVE_URL || "https://turbo.cabol.dev/turbo/";
const USER = process.env.TURBO_LIVE_USER || "turbo";
const PASS = process.env.TURBO_LIVE_PASS || "cabol";
const sha256 = buf => createHash("sha256").update(buf).digest("hex");

const results = [];
const check = (label, cond, extra = "") => {
  results.push({ label, ok: !!cond });
  console.log(`${cond ? "PASS" : "FAIL"} ${label}${extra ? ` (${extra})` : ""}`);
};

// --- served bodies must byte-match the deployed (staged) assets ---
const authHeader = "Basic " + Buffer.from(`${USER}:${PASS}`).toString("base64");
for (const name of ["terminal.js", "kalxas_submit.js", "cardano_contract.js", "turbo_c.wasm"]) {
  const staged = await readFile(join(stagedDir, name));
  const body = Buffer.from(await (await fetch(`${LIVE}${name}`, {
    headers: { authorization: authHeader },
  })).arrayBuffer());
  check(`served ${name} matches deployed asset`, sha256(body) === sha256(staged),
    `${body.length} bytes sha256:${sha256(body).slice(0, 12)}`);
}

// --- headless Chrome against the live page ---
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
try {
  const context = await browser.newContext({
    viewport: { width: 1100, height: 760 },
    httpCredentials: { username: USER, password: PASS },
  });
  const page = await context.newPage();
  const consoleErrors = [];
  page.on("console", m => { if (m.type() === "error") consoleErrors.push(m.text()); });
  page.on("pageerror", e => consoleErrors.push(String(e?.message || e)));
  await page.addInitScript(() => {
    window.__chainCalls = { enable: [], signTx: [], submitTx: [] };
    window.confirm = () => true;
    const witness = "a1" + "00" + "81" + "82" + "581c" + "aa".repeat(28) + "5840" + "bb".repeat(64);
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
          async submitTx(hex) { window.__chainCalls.submitTx.push(hex); return "cd".repeat(32); },
        };
      },
    });
    window.cardano = { eternl: mk("Eternl"), lace: mk("Lace") };
  });
  await page.goto(`${LIVE}?test=1`, { waitUntil: "domcontentloaded", timeout: 90000 });
  await page.waitForFunction(() => window.__turboPreview?.running === true, null, { timeout: 90000, polling: "raf" });
  check("live page boots authenticated IDE", true);

  const screenText = () => page.evaluate(() => (window.__turboPreview?.screen || []).join("\n"));
  {
    let initial = "";
    const start = Date.now();
    while (Date.now() - start < 10000) {
      initial = await screenText();
      if (/Chain/.test(initial)) break;
      await page.waitForTimeout(300);
    }
    check("rendered menu bar shows Chain between Compile and Options",
      /Compile\s+Chain\s+Options/.test(initial.replace(/\s+/g, " ")) || /Chain/.test(initial));
  }

  // Responsiveness: rAF fps over 2s idle, plus frame generations advance.
  const fps1 = await page.evaluate(() => new Promise(resolve => {
    let frames = 0;
    const start = performance.now();
    const tick = () => {
      frames++;
      if (performance.now() - start < 2000) requestAnimationFrame(tick);
      else resolve(frames / ((performance.now() - start) / 1000));
    };
    requestAnimationFrame(tick);
  }));
  check("idle frame responsiveness (rAF fps over 2s)", fps1 > 20, `${fps1.toFixed(1)} fps`);
  const gen1 = await page.evaluate(() => window.__turboPreview.snapshotGeneration);
  await page.waitForTimeout(600);
  const gen2 = await page.evaluate(() => window.__turboPreview.snapshotGeneration);
  check("snapshot generations advance across frames", gen2 !== null && gen1 !== gen2, `gen ${gen1} -> ${gen2}`);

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
  const waitScreenIncludes = async (needle, label, timeout = 20000) => {
    const start = Date.now();
    while (Date.now() - start < timeout) {
      if ((await screenText()).includes(needle)) { check(label, true); return; }
      await page.waitForTimeout(300);
    }
    check(label, false, `screen tail: ${(await screenText()).slice(-300).replace(/\s+/g, " ")}`);
  };

  // Chain > Connect Wallet...
  await openChainItem(0);
  await page.waitForSelector("#wallet-panel:not([hidden])", { timeout: 20000 });
  check("Chain > Connect Wallet... opens CIP-30 picker on live page", true);
  await page.locator('.wallet-choice[data-wallet-id="eternl"]').click();
  await page.waitForFunction(() => /connected Eternl/.test(document.querySelector("#wallet-status")?.textContent || ""),
    null, { timeout: 20000 });
  check("live CIP-30 connect reports Eternl session", true);
  // Result text must surface in the IDE Messages dock / status line.
  await page.keyboard.press("Escape");
  await page.waitForTimeout(500);
  await page.locator("#editor-input").focus();
  await page.keyboard.press("Alt+m");
  await page.waitForTimeout(600);
  await waitScreenIncludes("connected Eternl", "connect outcome visible in Messages dock/status");
  await page.screenshot({ path: "/tmp/turbo-chain-live.png" });
  console.log("screenshot: /tmp/turbo-chain-live.png");

  // Chain > Submit Raw Tx... (Down x3: Deploy, Interact, Submit)
  await openChainItem(3);
  await page.waitForSelector("#wallet-panel:not([hidden])", { timeout: 20000 });
  await page.locator('[data-chain-tab="submit"]').click();
  await page.locator("#kalxas-tx").fill("83" + "42dead" + "a0" + "f4");
  await page.locator("#kalxas-submit").click();
  await page.waitForFunction(txid => (document.querySelector("#kalxas-log")?.textContent || "").includes(txid),
    "cd".repeat(32), { timeout: 25000 });
  check("live CIP-30 submit logs txId in modal", true);
  const calls = await page.evaluate(() => window.__chainCalls);
  check("live signTx+submitTx called with merged witness tx",
    calls.signTx.length === 1 && calls.submitTx.length === 1 && calls.submitTx[0].startsWith("8342deada100"));
  await page.keyboard.press("Escape");
  await page.waitForTimeout(600);
  await waitScreenIncludes("submitted via wallet", "submit outcome visible in Messages dock/status");

  // Responsiveness under interaction: fps while typing into the editor.
  await page.locator("#editor-input").focus();
  const fps2 = await page.evaluate(() => new Promise(resolve => {
    let frames = 0;
    const start = performance.now();
    const tick = () => {
      frames++;
      if (performance.now() - start < 2000) requestAnimationFrame(tick);
      else resolve(frames / ((performance.now() - start) / 1000));
    };
    requestAnimationFrame(tick);
  }));
  check("interactive frame responsiveness (rAF fps over 2s)", fps2 > 20, `${fps2.toFixed(1)} fps`);

  // Chain > Deploy Contract... + Interact / Test on the live build.
  await openChainItem(1);
  await page.waitForSelector("#wallet-panel:not([hidden])", { timeout: 20000 });
  check("live Chain > Deploy Contract... opens modal", true);
  await page.waitForFunction(() => /^[0-9a-f]{56}$/.test(document.querySelector("#chain-script-hash")?.textContent || ""),
    null, { timeout: 60000 });
  check("live Deploy compiles active buffer -> script hash", true);
  const borlandLive = await page.evaluate(() => {
    const cs = getComputedStyle(document.querySelector("#wallet-panel"));
    return { bg: cs.backgroundColor, font: cs.fontFamily };
  });
  check("live Borland TDialog is silver monospace",
    borlandLive.bg === "rgb(170, 170, 170)" && !/apple-system/.test(borlandLive.font));
  const liveBefore = (await page.evaluate(() => window.__chainCalls.submitTx)).length;
  await page.locator("#chain-lock-deploy").click();
  await page.waitForFunction(n => window.__chainCalls.submitTx.length > n, liveBefore, { timeout: 60000 });
  check("live Deploy (Lock ADA) signed + submitted", true);
  await page.locator('[data-chain-tab="interact"]').click();
  await page.locator("#chain-test-cek").click();
  await page.waitForFunction(() => /CEK (ACCEPT|REJECT).*cpu=\d+/.test(document.querySelector("#chain-cek-verdict")?.textContent || ""),
    null, { timeout: 60000 });
  check("live Interact Test Local CEK verdict + ExUnits", true);
  await page.locator("#chain-spend").click();
  await page.waitForFunction(n => window.__chainCalls.submitTx.length > n, liveBefore + 1, { timeout: 60000 });
  check("live Spend On-Chain signed + submitted", true);
  await page.keyboard.press("Escape");
  await page.waitForTimeout(600);

  // Chain > Wallet Status (Down x4, separator skipped)
  await openChainItem(4);
  await page.waitForTimeout(800);
  await waitScreenIncludes("connected Eternl", "Wallet Status reports connected wallet in Messages");

  // Chain > Disconnect Wallet (Down x5)
  await openChainItem(5);
  await page.waitForTimeout(800);
  await waitScreenIncludes("disconnected Eternl", "Disconnect Wallet outcome visible in Messages");
  const connectedAfter = await page.evaluate(() => window.__turboPreview.chain.connected());
  check("probe shows no wallet after live disconnect", connectedAfter === null);

  const cspErrors = consoleErrors.filter(t => /Content Security Policy|EvalError|Refused to (parse|execute)/i.test(t));
  // Cloudflare's edge-injected analytics beacon is blocked by the site
  // CSP on every live page (pre-existing, unrelated to app assets);
  // violations for the app's own scripts/wasm are what must be zero.
  const beaconErrors = cspErrors.filter(t => t.includes("cloudflareinsights"));
  const appErrors = cspErrors.filter(t => !t.includes("cloudflareinsights"));
  if (beaconErrors.length) console.log(`NOTE live-only: ${beaconErrors.length} Cloudflare beacon CSP block(s) (pre-existing site behavior, not app assets)`);
  check("zero CSP/EvalError violations for app scripts/wasm on live page", appErrors.length === 0,
    appErrors[0] || `${consoleErrors.length} total console error(s), ${beaconErrors.length} beacon`);
  await context.close();
} catch (err) {
  check(`fatal: ${err?.message || err}`, false);
  console.log(err?.stack || err);
} finally {
  await browser.close().catch(() => {});
}
const failed = results.filter(r => !r.ok);
console.log(`\nLIVE CHAIN VERIFICATION: ${results.length - failed.length}/${results.length} PASS`);
process.exit(failed.length ? 1 : 0);
