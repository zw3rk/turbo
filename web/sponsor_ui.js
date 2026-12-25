// SPDX-License-Identifier: Apache-2.0
/* Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
//
// Browser client + panel for the BEAN-sponsored preprod/preview relayer
// (F9-equivalent "Deploy / Test On-Chain (BEAN Sponsored)"). Same-origin
// calls only; the Worker holds every sponsor key and rejects mainnet.

export function formatQuota(view) {
  if (!view || typeof view !== "object") return "Sponsor: offline";
  const ada = typeof view.remainingAda === "number"
    ? view.remainingAda
    : Number(view.remainingLovelace || 0) / 1e6;
  const txs = view.txsRemaining !== undefined ? view.txsRemaining : "?";
  let text = `${ada.toFixed(2)} / 5.00 tADA · ${txs}/15 tx left`;
  if (view.eligible === false) text += " · account too new (<14d)";
  if (view.cooldownSecondsRemaining > 0) text += ` · cooldown ${view.cooldownSecondsRemaining}s`;
  return text;
}
async function parseBody(res) {
  try { return await res.json(); } catch { return null; }
}
export function createSponsorClient({ fetchFn = (...a) => globalThis.fetch(...a) } = {}) {
  async function request(path, { method = "GET", body } = {}) {
    const res = await fetchFn(path, {
      method,
      credentials: "same-origin",
      headers: {
        accept: "application/json",
        ...(method !== "GET" ? { "x-turbo-csrf": "1" } : {}),
        ...(body !== undefined ? { "content-type": "application/json" } : {}),
      },
      ...(body !== undefined ? { body: JSON.stringify(body) } : {}),
    });
    const data = await parseBody(res);
    if (!res.ok) {
      const err = new Error(data?.detail || data?.error || `Sponsor request failed (${res.status})`);
      err.status = res.status;
      err.body = data;
      err.data = data;
      throw err;
    }
    return data;
  }
  return {
    status: network => request(`/api/sponsor/status?network=${encodeURIComponent(network || "preprod")}`),
    deployRef: body => request("/api/sponsor/deploy-ref", { method: "POST", body }),
    lock: body => request("/api/sponsor/lock", { method: "POST", body }),
    spend: body => request("/api/sponsor/spend", { method: "POST", body }),
  };
}
function valueOf(doc, selector) {
  const el = doc.querySelector(selector);
  return el ? String(el.value || "").trim() : "";
}
export function initSponsorUI({
  document: doc = globalThis.document,
  client,
  onStatus = () => {},
} = {}) {
  if (!doc || !client) return null;
  const byId = id => doc.querySelector(`#${id}`);
  const OFFLINE = "BEAN sponsor relayer offline — Worker secrets not configured yet (login + sponsor lanes).";
  async function refresh() {
    const quotaEl = byId("sponsor-quota");
    try {
      const view = await client.status(valueOf(doc, "#sponsor-network") || "preprod");
      if (quotaEl) quotaEl.textContent = view.configured === false ? OFFLINE : `Sponsor quota: ${formatQuota(view)}`;
      return view;
    } catch {
      if (quotaEl) quotaEl.textContent = OFFLINE;
      return null;
    }
  }
  async function run(kind) {
    const resultEl = byId("sponsor-result");
    const network = valueOf(doc, "#sponsor-network") || "preprod";
    const flatHex = valueOf(doc, "#sponsor-flathex");
    const datumHex = valueOf(doc, "#sponsor-datum") || "d87980";
    const show = obj => { if (resultEl) resultEl.textContent = JSON.stringify(obj, null, 2).slice(0, 4000); };
    try {
      let data;
      if (kind === "deploy-ref") data = await client.deployRef({ network, flatHex });
      else if (kind === "lock") data = await client.lock({ network, flatHex, datumHex });
      else {
        const [memRaw, stepsRaw] = valueOf(doc, "#sponsor-exunits").split(",").map(s => Number(String(s).trim()));
        data = await client.spend({
          network, flatHex, datumHex,
          redeemerHex: valueOf(doc, "#sponsor-redeemer") || "d87980",
          lockOutRef: valueOf(doc, "#sponsor-lock-ref") || undefined,
          exUnits: { mem: Number.isInteger(memRaw) && memRaw > 0 ? memRaw : 200000, steps: Number.isInteger(stepsRaw) && stepsRaw > 0 ? stepsRaw : 10000000 },
        });
      }
      show(data);
      if (data.lockOutRef) {
        const refEl = byId("sponsor-lock-ref");
        if (refEl) refEl.value = data.lockOutRef;
      }
      onStatus(`Sponsored ${kind} ok: ${String(data.txHash || "").slice(0, 12)}…`);
    } catch (e) {
      show({ error: e.message, status: e.status || null, body: e.body || null });
      onStatus(`Sponsored ${kind} failed: ${e.message}`);
    }
    await refresh();
  }
  byId("sponsor-deploy-open")?.addEventListener("click", () => {
    const panel = byId("sponsor-panel");
    if (panel) panel.hidden = !panel.hidden;
    void refresh();
  });
  byId("sponsor-network")?.addEventListener("change", () => void refresh());
  byId("sponsor-deploy-ref")?.addEventListener("click", () => void run("deploy-ref"));
  byId("sponsor-lock")?.addEventListener("click", () => void run("lock"));
  byId("sponsor-spend")?.addEventListener("click", () => void run("spend"));
  void refresh();
  return { refresh, run };
}
