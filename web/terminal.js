// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.

// Turbo C page shell: workspace/settings storage, window expansion, restart
// and the test probe. Session lifecycle, rendering, links and input are the
// generic web runtime mechanisms bound through this app's manifests.

import { createTerminalRenderer } from "./render.js?v=20261023.1";
import { openWorkspaceStorage, WORKSPACE_STORAGE_KEY } from "./storage.js?v=20261020.10";
import { createProjectStore, computeFileShas } from "./projects.js?v=20261225.01";
import { createGitHubClient, initGitHubUI } from "./github_ui.js?v=20261225.01";
import { createSponsorClient, initSponsorUI } from "./sponsor_ui.js?v=20261225.01";
import { createTerminalLinks } from "./links.js?v=20261023.1";
import { openSettingsStorage, ED_CONFIG_PATH } from "./settings.js?v=20261020.10";
import { createWebSession } from "../runtime/session.js?v=20261023.1";
import { migrateCabolWorkspace, readMeta, writeMeta, applyMetaBreakpoints, readBreakpointsFromC, normalizeThemeId } from "./cabol_workspace.js?v=20261020.10";
import { createCabolToolHost, pollToolRequest, compileModel, metricsFor, langOfRequest, templateOfRequest, modeOfRequest, CANON_VESTING_SOURCES, SAMPLE_SOURCES, seedSourceFor, contractSeedNotice } from "./cabol_tools.js?v=20261223.01";
import { bundleZipFor, downloadBlob, parseBundleZip, readBundleFromHash, slugOf } from "./cabol_bundle.js?v=20261223.01";
import { signAndSubmitWithKalxas, discoverWallets, connectWalletSession, walletStatusText, disconnectWalletSession, extractTxHex, txHexFromBytes } from "./kalxas_submit.js?v=20261223.01";
import { buildLockTxForWallet, buildRefScriptTxForWallet, buildSpendScriptTxForWallet, bytesToHex as contractBytesToHex, enterpriseScriptAddress, networkForName, plutusDataFromSpec, plutusScriptTextEnvelope, plutusV3ScriptHash } from "./cardano_contract.js?v=20261223.01";

const screen = document.querySelector("#screen");
const canvas = document.querySelector("#terminal");
const textarea = document.querySelector("#editor-input");
const status = document.querySelector("#status");
const restart = document.querySelector("#restart");
const expandButton = document.querySelector("#fullscreen");
const windowElement = document.querySelector(".window");
const sessionNote = document.querySelector("#session-note");
const assetRevision = "20261223.01";

let inputFactoryPromise;
let renderer;
let links;
let session;
let input;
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
let migrationDone = false;
let migrationNote = null;
let toolHost = null;
let metaApplied = false;
const testMode = new URLSearchParams(location.search).get("test") === "1";

const TURBO_PREFS_KEY = "cabol-turbo-prefs-v1";
const EDITION_NAMES = {
  c: "Turbo C", cabol: "TurboCABOL", pascard: "TurboPasCard",
  adabasic: "TurboAdaBasic", cardalog: "TurboCardaLog", karda: "TurboKarda",
  uplc: "TurboUplC", cardaql: "TurboCardaQL", spada: "TurboSPADA",
  forthano: "TurboForthano", lamada: "TurboLamAda", linada: "TurboLinAda", adatalk: "TurboAdaTalk", objuplc: "TurboObjUplC",
};
const EDITION_ALIASES = {
  c: "c", c11: "c", cabol: "cabol", turbocabol: "cabol",
  pascard: "pascard", turbopascard: "pascard",
  adabasic: "adabasic", abas: "adabasic", turboadabasic: "adabasic",
  cardalog: "cardalog", clog: "cardalog", turbocardalog: "cardalog",
  karda: "karda", turbokarda: "karda",
  uplc: "uplc", uplcc: "uplc", upc: "uplc", turbouplc: "uplc", turboulplc: "uplc",
  cardaql: "cardaql", upql: "cardaql", turbocardaql: "cardaql",
  spada: "spada", ada: "spada", turbospada: "spada",
  forthano: "forthano", "4th": "forthano", turboforthano: "forthano",
  lamada: "lamada", lama: "lamada", turbolamada: "lamada",
  linada: "linada", lina: "linada", turbolinada: "linada",
  adatalk: "adatalk", atalk: "adatalk", turboadatalk: "adatalk",
  objuplc: "objuplc", "obj-uplc": "objuplc", obj_uplc: "objuplc", turboobjuplc: "objuplc",
};
function normalizeLang(value) {
  if (typeof value !== "string") return null;
  return EDITION_ALIASES[value.trim().toLowerCase()] || null;
}
const LANG_EXTS = {
  cabol: ".cabol", pascard: ".pascard", adabasic: ".abas", cardalog: ".clog",
  karda: ".karda", uplc: ".upc", cardaql: ".upql", spada: ".ada",
  forthano: ".4th", lamada: ".lama", linada: ".lina", adatalk: ".atalk", objuplc: ".m", c: ".c",
};
// turbo_c.wasm now carries a native C profile for every CABOL-family
// edition (including TurboSPADA and the Stage 2A editions), so each
// edition starts on its real C profile; compile/check run the real
// language frontend via the browser engine (cabol_tools).
function sessionLangOf(lang) { return lang; }
// Pending deep-link work, applied once the Wasm FS is ready:
//  - pendingBundleImport: decoded #b=<packed> share bundle to write
//  - pendingContractFile: ?contract=<name> file to activate/seed
//  - pendingDeepAction:   #export / #handoff to run after start
let pendingBundleImport = null;
let pendingContractFile = null;
let pendingDeepAction = null;
let initialContractFile = null;
function sanitizeContractParam(raw, lang) {
  if (typeof raw !== "string" || !raw || raw.length > 128) return null;
  const base = raw.split(/[\/]/).pop().trim().toLowerCase();
  if (!base || base === "." || base === ".." || base.startsWith(".")) return null;
  const stem = base.replace(/\.[a-z0-9]{1,8}$/, "").replace(/[^a-z0-9._-]+/g, "-").replace(/^-+|-+$/g, "");
  if (!stem || stem === "." || stem === "..") return null;
  return stem + (LANG_EXTS[lang] || ".cabol");
}
function sanitizeBundleFile(raw, lang) {
  if (typeof raw !== "string" || !raw || raw.length > 255) return null;
  if (raw.includes("/") || raw.includes("\\") || raw.startsWith(".")) return null;
  if (!raw.toLowerCase().endsWith(LANG_EXTS[lang] || "")) return null;
  return raw;
}
function readTurboPrefs() {
  try {
    const raw = globalThis.localStorage?.getItem(TURBO_PREFS_KEY);
    if (!raw) return {};
    const parsed = JSON.parse(raw);
    return parsed && typeof parsed === "object" ? parsed : {};
  } catch { return {}; }
}
const turboPrefs = readTurboPrefs();
// Existing browser tests drive ?test=1 against the C edition; only real
// visits default to the branded CABOL edition. The self-contained
// standalone.html is a real visit surface, so even ?test=1 there
// defaults cleanly to CABOL (its F9 must show engine metrics).
const onStandalonePage = /(^|\/)standalone(\.html)?$/.test(location.pathname);
let activeLang = normalizeLang(new URLSearchParams(location.search).get("lang"))
  || (testMode && !onStandalonePage ? "c" : normalizeLang(turboPrefs.activeLang) || "cabol");
pendingContractFile = sanitizeContractParam(
  new URLSearchParams(location.search).get("contract"), activeLang);
let checkUnchecked = new URLSearchParams(location.search).get("mode") === "unchecked"
  || turboPrefs.checkMode === "unchecked";
