// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.

import assert from "node:assert/strict";

const timeoutMs = 20_000;
const sampleIntervalMs = 50;
const pagehideSnapshotKey = "__turboLifecyclePagehideSnapshot";

async function bounded(operation, label) {
  let timer;
  try {
    return await Promise.race([
      operation,
      new Promise((_, reject) => {
        timer = setTimeout(() => reject(new Error(`${label} exceeded ${timeoutMs} ms`)), timeoutMs);
      }),
    ]);
  } finally {
    clearTimeout(timer);
  }
}

async function boundedClose(context) {
  await bounded(context.close(), "Turbo lifecycle browser context cleanup");
}

function pause(ms) {
  return new Promise(resolve => setTimeout(resolve, ms));
}

function sorted(values) {
  return [...values].sort((left, right) => left.localeCompare(right));
}

function listenerTopology(snapshot) {
  return snapshot.listeners.map(({ target, type, capture, count }) => ({ target, type, capture, count }));
}

function listenerIdentities(snapshot) {
  return snapshot.listeners.map(({ target, type, capture, listenerIds }) => ({
    target, type, capture, listenerIds,
  }));
}

function listenerCount(snapshot, target, type, capture = false) {
  return snapshot.listeners.find(item => item.target === target && item.type === type && item.capture === capture)?.count ?? 0;
}

