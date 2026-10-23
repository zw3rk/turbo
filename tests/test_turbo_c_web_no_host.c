/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#define TURBO_C_NO_HOST
#include "../turbo_c_run_adapter.h"

#include <assert.h>
#include <fcntl.h>
#include <unistd.h>

int main(void) {
  TurboCJob job = TURBO_C_JOB_INIT;
  TurboCJob before;
  TurboCJobOptions options = {30000u, 100u, TURBO_C_OUTPUT_BYTES};
  char *argv[] = {(char *)"cc", (char *)"hello.c", NULL};
  TurboCRun run = TURBO_C_RUN_INIT;
  char clip[8] = "x";

  before = job;
  assert(turbo_c_spawn_argv_(&job, argv, options, 0u) == TURBO_C_UNSUPPORTED);
  assert(memcmp(&job, &before, sizeof job) == 0);
  assert(turbo_c_spawn_argv_(&job, NULL, options, 0u) ==
         TURBO_C_INVALID_ARGUMENT);
  job.state = TURBO_C_JOB_RUNNING;
  assert(turbo_c_spawn_argv_(&job, argv, options, 0u) == TURBO_C_BUSY);
  job = TURBO_C_JOB_INIT;
  job.pipe_fd = open("/dev/null", O_RDONLY);
  assert(job.pipe_fd >= 0);
  {
    int descriptor = job.pipe_fd;
    assert(turbo_c_job_release(&job) == TURBO_C_OK);
    assert(fcntl(descriptor, F_GETFD) >= 0);
    assert(close(descriptor) == 0);
  }

  assert(turbo_c_clipboard_copy("text", 4u) == false);
  assert(turbo_c_clipboard_paste(clip, sizeof clip) == 0u);
  assert(clip[0] == '\0');

  assert(turbo_c_run_start(&run, "program", 0u) == TURBO_C_UNSUPPORTED);
  assert(run.job.state == TURBO_C_JOB_IDLE);
  assert(run.terminal_fd == -1 && run.exec_fd == -1);
  assert(turbo_c_run_start(&run, NULL, 0u) == TURBO_C_INVALID_ARGUMENT);
  run.job.state = TURBO_C_JOB_RUNNING;
  assert(turbo_c_run_start(&run, "program", 0u) == TURBO_C_BUSY);
  run = TURBO_C_RUN_INIT;
  assert(turbo_c_run_poll(&run, 0u) == TURBO_C_INVALID_ARGUMENT);
  assert(turbo_c_run_release(&run) == TURBO_C_OK);
  return 0;
}