let turboTheme = normalizeThemeId(turboPrefs.theme) || "cobalt";
let themeState = -1;
const THEME_NAMES = ["cobalt", "amber", "emerald"];
function saveTurboPrefs() {
  try {
    globalThis.localStorage?.setItem(TURBO_PREFS_KEY, JSON.stringify({
      version: 1, activeLang,
      checkMode: checkUnchecked ? "unchecked" : "checked", theme: turboTheme,
    }));
  } catch { /* Preferences are best-effort in private sessions. */ }
}
function editionLabel() { return EDITION_NAMES[activeLang] || "TurboCABOL"; }
function syncBrands() {
  // Pure state sync only: registering the bundle-export listener here
  //effectively stacked a duplicate handler on every brand switch (and
  //the boot path registers it once below), causing repeat downloads.
  document.querySelectorAll(".brand[data-lang]").forEach(button => {
    button.setAttribute("aria-pressed", String(button.dataset.lang === activeLang));
  });
  const editionSelect = document.querySelector("#edition-select");
  if (editionSelect) editionSelect.value = activeLang;
  document.title = `turbo.cabol.dev · ${editionLabel()}`;
}

function assetURL(file) {
  const url = new URL(file, import.meta.url);
  url.searchParams.set("v", assetRevision);
  return url.href;
}

let projectStore = null;

function showStorageStatus({ kind, message }) {
  workspaceStatus = { kind, message };
  showPersistenceStatus();
  // Mirror the fast active snapshot into the multi-project library
  // (800 ms debounce inside the project store).
  if (kind === "persistent" && projectStore) {
    try {
      const raw = globalThis.localStorage?.getItem?.(WORKSPACE_STORAGE_KEY);
      if (raw) void projectStore.scheduleMirrorActive(raw).catch(() => {});
    } catch { /* project mirroring is best-effort decoration */ }
  }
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
  const workspaceMessage = (kind === "persistent"
    ? "F2/Save keeps /workspace files in this browser at this address. Other paths are session-only."
    : `${message} Copy out edits before closing or reloading.`) + (migrationNote ? ` ${migrationNote}` : "");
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
    if (!migrationDone) {
      migrationDone = true;
      try { migrateCabolWorkspace({ onNote: note => { migrationNote = note; } }); } catch { /* Migration is best-effort before storage opens. */ }
    }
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
    if (status.textContent === message && session.running) { status.hidden = true; status.classList.remove("notice"); }
  }, 3500);
}

function activateWorkspaceFile(name, breakpoints) {
  try {
    const meta = readMeta() || { version: 1, active: null, files: {} };
    const path = `/workspace/${name}`;
    meta.files = meta.files && typeof meta.files === "object" ? meta.files : {};
    const entry = meta.files[path] || { breakpoints: [], cursor: { line: 1, col: 1 }, template: null, scriptHash: null };
    if (Array.isArray(breakpoints)) entry.breakpoints = breakpoints;
    meta.files[path] = entry;
    meta.active = path;
    writeMeta(meta);
  } catch { /* Meta sidecar is best-effort; the file itself is written. */ }
}

function applyPendingWorkspaceFile(moduleInstance) {
  const FS = moduleInstance?.FS;
  if (!FS) return;
  try {
    if (pendingBundleImport) {
      const { file, source, breakpoints } = pendingBundleImport;
      FS.writeFile(`/workspace/${file}`, source);
      activateWorkspaceFile(file, breakpoints);
      initialContractFile = file;
      pendingBundleImport = null;
      pendingContractFile = null;
      report(`Imported shared bundle ${file} into /workspace.`);
      return;
    }
    if (pendingContractFile) {
      const name = pendingContractFile;
      let exists = false;
      try { FS.stat(`/workspace/${name}`); exists = true; } catch { exists = false; }
      // Seed vesting/escrow/minting (and mint_policy.<ext>) deep links
      // from SAMPLE_SOURCES/CANON_VESTING_SOURCES for every edition
      // (seedSourceFor resolves both tables, incl. mint_policy aliases).
      const seed = !exists ? seedSourceFor(activeLang, name) : null;
      if (seed) {
        FS.writeFile(`/workspace/${name}`, seed.source);
        exists = true;
      }
      if (exists) { activateWorkspaceFile(name, null); initialContractFile = name; }
      else report(contractSeedNotice(activeLang, name)
        || `Contract ${name} is not in /workspace yet; the seeded example is open.`);
      pendingContractFile = null;
    }
  } catch (error) {
    report(`Deep-link import failed: ${error?.message || String(error)}`);
  }
}

function openWalletPanel() {
  // #submit deep link opens the native C Chain dialog on the Raw Tx tab
  // via the Turbo Chain menu (queued until the session is running).
  if (typeof openNativeChainDialog === "function") void openNativeChainDialog("submit");
}

// Hash deep links (cabol.dev links #export/#submit/#handoff and builds
// #b=<packed> share URLs): decode on startup and on hashchange.
// #b= switches edition + imports the bundle into /workspace; #export
// and #handoff run the bundle export (the handoff artifact); #submit
// opens the CIP-30 wallet / kalxas.rest submit panel.
function handleHashRoute() {
  const hash = location.hash || "";
  const bundle = readBundleFromHash(hash);
  if (bundle) {
    const lang = normalizeLang(bundle.lang || bundle.edition);
    const file = lang ? sanitizeBundleFile(bundle.file, lang) : null;
    const source = typeof bundle.source === "string" && bundle.source.length <= 262144
      ? bundle.source : null;
    if (!lang || !file || source === null) {
      report("Shared bundle link could not be imported (invalid or unsupported).");
      return;
    }
    const breakpoints = (Array.isArray(bundle.breakpoints) ? bundle.breakpoints : [])
      .filter(n => Number.isSafeInteger(n) && n > 0).slice(0, 16);
    pendingBundleImport = { lang, file, source, breakpoints };
    pendingContractFile = null;
    if (lang !== activeLang) {
      activeLang = lang;
      saveTurboPrefs();
      syncBrands();
      // Restart only a live session; on the startup path the imminent
      // start() picks the pending import up in loadModule.
      if (session.running || session.ready) {
        session.dispose();
        void start();
      }
    } else if (session.module?.FS && (session.running || session.ready)) {
      applyPendingWorkspaceFile(session.module);
    }
    return;
  }
  if (/#export\b/.test(hash)) {
    pendingDeepAction = "export";
    if (session.module?.FS && session.handle) { pendingDeepAction = null; void exportBundleFromButton(); }
  } else if (/#handoff\b/.test(hash)) {
    pendingDeepAction = "handoff";
    if (session.module?.FS && session.handle) { pendingDeepAction = null; void exportBundleFromButton(); }
  } else if (/#submit\b/.test(hash)) {
    openWalletPanel();
  }
}

async function loadModule({ loadClassicScript }) {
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
  const moduleInstance = await globalThis.TurboC(wasmBinary
    ? { wasmBinary }
    : { locateFile: file => assetURL(file) });
  for (const name of ["_turbo_c_start", "_turbo_c_start_ex", "_turbo_c_get_check_mode", "_turbo_c_get_theme_state", "_turbo_c_set_metrics", "_turbo_c_tool_request", "_turbo_c_tool_result", "_turbo_c_set_breakpoints", "_turbo_c_get_breakpoints", "_turbo_c_frame", "_turbo_c_input", "_turbo_c_resize", "_turbo_c_snapshot", "_turbo_c_stop", "_malloc", "_free", "stringToNewUTF8"]) {
    if (typeof moduleInstance[name] !== "function") throw new Error(`The preview module is missing ${name}.`);
  }
  if (!moduleInstance.FS) throw new Error("The preview module is missing local file support. Rebuild the preview and reload.");
  // Workspace and Ed preferences restore before the C session opens.
  await ensureWorkspace(moduleInstance);
  applyPendingWorkspaceFile(moduleInstance);
  return moduleInstance;
}

