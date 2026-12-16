// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.

import assert from "node:assert/strict";

const timeoutMs = 20_000;
const storageKey = "timui.turbo-c.workspace.v1";
const seededSource = "       IDENTIFICATION DIVISION.\n       CONTRACT-ID. V3-BENCH-VESTING.\n       AUTHOR. \"V3-BENCH\".\n       DATE-WRITTEN. \"2026-12-07\".\n       SCRIPT-PURPOSE. SPENDING.\n      *\n      * Vesting: datum Constr 0 [beneficiary pkh28, deadline int].\n      * Accept iff the beneficiary signed and the validity lower\n      * bound is finite and strictly greater than the deadline.\n      *\n       ENVIRONMENT DIVISION.\n       CONFIGURATION SECTION.\n       COMPILER-TARGET. CARDANO-UPLC-V3.\n      *\n       DATA DIVISION.\n       LINKAGE SECTION.\n       01 SCRIPT-CONTEXT.\n       05 SCRIPT-TRANSACTION.\n          10 FILLER PIC X(1).\n      *\n       05 VESTING-REDEEMER.\n          10 FILLER           PIC X(1).\n       05 SCRIPT-INFO.\n\n       10 VESTING-DATUM.\n          15 BENEFICIARY      PIC X(28).\n          15 DEADLINE         PIC S9(18) COMP-5.\n      *\n       PROCEDURE DIVISION.\n       VALIDATE-VESTING.\n           VALIDATE SIGNATURE OF BENEFICIARY.\n           VALIDATE TIME-RANGE IS AFTER DEADLINE.\n           ACCEPT.\n\n       END CONTRACT V3-BENCH-VESTING.\n";

async function bounded(operation, label) {
  let timer;
  try {
    return await Promise.race([
      operation(),
      new Promise((_, reject) => {
        timer = setTimeout(() => reject(new Error(`${label} exceeded ${timeoutMs} ms`)), timeoutMs);
      }),
    ]);
  } finally { clearTimeout(timer); }
}

async function withContext(browser, body) {
  const context = await bounded(
    () => browser.newContext({ viewport: { width: 900, height: 620 } }),
    "standalone release browser context creation",
  );
  let failure;
  try {
    await body(context);
  } catch (error) {
    failure = error;
  }
  try {
    await bounded(() => context.close(), "standalone release context cleanup");
  } catch (error) {
    failure = failure
      ? new AggregateError([failure, error], "Release check and context cleanup both failed.")
      : error;
  }
  if (failure) throw failure;
}

export async function checkTurboReleaseSingle(browser, base) {
  await withContext(browser, async context => {
    const page = await bounded(() => context.newPage(), "standalone release page creation");
    const requests = [];
    const pageErrors = [];
    page.on("request", request => requests.push({
      url: request.url(),
      resourceType: request.resourceType(),
    }));
    page.on("pageerror", error => pageErrors.push(error.message));

    const response = await bounded(
      () => page.goto(`${base}/turbo/standalone-release.html`, {
        waitUntil: "domcontentloaded", timeout: timeoutMs,
      }),
      "standalone release navigation",
    );
    assert.equal(response?.status(), 200, "the standalone release document loads");
    assert.equal(new URL(page.url()).search, "", "the release route has no test-mode query");
    assert.equal(await page.evaluate(() => typeof window.__turboPreview), "undefined",
      "release HTML does not expose the debug preview probe");

    await bounded(() => page.waitForFunction(() => {
      const screen = document.querySelector("#screen");
      const input = document.querySelector("#editor-input");
      const status = document.querySelector("#status");
      const restart = document.querySelector("#restart");
      return screen?.classList.contains("is-running") && input && !input.disabled &&
        status?.hidden === true && restart?.hidden === true;
    }, null, { timeout: timeoutMs }), "standalone release editor readiness");
    assert.equal(await page.evaluate(() => typeof window.__turboPreview), "undefined",
      "release startup remains free of test instrumentation");

    const previousRecord = await bounded(() => page.evaluate(key => localStorage.getItem(key), storageKey),
      "initial release workspace record read");
    const marker = `\n/* standalone-release-save-${Date.now()} */\n`;
    const expectedSource = seededSource + marker;
    const expectedBase64 = Buffer.from(expectedSource, "utf8").toString("base64");
    const input = page.locator("#editor-input");
    await bounded(() => input.focus(), "release editor focus");
    await bounded(() => page.keyboard.press("Control+End"), "release editor end-of-file shortcut");
    await bounded(() => page.keyboard.insertText(marker), "release editor input");
    await bounded(() => input.press("F2"), "release F2 save");

    await bounded(() => page.waitForFunction(({ key, previous, expected }) => {
      const raw = localStorage.getItem(key);
      if (!raw || raw === previous) return false;
      try {
        const record = JSON.parse(raw);
        return record?.version === 1 && Array.isArray(record.files) &&
          record.files.some(file => file?.path === "new.cabol" && file.data === expected);
      } catch { return false; }
    }, { key: storageKey, previous: previousRecord, expected: expectedBase64 },
    { timeout: timeoutMs }), "release F2 exact workspace snapshot");

    const saved = await bounded(() => page.evaluate(key => localStorage.getItem(key), storageKey),
      "saved release workspace record read");
    const record = JSON.parse(saved);
    assert.equal(record.version, 1, "F2 stores the versioned workspace record");
    const source = record.files.find(file => file.path === "new.cabol");
    assert.ok(source, "saved workspace includes the real CABOL source file");
    const decodedSource = Buffer.from(source.data, "base64").toString("utf8");
    assert.equal(decodedSource, expectedSource,
      "release Wasm F2 saves the exact seeded source plus real browser input");

    assert.deepEqual(requests.map(request => request.resourceType), ["document"],
      "standalone release loads through the HTML document without asset requests");
    assert.deepEqual(pageErrors, [], "standalone release has no uncaught startup or save errors");
    assert.equal(await page.evaluate(() => document.querySelector("#status")?.hidden), true,
      "release status has no startup error after saving");
    assert.equal(await page.evaluate(() => document.querySelector("#restart")?.hidden), true,
      "release did not enter the restart/error state");
    assert.equal(await page.evaluate(() => typeof window.__turboPreview), "undefined",
      "F2 save does not expose release debug probes");
  });
}
