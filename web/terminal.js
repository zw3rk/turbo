// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.

import { createTerminalRenderer, readSnapshot } from "./render.js?v=20261020.10";
import { openWorkspaceStorage } from "./storage.js?v=20261020.10";
import { createTerminalLinks } from "./links.js?v=20261020.10";
import { openSettingsStorage, ED_CONFIG_PATH } from "./settings.js?v=20261020.10";

const screen = document.querySelector("#screen");
const canvas = document.querySelector("#terminal");
const textarea = document.querySelector("#editor-input");
const status = document.querySelector("#status");
const restart = document.querySelector("#restart");
const expandButton = document.querySelector("#fullscreen");
const windowElement = document.querySelector(".window");
const sessionNote = document.querySelector("#session-note");
const assetRevision = "20261020.10";

let modulePromise;
let moduleInstance;
let inputFactoryPromise;
let renderer;
let links;
let handle = 0;
let input;
let animation = 0;
let live = false;
let stopping = false;
let queuedResize = null;
let loadGeneration = 0;
let noticeTimer = 0;
let snapshotGeneration = null;
let testFrame = null;
let composingInput = false;
let workspaceStorage;
let workspacePromise;
let workspaceEpoch = 0;
let settingsStorage;
let workspaceStatus;
let settingsStatus;
let pageHidden = false;
const testMode = new URLSearchParams(location.search).get("test") === "1";

function assetURL(file) {
  const url = new URL(file, import.meta.url);
  url.searchParams.set("v", assetRevision);
  return url.href;
}

function showStorageStatus({ kind, message }) {
  workspaceStatus = { kind, message };
  showPersistenceStatus();
}

function showSettingsStatus(state) {
  settingsStatus = state;
  showPersistenceStatus();
}

function showPersistenceStatus() {
  if (!workspaceStatus) return;
  const { kind, message } = workspaceStatus;
  const settingsWarning = settingsStatus && settingsStatus.kind !== "persistent" && settingsStatus.warning !== false;
  sessionNote.dataset.storageKind = kind;
  sessionNote.classList.toggle("is-warning", kind !== "persistent" || Boolean(settingsWarning));
  const workspaceMessage = kind === "persistent"
    ? "F2/Save keeps /workspace files in this browser at this address. Other paths are session-only."
    : `${message} Copy out edits before closing or reloading.`;
  sessionNote.textContent = `${workspaceMessage} ${settingsWarning
    ? settingsStatus.message
    : settingsStatus ? settingsStatus.kind === "persistent"
      ? "Ed preferences are saved in this browser; API keys stay in this session."
      : `${settingsStatus.message} API keys stay in this session.`
      : "Opening Ed preferences…"}`;
}

async function ensureWorkspace(module) {
  const currentEpoch = workspaceEpoch;
  if (!workspacePromise) {
    const epoch = workspaceEpoch;
    workspacePromise = openWorkspaceStorage({
      FS: module.FS, onStatus: showStorageStatus,
      isManagedPath: path => path === ED_CONFIG_PATH,
    }).then(controller => {
      if (epoch !== workspaceEpoch) {
        controller.dispose();
        throw new Error("Workspace startup was canceled.");
      }
      workspaceStorage = controller;
      if (pageHidden) controller.suspend();
      return controller;
    }).catch(error => { if (epoch === workspaceEpoch) workspacePromise = null; throw error; });
  }
  const controller = await workspacePromise;
  if (currentEpoch !== workspaceEpoch) return;
  if (!pageHidden) await controller.resume();
  if (currentEpoch !== workspaceEpoch) return;
  settingsStorage ||= openSettingsStorage({ FS: module.FS, onStatus: showSettingsStatus });
  if (pageHidden) settingsStorage.suspend();
  else settingsStorage.resume();
}

