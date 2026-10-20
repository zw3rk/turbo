// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.

import assert from "node:assert/strict";

const timeoutMs = 20_000;
const settingsKey = "timui.turbo-c.settings.v1";
const workspaceKey = "timui.turbo-c.workspace.v1";
const defaultKeyEnv = "OPENCODE_API_KEY";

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
  await bounded(() => context.close(), "Turbo settings context cleanup");
}

async function readFrame(page, label) {
  return bounded(() => page.evaluate(() => ({
    state: window.__turboPreview.probe(),
    screen: window.__turboPreview.screen,
    geometry: window.__turboPreview.geometry
  })), label);
}

async function waitIdle(page, expectedDocument, generation, label) {
  await bounded(() => page.waitForFunction(({ expected, previous }) => {
    const preview = window.__turboPreview;
    const state = preview?.probe();
    return preview?.ready && preview.snapshotGeneration > previous && preview.pendingBytes === 0 &&
      state?.document === expected && state.input?.debt === false &&
      Object.values(state.jobs || {}).every(value => value === "idle");
  }, { expected: expectedDocument, previous: generation },
  { timeout: timeoutMs, polling: "raf" }), `${label} C input and jobs idle`);
}

async function press(page, key, expectedDocument, label) {
  const generation = await bounded(() => page.evaluate(() => window.__turboPreview.snapshotGeneration),
    `${label} pre-key generation`);
  await bounded(() => page.locator("#editor-input").focus(), `${label} textarea focus`);
  await bounded(() => page.keyboard.press(key), `${label} ${key} key`);
  await waitIdle(page, expectedDocument, generation, label);
}

async function clickCell(page, col, row, label) {
  const point = await bounded(() => page.evaluate(({ col, row }) => {
    const canvas = document.querySelector("#terminal");
    const geometry = window.__turboPreview.geometry;
    const rect = canvas.getBoundingClientRect();
    return {
      x: rect.left + (col + 0.5) * rect.width / geometry.cols,
      y: rect.top + (row + 0.5) * rect.height / geometry.rows
    };
  }, { col, row }), `${label} cell point`);
  await bounded(() => page.mouse.click(point.x, point.y), label);
}

function findCell(screen, text) {
  for (let row = 0; row < screen.length; row++) {
    const col = screen[row].indexOf(text);
    if (col >= 0) return { col, row };
  }
  return null;
}

async function openConfigureEd(page, source, label) {
  const initial = await readFrame(page, `${label} menu initial frame`);
  const systemCol = initial.screen[0].indexOf("≡") >= 0
    ? initial.screen[0].indexOf("≡")
    : initial.screen[0].indexOf("=");
  assert.ok(systemCol >= 0, `${label}: real system menu trigger is visible in the C menu row`);
  await clickCell(page, systemCol, 0, `${label} open real system menu`);
  await bounded(() => page.waitForFunction(() =>
    window.__turboPreview?.screen?.some(row => row.includes("Configure Ed")),
  null, { timeout: timeoutMs, polling: "raf" }), `${label} Configure Ed menu item appears`);
  const menu = await readFrame(page, `${label} system menu frame`);
  const command = findCell(menu.screen, "Configure Ed");
  assert.ok(command, `${label}: actual menu descriptor renders Configure Ed`);
  await clickCell(page, command.col + 6, command.row, `${label} activate Configure Ed menu item`);
  await bounded(() => page.waitForFunction(() => {
    const preview = window.__turboPreview;
    return preview?.ready && preview.probe().windows.some(window => window.scope === 2) &&
      preview.screen.some(row => row.includes("Endpoint:")) &&
      preview.screen.some(row => row.includes("API Key")) &&
      preview.screen.some(row => row.includes("Model ID:"));
  }, null, { timeout: timeoutMs, polling: "raf" }), `${label} real Configure Ed card opens`);
  const dialog = await readFrame(page, `${label} Configure Ed frame`);
  assert.equal(dialog.state.document, source, `${label}: opening Configure Ed leaves source unchanged`);
  const window = dialog.state.windows.find(item => item.scope === 2);
  assert.ok(window, `${label}: Configure Ed is the active C modal`);
  return { dialog, window };
}

function fieldContents(screen, modal, label) {
  const point = findCell(screen, label);
  if (!point) throw new Error(`Configure Ed field ${label} is missing from the C frame`);
  const valueStart = modal.x + 14;
  const width = Math.max(0, modal.w - 17);
    return screen[point.row].slice(valueStart, valueStart + width).replace(/[│|]$/, "").trimEnd();
}

