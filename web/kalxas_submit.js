// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
//
// CIP-30 wallet signing + kalxas.rest transaction submission across
// the four supported networks (mainnet / preprod / preview / musashi).
// Fail-closed by construction:
//  - submit endpoints come only from the fixed allowlist below
//    (https://<network>.kalxas.rest/api/v0/tx/submit); arbitrary hosts,
//    http:, credentials, ports, query and fragment are rejected;
//  - the selected network is checked against the wallet's networkId
//    and, when the wallet exposes it, its network magic (164 for
//    Musashi) before anything is signed;
//  - signing/submitting requires an explicit confirm() callback, and
//    mainnet requires a second, prominent real-ADA confirmation;
//  - HTTP 404/503 (submit route not deployed), network errors and
//    wallet rejections resolve to a structured {ok:false,...} result
//    instead of throwing into the page.

export const KALXAS_NETWORKS = Object.freeze({
  mainnet: Object.freeze({ name: "mainnet", networkId: 1, networkMagic: 764824073 }),
  preprod: Object.freeze({ name: "preprod", networkId: 0, networkMagic: 1 }),
  preview: Object.freeze({ name: "preview", networkId: 0, networkMagic: 2 }),
  musashi: Object.freeze({ name: "musashi", networkId: 0, networkMagic: 164 }),
});

// Musashi is the custom-network (magic 164) deployment; keep the
// constant named so tests and callers cannot drift from the contract.
export const MUSASHI_NETWORK_MAGIC = 164;

const SUBMIT_PATH = "/api/v0/tx/submit";
const MAX_TX_HEX_CHARS = 512 * 1024;
export const MAINNET_CONFIRM_TEXT =
  "MAINNET — REAL ADA: sign and submit this transaction on Cardano mainnet?\n" +
  "It will spend real funds if the wallet signs it. Continue only if the " +
  "network, inputs and outputs are exactly what you intend.";

export function networkFor(name) {
  const network = KALXAS_NETWORKS[String(name || "").toLowerCase()];
  if (!network) {
    throw new Error(`kalxas submit: unknown network ${JSON.stringify(String(name))} (expected mainnet, preprod, preview or musashi)`);
  }
  return network;
}

export function submitUrlForNetwork(name) {
  const network = networkFor(name);
  return `https://${network.name}.kalxas.rest${SUBMIT_PATH}`;
}

const ALLOWED_HOSTS = new Map(
  Object.values(KALXAS_NETWORKS).map(n => [`${n.name}.kalxas.rest`, n.name]));

// Strict allowlist check for a fully-qualified submit URL. Returns the
// network descriptor on success; throws on any deviation.
export function validateKalxasSubmitUrl(value) {
  let url;
  try { url = new URL(String(value)); }
  catch { throw new Error(`kalxas submit: endpoint does not parse: ${JSON.stringify(String(value).slice(0, 80))}`); }
  if (url.protocol !== "https:") throw new Error("kalxas submit: endpoint must be https");
  if (url.username || url.password) throw new Error("kalxas submit: endpoint must not carry credentials");
  if (url.port && url.port !== "443") throw new Error("kalxas submit: endpoint must use the default HTTPS port");
  if (url.search || url.hash) throw new Error("kalxas submit: endpoint must not carry a query or fragment");
  if (url.pathname !== SUBMIT_PATH) throw new Error(`kalxas submit: endpoint path must be ${SUBMIT_PATH}`);
  const name = ALLOWED_HOSTS.get(url.hostname.toLowerCase());
  if (!name) throw new Error(`kalxas submit: host ${JSON.stringify(url.hostname)} is not on the kalxas.rest allowlist`);
  if (url.hostname.toLowerCase() !== `${name}.kalxas.rest`) throw new Error("kalxas submit: host mismatch");
  return networkFor(name);
}

function hexToBytes(hex) {
  const clean = String(hex).replace(/\s+/g, "");
  if (!clean || clean.length % 2 !== 0 || !/^[0-9a-fA-F]+$/.test(clean)) {
    throw new Error("kalxas submit: transaction CBOR must be non-empty even-length hex");
  }
  if (clean.length > MAX_TX_HEX_CHARS) throw new Error("kalxas submit: transaction CBOR exceeds size bound");
  const out = new Uint8Array(clean.length / 2);
  for (let i = 0; i < out.length; i++) out[i] = parseInt(clean.slice(i * 2, i * 2 + 2), 16);
  return out;
}