function show(message, detail = "", { canRestart = false, closed = false } = {}) {
  clearTimeout(noticeTimer); noticeTimer = 0;
  status.classList.remove("notice");
  status.replaceChildren();
  const title = document.createElement("strong");
  title.textContent = message;
  status.append(title);
  if (detail) {
    const explanation = document.createElement("span");
    explanation.textContent = detail;
    status.append(explanation);
  }
  status.hidden = false;
  screen.classList.remove("is-running");
  restart.hidden = !canRestart;
  restart.textContent = closed ? "Restart preview" : "Try again";
}

function report(message) {
  clearTimeout(noticeTimer);
  status.textContent = message;
  status.hidden = false;
  status.classList.add("notice");
  noticeTimer = window.setTimeout(() => {
    noticeTimer = 0;
    if (status.textContent === message && live) { status.hidden = true; status.classList.remove("notice"); }
  }, 3500);
}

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
    const failed = () => { cleanup(); script.remove(); reject(new Error(`Could not load ${url}. Build the local Turbo C preview first.`)); };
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
      const embedded = document.querySelector("#turbo-embedded-wasm");
      let wasmBinary;
      if (embedded) {
        const data = atob(embedded.textContent.trim());
        wasmBinary = Uint8Array.from(data, value => value.charCodeAt(0));
      } else await loadClassicScript(assetURL("./turbo_c.js"));
      if (typeof globalThis.TurboC !== "function") throw new Error("The Wasm loader did not provide the TurboC factory.");
      moduleInstance = await globalThis.TurboC(wasmBinary
        ? { wasmBinary }
        : { locateFile: file => assetURL(file) });
      for (const name of ["_turbo_c_start", "_turbo_c_frame", "_turbo_c_input", "_turbo_c_resize", "_turbo_c_snapshot", "_turbo_c_stop", "_malloc", "_free"]) {
        if (typeof moduleInstance[name] !== "function") throw new Error(`The preview module is missing ${name}.`);
      }
      if (!moduleInstance.FS) throw new Error("The preview module is missing local file support. Rebuild the preview and reload.");
      return moduleInstance;
    })().catch(error => { modulePromise = null; throw error; });
  }
  return modulePromise;
}

async function getInputFactory() {
  if (!inputFactoryPromise) {
    // A literal import lets the standalone bundle inline this module while
    // preserving the modular page's useful missing-input startup failure.
    inputFactoryPromise = import("./input.js?v=20261020.10").then(mod => {
      if (typeof mod.createTerminalInput !== "function") throw new Error("The keyboard input module is incomplete.");
      return mod.createTerminalInput;
    }).catch(error => { inputFactoryPromise = null; throw error; });
  }
  return inputFactoryPromise;
}

function stopSession() {
  live = false;
  composingInput = false;
  stopping = true;
  if (animation) cancelAnimationFrame(animation);
  animation = 0;
  input?.dispose();
  input = null;
  links?.clear();
  testFrame = null;
  const oldHandle = handle;
  handle = 0;
  if (oldHandle && moduleInstance) moduleInstance._turbo_c_stop(oldHandle);
  settingsStorage?.flush();
  workspaceStorage?.flush();
  stopping = false;
}

function publish(pointer) {
  if (!pointer) return false;
  const frame = readSnapshot(moduleInstance, pointer);
  snapshotGeneration = frame.generation;
  if (testMode) testFrame = frame;
  renderer.accept(frame);
  links?.accept(frame);
  screen.classList.add("is-running");
  restart.hidden = true;
  if (!status.classList.contains("notice")) status.hidden = true;
  return true;
}

function sendBytes(bytes) {
  if (!live || !handle || !bytes?.length) return live ? 0 : -1;
  const ptr = moduleInstance._malloc(bytes.length);
  if (!ptr) return -1;
  try {
    // malloc can grow Wasm memory. Acquire the current view only after the call.
    moduleInstance.HEAPU8.set(bytes, ptr);
    return moduleInstance._turbo_c_input(handle, ptr, bytes.length);
  } finally {
    moduleInstance._free(ptr);
  }
}

