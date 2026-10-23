// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.

// Generic browser session lifecycle for a timui Wasm module: owned start,
// nonblocking frame advancement on animation ticks, bounded input admission,
// queued resize before the first frame, snapshot publication through the
// versioned cell descriptor, and idempotent stop. Applications bind their own
// module loader, export names and open call; this module owns no policy of
// its own beyond the frame-result contract it shares with the C bridge:
//   frame() -> 0 published/ready, 1 retry later, 2 quit, <0 fatal error.

import { readSnapshot } from "./render.js?v=20261023.1";

export function createWebSession({
  app,
  renderer,
  createInput,
  report = () => {},
  onFrame = () => {},
  onClosed = () => {},
  onError = () => {},
  onStop = () => {},
  onResizeAccepted = () => {},
}) {
  if (!app || typeof app.load !== "function" || typeof app.open !== "function") {
    throw new TypeError("app.load and app.open are required");
  }
  if (typeof createInput !== "function") throw new TypeError("createInput is required");
  const exportNames = Object.values(app.exports || {});
  if (!exportNames.length) throw new TypeError("app.exports must name the module exports");
  // The renderer may be supplied directly or through an accessor: pages that
  // rebuild their renderer on pagehide keep this session alive across it.
  const rendererOf = typeof renderer === "function" ? renderer : () => renderer;

  let modulePromise;
  let moduleInstance;
  let input;
  let handle = 0;
  let live = false;
  let stopping = false;
  let animation = 0;
  let queuedResize = null;
  let loadGeneration = 0;
  let snapshotGeneration = null;

  function loadClassicScript(url) {
    return new Promise((resolve, reject) => {
      const existing = document.querySelector(`script[data-preview-module="${url}"]`);
      if (existing?.dataset.loaded === "true") return resolve();
      const script = existing || document.createElement("script");
      if (!existing) {
        script.src = url;
        script.async = true;
        script.dataset.previewModule = url;
        document.head.append(script);
      }
      const loaded = () => { script.dataset.loaded = "true"; cleanup(); resolve(); };
      const failed = () => { cleanup(); script.remove(); reject(new Error(`Could not load ${url}.`)); };
      const cleanup = () => { script.removeEventListener("load", loaded); script.removeEventListener("error", failed); };
      if (existing?.dataset.loaded === "true") return resolve();
      script.addEventListener("load", loaded, { once: true });
      script.addEventListener("error", failed, { once: true });
    });
  }

  async function getModule() {
    if (!modulePromise) {
      modulePromise = (async () => {
        if (typeof WebAssembly !== "object" || typeof WebAssembly.instantiate !== "function" ||
            typeof WebAssembly.Memory !== "function" || typeof WebAssembly.RuntimeError !== "function") {
          throw new Error("This browser does not support WebAssembly.");
        }
        moduleInstance = await app.load({ loadClassicScript });
        for (const name of exportNames) {
          if (typeof moduleInstance[name] !== "function") throw new Error(`The app module is missing ${name}.`);
        }
        return moduleInstance;
      })().catch(error => { modulePromise = null; throw error; });
    }
    return modulePromise;
  }

  function stopSession() {
    live = false;
    stopping = true;
    if (animation) cancelAnimationFrame(animation);
    animation = 0;
    input?.dispose();
    input = null;
    const oldHandle = handle;
    handle = 0;
    if (oldHandle && moduleInstance) moduleInstance[app.exports.stop](oldHandle);
    onStop();
    stopping = false;
  }

  function publish(pointer) {
    if (!pointer) return false;
    const frame = readSnapshot(moduleInstance, pointer, app.bounds);
    snapshotGeneration = frame.generation;
    onFrame(frame);
    return true;
  }

  function sendBytes(bytes) {
    if (!live || !handle || !bytes?.length) return live ? 0 : -1;
    const module = moduleInstance;
    const ptr = module[app.exports.malloc](bytes.length);
    if (!ptr) return -1;
    try {
      // malloc can grow Wasm memory. Acquire the current view only after the call.
      module.HEAPU8.set(bytes, ptr);
      return module[app.exports.input](handle, ptr, bytes.length);
    } finally {
      module[app.exports.free](ptr);
    }
  }

  function applyResize(cols, rows, complete) {
    if (!live || !handle) {
      if (!queuedResize) queuedResize = { cols, rows, completions: [] };
      queuedResize.cols = cols; queuedResize.rows = rows; queuedResize.completions.push(complete);
      return;
    }
    try {
      const result = moduleInstance[app.exports.resize](handle, cols, rows);
      if (result < 0) { complete(false); return; }
      rendererOf().setAcceptedSize(cols, rows);
      onResizeAccepted();
      complete(true);
    } catch (error) {
      report(`Resize failed: ${error.message}`);
      complete(false);
    }
  }

  function tick() {
    animation = 0;
    if (!live || !handle || stopping) return;
    try {
      input?.flush();
      const result = moduleInstance[app.exports.frame](handle);
      if (result === 2) {
        stopSession();
        onClosed({ closed: true });
        return;
      }
      if (result < 0) throw new Error(`The app frame failed with code ${result}.`);
      if (result !== 0 && result !== 1) throw new Error(`The app module returned an unknown frame state ${result}.`);
      if (result === 0) publish(moduleInstance[app.exports.snapshot](handle));
      input?.flush();
      animation = requestAnimationFrame(tick);
    } catch (error) {
      stopSession();
      onError(error.message || "The app stopped unexpectedly.");
    }
  }

  async function start() {
    stopSession();
    snapshotGeneration = null;
    const generation = ++loadGeneration;
    try {
      const size = rendererOf().prepareRestart();
      const module = await getModule();
      if (generation !== loadGeneration) return;
      const session = app.open(module, size.cols, size.rows);
      if (!session) throw new Error("The app could not open its initial screen.");
      handle = session;
      live = true;
      // The factory may be async (a literal/dynamic import on first use).
      input = await createInput({ sendBytes, module });
      if (generation !== loadGeneration) {
        input?.dispose();
        input = null;
        return; // superseded by a newer start or a pagehide dispose
      }
      rendererOf().setAcceptedSize(size.cols, size.rows);
      const resize = queuedResize;
      queuedResize = null;
      if (resize) {
        const complete = (ok) => { for (const done of resize.completions) done(ok); };
        if (resize.cols === size.cols && resize.rows === size.rows) complete(true);
        else applyResize(resize.cols, resize.rows, complete);
      }
      animation = requestAnimationFrame(tick);
    } catch (error) {
      stopSession();
      if (generation === loadGeneration) onError(error.message || String(error));
    }
  }

  function dispose() {
    loadGeneration++;
    stopSession();
    queuedResize = null;
    snapshotGeneration = null;
  }

  return {
    start,
    stop: stopSession,
    dispose,
    applyResize,
    sendBytes,
    retry: start,
    get handle() { return handle; },
    get ready() { return Boolean(live && handle && rendererOf()?.mappingReady); },
    get running() { return Boolean(live && handle); },
    get pendingBytes() { return input?.pendingBytes ?? 0; },
    get snapshotGeneration() { return snapshotGeneration; },
    get module() { return moduleInstance; },
  };
}
