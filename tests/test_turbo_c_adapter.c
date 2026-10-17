/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
static int fail_write, fail_close, fail_rename;
static ssize_t save_write_(int fd, const void *p, size_t n) {
  if (fail_write) {
    errno = EIO;
    return -1;
  }
  return write(fd, p, n > 2 ? 2 : n);
}
static int save_close_(int fd) {
  int r = close(fd);
  if (fail_close) {
    errno = EIO;
    return -1;
  }
  return r;
}
static int save_rename_(const char *a, const char *b) {
  if (fail_rename) {
    errno = EACCES;
    return -1;
  }
  return rename(a, b);
}
#define TURBO_C_SAVE_WRITE save_write_
#define TURBO_C_SAVE_CLOSE save_close_
#define TURBO_C_SAVE_RENAME save_rename_
#include "../../examples/turbo_c_adapter.h"
#define CHECK(x)                                                               \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "turbo adapter:%d: %s\n", __LINE__, #x);                 \
      return 1;                                                                \
    }                                                                          \
  } while (0)
static const char *self;
static uint64_t clock_(void) {
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts))
    return 0;
  return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}
static void tick_(void) {
  const struct timespec t = {0, 1000000};
  (void)nanosleep(&t, NULL);
}
/* The executable doubles as a controlled compiler; no shell script/interpreter.
 */