async function walletNetworkCheck(api, network) {
  if (typeof api?.getNetworkId !== "function") {
    throw new Error("kalxas submit: wallet does not expose getNetworkId(); refusing to sign");
  }
  const networkId = await api.getNetworkId();
  if (networkId !== network.networkId) {
    throw new Error(
      `kalxas submit: wallet is on networkId ${networkId} but ${network.name} requires networkId ${network.networkId}; switch the wallet network first`);
  }
  if (typeof api.getNetworkMagic === "function") {
    const magic = await api.getNetworkMagic();
    if (magic !== network.networkMagic) {
      throw new Error(
        `kalxas submit: wallet reports network magic ${magic} but ${network.name} requires ${network.networkMagic}; switch the wallet network first`);
    }
  }
}

function describeHttpFailure(status) {
  if (status === 404 || status === 503) {
    return `kalxas submit endpoint returned ${status}: /api/v0/tx/submit is not deployed on this network yet; nothing was submitted`;
  }
  return `kalxas submit endpoint returned HTTP ${status}; nothing was submitted`;
}

// Sign with a CIP-30 wallet and submit. `confirm(message)` is mandatory
// and fail-closed: without it nothing is signed. Mainnet additionally
// requires a second confirmation carrying MAINNET_CONFIRM_TEXT.
// Network failures resolve to {ok:false, status?, error}; validation
// failures (bad network/hex/host/wallet mismatch/no confirm) throw
// before any signing request leaves the page.
export async function signAndSubmitWithKalxas({
  api, txCborHex, network, confirm = null, fetchImpl = null,
  endpoint = null, submitViaWallet = false, timeoutMs = 30000,
} = {}) {
  const net = networkFor(network);
  let url = submitUrlForNetwork(net.name);
  if (endpoint) {
    const expected = validateKalxasSubmitUrl(endpoint);
    if (expected.name !== net.name) {
      throw new Error(`kalxas submit: endpoint host is for ${expected.name} but selected network is ${net.name}`);
    }
    url = String(endpoint);
  }
  if (!api || typeof api.signTx !== "function") {
    throw new Error("kalxas submit: no CIP-30 wallet API with signTx() connected");
  }
  if (typeof confirm !== "function") {
    throw new Error("kalxas submit: explicit confirmation is required before signing (no confirm callback supplied)");
  }
  const txBytes = hexToBytes(txCborHex);
  await walletNetworkCheck(api, net);
  const baseMsg =
    `Sign this transaction with your wallet for ${net.name} (networkId ${net.networkId}, magic ${net.networkMagic})?`;
  if (!(await confirm(baseMsg))) return { ok: false, cancelled: true, error: "signing cancelled by user" };
  if (net.name === "mainnet" && !(await confirm(MAINNET_CONFIRM_TEXT))) {
    return { ok: false, cancelled: true, error: "mainnet submission cancelled at the real-ADA guardrail" };
  }
  let signedHex;
  try {
    signedHex = await api.signTx(BufferSourceHex(txBytes), true);
  } catch (error) {
    return { ok: false, error: `wallet rejected signing: ${error?.message || String(error)}` };
  }
  const signedBytes = hexToBytes(String(signedHex));
  if (submitViaWallet) {
    if (typeof api.submitTx !== "function") {
      return { ok: false, error: "wallet does not expose submitTx(); submit via the kalxas endpoint instead" };
    }
    try {
      const txId = await api.submitTx(String(signedHex));
      return { ok: true, via: "wallet", txId: txId ?? null, network: net.name };
    } catch (error) {
      return { ok: false, error: `wallet submit failed: ${error?.message || String(error)}` };
    }
  }
  const doFetch = fetchImpl || (typeof fetch === "function" ? fetch : null);
  if (!doFetch) return { ok: false, error: "no fetch implementation available for kalxas submission" };
  let response;
  try {
    const signal = typeof AbortSignal !== "undefined" && typeof AbortSignal.timeout === "function"
      ? AbortSignal.timeout(timeoutMs) : undefined;
    response = await doFetch(url, {
      method: "POST",
      headers: { "content-type": "application/cbor" },
      body: signedBytes,
      signal,
    });
  } catch (error) {
    return { ok: false, network: net.name, error: `kalxas submit request failed (${error?.message || String(error)}); nothing was submitted` };
  }
  const status = Number(response?.status) || 0;
  if (status >= 200 && status < 300) {
    let txId = null;
    try {
      const body = await response.json();
      txId = body?.txId ?? body?.tx_id ?? null;
    } catch { /* body optional */ }
    return { ok: true, via: "kalxas", status, txId, network: net.name, endpoint: url };
  }
  return { ok: false, status, network: net.name, endpoint: url, error: describeHttpFailure(status) };
}

function BufferSourceHex(bytes) {
  return [...bytes].map(b => b.toString(16).padStart(2, "0")).join("");
}
