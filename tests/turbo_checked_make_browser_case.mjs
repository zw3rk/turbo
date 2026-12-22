// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.

// C1/H1 regression: F9 Make in default [Checked] mode (and Unchecked)
// must succeed across CABOL-family editions — never "Flags too long" —
// with Flat/CPU/Mem metrics populated; ?contract= deep links and
// brand switches must open populated files, never a blank editor.

import assert from "node:assert/strict";

const timeoutMs = 20_000;

async function boundedClose(context) {
  let timer;
  try {
    await Promise.race([
      context.close(),
      new Promise((_, reject) => { timer = setTimeout(() => reject(new Error("context did not close")), timeoutMs); })
    ]);
  } finally { clearTimeout(timer); }
}

async function waitFor(page, predicate, message, argument = null) {
  for (let attempt = 0; attempt < 200; ++attempt) {
    try {
      const value = await page.evaluate(predicate, argument);
      if (value) return value;
    } catch { /* probe not ready yet */ }
    await page.waitForTimeout(100);
  }
  throw new Error(`Timed out waiting for ${message}`);
}

const EDITIONS = ["cabol", "lamada", "objuplc", "spada", "karda"];

export async function checkTurboCheckedMake(browser, base) {
  for (const mode of ["checked", "unchecked"]) {
    for (const lang of EDITIONS) {
      const context = await browser.newContext({ viewport: { width: 1100, height: 720 } });
      try {
        const page = await context.newPage();
        const query = mode === "unchecked" ? `?test=1&mode=unchecked&lang=${lang}` : `?test=1&lang=${lang}`;
        await page.goto(`${base}/turbo/${query}`, { waitUntil: "domcontentloaded", timeout: timeoutMs });
        await waitFor(page, () => window.__turboPreview?.ready, `${lang} ${mode} ready`);
        const ready = await page.evaluate(() => ({
          lang: window.__turboPreview.lang,
          checkMode: window.__turboPreview.checkMode,
          document: window.__turboPreview.probe().document,
        }));
        assert.equal(ready.lang, lang, `${lang} edition active`);
        assert.equal(ready.checkMode, mode, `${lang} check mode is ${mode}`);
        assert.ok(ready.document.trim().length > 40, `${lang} opens a populated template, not blank`);
        await page.locator("#editor-input").focus();
        await page.keyboard.press("F9");
        await waitFor(page, () => {
          const probe = window.__turboPreview.probe();
          const screen = (window.__turboPreview.screen || []).join("\n");
          return /Flat \d+ B │ CPU \d+ │ Mem \d+/.test(screen)
            && !probe.status.includes("Flags too long")
            && !screen.includes("Flags too long");
        }, `${lang} ${mode} Make metrics`);
      } finally {
        await boundedClose(context);
      }
    }
  }

  // Contract deep links open the requested contract file.
  for (const [lang, contract, needle] of [
    ["lamada", "minting", "Minting policy"],
    ["objuplc", "vesting", "VestingDatum"],
  ]) {
    const context = await browser.newContext({ viewport: { width: 1100, height: 720 } });
    try {
      const page = await context.newPage();
      await page.goto(`${base}/turbo/?test=1&lang=${lang}&contract=${contract}`, { waitUntil: "domcontentloaded", timeout: timeoutMs });
      await waitFor(page, needleArg => {
        if (!window.__turboPreview?.ready) return false;
        return window.__turboPreview.probe().document.includes(needleArg);
      }, `${lang} contract ${contract} opens`, needle);
      const meta = await page.evaluate(() => {
        try { return JSON.parse(localStorage.getItem("cabol-turbo-meta-v1")); } catch { return null; }
      });
      assert.ok(meta?.active?.includes(contract), `${lang} contract ${contract} is meta.active`);
    } finally {
      await boundedClose(context);
    }
  }

  // Brand switch seeds a populated template for the new edition.
  {
    const context = await browser.newContext({ viewport: { width: 1100, height: 720 } });
    try {
      const page = await context.newPage();
      await page.goto(`${base}/turbo/?test=1`, { waitUntil: "domcontentloaded", timeout: timeoutMs });
      await waitFor(page, () => window.__turboPreview?.ready, "C edition ready");
      for (const lang of ["spada", "karda"]) {
        await page.locator(`.brand[data-lang="${lang}"]`).click();
        await waitFor(page, expected => window.__turboPreview?.ready
          && window.__turboPreview?.lang === expected
          && window.__turboPreview.probe().document.trim().length > 40,
        `${lang} brand switch populated`, lang);
      }
    } finally {
      await boundedClose(context);
    }
  }
}
