// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
//
// Live bridge to the unified 5-language CABOL browser engine
// (`cabol_browser_worker.bc.js`, CABOL v0.5.0 Lane C): ping / compile /
// check / eval / test / dapStep over a Web Worker in the browser, or
// over an injected `globalThis.CabolWasmEngine` adapter in Node/tests.
// When neither is reachable the bridge reports unavailable (bounded
// timeout, never a hang) so callers fall back to the Phase A model.

const DEFAULT_TIMEOUT_MS = 10000;
const DEFAULT_WORKER_TIMEOUT_MS = 8000;

function parseResponse(data) {
  if (typeof data === "string") {
    try { return JSON.parse(data); } catch { return null; }
  }
  return data && typeof data === "object" ? data : null;
}

function engineUsable(engine) {
  if (!engine || typeof engine !== "object") return false;
  return typeof engine.dispatch === "function" ||
    typeof engine.compile === "function" || typeof engine.check === "function" ||
    typeof engine.eval === "function" || typeof engine.test === "function" ||
    typeof engine.dapStep === "function" || typeof engine.request === "function";
}

export function defaultWorkerUrl(globalObject = globalThis) {
  try {
    const override = globalObject?.CABOL_ENGINE_URL ||
      new URLSearchParams(globalObject?.location?.search || "").get("engine");
    if (override) return String(override);
  } catch { /* Malformed location must not break the fallback path. */ }
  try { return new URL("./cabol_browser_worker.bc.js", import.meta.url).href; }
  catch { return "./cabol_browser_worker.bc.js"; }
}

export class CabolEngineBridge {
  constructor({
    engine = null, worker = null, workerUrl = null, timeoutMs = DEFAULT_TIMEOUT_MS,
    pingTimeoutMs = DEFAULT_WORKER_TIMEOUT_MS, WorkerCtor = null,
    globalObject = globalThis, onStatus = null, enabled = true,
  } = {}) {
    this.engine = engine;
    this.worker = worker;
    this.workerUrl = workerUrl ? String(workerUrl) : null;
    this.timeoutMs = timeoutMs;
    this.pingTimeoutMs = pingTimeoutMs;
    this.WorkerCtor = WorkerCtor;
    this.globalObject = globalObject;
    this.onStatus = typeof onStatus === "function" ? onStatus : null;
    this.enabled = enabled !== false;
    this.available = null; // null = untested, true/false after probe
    this.lastError = null;
    this._nextId = 1;
    this._pending = new Map();
    this._initPromise = null;
    this._mode = null; // "direct" | "worker" | "unavailable"
    if (this.worker && typeof this.worker.postMessage === "function") this._mode = "worker";
    else if (engineUsable(this.engine)) this._mode = "direct";
    else if (engineUsable(globalObject?.CabolWasmEngine)) {
      this.engine = globalObject.CabolWasmEngine; this._mode = "direct";
    }
  }

  _note(message) {
    if (this.onStatus) { try { this.onStatus(message); } catch { /* status sinks are best-effort */ } }
  }

  _markUnavailable(reason) {
    this.available = false; this._mode = "unavailable"; this.lastError = reason;
    this._note(`live CABOL engine unavailable (${reason}); using prototype model`);
    for (const pending of this._pending.values()) pending.reject(new Error(reason));
    this._pending.clear();
  }

  isAvailable() { return this.available === true; }

  // Resolve (once) to a usable transport. Returns true when live calls can
  // be attempted; false means the caller must use the Phase A fallback.
  async ensure() {
    if (!this.enabled) { this.available = false; this._mode = "unavailable"; return false; }
    if (this.available !== null) return this.available;
    if (this._initPromise) return this._initPromise;
    this._initPromise = this._ensure().catch(error => {
      this._markUnavailable(error?.message || String(error)); return false;
    });
    return this._initPromise;
  }