async function getInputFactory() {
  if (!inputFactoryPromise) {
    // A literal import lets the standalone bundle inline this module while
    // preserving the modular page's useful missing-input startup failure.
    inputFactoryPromise = import("./input.js?v=20261023.1").then(mod => {
      if (typeof mod.createTerminalInput !== "function") throw new Error("The keyboard input module is incomplete.");
      return mod.createTerminalInput;
    }).catch(error => { inputFactoryPromise = null; throw error; });
  }
  return inputFactoryPromise;
}

function pollTools() {
  try {
    if (!metaApplied && session.module && session.handle) {
      metaApplied = true;
      applyMetaBreakpoints(session.module, session.handle, readMeta());
      // Checked-mode may have been restored by the sidecar; the C session
      // remains authoritative and publish() syncs prefs from it below.
    }
    if (!toolHost && session.module && session.handle && session.module.FS) {
      toolHost = createCabolToolHost({ FS: session.module.FS, module: session.module, handle: session.handle, onChainRequest: handleChainVerb });
    }
    // Async (Worker-backed) requests resolve without blocking this frame
    // loop; pollToolRequest itself ignores polls while one is in flight.
    if (toolHost) void pollToolRequest(toolHost);
    if (pendingChainOpen && session.running && session.handle) {
      const mode = pendingChainOpen;
      pendingChainOpen = null;
      void openNativeChainDialog(mode);
    }
  } catch { /* Tool polling must not break frame publication. */ }
}

async function exportBundleFromButton() {
  try {
    const module = session.module;
    if (!module?.FS || !session.handle) { report("Bundle export unavailable until the preview starts."); return; }
    const meta = readMeta();
    let name = meta?.active ? meta.active.split("/").pop() : null;
    if (!name) {
      const names = module.FS.readdir("/workspace").filter(n => /\.(cabol|pascard|abas|clog|karda|upc|upql|ada|4th|lama|lina|atalk|m)$/.test(n));
      name = names[0];
    }
    if (!name) { report("Bundle export: no contract file in /workspace yet."); return; }
    const source = module.FS.readFile(`/workspace/${name}`, { encoding: "utf8" });
    const req = { cli: "cabol", verb: "export", argv: checkUnchecked ? ["cabol", "compile", "--unchecked=x"] : ["cabol", "compile"], file: `/workspace/${name}` };
    const lang = langOfRequest(req), template = templateOfRequest(req);
    const mode = checkUnchecked ? "unchecked" : "checked";
    const made = compileModel(req, source);
    const slug = slugOf(name);
    const liveMade = toolHost?.madeByOut?.get(`/workspace/${slug}.uplc`);
    const m = liveMade?.metrics || metricsFor({ lang, template, source, mode });
    let uplcText = made.uplc.text, provenance = made.uplc.provenance, deployable = made.uplc.deployable, reference = made.uplc.reference;
    if (liveMade?.uplc?.text) {
      uplcText = liveMade.uplc.text; provenance = liveMade.uplc.provenance || "browser-compiled";
      deployable = liveMade.uplc.deployable !== false; reference = liveMade.uplc.reference ?? null;
    }
    try {
      const onDisk = module.FS.readFile(`/workspace/${slug}.uplc`, { encoding: "utf8" });
      if (!liveMade?.uplc?.text) { uplcText = onDisk; provenance = "reference-build"; deployable = true; }
    } catch { /* Use the in-memory model text. */ }
    const bundle = await bundleZipFor({
      name, lang, template, source, uplcText, provenance, deployable, reference,
      metrics: m, mode, breakpoints: readBreakpointsFromC(module, session.handle),
      pristine: made.pristine,
    });
    downloadBlob(bundle.zipName, bundle.zip);
    report(`Exported ${bundle.zipName}`);
  } catch (error) { report(`Bundle export failed: ${error?.message || String(error)}`); }
}

function publish(frame) {
  snapshotGeneration = frame.generation;
  try {
    const mode = session.module?._turbo_c_get_check_mode?.(session.handle);
    if (mode === 0 || mode === 1) {
      const unchecked = mode === 1;
      if (unchecked !== checkUnchecked) { checkUnchecked = unchecked; saveTurboPrefs(); }
    }
  } catch { /* A missing probe export must not break frame publication. */ }
  try {
    const state = session.module?._turbo_c_get_theme_state?.(session.handle);
    if (Number.isInteger(state) && state >= 0) {
      const name = THEME_NAMES[state & 3] || "cobalt";
      if (state !== themeState) {
        themeState = state;
        if (name !== turboTheme) { turboTheme = name; saveTurboPrefs(); }
      }
      screen.classList.toggle("crt", Boolean(state & 4));
    }
  } catch { /* Theme-state sync must not break frame publication. */ }
  if (frame && Number.isInteger(frame.defaultBg) && frame.defaultBg >= 0 && frame.defaultBg < 0x1000000) {
    screen.style.setProperty("--turbo-desk", `#${frame.defaultBg.toString(16).padStart(6, "0")}`);
  }
  if (testMode) testFrame = frame;
  pollTools();
  renderer.accept(frame);
  links?.accept(frame);
  screen.classList.add("is-running");
  restart.hidden = true;
  if (!status.classList.contains("notice")) {
    status.hidden = true;
    if (/Loading preview/.test(status.textContent || "")) status.textContent = "";
  }
}

function applyResize(cols, rows, complete) {
  session.applyResize(cols, rows, complete);
}

async function start() {
  show("Loading preview…", `Starting the local ${editionLabel()} session.`);
  try {
    renderer ||= createTerminalRenderer({ canvas, screen, textarea, report, onResize: (cols, rows, done) => applyResize(cols, rows, done) });
    links ||= createTerminalLinks({ screen, canvas, renderer });
  } catch (error) {
    show("Preview unavailable", error.message || String(error), { canRestart: true });
    return;
  }
  await session.start();
  if (pendingDeepAction) {
    pendingDeepAction = null;
    void exportBundleFromButton();
  }
}

