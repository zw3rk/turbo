import { createTerminalRenderer, readSnapshot } from "./render.js";

const screen = document.querySelector("#screen");
const canvas = document.querySelector("#terminal");
const textarea = document.querySelector("#editor-input");
const status = document.querySelector("#status");
const restart = document.querySelector("#restart");
const fullscreen = document.querySelector("#fullscreen");
const windowElement = document.querySelector(".window");
const MIN_GRID = { cols: 80, rows: 22 };

let modulePromise;
let moduleInstance;
let inputFactoryPromise;
let renderer;
let handle = 0;
let input;
let animation = 0;
let live = false;
let stopping = false;
let queuedResize = null;
let loadGeneration = 0;

function show(message, detail = "", { canRestart = false, closed = false } = {}) {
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
  status.textContent = message;
  status.hidden = false;
  status.classList.add("notice");
  window.setTimeout(() => {
    if (status.textContent === message && live) status.hidden = true;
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
      await loadClassicScript("./turbo_c.js");
      if (typeof globalThis.TurboC !== "function") throw new Error("The Wasm loader did not provide the TurboC factory.");
      moduleInstance = await globalThis.TurboC();
      for (const name of ["_turbo_c_start", "_turbo_c_frame", "_turbo_c_input", "_turbo_c_resize", "_turbo_c_snapshot", "_turbo_c_stop", "_malloc", "_free"]) {
        if (typeof moduleInstance[name] !== "function") throw new Error(`The preview module is missing ${name}.`);
      }
      return moduleInstance;
    })().catch(error => { modulePromise = null; throw error; });
  }
  return modulePromise;
}

async function getInputFactory() {
  if (!inputFactoryPromise) {
    inputFactoryPromise = import("./input.js").then(mod => {
      if (typeof mod.createTerminalInput !== "function") throw new Error("The keyboard input module is incomplete.");
      return mod.createTerminalInput;
    }).catch(error => { inputFactoryPromise = null; throw error; });
  }
  return inputFactoryPromise;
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
  if (oldHandle && moduleInstance) moduleInstance._turbo_c_stop(oldHandle);
  stopping = false;
}

function publish(pointer) {
  if (!pointer) return false;
  const frame = readSnapshot(moduleInstance, pointer);
  renderer.accept(frame);
  screen.classList.add("is-running");
  restart.hidden = true;
  status.hidden = true;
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
  if (!live || !handle) { queuedResize = { cols, rows, complete }; return; }
  try {
    const result = moduleInstance._turbo_c_resize(handle, cols, rows);
    if (result < 0) { complete(false); return; }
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
  const generation = ++loadGeneration;
  show("Loading preview…", "Starting the local Turbo C session.");
  try {
    renderer ||= createTerminalRenderer({ canvas, screen, textarea, report, onResize: (cols, rows, done) => applyResize(cols, rows, done) });
    const [mod, createTerminalInput] = await Promise.all([getModule(), getInputFactory()]);
    if (generation !== loadGeneration) return;
    const session = mod._turbo_c_start(MIN_GRID.cols, MIN_GRID.rows);
    if (!session) throw new Error("Turbo C could not open its initial screen.");
    handle = session;
    live = true;
    input = createTerminalInput({
      canvas, textarea, sendBytes, report,
      hitTest: (...args) => renderer.hitTest(...args),
      isReady: () => live && renderer.mappingReady,
      isFullscreen: () => document.fullscreenElement === windowElement
    });
    const resize = queuedResize;
    queuedResize = null;
    if (resize) applyResize(resize.cols, resize.rows, resize.complete);
    animation = requestAnimationFrame(tick);
  } catch (error) {
    stopSession();
    if (generation === loadGeneration) show("Preview unavailable", error.message || String(error), { canRestart: true });
  }
}

function syncFullscreen() {
  const active = document.fullscreenElement === windowElement;
  fullscreen.setAttribute("aria-pressed", String(active));
  fullscreen.setAttribute("aria-label", active ? "Exit fullscreen" : "Enter fullscreen");
  fullscreen.title = active ? "Exit fullscreen" : "Enter fullscreen";
  renderer?.remeasure();
  if (live) input?.focus();
}

fullscreen.disabled = !("requestFullscreen" in windowElement) || !document.fullscreenEnabled;
fullscreen.title = fullscreen.disabled ? "Fullscreen is unavailable in this browser" : "Enter fullscreen";
fullscreen.addEventListener("click", () => {
  if (fullscreen.disabled) return;
  const transition = document.fullscreenElement === windowElement
    ? document.exitFullscreen()
    : windowElement.requestFullscreen();
  Promise.resolve(transition).catch(error => report(`Fullscreen could not be changed: ${error.message}`));
});
document.addEventListener("fullscreenchange", syncFullscreen);
restart.addEventListener("click", () => { void start(); });
canvas.addEventListener("pointerdown", () => { if (live) input?.focus(); });
window.addEventListener("pagehide", () => { loadGeneration++; stopSession(); renderer?.dispose(); }, { once: true });
window.addEventListener("resize", () => renderer?.remeasure());

void start();
