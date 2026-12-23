// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.

// Turbo C page shell: workspace/settings storage, window expansion, restart
// and the test probe. Session lifecycle, rendering, links and input are the
// generic web runtime mechanisms bound through this app's manifests.

import { createTerminalRenderer } from "./render.js?v=20261023.1";
import { openWorkspaceStorage } from "./storage.js?v=20261020.10";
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
  // #submit deep link opens the Chain Submit modal (the Borland Chain
  // menu is the primary entry; see the wallet block below).
  openWalletModal("submit");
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
      open: (mode = "submit") => openWalletModal(mode),
      close: () => closeWalletModal(),
      connect: async (id) => {
        const found = discoverWallets(globalThis.cardano);
        const entry = found.find(w => w.id === id) || found[0];
        if (!entry) throw new Error("chain probe: no CIP-30 wallet found");
        return await connectWalletClicked(entry);
      },
      disconnect: () => disconnectWallet(),
      submit: () => submitWalletTx(),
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

// Chain menu wallet modal (Borland Chain > Connect Wallet... / Submit
// Transaction...): multi-wallet CIP-30 discovery, picker, connect/sign/
// submit, disconnect. All network/hex/host validation and both
// confirmation prompts (incl. the mainnet real-ADA guardrail) live in
// kalxas_submit.js; output is textContent. Chain verbs arrive from the
// C IDE through the tool host (_turbo_c_tool_request/_turbo_c_tool_result)
// and their result text lands in Turbo's Messages dock.
const walletPanel = document.querySelector("#wallet-panel");
let connectedWallet = null;
let walletWaiter = null; // {verb, resolve} for an in-flight chain-* tool request

