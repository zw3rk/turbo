// SPDX-License-Identifier: Apache-2.0
/* Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
//
// turbo.cabol.dev hybrid Worker: same-origin GitHub App OAuth, safe
// Pull/Push/PR proxy, BEAN-sponsored preprod/preview relayer, and static
// assets passthrough. Zero npm runtime dependencies.

import {
  githubLogin, githubCallback, authMe, authLogout,
  githubRepos, githubBranches, githubPull, githubPush,
} from "./github.js";
import { handleSponsorRequest } from "./sponsor.js";
import { jsonResponse } from "./crypto.js";

export { SponsorLedgerDO, SponsorLedgerDO as SponsorLedger } from "./sponsor.js";

export default {
  async fetch(request, env = {}, ctx = {}) {
    const url = new URL(request.url);
    const path = url.pathname;
    const deps = env._deps || {};
    try {
      if (path === "/api/auth/github/login" && request.method === "GET") return await githubLogin(request, env, deps);
      if (path === "/api/auth/github/callback" && request.method === "GET") return await githubCallback(request, env, deps);
      if (path === "/api/auth/me" && request.method === "GET") return await authMe(request, env);
      if (path === "/api/auth/logout" && request.method === "POST") return await authLogout(request, env);
      if (path === "/api/github/repos" && request.method === "GET") return await githubRepos(request, env, deps);
      if (path === "/api/github/branches" && request.method === "GET") return await githubBranches(request, env, deps);
      if (path === "/api/github/pull" && request.method === "POST") return await githubPull(request, env, deps);
      if (path === "/api/github/push" && request.method === "POST") return await githubPush(request, env, deps);
      if (path.startsWith("/api/sponsor/")) return await handleSponsorRequest(request, env, deps);
      if (path.startsWith("/api/")) return jsonResponse({ error: "unknown_api_route" }, 404);
    } catch (e) {
      return jsonResponse({ error: String(e?.message || e) }, 500);
    }
    if (env.ASSETS?.fetch) return env.ASSETS.fetch(request);
    return jsonResponse({ error: "not_found", detail: "Static assets are not bound to this Worker." }, 404);
  },
};