async function appendToField(page, modal, fieldIndex, suffix, label) {
  const row = modal.y + 2 + fieldIndex * 2;
  await clickCell(page, modal.x + 16, row, `${label} select C field ${fieldIndex}`);
  await bounded(() => page.locator("#editor-input").focus(), `${label} field proxy focus`);
  await bounded(() => page.keyboard.press("End"), `${label} move C field cursor to end`);
  await bounded(() => page.keyboard.insertText(suffix), `${label} append C field text`);
  await bounded(() => page.waitForFunction(({ expected, field }) => {
    const screen = window.__turboPreview?.screen;
    const labels = ["Endpoint:", "API Key", "Model ID:"];
    const rowText = screen?.find(row => row.includes(labels[field]));
    return rowText?.includes(expected);
  }, { expected: suffix, field: fieldIndex }, { timeout: timeoutMs, polling: "raf" }),
  `${label} C-rendered field update`);
}

async function activateSave(page, source, label) {
  const before = await readFrame(page, `${label} pre-save frame`);
  await press(page, "Enter", source, `${label} submit Configure Ed`);
  await bounded(() => page.waitForFunction(() => {
    const state = window.__turboPreview?.probe();
    return state?.windows?.every(window => window.scope !== 2) && state?.status === "Ed configured";
  }, null, { timeout: timeoutMs, polling: "raf" }), `${label} configuration saved and modal closed`);
  const after = await readFrame(page, `${label} post-save frame`);
  assert.equal(after.state.document, source, `${label}: saving Ed settings leaves source unchanged`);
  assert.ok(before.state.windows.some(window => window.scope === 2), `${label}: save began in Configure Ed modal`);
}