function walletLog(text) {
  const log = document.querySelector("#kalxas-log");
  if (log) log.textContent = text;
}
function syncWalletStatus() {
  const el = document.querySelector("#wallet-status");
  if (el) el.textContent = connectedWallet
    ? walletStatusText(connectedWallet)
    : "No wallet connected — pick a CIP-30 wallet below";
}
function resolveWalletWaiter(verb, result) {
  if (walletWaiter && walletWaiter.verb === verb) {
    const waiter = walletWaiter;
    walletWaiter = null;
    waiter.resolve(result);
  }
}
function closeWalletModal() {
  if (!walletPanel) return;
  walletPanel.hidden = true;
  if (walletWaiter) {
    const waiter = walletWaiter;
    walletWaiter = null;
    waiter.resolve({ ok: false, text: "Chain: wallet dialog closed without completing the request" });
  }
  textarea.focus();
}
const CHAIN_TITLES = {
  wallet: " Chain \u2014 Wallet ",
  connect: " Chain \u2014 Wallet ",
  deploy: " Chain \u2014 Deploy Contract ",
  interact: " Chain \u2014 Interact / Test ",
  submit: " Chain \u2014 Submit Raw Tx ",
};
function setChainTab(tab) {
  const name = tab === "connect" ? "wallet" : tab;
  walletPanel?.querySelectorAll("[data-chain-tab]").forEach(b => {
    b.dataset.active = String(b.dataset.chainTab === name);
    b.setAttribute("aria-selected", String(b.dataset.chainTab === name));
  });
  walletPanel?.querySelectorAll("[data-chain-pane]").forEach(pane => {
    pane.dataset.visible = String(pane.dataset.chainPane === name);
  });
  return name;
}
function openWalletModal(mode) {
  if (!walletPanel) return;
  const tab = setChainTab(mode || "wallet");
  const title = document.querySelector("#wallet-title");
  if (title) title.textContent = CHAIN_TITLES[tab] || CHAIN_TITLES.wallet;
  walletPanel.hidden = false;
  renderWalletList();
  syncWalletStatus();
  if (tab === "deploy" || tab === "interact") void refreshChainCompile();
  const firstChoice = walletPanel.querySelector(".wallet-choice");
  (firstChoice || document.querySelector("#kalxas-network"))?.focus();
}
function renderWalletList() {
  const list = document.querySelector("#wallet-list");
  if (!list) return;
  list.replaceChildren();
  const hint = document.querySelector("#wallet-hint");
  const wallets = discoverWallets(globalThis.cardano);
  if (!wallets.length) {
    if (hint) hint.textContent = "No CIP-30 wallet found (window.cardano is empty). Install a Cardano wallet extension (Eternl, Lace, Nami, Vespr, Typhon, Yoroi, NuFi, Begin or GeroWallet) and reload, then Chain > Connect Wallet... again.";
    return;
  }
  if (hint) hint.textContent = connectedWallet
    ? `Connected: ${connectedWallet.name} (${connectedWallet.id}). Pick another wallet to switch.`
    : "Detected CIP-30 wallets — choose one to connect:";
  for (const entry of wallets) {
    const button = document.createElement("button");
    button.type = "button";
    button.className = "wallet-choice";
    button.dataset.walletId = entry.id;
    button.dataset.connected = String(connectedWallet?.id === entry.id);
    button.title = entry.apiVersion ? `CIP-30 ${entry.apiVersion}` : "CIP-30 wallet";
    if (entry.icon) {
      const img = document.createElement("img");
      img.src = entry.icon;
      img.alt = "";
      button.append(img);
    }
    const label = document.createElement("span");
    label.textContent = entry.name;
    button.append(label);
    button.addEventListener("click", () => { void connectWalletClicked(entry); });
    list.append(button);
  }
}
async function connectWalletClicked(entry) {
  walletLog(`Connecting ${entry.name}…`);
  let session;
  try {
    session = await connectWalletSession(entry);
  } catch (error) {
    const text = `Chain: connect failed (${entry.name}): ${error?.message || String(error)}`;
    walletLog(text);
    return { ok: false, text };
  }
  connectedWallet = session;
  syncWalletStatus();
  renderWalletList();
  walletPanel?.querySelector('.wallet-choice[data-connected="true"]')?.focus();
  const text = walletStatusText(connectedWallet);
  walletLog(text);
  resolveWalletWaiter("chain-connect", { ok: true, text });
  return { ok: true, text };
}
function disconnectWallet() {
  const had = connectedWallet;
  connectedWallet = disconnectWalletSession(connectedWallet);
  syncWalletStatus();
  renderWalletList();
  const text = had ? `Chain: disconnected ${had.name} (${had.id})` : "Chain: no wallet connected";
  walletLog(text);
  return { ok: true, text };
}
async function submitWalletTx() {
  const network = document.querySelector("#kalxas-network")?.value || "preprod";
  const transport = document.querySelector("#kalxas-transport")?.value || "wallet";
  let txHex;
  try {
    txHex = extractTxHex(document.querySelector("#kalxas-tx")?.value || "");
  } catch (error) {
    const text = `Chain: ${error?.message || String(error)}`;
    walletLog(text);
    return { ok: false, text };
  }
  if (!connectedWallet) {
    const wallets = discoverWallets(globalThis.cardano);
    if (!wallets.length) {
      const text = "Chain: no CIP-30 wallet found (window.cardano). Install/connect a wallet extension first (Chain > Connect Wallet...).";
      walletLog(text);
      return { ok: false, text };
    }
    walletLog(`Connecting ${wallets[0].name}…`);
    try {
      connectedWallet = await connectWalletSession(wallets[0]);
    } catch (error) {
      const text = `Chain: connect failed: ${error?.message || String(error)}`;
      walletLog(text);
      return { ok: false, text };
    }
    syncWalletStatus();
    renderWalletList();
  }
  try {
    const result = await signAndSubmitWithKalxas({
      api: connectedWallet.api,
      txCborHex: txHex,
      network,
      confirm: message => globalThis.confirm(message),
      submitViaWallet: transport === "wallet",
    });
    const text = result.ok
      ? `Chain: submitted via ${result.via} on ${result.network}${result.txId ? ` (tx ${result.txId})` : ""}.`
      : result.error || "Chain: submission failed.";
    walletLog(text);
    return { ok: result.ok, text };
  } catch (error) {
    const text = `Chain: ${error?.message || String(error)}`;
    walletLog(text);
    return { ok: false, text };
  }
}
// --- Chain Deploy / Interact (in-app Plutus V3 deploy + on-chain test) ------
// Opening Deploy/Interact compiles the active editor buffer through the
// live CABOL browser worker, extracts flatHex, and derives the Plutus V3
// script hash + enterprise script address for the selected network
// (web/cardano_contract.js). Deployed UTxOs are remembered in memory and
// sessionStorage keyed by (network, scriptHash) so Deploy -> Interact
// pre-fills the script (and reference) UTxO automatically.
let chainCompiled = null; // {flatHex, scriptHash, source, lang}
let chainCek = null; // {mem, cpu, verdict, trace}
const CHAIN_DEPLOYED_KEY = "turbo-chain-deployed-v1";
const chainDeployed = new Map();
try {
  const saved = JSON.parse(sessionStorage.getItem(CHAIN_DEPLOYED_KEY) || "{}");
  if (saved && typeof saved === "object") for (const [k, v] of Object.entries(saved)) chainDeployed.set(k, v);
} catch { /* sessionStorage unavailable: in-memory only */ }
function chainNetworkName() {
  return document.querySelector("#kalxas-network")?.value || "preprod";
}
function chainTransport() {
  return document.querySelector("#kalxas-transport")?.value || "wallet";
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
  prefillInteractFromDeployed();
}
function prefillInteractFromDeployed() {
  if (!chainCompiled) return;
  const list = chainDeployed.get(`${chainNetworkName()}:${chainCompiled.scriptHash}`) || [];
  const lock = list.find(u => u.kind === "lock");
  if (lock) {
    const utxoEl = document.querySelector("#chain-script-utxo");
    if (utxoEl && !utxoEl.value) utxoEl.value = `${lock.txHash}#${lock.index}`;
    const loveEl = document.querySelector("#chain-script-lovelace");
    if (loveEl && lock.lovelace) loveEl.value = String(lock.lovelace);
    const datumEl = document.querySelector("#chain-spend-datum");
    if (datumEl && lock.datumHex && (!datumEl.value || datumEl.value === "unit")) datumEl.value = lock.datumHex;
  }
  const ref = list.find(u => u.kind === "ref");
  if (ref) {
    const refEl = document.querySelector("#chain-ref-utxo");
    if (refEl && !refEl.value) refEl.value = `${ref.txHash}#${ref.index}`;
  }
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
    // First-open fallback: the seeded example is what the editor shows
    // before the workspace flush lands in FS; compile that exact source.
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
function chainLogBoth(text) {
  walletLog(text);
  try { report(text); } catch { /* notice is best-effort */ }
}
async function refreshChainCompile() {
  const bridge = toolHost?.engineBridge;
  const hashEl = document.querySelector("#chain-script-hash");
  const addrEl = document.querySelector("#chain-script-address");
  const flatEl = document.querySelector("#chain-flat-info");
  if (!bridge) {
    if (hashEl) hashEl.textContent = "live CABOL engine unavailable (bridge missing)";
    return null;
  }
  const { file, source, error } = activeChainSource();
  if (!source) {
    if (hashEl) hashEl.textContent = `cannot compile active buffer: ${error}`;
    chainLogBoth(`Chain: cannot compile active buffer (${error}).`);
    return null;
  }
  try {
    const response = await bridge.compile(activeLang === "c" ? "cabol" : activeLang, source, {});
    if (!response || response.ok === false || typeof response.flatHex !== "string" || !response.flatHex) {
      const detail = response?.diagnostics?.[0]?.message || response?.error?.message || "engine returned no flatHex";
      if (hashEl) hashEl.textContent = `compile failed: ${detail}`;
      chainLogBoth(`Chain: compile of ${file || "active buffer"} failed (${detail}); no flatHex, deploy unavailable.`);
      chainCompiled = null;
      return null;
    }
    const flatHex = response.flatHex.toLowerCase();
    const scriptHash = plutusV3ScriptHash(flatHex);
    const ent = enterpriseScriptAddress(flatHex, chainNetworkName());
    chainCompiled = { flatHex, scriptHash, source, lang: activeLang, flatBytes: Number(response.flatBytes) || flatHex.length / 2 };
    chainCek = null;
    if (hashEl) hashEl.textContent = scriptHash;
    if (addrEl) addrEl.textContent = ent.address;
    if (flatEl) flatEl.textContent = `${chainCompiled.flatBytes} bytes flat (${flatHex.length} hex chars) · ${file || activeLang}`;
    walletLog(`Chain: compiled ${file || "active buffer"} (${activeLang}) — script hash ${scriptHash}, address ${ent.address}.`);
    prefillInteractFromDeployed();
    return chainCompiled;
  } catch (error) {
    if (hashEl) hashEl.textContent = `compile failed: ${error?.message || String(error)}`;
    chainLogBoth(`Chain: compile failed (${error?.message || String(error)}); deploy unavailable.`);
    return null;
  }
}
async function ensureChainWallet() {
  if (connectedWallet?.api) return connectedWallet;
  const wallets = discoverWallets(globalThis.cardano);
  if (!wallets.length) throw new Error("no CIP-30 wallet found (window.cardano). Install/connect a wallet extension first (Chain > Connect Wallet...).");
  connectedWallet = await connectWalletSession(wallets[0]);
  syncWalletStatus();
  renderWalletList();
  return connectedWallet;
}
async function signAndSubmitBuilt(builtTxHex, actionLabel) {
  const network = chainNetworkName();
  const wallet = await ensureChainWallet();
  const result = await signAndSubmitWithKalxas({
    api: wallet.api, txCborHex: builtTxHex, network,
    confirm: message => globalThis.confirm(message),
    submitViaWallet: chainTransport() === "wallet",
  });
  if (!result.ok) {
    const text = `Chain: ${actionLabel} not submitted on ${network}: ${result.error || "submission failed"}`;
    chainLogBoth(text);
    return { ok: false, text, result };
  }
  const explorer = result.txId ? ` https://kalxas.dev/${network}/tx/${result.txId}` : "";
  const text = `Chain: ${actionLabel} submitted via ${result.via} on ${network} (tx ${result.txId || "?"}).${explorer}`;
  chainLogBoth(text);
  return { ok: true, text, txId: result.txId || null, result };
}
function parseUtxoRef(text, what) {
  const m = /^([0-9a-fA-F]{64})#(\d+)$/.exec(String(text || "").trim());
  if (!m) throw new Error(`${what} must look like <64-hex txHash>#<index>`);
  return { txHash: m[1].toLowerCase(), index: Number(m[2]) };
}
async function chainDeployLock() {
  try {
    const compiled = chainCompiled || await refreshChainCompile();
    if (!compiled) return { ok: false, text: "Chain: compile the active buffer first (Deploy tab); no flatHex available." };
    const wallet = await ensureChainWallet();
    const lockLovelace = BigInt(document.querySelector("#chain-lock-lovelace")?.value || "2000000");
    const datumSpec = document.querySelector("#chain-datum")?.value || "unit";
    const inlineDatum = document.querySelector("#chain-inline-datum")?.checked !== false;
    const datumHex = contractBytesToHex(plutusDataFromSpec(datumSpec));
    const ent = enterpriseScriptAddress(compiled.flatHex, chainNetworkName());
    const built = await buildLockTxForWallet(wallet.api, {
      scriptAddress: ent.address, lockLovelace,
      datumHex: inlineDatum ? datumHex : null, inlineDatum,
    });
    walletLog(`Chain: lock tx built (fee ${built.fee} lovelace, predicted tx ${built.txHash}); signing…`);
    const submitted = await signAndSubmitBuilt(built.txHex, "Deploy (Lock ADA at script)");
    if (submitted.ok) {
      rememberDeployed({
        txHash: submitted.txId || built.txHash, index: 0, lovelace: String(lockLovelace),
        datumHex, scriptHash: compiled.scriptHash, network: chainNetworkName(), kind: "lock",
      });
    }
    return submitted;
  } catch (error) {
    const text = `Chain: Deploy (Lock ADA) failed: ${error?.message || String(error)}`;
    chainLogBoth(text);
    return { ok: false, text };
  }
}
async function chainDeployRef() {
  try {
    const compiled = chainCompiled || await refreshChainCompile();
    if (!compiled) return { ok: false, text: "Chain: compile the active buffer first (Deploy tab); no flatHex available." };
    const wallet = await ensureChainWallet();
    const built = await buildRefScriptTxForWallet(wallet.api, { flatHex: compiled.flatHex });
    walletLog(`Chain: ref-script tx built (fee ${built.fee} lovelace incl. ref fee ${built.refFee}, predicted tx ${built.txHash}); signing…`);
    const submitted = await signAndSubmitBuilt(built.txHex, "Publish Ref Script (CIP-33)");
    if (submitted.ok) {
      rememberDeployed({
        txHash: submitted.txId || built.refTxHash, index: built.refIndex, lovelace: "0",
        datumHex: null, scriptHash: compiled.scriptHash, network: chainNetworkName(), kind: "ref",
      });
    }
    return submitted;
  } catch (error) {
    const text = `Chain: Publish Ref Script failed: ${error?.message || String(error)}`;
    chainLogBoth(text);
    return { ok: false, text };
  }
}
async function chainTestCek() {
  const verdictEl = document.querySelector("#chain-cek-verdict");
  try {
    const compiled = chainCompiled || await refreshChainCompile();
    const bridge = toolHost?.engineBridge;
    if (!bridge) throw new Error("live CABOL engine unavailable (bridge missing)");
    const source = compiled?.source || activeChainSource().source;
    if (!source) throw new Error("no active contract source to evaluate");
    const datumHex = contractBytesToHex(plutusDataFromSpec(document.querySelector("#chain-spend-datum")?.value || "unit"));
    const redeemerHex = contractBytesToHex(plutusDataFromSpec(document.querySelector("#chain-redeemer")?.value || "unit"));
    const ev = await bridge.eval(activeLang === "c" ? "cabol" : activeLang, source, { datum: datumHex, redeemer: redeemerHex });
    if (!ev || ev.ok === false) throw new Error(ev?.error?.message || ev?.diagnostics?.[0]?.message || "CEK eval failed");
    const verdict = String(ev.verdict || "").toLowerCase();
    const cpu = Number(ev.cpu) || 0, mem = Number(ev.mem) || 0;
    chainCek = { mem, cpu, verdict, trace: ev.trace ?? null };
    const label = verdict === "accept" ? "ACCEPT" : verdict === "reject" ? "REJECT" : verdict.toUpperCase() || "UNKNOWN";
    const text = `CEK ${label} — cpu=${cpu} mem=${mem}${ev.trace ? ` trace=${String(ev.trace).slice(0, 300)}` : ""}`;
    if (verdictEl) verdictEl.textContent = text;
    chainLogBoth(`Chain: Test Local CEK ${label} (cpu ${cpu}, mem ${mem}).`);
    return { ok: verdict === "accept", text, cpu, mem, verdict };
  } catch (error) {
    const text = `CEK error: ${error?.message || String(error)}`;
    if (verdictEl) verdictEl.textContent = text;
    chainLogBoth(`Chain: Test Local CEK failed: ${error?.message || String(error)}`);
    return { ok: false, text };
  }
}
async function chainSpend() {
  try {
    const compiled = chainCompiled || await refreshChainCompile();
    const wallet = await ensureChainWallet();
    const scriptRef = parseUtxoRef(document.querySelector("#chain-script-utxo")?.value, "Script UTxO");
    const lovelace = BigInt(document.querySelector("#chain-script-lovelace")?.value || "0");
    const datumHex = contractBytesToHex(plutusDataFromSpec(document.querySelector("#chain-spend-datum")?.value || "unit"));
    const redeemerHex = contractBytesToHex(plutusDataFromSpec(document.querySelector("#chain-redeemer")?.value || "unit"));
    const useRef = document.querySelector("#chain-use-ref")?.checked === true;
    let refInput = null;
    if (useRef) refInput = parseUtxoRef(document.querySelector("#chain-ref-utxo")?.value, "Ref script UTxO");
    else if (!compiled) throw new Error("compile the active buffer first (needed for the inline Plutus V3 witness), or tick the CIP-33 reference-input box");
    const justTested = chainCek && (chainCek.mem > 0 || chainCek.cpu > 0);
    const exUnits = justTested
      ? { mem: BigInt(Math.ceil(chainCek.mem * 1.25)) || 200000n, cpu: BigInt(Math.ceil(chainCek.cpu * 1.25)) || 10000000n }
      : { mem: 200000n, cpu: 10000000n };
    const dest = document.querySelector("#chain-destination")?.value?.trim() || null;
    const built = await buildSpendScriptTxForWallet(wallet.api, {
      scriptUtxo: { ...scriptRef, lovelace, datumHex },
      flatHex: useRef ? null : compiled.flatHex, refInput,
      redeemerHex, exUnits, datumHex, destinationAddress: dest,
    });
    walletLog(`Chain: spend tx built (fee ${built.fee} lovelace, script_data_hash ${built.scriptDataHash}, predicted tx ${built.txHash}); signing…`);
    return await signAndSubmitBuilt(built.txHex, "Interact (Spend On-Chain)");
  } catch (error) {
    const text = `Chain: Spend On-Chain failed: ${error?.message || String(error)}`;
    chainLogBoth(text);
    return { ok: false, text };
  }
}
async function handleChainVerb(verb) {
  if (verb === "chain-status") {
    return { ok: true, text: walletStatusText(connectedWallet) };
  }
  if (verb === "chain-disconnect") {
    return disconnectWallet();
  }
  if (verb === "chain-connect") {
    openWalletModal("connect");
    return await new Promise(resolve => { walletWaiter = { verb, resolve }; });
  }
  if (verb === "chain-submit") {
    openWalletModal("submit");
    return await new Promise(resolve => { walletWaiter = { verb, resolve }; });
  }
  if (verb === "chain-deploy") {
    openWalletModal("deploy");
    return await new Promise(resolve => { walletWaiter = { verb, resolve }; });
  }
  if (verb === "chain-interact") {
    openWalletModal("interact");
    return await new Promise(resolve => { walletWaiter = { verb, resolve }; });
  }
  return { ok: false, text: `Chain: unsupported wallet request ${verb}` };
}
walletPanel?.addEventListener("keydown", event => {
  if (event.key === "Escape") {
    event.preventDefault();
    event.stopPropagation();
    closeWalletModal();
  }
});
// Esc anywhere while the modal is open closes it (focus may have moved
// to <body> after the wallet list re-renders on connect).
window.addEventListener("keydown", event => {
  if (!walletPanel || walletPanel.hidden || event.key !== "Escape" || event.isComposing) return;
  event.preventDefault();
  event.stopPropagation();
  closeWalletModal();
}, true);
document.querySelector("#wallet-close")?.addEventListener("click", () => closeWalletModal());
document.querySelector("#wallet-disconnect")?.addEventListener("click", () => { disconnectWallet(); });
document.querySelector("#kalxas-submit")?.addEventListener("click", () => {
  void (async () => {
    const result = await submitWalletTx();
    resolveWalletWaiter("chain-submit", result);
  })();
});
walletPanel?.querySelectorAll("[data-chain-tab]").forEach(btn => {
  btn.addEventListener("click", () => {
    setChainTab(btn.dataset.chainTab);
    const title = document.querySelector("#wallet-title");
    if (title) title.textContent = CHAIN_TITLES[btn.dataset.chainTab] || CHAIN_TITLES.wallet;
    if (btn.dataset.chainTab === "deploy" || btn.dataset.chainTab === "interact") void refreshChainCompile();
  });
});
document.querySelector("#kalxas-network")?.addEventListener("change", () => {
  if (chainCompiled) {
    const ent = enterpriseScriptAddress(chainCompiled.flatHex, chainNetworkName());
    const addrEl = document.querySelector("#chain-script-address");
    if (addrEl) addrEl.textContent = ent.address;
    prefillInteractFromDeployed();
  }
});
document.querySelector("#chain-compile")?.addEventListener("click", () => { void refreshChainCompile(); });
document.querySelector("#chain-copy-plutus")?.addEventListener("click", () => {
  void (async () => {
    const compiled = chainCompiled || await refreshChainCompile();
    if (!compiled) { walletLog("Chain: compile first — no .plutus to copy."); return; }
    const text = JSON.stringify(plutusScriptTextEnvelope(compiled.flatHex), null, 2);
    try { await navigator.clipboard.writeText(text); walletLog("Chain: .plutus TextEnvelope copied to clipboard."); }
    catch { walletLog(`Chain: clipboard unavailable; .plutus: ${text.slice(0, 200)}…`); }
  })();
});
document.querySelector("#chain-download-plutus")?.addEventListener("click", () => {
  void (async () => {
    const compiled = chainCompiled || await refreshChainCompile();
    if (!compiled) { walletLog("Chain: compile first — no .plutus to download."); return; }
    const text = JSON.stringify(plutusScriptTextEnvelope(compiled.flatHex), null, 2);
    downloadBlob("contract.plutus", new TextEncoder().encode(text), "application/json");
    walletLog(`Chain: downloaded contract.plutus (script hash ${compiled.scriptHash}).`);
  })();
});
document.querySelector("#chain-lock-deploy")?.addEventListener("click", () => {
  void (async () => { const r = await chainDeployLock(); resolveWalletWaiter("chain-deploy", r); })();
});
document.querySelector("#chain-ref-deploy")?.addEventListener("click", () => {
  void (async () => { const r = await chainDeployRef(); resolveWalletWaiter("chain-deploy", r); })();
});
document.querySelector("#chain-test-cek")?.addEventListener("click", () => { void chainTestCek(); });
document.querySelector("#chain-spend")?.addEventListener("click", () => {
  void (async () => { const r = await chainSpend(); resolveWalletWaiter("chain-interact", r); })();
});
document.querySelector("#kalxas-tx-file")?.addEventListener("change", event => {
  void (async () => {
    const file = event.target.files?.[0];
    event.target.value = "";
    if (!file) return;
    try {
      if (file.size > 512 * 1024) throw new Error("kalxas submit: transaction file exceeds size bound");
      const bytes = new Uint8Array(await file.arrayBuffer());
      let text = null;
      try { text = new TextDecoder("utf-8", { fatal: true }).decode(bytes); } catch { text = null; }
      const hex = text !== null && (/^\s*\{/.test(text) || /^[0-9a-fA-F\s]+$/.test(text.trim()))
        ? extractTxHex(text)
        : txHexFromBytes(bytes);
      const area = document.querySelector("#kalxas-tx");
      if (area) area.value = hex;
      walletLog(`Loaded ${file.name} (${hex.length / 2} bytes CBOR).`);
    } catch (error) {
      walletLog(`Chain: ${error?.message || String(error)}`);
    }
  })();
});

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

exposeTestProbe();
handleHashRoute();
void start();