async function instrument(page) {
  await page.addInitScript((storageKey) => {
    const nativeAdd = EventTarget.prototype.addEventListener;
    const nativeRemove = EventTarget.prototype.removeEventListener;
    const nativeRequest = window.requestAnimationFrame;
    const nativeCancel = window.cancelAnimationFrame;
    const targetIds = new WeakMap();
    const listenerIds = new WeakMap();
    const targetListeners = new WeakMap();
    const activeGroups = new Map();
    const oneShotOrSignalRegistrations = [];
    const activeFrames = new Map();
    const nativeFrameOpportunity = () => new Promise(resolve => nativeRequest.call(window, resolve));
    let nextTargetId = 1;
    let nextListenerId = 1;
    let frameRequests = 0;
    let frameCallbacks = 0;
    let frameCancellations = 0;

    function targetLabel(target) {
      if (target === window) return "window";
      if (target === document) return "document";
      if (target === document.fonts) return "document.fonts";
      if (target?.nodeType === 1) {
        if (target.id) return `#${target.id}`;
        if (target.classList?.contains("window")) return ".window";
      }
      if (target?.constructor?.name === "MediaQueryList") return "MediaQueryList";
      return null;
    }

    function targetId(target) {
      let id = targetIds.get(target);
      if (id === undefined) {
        id = nextTargetId++;
        targetIds.set(target, id);
      }
      return id;
    }

    function listenerId(listener) {
      let id = listenerIds.get(listener);
      if (id === undefined) {
        id = nextListenerId++;
        listenerIds.set(listener, id);
      }
      return id;
    }

    function captureOf(options) {
      return typeof options === "boolean" ? options : Boolean(options?.capture);
    }

    function optionsHaveSignal(options) {
      return typeof options === "object" && options !== null && options.signal != null;
    }

    function targetMap(target, create) {
      let byType = targetListeners.get(target);
      if (!byType && create) {
        byType = new Map();
        targetListeners.set(target, byType);
      }
      return byType;
    }

    function listenerSet(target, type, capture, create) {
      const byType = targetMap(target, create);
      if (!byType) return null;
      let byListener = byType.get(type);
      if (!byListener && create) {
        byListener = new Map();
        byType.set(type, byListener);
      }
      if (!byListener) return null;
      let captures = byListener.get(capture);
      if (!captures && create) {
        captures = new Set();
        byListener.set(capture, captures);
      }
      return captures || null;
    }

    function groupKey(target, label, type, capture) {
      return JSON.stringify([targetId(target), label, type, capture]);
    }

    function updateGroup(target, label, type, capture, callback, add) {
      const key = groupKey(target, label, type, capture);
      let group = activeGroups.get(key);
      if (!group && add) {
        group = { target: label, type, capture, listenerIds: new Set() };
        activeGroups.set(key, group);
      }
      if (!group) return;
      const id = listenerId(callback);
      if (add) group.listenerIds.add(id);
      else group.listenerIds.delete(id);
      if (group.listenerIds.size === 0) activeGroups.delete(key);
    }

    EventTarget.prototype.addEventListener = function (type, callback, options) {
      const result = nativeAdd.call(this, type, callback, options);
      const label = targetLabel(this);
      if (!label || callback == null) return result;
      const capture = captureOf(options);
      const eventType = String(type);
      if (optionsHaveSignal(options)) {
        /* AbortSignal removal is owned by the platform, so keep it outside
         * the persistent listener oracle and report the exclusion. */
        oneShotOrSignalRegistrations.push({ target: label, type: eventType, capture, reason: "signal" });
        return result;
      }
      /* `once` listeners remain in the identity set until explicit removal.
       * The only app once-listener here watches DPR changes, which this test
       * does not trigger. */
      if (typeof options === "object" && options !== null && options.once) {
        oneShotOrSignalRegistrations.push({ target: label, type: eventType, capture, reason: "once" });
      }
      const captures = listenerSet(this, eventType, capture, true);
      if (!captures.has(callback)) {
        captures.add(callback);
        updateGroup(this, label, eventType, capture, callback, true);
      }
      return result;
    };

    EventTarget.prototype.removeEventListener = function (type, callback, options) {
      const result = nativeRemove.call(this, type, callback, options);
      const label = targetLabel(this);
      if (!label || callback == null) return result;
      const captures = listenerSet(this, String(type), captureOf(options), false);
      if (captures?.delete(callback)) updateGroup(this, label, String(type), captureOf(options), callback, false);
      return result;
    };

    Object.defineProperty(window, "requestAnimationFrame", {
      configurable: true,
      writable: true,
      value: function (callback) {
        if (typeof callback !== "function") return nativeRequest.call(this, callback);
        let id;
        const wrapped = function (timestamp) {
          activeFrames.delete(id);
          frameCallbacks++;
          return callback.call(this, timestamp);
        };
        id = nativeRequest.call(this, wrapped);
        activeFrames.set(id, true);
        frameRequests++;
        return id;
      },
    });
    Object.defineProperty(window, "cancelAnimationFrame", {
      configurable: true,
      writable: true,
      value: function (id) {
        const result = nativeCancel.call(this, id);
        if (activeFrames.delete(id)) frameCancellations++;
        return result;
      },
    });

    function snapshot() {
      const listeners = [...activeGroups.values()].map(group => ({
        target: group.target,
        type: group.type,
        capture: group.capture,
        count: group.listenerIds.size,
        listenerIds: [...group.listenerIds].sort((a, b) => a - b),
      })).sort((a, b) => JSON.stringify(a).localeCompare(JSON.stringify(b)));
      return {
        activeAnimationFrames: activeFrames.size,
        frameRequests,
        frameCallbacks,
        frameCancellations,
        listeners,
        oneShotOrSignalRegistrations: oneShotOrSignalRegistrations.slice(),
      };
    }

    Object.defineProperty(window, "__turboLifecycle", {
      configurable: false,
      enumerable: false,
      value: Object.freeze({
        snapshot,
        async observeFrameOpportunities(count) {
          for (let index = 0; index < count; index++) await nativeFrameOpportunity();
        },
        captureAfterAppPagehide() {
          /* Use the captured native method and register after terminal.js has
           * installed its pagehide handler; this observer is outside the
           * listener ownership counts and stores a sync same-origin receipt. */
          nativeAdd.call(window, "pagehide", event => {
            try { sessionStorage.setItem(storageKey, JSON.stringify({ ...snapshot(), pagehide: {
              isTrusted: event.isTrusted, persisted: event.persisted,
            } })); }
            catch (error) { sessionStorage.setItem(storageKey, JSON.stringify({ error: String(error) })); }
          }, { once: true });
        },
      }),
    });
  }, pagehideSnapshotKey);
}