function exposeTestProbe() {
  if (!testMode || window.__turboPreview) return;
  const access = {};
  Object.defineProperties(access, {
    ready: { enumerable: true, get: () => session.ready },
    running: { enumerable: true, get: () => session.running },
    pendingBytes: { enumerable: true, get: () => session.pendingBytes },
    geometry: { enumerable: true, get: () => renderer?.acceptedSize ?? null },
    lang: { enumerable: true, get: () => activeLang },
    checkMode: { enumerable: true, get: () => checkUnchecked ? "unchecked" : "checked" },
    theme: { enumerable: true, get: () => turboTheme },
    crt: { enumerable: true, get: () => Boolean(themeState & 4) },
    snapshotGeneration: { enumerable: true, get: () => session.snapshotGeneration },
    cursor: { enumerable: true, get: () => {
      if (!testFrame || !session.ready || !renderer.mappingReady) return null;
      const { x, y, visible } = testFrame.cursor;
      // Fresh values from the published C frame; cell uses screen-content CSS coordinates.
      return { x, y, visible, generation: testFrame.generation, cell: renderer.cellRect(x, y) };
    } },
    screen: { enumerable: true, get: () => {
      if (!testFrame || !session.ready || !renderer.mappingReady) return null;
      return Array.from({ length: testFrame.rows }, (_, row) =>
        testFrame.cells.slice(row * testFrame.cols, (row + 1) * testFrame.cols)
          .map(cell => cell.continuation ? " " : cell.text).join(""));
    } },
    chain: { enumerable: true, value: Object.freeze({
      wallets: () => discoverWallets(globalThis.cardano).map(w => ({ id: w.id, name: w.name, apiVersion: w.apiVersion })),
      connected: () => connectedWallet ? { id: connectedWallet.id, name: connectedWallet.name, networkId: connectedWallet.networkId, address: connectedWallet.address } : null,
      status: () => walletStatusText(connectedWallet),
      open: (mode = "submit") => openNativeChainDialog(mode),
      close: () => closeNativeChainDialog(),
      connect: async (id) => {
        const found = discoverWallets(globalThis.cardano);
        const entry = found.find(w => w.id === id) || found[0];
        if (!entry) throw new Error("chain probe: no CIP-30 wallet found");
        connectedWallet = await connectWalletSession(entry);
        return connectedWallet;
      },
      disconnect: () => { connectedWallet = disconnectWalletSession(connectedWallet); return connectedWallet; },
      submit: () => handleChainVerb("chain-submit", { params: {} }),
    }) },
    probe: { enumerable: true, value: () => {
      if (!session.running || !session.ready || typeof session.module?._turbo_c_probe !== "function") throw new Error("The debug preview probe is unavailable.");
      const pointer = session.module._turbo_c_probe(session.handle);
      if (!pointer) throw new Error("Turbo C could not create a debug probe snapshot.");
      const heap = session.module.HEAPU8;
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
  windowElement.setAttribute("aria-label", active ? `${editionLabel()} editor expanded in browser` : `${editionLabel()} web preview`);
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

session = createWebSession({
  app: {
    exports: {
      start: "_turbo_c_start", start_ex: "_turbo_c_start_ex",
      get_check_mode: "_turbo_c_get_check_mode", get_theme_state: "_turbo_c_get_theme_state", set_metrics: "_turbo_c_set_metrics",
      tool_request: "_turbo_c_tool_request", tool_result: "_turbo_c_tool_result",
      set_breakpoints: "_turbo_c_set_breakpoints", get_breakpoints: "_turbo_c_get_breakpoints",
      string_to_utf8: "stringToNewUTF8",
      frame: "_turbo_c_frame", input: "_turbo_c_input",
      resize: "_turbo_c_resize", snapshot: "_turbo_c_snapshot", stop: "_turbo_c_stop",
      malloc: "_malloc", free: "_free",
    },
    load: loadModule,
    open: (module, cols, rows) => {
      const langPtr = module.stringToNewUTF8(sessionLangOf(activeLang));
      let initialPath = null;
      const candidate = initialContractFile
        || (() => {
          const meta = readMeta();
          const active = meta?.active || "";
          const ext = LANG_EXTS[activeLang] || "";
          return ext && active.startsWith("/workspace/") && active.endsWith(ext)
            ? active.split("/").pop() : null;
        })();
      initialContractFile = null;
      if (candidate && module.FS) {
        try { module.FS.stat(`/workspace/${candidate}`); initialPath = `/workspace/${candidate}`; } catch { initialPath = null; }
      }
      const filePtr = initialPath && typeof module._turbo_c_start_ex2 === "function"
        ? module.stringToNewUTF8(initialPath) : 0;
      try {
        return filePtr || typeof module._turbo_c_start_ex2 === "function"
          ? module._turbo_c_start_ex2(cols, rows, langPtr, checkUnchecked ? 1 : 0, filePtr)
          : module._turbo_c_start_ex(cols, rows, langPtr, checkUnchecked ? 1 : 0);
      } finally {
        module._free(langPtr);
        if (filePtr) module._free(filePtr);
      }
    },
  },
  renderer: () => renderer,
  createInput: async ({ sendBytes }) => {
    const createTerminalInput = await getInputFactory();
    input = createTerminalInput({
      canvas, textarea, sendBytes, report,
      hitTest: (...args) => renderer.hitTest(...args),
      isReady: () => session.ready,
    });
    return input;
  },
  report,
  onFrame: publish,
  onClosed: () => {
    show("Preview closed", `The ${editionLabel()} session ended.`, { canRestart: true, closed: true });
  },
  onError: (message) => {
    show("Preview unavailable", message || "The preview stopped unexpectedly.", { canRestart: true });
  },
  onStop: () => {
    toolHost = null;
    metaApplied = false;
    composingInput = false;
    links?.clear();
    testFrame = null;
  },
  onResizeAccepted: () => links?.clear(),
});

document.querySelector("#bundle-export")?.addEventListener("click", () => { void exportBundleFromButton(); });

// Restart-engine recovery: rejects pending RPCs, drops a wedged/OOM
// worker, and re-probes on the next tool request (never a silent hang).
document.querySelector("#engine-restart")?.addEventListener("click", () => {
  if (!toolHost?.restartEngine) { report("Restart engine unavailable until the preview starts."); return; }
  toolHost.restartEngine();
  report("CABOL engine restarted; the next compile/run re-probes the worker.");
});

// Validated bundle import: parseBundleZip bounds entry count/sizes,
// rejects zip-slip names and verifies CRC + manifest hashes before
// anything reaches /workspace. Only flat (single-segment) entries are
// written, under their validated basenames.
const bundleImportInput = document.querySelector("#bundle-import");
document.querySelector("#bundle-import-btn")?.addEventListener("click", () => bundleImportInput?.click());
bundleImportInput?.addEventListener("change", () => {
  void (async () => {
    const file = bundleImportInput.files?.[0];
    bundleImportInput.value = "";
    if (!file) return;
    try {
      if (!session.module?.FS) { report("Bundle import unavailable until the preview starts."); return; }
      const parsed = await parseBundleZip(new Uint8Array(await file.arrayBuffer()));
      const written = [];
      for (const entry of parsed.entries) {
        if (entry.name.includes("/")) {
          throw new Error(`bundle import: nested entry ${entry.name} rejected (bundles are flat)`);
        }
        session.module.FS.writeFile(`/workspace/${entry.name}`, entry.text);
        written.push(entry.name);
      }
      report(`Imported bundle ${file.name}: ${written.join(", ")}`);
    } catch (error) {
      report(`Bundle import rejected: ${error?.message || String(error)}`);
    }
  })();
});

// Chain backend for the NATIVE Turbo Vision C dialog (no DOM dialog!):
// the C dialog in turbo_c.wasm owns every pixel of the Chain UI. This
// block only executes chain-* tool-host requests from C — CIP-30
// discovery/connect/sign/submit (kalxas_submit.js), Conway builders
// (cardano_contract.js), and browser-worker compile/CEK eval — and
// returns structured key=value results that C applies to app->chain
// and logs into Turbo's Messages dock. The mainnet double-confirmation
// lives in the C dialog (app->chain.mainnet_armed), so the confirm
// callback handed to kalxas_submit.js simply approves: C already gated.
let connectedWallet = null;
let chainCompiled = null; // {flatHex, scriptHash, source, lang, flatBytes}
let chainCek = null; // {mem, cpu, verdict, trace}
const CHAIN_DEPLOYED_KEY = "turbo-chain-deployed-v1";
const chainDeployed = new Map();
try {
  const saved = JSON.parse(sessionStorage.getItem(CHAIN_DEPLOYED_KEY) || "{}");
  if (saved && typeof saved === "object") for (const [k, v] of Object.entries(saved)) chainDeployed.set(k, v);
} catch { /* sessionStorage unavailable: in-memory only */ }
function chainKvLine(key, value) {
  return `${key}=${String(value ?? "").replace(/[\r\n]+/g, " ").trim()}`;
}
function chainKv(fields) {
  return fields.map(([k, v]) => chainKvLine(k, v)).join("\n") + "\n";
}
function chainWalletField(text) {
  return String(text ?? "").replace(/[\r\n|]+/g, " ").trim();
}
async function walletOptionalFacts(session) {
  const facts = {};
  try {
    if (typeof session?.api?.getUtxos === "function") {
      const utxos = await session.api.getUtxos();
      if (Array.isArray(utxos)) facts.utxos = String(utxos.length);
    }
  } catch { /* informational only */ }
  try {
    if (typeof session?.api?.getCollateral === "function") {
      const coll = await session.api.getCollateral();
      facts.collateral = Array.isArray(coll) && coll.length ? "ok" : "none";
    }
  } catch { /* informational only */ }
  return facts;
}
async function connectedKvFields() {
  if (!connectedWallet) return [["connected", "0"]];
  const facts = await walletOptionalFacts(connectedWallet);
  const fields = [
    ["connected", "1"],
    ["wallet_name", connectedWallet.name],
    ["wallet_id", connectedWallet.id],
    ["network_id", connectedWallet.networkId ?? "?"],
    ["address", connectedWallet.address || ""],
  ];
  if (facts.utxos) fields.push(["utxos", facts.utxos]);
  if (facts.collateral) fields.push(["collateral", facts.collateral]);
  return fields;
}
function rememberDeployed(entry) {
  const key = `${entry.network}:${entry.scriptHash}`;
  const list = chainDeployed.get(key) || [];
  const filtered = list.filter(u => !(u.kind === entry.kind && u.txHash === entry.txHash && u.index === entry.index));
  filtered.push(entry);
  chainDeployed.set(key, filtered);
  try {
    sessionStorage.setItem(CHAIN_DEPLOYED_KEY, JSON.stringify(Object.fromEntries(chainDeployed)));
  } catch { /* in-memory copy still applies */ }
}
function activeChainSource() {
  const mod = session.module;
  if (!mod?.FS) return { file: null, source: null, error: "editor session not started yet" };
  let name = null;
  try {
    const meta = readMeta();
    if (meta?.active) name = meta.active.split("/").pop();
  } catch { /* fall through */ }
  if (!name) {
    const names = mod.FS.readdir("/workspace").filter(n => /\.(cabol|pascard|abas|clog|karda|upc|upql|ada|4th|lama|lina|atalk|m)$/.test(n));
    name = names[0] || null;
  }
  if (!name) {
    const seedLang = activeLang === "c" ? "cabol" : activeLang;
    const seed = seedSourceFor(seedLang, "vesting")?.source || CANON_VESTING_SOURCES?.[seedLang];
    if (seed) return { file: `vesting${LANG_EXTS[seedLang] || ""}`, source: seed, error: null };
    return { file: null, source: null, error: "no contract file in /workspace yet" };
  }
  try {
    return { file: name, source: mod.FS.readFile(`/workspace/${name}`, { encoding: "utf8" }), error: null };
  } catch (error) {
    return { file: name, source: null, error: error?.message || String(error) };
  }
}
async function refreshChainCompile(networkName) {
  const bridge = toolHost?.engineBridge;
  if (!bridge) throw new Error("live CABOL engine unavailable (bridge missing)");
  const { file, source, error } = activeChainSource();
  if (!source) throw new Error(`cannot compile active buffer: ${error}`);
  const response = await bridge.compile(activeLang === "c" ? "cabol" : activeLang, source, {});
  if (!response || response.ok === false || typeof response.flatHex !== "string" || !response.flatHex) {
    const detail = response?.diagnostics?.[0]?.message || response?.error?.message || "engine returned no flatHex";
    chainCompiled = null;
    throw new Error(`compile of ${file || "active buffer"} failed (${detail}); no flatHex, deploy unavailable`);
  }
  const flatHex = response.flatHex.toLowerCase();
  const scriptHash = plutusV3ScriptHash(flatHex);
  chainCompiled = {
    flatHex, scriptHash, source, lang: activeLang,
    file: file || activeLang,
    flatBytes: Number(response.flatBytes) || flatHex.length / 2,
  };
  chainCek = null;
  return chainCompiled;
}
function compileKvFields(compiled, networkName, statusText) {
  const ent = enterpriseScriptAddress(compiled.flatHex, networkName);
  return [
    ["status", statusText],
    ["script_hash", compiled.scriptHash],
    ["script_addr", ent.address],
    ["flat_bytes", String(compiled.flatBytes)],
    ["contract_file", compiled.file || activeLang],
    ["contract_lang", activeLang === "c" ? "cabol" : activeLang],
  ];
}
async function ensureChainWallet(preferredId) {
  if (connectedWallet?.api && (!preferredId || connectedWallet.id === preferredId)) return connectedWallet;
  const wallets = discoverWallets(globalThis.cardano);
  if (!wallets.length) throw new Error("no CIP-30 wallet found (window.cardano). Install/connect a wallet extension first (Chain > Wallet tab).");
  const entry = wallets.find(w => w.id === preferredId) || wallets[0];
  connectedWallet = await connectWalletSession(entry);
  return connectedWallet;
}
// The C dialog already collected the user's explicit confirmation
// (including the mainnet double-press), so kalxas_submit's mandatory
// confirm callback approves here; signing itself stays fail-closed.
const chainDialogConfirm = () => true;
async function signAndSubmitBuiltTx(builtTxHex, label, network, transport) {
  const wallet = await ensureChainWallet();
  const result = await signAndSubmitWithKalxas({
    api: wallet.api, txCborHex: builtTxHex, network,
    confirm: chainDialogConfirm,
    submitViaWallet: transport !== "kalxas",
  });
  if (!result.ok) {
    return { ok: false, text: `Chain: ${label} not submitted on ${network}: ${result.error || "submission failed"}`, result };
  }
  const explorer = result.txId ? ` https://kalxas.dev/${network}/tx/${result.txId}` : "";
  return {
    ok: true,
    text: `Chain: ${label} submitted via ${result.via} on ${network} (tx ${result.txId || "?"}).${explorer}`,
    txId: result.txId || null, result,
  };
}
function parseUtxoRef(text, what) {
  const m = /^([0-9a-fA-F]{64})#(\d+)$/.exec(String(text || "").trim());
  if (!m) throw new Error(`${what} must look like <64-hex txHash>#<index>`);
  return { txHash: m[1].toLowerCase(), index: Number(m[2]) };
}
function parseLovelaceParam(text, fallback) {
  const raw = String(text ?? "").trim();
  if (!raw) return BigInt(fallback);
  if (!/^\d+$/.test(raw)) throw new Error(`lovelace must be decimal digits (got ${raw.slice(0, 24)})`);
  return BigInt(raw);
}
async function chainDeployLock(p, network, transport) {
  const compiled = chainCompiled || await refreshChainCompile(network);
  const wallet = await ensureChainWallet(p.wallet_id || undefined);
  const lockLovelace = parseLovelaceParam(p.lovelace, "2000000");
  const inlineDatum = p.inline_datum !== "0";
  const datumHex = contractBytesToHex(plutusDataFromSpec(p.datum || "unit"));
  const ent = enterpriseScriptAddress(compiled.flatHex, network);
  const built = await buildLockTxForWallet(wallet.api, {
    scriptAddress: ent.address, lockLovelace,
    datumHex: inlineDatum ? datumHex : null, inlineDatum,
  });
  const submitted = await signAndSubmitBuiltTx(built.txHex, "Deploy (Lock ADA at script)", network, transport);
  if (!submitted.ok) return { ok: false, text: chainKv([["error", "1"], ["status", submitted.text]]) };
  const txId = submitted.txId || built.txHash;
  rememberDeployed({
    txHash: txId, index: 0, lovelace: String(lockLovelace),
    datumHex, scriptHash: compiled.scriptHash, network, kind: "lock",
  });
  return { ok: true, text: chainKv([
    ["status", submitted.text],
    ["tx_hash", txId], ["utxo", `${txId}#0`],
    ["lovelace", String(lockLovelace)], ["kind", "lock"],
    ["script_hash", compiled.scriptHash], ["script_addr", ent.address],
  ]) };
}
async function chainDeployRef(p, network, transport) {
  const compiled = chainCompiled || await refreshChainCompile(network);
  const wallet = await ensureChainWallet(p.wallet_id || undefined);
  const built = await buildRefScriptTxForWallet(wallet.api, { flatHex: compiled.flatHex });
  const submitted = await signAndSubmitBuiltTx(built.txHex, "Publish Ref Script (CIP-33)", network, transport);
  if (!submitted.ok) return { ok: false, text: chainKv([["error", "1"], ["status", submitted.text]]) };
  const txId = submitted.txId || built.refTxHash;
  rememberDeployed({
    txHash: txId, index: built.refIndex, lovelace: "0",
    datumHex: null, scriptHash: compiled.scriptHash, network, kind: "ref",
  });
  const ent = enterpriseScriptAddress(compiled.flatHex, network);
  return { ok: true, text: chainKv([
    ["status", submitted.text],
    ["tx_hash", txId], ["ref_utxo", `${txId}#${built.refIndex}`], ["kind", "ref"],
    ["script_hash", compiled.scriptHash], ["script_addr", ent.address],
  ]) };
}
async function chainTestCek(p) {
  const compiled = chainCompiled || await refreshChainCompile(p.network || "preprod");
  const bridge = toolHost?.engineBridge;
  if (!bridge) throw new Error("live CABOL engine unavailable (bridge missing)");
  const source = compiled?.source || activeChainSource().source;
  if (!source) throw new Error("no active contract source to evaluate");
  const datumHex = contractBytesToHex(plutusDataFromSpec(p.datum || "unit"));
  const redeemerHex = contractBytesToHex(plutusDataFromSpec(p.redeemer || "unit"));
  const ev = await bridge.eval(activeLang === "c" ? "cabol" : activeLang, source, { datum: datumHex, redeemer: redeemerHex });
  if (!ev || ev.ok === false) throw new Error(ev?.error?.message || ev?.diagnostics?.[0]?.message || "CEK eval failed");
  const verdict = String(ev.verdict || "").toLowerCase();
  const cpu = Number(ev.cpu) || 0, mem = Number(ev.mem) || 0;
  chainCek = { mem, cpu, verdict, trace: ev.trace ?? null };
  const label = verdict === "accept" ? "ACCEPT" : verdict === "reject" ? "REJECT" : verdict.toUpperCase() || "UNKNOWN";
  const trace = ev.trace ? String(ev.trace).replace(/[\r\n]+/g, " ").slice(0, 180) : "";
  const fields = [
    ["status", `CEK ${label} · cpu=${cpu} mem=${mem} (budget auto-filled 1.25x)`],
    ["cek_verdict", verdict || label.toLowerCase()],
    ["cek_cpu", String(cpu)], ["cek_mem", String(mem)],
  ];
  if (trace) fields.push(["cek_trace", trace]);
  return { ok: verdict === "accept", text: chainKv(fields) };
}
async function chainSpend(p, network, transport) {
  const compiled = p.use_ref === "1" ? (chainCompiled || null) : (chainCompiled || await refreshChainCompile(network));
  const wallet = await ensureChainWallet(p.wallet_id || undefined);
  const scriptRef = parseUtxoRef(p.utxo, "Script UTxO");
  const lovelace = parseLovelaceParam(p.lovelace, "0");
  const datumHex = contractBytesToHex(plutusDataFromSpec(p.datum || "unit"));
  const redeemerHex = contractBytesToHex(plutusDataFromSpec(p.redeemer || "unit"));
  const useRef = p.use_ref === "1";
  let refInput = null;
  if (useRef) refInput = parseUtxoRef(p.ref_utxo, "Ref script UTxO");
  else if (!compiled) throw new Error("compile the active buffer first (needed for the inline Plutus V3 witness), or tick the CIP-33 reference-input box");
  const justTested = chainCek && (chainCek.mem > 0 || chainCek.cpu > 0);
  const exUnits = justTested && chainCek.verdict === "accept"
    ? { mem: BigInt(Math.ceil(chainCek.mem * 1.25)) || 200000n, cpu: BigInt(Math.ceil(chainCek.cpu * 1.25)) || 10000000n }
    : {
        mem: BigInt(Math.max(200000, justTested ? Math.ceil(chainCek.mem * 1.5) : 0)),
        cpu: BigInt(Math.max(10000000, justTested ? Math.ceil(chainCek.cpu * 1.5) : 0)),
      };
  let validityStart = null, ttl = null;
  const slots = String(p.slots || "").trim();
  if (slots) {
    const m = /^(\d+)(?:\.\.(\d+))?$/.exec(slots);
    if (!m) throw new Error(`Slots must look like from..to (got ${slots.slice(0, 24)})`);
    validityStart = Number(m[1]);
    ttl = m[2] ? Number(m[2]) : null;
    if (!Number.isSafeInteger(validityStart) || (ttl !== null && !Number.isSafeInteger(ttl)))
      throw new Error("Slots values out of range");
  }
  let requiredSigners = null;
  if (p.req_signer === "1") {
    const hash = typeof wallet.api?.getPaymentKeyHash === "function" ? await wallet.api.getPaymentKeyHash() : null;
    const hex = typeof hash === "string" ? hash.replace(/^0x/, "").toLowerCase() : "";
    if (!/^[0-9a-f]{56}$/.test(hex))
      throw new Error("Req Signer needs a 28-byte payment key hash, but this wallet API does not expose getPaymentKeyHash(); untick Req Signer");
    requiredSigners = [hex];
  }
  const dest = String(p.destination || "").trim() || null;
  const built = await buildSpendScriptTxForWallet(wallet.api, {
    scriptUtxo: { ...scriptRef, lovelace, datumHex },
    flatHex: useRef ? null : compiled.flatHex, refInput,
    redeemerHex, exUnits, datumHex, inlineDatum: p.inline_datum !== "0", destinationAddress: dest,
    validityStart, ttl, requiredSigners,
  });
  const submitted = await signAndSubmitBuiltTx(built.txHex, "Interact (Spend On-Chain)", network, transport);
  if (!submitted.ok) return { ok: false, text: chainKv([["error", "1"], ["status", submitted.text]]) };
  return { ok: true, text: chainKv([
    ["status", submitted.text],
    ["tx_hash", submitted.txId || built.txHash], ["kind", "spend"],
  ]) };
}
async function submitRawTx(p, network, transport) {
  let txHex;
  try {
    txHex = extractTxHex(p.tx_cbor || "");
  } catch (error) {
    throw new Error(error?.message || String(error));
  }
  const wallet = await ensureChainWallet(p.wallet_id || undefined);
  const result = await signAndSubmitWithKalxas({
    api: wallet.api, txCborHex: txHex, network,
    confirm: chainDialogConfirm,
    submitViaWallet: transport !== "kalxas",
  });
  if (!result.ok) {
    return { ok: false, text: chainKv([["error", "1"], ["status", `Chain: not submitted on ${network}: ${result.error || "submission failed"}`]]) };
  }
  const explorer = result.txId ? ` https://kalxas.dev/${network}/tx/${result.txId}` : "";
  return { ok: true, text: chainKv([
    ["status", `Chain: submitted via ${result.via} on ${network} (tx ${result.txId || "?"}).${explorer}`],
    ["tx_hash", result.txId || ""],
  ]) };
}
function loadTxFileViaPicker() {
  return new Promise((resolve, reject) => {
    const input = document.createElement("input");
    input.type = "file";
    input.accept = ".cbor,.raw,.json,.txt,application/cbor,application/json,text/plain";
    input.hidden = true;
    const done = () => { input.remove(); };
    input.addEventListener("change", () => {
      void (async () => {
        const file = input.files?.[0];
        done();
        if (!file) { reject(new Error("file load cancelled")); return; }
        try {
          if (file.size > 512 * 1024) throw new Error("kalxas submit: transaction file exceeds size bound");
          const bytes = new Uint8Array(await file.arrayBuffer());
          let text = null;
          try { text = new TextDecoder("utf-8", { fatal: true }).decode(bytes); } catch { text = null; }
          const hex = text !== null && (/^\s*\{/.test(text) || /^[0-9a-fA-F\s]+$/.test(text.trim()))
            ? extractTxHex(text)
            : txHexFromBytes(bytes);
          resolve(hex);
        } catch (error) { reject(error); }
      })();
    }, { once: true });
    document.body.append(input);
    input.click();
  });
}
async function handleChainVerb(verb, req) {
  const p = req?.params && typeof req.params === "object" ? req.params : {};
  const network = typeof p.network === "string" && /^[a-z]+$/.test(p.network) ? p.network : "preprod";
  const transport = p.transport === "kalxas" ? "kalxas" : "wallet";
  try {
    if (verb === "chain-discover" || verb === "chain-status") {
      const wallets = discoverWallets(globalThis.cardano);
      const fields = [["status", connectedWallet ? walletStatusText(connectedWallet) : `Chain: ${wallets.length} CIP-30 wallet(s) detected`]];
      wallets.slice(0, 8).forEach((w, i) => {
        fields.push([`wallet.${i}`, `${chainWalletField(w.id)}|${chainWalletField(w.name)}|${chainWalletField(w.apiVersion || "")}`]);
      });
      fields.push(...await connectedKvFields());
      return { ok: true, text: chainKv(fields) };
    }
    if (verb === "chain-connect") {
      const wallets = discoverWallets(globalThis.cardano);
      const entry = wallets.find(w => w.id === p.wallet_id) || wallets[0];
      if (!entry) throw new Error("no CIP-30 wallet found (window.cardano). Install/connect a wallet extension first (Chain > Wallet tab).");
      connectedWallet = await connectWalletSession(entry);
      const fields = [["status", walletStatusText(connectedWallet)], ...await connectedKvFields()];
      return { ok: true, text: chainKv(fields) };
    }
    if (verb === "chain-disconnect") {
      const had = connectedWallet;
      connectedWallet = disconnectWalletSession(connectedWallet);
      return { ok: true, text: chainKv([
        ["status", had ? `Chain: disconnected ${had.name} (${had.id})` : "Chain: no wallet connected"],
        ["connected", "0"],
      ]) };
    }
    if (verb === "chain-compile") {
      const compiled = await refreshChainCompile(network);
      return { ok: true, text: chainKv(compileKvFields(compiled, network,
        `Chain: compiled ${compiled.file} (${activeLang}) — script hash ${compiled.scriptHash}`)) };
    }
    if (verb === "chain-deploy-lock" || verb === "chain-deploy") return await chainDeployLock(p, network, transport);
    if (verb === "chain-deploy-ref") return await chainDeployRef(p, network, transport);
    if (verb === "chain-export-plutus") {
      const compiled = chainCompiled || await refreshChainCompile(network);
      const text = JSON.stringify(plutusScriptTextEnvelope(compiled.flatHex), null, 2);
      downloadBlob("contract.plutus", new TextEncoder().encode(text), "application/json");
      return { ok: true, text: chainKv(compileKvFields(compiled, network,
        `Chain: downloaded contract.plutus (script hash ${compiled.scriptHash})`)) };
    }
    if (verb === "chain-test-cek") return await chainTestCek({ ...p, network });
    if (verb === "chain-spend" || verb === "chain-interact") return await chainSpend(p, network, transport);
    if (verb === "chain-submit") return await submitRawTx(p, network, transport);
    if (verb === "chain-load-file") {
      const hex = await loadTxFileViaPicker();
      return { ok: true, text: chainKv([
        ["status", `Chain: loaded tx file (${hex.length / 2} bytes CBOR)`],
        ["raw_tx", hex],
      ]) };
    }
    return { ok: false, text: chainKv([["error", "1"], ["status", `Chain: unsupported wallet request ${verb}`]]) };
  } catch (error) {
    return { ok: false, text: chainKv([["error", "1"], ["status", `Chain: ${error?.message || String(error)}`]]) };
  }
}
// Open/close the NATIVE Chain dialog by driving the Turbo menu exactly
// like a user (Alt+N, arrows, Enter) through the canvas input proxy.
function sendProxyKey(init) {
  textarea.dispatchEvent(new KeyboardEvent("keydown", { bubbles: true, cancelable: true, ...init }));
}
function delayMs(ms) { return new Promise(resolve => setTimeout(resolve, ms)); }
let chainOpenSeq = 0;
async function openNativeChainDialog(mode) {
  const downs = { wallet: 0, deploy: 1, interact: 2, submit: 3 }[mode || "submit"] ?? 3;
  const seq = ++chainOpenSeq;
  if (!session.running) { pendingChainOpen = mode || "submit"; return; }
  textarea.focus();
  sendProxyKey({ key: "n", altKey: true });
  for (let i = 0; i < downs; ++i) {
    await delayMs(70);
    if (seq !== chainOpenSeq) return;
    sendProxyKey({ key: "ArrowDown" });
  }
  await delayMs(70);
  if (seq !== chainOpenSeq) return;
  sendProxyKey({ key: "Enter" });
}
function closeNativeChainDialog() {
  chainOpenSeq++;
  pendingChainOpen = null;
  textarea.focus();
  sendProxyKey({ key: "Escape" });
}
let pendingChainOpen = null;

async function switchLang(rawLang) {
  const lang = normalizeLang(rawLang);
  if (!lang || lang === activeLang) return;
  activeLang = lang;
  initialContractFile = null;
  pendingContractFile = null;
  saveTurboPrefs();
  syncBrands();
  try { await workspaceStorage?.flush?.(); } catch { /* Restart proceeds. */ }
  session.dispose();
  void start();
}
document.querySelectorAll(".brand[data-lang]").forEach(button => {
  button.addEventListener("click", () => { void switchLang(button.dataset.lang); });
});
document.querySelector("#edition-select")?.addEventListener("change", event => {
  void switchLang(event.target.value);
});
document.querySelectorAll("#mobile-bar button[data-key]").forEach(button => {
  button.addEventListener("click", () => {
    textarea.focus();
    textarea.dispatchEvent(new KeyboardEvent("keydown", {
      key: button.dataset.key, bubbles: true, cancelable: true,
      ctrlKey: button.dataset.ctrl === "1", altKey: button.dataset.alt === "1",
    }));
  });
});
syncBrands();

expandButton.addEventListener("click", () => {
  if (setWindowExpanded(!windowElement.classList.contains("is-maximized")) && session.running) textarea.focus();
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
  if (session.running) textarea.focus();
}, true);
windowElement.addEventListener("pointermove", event => {
  if (!windowElement.classList.contains("is-maximized")) return;
  const revealed = windowElement.classList.contains("titlebar-at-edge");
  // Reveal only at the screen edge; once exposed, keep the controls visible
  // across their full height so the pointer can reach them comfortably.
  windowElement.classList.toggle("titlebar-at-edge", event.clientY <= 2 || (revealed && event.clientY <= 34));
});
windowElement.addEventListener("pointerleave", () => windowElement.classList.remove("titlebar-at-edge"));
syncWindowState();
restart.addEventListener("click", () => { void start(); });
canvas.addEventListener("pointerdown", () => { if (session.running) input?.focus(); });
window.addEventListener("pagehide", event => {
  pageHidden = true;
  session.dispose();
  links?.dispose();
  links = null;
  renderer?.dispose();
  renderer = null;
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
window.addEventListener("hashchange", () => handleHashRoute());

// ------------------------------------------------- projects / GitHub / sponsor
function readWorkspaceFiles() {
  const FS = session?.module?.FS;
  if (!FS) return null;
  const out = [];
  const walk = (dir, rel) => {
    for (const name of FS.readdir(dir)) {
      if (name === "." || name === "..") continue;
      const path = rel ? `${rel}/${name}` : name;
      const full = `${dir}/${name}`;
      let stat;
      try { stat = FS.lstat(full); } catch { continue; }
      const mode = stat.mode & 0o170000;
      if (mode === 0o040000) walk(full, path);
      else if (mode === 0o100000) out.push({ path, data: FS.readFile(full, { encoding: "utf8" }) });
    }
  };
  try { walk("/workspace", ""); } catch { return null; }
  return out;
}
function applyPulledFiles(result) {
  const FS = session?.module?.FS;
  if (!FS) throw new Error("workspace engine is not ready yet");
  for (const file of result.files || []) {
    const parts = file.path.split("/");
    let dir = "/workspace";
    for (let i = 0; i < parts.length - 1; i++) {
      dir = `${dir}/${parts[i]}`;
      try { FS.mkdir(dir); } catch { /* exists */ }
    }
    FS.writeFile(`/workspace/${file.path}`, file.data);
  }
  try { workspaceStorage?.flush?.(); } catch { /* status hook mirrors */ }
}
async function initProjectsGitSponsorUI() {
  try {
    projectStore = createProjectStore({
      onStatus: label => {
        const el = document.querySelector("#project-status");
        if (el) el.textContent = label;
      },
    });
    await projectStore.init();
    const select = document.querySelector("#project-select");
    const refreshSelect = async () => {
      if (!select || !projectStore) return;
      const [list, activeId] = await Promise.all([projectStore.list(), projectStore.activeId()]);
      select.replaceChildren(...list.map(p => {
        const opt = document.createElement("option");
        opt.value = p.id;
        opt.textContent = `${p.name} (${p.status})`;
        opt.selected = p.id === activeId;
        return opt;
      }));
      const active = list.find(p => p.id === activeId);
      const statusEl = document.querySelector("#project-status");
      if (statusEl && active) statusEl.textContent = active.status;
      const git = active?.git;
      if (git) {
        const set = (sel, v) => { const el = document.querySelector(sel); if (el && v) el.value = v; };
        set("#git-owner", git.owner); set("#git-repo", git.repo); set("#git-branch", git.branch);
      }
    };
    select?.addEventListener("change", async () => {
      try {
        await projectStore.flushPending().catch(() => {});
        await projectStore.switchTo(select.value);
        globalThis.location.reload();
      } catch { await refreshSelect(); }
    });
    document.querySelector("#project-new")?.addEventListener("click", async () => {
      const name = globalThis.prompt?.("New project name:");
      if (!name) return;
      const created = await projectStore.create(name, { directories: [], files: [] }, { activate: true });
      await projectStore.switchTo(created.id);
      globalThis.location.reload();
    });
    document.querySelector("#project-rename")?.addEventListener("click", async () => {
      const active = await projectStore.getActive();
      if (!active) return;
      const name = globalThis.prompt?.("Rename project:", active.name);
      if (name && name.trim()) { await projectStore.rename(active.id, name.trim()); await refreshSelect(); }
    });
    document.querySelector("#project-delete")?.addEventListener("click", async () => {
      const active = await projectStore.getActive();
      if (!active) return;
      if (!globalThis.confirm?.(`Delete project "${active.name}"? This cannot be undone.`)) return;
      await projectStore.remove(active.id);
      globalThis.location.reload();
    });
    document.querySelector("#project-export")?.addEventListener("click", async () => {
      const active = await projectStore.getActive();
      if (!active) return;
      const zip = await projectStore.exportZip(active.id);
      downloadBlob(`${slugOf(active.name)}.turbo.zip`, zip);
    });
    document.querySelector("#project-import-btn")?.addEventListener("click", () => {
      document.querySelector("#project-import")?.click();
    });
    document.querySelector("#project-import")?.addEventListener("change", async event => {
      const file = event.target.files?.[0];
      if (!file) return;
      const bytes = new Uint8Array(await file.arrayBuffer());
      await projectStore.importZip(bytes, slugOf(file.name.replace(/\.zip$/i, "")));
      globalThis.location.reload();
    });
    await refreshSelect();
    const githubClient = createGitHubClient({
      confirmOverwrite: async () => {
        const answer = globalThis.prompt?.("Pull from GitHub will overwrite local files.\nType \"keep\" to keep local, \"save\" to save local as a new project, or OK/Enter to overwrite:");
        if (answer === null) return "keep";
        const a = String(answer).trim().toLowerCase();
        return a === "keep" ? "keep" : a === "save" ? "save-as" : "overwrite";
      },
      onLocalModified: async (_result, opts = {}) => {
        const active = await projectStore.getActive();
        if (!active?.git?.baseCommitSha) return false;
        const current = readWorkspaceFiles() || active.workspace.files;
        const dirty = projectStore.statusFor(active, current) === "MODIFIED";
        if (dirty && opts.saveAsNew) {
          await projectStore.create(`${active.name} (local copy)`, current, { git: null });
        }
        return dirty;
      },
      onConflict: async ({ changedPaths, openPr, pullLatest }) => {
        const usePr = globalThis.confirm?.(
          `Remote branch moved ahead (changed: ${(changedPaths || []).join(", ") || "unknown"}).\nOK = open a PR on a new branch (turbo/update-…), Cancel = pull latest first.`);
        return usePr ? openPr() : pullLatest();
      },
      applyPull: result => applyPulledFiles(result),
    });
    initGitHubUI({
      client: githubClient,
      projectsStore: projectStore,
      getPushPayload: async () => {
        const active = await projectStore.getActive();
        const files = readWorkspaceFiles() || active?.workspace?.files || [];
        if (!files.length) return null;
        return {
          owner: active?.git?.owner || "", repo: active?.git?.repo || "",
          branch: active?.git?.branch || "main", rootDir: active?.git?.rootDir || "",
          baseCommitSha: active?.git?.baseCommitSha || null,
          baseFileShas: active?.git?.fileShas || {},
          files, message: "Turbo update",
        };
      },
      applyPull: result => applyPulledFiles(result),
      onStatus: msg => report(msg),
    });
    initSponsorUI({ client: createSponsorClient({}), onStatus: msg => report(msg) });
  } catch (error) {
    try { report(`Projects/GitHub panel unavailable: ${error?.message || error}`); } catch { /* shell not ready */ }
  }
}

exposeTestProbe();
handleHashRoute();
void start();
void initProjectsGitSponsorUI();
