/* Bounded synchronous file reads, path validation, and span replacement helper.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#ifndef TIMUI_BORLAND_SAMPLE_FILE_H
#define TIMUI_BORLAND_SAMPLE_FILE_H
#include "turbo_c_adapter.h"

/* Sample policy, never a library limit. Filesystem effects are synchronous.
 * Reads preserve every byte; the stock document separately validates text.
 * Refuse symlinks/special files and growth beyond this budget. This is not a
 * concurrent filesystem snapshot or a sandbox; selected paths stay app-owned.
 */
#define BORLAND_SAMPLE_FILE_BYTES (1024u * 1024u)
typedef struct {
  char *ptr;
  size_t len;
} BorlandSampleBytes;
#define BORLAND_SAMPLE_BYTES_INIT ((BorlandSampleBytes){NULL, 0})

static inline void borland_sample_bytes_free(BorlandSampleBytes *bytes) {
  if (bytes) {
    free(bytes->ptr);
    *bytes = BORLAND_SAMPLE_BYTES_INIT;
  }
}

/* A missing path can be a new document; every other error remains visible.
 * The caller owns the returned allocation. Refusal never changes *out. */
static inline TurboCResult borland_sample_read_file(const char *path,
                                                    int missing_empty,
                                                    BorlandSampleBytes *out) {
  BorlandSampleBytes value = BORLAND_SAMPLE_BYTES_INIT;
  struct stat info;
  int fd = -1, saved_errno;
  TurboCResult result = TURBO_C_IO_ERROR;
  if (!turbo_c_path_valid_(path) || !out)
    return TURBO_C_INVALID_ARGUMENT;
  if (out->ptr || out->len)
    return TURBO_C_BUSY;
  if (lstat(path, &info) < 0) {
    if (errno != ENOENT || !missing_empty)
      return TURBO_C_IO_ERROR;
    value.ptr = (char *)malloc(1);
    if (!value.ptr)
      return TURBO_C_IO_ERROR;
    value.ptr[0] = 0;
    *out = value;
    return TURBO_C_OK;
  }
  if (!S_ISREG(info.st_mode))
    return TURBO_C_UNSUPPORTED;
  /* NONBLOCK prevents a raced FIFO from blocking before the second type
   * check. Regular-file disk I/O still has ordinary synchronous semantics. */
  fd = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
  if (fd < 0)
    return TURBO_C_IO_ERROR;
  if (fstat(fd, &info) < 0)
    goto failed;
  if (!S_ISREG(info.st_mode)) {
    result = TURBO_C_UNSUPPORTED;
    goto failed;
  }
  if (info.st_size < 0 || (uintmax_t)info.st_size > BORLAND_SAMPLE_FILE_BYTES) {
    result = TURBO_C_LIMIT;
    goto failed;
  }
  value.ptr = (char *)malloc(BORLAND_SAMPLE_FILE_BYTES + 1u);
  if (!value.ptr)
    goto failed;
  for (;;) {
    size_t remaining = BORLAND_SAMPLE_FILE_BYTES + 1u - value.len;
    ssize_t n =
        read(fd, value.ptr + value.len, remaining < 4096u ? remaining : 4096u);
    if (n < 0) {
      if (errno == EINTR)
        continue;
      goto failed;
    }
    if (!n)
      break;
    value.len += (size_t)n;
    if (value.len > BORLAND_SAMPLE_FILE_BYTES) {
      result = TURBO_C_LIMIT;
      goto failed;
    }
  }
  if (close(fd) < 0) {
    /* Do not retry an ambiguous close or publish bytes after its failure. */
    fd = -1;
    goto failed;
  }
  value.ptr[value.len] = 0;
  *out = value;
  return TURBO_C_OK;
failed:
  saved_errno = errno;
  if (fd >= 0)
    (void)close(fd);
  borland_sample_bytes_free(&value);
  errno = saved_errno;
  return result;
}
#ifdef TIMUI_BORLAND_H
static inline TimuiBorlandResult borland_sample_text_replace_span(
    TimuiBorlandTextBuffer *buffer, uint64_t base_revision, size_t start,
    size_t end, const char *insert_ptr, size_t insert_len) {
  TimuiBorlandTextEdit edit = {start, end, {insert_ptr, insert_len}, 0};
  return timui_borland_text_apply(buffer, base_revision, &edit, 1u);
}
#endif
#endif