async function readPage(page) {
  return bounded(page.evaluate(() => {
    const preview = window.__turboPreview;
    if (!preview) return null;
    return {
      ready: preview.ready,
      running: preview.running,
      pendingBytes: preview.pendingBytes,
      probe: preview.ready ? preview.probe() : null,
      lifecycle: window.__turboLifecycle.snapshot(),
    };
  }), "Turbo lifecycle state observation");
}

async function waitUntil(page, predicate, label, timeout = timeoutMs) {
  const deadline = Date.now() + timeout;
  while (Date.now() < deadline) {
    const value = await readPage(page);
    if (value && predicate(value)) return value;
    await pause(sampleIntervalMs);
  }
  throw new Error(`${label} did not settle within ${timeout} ms`);
}

async function proveFrameLoop(page, label) {
  const before = (await readPage(page)).lifecycle;
  await bounded(page.evaluate(() => window.__turboLifecycle.observeFrameOpportunities(3)), `${label} browser frame opportunities`);
  const after = (await readPage(page)).lifecycle;
  assert.equal(after.activeAnimationFrames, 1, `${label}: exactly one browser animation frame remains queued`);
  assert.ok(after.frameCallbacks > before.frameCallbacks, `${label}: the frame callback keeps running`);
  assert.ok(after.frameCallbacks - before.frameCallbacks >= 3, `${label}: the live frame loop advances across observed browser frames`);
  return after;
}

async function proveStoppedLoop(page, label) {
  const before = (await readPage(page)).lifecycle;
  assert.equal(before.activeAnimationFrames, 0, `${label}: no app animation frame remains pending after stop`);
  await bounded(page.evaluate(() => window.__turboLifecycle.observeFrameOpportunities(3)), `${label} stopped browser frame opportunities`);
  const after = (await readPage(page)).lifecycle;
  assert.equal(after.activeAnimationFrames, 0, `${label}: stopped state still has no pending app frame`);
  assert.equal(after.frameCallbacks, before.frameCallbacks, `${label}: no frame callback runs after stop`);
  assert.equal(after.frameRequests, before.frameRequests, `${label}: no animation loop is rescheduled after stop`);
  return after;
}

async function waitForIdle(page, expectedDocument, label) {
  const state = await waitUntil(page, value => value.ready && value.running &&
    value.probe.document === expectedDocument && value.pendingBytes === 0 &&
    value.probe.input?.debt === false, label);
  assert.equal(state.probe.input.debt, false, `${label}: C input debt is clear`);
  assert.equal(state.pendingBytes, 0, `${label}: browser input queue is empty`);
  for (const [job, status] of Object.entries(state.probe.jobs)) {
    assert.equal(status, "idle", `${label}: ${job} remains idle`);
  }
  assert.equal(Number(state.probe.run_phase), 0, `${label}: foreground run remains inactive`);
  return state;
}

async function insertOnce(page, expectedDocument, marker, label) {
  const editor = page.locator("#editor-input");
  await bounded(editor.focus(), `${label} editor focus`);
  await bounded(page.keyboard.press("Control+End"), `${label} move to document end`);
  await bounded(page.keyboard.insertText(marker), `${label} text input`);
  const state = await waitForIdle(page, expectedDocument, `${label} text delivery`);
  assert.equal(state.probe.document.split(marker).length - 1, 1, `${label}: typed marker reaches the real C document exactly once`);
  return state;
}

