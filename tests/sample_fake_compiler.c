/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
int main(int argc, char **argv) {
  FILE *record = NULL;
  int i, fail = 0, hang = 0, flood = 0;
  char c;
  for (i = 1; i < argc; ++i) {
    if (!strcmp(argv[i], "--record") && i + 1 < argc)
      record = fopen(argv[++i], "wb");
    else if (!strcmp(argv[i], "--fail"))
      fail = 1;
    else if (!strcmp(argv[i], "--hang"))
      hang = 1;
    else if (!strcmp(argv[i], "--flood"))
      flood = 1;
  }
  if (!record)
    return 9;
  for (i = 0; i < argc; ++i)
    fprintf(record, "%s\n", argv[i]);
  fprintf(record, "STDIN:%s\n",
          read(STDIN_FILENO, &c, 1) == 0 ? "EOF" : "DATA");
  fprintf(record, "PID:%ld\n", (long)getpid());
  if (fclose(record))
    return 10;
  fputs("compiler stdout:one\nstdout:two\n\033]52;c;compiler\a\n", stdout);
  fputs("compiler stderr:one\nstderr:two\n", stderr);
  if (flood)
    for (i = 0; i < 8192; ++i)
      fputs("flood:compiler output\n", stdout);
  fflush(stdout);
  if (hang) {
    (void)signal(SIGTERM, SIG_IGN);
    /* Fixture cleanup remains finite even if a broken app abandons its job. */
    alarm(5);
    for (;;)
      pause();
  }
  return fail ? 7 : 0;
}
