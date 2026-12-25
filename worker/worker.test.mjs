/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */

import assert from "node:assert/strict";
import test from "node:test";
import { createHash } from "node:crypto";
import {
  sealJson, unsealJson, createPkce, pkceChallenge, timingSafeEqual,
  parseCookies, serializeCookie, checkMutatingRequest, isAllowedOrigin,
  SESSION_COOKIE, OAUTH_COOKIE, accountAgeDays,
} from "./crypto.js";
import {
  githubLogin, githubCallback, authMe, authLogout,
  githubRepos, githubBranches, githubPull, githubPush,
  pullFromGitHub, pushToGitHub, isSupportedGitHubPath,
} from "./github.js";
import {
  SponsorLedger, SponsorLedgerDO, SponsorError, handleSponsorRequest,
  LANE_COUNT,
} from "./sponsor.js";
import * as txb from "./tx_builder.js";
import worker from "./index.js";
import { plutusV3ScriptHash as contractScriptHash } from "../web/cardano_contract.js";

const AEAD = "11".repeat(32);
const SEED = "07".repeat(32); // dummy test seed, not a real key
const OLD = "2020-06-01T00:00:00Z";
const YOUNG = new Date(Date.now() - 3 * 86400000).toISOString();
const FLAT = "0102030405060708090a0b0c0d0e0f1011121314";
const jsonRes = (obj, status = 200) => new Response(JSON.stringify(obj), { status, headers: { "content-type": "application/json" } });
const baseEnv = (extra = {}) => ({
  SESSION_AEAD_KEY: AEAD,
  GITHUB_APP_CLIENT_ID: "Iv-test-client",
  GITHUB_APP_CLIENT_SECRET: "test-secret-value",
  SPONSOR_SEED_PREPROD: SEED,
  SPONSOR_SEED_PREVIEW: SEED,
  ...extra,
});
async function sessionCookie(user = { id: 42, login: "dev", avatar_url: "", created_at: OLD }, token = "gho_TESTTOKEN") {
  const sealed = await sealJson(AEAD, { access_token: token, refresh_token: "r", expires_at: null, user });
  return `${SESSION_COOKIE}=${sealed}`;
}
function req(url, { method = "GET", cookie = "", origin = "https://turbo.cabol.dev", csrf = true, body } = {}) {
  const headers = {};
  if (origin) headers.origin = origin;
  if (csrf) headers["x-turbo-csrf"] = "1";
  if (cookie) headers.cookie = cookie;
  if (body !== undefined) headers["content-type"] = "application/json";
  return new Request(url, { method, headers, ...(body !== undefined ? { body: JSON.stringify(body) } : {}) });
}
function routeFetch(routes) {
  const calls = [];
  const fetchFn = async (url, init = {}) => {
    const u = String(url);
    const method = init.method || "GET";
    let body = null;
    try { body = init.body ? JSON.parse(init.body) : null; } catch { body = null; }
    calls.push({ url: u, method, body, init });
    for (const r of routes) if (r.match(method, u, body)) return r.respond(method, u, body);
    return jsonRes({ message: `no fake route for ${method} ${u}` }, 404);
  };
  fetchFn.calls = calls;
  return fetchFn;
}
const laneUtxo = i => ({ txHash: String(i).padStart(64, "0"), index: 0, lovelace: 20000000 });
async function seededLedger({ now = () => Date.now(), allowlistIds = "" } = {}) {
  const ledger = new SponsorLedger({ now, allowlistIds });
  await ledger.seedLanes("preprod", Array.from({ length: LANE_COUNT }, (_, i) => laneUtxo(i + 1)));
  await ledger.seedLanes("preview", Array.from({ length: LANE_COUNT }, (_, i) => laneUtxo(100 + i)));
  return ledger;
}

// ------------------------------------------------------------------ crypto
test("AES-GCM seal/unseal round-trips; tamper and wrong key are rejected", async () => {
  const sealed = await sealJson(AEAD, { token: "abc", n: 1 });
  assert.deepEqual(await unsealJson(AEAD, sealed), { token: "abc", n: 1 });
  const tampered = sealed.slice(0, -2) + (sealed.endsWith("AA") ? "BB" : "AA");
  await assert.rejects(unsealJson(AEAD, tampered));
  await assert.rejects(unsealJson("22".repeat(32), sealed));
  await assert.rejects(sealJson("", {}), /not configured/);
});

test("PKCE S256 verifier/challenge and constant-time compare", async () => {
  const { verifier, challenge } = await createPkce();
  assert.equal(verifier.length, 43);
  const expected = createHash("sha256").update(verifier).digest("base64url");
  assert.equal(challenge, expected);
  assert.equal(await pkceChallenge(verifier), expected);
  assert.equal(timingSafeEqual("abc", "abc"), true);
  assert.equal(timingSafeEqual("abc", "abd"), false);
  assert.equal(timingSafeEqual("abc", "abcd"), false);
});

test("cookies: __Host- flags, parse, account age", () => {
  const c = serializeCookie(SESSION_COOKIE, "v", { maxAge: 60 });
  assert.match(c, /^__Host-turbo_session=v; Path=\/; Max-Age=60; HttpOnly; Secure; SameSite=Lax$/);
  assert.equal(parseCookies(`a=1; ${SESSION_COOKIE}=xyz; b=2`).get(SESSION_COOKIE), "xyz");
  assert.ok(accountAgeDays(OLD) >= 14);
  assert.equal(accountAgeDays(YOUNG, Date.now()), 3);
  assert.equal(accountAgeDays("not-a-date"), 0);
});

