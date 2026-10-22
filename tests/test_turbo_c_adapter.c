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
  /* Observation window, not an oracle: outlast the largest job budget it may
   * observe (slow_ok's 15 s plus kill grace and reap). */
  uint64_t until = clock_() + 20000;
  while (job->state != TURBO_C_JOB_DONE && clock_() < until) {
    CHECK(turbo_c_job_poll(job, clock_()) == TURBO_C_OK);
    tick_();
  }
  CHECK(job->state == TURBO_C_JOB_DONE);
  return 0;
}
static int ready_(TurboCJob *job) {
  uint64_t until = clock_() + 10000;
  while (!strstr(job->output, "READY") && clock_() < until) {
    CHECK(turbo_c_job_poll(job, clock_()) == TURBO_C_OK);
    tick_();
  }
  CHECK(strstr(job->output, "READY"));
  return 0;
}
/* The clipboard fixtures resolve fake pbcopy/pbpaste through a PATH-prepended
 * directory, the same convention as the fake debugger/LSP launchers. */
static int write_helper_(const char *dir, const char *name,
                         const char *script) {
  char path[512];
  int n, fd;
  n = snprintf(path, sizeof path, "%s/%s", dir, name);
  CHECK(n > 0 && (size_t)n < sizeof path);
  fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0700);
  CHECK(fd >= 0);
  CHECK(write(fd, script, strlen(script)) == (ssize_t)strlen(script));
  CHECK(close(fd) == 0);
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
  /* Same rule as aux_spawners_: real external processes whose oracle is not
   * the run budget spawn with slow_ok; the hang, timeout and cancel lanes
   * keep `options`. */
  TurboCJobOptions slow_ok = options;
  slow_ok.timeout_ms = 15000;
  char cc[4096];
  int n;
  pid_t pid;
  n = snprintf(cc, sizeof cc, "'%s' --fake argv", self);
  CHECK(n > 0 && (size_t)n < sizeof cc);
  CHECK(turbo_c_job_start(&job, cc, "-DNAME='two words'",
                          "source file;$(touch marker).c", "output file;$.bin",
                          slow_ok, clock_()) == TURBO_C_OK);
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
  CHECK(turbo_c_job_start(&job, cc, NULL, "-input.c", "@output.bin", slow_ok,
                          clock_()) == TURBO_C_OK);
  CHECK(wait_(&job) == 0 && job.exit_code == 0);
  CHECK(strstr(job.output, "ARG:./-input.c\n") &&
        strstr(job.output, "ARG:./@output.bin\n"));
  CHECK(turbo_c_job_release(&job) == TURBO_C_OK);
  n = snprintf(cc, sizeof cc, "'%s' --fake fail", self);
  CHECK(n > 0 && (size_t)n < sizeof cc);
  CHECK(turbo_c_job_start(&job, cc, NULL, "input.c", "output", slow_ok,
                          clock_()) == TURBO_C_OK);
  CHECK(wait_(&job) == 0 && job.exit_code == 7);
  CHECK(turbo_c_job_release(&job) == TURBO_C_OK);
  CHECK(turbo_c_job_start(&job, "/definitely/missing/timui-compiler", NULL,
                          "input.c", "output", options,
                          clock_()) == TURBO_C_SPAWN_FAILED);
  CHECK(job.state == TURBO_C_JOB_DONE && job.error_number != 0 && job.pid == 0);
  CHECK(turbo_c_job_release(&job) == TURBO_C_OK);
  slow_ok.output_limit = 64;
  n = snprintf(cc, sizeof cc, "'%s' --fake flood", self);
  CHECK(n > 0 && (size_t)n < sizeof cc);
  CHECK(turbo_c_job_start(&job, cc, NULL, "input.c", "output", slow_ok,
                          clock_()) == TURBO_C_OK);
  CHECK(wait_(&job) == 0 && job.output_len == 64 && job.truncated &&
        job.discarded_bytes == 262144u - 64u);
  CHECK(turbo_c_job_release(&job) == TURBO_C_OK);
  slow_ok.output_limit = TURBO_C_OUTPUT_BYTES;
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
  slow_ok.kill_grace_ms = 250;
  n = snprintf(cc, sizeof cc, "'%s' --fake orphan", self);
  CHECK(n > 0 && (size_t)n < sizeof cc);
  CHECK(turbo_c_job_start(&job, cc, NULL, "input.c", "output", slow_ok,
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
  /* Rule for every spawn in this file: a real external process (python3, cc,
   * sh, this test binary's fake helpers) whose oracle is not the run budget
   * uses slow_ok, because under heavy parallel make load those chains exceed
   * the 2 s run budget and the job is killed before it can exit. Spawns whose
   * assertions are about the timeout, kill or hang behavior itself, and
   * rejections (TURBO_C_BUSY, TURBO_C_INVALID_ARGUMENT, TURBO_C_SPAWN_FAILED)
   * that never start a child, keep `options`. */
  TurboCJobOptions slow_ok = options;
  slow_ok.timeout_ms = 15000;
  struct stat st;
  char aux_dir[] = "/tmp/timui-turbo-aux-XXXXXX";
  char source_path[512], lldb_path[512], fake_lsp_path[512];
  const char *old_path;
  char saved_path[8192], new_path[8192];
  int n, fd;

  CHECK(unsetenv("OPENCODE_CONFIG_CONTENT") == 0);
  CHECK(unsetenv("XDG_DATA_HOME") == 0);
  CHECK(unsetenv("XDG_CONFIG_HOME") == 0);
  CHECK(unsetenv("TIMUI_ED_BIN") == 0);
  turbo_c_remove_tree_("/tmp/timui-ed-empty", 0u);
  turbo_c_remove_tree_("/tmp/timui-ed-data", 0u);
  /* 1. Ed spawner: exact argv, IDLE/overflow enforcement, no parent setenv,
   * and no static temporary directories */
  CHECK(turbo_c_ed_job_start(&job, self, "model;$(touch marker)",
                             "prompt;$(touch marker)", options,
                             UINT64_MAX - options.timeout_ms) ==
        TURBO_C_INVALID_ARGUMENT);
  CHECK(turbo_c_ed_job_start(&job, self, "model;$(touch marker)",
                             "prompt;$(touch marker)", slow_ok,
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
  CHECK(lstat("/tmp/timui-ed-empty", &st) < 0 && errno == ENOENT);
  CHECK(lstat("/tmp/timui-ed-data", &st) < 0 && errno == ENOENT);

  /* 2. HTTP spawner: cli:<bin> routing, IDLE/argument validation,
   * loopback connection failure, shell-injection resistance and the API-key
   * environment-name gate */
  {
    char cli_ep[4096];
    int n_cli = snprintf(cli_ep, sizeof cli_ep, "cli:%s", self);
    CHECK(n_cli > 0 && (size_t)n_cli < sizeof cli_ep);
    CHECK(turbo_c_ed_http_start(&job, "openai", cli_ep, "gpt-test",
                                "OPENAI_API_KEY", "", options,
                                clock_()) == TURBO_C_INVALID_ARGUMENT);
    CHECK(turbo_c_ed_http_start(&job, "openai", cli_ep, "gpt-test",
                                "OPENAI_API_KEY", "hello world", slow_ok,
                                clock_()) == TURBO_C_OK);
    CHECK(wait_(&job) == 0 && job.exit_code == 0);
    CHECK(strstr(job.output, "ARG:gpt-test\n") &&
          strstr(job.output, "ARG:hello world\n"));
    CHECK(turbo_c_job_release(&job) == TURBO_C_OK);
  }
  CHECK(mkdtemp(aux_dir));
  (void)unlink("/tmp/timui-injected");
  CHECK(setenv("TIMUI_TURBO_TEST_KEY", "set-before-injection", 1) == 0);
  CHECK(turbo_c_ed_http_start(
            &job, "openai", "http://127.0.0.1:1/v1/chat/completions",
            "gpt;$(touch /tmp/timui-injected)", "TIMUI_TURBO_TEST_KEY",
            "hello injection test", slow_ok, clock_()) == TURBO_C_OK);
  CHECK(wait_(&job) == 0 && job.outcome == TURBO_C_JOB_EXITED &&
        job.exit_code != 0);
  CHECK(lstat("/tmp/timui-injected", &st) < 0 && errno == ENOENT);
  CHECK(turbo_c_job_release(&job) == TURBO_C_OK);

  /* The API Key field is an environment-variable NAME, strictly. A value that
   * names no currently set variable refuses the query before any spawn, so a
   * pasted literal key never travels in a child argv; the env-name form with
   * the variable set still spawns and argv carries the name, never the
   * resolved secret. */
  CHECK(unsetenv("TIMUI_TURBO_TEST_KEY") == 0);
  CHECK(turbo_c_ed_http_start(
            &job, "openai", "http://127.0.0.1:1/v1/chat/completions",
            "gpt-test", "TIMUI_TURBO_TEST_KEY", "hello missing key test",
            options, clock_()) == TURBO_C_INVALID_ARGUMENT);
  CHECK(job.state == TURBO_C_JOB_IDLE && job.pid == 0);
  CHECK(turbo_c_job_release(&job) == TURBO_C_OK);
  {
    /* Own PATH-prepend directory: the debugger lane later prepends aux_dir
     * itself and must still resolve the real python3 launcher. */
    char fake_py_dir[512], fake_py_path[512];
    n = snprintf(fake_py_dir, sizeof fake_py_dir, "%s/pybin", aux_dir);
    CHECK(n > 0 && (size_t)n < sizeof fake_py_dir &&
          mkdir(fake_py_dir, 0700) == 0);
    n = snprintf(fake_py_path, sizeof fake_py_path, "%s/python3", fake_py_dir);
    CHECK(n > 0 && (size_t)n < sizeof fake_py_path);
    fd = open(fake_py_path, O_WRONLY | O_CREAT | O_TRUNC, 0700);
    CHECK(fd >= 0);
    {
      const char py_argv_dump[] =
          "#!/bin/sh\n"
          "for a in \"$@\"; do printf 'ARG:%s\\n' \"$a\"; done\n";
      CHECK(write(fd, py_argv_dump, sizeof py_argv_dump - 1u) ==
            (ssize_t)(sizeof py_argv_dump - 1u));
      CHECK(close(fd) == 0);
    }
    old_path = getenv("PATH");
    if (old_path) {
      n = snprintf(saved_path, sizeof saved_path, "%s", old_path);
      CHECK(n > 0 && (size_t)n < sizeof saved_path);
      n = snprintf(new_path, sizeof new_path, "%s:%s", fake_py_dir, old_path);
      CHECK(n > 0 && (size_t)n < sizeof new_path);
    } else {
      saved_path[0] = '\0';
      n = snprintf(new_path, sizeof new_path, "%s", fake_py_dir);
      CHECK(n > 0 && (size_t)n < sizeof new_path);
    }
    CHECK(setenv("PATH", new_path, 1) == 0);
    CHECK(setenv("TIMUI_TURBO_TEST_KEY", "never-in-argv-secret", 1) == 0);
    CHECK(turbo_c_ed_http_start(
              &job, "openai", "http://127.0.0.1:1/v1/chat/completions",
              "gpt-test", "TIMUI_TURBO_TEST_KEY", "hello env name test",
              slow_ok, clock_()) == TURBO_C_OK);
    CHECK(wait_(&job) == 0 && job.outcome == TURBO_C_JOB_EXITED &&
          job.exit_code == 0);
    CHECK(strstr(job.output, "ARG:TIMUI_TURBO_TEST_KEY\n"));
    CHECK(!strstr(job.output, "never-in-argv-secret"));
    CHECK(turbo_c_job_release(&job) == TURBO_C_OK);
    if (saved_path[0])
      CHECK(setenv("PATH", saved_path, 1) == 0);
    else
      CHECK(unsetenv("PATH") == 0);
    CHECK(unsetenv("TIMUI_TURBO_TEST_KEY") == 0);
  }

  /* 3. Debugger spawner: validates $CC via turbo_c_command_parse,
   * executes fake lldb from PATH on valid C source */
  CHECK(setenv("CC", "cc; touch marker", 1) == 0);
  CHECK(turbo_c_debug_step_start(&job, "source.c", 10, 1, 1, options,
                                 clock_()) == TURBO_C_INVALID_ARGUMENT);
  CHECK(job.state == TURBO_C_JOB_IDLE);
  CHECK(unsetenv("CC") == 0);

  n = snprintf(source_path, sizeof source_path, "%s/source.c", aux_dir);
  CHECK(n > 0 && (size_t)n < sizeof source_path);
  fd = open(source_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
  CHECK(fd >= 0);
  {
    const char c_code[] = "int main(void) { int x = 42; return 0; }\n";
    CHECK(write(fd, c_code, sizeof c_code - 1u) ==
          (ssize_t)(sizeof c_code - 1u));
    CHECK(close(fd) == 0);
  }

  n = snprintf(lldb_path, sizeof lldb_path, "%s/lldb", aux_dir);
  CHECK(n > 0 && (size_t)n < sizeof lldb_path);
  fd = open(lldb_path, O_WRONLY | O_CREAT | O_TRUNC, 0700);
  CHECK(fd >= 0);
  {
    const char lldb_script[] =
        "#!/bin/sh\n"
        "printf 'frame #0: 0x0001 main at source.c:2\\n(int) x = 42\\n'\n"
        "echo \"$@\"\n";
    CHECK(write(fd, lldb_script, sizeof lldb_script - 1u) ==
          (ssize_t)(sizeof lldb_script - 1u));
    CHECK(close(fd) == 0);
    CHECK(chmod(lldb_path, 0700) == 0);
  }

  old_path = getenv("PATH");
  if (old_path) {
    n = snprintf(saved_path, sizeof saved_path, "%s", old_path);
    CHECK(n > 0 && (size_t)n < sizeof saved_path);
    n = snprintf(new_path, sizeof new_path, "%s:%s", aux_dir, old_path);
    CHECK(n > 0 && (size_t)n < sizeof new_path);
  } else {
    n = snprintf(new_path, sizeof new_path, "%s", aux_dir);
    CHECK(n > 0 && (size_t)n < sizeof new_path);
  }
  CHECK(setenv("PATH", new_path, 1) == 0);

  CHECK(turbo_c_debug_step_start(&job, source_path, 2, 1, 1, slow_ok,
                                 clock_()) == TURBO_C_OK);
  CHECK(wait_(&job) == 0);
  if (job.outcome != TURBO_C_JOB_EXITED || job.exit_code != 0)
    fprintf(stderr, "turbo adapter:%d: debug step outcome=%d exit_code=%d\n",
            __LINE__, (int)job.outcome, job.exit_code);
  CHECK(job.outcome == TURBO_C_JOB_EXITED);
  CHECK(job.exit_code == 0);
  CHECK(strstr(job.output, "frame #0") && strstr(job.output, "(int) x = 42"));
  CHECK(turbo_c_job_release(&job) == TURBO_C_OK);

  /* 4. LSP spawner: validates arguments, and queries fake LSP server */
  n = snprintf(fake_lsp_path, sizeof fake_lsp_path, "%s/fake_lsp", aux_dir);
  CHECK(n > 0 && (size_t)n < sizeof fake_lsp_path);
  fd = open(fake_lsp_path, O_WRONLY | O_CREAT | O_TRUNC, 0700);
  CHECK(fd >= 0);
  {
    const char py_fake_lsp[] =
        "#!/usr/bin/env python3\n"
        "import sys, json\n"
        "def send(msg):\n"
        "    b = json.dumps(msg).encode('utf-8')\n"
        "    sys.stdout.buffer.write(f'Content-Length: "
        "{len(b)}\\r\\n\\r\\n'.encode('ascii') + b)\n"
        "    sys.stdout.buffer.flush()\n"
        "def recv():\n"
        "    cl = 0\n"
        "    while True:\n"
        "        line = sys.stdin.buffer.readline()\n"
        "        if not line: return None\n"
        "        s = line.decode('ascii', errors='replace').strip()\n"
        "        if not s: break\n"
        "        if s.lower().startswith('content-length:'):\n"
        "            cl = int(s.split(':', 1)[1].strip())\n"
        "    if cl <= 0: return None\n"
        "    return json.loads(sys.stdin.buffer.read(cl).decode('utf-8', "
        "errors='replace'))\n"
        "lang_id = ''\n"
        "while True:\n"
        "    msg = recv()\n"
        "    if not msg: break\n"
        "    mid = msg.get('id')\n"
        "    method = msg.get('method')\n"
        "    if mid == 1:\n"
        "        send({'jsonrpc': '2.0', 'id': 1, 'result': {'capabilities': "
        "{}}})\n"
        "    elif method == 'textDocument/didOpen':\n"
        "        lang_id = msg.get('params', {}).get('textDocument', "
        "{}).get('languageId', '')\n"
        "    elif mid == 2 or method == 'textDocument/hover':\n"
        "        pos = msg.get('params', {}).get('position', {})\n"
        "        line = pos.get('line', 0)\n"
        "        col = pos.get('character', 0)\n"
        "        send({'jsonrpc': '2.0', 'id': 2, 'result': {'contents': "
        "{'value': f'LSP_OK:{lang_id}:{line}:{col}'}}})\n"
        "        break\n";
    CHECK(write(fd, py_fake_lsp, sizeof py_fake_lsp - 1u) ==
          (ssize_t)(sizeof py_fake_lsp - 1u));
    CHECK(close(fd) == 0);
    CHECK(chmod(fake_lsp_path, 0700) == 0);
  }

  CHECK(turbo_c_lsp_query_start_lang(&job, NULL, NULL, "", "source.c", 0, 0,
                                     options,
                                     clock_()) == TURBO_C_INVALID_ARGUMENT);
  CHECK(turbo_c_lsp_query_start_lang(
            &job, "clangd", "c", "hover", "source.c", 0, 0, options,
            UINT64_MAX - options.timeout_ms) == TURBO_C_INVALID_ARGUMENT);

  CHECK(turbo_c_lsp_query_start_lang(&job, fake_lsp_path, "scheme", "hover",
                                     source_path, 7, 14, slow_ok,
                                     clock_()) == TURBO_C_OK);
  CHECK(wait_(&job) == 0 && job.outcome == TURBO_C_JOB_EXITED &&
        job.exit_code == 0);
  CHECK(strstr(job.output, "LSP_OK:scheme:7:14"));
  CHECK(turbo_c_job_release(&job) == TURBO_C_OK);

  if (old_path)
    CHECK(setenv("PATH", saved_path, 1) == 0);
  else
    CHECK(unsetenv("PATH") == 0);

  turbo_c_remove_tree_(aux_dir, 0u);
  CHECK(lstat(aux_dir, &st) < 0 && errno == ENOENT);
  return 0;
}
/* Clipboard regression: native helper reads, writes and waits must never
 * block past the operation deadline. The fake helpers mirror the defect
 * triggers: one that never reads/writes (and ignores SIGTERM, so the SIGKILL
 * step of the kill discipline is exercised) and one that finishes the
 * transfer but stays alive. Both copy and paste must return within the bound
 * with the clipboard-failure result and no leaked process; the sibling
 * asserts a normal helper still round-trips the bytes. */
static int clipboard_(void) {
  char aux_dir[] = "/tmp/timui-turbo-clip-XXXXXX";
  char clip_file[512], saved_path[8192], new_path[8192];
  const char *old_path;
  const char *message = "clipboard round trip";
  char *payload;
  char readback[64];
  uint64_t started, elapsed, bound;
  int n;
  CHECK(unsetenv("TIMUI_CLIPBOARD_TEXT") == 0);
  CHECK(mkdtemp(aux_dir));
  n = snprintf(clip_file, sizeof clip_file, "%s/clipboard", aux_dir);
  CHECK(n > 0 && (size_t)n < sizeof clip_file);
  CHECK(setenv("TURBO_C_TEST_CLIP_FILE", clip_file, 1) == 0);
  old_path = getenv("PATH");
  if (old_path) {
    n = snprintf(saved_path, sizeof saved_path, "%s", old_path);
    CHECK(n > 0 && (size_t)n < sizeof saved_path);
    n = snprintf(new_path, sizeof new_path, "%s:%s", aux_dir, old_path);
    CHECK(n > 0 && (size_t)n < sizeof new_path);
  } else {
    saved_path[0] = '\0';
    n = snprintf(new_path, sizeof new_path, "%s", aux_dir);
    CHECK(n > 0 && (size_t)n < sizeof new_path);
  }
  CHECK(setenv("PATH", new_path, 1) == 0);
  /* Ceiling slack absorbs scheduler load on busy lanes; the teeth are the
   * lower bound, the failure result and the leak check, not the ceiling. */
  bound =
      TURBO_C_CLIPBOARD_TIMEOUT_MS + TURBO_C_CLIPBOARD_KILL_GRACE_MS + 3000u;

  /* Sibling: a normal helper round-trips the bytes through copy and paste. */
  CHECK(write_helper_(aux_dir, "pbcopy",
                      "#!/bin/sh\ncat > \"$TURBO_C_TEST_CLIP_FILE\"\n") == 0);
  CHECK(write_helper_(aux_dir, "pbpaste",
                      "#!/bin/sh\ncat \"$TURBO_C_TEST_CLIP_FILE\"\n") == 0);
  CHECK(turbo_c_clipboard_copy(message, strlen(message)));
  CHECK(file_bytes_(clip_file, message, strlen(message)) == 0);
  memset(readback, 0, sizeof readback);
  CHECK(turbo_c_clipboard_paste(readback, sizeof readback) == strlen(message));
  CHECK(!memcmp(readback, message, strlen(message) + 1u));

  /* Trigger: a helper that never reads (copy) or never writes (paste) and
   * ignores SIGTERM. The old unbounded write/read/wait hung forever here. */
  CHECK(write_helper_(aux_dir, "pbcopy",
                      "#!/bin/sh\ntrap '' TERM\nexec sleep 30\n") == 0);
  CHECK(write_helper_(aux_dir, "pbpaste",
                      "#!/bin/sh\ntrap '' TERM\nexec sleep 30\n") == 0);
  payload = malloc(200000u);
  CHECK(payload != NULL);
  memset(payload, 'x', 200000u);
  started = clock_();
  CHECK(!turbo_c_clipboard_copy(payload, 200000u));
  elapsed = clock_() - started;
  CHECK(elapsed >= TURBO_C_CLIPBOARD_TIMEOUT_MS && elapsed <= bound);
  free(payload);
  errno = 0;
  /* The fixture owns no other children, so ECHILD proves the helper died
   * through the kill discipline and was reaped, never leaked. */
  CHECK(waitpid(-1, NULL, WNOHANG) == -1 && errno == ECHILD);
  started = clock_();
  memset(readback, 'y', sizeof readback);
  CHECK(turbo_c_clipboard_paste(readback, sizeof readback) == 0u);
  CHECK(readback[0] == '\0');
  elapsed = clock_() - started;
  CHECK(elapsed >= TURBO_C_CLIPBOARD_TIMEOUT_MS && elapsed <= bound);
  errno = 0;
  CHECK(waitpid(-1, NULL, WNOHANG) == -1 && errno == ECHILD);

  /* Trigger: a helper that finishes the transfer but stays alive; the overrun
   * still fails the operation instead of freezing the frame loop, and
   * partial bytes from an overrun paste are not surfaced. */
  CHECK(write_helper_(aux_dir, "pbcopy",
                      "#!/bin/sh\ncat > /dev/null\nexec sleep 30\n") == 0);
  CHECK(write_helper_(aux_dir, "pbpaste",
                      "#!/bin/sh\ncat \"$TURBO_C_TEST_CLIP_FILE\"\nexec sleep "
                      "30\n") == 0);
  started = clock_();
  CHECK(!turbo_c_clipboard_copy(message, strlen(message)));
  elapsed = clock_() - started;
  CHECK(elapsed >= TURBO_C_CLIPBOARD_TIMEOUT_MS && elapsed <= bound);
  errno = 0;
  CHECK(waitpid(-1, NULL, WNOHANG) == -1 && errno == ECHILD);
  {
    int fd = open(clip_file, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    CHECK(fd >= 0);
    CHECK(write(fd, message, strlen(message)) == (ssize_t)strlen(message));
    CHECK(close(fd) == 0);
  }
  started = clock_();
  memset(readback, 'y', sizeof readback);
  CHECK(turbo_c_clipboard_paste(readback, sizeof readback) == 0u);
  CHECK(readback[0] == '\0');
  elapsed = clock_() - started;
  CHECK(elapsed >= TURBO_C_CLIPBOARD_TIMEOUT_MS && elapsed <= bound);
  errno = 0;
  CHECK(waitpid(-1, NULL, WNOHANG) == -1 && errno == ECHILD);

  if (saved_path[0])
    CHECK(setenv("PATH", saved_path, 1) == 0);
  else
    CHECK(unsetenv("PATH") == 0);
  CHECK(unsetenv("TURBO_C_TEST_CLIP_FILE") == 0);
  turbo_c_remove_tree_(aux_dir, 0u);
  return 0;
}
int main(int argc, char **argv) {
  if (argc > 1 && (!strcmp(argv[1], "--fake") || !strcmp(argv[1], "run")))
    return fake_(argc, argv);
  self = argv[0];
  CHECK(parser_() == 0 && processes_() == 0 && files_() == 0 &&
        aux_spawners_() == 0 && clipboard_() == 0);
  puts("turbo compiler/file adapter: argv/process/output/save PASS");
  return 0;
}