async function saveAndQuit(page, expectedDocument, label) {
  await bounded(page.locator("#editor-input").focus(), `${label} editor focus before save`);
  await bounded(page.keyboard.press("F2"), `${label} F2 save`);
  await waitUntil(page, value => value.ready && value.probe?.status === "Saved exact requested snapshot" &&
    value.pendingBytes === 0 && value.probe.input?.debt === false, `${label} exact save receipt`);
  await bounded(page.keyboard.press("Alt+x"), `${label} Quit command`);
  const stopped = await waitUntil(page, value => value.running === false && value.ready === false, `${label} Quit`);
  assert.equal(await bounded(page.locator("#restart").isVisible(), `${label} restart visibility`), true, `${label}: Quit exposes Restart preview`);
  assert.ok(stopped.probe === null, `${label}: stopped state does not read a stale C snapshot`);
  assert.equal(stopped.pendingBytes, 0, `${label}: stop clears pending browser input`);
  const rafState = await proveStoppedLoop(page, label);
  return { stopped, rafState };
}

async function restart(page, expectedDocument, label) {
  await bounded(page.locator("#restart").click(), `${label} Restart preview click`);
  const state = await waitForIdle(page, expectedDocument, `${label} restart`);
  assert.equal(await bounded(page.locator("#restart").isHidden(), `${label} restart hidden state`), true, `${label}: restart hides its button after startup`);
  return state;
}

function assertLiveListenerTopology(snapshot, expected, label) {
  assert.deepEqual(listenerTopology(snapshot), listenerTopology(expected), `${label}: live listener topology and counts do not accumulate`);
}

function assertStoppedListenerIdentities(snapshot, expected, label) {
  assert.deepEqual(listenerIdentities(snapshot), listenerIdentities(expected), `${label}: stopped persistent listener identities return to baseline`);
}

function assertNoSignalListeners(snapshot, label) {
  const signalRegistrations = snapshot.oneShotOrSignalRegistrations.filter(item => item.reason === "signal");
  assert.deepEqual(signalRegistrations, [], `${label}: no signal-owned listeners are omitted from the ownership oracle`);
}

