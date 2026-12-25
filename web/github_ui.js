// SPDX-License-Identifier: Apache-2.0
/* Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
//
// Browser GitHub client + Turbo Git menu wiring. Tokens never reach this
// code: every call is same-origin to the Worker, which holds the GitHub
// token inside the HttpOnly __Host-turbo_session cookie. Mutating calls
// carry X-Turbo-CSRF: 1 (enforced Worker-side together with Origin).

import { gitStatusLabel, computeFileShas } from "./projects.js";

export const GIT_MENU_ITEMS = Object.freeze([
  Object.freeze({ id: "login", label: "Login with GitHub" }),
  Object.freeze({ id: "projects", label: "Projects" }),
  Object.freeze({ id: "pull", label: "Pull from GitHub" }),
  Object.freeze({ id: "push", label: "Push / Open PR" }),
  Object.freeze({ id: "logout", label: "Logout" }),
]);
export const GITHUB_LOGIN_URL = "/api/auth/github/login";
export function formatSyncStatus(gitMeta, currentFileShas) {
  return gitStatusLabel(gitMeta, currentFileShas);
}

async function parseBody(res) {
  try { return await res.json(); } catch { return null; }
}
export function createGitHubClient({
  fetchFn = (...a) => globalThis.fetch(...a),
  navigate = url => { globalThis.location.href = url; },
  confirmOverwrite = null,
  onLocalModified = null,
  onConflict = null,
  applyPull = null,
} = {}) {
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
      const err = new Error(data?.error || `GitHub request failed (${res.status})`);
      err.status = res.status;
      err.body = data;
      err.data = data;
      throw err;
    }
    return data;
  }
  const client = {
    login() { navigate(GITHUB_LOGIN_URL); },
    me: () => request("/api/auth/me"),
    logout: () => request("/api/auth/logout", { method: "POST", body: {} }),
    repos: () => request("/api/github/repos"),
    branches: (owner, repo) => request(`/api/github/branches?owner=${encodeURIComponent(owner)}&repo=${encodeURIComponent(repo)}`),
    async pull(opts = {}) {
      const result = await request("/api/github/pull", { method: "POST", body: opts });
      if (onLocalModified && confirmOverwrite) {
        const dirty = await onLocalModified(result);
        if (dirty) {
          const choice = await confirmOverwrite(result);
          if (choice === "keep") return { cancelled: true, reason: "kept-local", result };
          if (choice === "save-as") await onLocalModified(result, { saveAsNew: true });
        }
      }
      if (applyPull) await applyPull(result);
      return result;
    },
    async push(opts = {}) {
      try {
        return await request("/api/github/push", { method: "POST", body: opts });
      } catch (e) {
        if (e.status === 409 && e.body?.conflict) {
          const conflict = {
            conflict: true,
            remoteHeadSha: e.body.remoteHeadSha,
            changedPaths: e.body.changedPaths || [],
          };
          if (onConflict) {
            return onConflict({
              ...conflict,
              openPr: () => client.push({ ...opts, createPr: true }),
              pullLatest: () => client.pull({
                owner: opts.owner, repo: opts.repo, branch: opts.branch, rootDir: opts.rootDir || "",
              }),
            });
          }
          return conflict;
        }
        throw e;
      }
    },
  };
  return client;
}

function valueOf(doc, selector) {
  const el = doc.querySelector(selector);
  return el ? String(el.value || "").trim() : "";
}
export function initGitHubUI({
  document: doc = globalThis.document,
  client,
  projectsStore = null,
  getPushPayload = null,
  applyPull = null,
  onStatus = () => {},
} = {}) {
  if (!doc || !client) return null;
  const byId = id => doc.querySelector(`#${id}`);
  async function refreshMe() {
    const el = byId("git-status");
    try {
      const me = await client.me();
      if (el) el.textContent = me.authenticated ? `@${me.user?.login || ""} · age ${me.accountAgeDays ?? "?"}d` : "Not logged in";
      return me;
    } catch {
      if (el) el.textContent = "GitHub offline (Worker not configured?)";
      return null;
    }
  }
  byId("git-login")?.addEventListener("click", () => client.login());
  byId("git-logout")?.addEventListener("click", async () => {
    try { await client.logout(); } catch { /* refresh below reports state */ }
    await refreshMe();
  });
  byId("git-pull")?.addEventListener("click", async () => {
    try {
      const active = projectsStore ? await projectsStore.getActive() : null;
      const result = await client.pull({
        owner: valueOf(doc, "#git-owner") || active?.git?.owner || "",
        repo: valueOf(doc, "#git-repo") || active?.git?.repo || "",
        branch: valueOf(doc, "#git-branch") || active?.git?.branch || "main",
        rootDir: active?.git?.rootDir || "",
      });
      if (result?.cancelled) { onStatus("Pull cancelled; local files kept."); return; }
      if (applyPull) await applyPull(result);
      if (projectsStore && active) {
        await projectsStore.setGitMeta(active.id, {
          owner: result.owner, repo: result.repo, branch: result.branch,
          rootDir: result.rootDir || "", baseCommitSha: result.headSha, fileShas: result.fileShas || {},
        });
        const saved = await projectsStore.get(active.id);
        await projectsStore.save(active.id, saved.workspace);
      }
      onStatus(`Pulled ${(result.files || []).length} file(s) · SYNCED @${String(result.headSha || "").slice(0, 7)}`);
    } catch (e) { onStatus(`Pull failed: ${e.message}`); }
    await refreshMe();
  });
  byId("git-push")?.addEventListener("click", async () => {
    try {
      const payload = getPushPayload ? await getPushPayload() : null;
      if (!payload) throw new Error("nothing to push yet (open the workspace first)");
      const result = await client.push({
        ...payload,
        owner: valueOf(doc, "#git-owner") || payload.owner || "",
        repo: valueOf(doc, "#git-repo") || payload.repo || "",
        branch: valueOf(doc, "#git-branch") || payload.branch || "main",
      });
      if (result?.conflict) {
        onStatus(`Push conflict: remote changed ${result.changedPaths?.join(", ") || "files"}`);
        return;
      }
      if (projectsStore && result?.ok) {
        const active = await projectsStore.getActive();
        if (active) {
          await projectsStore.setGitMeta(active.id, {
            owner: payload.owner || valueOf(doc, "#git-owner"), repo: payload.repo || valueOf(doc, "#git-repo"),
            branch: payload.branch || "main", rootDir: payload.rootDir || "",
            baseCommitSha: result.commitSha,
            fileShas: computeFileShas(payload.files || []),
          });
        }
      }
      onStatus(result?.pr ? `Opened PR #${result.pr.number} on ${result.pr.branch}` : `Pushed ${String(result?.commitSha || "").slice(0, 7)}`);
    } catch (e) { onStatus(`Push failed: ${e.message}`); }
    await refreshMe();
  });
  void refreshMe();
  return { refreshMe };
}
