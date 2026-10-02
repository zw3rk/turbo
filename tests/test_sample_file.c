/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "../../examples/borland_sample_file.h"
#define CHECK(x)                                                               \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "sample file:%d: %s\n", __LINE__, #x);                   \
      return 1;                                                                \
    }                                                                          \
  } while (0)
int main(void) {
  char directory[] = "/tmp/timui-sample-file-XXXXXX";
  char path[256], link[256], absent[256];
  const char bytes[] = "\357\273\277alpha\r\n\0tail\r";
  BorlandSampleBytes loaded = BORLAND_SAMPLE_BYTES_INIT, saved;
  int fd, i;
  char block[4096];
  CHECK(mkdtemp(directory));
  CHECK(snprintf(path, sizeof path, "%s/file;$.c", directory) > 0);
  CHECK(snprintf(link, sizeof link, "%s/link.c", directory) > 0);
  CHECK(snprintf(absent, sizeof absent, "%s/absent.c", directory) > 0);
  fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0600);
  CHECK(fd >= 0 &&
        write(fd, bytes, sizeof bytes - 1u) == (ssize_t)(sizeof bytes - 1u));
  CHECK(close(fd) == 0);
  CHECK(borland_sample_read_file(path, 0, &loaded) == TURBO_C_OK);
  CHECK(loaded.len == sizeof bytes - 1u &&
        !memcmp(loaded.ptr, bytes, loaded.len));
  CHECK(loaded.ptr[loaded.len] == 0);
  saved = loaded;
  CHECK(borland_sample_read_file(path, 0, &loaded) == TURBO_C_BUSY);
  CHECK(loaded.ptr == saved.ptr && loaded.len == saved.len);
  borland_sample_bytes_free(&loaded);
  CHECK(!loaded.ptr && !loaded.len);
  CHECK(borland_sample_read_file(absent, 0, &loaded) == TURBO_C_IO_ERROR);
  CHECK(!loaded.ptr && !loaded.len);
  CHECK(borland_sample_read_file(absent, 1, &loaded) == TURBO_C_OK);
  CHECK(loaded.ptr && !loaded.len && loaded.ptr[0] == 0);
  borland_sample_bytes_free(&loaded);
  CHECK(symlink(path, link) == 0);
  CHECK(borland_sample_read_file(link, 1, &loaded) == TURBO_C_UNSUPPORTED);
  CHECK(borland_sample_read_file(directory, 1, &loaded) == TURBO_C_UNSUPPORTED);
  CHECK(!loaded.ptr && !loaded.len);
  fd = open(path, O_WRONLY | O_TRUNC);
  CHECK(fd >= 0);
  memset(block, 'X', sizeof block);
  for (i = 0; i < 256; ++i)
    CHECK(write(fd, block, sizeof block) == (ssize_t)sizeof block);
  CHECK(close(fd) == 0);
  CHECK(borland_sample_read_file(path, 0, &loaded) == TURBO_C_OK);
  CHECK(loaded.len == BORLAND_SAMPLE_FILE_BYTES);
  borland_sample_bytes_free(&loaded);
  fd = open(path, O_WRONLY | O_APPEND);
  CHECK(fd >= 0 && write(fd, "X", 1) == 1 && close(fd) == 0);
  CHECK(borland_sample_read_file(path, 0, &loaded) == TURBO_C_LIMIT);
  CHECK(!loaded.ptr && !loaded.len);
  CHECK(borland_sample_read_file(NULL, 1, &loaded) == TURBO_C_INVALID_ARGUMENT);
  CHECK(unlink(link) == 0 && unlink(path) == 0 && rmdir(directory) == 0);
  puts("sample file: exact bytes/budget/refusal PASS");
  return 0;
}