function applyResize(cols, rows, complete) {
  if (!live || !handle) {
    if (!queuedResize) queuedResize = { cols, rows, completions: [] };
    queuedResize.cols = cols; queuedResize.rows = rows; queuedResize.completions.push(complete);
    return;
  }
  try {
    const result = moduleInstance._turbo_c_resize(handle, cols, rows);
    if (result < 0) { complete(false); return; }
    links?.clear();
    renderer.setAcceptedSize(cols, rows);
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
    const result = moduleInstance._turbo_c_frame(handle);
    if (result === 2) {
      stopSession();
      show("Preview closed", "The Turbo C session ended.", { canRestart: true, closed: true });
      return;
    }
    if (result < 0) throw new Error(`Turbo C frame failed with code ${result}.`);
    if (result !== 0 && result !== 1) throw new Error(`Turbo C returned an unknown frame state ${result}.`);
    if (result === 0) publish(moduleInstance._turbo_c_snapshot(handle));
    input?.flush();
    animation = requestAnimationFrame(tick);
  } catch (error) {
    stopSession();
    show("Preview unavailable", error.message || "The preview stopped unexpectedly.", { canRestart: true });
  }
}

async function start() {
  stopSession();
  snapshotGeneration = null;
  const generation = ++loadGeneration;
  show("Loading preview…", "Starting the local Turbo C session.");
  try {
    renderer ||= createTerminalRenderer({ canvas, screen, textarea, report, onResize: (cols, rows, done) => applyResize(cols, rows, done) });
    links ||= createTerminalLinks({ screen, canvas, renderer });
    const size = renderer.prepareRestart();
    const [mod, createTerminalInput] = await Promise.all([getModule(), getInputFactory()]);
    if (generation !== loadGeneration) return;
    await ensureWorkspace(mod);
    if (generation !== loadGeneration || pageHidden) return;
    const session = mod._turbo_c_start(size.cols, size.rows);
    if (!session) throw new Error("Turbo C could not open its initial screen.");
    handle = session;
    live = true;
    input = createTerminalInput({
      canvas, textarea, sendBytes, report,
      hitTest: (...args) => renderer.hitTest(...args),
      isReady: () => live && renderer.mappingReady,
    });
    renderer.setAcceptedSize(size.cols, size.rows);
    if (testMode) exposeTestProbe();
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
    if (generation === loadGeneration) show("Preview unavailable", error.message || String(error), { canRestart: true });
  }
}

function exposeTestProbe() {
  if (!testMode || window.__turboPreview) return;
  const access = {};
  Object.defineProperties(access, {
    ready: { enumerable: true, get: () => Boolean(live && handle && renderer.mappingReady) },
    running: { enumerable: true, get: () => Boolean(live && handle) },
    pendingBytes: { enumerable: true, get: () => input?.pendingBytes ?? 0 },
    geometry: { enumerable: true, get: () => renderer?.acceptedSize ?? null },
    snapshotGeneration: { enumerable: true, get: () => snapshotGeneration },
    cursor: { enumerable: true, get: () => {
      if (!testFrame || !live || !renderer.mappingReady) return null;
      const { x, y, visible } = testFrame.cursor;
      // Fresh values from the published C frame; cell uses screen-content CSS coordinates.
      return { x, y, visible, generation: testFrame.generation, cell: renderer.cellRect(x, y) };
    } },
    screen: { enumerable: true, get: () => {
      if (!testFrame || !live || !renderer.mappingReady) return null;
      return Array.from({ length: testFrame.rows }, (_, row) =>
        testFrame.cells.slice(row * testFrame.cols, (row + 1) * testFrame.cols)
          .map(cell => cell.continuation ? " " : cell.text).join(""));
    } },
    probe: { enumerable: true, value: () => {
      if (!live || !handle || typeof moduleInstance._turbo_c_probe !== "function") throw new Error("The debug preview probe is unavailable.");
      const pointer = moduleInstance._turbo_c_probe(handle);
      if (!pointer) throw new Error("Turbo C could not create a debug probe snapshot.");
      const heap = moduleInstance.HEAPU8;
      if (pointer < 0 || pointer >= heap.byteLength) throw new Error("The debug probe pointer is outside WebAssembly memory.");
      let end = pointer;
      while (end < heap.byteLength && heap[end] !== 0) end++;
      if (end === heap.byteLength) throw new Error("The debug probe is not NUL-terminated.");
      const bytes = heap.slice(pointer, end);
      return JSON.parse(new TextDecoder("utf-8", { fatal: true }).decode(bytes));
    } }
  });
  Object.defineProperty(window, "__turboPreview", { value: Object.freeze(access), enumerable: false, configurable: false, writable: false });
}

