/* Caller-owned fixture-directory lifecycle pairs for the process adapter.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#define _POSIX_C_SOURCE 200809L
#include "../runner.h"
#include <assert.h>
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static size_t files_(const char *path) {
  DIR *directory = opendir(path);
  struct dirent *entry;
  size_t count = 0;
  assert(directory);
  while ((entry = readdir(directory)))
    if (strcmp(entry->d_name, ".") && strcmp(entry->d_name, ".."))
      ++count;
  assert(closedir(directory) == 0);
  return count;
}
static size_t descriptors_(void) {
  size_t count = 0;
  for (int fd = 0; fd < 256; ++fd)
    count += fcntl(fd, F_GETFD) >= 0;
  return count;
}
int main(void) {
  char directory[] = "/tmp/timui-native-directory-XXXXXX";
  char invalid[1200], file[256];
  UiNativeOptions options = UI_NATIVE_OPTIONS_INIT;
  UiNativeRunner *runner;
  UiNativeObservation *observation;
  UiNativeCleanup cleanup;
  size_t before = descriptors_();
  int fixture;
  assert(mkdtemp(directory));
  assert(files_(directory) == 0);
  runner = ui_native_create_in_directory(&options, "abc", 3, directory);
  assert(runner && files_(directory) == 1);
  observation = ui_native_observe(runner);
  assert(observation && observation->documents[0].length == 3 &&
         !memcmp(observation->documents[0].bytes, "abc", 3));
  ui_native_observation_destroy(&observation);
  cleanup = ui_native_destroy(&runner);
  assert(!runner && ui_native_cleanup_ok(&cleanup));
  assert(files_(directory) == 0 && descriptors_() == before);
  assert(!ui_native_create_in_directory(&options, "abc", 3, NULL));
  assert(!ui_native_create_in_directory(&options, "abc", 3, ""));
  memset(invalid, 'x', sizeof invalid);
  invalid[sizeof invalid - 1] = 0;
  assert(!ui_native_create_in_directory(&options, "abc", 3, invalid));
  assert(snprintf(file, sizeof file, "%s/missing", directory) > 0);
  assert(!ui_native_create_in_directory(&options, "abc", 3, file));
  fixture = open(file, O_CREAT | O_EXCL | O_WRONLY, 0600);
  assert(fixture >= 0 && close(fixture) == 0);
  assert(!ui_native_create_in_directory(&options, "abc", 3, file));
  assert(files_(directory) == 1 && unlink(file) == 0);
  assert(files_(directory) == 0 && descriptors_() == before);
  assert(rmdir(directory) == 0);
  runner = ui_native_create(&options, "abc", 3);
  assert(runner);
  cleanup = ui_native_destroy(&runner);
  assert(ui_native_cleanup_ok(&cleanup) && descriptors_() == before);
  puts("native fixture directory: owned/default/refused cleanup PASS");
  return 0;
}