test("Origin allowlist + X-Turbo-CSRF guard on mutating requests", () => {
  assert.equal(isAllowedOrigin("https://turbo.cabol.dev"), true);
  assert.equal(isAllowedOrigin("http://localhost:8787"), true);
  assert.equal(isAllowedOrigin("http://127.0.0.1:5173"), true);
  assert.equal(isAllowedOrigin("https://evil.example"), false);
  assert.equal(isAllowedOrigin(""), false);
  assert.equal(isAllowedOrigin("https://turbo.cabol.dev.evil.example"), false);
  assert.equal(checkMutatingRequest(req("https://turbo.cabol.dev/api/github/push", { method: "POST", origin: "https://evil.example" })).status, 403);
  assert.equal(checkMutatingRequest(req("https://turbo.cabol.dev/api/github/push", { method: "POST", csrf: false })).status, 403);
  assert.equal(checkMutatingRequest(req("https://turbo.cabol.dev/api/github/push", { method: "POST" })), null);
  assert.equal(checkMutatingRequest(req("http://localhost:8787/api/github/push", { method: "POST", origin: "http://localhost:8787" })), null);
});

// ------------------------------------------------------------------- OAuth
test("login redirects to GitHub with state+PKCE in HttpOnly cookie; 503 unconfigured", async () => {
  const res = await githubLogin(req("https://turbo.cabol.dev/api/auth/github/login"), baseEnv());
  assert.equal(res.status, 302);
  const loc = res.headers.get("location");
  assert.match(loc, /^https:\/\/github\.com\/login\/oauth\/authorize\?/);
  const url = new URL(loc);
  assert.equal(url.searchParams.get("client_id"), "Iv-test-client");
  assert.equal(url.searchParams.get("code_challenge_method"), "S256");
  assert.ok(url.searchParams.get("code_challenge"));
  assert.ok(url.searchParams.get("state"));
  const cookie = res.headers.get("set-cookie");
  assert.match(cookie, new RegExp(`^${OAUTH_COOKIE}=`));
  assert.match(cookie, /HttpOnly/);
  assert.equal((await githubLogin(req("https://turbo.cabol.dev/api/auth/github/login"), {})).status, 503);
});

