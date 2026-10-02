/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
 * Regression: EOF may arrive after the adapter's intentional drain cutoff.
 * docs/research/borland-editor-0.4/REVIEW.md */
#include "../../../examples/turbo_c_adapter.h"
#include <time.h>

#define CHECK(c)                                                               \
  do {                                                                         \
    if (!(c)) {                                                                \
      fprintf(stderr, "turbo drain:%d: %s\n", __LINE__, #c);                   \
      return 1;                                                                \
    }                                                                          \
  } while (0)

static uint64_t clock_(void) {
  struct timespec now;
  if (clock_gettime(CLOCK_MONOTONIC, &now))
    return 0;
  return (uint64_t)now.tv_sec * 1000u + (uint64_t)now.tv_nsec / 1000000u;
}

/* A real owned leader exits while the parent controls the last pipe writer.
 * Fixed poll timestamps test each side of the cutoff without a scheduler race.
 * Group cleanup is already complete in this STOPPING state (kill_sent=true). */
static int drain_(int eof_before_cutoff) {
  const char bytes[] = "retained";
  TurboCJob job = TURBO_C_JOB_INIT;
  int fds[2], witness, flags;
  pid_t leader;
  uint64_t until;
  struct timespec tick = {0, 1000000};
  CHECK(pipe(fds) == 0);
  leader = fork();
  CHECK(leader >= 0);
  if (!leader) {
    (void)close(fds[0]);
    (void)close(fds[1]);
    _exit(0);
  }
  CHECK(write(fds[1], bytes, sizeof bytes - 1) == (ssize_t)(sizeof bytes - 1));
  flags = fcntl(fds[0], F_GETFL);
  CHECK(flags >= 0 && fcntl(fds[0], F_SETFL, flags | O_NONBLOCK) == 0);
  witness = dup(fds[0]);
  CHECK(witness >= 0);
  if (eof_before_cutoff)
    CHECK(close(fds[1]) == 0);
  job.pid = leader;
  job.pipe_fd = fds[0];
  job.state = TURBO_C_JOB_STOPPING;
  job.outcome = TURBO_C_JOB_EXITED;
  job.kill_sent = 1;
  job.options = (TurboCJobOptions){2000, 25, TURBO_C_OUTPUT_BYTES};
  job.last_now_ms = 100;
  job.kill_deadline_ms = 110;
  job.drain_deadline_ms = 120;
  until = clock_() + 2000;
  do {
    CHECK(turbo_c_job_poll(&job, 119) == TURBO_C_OK);
    if (job.leader_exited)
      break;
    (void)nanosleep(&tick, NULL);
  } while (clock_() < until);
  CHECK(job.leader_exited && job.exit_code == 0 && job.error_number == 0);
  CHECK(job.output_len == sizeof bytes - 1 &&
        !memcmp(job.output, bytes, sizeof bytes - 1));
  if (eof_before_cutoff) {
    CHECK(job.state == TURBO_C_JOB_DONE && job.pipe_eof && !job.truncated &&
          job.pipe_fd == -1 && job.pid == 0);
  } else {
    char observed;
    CHECK(job.state == TURBO_C_JOB_STOPPING && !job.pipe_eof &&
          !job.truncated && job.pipe_fd >= 0 && job.pid == leader);
    CHECK(turbo_c_job_poll(&job, 120) == TURBO_C_OK);
    CHECK(job.state == TURBO_C_JOB_DONE && !job.pipe_eof && job.truncated &&
          job.pipe_fd == -1 && job.pid == 0 && job.discarded_bytes == 0);
    CHECK(job.output_len == sizeof bytes - 1 &&
          !memcmp(job.output, bytes, sizeof bytes - 1));
    CHECK(close(fds[1]) == 0);
    CHECK(read(witness, &observed, 1) == 0);
    CHECK(!job.pipe_eof && job.truncated);
  }
  CHECK(close(witness) == 0);
  errno = 0;
  CHECK(waitpid(leader, NULL, WNOHANG) == -1 && errno == ECHILD);
  CHECK(turbo_c_job_release(&job) == TURBO_C_OK);
  CHECK(job.state == TURBO_C_JOB_IDLE && job.pipe_fd == -1);
  return 0;
}

int main(void) {
  CHECK(drain_(1) == 0);
  CHECK(drain_(0) == 0);
  puts("turbo drain: observed EOF / held writer cutoff / exact retained output "
       "PASS");
  return 0;
}