static int fake_(int argc, char **argv) {
  int i;
  const char *mode = argc > 2 ? argv[2] : "argv";
  if (!strcmp(mode, "hang")) {
    (void)signal(SIGTERM, SIG_IGN);
    puts("READY");
    fflush(stdout);
    for (;;)
      pause();
  }
  if (!strcmp(mode, "orphan")) {
    pid_t child = fork();
    if (child < 0)
      return 9;
    if (!child) {
      (void)signal(SIGTERM, SIG_DFL);
      for (;;)
        pause();
    }
    printf("CHILD:%ld\n", (long)child);
    fflush(stdout);
    return 0;
  }
  if (!strcmp(mode, "flood")) {
    char bytes[1024];
    size_t done = 0;
    memset(bytes, 'F', sizeof bytes);
    while (done < 262144u) {
      ssize_t n = write(STDOUT_FILENO, bytes, sizeof bytes);
      if (n <= 0)
        return 10;
      done += (size_t)n;
    }
    return 0;
  }
  for (i = 0; i < argc; ++i)
    printf("ARG:%s\n", argv[i]);
  {
    char c;
    if (read(STDIN_FILENO, &c, 1) != 0)
      return 11;
  }
  puts("STDIN:EOF\nstdout:one\nstdout:two");
  fflush(stdout);
  fputs("stderr:one\nstderr:two\n", stderr);
  return !strcmp(mode, "fail") ? 7 : 0;
}
static int wait_(TurboCJob *job) {
  uint64_t until = clock_() + 5000;
  while (job->state != TURBO_C_JOB_DONE && clock_() < until) {
    CHECK(turbo_c_job_poll(job, clock_()) == TURBO_C_OK);
    tick_();
  }
  CHECK(job->state == TURBO_C_JOB_DONE);
  return 0;
}
static int ready_(TurboCJob *job) {
  uint64_t until = clock_() + 1000;
  while (!strstr(job->output, "READY") && clock_() < until) {
    CHECK(turbo_c_job_poll(job, clock_()) == TURBO_C_OK);
    tick_();
  }
  CHECK(strstr(job->output, "READY"));
  return 0;
}
static int parser_(void) {
  TurboCCommand command, saved, copy;
  const char *bad[] = {
      "cc; touch marker", "cc $(echo bad)", "cc | cat", "cc > file",
      "cc `id`",          "'unfinished",    "cc \\",    ""};
  size_t i;
  CHECK(turbo_c_command_parse("'compiler with spaces' -Wall",
                              "-DNAME='two words' -O0",
                              &command) == TURBO_C_OK);
  CHECK(command.argc == 4 &&
        !strcmp(turbo_c_command_arg(&command, 0), "compiler with spaces"));
  CHECK(!strcmp(turbo_c_command_arg(&command, 2), "-DNAME=two words"));
  copy = command;
  memset(&command, 0, sizeof command);
  CHECK(!strcmp(turbo_c_command_arg(&copy, 0), "compiler with spaces"));
  command = copy;
  saved = command;
  for (i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
    CHECK(turbo_c_command_parse(bad[i], NULL, &command) ==
          TURBO_C_INVALID_ARGUMENT);
    CHECK(memcmp(&command, &saved, sizeof command) == 0);
  }
  {
    char huge[TURBO_C_COMMAND_BYTES + 1u];
    memset(huge, 'a', sizeof huge);
    huge[sizeof huge - 1u] = 0;
    CHECK(turbo_c_command_parse(huge, NULL, &command) == TURBO_C_LIMIT);
    CHECK(memcmp(&command, &saved, sizeof command) == 0);
  }
  CHECK(unsetenv("CC") == 0);
  CHECK(turbo_c_command_parse(NULL, NULL, &command) == TURBO_C_OK);
  CHECK(!strcmp(turbo_c_command_arg(&command, 0), "cc"));
  CHECK(setenv("CC", "'selected compiler'", 1) == 0);
  CHECK(turbo_c_command_parse(NULL, NULL, &command) == TURBO_C_OK);
  CHECK(!strcmp(turbo_c_command_arg(&command, 0), "selected compiler"));
  {
    TurboCJob stalled = TURBO_C_JOB_INIT;
    stalled.state = TURBO_C_JOB_STOPPING;
    stalled.kill_sent = 1;
    stalled.last_now_ms = 100;
    stalled.drain_deadline_ms = 90;
    CHECK(turbo_c_job_deadline(&stalled) == 116);
  }
  return 0;
}
static int processes_(void) {
  TurboCJob job = TURBO_C_JOB_INIT;
  TurboCJobOptions options = {2000, 25, TURBO_C_OUTPUT_BYTES};
  char cc[4096];
  int n;
  pid_t pid;
  n = snprintf(cc, sizeof cc, "'%s' --fake argv", self);
  CHECK(n > 0 && (size_t)n < sizeof cc);
  CHECK(turbo_c_job_start(&job, cc, "-DNAME='two words'",
                          "source file;$(touch marker).c", "output file;$.bin",
                          options, clock_()) == TURBO_C_OK);
  CHECK(job.pid > 0 && job.state == TURBO_C_JOB_RUNNING);
  CHECK(turbo_c_job_deadline(&job) > job.last_now_ms &&
        turbo_c_job_deadline(&job) <= job.last_now_ms + 16);
  CHECK(turbo_c_job_release(&job) == TURBO_C_BUSY);
  pid = job.pid;
  CHECK(wait_(&job) == 0);
  CHECK(job.outcome == TURBO_C_JOB_EXITED && job.exit_code == 0);
  CHECK(strstr(job.output, "ARG:source file;$(touch marker).c\n") &&
        strstr(job.output, "ARG:output file;$.bin\n"));
  CHECK(strstr(job.output, "ARG:-DNAME=two words\n") &&
        strstr(job.output, "STDIN:EOF\n"));
  CHECK(strstr(job.output, "stdout:one\nstdout:two\n") &&
        strstr(job.output, "stderr:one\nstderr:two\n"));
  errno = 0;
  CHECK(waitpid(pid, NULL, WNOHANG) == -1 && errno == ECHILD);
  CHECK(turbo_c_job_release(&job) == TURBO_C_OK);
  CHECK(turbo_c_job_deadline(&job) == UINT64_MAX);
  CHECK(turbo_c_job_start(&job, cc, NULL, "-input.c", "@output.bin", options,
                          clock_()) == TURBO_C_OK);
  CHECK(wait_(&job) == 0 && job.exit_code == 0);
  CHECK(strstr(job.output, "ARG:./-input.c\n") &&
        strstr(job.output, "ARG:./@output.bin\n"));
  CHECK(turbo_c_job_release(&job) == TURBO_C_OK);
  n = snprintf(cc, sizeof cc, "'%s' --fake fail", self);
  CHECK(n > 0 && (size_t)n < sizeof cc);
  CHECK(turbo_c_job_start(&job, cc, NULL, "input.c", "output", options,
                          clock_()) == TURBO_C_OK);
  CHECK(wait_(&job) == 0 && job.exit_code == 7);
  CHECK(turbo_c_job_release(&job) == TURBO_C_OK);
  CHECK(turbo_c_job_start(&job, "/definitely/missing/timui-compiler", NULL,
                          "input.c", "output", options,
                          clock_()) == TURBO_C_SPAWN_FAILED);
  CHECK(job.state == TURBO_C_JOB_DONE && job.error_number != 0 && job.pid == 0);
  CHECK(turbo_c_job_release(&job) == TURBO_C_OK);
  options.output_limit = 64;
  n = snprintf(cc, sizeof cc, "'%s' --fake flood", self);
  CHECK(n > 0 && (size_t)n < sizeof cc);
  CHECK(turbo_c_job_start(&job, cc, NULL, "input.c", "output", options,
                          clock_()) == TURBO_C_OK);
  CHECK(wait_(&job) == 0 && job.output_len == 64 && job.truncated &&
        job.discarded_bytes == 262144u - 64u);
  CHECK(turbo_c_job_release(&job) == TURBO_C_OK);
  options.output_limit = TURBO_C_OUTPUT_BYTES;
  n = snprintf(cc, sizeof cc, "'%s' --fake hang", self);
  CHECK(n > 0 && (size_t)n < sizeof cc);
  CHECK(turbo_c_job_start(&job, cc, NULL, "input.c", "output", options,
                          clock_()) == TURBO_C_OK);
  CHECK(ready_(&job) == 0);
  pid = job.pid;
  CHECK(turbo_c_job_cancel(&job, clock_()) == TURBO_C_OK);
  CHECK(wait_(&job) == 0 && job.outcome == TURBO_C_JOB_CANCELLED &&
        job.term_signal == SIGKILL);
  errno = 0;
  CHECK(waitpid(pid, NULL, WNOHANG) == -1 && errno == ECHILD);
  CHECK(turbo_c_job_release(&job) == TURBO_C_OK);
  CHECK(turbo_c_job_start(&job, cc, NULL, "input.c", "output", options,
                          clock_()) == TURBO_C_OK);
  CHECK(ready_(&job) == 0);
  CHECK(turbo_c_job_poll(&job, job.deadline_ms) == TURBO_C_OK);
  CHECK(turbo_c_job_poll(&job, job.kill_deadline_ms) == TURBO_C_OK);
  {
    uint64_t until = clock_() + 5000, frozen = job.kill_deadline_ms;
    while (job.state != TURBO_C_JOB_DONE && clock_() < until) {
      CHECK(turbo_c_job_poll(&job, frozen) == TURBO_C_OK);
      tick_();
    }
  }
  CHECK(job.state == TURBO_C_JOB_DONE && job.outcome == TURBO_C_JOB_TIMED_OUT &&
        job.term_signal == SIGKILL);
  CHECK(turbo_c_job_release(&job) == TURBO_C_OK);
  /* ASan helper teardown can exceed the earlier 50 ms drain window. Keep
   * the happy orphan's exact output/EOF checks within a larger local grace. */
  options.kill_grace_ms = 250;
  n = snprintf(cc, sizeof cc, "'%s' --fake orphan", self);
  CHECK(n > 0 && (size_t)n < sizeof cc);
  CHECK(turbo_c_job_start(&job, cc, NULL, "input.c", "output", options,
                          clock_()) == TURBO_C_OK);
  CHECK(wait_(&job) == 0 && job.outcome == TURBO_C_JOB_EXITED &&
        job.exit_code == 0);
  CHECK(strstr(job.output, "CHILD:") && job.pipe_eof);
  CHECK(turbo_c_job_release(&job) == TURBO_C_OK);
  options.timeout_ms = 0;
  CHECK(turbo_c_job_start(&job, cc, NULL, "input.c", "output", options,
                          clock_()) == TURBO_C_INVALID_ARGUMENT);
  return 0;
}
static int file_bytes_(const char *path, const void *bytes, size_t length) {
  char buffer[128];
  int fd = open(path, O_RDONLY);
  ssize_t n;
  CHECK(fd >= 0);
  n = read(fd, buffer, sizeof buffer);
  CHECK(close(fd) == 0);
  CHECK(n == (ssize_t)length && !memcmp(buffer, bytes, length));
  return 0;
}
static int files_(void) {
  char directory[] = "/tmp/timui-turbo-adapter-XXXXXX", path[256], link[256];
  const char bytes[] = "\357\273\277int x;\r\n\0tail\r";
  TurboCSaveSnapshot snapshot = {bytes, sizeof bytes - 1u, 4, 5, 6, 7};
  TurboCSaveReceipt receipt, saved;
  struct stat info;
  int n, i;
  CHECK(mkdtemp(directory));
  n = snprintf(path, sizeof path, "%s/file with spaces;$.c", directory);
  CHECK(n > 0 && (size_t)n < sizeof path);
  n = snprintf(link, sizeof link, "%s/link.c", directory);
  CHECK(n > 0 && (size_t)n < sizeof link);
  memset(&receipt, 0xa5, sizeof receipt);
  CHECK(turbo_c_save_snapshot(path, &snapshot, &receipt) == TURBO_C_OK);
  CHECK(receipt.document_id == 4 && receipt.generation == 5 &&
        receipt.revision == 6 && receipt.request_id == 7);
  CHECK(file_bytes_(path, bytes, sizeof bytes - 1u) == 0);
  CHECK(stat(path, &info) == 0 && (info.st_mode & 0777) == 0600);
  CHECK(chmod(path, 0644) == 0);
  snapshot.bytes = "old";
  snapshot.len = 3;
  CHECK(turbo_c_save_snapshot(path, &snapshot, &receipt) == TURBO_C_OK);
  CHECK(stat(path, &info) == 0 && (info.st_mode & 0777) == 0644);
  saved = receipt;
  snapshot.bytes = bytes;
  snapshot.len = sizeof bytes - 1u;
  for (i = 0; i < 3; ++i) {
    fail_write = i == 0;
    fail_close = i == 1;
    fail_rename = i == 2;
    CHECK(turbo_c_save_snapshot(path, &snapshot, &receipt) == TURBO_C_IO_ERROR);
    CHECK(memcmp(&receipt, &saved, sizeof receipt) == 0);
    CHECK(file_bytes_(path, "old", 3) == 0);
  }
  fail_write = fail_close = fail_rename = 0;
  CHECK(symlink(path, link) == 0);
  CHECK(turbo_c_save_snapshot(link, &snapshot, &receipt) ==
        TURBO_C_UNSUPPORTED);
  CHECK(turbo_c_save_snapshot(directory, &snapshot, &receipt) ==
        TURBO_C_UNSUPPORTED);
  CHECK(memcmp(&receipt, &saved, sizeof receipt) == 0 &&
        file_bytes_(path, "old", 3) == 0);
  {
    char dsym[256], dwarf[256];
    n = snprintf(dsym, sizeof dsym, "%s/program.dSYM", directory);
    CHECK(n > 0 && (size_t)n < sizeof dsym && mkdir(dsym, 0700) == 0);
    n = snprintf(dwarf, sizeof dwarf, "%s/program.dSYM/Contents", directory);
    CHECK(n > 0 && (size_t)n < sizeof dwarf && mkdir(dwarf, 0700) == 0);
    turbo_c_remove_tree_(directory, 0u);
    CHECK(lstat(directory, &info) < 0 && errno == ENOENT);
  }
  return 0;
}
static int aux_spawners_(void) {
  TurboCJob job = TURBO_C_JOB_INIT;
  TurboCJobOptions options = {2000, 25, TURBO_C_OUTPUT_BYTES};
  CHECK(unsetenv("OPENCODE_CONFIG_CONTENT") == 0);
  CHECK(unsetenv("XDG_DATA_HOME") == 0);
  CHECK(unsetenv("XDG_CONFIG_HOME") == 0);
  CHECK(unsetenv("TIMUI_ED_BIN") == 0);
  /* 1. Ed spawner: exact argv, IDLE/overflow enforcement, no parent setenv */
  CHECK(turbo_c_ed_job_start(&job, self, "model;$(touch marker)",
                             "prompt;$(touch marker)", options,
                             UINT64_MAX - options.timeout_ms) ==
        TURBO_C_INVALID_ARGUMENT);
  CHECK(turbo_c_ed_job_start(&job, self, "model;$(touch marker)",
                             "prompt;$(touch marker)", options,
                             clock_()) == TURBO_C_OK);
  CHECK(getenv("OPENCODE_CONFIG_CONTENT") == NULL);
  CHECK(getenv("XDG_DATA_HOME") == NULL);
  CHECK(getenv("XDG_CONFIG_HOME") == NULL);
  CHECK(turbo_c_ed_job_start(&job, self, "m", "p", options, clock_()) ==
        TURBO_C_BUSY);
  CHECK(wait_(&job) == 0 && job.outcome == TURBO_C_JOB_EXITED &&
        job.exit_code == 0);
  CHECK(strstr(job.output, "ARG:run\n") &&
        strstr(job.output, "ARG:model;$(touch marker)\n") &&
        strstr(job.output, "ARG:prompt;$(touch marker)\n"));
  /* DONE state must still reject re-spawn until explicit release */
  CHECK(turbo_c_ed_job_start(&job, self, "m", "p", options, clock_()) ==
        TURBO_C_BUSY);
  CHECK(turbo_c_job_release(&job) == TURBO_C_OK);
  /* 2. HTTP spawner: cli:<bin> routing and IDLE/argument validation */
  {
    char cli_ep[4096];
    int n = snprintf(cli_ep, sizeof cli_ep, "cli:%s", self);
    CHECK(n > 0 && (size_t)n < sizeof cli_ep);
    CHECK(turbo_c_ed_http_start(&job, "openai", cli_ep, "gpt-test",
                                "OPENAI_API_KEY", "", options,
                                clock_()) == TURBO_C_INVALID_ARGUMENT);
    CHECK(turbo_c_ed_http_start(&job, "openai", cli_ep, "gpt-test",
                                "OPENAI_API_KEY", "hello world", options,
                                clock_()) == TURBO_C_OK);
    CHECK(wait_(&job) == 0 && job.exit_code == 0);
    CHECK(strstr(job.output, "ARG:gpt-test\n") &&
          strstr(job.output, "ARG:hello world\n"));
    CHECK(turbo_c_job_release(&job) == TURBO_C_OK);
  }
  /* 3. Debugger spawner: validates $CC via turbo_c_command_parse */
  CHECK(setenv("CC", "cc; touch marker", 1) == 0);
  CHECK(turbo_c_debug_step_start(&job, "source.c", 10, 1, 1, options,
                                 clock_()) == TURBO_C_INVALID_ARGUMENT);
  CHECK(job.state == TURBO_C_JOB_IDLE);
  CHECK(unsetenv("CC") == 0);
  /* 4. LSP spawner: validates arguments and overflow bounds */
  CHECK(turbo_c_lsp_query_start(&job, "", "source.c", 0, 0, options,
                                clock_()) == TURBO_C_INVALID_ARGUMENT);
  CHECK(turbo_c_lsp_query_start(&job, "hover", "source.c", 0, 0, options,
                                UINT64_MAX - options.timeout_ms) ==
        TURBO_C_INVALID_ARGUMENT);
  return 0;
}
int main(int argc, char **argv) {
  if (argc > 1 && (!strcmp(argv[1], "--fake") || !strcmp(argv[1], "run")))
    return fake_(argc, argv);
  self = argv[0];
  CHECK(parser_() == 0 && processes_() == 0 && files_() == 0 &&
        aux_spawners_() == 0);
  puts("turbo compiler/file adapter: argv/process/output/save PASS");
  return 0;
}
