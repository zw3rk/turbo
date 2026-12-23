/* JS-hosted tool seam + breakpoint exports, compiled with
 * TURBO_C_WEB_TOOL_HOST (the Emscripten build flags). The host-off
 * NO_HOST behaviour stays covered by test_turbo_c_web_no_host.c.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#define _POSIX_C_SOURCE 200809L
#define _XOPEN_SOURCE 700
#define _DARWIN_C_SOURCE
#define TURBO_C_WEB_TOOL_HOST
#define TURBO_C_WEB_TESTING
#include <stdlib.h>
#include "../turbo_c_web.c"

#include <assert.h>
#include <string.h>

static TurboCJobOptions host_options_(void) {
  TurboCJobOptions options = {30000u, 80u, TURBO_C_OUTPUT_BYTES};
  return options;
}
int main(void) {
  uintptr_t handle = turbo_c_start_ex(80, 22, "cabol", 0u);
  TurboCWebSession *session;
  TurboCJob *job;
  const char *request;
  uint32_t id;
  uint32_t lines[20];
  uint32_t out[16];
  size_t i, count;
  assert(handle);
  session = turbo_c_web_session_(handle);
  assert(session && session->app);
  job = &session->app->job;

  /* No pending job: request is NULL, results refuse, breakpoints empty. */
  assert(turbo_c_tool_request(handle) == NULL);
  assert(turbo_c_tool_result(handle, 1u, 0, "x") == -1);
  assert(turbo_c_get_breakpoints(handle, out, 16u) == 0u);

  /* Compile verb parks in PENDING_HOST with a JSON request. */
  assert(turbo_c_job_start_verb_(job, "karda", "-O3 --source-map", "compile",
                                 "/workspace/escrow.karda",
                                 "/workspace/escrow.uplc", host_options_(),
                                 100u) == TURBO_C_OK);
  assert(job->state == TURBO_C_JOB_PENDING_HOST);
  request = turbo_c_tool_request(handle);
  assert(request != NULL);
  assert(strstr(request, "\"cli\":\"karda\"") != NULL);
  assert(strstr(request, "\"verb\":\"compile\"") != NULL);
  assert(strstr(request, "\"file\":\"/workspace/escrow.karda\"") != NULL);
  assert(strstr(request, "\"out\":\"/workspace/escrow.uplc\"") != NULL);
  assert(strstr(request, "\"argv\":[\"karda\",\"compile\"") != NULL);
  id = job->host_id;
  assert(id != 0u);

  /* Poll while pending stays pending (before the deadline). */
  assert(turbo_c_job_poll(job, 116u) == TURBO_C_OK);
  assert(job->state == TURBO_C_JOB_PENDING_HOST);

  /* Stale ids refuse without touching the pending job. */
  assert(turbo_c_tool_result(handle, id + 1u, 0, "nope") == -1);
  assert(job->state == TURBO_C_JOB_PENDING_HOST);

  /* Correct result completes the job with the host stdout. */
  assert(turbo_c_tool_result(handle, id, 0, "Success: 0 errors\n") == 0);
  assert(job->state == TURBO_C_JOB_DONE);
  assert(job->outcome == TURBO_C_JOB_EXITED && job->exit_code == 0);
  assert(job->output_len == strlen("Success: 0 errors\n"));
  assert(!memcmp(job->output, "Success: 0 errors\n", job->output_len));
  assert(turbo_c_tool_request(handle) == NULL);
  assert(turbo_c_job_release(job) == TURBO_C_OK);

  /* Failure result keeps the nonzero exit code for the dock path. */
  assert(turbo_c_job_start_verb_(
             job, "cabol", "-O3", "compile", "/workspace/escrow.cabol",
             "/workspace/escrow.uplc", host_options_(), 200u) == TURBO_C_OK);
  assert(turbo_c_tool_result(handle, job->host_id, 3, "error: bad\n") == 0);
  assert(job->state == TURBO_C_JOB_DONE && job->exit_code == 3);
  assert(turbo_c_job_release(job) == TURBO_C_OK);

  /* An unanswered host job times out at its deadline. */
  assert(turbo_c_job_start_verb_(job, "karda", "-O3", "cost",
                                 "/workspace/escrow.karda", NULL,
                                 host_options_(), 1000u) == TURBO_C_OK);
  assert(job->state == TURBO_C_JOB_PENDING_HOST);
  assert(turbo_c_job_poll(job, 1000u + 30000u) == TURBO_C_OK);
  assert(job->state == TURBO_C_JOB_DONE);
  assert(job->outcome == TURBO_C_JOB_TIMED_OUT);
  assert(turbo_c_job_release(job) == TURBO_C_OK);

  /* Export verb records verb=export for the bundle path. */
  assert(turbo_c_job_start_verb_(job, "karda", NULL, "export",
                                 "/workspace/escrow.karda", NULL,
                                 host_options_(), 40000u) == TURBO_C_OK);
  request = turbo_c_tool_request(handle);
  assert(request != NULL && strstr(request, "\"verb\":\"export\"") != NULL);
  assert(turbo_c_job_cancel(job, 40016u) == TURBO_C_OK);
  assert(job->state == TURBO_C_JOB_DONE);
  assert(job->outcome == TURBO_C_JOB_CANCELLED);
  assert(turbo_c_job_release(job) == TURBO_C_OK);

  /* Chain verbs park with structured params in the JSON request
   * (native C dialog -> JS backend): keys/values JSON-escaped. */
  assert(turbo_c_job_start_chain_(
             job, "chain-spend", "/workspace/escrow.cabol",
             "network=preprod\ntransport=wallet\nutxo=abc#0\ndatum={\"a\":1}\n",
             host_options_(), 50000u) == TURBO_C_OK);
  assert(job->state == TURBO_C_JOB_PENDING_HOST);
  request = turbo_c_tool_request(handle);
  assert(request != NULL);
  assert(strstr(request, "\"verb\":\"chain-spend\"") != NULL);
  assert(strstr(request, "\"params\":{\"network\":\"preprod\"") != NULL);
  assert(strstr(request, "\"transport\":\"wallet\"") != NULL);
  assert(strstr(request, "\"datum\":\"{\\\"a\\\":1}\"") != NULL);
  assert(turbo_c_tool_result(handle, job->host_id, 0,
                             "status=ok\ntx_hash=abc\n") == 0);
  assert(job->state == TURBO_C_JOB_DONE);
  assert(turbo_c_job_release(job) == TURBO_C_OK);
  /* Oversized params refuse without parking a job. */
  {
    static char big[4096];
    memset(big, 'x', sizeof big - 1u);
    big[sizeof big - 1u] = '\0';
    assert(turbo_c_job_start_chain_(job, "chain-submit", "escrow.cabol", big,
                                    host_options_(), 60000u) != TURBO_C_OK);
    assert(job->state == TURBO_C_JOB_IDLE);
  }

  /* Breakpoints: zeros dropped, count capped at 16, get truncates to cap. */
  lines[0] = 3u;
  lines[1] = 0u;
  lines[2] = 7u;
  for (i = 3u; i < 20u; ++i)
    lines[i] = (uint32_t)(i + 100u);
  turbo_c_set_breakpoints(handle, lines, 20u);
  count = turbo_c_get_breakpoints(handle, out, 16u);
  assert(count == 16u);
  assert(out[0] == 3u && out[1] == 7u);
  assert(turbo_c_get_breakpoints(handle, out, 2u) == 16u);
  assert(out[0] == 3u && out[1] == 7u);
  assert(turbo_c_get_breakpoints(handle, NULL, 0u) == 16u);
  turbo_c_set_breakpoints(handle, NULL, 0u);
  assert(turbo_c_get_breakpoints(handle, out, 16u) == 0u);

  /* Bad handles refuse cleanly. */
  assert(turbo_c_tool_request((uintptr_t)0) == NULL);
  assert(turbo_c_tool_result((uintptr_t)0, 1u, 0, "x") == -1);
  turbo_c_set_breakpoints((uintptr_t)0, lines, 3u);
  assert(turbo_c_get_breakpoints((uintptr_t)0, out, 16u) == 0u);

  turbo_c_stop(handle);
  puts("turbo_c_web tool host: request/result/breakpoints PASS");
  return 0;
}