function syncWindowState() {
  const active = windowElement.classList.contains("is-maximized");
  expandButton.setAttribute("aria-pressed", String(active));
  expandButton.setAttribute("aria-label", active ? "Restore editor" : "Expand editor");
  if (active) expandButton.setAttribute("aria-keyshortcuts", "Escape");
  else expandButton.removeAttribute("aria-keyshortcuts");
  expandButton.title = active ? "Restore editor (Escape)" : "Expand editor";
  windowElement.setAttribute("aria-label", active ? "Turbo C editor expanded in browser" : "Turbo C web preview");
  renderer?.remeasure();
}

function setWindowExpanded(expanded) {
  if (windowElement.classList.contains("is-maximized") === expanded) return false;
  windowElement.classList.remove("titlebar-at-edge");
  windowElement.classList.toggle("is-maximized", expanded);
  syncWindowState();
  return true;
}

function restoreWindow() {
  return setWindowExpanded(false);
}

expandButton.addEventListener("click", () => {
  if (setWindowExpanded(!windowElement.classList.contains("is-maximized")) && live) textarea.focus();
});
textarea.addEventListener("compositionstart", () => { composingInput = true; });
textarea.addEventListener("compositionend", () => { composingInput = false; });
window.addEventListener("keydown", event => {
  if (!windowElement.classList.contains("is-maximized") || event.key !== "Escape" ||
      event.shiftKey || event.ctrlKey || event.metaKey || event.altKey ||
      event.isComposing || event.keyCode === 229 || composingInput) return;
  event.preventDefault();
  event.stopPropagation();
  restoreWindow();
  if (live) textarea.focus();
}, true);
windowElement.addEventListener("pointermove", event => {
  if (!windowElement.classList.contains("is-maximized")) return;
  const revealed = windowElement.classList.contains("titlebar-at-edge");
  // Reveal only at the screen edge; once exposed, keep the controls visible
  // across their full height so the pointer can reach them comfortably.
  windowElement.classList.toggle("titlebar-at-edge", event.clientY <= 2 || (revealed && event.clientY <= 28));
});
windowElement.addEventListener("pointerleave", () => windowElement.classList.remove("titlebar-at-edge"));
syncWindowState();
restart.addEventListener("click", () => { void start(); });
canvas.addEventListener("pointerdown", () => { if (live) input?.focus(); });
window.addEventListener("pagehide", event => {
  pageHidden = true;
  loadGeneration++;
  stopSession();
  links?.dispose();
  links = null;
  renderer?.dispose();
  renderer = null;
  queuedResize = null;
  snapshotGeneration = null;
  clearTimeout(noticeTimer);
  if (event.persisted) {
    settingsStorage?.suspend();
    workspaceStorage?.suspend();
  }
  else {
    workspaceEpoch++;
    settingsStorage?.dispose();
    settingsStorage = null;
    workspaceStorage?.dispose();
    workspaceStorage = null;
    workspacePromise = null;
  }
});
window.addEventListener("pageshow", event => { pageHidden = false; if (event.persisted) void start(); });
window.addEventListener("resize", () => renderer?.remeasure());

void start();