test("callback exchanges code server-side, seals session, state mismatch rejected", async () => {
  const env = baseEnv();
  const loginRes = await githubLogin(req("https://turbo.cabol.dev/api/auth/github/login"), env);
  const loc = new URL(loginRes.headers.get("location"));
  const state = loc.searchParams.get("state");
  const oauthCookie = loginRes.headers.get("set-cookie").split(";")[0];
  const fetchFn = routeFetch([
    {
      match: (m, u) => m === "POST" && u.startsWith("https://github.com/login/oauth/access_token"),
      respond: (_m, _u, body) => {
        assert.ok(body.code_verifier, "PKCE verifier sent to exchange");
        assert.equal(body.client_secret, "test-secret-value");
        return jsonRes({ access_token: "gho_SECRETTOKEN", refresh_token: "ghr_x", expires_in: 28800 });
      },
    },
    {
      match: (m, u) => u.endsWith("/user"),
      respond: () => jsonRes({ id: 42, login: "dev", avatar_url: "https://a", created_at: OLD, email: "should-not-leak-fields" }),
    },
  ]);
  const bad = await githubCallback(req(`https://turbo.cabol.dev/api/auth/github/callback?code=abc&state=wrong`, { cookie: oauthCookie }), env, { fetchFn });
  assert.equal(bad.status, 400);
  const res = await githubCallback(req(`https://turbo.cabol.dev/api/auth/github/callback?code=abc&state=${state}`, { cookie: oauthCookie }), env, { fetchFn });
  assert.equal(res.status, 303);
  const setCookies = res.headers.getSetCookie ? res.headers.getSetCookie() : [res.headers.get("set-cookie")];
  const sessionCookieHeader = setCookies.find(c => c.startsWith(`${SESSION_COOKIE}=`));
  assert.ok(sessionCookieHeader);
  assert.match(sessionCookieHeader, /HttpOnly/);
  assert.match(sessionCookieHeader, /Secure/);
  assert.match(sessionCookieHeader, /SameSite=Lax/);
  assert.match(sessionCookieHeader, /Path=\//);
  const sealed = sessionCookieHeader.split(";")[0].slice(SESSION_COOKIE.length + 1);
  const session = await unsealJson(AEAD, sealed);
  assert.equal(session.access_token, "gho_SECRETTOKEN");
  assert.deepEqual(session.user, { id: 42, login: "dev", avatar_url: "https://a", created_at: OLD });
  assert.ok(!JSON.stringify(session.user).includes("should-not-leak"));
});

test("/api/auth/me never leaks tokens; logout requires CSRF and clears cookie", async () => {
  const env = baseEnv();
  const cookie = await sessionCookie();
  const me = await authMe(req("https://turbo.cabol.dev/api/auth/me", { cookie }), env);
  assert.equal(me.status, 200);
  const text = await me.text();
  assert.ok(!text.includes("gho_TESTTOKEN"), "access token must never reach client JSON");
  const body = JSON.parse(text);
  assert.equal(body.authenticated, true);
  assert.equal(body.user.login, "dev");
  assert.equal(body.eligibleForSponsor, true);
  assert.ok(body.accountAgeDays >= 14);
  assert.equal((await authMe(req("https://turbo.cabol.dev/api/auth/me"), env)).status, 401);
  const young = await sessionCookie({ id: 7, login: "new", avatar_url: "", created_at: YOUNG });
  const youngMe = JSON.parse(await (await authMe(req("https://turbo.cabol.dev/api/auth/me", { cookie: young }), env)).text());
  assert.equal(youngMe.eligibleForSponsor, false);
  assert.equal((await authLogout(req("https://turbo.cabol.dev/api/auth/logout", { method: "POST", cookie, csrf: false }), env)).status, 403);
  const out = await authLogout(req("https://turbo.cabol.dev/api/auth/logout", { method: "POST", cookie }), env);
  assert.equal(out.status, 200);
  assert.match(out.headers.get("set-cookie"), new RegExp(`^${SESSION_COOKIE}=;`));
  assert.match(out.headers.get("set-cookie"), /Max-Age=0/);
});

// ------------------------------------------------------------- GitHub sync
const HEAD = "c".repeat(40), TREE = "b".repeat(40), BASE = "a".repeat(40);
const b64 = s => Buffer.from(s, "utf8").toString("base64");
function pullRoutes(entries) {
  const blobs = new Map(entries.map(e => [e.sha, e.content]));
  return [
    { match: (m, u) => m === "GET" && u.includes("/commits/"), respond: () => jsonRes({ sha: HEAD }) },
    { match: (m, u) => m === "GET" && u.includes("/git/trees/"), respond: () => jsonRes({ sha: TREE, tree: entries.map(e => ({ path: e.path, type: "blob", sha: e.sha, size: e.content.length })) }) },
    { match: (m, u) => m === "GET" && u.includes("/git/blobs/"), respond: (_m, u) => jsonRes({ sha: u.split("/").pop(), content: b64(blobs.get(u.split("/").pop())), encoding: "base64" }) },
  ];
}
test("pull filters to supported files, strips rootDir, returns headSha+fileShas; caps enforced", async () => {
  assert.equal(isSupportedGitHubPath("src/main.cabol"), true);
  assert.equal(isSupportedGitHubPath("x.m"), true);
  assert.equal(isSupportedGitHubPath("README.md"), true);
  assert.equal(isSupportedGitHubPath("sub/cabol.toml"), true);
  assert.equal(isSupportedGitHubPath("a.json"), true);
  assert.equal(isSupportedGitHubPath("a.uplc"), true);
  assert.equal(isSupportedGitHubPath("img.png"), false);
  assert.equal(isSupportedGitHubPath("main.c"), false);
  const entries = [
    { path: "contracts/escrow.cabol", sha: "s1", content: "escrow body" },
    { path: "contracts/README.md", sha: "s2", content: "# hi" },
    { path: "contracts/logo.png", sha: "s3", content: "PNGDATA" },
    { path: "other/skip.cabol", sha: "s4", content: "skip me" },
    { path: "contracts/cabol.toml", sha: "s5", content: "[x]" },
  ];
  const fetchFn = routeFetch(pullRoutes(entries));
  const out = await pullFromGitHub({ fetchFn, token: "t", env: {}, owner: "me", repo: "r", branch: "main", rootDir: "contracts" });
  assert.equal(out.headSha, HEAD);
  assert.deepEqual(out.files.map(f => f.path).sort(), ["README.md", "cabol.toml", "escrow.cabol"]);
  assert.equal(out.files.find(f => f.path === "escrow.cabol").data, "escrow body");
  assert.equal(out.fileShas["escrow.cabol"], "s1");
  const many = Array.from({ length: 65 }, (_, i) => ({ path: `f${i}.cabol`, sha: `x${i}`, content: "x" }));
  await assert.rejects(pullFromGitHub({ fetchFn: routeFetch(pullRoutes(many)), token: "t", env: {}, owner: "me", repo: "r", branch: "main" }), /64-file/);
  const cookie = await sessionCookie();
  const res = await githubPull(req("https://turbo.cabol.dev/api/github/pull", { method: "POST", cookie, body: { owner: "me", repo: "r", branch: "main", rootDir: "contracts" } }), baseEnv(), { fetchFn: routeFetch(pullRoutes(entries)) });
  assert.equal(res.status, 200);
  assert.equal((await githubPull(req("https://turbo.cabol.dev/api/github/pull", { method: "POST", body: {} }), baseEnv(), { fetchFn })).status, 401);
  assert.equal((await githubPull(req("https://turbo.cabol.dev/api/github/pull", { method: "POST", csrf: false, body: {} }), baseEnv(), { fetchFn })).status, 403);
  assert.equal((await githubPull(req("https://turbo.cabol.dev/api/github/pull", { method: "POST", body: { owner: "me", repo: "r" } }), baseEnv(), { fetchFn })).status, 401);
});

function pushRoutes({ remote = BASE, remoteTree = [] } = {}) {
  let blobN = 0;
  return routeFetch([
    { match: (m, u) => m === "GET" && u.includes("/git/ref/heads/"), respond: () => jsonRes({ object: { sha: remote } }) },
    { match: (m, u) => m === "GET" && u.includes("/git/trees/") && u.includes("recursive"), respond: () => jsonRes({ sha: TREE, tree: remoteTree }) },
    { match: (m, u) => m === "GET" && u.includes("/commits/"), respond: () => jsonRes({ sha: BASE, commit: { tree: { sha: TREE } } }) },
    { match: (m, u) => m === "POST" && u.endsWith("/git/blobs"), respond: () => jsonRes({ sha: `blob${++blobN}` }) },
    { match: (m, u) => m === "POST" && u.endsWith("/git/trees"), respond: () => jsonRes({ sha: "newtree" }) },
    { match: (m, u) => m === "POST" && u.endsWith("/git/commits"), respond: () => jsonRes({ sha: "d".repeat(40) }) },
    { match: (m, u) => m === "PATCH" && u.includes("/git/refs/heads/"), respond: () => jsonRes({ object: { sha: "d".repeat(40) } }) },
    { match: (m, u) => m === "POST" && u.endsWith("/git/refs"), respond: () => jsonRes({ ref: "refs/heads/turbo/update-x" }) },
    { match: (m, u) => m === "POST" && u.endsWith("/pulls"), respond: () => jsonRes({ number: 7, html_url: "https://github.com/me/r/pull/7" }) },
  ]);
}
test("push uses atomic Git Data API (blob→tree→commit→ref force:false) with base parent", async () => {
  const fetchFn = pushRoutes({ remote: BASE });
  const out = await pushToGitHub({
    fetchFn, token: "t", env: {}, owner: "me", repo: "r", branch: "main",
    baseCommitSha: BASE, files: [{ path: "a.cabol", data: "body" }], message: "Update escrow",
  });
  assert.equal(out.ok, true);
  assert.equal(out.commitSha, "d".repeat(40));
  const seq = fetchFn.calls.filter(c => !c.url.includes("commits/") || c.method === "POST").map(c => `${c.method} ${c.url.split("/repos/")[1]}`);
  const commitCall = fetchFn.calls.find(c => c.method === "POST" && c.url.endsWith("/git/commits"));
  assert.deepEqual(commitCall.body.parents, [BASE]);
  assert.equal(commitCall.body.tree, "newtree");
  const patch = fetchFn.calls.find(c => c.method === "PATCH");
  assert.equal(patch.body.force, false);
  assert.equal(patch.body.sha, "d".repeat(40));
  const treeCall = fetchFn.calls.find(c => c.method === "POST" && c.url.endsWith("/git/trees"));
  assert.equal(treeCall.body.base_tree, TREE);
  assert.ok(seq.length >= 4);
});

test("diverged push returns 409 conflict with changedPaths and writes nothing; createPr opens PR branch", async () => {
  const remote = "e".repeat(40);
  const remoteTree = [
    { path: "a.cabol", type: "blob", sha: "f".repeat(40) },
    { path: "same.cabol", type: "blob", sha: "9".repeat(40) },
  ];
  const fetchFn = pushRoutes({ remote, remoteTree });
  const baseFileShas = { "same.cabol": "9".repeat(40) };
  const conflict = await pushToGitHub({
    fetchFn, token: "t", env: {}, owner: "me", repo: "r", branch: "main",
    baseCommitSha: BASE, baseFileShas, files: [{ path: "a.cabol", data: "mine" }], message: "m",
  });
  assert.equal(conflict.conflict, true);
  assert.equal(conflict.remoteHeadSha, remote);
  assert.deepEqual(conflict.changedPaths, ["a.cabol"]);
  assert.equal(fetchFn.calls.some(c => c.url.endsWith("/git/blobs")), false, "no writes on conflict");

  const fetchFn2 = pushRoutes({ remote, remoteTree });
  const pr = await pushToGitHub({
    fetchFn: fetchFn2, token: "t", env: {}, owner: "me", repo: "r", branch: "main",
    baseCommitSha: BASE, baseFileShas, files: [{ path: "a.cabol", data: "mine" }], message: "My change", createPr: true,
  });
  assert.equal(pr.ok, true);
  assert.match(pr.branch, /^turbo\/update-[0-9a-f]{8}$/);
  assert.equal(pr.pr.number, 7);
  const commitCall = fetchFn2.calls.find(c => c.method === "POST" && c.url.endsWith("/git/commits"));
  assert.deepEqual(commitCall.body.parents, [remote]);
  const prCall = fetchFn2.calls.find(c => c.url.endsWith("/pulls"));
  assert.equal(prCall.body.head, pr.branch);
  assert.equal(prCall.body.base, "main");

  const cookie = await sessionCookie();
  const handlerRes = await githubPush(req("https://turbo.cabol.dev/api/github/push", {
    method: "POST", cookie,
    body: { owner: "me", repo: "r", branch: "main", baseCommitSha: BASE, baseFileShas, files: [{ path: "a.cabol", data: "mine" }] },
  }), baseEnv(), { fetchFn: pushRoutes({ remote, remoteTree }) });
  assert.equal(handlerRes.status, 409);
  const handlerBody = JSON.parse(await handlerRes.text());
  assert.equal(handlerBody.conflict, true);
  assert.deepEqual(handlerBody.changedPaths, ["a.cabol"]);
});

test("repos/branches listing maps GitHub fields", async () => {
  const cookie = await sessionCookie();
  const fetchFn = routeFetch([
    { match: (m, u) => u.includes("/user/repos"), respond: () => jsonRes([{ id: 1, name: "r", full_name: "me/r", owner: { login: "me" }, private: true, default_branch: "main" }]) },
    { match: (m, u) => u.includes("/branches"), respond: () => jsonRes([{ name: "main", commit: { sha: HEAD } }]) },
  ]);
  const repos = JSON.parse(await (await githubRepos(req("https://turbo.cabol.dev/api/github/repos", { cookie }), baseEnv(), { fetchFn })).text());
  assert.deepEqual(repos.repos, [{ id: 1, name: "r", fullName: "me/r", owner: "me", private: true, defaultBranch: "main" }]);
  const branches = JSON.parse(await (await githubBranches(req("https://turbo.cabol.dev/api/github/branches?owner=me&repo=r", { cookie }), baseEnv(), { fetchFn })).text());
  assert.deepEqual(branches.branches, [{ name: "main", sha: HEAD }]);
  assert.equal((await githubBranches(req("https://turbo.cabol.dev/api/github/branches", { cookie }), baseEnv(), { fetchFn })).status, 400);
});

// ------------------------------------------------------------ SponsorLedger
test("16-lane lease isolation: concurrent leases never share a lane; release frees", async () => {
  const ledger = await seededLedger();
  const a = await ledger.acquire({ network: "preprod", githubUserId: 1, accountCreatedAt: OLD });
  const b = await ledger.acquire({ network: "preprod", githubUserId: 2, accountCreatedAt: OLD });
  assert.notEqual(a.lanes[0].laneId, b.lanes[0].laneId);
  assert.notEqual(a.lanes[0].txHash, b.lanes[0].txHash);
  const st = await ledger.status({ network: "preprod", githubUserId: 1, accountCreatedAt: OLD });
  assert.equal(st.lanesAvailable, 14);
  assert.equal(st.lanesTotal, 16);
  await ledger.release(a.leaseId);
  const c = await ledger.acquire({ network: "preprod", githubUserId: 3, accountCreatedAt: OLD });
  assert.equal(c.lanes[0].laneId, a.lanes[0].laneId);
  await assert.rejects(ledger.acquire({ network: "mainnet", githubUserId: 1, accountCreatedAt: OLD }), e => e.status === 403 && e.code === "MAINNET_FORBIDDEN");
});

test("expired leases sweep back to free; commit after expiry is 409", async () => {
  let nowMs = Date.now();
  const ledger = await seededLedger({ now: () => nowMs });
  const lease = await ledger.acquire({ network: "preprod", githubUserId: 1, accountCreatedAt: OLD });
  nowMs += 61000;
  const st = await ledger.status({ network: "preprod", githubUserId: 1, accountCreatedAt: OLD });
  assert.equal(st.lanesAvailable, 16);
  await assert.rejects(ledger.commit(lease.leaseId, { feeLovelace: 1000 }), e => e.status === 409);
});

test("15s cooldown, 5 tADA + 15tx per-user caps, 250 tADA global cap", async () => {
  let nowMs = Date.now();
  const ledger = await seededLedger({ now: () => nowMs });
  const keepLane = lease => [{ laneId: lease.lanes[0].laneId, txHash: lease.lanes[0].txHash, index: 0, lovelace: 20000000 }];
  const lease1 = await ledger.acquire({ network: "preprod", githubUserId: 1, accountCreatedAt: OLD, feeEstimateLovelace: 1000 });
  await ledger.commit(lease1.leaseId, { feeLovelace: 4900000, replacements: keepLane(lease1) });
  await assert.rejects(
    ledger.acquire({ network: "preprod", githubUserId: 1, accountCreatedAt: OLD }),
    e => e.status === 429 && e.code === "COOLDOWN");
  const st = await ledger.status({ network: "preprod", githubUserId: 1, accountCreatedAt: OLD });
  assert.ok(st.cooldownSecondsRemaining > 0);
  assert.equal(st.remainingLovelace, 100000);
  nowMs += 16000;
  await assert.rejects(
    ledger.acquire({ network: "preprod", githubUserId: 1, accountCreatedAt: OLD, feeEstimateLovelace: 200000 }),
    e => e.status === 429 && e.code === "DAILY_SPEND_CAP");

  const ledger2 = await seededLedger({ now: () => nowMs });
  for (let i = 0; i < 15; i++) {
    const l = await ledger2.acquire({ network: "preprod", githubUserId: 9, accountCreatedAt: OLD, feeEstimateLovelace: 1000 });
    await ledger2.commit(l.leaseId, { feeLovelace: 1000, replacements: keepLane(l) });
    nowMs += 16000;
  }
  await assert.rejects(
    ledger2.acquire({ network: "preprod", githubUserId: 9, accountCreatedAt: OLD }),
    e => e.status === 429 && e.code === "DAILY_TX_CAP");

  const leaseG = await ledger2.acquire({ network: "preview", githubUserId: 5, accountCreatedAt: OLD });
  await ledger2.commit(leaseG.leaseId, { feeLovelace: 250000000, replacements: [{ laneId: leaseG.lanes[0].laneId, txHash: leaseG.lanes[0].txHash, index: 0, lovelace: 20000000 }] });
  await assert.rejects(
    ledger2.acquire({ network: "preview", githubUserId: 6, accountCreatedAt: OLD, feeEstimateLovelace: 1 }),
    e => e.status === 503 && e.code === "GLOBAL_CAP");
});

test("Sybil gate: <14d accounts rejected, allowlist bypasses", async () => {
  const ledger = await seededLedger();
  await assert.rejects(
    ledger.acquire({ network: "preprod", githubUserId: 77, accountCreatedAt: YOUNG }),
    e => e.status === 403 && e.code === "SYBIL_GATE");
  const st = await ledger.status({ network: "preprod", githubUserId: 77, accountCreatedAt: YOUNG });
  assert.equal(st.eligible, false);
  assert.equal(st.accountAgeDays, 3);
  const allowed = await seededLedger({ allowlistIds: "77,78" });
  const st2 = await allowed.status({ network: "preprod", githubUserId: 77, accountCreatedAt: YOUNG });
  assert.equal(st2.eligible, true);
  assert.equal(st2.allowlisted, true);
  await allowed.acquire({ network: "preprod", githubUserId: 77, accountCreatedAt: YOUNG });
});

test("SponsorLedgerDO serves seed/acquire/status over fetch with fake DO storage", async () => {
  const store = new Map();
  const ctx = {
    storage: {
      async get(k) { return store.get(k) ?? null; },
      async put(k, v) { store.set(k, v); },
    },
  };
  const doInstance = new SponsorLedgerDO(ctx, {});
  const seedRes = await doInstance.fetch(req("https://ledger/seed", {
    method: "POST", origin: "",
    body: { network: "preprod", lanes: [laneUtxo(1), laneUtxo(2)] },
  }));
  assert.equal(seedRes.status, 200);
  const acq = await doInstance.fetch(req("https://ledger/acquire", {
    method: "POST", origin: "",
    body: { network: "preprod", githubUserId: 1, accountCreatedAt: OLD },
  }));
  assert.equal(acq.status, 200);
  const acqBody = JSON.parse(await acq.text());
  assert.equal(acqBody.lanes[0].laneId, 0);
  const statusRes = await doInstance.fetch(new Request(`https://ledger/status?network=mainnet&githubUserId=1&accountCreatedAt=${OLD}`));
  assert.equal(statusRes.status, 403);
});

// --------------------------------------------------------------- tx builder
test("tx_builder: mainnet 403, size/exunit caps, script hash matches contract module", async () => {
  assert.throws(() => txb.sponsorNetwork("mainnet"), e => e.status === 403);
  assert.equal(txb.sponsorNetwork("preprod").networkMagic, 1);
  assert.equal(txb.sponsorNetwork("preview").networkMagic, 2);
  assert.throws(() => txb.assertScriptSize("ab".repeat(16385)), e => e.status === 413);
  assert.equal(txb.assertScriptSize(FLAT), FLAT.length / 2);
  assert.throws(() => txb.assertExUnits({ mem: 4000001, steps: 10 }), e => e.status === 422);
  assert.throws(() => txb.assertExUnits({ mem: 10, steps: 2000000001 }), e => e.status === 422);
  assert.deepEqual(txb.assertExUnits({ mem: 4000000, steps: 2000000000 }), { mem: 4000000, steps: 2000000000 });
  assert.equal(txb.plutusV3ScriptHash(FLAT), contractScriptHash(FLAT));
  const seed = txb.hexToBytes(SEED);
  const signer = await txb.signerFromSeed(seed);
  assert.equal(txb.bytesToHex(txb.ed25519PublicKeyPure(seed)), txb.bytesToHex(signer.pubkeyBytes));
  const msg = new TextEncoder().encode("test");
  assert.equal(txb.ed25519VerifyPure(signer.pubkeyBytes, msg, await signer.signFn(msg)), true);
});

test("tx_builder deploy-ref/lock/spend produce valid signed Conway CBOR, spend recycles 2 tADA", async () => {
  const signer = await txb.signerFromSeed(txb.hexToBytes(SEED));
  const sponsorAddressBytes = txb.deriveEnterprise(txb.hexToBytes(SEED)).addressBytes;
  const deploy = await txb.buildDeployRefTx({
    laneUtxo: laneUtxo(1), flatHex: FLAT, network: "preprod", sponsorAddressBytes,
    pubkeyBytes: signer.pubkeyBytes, signFn: signer.signFn,
  });
  assert.match(deploy.txHash, /^[0-9a-f]{64}$/);
  assert.equal(deploy.refOutRef, `${deploy.txHash}#0`);
  assert.equal(deploy.scriptHash, contractScriptHash(FLAT));
  assert.ok(deploy.feeLovelace > 0);
  const dtx = txb.decodeCbor(deploy.txBytes);
  assert.equal(dtx.length, 4);
  assert.deepEqual([...dtx[0].keys()], [0, 1, 2]);
  const refOut = dtx[0].get(1)[0];
  assert.ok(refOut.has(3), "reference script output carries script_ref (key 3)");

  const lock = await txb.buildLockTx({
    laneUtxo: laneUtxo(2), flatHex: FLAT, network: "preprod", datumHex: "d87980",
    sponsorAddressBytes, pubkeyBytes: signer.pubkeyBytes, signFn: signer.signFn,
  });
  assert.equal(lock.lockedLovelace, 2000000);
  assert.equal(lock.lockOutRef, `${lock.txHash}#0`);

  const spend = await txb.buildSpendTx({
    scriptUtxo: { txHash: lock.txHash, index: 0, lovelace: 2000000n, datumHex: "d87980", inlineDatum: true },
    collateralUtxo: laneUtxo(3), feeUtxo: laneUtxo(4), flatHex: FLAT,
    redeemerHex: "d87980", exUnits: { mem: 200000, steps: 10000000 }, network: "preprod",
    sponsorAddressBytes, pubkeyBytes: signer.pubkeyBytes, signFn: signer.signFn,
  });
  assert.equal(spend.recycledLovelace, 2000000);
  const stx = txb.decodeCbor(spend.txBytes);
  assert.deepEqual([...stx[0].keys()], [0, 1, 2, 11, 13, 16, 17]);
  const dest = stx[0].get(1)[0];
  assert.equal(Number(dest.get(1)), 2000000, "unlocked 2 tADA routed back to sponsor pool");
  assert.equal(txb.bytesToHex(dest.get(0)), txb.bytesToHex(sponsorAddressBytes));
  const witness = stx[1];
  assert.ok(witness.has(5), "redeemer witness present");
  assert.ok(witness.has(7), "Plutus V3 script witness present");
  const vkeySet = witness.get(0);
  const [pub, sig] = vkeySet.value[0];
  assert.equal(txb.ed25519VerifyPure(pub, txb.hexToBytes(spend.txHash), sig), true, "vkey witness verifies over txid");
  await assert.rejects(txb.buildDeployRefTx({
    laneUtxo: laneUtxo(1), flatHex: "ab".repeat(17000), pubkeyBytes: signer.pubkeyBytes, signFn: signer.signFn,
  }), e => e.status === 413);
});

// ------------------------------------------------------------- sponsor HTTP
async function sponsorSetup({ evalResult = { ok: true }, now = () => Date.now() } = {}) {
  const ledger = await seededLedger({ now });
  const submitted = [];
  const deps = {
    ledger,
    fetchFn: async (url, init) => {
      submitted.push({ url: String(url), init });
      return new Response("ok", { status: 200 });
    },
    evalFn: async () => evalResult,
  };
  const env = baseEnv({ _ledger: ledger, _deps: deps });
  return { ledger, deps, env, submitted };
}
test("sponsor status: auth required, quota view, mainnet 403, unconfigured hint", async () => {
  const { env } = await sponsorSetup();
  const cookie = await sessionCookie();
  assert.equal((await handleSponsorRequest(req("https://turbo.cabol.dev/api/sponsor/status?network=preprod"), env, env._deps)).status, 401);
  assert.equal((await handleSponsorRequest(req("https://turbo.cabol.dev/api/sponsor/status?network=mainnet", { cookie }), env, env._deps)).status, 403);
  const res = await handleSponsorRequest(req("https://turbo.cabol.dev/api/sponsor/status?network=preprod", { cookie }), env, env._deps);
  assert.equal(res.status, 200);
  const body = JSON.parse(await res.text());
  assert.equal(body.configured, true);
  assert.equal(body.remainingLovelace, 5000000);
  assert.equal(body.txsRemaining, 15);
  assert.equal(body.lanesAvailable, 16);
  assert.equal(body.eligible, true);
  const youngCookie = await sessionCookie({ id: 7, login: "new", avatar_url: "", created_at: YOUNG });
  const youngBody = JSON.parse(await (await handleSponsorRequest(req("https://turbo.cabol.dev/api/sponsor/status?network=preview", { cookie: youngCookie }), env, env._deps)).text());
  assert.equal(youngBody.eligible, false);
  const noSeedEnv = baseEnv({ _ledger: env._ledger, _deps: env._deps });
  delete noSeedEnv.SPONSOR_SEED_PREPROD;
  const noSeed = JSON.parse(await (await handleSponsorRequest(req("https://turbo.cabol.dev/api/sponsor/status?network=preprod", { cookie }), noSeedEnv, env._deps)).text());
  assert.equal(noSeed.configured, false);
});

test("sponsor deploy-ref: mainnet 403, oversize 413 at zero cost, happy path submits + charges fee only", async () => {
  let nowMs = Date.now();
  const { env, submitted, ledger } = await sponsorSetup({ now: () => nowMs });
  const cookie = await sessionCookie();
  const mainnet = await worker.fetch(req("https://turbo.cabol.dev/api/sponsor/deploy-ref", { method: "POST", cookie, body: { network: "mainnet", flatHex: FLAT } }), env, {});
  assert.equal(mainnet.status, 403);
  const oversize = await worker.fetch(req("https://turbo.cabol.dev/api/sponsor/deploy-ref", { method: "POST", cookie, body: { network: "preprod", flatHex: "ab".repeat(17000) } }), env, {});
  assert.equal(oversize.status, 413);
  assert.equal(submitted.length, 0);
  let st = await ledger.status({ network: "preprod", githubUserId: 42, accountCreatedAt: OLD });
  assert.equal(st.txsRemaining, 15);
  assert.equal(st.remainingLovelace, 5000000);

  const res = await worker.fetch(req("https://turbo.cabol.dev/api/sponsor/deploy-ref", { method: "POST", cookie, body: { network: "preprod", flatHex: FLAT } }), env, {});
  assert.equal(res.status, 200);
  const body = JSON.parse(await res.text());
  assert.equal(body.ok, true);
  assert.match(body.txHash, /^[0-9a-f]{64}$/);
  assert.equal(body.refOutRef, `${body.txHash}#0`);
  assert.equal(body.scriptHash, contractScriptHash(FLAT));
  assert.ok(body.feeLovelace > 0);
  assert.equal(submitted.length, 1);
  assert.equal(submitted[0].url, "https://preprod.kalxas.rest/api/v0/tx/submit");
  st = await ledger.status({ network: "preprod", githubUserId: 42, accountCreatedAt: OLD });
  assert.equal(st.spentLovelaceToday, body.feeLovelace);
  assert.equal(st.txsRemaining, 14);
  // CSRF / origin still enforced on the happy path shape:
  assert.equal((await worker.fetch(req("https://turbo.cabol.dev/api/sponsor/lock", { method: "POST", cookie, csrf: false, body: { network: "preprod", flatHex: FLAT } }), env, {})).status, 403);
  assert.equal((await worker.fetch(req("https://turbo.cabol.dev/api/sponsor/lock", { method: "POST", cookie, origin: "https://evil.example", body: { network: "preprod", flatHex: FLAT } }), env, {})).status, 403);
});

test("sponsor lock+spend self-recycles; pre-eval failure is 422 at 0 tADA cost", async () => {
  let nowMs = Date.now();
  const { env, ledger } = await sponsorSetup({ now: () => nowMs });
  const cookie = await sessionCookie();
  const lockRes = await worker.fetch(req("https://turbo.cabol.dev/api/sponsor/lock", {
    method: "POST", cookie, body: { network: "preprod", flatHex: FLAT, datumHex: "d87980" },
  }), env, {});
  assert.equal(lockRes.status, 200);
  const lockBody = JSON.parse(await lockRes.text());
  assert.equal(lockBody.lockedLovelace, 2000000);
  nowMs += 16000;
  const spendRes = await worker.fetch(req("https://turbo.cabol.dev/api/sponsor/spend", {
    method: "POST", cookie,
    body: {
      network: "preprod", lockOutRef: lockBody.lockOutRef, flatHex: FLAT,
      redeemerHex: "d87980", datumHex: "d87980", exUnits: { mem: 200000, steps: 10000000 },
    },
  }), env, {});
  assert.equal(spendRes.status, 200);
  const spendBody = JSON.parse(await spendRes.text());
  assert.equal(spendBody.recycledLovelace, 2000000);
  assert.ok(spendBody.scriptDataHash);

  // Pre-eval failure: fresh user, eval reports a Plutus error trace.
  const failSetup = await sponsorSetup({ now: () => nowMs, evalResult: { ok: false, trace: "CEK: user error trace boom" } });
  const failCookie = await sessionCookie({ id: 43, login: "dev2", avatar_url: "", created_at: OLD });
  const failLock = await worker.fetch(req("https://turbo.cabol.dev/api/sponsor/lock", {
    method: "POST", cookie: failCookie, body: { network: "preprod", flatHex: FLAT, datumHex: "d87980" },
  }), failSetup.env, {});
  assert.equal(failLock.status, 200);
  const failLockBody = JSON.parse(await failLock.text());
  nowMs += 16000;
  const failSpend = await worker.fetch(req("https://turbo.cabol.dev/api/sponsor/spend", {
    method: "POST", cookie: failCookie,
    body: {
      network: "preprod", lockOutRef: failLockBody.lockOutRef, flatHex: FLAT,
      redeemerHex: "d87980", datumHex: "d87980", exUnits: { mem: 200000, steps: 10000000 },
    },
  }), failSetup.env, {});
  assert.equal(failSpend.status, 422);
  const failBody = JSON.parse(await failSpend.text());
  assert.match(failBody.trace || failBody.error, /boom/);
  const st = await failSetup.ledger.status({ network: "preprod", githubUserId: 43, accountCreatedAt: OLD });
  assert.equal(st.txsRemaining, 14, "only the successful lock was charged; failed spend cost 0 tADA");
  assert.equal(st.spentLovelaceToday, failLockBody.feeLovelace);

  // ExUnits over cap rejected before any lease/charge:
  nowMs += 16000;
  const bigUnits = await worker.fetch(req("https://turbo.cabol.dev/api/sponsor/spend", {
    method: "POST", cookie,
    body: { network: "mainnet", lockOutRef: lockBody.lockOutRef, flatHex: FLAT, exUnits: { mem: 99999999, steps: 1 } },
  }), env, {});
  assert.equal(bigUnits.status, 403);
});

test("sponsor endpoints are 503 (graceful offline hint payload) when seed unset", async () => {
  const { env } = await sponsorSetup();
  const noSeed = baseEnv({ _ledger: env._ledger, _deps: env._deps });
  delete noSeed.SPONSOR_SEED_PREVIEW;
  const cookie = await sessionCookie();
  const res = await worker.fetch(req("https://turbo.cabol.dev/api/sponsor/deploy-ref", {
    method: "POST", cookie, body: { network: "preview", flatHex: FLAT },
  }), noSeed, {});
  assert.equal(res.status, 503);
  const body = JSON.parse(await res.text());
  assert.equal(body.code, "SPONSOR_NOT_CONFIGURED");
});

test("worker router: unknown API 404, assets passthrough when bound", async () => {
  assert.equal((await worker.fetch(req("https://turbo.cabol.dev/api/nope"), baseEnv(), {})).status, 404);
  const env = baseEnv({ ASSETS: { fetch: async () => new Response("asset", { status: 200 }) } });
  const res = await worker.fetch(new Request("https://turbo.cabol.dev/index.html"), env, {});
  assert.equal(await res.text(), "asset");
});


