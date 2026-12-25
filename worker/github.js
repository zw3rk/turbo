// SPDX-License-Identifier: Apache-2.0
/* Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
//
// GitHub App OAuth (login/callback/me/logout) + safe Pull/Push/PR via the
// Git Data API. Zero npm dependencies; the OAuth access token lives only
// in the AES-GCM sealed HttpOnly session cookie (crypto.js) and is never
// serialized into any JSON response.

import {
  SESSION_COOKIE, OAUTH_COOKIE, createPkce, randomHex, timingSafeEqual,
  parseCookies, serializeCookie, clearCookie, sealJson, unsealJson,
  getSession, setSessionCookie, checkMutatingRequest, jsonResponse,
  readJsonBody, accountAgeDays, isSponsorEligibleUser, bytesToBase64Url,
  base64UrlToBytes,
} from "./crypto.js";

export const SUPPORTED_EXTENSIONS = Object.freeze([
  ".cabol", ".pascard", ".abas", ".clog", ".karda", ".upc", ".upql",
  ".ada", ".4th", ".lama", ".lina", ".atalk", ".m",
]);
const MAX_FILES = 64;
const MAX_FILE_BYTES = 1024 * 1024;
const MAX_TOTAL_BYTES = 2 * 1024 * 1024;
const te = new TextEncoder();

export function isSupportedGitHubPath(path) {
  const base = String(path || "").split("/").pop().toLowerCase();
  if (!base || base.includes("\\")) return false;
  if (base === "readme.md" || base === "cabol.toml") return true;
  if (base.endsWith(".json") || base.endsWith(".uplc")) return true;
  return SUPPORTED_EXTENSIONS.some(ext => base.endsWith(ext));
}
export function validateGitHubPath(path) {
  if (typeof path !== "string" || !path || path.length > 1024 || path.includes("\0") ||
      path.startsWith("/") || path.endsWith("/") || path.includes("\\")) {
    throw new Error(`github: non-canonical path ${JSON.stringify(path)}`);
  }
  const parts = path.split("/");
  if (parts.length > 8 || parts.some(p => !p || p === "." || p === "..")) {
    throw new Error(`github: non-canonical path ${JSON.stringify(path)}`);
  }
  return path;
}
function normalizeRootDir(rootDir) {
  const r = String(rootDir || "").replace(/^\/+/, "").replace(/\/+$/, "");
  if (r) validateGitHubPath(r);
  return r;
}

export class GitHubError extends Error {
  constructor(message, status = 502, body = null) {
    super(message);
    this.status = status;
    this.body = body;
  }
}
function apiBase(env) { return String(env?.GITHUB_API_URL || "https://api.github.com").replace(/\/+$/, ""); }
async function ghFetch(fetchFn, token, env, path, { method = "GET", body } = {}) {
  const res = await fetchFn(`${apiBase(env)}${path}`, {
    method,
    headers: {
      accept: "application/vnd.github+json",
      authorization: `Bearer ${token}`,
      "x-github-api-version": "2022-11-28",
      "user-agent": "turbo-cabol-dev",
      ...(body !== undefined ? { "content-type": "application/json" } : {}),
    },
    ...(body !== undefined ? { body: JSON.stringify(body) } : {}),
  });
  let data = null;
  try { data = await res.json(); } catch { data = null; }
  if (!res.ok) {
    const msg = data?.message || `GitHub API ${method} ${path} failed with HTTP ${res.status}`;
    throw new GitHubError(msg, res.status === 404 ? 404 : 502, data);
  }
  return data;
}
const seg = s => String(s).split("/").map(encodeURIComponent).join("/");
const b64encodeBytes = bytes => bytesToBase64Url(bytes).replaceAll("-", "+").replaceAll("_", "/");

// ------------------------------------------------------------------- pull
export async function pullFromGitHub({ fetchFn = fetch, token, env = {}, owner, repo, branch, rootDir = "" }) {
  if (!owner || !repo) throw new GitHubError("owner and repo are required", 400);
  const br = branch || "main";
  const root = normalizeRootDir(rootDir);
  const head = await ghFetch(fetchFn, token, env, `/repos/${seg(owner)}/${seg(repo)}/commits/${seg(br)}`);
  const headSha = head?.sha;
  const tree = await ghFetch(fetchFn, token, env, `/repos/${seg(owner)}/${seg(repo)}/git/trees/${seg(br)}?recursive=1`);
  const entries = (tree?.tree || []).filter(e => e.type === "blob" && e.path);
  const eligible = [];
  for (const e of entries) {
    let p = e.path;
    if (root) {
      if (p !== root && !p.startsWith(`${root}/`)) continue;
      p = p === root ? "" : p.slice(root.length + 1);
      if (!p) continue;
    }
    if (!isSupportedGitHubPath(p)) continue;
    validateGitHubPath(p);
    eligible.push({ ...e, relPath: p });
  }
  if (eligible.length > MAX_FILES) throw new GitHubError(`pull exceeds the ${MAX_FILES}-file workspace cap (${eligible.length} eligible files)`, 409);
  let total = 0;
  const files = [];
  const fileShas = {};
  for (const e of eligible) {
    if (typeof e.size === "number" && e.size > MAX_FILE_BYTES) throw new GitHubError(`pull file ${e.relPath} exceeds the 1 MiB cap`, 409);
    const blob = e.sha ? await ghFetch(fetchFn, token, env, `/repos/${seg(owner)}/${seg(repo)}/git/blobs/${e.sha}`) : null;
    let data;
    if (blob?.content) data = base64UrlToBytes(blob.content.replace(/\s+/g, ""));
    else {
      const content = await ghFetch(fetchFn, token, env, `/repos/${seg(owner)}/${seg(repo)}/contents/${seg(e.path)}?ref=${encodeURIComponent(br)}`);
      data = base64UrlToBytes(String(content?.content || "").replace(/\s+/g, ""));
    }
    if (data.length > MAX_FILE_BYTES) throw new GitHubError(`pull file ${e.relPath} exceeds the 1 MiB cap`, 409);
    total += data.length;
    if (total > MAX_TOTAL_BYTES) throw new GitHubError("pull exceeds the 2 MiB total workspace cap", 409);
    files.push({ path: e.relPath, data: new TextDecoder().decode(data) });
    fileShas[e.relPath] = e.sha || "";
  }
  return { headSha, files, fileShas, branch: br, owner, repo, rootDir: root };
}

// ------------------------------------------------------------------- push
export function shortId(nBytes = 4) { return randomHex(nBytes); }
function normalizePushFiles(files, rootDir) {
  if (!Array.isArray(files) || files.length === 0) throw new GitHubError("push requires at least one file", 400);
  if (files.length > MAX_FILES) throw new GitHubError(`push exceeds the ${MAX_FILES}-file workspace cap`, 409);
  let total = 0;
  return files.map(f => {
    const rel = validateGitHubPath(f.path);
    const full = rootDir ? `${rootDir}/${rel}` : rel;
    const data = f.data instanceof Uint8Array ? f.data : te.encode(String(f.data ?? ""));
    if (data.length > MAX_FILE_BYTES) throw new GitHubError(`push file ${rel} exceeds the 1 MiB cap`, 409);
    total += data.length;
    if (total > MAX_TOTAL_BYTES) throw new GitHubError("push exceeds the 2 MiB total workspace cap", 409);
    return { path: rel, fullPath: validateGitHubPath(full), data };
  });
}
async function commitTreeSha(fetchFn, token, env, owner, repo, commitSha) {
  const c = await ghFetch(fetchFn, token, env, `/repos/${seg(owner)}/${seg(repo)}/commits/${seg(commitSha)}`);
  return c?.commit?.tree?.sha || null;
}
async function remoteTreeEntries(fetchFn, token, env, owner, repo, commitSha, rootDir) {
  const treeSha = await commitTreeSha(fetchFn, token, env, owner, repo, commitSha);
  if (!treeSha) return [];
  const tree = await ghFetch(fetchFn, token, env, `/repos/${seg(owner)}/${seg(repo)}/git/trees/${treeSha}?recursive=1`);
  const out = [];
  for (const e of tree?.tree || []) {
    if (e.type !== "blob") continue;
    let p = e.path;
    if (rootDir) {
      if (!p.startsWith(`${rootDir}/`)) continue;
      p = p.slice(rootDir.length + 1);
    }
    out.push({ path: p, sha: e.sha });
  }
  return out;
}
export async function pushToGitHub({
  fetchFn = fetch, token, env = {}, owner, repo, branch, rootDir = "",
  baseCommitSha = null, baseFileShas = {}, files, message = "Turbo update", createPr = false,
}) {
  if (!owner || !repo) throw new GitHubError("owner and repo are required", 400);
  const br = branch || "main";
  const root = normalizeRootDir(rootDir);
  const prepared = normalizePushFiles(files, root);
  let remoteHeadSha = null;
  try {
    const ref = await ghFetch(fetchFn, token, env, `/repos/${seg(owner)}/${seg(repo)}/git/ref/heads/${seg(br)}`);
    remoteHeadSha = ref?.object?.sha || null;
  } catch (e) {
    if (e.status !== 404) throw e;
  }
  const diverged = Boolean(baseCommitSha && remoteHeadSha && remoteHeadSha !== baseCommitSha);
  if (diverged && !createPr) {
    const remote = await remoteTreeEntries(fetchFn, token, env, owner, repo, remoteHeadSha, root);
    const changedPaths = remote.filter(e => (baseFileShas[e.path] || "") !== (e.sha || "")).map(e => e.path);
    return { ok: false, conflict: true, remoteHeadSha, changedPaths };
  }
  let targetBranch = br;
  let baseSha = diverged ? remoteHeadSha : (baseCommitSha || remoteHeadSha);
  if (diverged && createPr) {
    targetBranch = `turbo/update-${shortId(4)}`;
    await ghFetch(fetchFn, token, env, `/repos/${seg(owner)}/${seg(repo)}/git/refs`, {
      method: "POST", body: { ref: `refs/heads/${targetBranch}`, sha: remoteHeadSha },
    });
  }
  let baseTreeSha = null;
  if (baseSha) baseTreeSha = await commitTreeSha(fetchFn, token, env, owner, repo, baseSha);
  const treeEntries = [];
  for (const f of prepared) {
    const blob = await ghFetch(fetchFn, token, env, `/repos/${seg(owner)}/${seg(repo)}/git/blobs`, {
      method: "POST", body: { content: b64encodeBytes(f.data), encoding: "base64" },
    });
    treeEntries.push({ path: f.fullPath, mode: "100644", type: "blob", sha: blob.sha });
  }
  const tree = await ghFetch(fetchFn, token, env, `/repos/${seg(owner)}/${seg(repo)}/git/trees`, {
    method: "POST", body: { base_tree: baseTreeSha || undefined, tree: treeEntries },
  });
  const commit = await ghFetch(fetchFn, token, env, `/repos/${seg(owner)}/${seg(repo)}/git/commits`, {
    method: "POST",
    body: { message: String(message || "Turbo update"), tree: tree.sha, parents: baseSha ? [baseSha] : [] },
  });
  await ghFetch(fetchFn, token, env, `/repos/${seg(owner)}/${seg(repo)}/git/refs/heads/${seg(targetBranch)}`, {
    method: "PATCH", body: { sha: commit.sha, force: false },
  });
  let pr = null;
  if (diverged && createPr) {
    const created = await ghFetch(fetchFn, token, env, `/repos/${seg(owner)}/${seg(repo)}/pulls`, {
      method: "POST",
      body: { title: String(message || "Turbo update").split("\n")[0].slice(0, 200) || "Turbo update", head: targetBranch, base: br },
    });
    pr = { number: created.number, url: created.html_url || created.url, branch: targetBranch };
  }
  return { ok: true, commitSha: commit.sha, branch: targetBranch, pr, remoteHeadSha };
}
export async function listRepos({ fetchFn = fetch, token, env = {} }) {
  const repos = await ghFetch(fetchFn, token, env, `/user/repos?per_page=100&sort=updated`);
  return (Array.isArray(repos) ? repos : []).map(r => ({
    id: r.id, name: r.name, fullName: r.full_name, owner: r.owner?.login,
    private: Boolean(r.private), defaultBranch: r.default_branch,
  }));
}
export async function listBranches({ fetchFn = fetch, token, env = {}, owner, repo }) {
  const branches = await ghFetch(fetchFn, token, env, `/repos/${seg(owner)}/${seg(repo)}/branches?per_page=100`);
  return (Array.isArray(branches) ? branches : []).map(b => ({ name: b.name, sha: b.commit?.sha }));
}

// ---------------------------------------------------------------- handlers
function clientId(env) { return env.GITHUB_APP_CLIENT_ID || env.GITHUB_CLIENT_ID || ""; }
function redirectUri(request, env) {
  if (env.GITHUB_REDIRECT_URI) return env.GITHUB_REDIRECT_URI;
  const url = new URL(request.url);
  return `${url.origin}/api/auth/github/callback`;
}
export async function githubLogin(request, env = {}, { pkce = createPkce } = {}) {
  const id = clientId(env);
  if (!id) return jsonResponse({ error: "github_not_configured", detail: "GITHUB_APP_CLIENT_ID is not configured on the Worker." }, 503);
  const { verifier, challenge } = await pkce();
  const state = randomHex(32);
  const payload = { state, verifier };
  const cookieValue = env.SESSION_AEAD_KEY
    ? await sealJson(env.SESSION_AEAD_KEY, payload)
    : bytesToBase64Url(te.encode(JSON.stringify(payload)));
  const params = new URLSearchParams({
    client_id: id, redirect_uri: redirectUri(request, env), state,
    code_challenge: challenge, code_challenge_method: "S256",
  });
  return new Response(null, {
    status: 302,
    headers: {
      location: `https://github.com/login/oauth/authorize?${params}`,
      "set-cookie": serializeCookie(OAUTH_COOKIE, cookieValue, { maxAge: 600 }),
      "cache-control": "no-store",
    },
  });
}
async function readOauthCookie(request, env) {
  const raw = parseCookies(request).get(OAUTH_COOKIE);
  if (!raw) return null;
  try {
    return env.SESSION_AEAD_KEY
      ? await unsealJson(env.SESSION_AEAD_KEY, raw)
      : JSON.parse(new TextDecoder().decode(base64UrlToBytes(raw)));
  } catch { return null; }
}
export async function githubCallback(request, env = {}, { fetchFn = fetch } = {}) {
  const url = new URL(request.url);
  const code = url.searchParams.get("code");
  const state = url.searchParams.get("state") || "";
  const saved = await readOauthCookie(request, env);
  if (!code || !saved?.state || !timingSafeEqual(state, saved.state)) {
    return jsonResponse({ error: "invalid_oauth_state" }, 400, { "set-cookie": clearCookie(OAUTH_COOKIE) });
  }
  const id = clientId(env);
  const secret = env.GITHUB_APP_CLIENT_SECRET || env.GITHUB_CLIENT_SECRET || "";
  if (!id || !secret) return jsonResponse({ error: "github_not_configured" }, 503);
  const exchange = await fetchFn("https://github.com/login/oauth/access_token", {
    method: "POST",
    headers: { accept: "application/json", "content-type": "application/json" },
    body: JSON.stringify({ client_id: id, client_secret: secret, code, code_verifier: saved.verifier, redirect_uri: redirectUri(request, env) }),
  });
  let tokenData = null;
  try { tokenData = await exchange.json(); } catch { tokenData = null; }
  if (!exchange.ok || !tokenData?.access_token) {
    return jsonResponse({ error: "oauth_exchange_failed", detail: tokenData?.error_description || tokenData?.error || "token exchange failed" }, 400);
  }
  const userRes = await fetchFn(`${apiBase(env)}/user`, {
    headers: { accept: "application/vnd.github+json", authorization: `Bearer ${tokenData.access_token}`, "user-agent": "turbo-cabol-dev" },
  });
  let userRaw = null;
  try { userRaw = await userRes.json(); } catch { userRaw = null; }
  if (!userRes.ok || !userRaw?.id) return jsonResponse({ error: "oauth_user_fetch_failed" }, 502);
  const user = { id: userRaw.id, login: userRaw.login, avatar_url: userRaw.avatar_url || "", created_at: userRaw.created_at || "" };
  const session = {
    access_token: tokenData.access_token,
    refresh_token: tokenData.refresh_token || "",
    expires_at: tokenData.expires_in ? Math.floor(Date.now() / 1000) + Number(tokenData.expires_in) : null,
    user,
  };
  const maxAge = tokenData.expires_in ? Math.min(Number(tokenData.expires_in), 7 * 24 * 3600) : 8 * 3600;
  const sessionCookie = await setSessionCookie(session, env, maxAge);
  const headers = new Headers({
    location: env.TURBO_POST_LOGIN_URL || "/",
    "cache-control": "no-store",
  });
  headers.append("set-cookie", sessionCookie);
  headers.append("set-cookie", clearCookie(OAUTH_COOKIE));
  return new Response(null, { status: 303, headers });
}
export async function authMe(request, env = {}) {
  const session = await getSession(request, env);
  if (!session?.user) return jsonResponse({ authenticated: false }, 401);
  const { accountAgeDays: age, eligible } = isSponsorEligibleUser(session.user, env);
  return jsonResponse({
    authenticated: true,
    user: { id: session.user.id, login: session.user.login, avatar_url: session.user.avatar_url || "", created_at: session.user.created_at || "" },
    accountAgeDays: age,
    eligibleForSponsor: eligible,
  }, 200, { "cache-control": "no-store" });
}
export async function authLogout(request, env = {}) {
  const guard = checkMutatingRequest(request, env);
  if (guard) return guard;
  return jsonResponse({ ok: true }, 200, { "set-cookie": clearCookie(SESSION_COOKIE), "cache-control": "no-store" });
}
async function requireSession(request, env) {
  const session = await getSession(request, env);
  if (!session?.access_token) return { error: jsonResponse({ error: "unauthorized" }, 401) };
  return { session };
}
function errResponse(e) {
  if (e instanceof GitHubError) return jsonResponse({ error: e.message, status: e.status }, e.status >= 400 && e.status < 600 ? e.status : 502);
  return jsonResponse({ error: String(e?.message || e) }, 500);
}
export async function githubRepos(request, env = {}, { fetchFn = fetch } = {}) {
  const { session, error } = await requireSession(request, env);
  if (error) return error;
  try { return jsonResponse({ repos: await listRepos({ fetchFn, token: session.access_token, env }) }); }
  catch (e) { return errResponse(e); }
}
export async function githubBranches(request, env = {}, { fetchFn = fetch } = {}) {
  const { session, error } = await requireSession(request, env);
  if (error) return error;
  const url = new URL(request.url);
  const owner = url.searchParams.get("owner"), repo = url.searchParams.get("repo");
  if (!owner || !repo) return jsonResponse({ error: "owner and repo query parameters are required" }, 400);
  try { return jsonResponse({ branches: await listBranches({ fetchFn, token: session.access_token, env, owner, repo }) }); }
  catch (e) { return errResponse(e); }
}
export async function githubPull(request, env = {}, { fetchFn = fetch } = {}) {
  const guard = checkMutatingRequest(request, env);
  if (guard) return guard;
  const { session, error } = await requireSession(request, env);
  if (error) return error;
  const body = await readJsonBody(request);
  if (!body?.owner || !body?.repo) return jsonResponse({ error: "owner and repo are required" }, 400);
  try {
    const result = await pullFromGitHub({ fetchFn, token: session.access_token, env, owner: body.owner, repo: body.repo, branch: body.branch, rootDir: body.rootDir || "" });
    return jsonResponse(result);
  } catch (e) { return errResponse(e); }
}
export async function githubPush(request, env = {}, { fetchFn = fetch } = {}) {
  const guard = checkMutatingRequest(request, env);
  if (guard) return guard;
  const { session, error } = await requireSession(request, env);
  if (error) return error;
  const body = await readJsonBody(request);
  if (!body?.owner || !body?.repo || !Array.isArray(body.files)) return jsonResponse({ error: "owner, repo and files[] are required" }, 400);
  try {
    const result = await pushToGitHub({
      fetchFn, token: session.access_token, env,
      owner: body.owner, repo: body.repo, branch: body.branch, rootDir: body.rootDir || "",
      baseCommitSha: body.baseCommitSha || null, baseFileShas: body.baseFileShas || {},
      files: body.files, message: body.message || "Turbo update", createPr: Boolean(body.createPr),
    });
    return jsonResponse(result, result.conflict ? 409 : 200);
  } catch (e) { return errResponse(e); }
}
export { SESSION_COOKIE, OAUTH_COOKIE };