export async function checkTurboLifecycle(browser, base) {
  const context = await bounded(browser.newContext({ viewport: { width: 900, height: 620 } }), "Turbo lifecycle browser context creation");
  let page;
  let failure;
  try {
    page = await bounded(context.newPage(), "Turbo lifecycle page creation");
    page.setDefaultTimeout(timeoutMs);
    const pageErrors = [];
    page.on("pageerror", error => pageErrors.push(error.message));
    await instrument(page);
    const response = await bounded(page.goto(`${base}/turbo/?test=1`, { waitUntil: "domcontentloaded", timeout: timeoutMs }),
      "Turbo lifecycle page navigation");
    assert.equal(response?.status(), 200, "Turbo real-Wasm lifecycle page responds successfully");

    const initial = await waitUntil(page, value => value.ready && value.running && value.probe &&
      value.pendingBytes === 0 && value.probe.input?.debt === false, "initial real session startup");
    const originalDocument = initial.probe.document;
    assert.match(originalDocument, /#include|main\s*\(/, "the session starts with the real hello C source");
    let liveBaseline = initial.lifecycle;
    liveBaseline = await proveFrameLoop(page, "initial live session");
    assertNoSignalListeners(liveBaseline, "initial live session");

    let stoppedBaseline;
    let expectedDocument = originalDocument;
    for (let cycle = 1; cycle <= 3; cycle++) {
      const marker = `\n/* lifecycle-cycle-${cycle}-${Date.now().toString(36)} */\n`;
      expectedDocument += marker;
      const edited = await insertOnce(page, expectedDocument, marker, `cycle ${cycle}`);
      if (cycle > 1) assertLiveListenerTopology(edited.lifecycle, liveBaseline, `cycle ${cycle} live input`);
      const live = await proveFrameLoop(page, `cycle ${cycle} live session`);
      assertLiveListenerTopology(live, liveBaseline, `cycle ${cycle} live loop`);

      const { stopped, rafState } = await saveAndQuit(page, expectedDocument, `cycle ${cycle}`);
      assert.equal(stopped.pendingBytes, 0);
      assert.equal(rafState.activeAnimationFrames, 0, `cycle ${cycle}: stopped loop is empty`);
      if (stoppedBaseline) assertStoppedListenerIdentities(rafState, stoppedBaseline, `cycle ${cycle}`);
      else stoppedBaseline = rafState;

      const restarted = await restart(page, expectedDocument, `cycle ${cycle}`);
      assertLiveListenerTopology(restarted.lifecycle, liveBaseline, `cycle ${cycle} restart`);
      const restartedLoop = await proveFrameLoop(page, `cycle ${cycle} restart`);
      assertLiveListenerTopology(restartedLoop, liveBaseline, `cycle ${cycle} restarted loop`);
      assertNoSignalListeners(restartedLoop, `cycle ${cycle} restart`);
    }

    /* A real same-origin navigation from a live session exercises terminal.js
     * pagehide stop, renderer/links disposal, and storage disposal. The
     * observer is installed after the app handler and records event semantics. */
    await bounded(page.evaluate(() => window.__turboLifecycle.captureAfterAppPagehide()), "install pagehide receipt observer");
    await bounded(page.goto(`${base}/__hold`, { waitUntil: "domcontentloaded", timeout: timeoutMs }),
      "pagehide teardown navigation");
    const pagehideSnapshot = await bounded(page.evaluate(key => JSON.parse(sessionStorage.getItem(key) || "null"), pagehideSnapshotKey),
      "read pagehide teardown receipt");
    assert.ok(pagehideSnapshot && !pagehideSnapshot.error, "pagehide teardown published its listener and frame receipt");
    assert.equal(pagehideSnapshot.pagehide?.isTrusted, true,
      "same-origin navigation dispatches a trusted pagehide event");
    assert.equal(typeof pagehideSnapshot.pagehide?.persisted, "boolean",
      "pagehide receipt records whether the browser selected BFCache");
    assert.equal(pagehideSnapshot.activeAnimationFrames, 0, "pagehide teardown has no active animation frame");
    assert.equal(listenerCount(pagehideSnapshot, "window", "resize"), 1,
      "pagehide teardown leaves only the app's permanent window resize listener");
    assert.equal(listenerCount(pagehideSnapshot, "window", "storage"),
      pagehideSnapshot.pagehide.persisted ? listenerCount(liveBaseline, "window", "storage") : 0,
      pagehideSnapshot.pagehide.persisted
        ? "BFCache pagehide suspends storage while retaining its listener"
        : "non-BFCache pagehide disposes the workspace storage listener");
    assert.equal(listenerCount(pagehideSnapshot, "document", "visibilitychange"), 0,
      "pagehide teardown removes the renderer visibility listener");
    assert.equal(listenerCount(pagehideSnapshot, "document.fonts", "loadingdone"), 0,
      "pagehide teardown removes the renderer font listener");
    assert.equal(listenerCount(pagehideSnapshot, "#screen", "scroll"), 0,
      "pagehide teardown removes the link overlay scroll listener");
    assert.equal(listenerCount(pagehideSnapshot, "MediaQueryList", "change"), 0,
      "pagehide teardown removes the device-pixel-ratio listener");
    assert.equal(listenerCount(pagehideSnapshot, "#editor-input", "keydown"), 0,
      "pagehide teardown disposes session input listeners");
    assertNoSignalListeners(pagehideSnapshot, "pagehide teardown");
    assert.deepEqual(pageErrors, [], "repeated real session lifecycle and navigation produce no page errors");
    return { originalDocument, finalDocument: expectedDocument, liveBaseline, stoppedBaseline, pagehideSnapshot };
  } catch (error) {
    failure = error;
    throw error;
  } finally {
    try {
      await boundedClose(context);
    } catch (cleanupError) {
      if (failure) {
        throw new AggregateError([failure, cleanupError], "Turbo lifecycle assertion and browser cleanup both failed");
      }
      throw cleanupError;
    }
  }
}