  async _ensure() {
    if (this._mode === "direct") { this.available = true; return true; }
    if (!this.worker) {
      const WorkerCtor = this.WorkerCtor ||
        (typeof this.globalObject?.Worker === "function" ? this.globalObject.Worker : null);
      if (!WorkerCtor) { this._markUnavailable("no Worker or injected engine"); return false; }
      try { this.worker = new WorkerCtor(this.workerUrl || defaultWorkerUrl(this.globalObject)); }
      catch (error) { this._markUnavailable(error?.message || "Worker construction failed"); return false; }
      this._mode = "worker";
    }
    this._attachWorker();
    const ping = await this._workerRequest("ping", {}, this.pingTimeoutMs).catch(error => {
      this._markUnavailable(error?.message || "ping failed"); return null;
    });
    if (ping && ping.ok) { this.available = true; return true; }
    if (this.available === false) return false;
    this._markUnavailable(ping ? "ping not ok" : "ping timed out");
    return false;
  }

  _attachWorker() {
    const worker = this.worker;
    if (!worker || worker.__cabolBridgeAttached) return;
    worker.__cabolBridgeAttached = true;
    const onMessage = event => {
      const response = parseResponse(event?.data ?? event);
      if (!response) return;
      const id = response.id;
      const pending = id != null ? this._pending.get(id) : null;
      if (!pending) { // Uncorrelated replies settle the oldest request.
        const first = this._pending.entries().next().value;
        if (!first) return;
        this._settle(first[0], response); return;
      }
      this._settle(id, response);
    };
    const onError = event => {
      this._markUnavailable(event?.message || "worker error");
    };
    if (typeof worker.addEventListener === "function") {
      worker.addEventListener("message", onMessage);
      worker.addEventListener("error", onError);
    } else {
      worker.onmessage = onMessage; worker.onerror = onError;
    }
  }

  _settle(id, response) {
    const pending = this._pending.get(id);
    if (!pending) return;
    this._pending.delete(id);
    clearTimeout(pending.timer);
    pending.resolve(response);
  }

  _workerRequest(method, params, timeoutMs) {
    const worker = this.worker;
    if (!worker || typeof worker.postMessage !== "function") {
      return Promise.reject(new Error("no worker"));
    }
    this._attachWorker();
    const id = this._nextId++;
    return new Promise((resolve, reject) => {
      const timer = setTimeout(() => {
        this._pending.delete(id);
        reject(new Error(`${method} timed out after ${timeoutMs} ms`));
      }, timeoutMs);
      this._pending.set(id, { resolve, reject, timer });
      try { worker.postMessage(JSON.stringify({ id, method, params })); }
      catch (error) { clearTimeout(timer); this._pending.delete(id); reject(error); }
    });
  }

  // One RPC. Returns the engine response object, or null when the live
  // engine is unavailable (caller falls back). `{ok:false,...}` responses
  // from a reachable engine are returned, not treated as unavailable.
  async request(method, params = {}) {
    if (!(await this.ensure())) return null;
    try {
      const response = this._mode === "direct"
        ? await this._directRequest(method, params)
        : await this._workerRequest(method, params, this.timeoutMs);
      return parseResponse(response);
    } catch (error) {
      this._markUnavailable(error?.message || String(error));
      return null;
    }
  }

  async _directRequest(method, params) {
    const engine = this.engine || this.globalObject?.CabolWasmEngine;
    if (!engineUsable(engine)) throw new Error("no injected engine");
    if (method === "dapStep" && typeof engine.dapStep === "function") return engine.dapStep(params);
    if (typeof engine[method] === "function" && method !== "ping") {
      return engine[method](params.lang, params.source, params);
    }
    if (typeof engine.request === "function") return engine.request(method, params);
    if (typeof engine.dispatch === "function") {
      return engine.dispatch(JSON.stringify({ id: this._nextId++, method, params }));
    }
    if (method === "ping" && typeof engine.ping === "function") return engine.ping();
    throw new Error(`engine does not support ${method}`);
  }

  async ping() { return this.request("ping", {}); }
  async compile(lang, source, opts = {}) {
    return this.request("compile", { lang, source, ...opts });
  }
  async check(lang, source, opts = {}) {
    return this.request("check", { lang, source, ...opts });
  }
  async eval(lang, source, opts = {}) {
    return this.request("eval", { lang, source, ...opts });
  }
  async test(lang, source, opts = {}) {
    return this.request("test", { lang, source, ...opts });
  }
  async dapStep(params = {}) { return this.request("dapStep", params); }
}

export function createCabolEngineBridge(options = {}) { return new CabolEngineBridge(options); }