export async function checkTurboSettings(browser, base) {
  const context = await bounded(() => browser.newContext({ viewport: { width: 1200, height: 820 } }),
    "Turbo settings context creation");
  let failure = null;
  try {
    const page = await bounded(() => context.newPage(), "Turbo settings page creation");
    const response = await bounded(() => page.goto(`${base}/turbo/?test=1`, {
      waitUntil: "domcontentloaded", timeout: timeoutMs
    }), "Turbo settings real Wasm page load");
    assert.equal(response?.status(), 200, "Turbo settings page loads the real preview");
    await bounded(() => page.waitForFunction(() => window.__turboPreview?.ready === true, null,
      { timeout: timeoutMs, polling: "raf" }), "Turbo settings live C preview");
    const initial = await readFrame(page, "Turbo settings initial frame");
    const source = initial.state.document;
    assert.match(source, /#include|main\s*\(/, "Configure Ed starts from the real seeded C document");
    const nonce = Date.now().toString(36);
    const endpointSuffix = `/native-settings-${nonce}`;
    const modelSuffix = `-native-${nonce}`;
    const secretSentinel = `SENTINEL_fake_api_key_${nonce}`;

    let opened = await openConfigureEd(page, source, "save settings");
    await appendToField(page, opened.window, 0, endpointSuffix, "save settings endpoint");
    await appendToField(page, opened.window, 1, `_${secretSentinel}`, "save settings API key");
    await appendToField(page, opened.window, 2, modelSuffix, "save settings model");
    await activateSave(page, source, "save settings");
    await bounded(() => page.waitForFunction(({ key, endpoint, model }) => {
      try {
        const stored = JSON.parse(localStorage.getItem(key) || "null");
        return stored?.version === 1 && stored.settings?.endpoint?.endsWith(endpoint) &&
          stored.settings?.model?.endsWith(model);
      } catch { return false; }
    }, { key: settingsKey, endpoint: endpointSuffix, model: modelSuffix },
    { timeout: timeoutMs, polling: "raf" }), "allowlisted settings write completes");

    const savedSettingsRaw = await bounded(() => page.evaluate(key => localStorage.getItem(key), settingsKey),
      "read persisted allowlisted settings");
    assert.ok(savedSettingsRaw, "Configure Ed save writes the versioned browser settings record");
    const savedSettings = JSON.parse(savedSettingsRaw);
    assert.equal(savedSettings.version, 1, "settings record has the current schema version");
    assert.equal(typeof savedSettings.settings?.provider, "string", "settings persist provider selection");
    assert.equal(typeof savedSettings.settings?.endpoint, "string", "settings persist an endpoint string");
    assert.equal(typeof savedSettings.settings?.model, "string", "settings persist a model string");
    assert.ok(savedSettings.settings?.endpoint.endsWith(endpointSuffix),
      "settings persist the changed endpoint suffix");
    assert.ok(savedSettings.settings?.model.endsWith(modelSuffix),
      "settings persist the changed model suffix");
    assert.equal(typeof savedSettings.settings?.borders, "boolean", "settings persist the border preference");
    assert.deepEqual(Object.keys(savedSettings.settings).sort(), ["borders", "endpoint", "model", "provider"],
      "settings persist only the allowlisted nonsecret fields");
    assert.ok(!savedSettingsRaw.includes(secretSentinel), "API-key sentinel is absent from the settings record");
    const storedWorkspace = await bounded(() => page.evaluate(key => localStorage.getItem(key), workspaceKey),
      "read workspace record after settings save");
    assert.ok(!String(storedWorkspace).includes(secretSentinel), "API-key sentinel is absent from workspace localStorage");
    const allStoredValues = await bounded(() => page.evaluate(() =>
      Array.from({ length: localStorage.length }, (_, index) => {
        const key = localStorage.key(index);
        return `${key}=${localStorage.getItem(key)}`;
      }).join("\n")), "scan browser localStorage for secret sentinel");
    assert.ok(!allStoredValues.includes(secretSentinel), "API-key sentinel is absent from all browser localStorage values");
    assert.equal((await readFrame(page, "source after settings save")).state.document, source,
      "settings save does not modify the source file");

    await bounded(() => page.reload({ waitUntil: "domcontentloaded", timeout: timeoutMs }),
      "reload settings page");
    await bounded(() => page.waitForFunction(() => window.__turboPreview?.ready === true, null,
      { timeout: timeoutMs, polling: "raf" }), "reloaded settings preview");
    assert.equal((await readFrame(page, "settings after reload")).state.document, source,
      "settings reload leaves saved source unchanged");
    assert.equal(await bounded(() => page.evaluate(key => localStorage.getItem(key), settingsKey),
      "settings record after reload"), savedSettingsRaw, "allowlisted settings survive reload exactly");

    opened = await openConfigureEd(page, source, "verify reload and cancel");
    const restoredEndpoint = fieldContents(opened.dialog.screen, opened.window, "Endpoint:");
    const restoredKeyEnv = fieldContents(opened.dialog.screen, opened.window, "API Key");
    const restoredModel = fieldContents(opened.dialog.screen, opened.window, "Model ID:");
    assert.ok(restoredEndpoint.endsWith(endpointSuffix),
      "reopened C dialog restores the persisted endpoint suffix");
    assert.ok(restoredModel.endsWith(modelSuffix),
      "reopened C dialog restores the persisted model suffix");
    assert.equal(restoredKeyEnv, defaultKeyEnv,
      "secret API-key field resets to the startup environment-variable default after reload");
    assert.ok(!restoredKeyEnv.includes(secretSentinel), "reopened C dialog does not restore the API-key sentinel");

    await appendToField(page, opened.window, 0, "-cancelled", "cancel settings endpoint");
    const cancelGeneration = await bounded(() => page.evaluate(() => window.__turboPreview.snapshotGeneration),
      "cancel preimage generation");
    await bounded(() => page.keyboard.press("Escape"), "cancel Configure Ed with Escape");
    await bounded(() => page.waitForFunction(() =>
      window.__turboPreview?.probe().windows.every(window => window.scope !== 2),
    null, { timeout: timeoutMs, polling: "raf" }), "Configure Ed cancel closes modal");
    await waitIdle(page, source, cancelGeneration, "Configure Ed Cancel input settlement");
    assert.equal(await bounded(() => page.evaluate(key => localStorage.getItem(key), settingsKey),
      "settings record after cancel"), savedSettingsRaw, "Cancel does not alter persisted preferences");
    assert.equal((await readFrame(page, "source after cancel")).state.document, source,
      "Cancel leaves the C source file unchanged");
  } catch (error) {
    failure = error;
    throw error;
  } finally {
    try {
      await closeContext(context);
    } catch (cleanupError) {
      if (failure) throw new AggregateError([failure, cleanupError],
        "Turbo settings assertions and context cleanup both failed");
      throw cleanupError;
    }
  }
}
