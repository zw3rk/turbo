/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#define _POSIX_C_SOURCE 200809L
#define _XOPEN_SOURCE 700
#define _DARWIN_C_SOURCE
#include "../../examples/turbo_c_web.c"

#include <assert.h>
#include <sys/stat.h>
#include <unistd.h>

static size_t file_text(SampleApp *app, char *out, size_t cap) {
  TimuiBorlandTextSnapshot snap;
  assert(app->file_count == 1u);
  assert(timui_borland_text_snapshot(app->files[0].text, &snap) ==
         TIMUI_BORLAND_OK);
  assert(snap.bytes.len < cap);
  memcpy(out, snap.bytes.ptr, snap.bytes.len);
  out[snap.bytes.len] = '\0';
  return snap.bytes.len;
}

static void start_and_check(const char *expected, size_t expected_len) {
  uintptr_t handle = turbo_c_start(80, 22);
  TurboCWebSession *session;
  char text[256];
  assert(handle != 0);
  session = turbo_c_web_session_(handle);
  assert(session->app->args.compile_timeout_ms == 30000u);
  assert(session->app->args.frames == 0u && !session->app->args.demo);
  assert(session->app->profile == &sample_profile_turbo_c_);
  assert(session->app->args.path == sample_profile_turbo_c_.default_filename);
  assert(session->app->tty_session && session->app->run_supported);
  assert(session->app->input_pipe[0] == -1 && session->app->input_pipe[1] == -1);
  assert(session->app->job.state == TURBO_C_JOB_IDLE &&
         session->app->job.pipe_fd == -1);
  assert(session->app->ed.job.state == TURBO_C_JOB_IDLE &&
         session->app->ed.job.pipe_fd == -1);
  assert(session->app->lsp_job.state == TURBO_C_JOB_IDLE &&
         session->app->lsp_job.pipe_fd == -1);
  assert(session->app->dbg.job.state == TURBO_C_JOB_IDLE &&
         session->app->dbg.job.pipe_fd == -1);
  assert(session->app->run.job.state == TURBO_C_JOB_IDLE &&
         session->app->run.job.pipe_fd == -1);
  assert(session->app->context_initialized &&
         session->app->scratch_initialized &&
         session->app->scratch.capacity == 128u * 1024u);
  assert(turbo_c_frame(handle) == 0);
  assert(file_text(session->app, text, sizeof text) == expected_len);
  assert(memcmp(text, expected, expected_len) == 0);
  turbo_c_stop(handle);
}

int main(void) {
  char old_cwd[4096];
  char temp_dir[] = "/tmp/turbo-c-web-session-XXXXXX";
  FILE *file;
  static const char hello[] =
      "#include <stdio.h>\n\n"
      "int main(void) {\n"
      "    puts(\"Hello, world!\");\n"
      "    return 0;\n"
      "}\n";
  static const char edited[] = "int main(void) { return 7; }\n";
  assert(getcwd(old_cwd, sizeof old_cwd) != NULL);
  assert(mkdtemp(temp_dir) != NULL);
  assert(chdir(temp_dir) == 0);
  start_and_check(hello, sizeof hello - 1u);

  file = fopen("new.c", "wb");
  assert(file != NULL);
  assert(fwrite(edited, 1u, sizeof edited - 1u, file) == sizeof edited - 1u);
  assert(fclose(file) == 0);
  start_and_check(edited, sizeof edited - 1u);

  assert(remove("new.c") == 0);
  start_and_check("", 0u);
  file = fopen("new.c", "rb");
  assert(file == NULL && errno == ENOENT);
  assert(remove(turbo_c_web_seed_marker_) == 0);
  assert(chdir(old_cwd) == 0);
  assert(rmdir(temp_dir) == 0);
  return 0;
}
