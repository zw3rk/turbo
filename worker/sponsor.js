// SPDX-License-Identifier: Apache-2.0
/* Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
//
// BEAN-sponsored preprod/preview relayer: SponsorLedger (16-lane UTxO
// allocator + per-user/global daily quotas, usable as a SQLite Durable
// Object or plain in-memory core for `node --test`) and the
// /api/sponsor/* endpoints. MAINNET IS HARD-REJECTED (403) everywhere;
// no mainnet key material ever exists on the Worker.

import {
  getSession, checkMutatingRequest, jsonResponse, readJsonBody,
  accountAgeDays, SPONSOR_MIN_ACCOUNT_AGE_DAYS, randomHex,
} from "./crypto.js";
import {
  sponsorNetwork, assertScriptSize, assertExUnits, hexToBytes, bytesToHex,
  buildDeployRefTx, buildLockTx, buildSpendTx, estimateDeployFee,
  estimateLockFee, estimateSpendFee, signerFromSeed, deriveEnterprise,
  LOCK_LOVELACE, MAX_SCRIPT_BYTES,
} from "./tx_builder.js";

export const LANE_COUNT = 16;
export const LEASE_MS = 60000;
export const COOLDOWN_MS = 15000;
export const DAILY_USER_LOVELACE_CAP = 5000000n;
export const DAILY_USER_TX_CAP = 15;
export const DAILY_GLOBAL_LOVELACE_CAP = 250000000n;

export class SponsorError extends Error {
  constructor(message, status = 400, code = null, details = {}) {
    super(message);
    this.status = status;
    this.code = code;
    this.details = details;
  }
}
const dayOf = ms => new Date(ms).toISOString().slice(0, 10);
function emptyState() {
  return { version: 1, lanes: { preprod: [], preview: [] }, users: {}, global: {}, leases: {} };
}
function normalizeStorage(storage) {
  if (!storage) return null;
  return {
    get: async k => (typeof storage.get === "function" ? await storage.get(k) : null),
    set: async (k, v) => {
      if (typeof storage.put === "function") return storage.put(k, v);
      if (typeof storage.set === "function") return storage.set(k, v);
      throw new Error("sponsor: unsupported ledger storage");
    },
  };
}

export class SponsorLedger {
  constructor({ storage = null, now = () => Date.now(), allowlistIds = "" } = {}) {
    this.store = normalizeStorage(storage);
    this.now = now;
    this.allowlist = new Set(String(allowlistIds || "").split(",").map(s => s.trim()).filter(Boolean));
    this.state = null;
  }
  async _load() {
    if (this.state) return this.state;
    if (this.store) {
      const saved = await this.store.get("sponsor-ledger:v1");
      this.state = saved && typeof saved === "object" ? { ...emptyState(), ...saved } : emptyState();
    } else this.state = emptyState();
    return this.state;
  }
  async _persist() {
    if (this.store) await this.store.set("sponsor-ledger:v1", this.state);
  }
  _user(state, githubUserId, nowMs) {
    const day = dayOf(nowMs);
    const key = String(githubUserId);
    let u = state.users[key];
    if (!u || u.day !== day) {
      u = { day, spentLovelace: "0", txCount: 0, lastTxAt: 0 };
      state.users[key] = u;
    }
    return u;
  }
  _global(state, network, nowMs) {
    const day = dayOf(nowMs);
    let g = state.global[network];
    if (!g || g.day !== day) {
      g = { day, spentLovelace: "0" };
      state.global[network] = g;
    }
    return g;
  }
  _sweep(state, nowMs) {
    for (const [leaseId, lease] of Object.entries(state.leases)) {
      if (lease.expiresAt <= nowMs) {
        for (const laneId of lease.laneIds) {
          const lane = (state.lanes[lease.network] || []).find(l => l.laneId === laneId);
          if (lane && lane.leaseId === leaseId) { lane.leaseId = null; lane.leasedBy = null; lane.leaseExpiresAt = 0; }
        }
        delete state.leases[leaseId];
      }
    }
  }
  eligibilityFor(githubUserId, accountCreatedAt, nowMs = this.now()) {
    const age = accountAgeDays(accountCreatedAt, nowMs);
    const allowlisted = this.allowlist.has(String(githubUserId));
    return { eligible: allowlisted || age >= SPONSOR_MIN_ACCOUNT_AGE_DAYS, accountAgeDays: age, allowlisted };
  }
  async seedLanes(network, lanes) {
    const net = sponsorNetwork(network);
    if (!Array.isArray(lanes) || lanes.length === 0) throw new SponsorError("seedLanes requires a non-empty lane array", 400);
    if (lanes.length > LANE_COUNT) throw new SponsorError(`at most ${LANE_COUNT} lanes per network`, 400);
    const state = await this._load();
    state.lanes[net.name] = lanes.slice(0, LANE_COUNT).map((l, i) => ({
      laneId: i, network: net.name,
      txHash: l.txHash || null, index: Number(l.index ?? 0),
      lovelace: Number(l.lovelace ?? 0),
      leaseId: null, leasedBy: null, leaseExpiresAt: 0,
    }));
    await this._persist();
    return this.statusLanes(net.name, state);
  }
  statusLanes(network, state) {
    const lanes = state.lanes[network] || [];
    return {
      lanesTotal: lanes.length,
      lanesAvailable: lanes.filter(l => l.txHash && !l.leaseId).length,
      laneCount: LANE_COUNT,
    };
  }
  _statusView(state, { network, githubUserId, accountCreatedAt }, nowMs) {
    const user = this._user(state, githubUserId, nowMs);
    const spent = BigInt(user.spentLovelace || "0");
    const globalSpent = BigInt(this._global(state, network, nowMs).spentLovelace || "0");
    const elig = this.eligibilityFor(githubUserId, accountCreatedAt, nowMs);
    const cooldownRemaining = user.lastTxAt ? Math.max(0, Math.ceil((user.lastTxAt + COOLDOWN_MS - nowMs) / 1000)) : 0;
    return {
      network,
      eligible: elig.eligible,
      accountAgeDays: elig.accountAgeDays,
      allowlisted: elig.allowlisted,
      minAccountAgeDays: SPONSOR_MIN_ACCOUNT_AGE_DAYS,
      spentLovelaceToday: Number(spent),
      remainingLovelace: Number(DAILY_USER_LOVELACE_CAP - spent),
      remainingAda: Number(DAILY_USER_LOVELACE_CAP - spent) / 1e6,
      dailyLovelaceCap: Number(DAILY_USER_LOVELACE_CAP),
      txsUsedToday: user.txCount,
      txsRemaining: Math.max(0, DAILY_USER_TX_CAP - user.txCount),
      dailyTxCap: DAILY_USER_TX_CAP,
      cooldownSecondsRemaining: cooldownRemaining,
      cooldownSeconds: COOLDOWN_MS / 1000,
      globalSpentLovelaceToday: Number(globalSpent),
      globalRemainingLovelace: Number(DAILY_GLOBAL_LOVELACE_CAP - globalSpent),
      ...this.statusLanes(network, state),
      ready: this.statusLanes(network, state).lanesAvailable > 0,
    };
  }
  async status(args) {
    const net = sponsorNetwork(args.network);
    const state = await this._load();
    const nowMs = this.now();
    this._sweep(state, nowMs);
    const view = this._statusView(state, { ...args, network: net.name }, nowMs);
    await this._persist();
    return view;
  }
  async acquire({ network, githubUserId, accountCreatedAt, feeEstimateLovelace = 0, leaseCount = 1 }) {
    const net = sponsorNetwork(network);
    const state = await this._load();
    const nowMs = this.now();
    this._sweep(state, nowMs);
    const elig = this.eligibilityFor(githubUserId, accountCreatedAt, nowMs);
    if (!elig.eligible) {
      throw new SponsorError(`GitHub account age ${elig.accountAgeDays}d is below the ${SPONSOR_MIN_ACCOUNT_AGE_DAYS}d sponsor minimum`, 403, "SYBIL_GATE", { accountAgeDays: elig.accountAgeDays });
    }
    const user = this._user(state, githubUserId, nowMs);
    if (user.lastTxAt && nowMs - user.lastTxAt < COOLDOWN_MS) {
      const retry = Math.ceil((user.lastTxAt + COOLDOWN_MS - nowMs) / 1000);
      throw new SponsorError("sponsor cooldown: wait between sponsored transactions", 429, "COOLDOWN", { retryAfterSeconds: retry });
    }
    if (user.txCount >= DAILY_USER_TX_CAP) throw new SponsorError("daily sponsored transaction cap reached (15/day)", 429, "DAILY_TX_CAP");
    const estimate = BigInt(Math.max(0, Math.floor(Number(feeEstimateLovelace) || 0)));
    if (BigInt(user.spentLovelace || "0") + estimate > DAILY_USER_LOVELACE_CAP) {
      throw new SponsorError("daily sponsored spend cap reached (5 tADA/day)", 429, "DAILY_SPEND_CAP");
    }
    const global = this._global(state, net.name, nowMs);
    if (BigInt(global.spentLovelace || "0") + estimate > DAILY_GLOBAL_LOVELACE_CAP) {
      throw new SponsorError("global daily sponsor budget exhausted (250 tADA/day)", 503, "GLOBAL_CAP");
    }
    const free = (state.lanes[net.name] || []).filter(l => l.txHash && !l.leaseId);
    if (free.length < leaseCount) throw new SponsorError("no sponsor lane available right now", 503, "NO_LANE", { lanesAvailable: free.length });
    const leaseId = randomHex(16);
    const expiresAt = nowMs + LEASE_MS;
    const leased = free.slice(0, leaseCount);
    for (const lane of leased) { lane.leaseId = leaseId; lane.leasedBy = String(githubUserId); lane.leaseExpiresAt = expiresAt; }
    state.leases[leaseId] = { leaseId, network: net.name, githubUserId: String(githubUserId), laneIds: leased.map(l => l.laneId), expiresAt, createdAt: nowMs };
    await this._persist();
    return {
      leaseId, network: net.name, expiresAt,
      lanes: leased.map(l => ({ laneId: l.laneId, network: l.network, txHash: l.txHash, index: l.index, lovelace: l.lovelace })),
    };
  }
  async commit(leaseId, { feeLovelace = 0, txHash = null, replacements = [] } = {}) {
    const state = await this._load();
    const nowMs = this.now();
    const lease = state.leases[leaseId];
    if (!lease) throw new SponsorError("unknown or expired sponsor lease", 409, "LEASE_NOT_FOUND");
    if (lease.expiresAt <= nowMs) {
      this._sweep(state, nowMs);
      await this._persist();
      throw new SponsorError("sponsor lease expired before commit", 409, "LEASE_EXPIRED");
    }
    const fee = BigInt(Math.max(0, Math.floor(Number(feeLovelace) || 0)));
    const user = this._user(state, lease.githubUserId, nowMs);
    user.spentLovelace = (BigInt(user.spentLovelace || "0") + fee).toString();
    user.txCount += 1;
    user.lastTxAt = nowMs;
    const global = this._global(state, lease.network, nowMs);
    global.spentLovelace = (BigInt(global.spentLovelace || "0") + fee).toString();
    const byLane = new Map((replacements || []).map(r => [Number(r.laneId), r]));
    for (const laneId of lease.laneIds) {
      const lane = (state.lanes[lease.network] || []).find(l => l.laneId === laneId);
      if (!lane) continue;
      lane.leaseId = null; lane.leasedBy = null; lane.leaseExpiresAt = 0;
      const rep = byLane.get(laneId);
      if (rep) {
        lane.txHash = rep.txHash || null;
        lane.index = Number(rep.index ?? 0);
        lane.lovelace = Number(rep.lovelace ?? lane.lovelace);
      } else {
        // No replacement UTxO was supplied (e.g. a spent collateral
        // lane): the lane stays unavailable until it is re-seeded or
        // a refill is recorded, never silently reused with a stale ref.
        lane.txHash = null;
      }
    }
    delete state.leases[leaseId];
    await this._persist();
    return {
      leaseId, network: lease.network, txHash, feeLovelace: Number(fee),
      status: this._statusView(state, { network: lease.network, githubUserId: lease.githubUserId, accountCreatedAt: undefined }, nowMs),
    };
  }
  async release(leaseId) {
    const state = await this._load();
    const lease = state.leases[leaseId];
    if (!lease) return { released: false };
    for (const laneId of lease.laneIds) {
      const lane = (state.lanes[lease.network] || []).find(l => l.laneId === laneId);
      if (lane && lane.leaseId === leaseId) { lane.leaseId = null; lane.leasedBy = null; lane.leaseExpiresAt = 0; }
    }
    delete state.leases[leaseId];
    await this._persist();
    return { released: true };
  }
  async sweep() {
    const state = await this._load();
    this._sweep(state, this.now());
    await this._persist();
  }
}

// ------------------------------------------------- Durable Object wrapper
// Cloudflare: one SponsorLedger instance (SQLite-backed DO storage via
// new_sqlite_classes). In `node --test` the same class runs against a
// fake {get,put} storage, which is exactly how it is tested.
export class SponsorLedgerDO {
  constructor(state, env = {}) {
    this.state = state;
    this.env = env;
    this.ledger = new SponsorLedger({
      storage: state?.storage || null,
      allowlistIds: env?.SPONSOR_ALLOWLIST_IDS || "",
    });
  }
  async fetch(request) {
    const url = new URL(request.url);
    const route = url.pathname.replace(/^\/api\/sponsor/, "") || "/";
    try {
      if (route === "/seed" && request.method === "POST") {
        const body = await readJsonBody(request) || {};
        return jsonResponse(await this.ledger.seedLanes(body.network, body.lanes));
      }
      if (route === "/status" && request.method === "GET") {
        return jsonResponse(await this.ledger.status({
          network: url.searchParams.get("network") || "preprod",
          githubUserId: url.searchParams.get("githubUserId") || "",
          accountCreatedAt: url.searchParams.get("accountCreatedAt") || "",
        }));
      }
      if (route === "/acquire" && request.method === "POST") {
        return jsonResponse(await this.ledger.acquire(await readJsonBody(request) || {}));
      }
      if (route === "/commit" && request.method === "POST") {
        const body = await readJsonBody(request) || {};
        return jsonResponse(await this.ledger.commit(body.leaseId, body));
      }
      if (route === "/release" && request.method === "POST") {
        const body = await readJsonBody(request) || {};
        return jsonResponse(await this.ledger.release(body.leaseId));
      }
      return jsonResponse({ error: "unknown ledger route" }, 404);
    } catch (e) {
      if (e instanceof SponsorError) return jsonResponse({ error: e.message, code: e.code, ...e.details }, e.status);
      if (e && typeof e.status === "number") return jsonResponse({ error: e.message, code: e.code || null }, e.status);
      return jsonResponse({ error: String(e?.message || e) }, 500);
    }
  }
}
export { SponsorLedgerDO as SponsorLedgerDurableObject };

// ------------------------------------------------------------ ledger access
function doStubLedger(env, sessionUser) {
  const ns = env.SPONSOR_LEDGER;
  if (!ns?.idFromName || !ns?.get) return null;
  const stubFor = async () => {
    const id = ns.idFromName("sponsor-ledger-v1");
    return ns.get(id);
  };
  const call = async (path, body, method = "POST") => {
    const stub = await stubFor();
    const res = await stub.fetch(`https://ledger${path}`, {
      method,
      ...(body ? { headers: { "content-type": "application/json" }, body: JSON.stringify(body) } : {}),
    });
    const data = await res.json().catch(() => ({}));
    if (!res.ok) throw new SponsorError(data.error || "ledger request failed", res.status, data.code || null, data);
    return data;
  };
  return {
    kind: "durableObject",
    status: async ({ network }) => call(`/status?network=${encodeURIComponent(network)}&githubUserId=${encodeURIComponent(sessionUser?.id ?? "")}&accountCreatedAt=${encodeURIComponent(sessionUser?.created_at || "")}`, null, "GET"),
    acquire: args => call("/acquire", args),
    commit: (leaseId, args) => call("/commit", { leaseId, ...args }),
    release: leaseId => call("/release", { leaseId }),
    seedLanes: (network, lanes) => call("/seed", { network, lanes }),
  };
}
let fallbackLedger = null;
function memoryLedger(env) {
  if (!fallbackLedger) {
    fallbackLedger = new SponsorLedger({ allowlistIds: env?.SPONSOR_ALLOWLIST_IDS || "" });
  }
  return fallbackLedger;
}
async function seedFromEnv(ledger, env) {
  for (const net of ["preprod", "preview"]) {
    const raw = env[`SPONSOR_LANES_${net.toUpperCase()}`];
    if (!raw) continue;
    try {
      const lanes = typeof raw === "string" ? JSON.parse(raw) : raw;
      const st = await ledger.status({ network: net, githubUserId: "__seed__", accountCreatedAt: "" }).catch(() => null);
      if (st && st.lanesTotal === 0 && Array.isArray(lanes) && lanes.length) await ledger.seedLanes(net, lanes);
    } catch { /* misconfigured lanes stay unready; status reports it */ }
  }
}
async function resolveLedger(env, deps, sessionUser) {
  if (deps.ledger) return deps.ledger;
  if (env._ledger) return env._ledger;
  const stub = doStubLedger(env, sessionUser);
  if (stub) { await seedFromEnv(stub, env); return stub; }
  const mem = memoryLedger(env);
  await seedFromEnv(mem, env);
  return mem;
}
function sponsorSeedHex(env, deps, network) {
  return (
    deps.seedHex ||
    env[`SPONSOR_SEED_${network.toUpperCase()}`] ||
    env.SPONSOR_SEED_TESTNET ||
    env._sponsorSeedHex ||
    ""
  );
}
function submitUrlFor(env, deps, network) {
  return deps.submitUrl || env._submitUrl || env[`${network.toUpperCase()}_SUBMIT_URL`] ||
    `https://${network}.kalxas.rest/api/v0/tx/submit`;
}
function evalUrlFor(env, deps, network) {
  if (deps.evalUrl || env._evalUrl || env[`${network.toUpperCase()}_EVAL_URL`]) {
    return deps.evalUrl || env._evalUrl || env[`${network.toUpperCase()}_EVAL_URL`];
  }
  return submitUrlFor(env, deps, network).replace(/\/tx\/submit$/, "/tx/eval");
}
function parseOutRef(ref) {
  const m = /^([0-9a-fA-F]{64})#(\d+)$/.exec(String(ref || ""));
  if (!m) throw new SponsorError(`invalid outref ${JSON.stringify(String(ref))} (expected <txHash>#<index>)`, 400);
  return { txHash: m[1].toLowerCase(), index: Number(m[2]) };
}
async function callEval({ txBytes, network, env, deps, fetchFn }) {
  const evalFn = deps.evalFn || env._evalFn;
  let result;
  if (evalFn) {
    result = await evalFn({ txHex: bytesToHex(txBytes), txBytes, network });
  } else {
    const url = evalUrlFor(env, deps, network);
    let res;
    try {
      res = await fetchFn(url, { method: "POST", headers: { "content-type": "application/cbor" }, body: txBytes });
    } catch (e) {
      throw new SponsorError(`sponsor pre-eval unavailable (${e?.message || e}); refusing to spend tADA`, 502, "EVAL_UNAVAILABLE");
    }
    const text = await res.text().catch(() => "");
    if (!res.ok) throw new SponsorError(`sponsor pre-eval rejected the transaction (HTTP ${res.status})`, 422, "PLUTUS_EVAL_FAILED", { trace: text.slice(0, 2000) });
    try { result = JSON.parse(text); } catch { result = { ok: true }; }
  }
  const trace = result?.trace || result?.error || result?.["error"] || null;
  if (result && (result.ok === false || trace)) {
    throw new SponsorError("Plutus evaluation failed before signing; no tADA was spent", 422, "PLUTUS_EVAL_FAILED", { trace: typeof trace === "string" ? trace : JSON.stringify(trace) });
  }
  const units = result?.exUnits || result?.ExUnits || null;
  if (units) assertExUnits(units);
  return result;
}
async function submitTx({ txBytes, network, env, deps, fetchFn }) {
  const submitFn = deps.submitFn || env._submitFn;
  if (submitFn) return submitFn({ txBytes, network });
  const url = submitUrlFor(env, deps, network);
  let res;
  try {
    res = await fetchFn(url, { method: "POST", headers: { "content-type": "application/cbor" }, body: txBytes });
  } catch (e) {
    throw new SponsorError(`sponsor submit request failed (${e?.message || e}); nothing was submitted`, 502, "SUBMIT_FAILED");
  }
  if (!res.ok) {
    const snippet = (await res.text().catch(() => "")).slice(0, 500);
    throw new SponsorError(`sponsor submit endpoint returned HTTP ${res.status}${snippet ? `: ${snippet}` : ""}`, 502, "SUBMIT_FAILED");
  }
  return res;
}
function sponsorErrorResponse(e) {
  if (e instanceof SponsorError) return jsonResponse({ error: e.message, code: e.code, ...e.details }, e.status);
  if (e && typeof e.status === "number") return jsonResponse({ error: e.message, code: e.code || null }, e.status);
  return jsonResponse({ error: String(e?.message || e) }, 500);
}
async function requireSponsorSession(request, env) {
  const session = await getSession(request, env);
  if (!session?.user?.id) return null;
  return session;
}
async function quotaSnapshot(ledger, network, session) {
  try {
    return await ledger.status({ network, githubUserId: session.user.id, accountCreatedAt: session.user.created_at || "" });
  } catch { return null; }
}
function replacementFor(lane, outRef, lovelace) {
  if (!outRef) return null;
  const { txHash, index } = parseOutRef(outRef);
  return { laneId: lane.laneId, txHash, index, lovelace };
}
async function runSponsored(request, env, deps, action) {
  const body = await readJsonBody(request);
  if (!body || typeof body !== "object") return jsonResponse({ error: "JSON body is required" }, 400);
  // Hard network lock first: mainnet is 403 on every sponsor endpoint.
  let network;
  try { network = sponsorNetwork(body.network || "preprod").name; }
  catch (e) { return sponsorErrorResponse(e); }
  const guard = checkMutatingRequest(request, env);
  if (guard) return guard;
  const session = await requireSponsorSession(request, env);
  if (!session) return jsonResponse({ error: "unauthorized", detail: "GitHub login is required for sponsored transactions." }, 401);
  const seedHex = sponsorSeedHex(env, deps, network);
  if (!seedHex || !/^[0-9a-fA-F]{64}$/.test(String(seedHex).trim())) {
    return jsonResponse({
      error: "sponsor_not_configured", code: "SPONSOR_NOT_CONFIGURED", network,
      detail: `BEAN sponsor relayer is not configured for ${network} yet (missing sponsor seed/lanes on the Worker). No tADA was spent.`,
    }, 503);
  }
  const ledger = await resolveLedger(env, deps, session.user);
  const fetchFn = deps.fetchFn || env._fetchFn || fetch;
  const signerFn = deps.signerFn || env._signerFn || (async () => signerFromSeed(hexToBytes(String(seedHex).trim())));
  const signer = await signerFn();
  const sponsorAddressBytes = deriveEnterprise(hexToBytes(String(seedHex).trim())).addressBytes;
  const userArgs = { network, githubUserId: session.user.id, accountCreatedAt: session.user.created_at || "" };
  let lease = null;
  try {
    if (action === "deploy-ref") {
      const flatHex = body.flatHex || body.scriptHex;
      if (!flatHex) return jsonResponse({ error: "flatHex is required" }, 400);
      assertScriptSize(flatHex);
      lease = await ledger.acquire({ ...userArgs, feeEstimateLovelace: estimateDeployFee(flatHex), leaseCount: 1 });
      const lane = lease.lanes[0];
      const built = await buildDeployRefTx({
        laneUtxo: lane, flatHex, network, sponsorAddressBytes,
        pubkeyBytes: signer.pubkeyBytes, signFn: signer.signFn,
      });
      await submitTx({ txBytes: built.txBytes, network, env, deps, fetchFn });
      const replacements = [];
      const rep = replacementFor(lane, built.changeOutRef, built.changeLovelace);
      if (rep) replacements.push(rep);
      const committed = await ledger.commit(lease.leaseId, { feeLovelace: built.feeLovelace, txHash: built.txHash, replacements });
      lease = null;
      return jsonResponse({
        ok: true, network, txHash: built.txHash, refOutRef: built.refOutRef, refIndex: built.refIndex,
        scriptHash: built.scriptHash, scriptAddress: built.scriptAddress, feeLovelace: built.feeLovelace,
        scriptSize: built.scriptSize, quota: await quotaSnapshot(ledger, network, session) || committed.status,
      });
    }
    if (action === "lock") {
      const lockLovelace = body.lockLovelace !== undefined ? body.lockLovelace : Number(LOCK_LOVELACE);
      lease = await ledger.acquire({ ...userArgs, feeEstimateLovelace: estimateLockFee(), leaseCount: 1 });
      const lane = lease.lanes[0];
      const built = await buildLockTx({
        laneUtxo: lane, flatHex: body.flatHex || body.scriptHex || null,
        scriptAddressBytes: body.scriptAddressHex ? hexToBytes(body.scriptAddressHex) : null,
        network, datumHex: body.datumHex ?? "d87980", lockLovelace,
        sponsorAddressBytes, pubkeyBytes: signer.pubkeyBytes, signFn: signer.signFn,
      });
      await submitTx({ txBytes: built.txBytes, network, env, deps, fetchFn });
      const replacements = [];
      const rep = replacementFor(lane, built.changeOutRef, built.changeLovelace);
      if (rep) replacements.push(rep);
      const committed = await ledger.commit(lease.leaseId, { feeLovelace: built.feeLovelace, txHash: built.txHash, replacements });
      lease = null;
      return jsonResponse({
        ok: true, network, txHash: built.txHash, lockOutRef: built.lockOutRef,
        scriptHash: built.scriptHash, scriptAddress: built.scriptAddress,
        feeLovelace: built.feeLovelace, lockedLovelace: built.lockedLovelace,
        quota: await quotaSnapshot(ledger, network, session) || committed.status,
      });
    }
    // spend
    const scriptUtxo = normalizeScriptUtxo(body);
    const units = assertExUnits(body.exUnits || { mem: 200000, steps: 10000000 });
    const flatHex = body.flatHex || body.scriptHex || null;
    if (flatHex) assertScriptSize(flatHex);
    lease = await ledger.acquire({
      ...userArgs,
      feeEstimateLovelace: estimateSpendFee(units, flatHex ? String(flatHex).length / 2 : 512),
      leaseCount: 2,
    });
    const [collateralLane, feeLane] = lease.lanes;
    const common = {
      scriptUtxo, collateralUtxo: collateralLane, feeUtxo: feeLane, network,
      flatHex, refInput: body.refInput || (body.refOutRef ? parseOutRef(body.refOutRef) : null),
      redeemerHex: body.redeemerHex || "d87980", exUnits: units,
      datumHex: body.datumHex ?? null, sponsorAddressBytes,
      pubkeyBytes: signer.pubkeyBytes, signFn: signer.signFn,
    };
    const unsigned = await buildSpendTx({ ...common, sign: false });
    await callEval({ txBytes: unsigned.txBytes, network, env, deps, fetchFn });
    const built = await buildSpendTx({ ...common, sign: true });
    await submitTx({ txBytes: built.txBytes, network, env, deps, fetchFn });
    const replacements = [];
    const rep = replacementFor(feeLane, built.changeOutRef, built.changeLovelace);
    if (rep) replacements.push(rep);
    const committed = await ledger.commit(lease.leaseId, { feeLovelace: built.feeLovelace, txHash: built.txHash, replacements });
    lease = null;
    return jsonResponse({
      ok: true, network, txHash: built.txHash, feeLovelace: built.feeLovelace,
      recycledLovelace: built.recycledLovelace, scriptDataHash: built.scriptDataHash,
      quota: await quotaSnapshot(ledger, network, session) || committed.status,
    });
  } catch (e) {
    if (lease) { try { await ledger.release(lease.leaseId); } catch { /* lease sweep will reclaim */ } }
    return sponsorErrorResponse(e);
  }
}
function normalizeScriptUtxo(body) {
  const raw = body.scriptUtxo || (body.lockOutRef ? { ...parseOutRef(body.lockOutRef), lovelace: body.lockLovelace ?? Number(LOCK_LOVELACE) } : null);
  if (!raw?.txHash || raw.index === undefined) throw new SponsorError("scriptUtxo {txHash,index,lovelace} (or lockOutRef) is required", 400);
  return {
    txHash: String(raw.txHash).toLowerCase(), index: Number(raw.index),
    lovelace: raw.lovelace !== undefined ? raw.lovelace : Number(LOCK_LOVELACE),
    datumHex: raw.datumHex ?? body.datumHex ?? null,
    inlineDatum: raw.inlineDatum,
    datumHash: raw.datumHash || null,
  };
}
export async function sponsorStatus(request, env = {}, deps = {}) {
  const url = new URL(request.url);
  let network;
  try { network = sponsorNetwork(url.searchParams.get("network") || "preprod").name; }
  catch (e) { return sponsorErrorResponse(e); }
  const session = await requireSponsorSession(request, env);
  if (!session) return jsonResponse({ error: "unauthorized", detail: "GitHub login is required." }, 401);
  const ledger = await resolveLedger(env, deps, session.user);
  const seedHex = sponsorSeedHex(env, deps, network);
  const configured = Boolean(seedHex && /^[0-9a-fA-F]{64}$/.test(String(seedHex).trim()));
  const view = await quotaSnapshot(ledger, network, session);
  return jsonResponse({
    ...(view || { network, eligible: false, lanesTotal: 0, lanesAvailable: 0, remainingLovelace: 0, txsRemaining: 0 }),
    configured,
    networks: {
      preprod: { submitUrl: submitUrlFor(env, deps, "preprod") },
      preview: { submitUrl: submitUrlFor(env, deps, "preview") },
    },
    maxScriptBytes: MAX_SCRIPT_BYTES,
  }, 200, { "cache-control": "no-store" });
}
export async function handleSponsorRequest(request, env = {}, deps = {}) {
  const url = new URL(request.url);
  const route = url.pathname.replace(/^.*\/api\/sponsor/, "") || "/";
  if (route === "/status" && request.method === "GET") return sponsorStatus(request, env, deps);
  if (route === "/deploy-ref" && request.method === "POST") return runSponsored(request, env, deps, "deploy-ref");
  if (route === "/lock" && request.method === "POST") return runSponsored(request, env, deps, "lock");
  if (route === "/spend" && request.method === "POST") return runSponsored(request, env, deps, "spend");
  return jsonResponse({ error: "unknown sponsor route" }, 404);
}
export { parseOutRef, bytesToHex };
