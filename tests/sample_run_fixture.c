/* Authored compiler/program fixture for terminal handoff acceptance.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <termios.h>
#include <unistd.h>

static int copy_(const char *from, const char *to, mode_t mode) {
  char bytes[4096];
  int source = open(from, O_RDONLY), target = -1, ok = 0;
  ssize_t got;
  if (source < 0 || (target = open(to, O_WRONLY | O_CREAT | O_TRUNC, mode)) < 0)
    goto done;
  while ((got = read(source, bytes, sizeof bytes)) > 0) {
    size_t used = 0;
    while (used < (size_t)got) {
      ssize_t sent = write(target, bytes + used, (size_t)got - used);
      if (sent <= 0)
        goto done;
      used += (size_t)sent;
    }
  }
  ok = got == 0 && fchmod(target, mode) == 0;
done:
  if (source >= 0 && close(source) != 0)
    ok = 0;
  if (target >= 0 && close(target) != 0)
    ok = 0;
  return ok;
}
static int compile_(int argc, char **argv) {
  const char *record = getenv("RUN_TEST_SOURCE_RECORD");
  const char *mode = getenv("RUN_TEST_COMPILE_MODE");
  if (argc != 5 || strcmp(argv[3], "-o") || !record ||
      !copy_(argv[2], record, 0600))
    return 91;
  if (mode && !strcmp(mode, "delay"))
    (void)poll(NULL, 0, 600);
  if (mode && !strcmp(mode, "fail")) {
    fputs("AUTHORED_BUILD_FAILURE\n", stderr);
    return 4;
  }
  if (mode && !strcmp(mode, "badexec")) {
    static const char invalid[] = "echo UNEXPECTED_SHELL_EXEC\n";
    int fd = open(argv[4], O_WRONLY | O_CREAT | O_TRUNC, 0700);
    if (fd < 0 ||
        write(fd, invalid, sizeof invalid - 1) !=
            (ssize_t)(sizeof invalid - 1) ||
        close(fd) != 0)
      return 92;
    return 0;
  }
  return copy_(argv[0], argv[4], 0700) ? 0 : 93;
}
int main(int argc, char **argv) {
  const char *mode = getenv("RUN_TEST_PROGRAM_MODE");
  const char *record = getenv("RUN_TEST_EXEC_RECORD");
  struct termios attributes;
  struct sigaction action;
  sigset_t mask;
  FILE *file;
  int flags = fcntl(STDIN_FILENO, F_GETFL, 0);
  if (argc > 1 && !strcmp(argv[1], "--compile-fixture"))
    return compile_(argc, argv);
  if (!record || !(file = fopen(record, "w")))
    return 94;
  if (fprintf(file, "%ld\n%s\n", (long)getpid(), argv[0]) < 0 ||
      fclose(file) != 0 || tcgetattr(STDIN_FILENO, &attributes) != 0 ||
      sigaction(SIGINT, NULL, &action) != 0 ||
      sigprocmask(SIG_BLOCK, NULL, &mask) != 0)
    return 95;
  printf("RUN_READY canon=%d echo=%d signals=%d blocking=%d foreground=%d "
         "argc=%d sigint=%d unmasked=%d\n",
         !!(attributes.c_lflag & ICANON), !!(attributes.c_lflag & ECHO),
         !!(attributes.c_lflag & ISIG), flags >= 0 && !(flags & O_NONBLOCK),
         tcgetpgrp(STDIN_FILENO) == getpgrp(), argc,
         action.sa_handler == SIG_DFL, !sigismember(&mask, SIGINT));
  fflush(stdout);
  if (mode && !strcmp(mode, "input")) {
    char word[32];
    const char *input = getenv("RUN_TEST_INPUT_RECORD");
    if (scanf("%31s", word) != 1 || !input || !(file = fopen(input, "w")))
      return 96;
    if (fprintf(file, "%s", word) < 0 || fclose(file) != 0)
      return 97;
    printf("RUN_INPUT %s\n", word);
  } else if (mode && !strcmp(mode, "hang")) {
    for (;;)
      (void)poll(NULL, 0, 100);
  } else if (mode && !strcmp(mode, "mutate")) {
    attributes.c_lflag &= ~(ICANON | ECHO | ISIG);
    attributes.c_oflag &= ~OPOST;
    if (tcsetattr(STDIN_FILENO, TCSANOW, &attributes) != 0)
      return 98;
  }
  puts("RUN_FINISHED");
  return 7;
}
