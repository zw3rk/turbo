/* Turbo C browser session over the production sample workbench.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#ifndef TURBO_C_NO_HOST
#define TURBO_C_NO_HOST
#endif
#ifndef TIMUI_NO_THREADS
#define TIMUI_NO_THREADS
#endif
#ifndef TIMUI_NO_IMAGES
#define TIMUI_NO_IMAGES
#endif
#ifndef TIMUI_IMPLEMENTATION
#define TIMUI_IMPLEMENTATION
#endif
#include "timui.h"
#ifndef TIMUI_BORLAND_IMPLEMENTATION
#define TIMUI_BORLAND_IMPLEMENTATION
#endif
#include "timui_borland.h"
#include "borland_sample.h"
#include "turbo_c_web.h"

#include <limits.h>

#ifndef TURBO_C_WEB_CALLOC
#define TURBO_C_WEB_CALLOC calloc
#endif
#ifndef TURBO_C_WEB_MALLOC
#define TURBO_C_WEB_MALLOC malloc
#endif
#ifndef TURBO_C_WEB_FREE
#define TURBO_C_WEB_FREE free
#endif

enum { TURBO_C_WEB_RING_BYTES = 1024 * 1024 };
static const char turbo_c_web_hello_[] =
    "#include <stdio.h>\n\n"
    "int main(void) {\n"
    "    puts(\"Hello, world!\");\n"
    "    return 0;\n"
    "}\n";
static const char turbo_c_web_seed_marker_[] = ".timui-turbo-c-seeded";

typedef struct {
  SampleApp *app;
  unsigned char *ring;
  size_t ring_head, ring_used;
  int cols, rows;
  bool stopped;
} TurboCWebSession;

static TurboCWebSession *turbo_c_web_session_(uintptr_t handle) {
  return (TurboCWebSession *)handle;
}

static int turbo_c_web_read_(TimuiTransport *transport, void *dst,
                             size_t cap) {
  TurboCWebSession *session = (TurboCWebSession *)transport->ctx;
  size_t count, first;
  if (!session || !dst || !cap || !session->ring_used)
    return 0;
  count = session->ring_used < cap ? session->ring_used : cap;
  first = TURBO_C_WEB_RING_BYTES - session->ring_head;
  if (first > count)
    first = count;
  memcpy(dst, session->ring + session->ring_head, first);
  if (count > first)
    memcpy((unsigned char *)dst + first, session->ring, count - first);
  session->ring_head = (session->ring_head + count) % TURBO_C_WEB_RING_BYTES;
  session->ring_used -= count;
  return count <= (size_t)INT_MAX ? (int)count : -1;
}

static int turbo_c_web_write_(TimuiTransport *transport, const void *src,
                              size_t len) {
  (void)transport;
  (void)src;
  return len <= (size_t)INT_MAX ? (int)len : -1;
}

static int turbo_c_web_flush_(TimuiTransport *transport) {
  (void)transport;
  return 0;
}

static void turbo_c_web_close_(TimuiTransport *transport) {
  (void)transport;
}

static int turbo_c_web_seed_fs_(void) {
  FILE *marker, *file;
  int saved_errno;
  marker = fopen(turbo_c_web_seed_marker_, "rb");
  if (marker) {
    if (fclose(marker) != 0)
      return 0;
    return 1;
  }
  if (errno != ENOENT)
    return 0;

  file = fopen("new.c", "rb");
  if (file) {
    if (fclose(file) != 0)
      return 0;
  } else {
    if (errno != ENOENT)
      return 0;
    file = fopen("new.c", "wb");
    if (!file)
      return 0;
    {
      int ok = fwrite(turbo_c_web_hello_, 1u, sizeof turbo_c_web_hello_ - 1u,
                      file) == sizeof turbo_c_web_hello_ - 1u;
      if (fflush(file) != 0)
        ok = 0;
      if (fclose(file) != 0)
        ok = 0;
      if (!ok) {
      saved_errno = errno;
      (void)remove("new.c");
      errno = saved_errno;
      return 0;
      }
    }
  }
  marker = fopen(turbo_c_web_seed_marker_, "wb");
  if (!marker)
    return 0;
  {
    int ok = fwrite("1\n", 1u, 2u, marker) == 2u;
    if (fflush(marker) != 0)
      ok = 0;
    if (fclose(marker) != 0)
      ok = 0;
    if (!ok) {
      saved_errno = errno;
      (void)remove(turbo_c_web_seed_marker_);
      errno = saved_errno;
      return 0;
    }
  }
  return 1;
}

static void turbo_c_web_release_(TurboCWebSession *session) {
  if (!session || session->stopped)
    return;
  session->stopped = true;
  if (session->app) {
    sample_cleanup_(session->app);
    TURBO_C_WEB_FREE(session->app);
    session->app = NULL;
  }
  TURBO_C_WEB_FREE(session->ring);
  session->ring = NULL;
  TURBO_C_WEB_FREE(session);
}

uintptr_t turbo_c_start(int cols, int rows) {
  static const char *const argv[] = {"turbo_c_web"};
  const SampleWorkbenchProfile *profile = &sample_profile_turbo_c_;
  TurboCWebSession *session = NULL;
  SampleApp *app = NULL;
  TimuiTransport transport;
  TimuiAllocator allocator;
  TimuiBorlandResult br;
  if (cols < 80 || cols > 160 || rows < 22 || rows > 60)
    return (uintptr_t)0;
#if defined(__wasm32__)
  _Static_assert(sizeof(void *) == 4u, "Turbo C web ABI requires wasm32");
#endif
  session = (TurboCWebSession *)TURBO_C_WEB_CALLOC(1u, sizeof *session);
  if (!session)
    return (uintptr_t)0;
  app = (SampleApp *)TURBO_C_WEB_CALLOC(1u, sizeof *app);
  if (!app) {
    TURBO_C_WEB_FREE(session);
    return (uintptr_t)0;
  }
  session->app = app;
  /* Cleanup sentinels must be established before the next allocation can
   * fail, even though this build's cleanup never closes native descriptors. */
  app->job = TURBO_C_JOB_INIT;
  app->ed.job = TURBO_C_JOB_INIT;
  app->lsp_job = TURBO_C_JOB_INIT;
  app->dbg.job = TURBO_C_JOB_INIT;
  app->run = TURBO_C_RUN_INIT;
  app->input_pipe[0] = -1;
  app->input_pipe[1] = -1;
  session->ring = (unsigned char *)TURBO_C_WEB_MALLOC(TURBO_C_WEB_RING_BYTES);
  if (!session->ring)
    goto failed;
  session->cols = cols;
  session->rows = rows;
  app->profile = profile;
  if (borland_sample_parse_args(1, argv, profile->default_filename,
                                &app->args) != TURBO_C_OK)
    goto failed;
  app->lang_override = NULL;
  app->turbo = profile->has_toolchain;
  app->tty_session = true;
  app->run_supported = true;
  if (!turbo_c_web_seed_fs_())
    goto failed;
  br = timui_borland_context_init(&app->context, NULL);
  if (br != TIMUI_BORLAND_OK)
    goto failed;
  app->context_initialized = true;
  br = timui_borland_scratch_init(&app->scratch, &app->context,
                                  128u * 1024u);
  if (br != TIMUI_BORLAND_OK)
    goto failed;
  app->scratch_initialized = true;
  transport = (TimuiTransport){turbo_c_web_write_, turbo_c_web_read_,
                               turbo_c_web_flush_, turbo_c_web_close_, session};
  allocator = timui_default_allocator();
  if (timui_open_for_test(&app->ui, transport, cols, rows, &allocator) !=
      TIMUI_OK)
    goto failed;
  if (!sample_ui_attach_(app))
    goto failed;
  return (uintptr_t)session;

failed:
  if (session) {
    if (app && session->app != app)
      session->app = app;
    turbo_c_web_release_(session);
  } else {
    TURBO_C_WEB_FREE(app);
  }
  return (uintptr_t)0;
}

int turbo_c_frame(uintptr_t handle) {
  TurboCWebSession *session = turbo_c_web_session_(handle);
  TimuiFrame *frame = NULL;
  TimuiResult begin;
  if (!session || session->stopped || !session->app || !session->app->ui)
    return -1;
  if (session->app->done || timui_should_quit(session->app->ui))
    return 2;
  begin = timui_begin_nonblocking_result(session->app->ui, &frame);
  if (begin == TIMUI_ERR_WOULD_BLOCK)
    return 1;
  if (begin == TIMUI_ERR_EOF) {
    session->app->done = true;
    return 2;
  }
  if (begin != TIMUI_OK || !frame) {
    (void)sample_copy_str_(session->app->error, sizeof session->app->error,
                           "Preview input or frame start failed");
    session->app->failed = true;
    return -1;
  }
  if (!sample_frame_at_(session->app, frame, timui_now_ms())) {
    (void)sample_copy_str_(session->app->error, sizeof session->app->error,
                           "Preview frame transaction failed");
    session->app->failed = true;
    return -1;
  }
  if (session->app->done || timui_should_quit(session->app->ui))
    return 2;
  return session->app->retry ? 1 : 0;
}

int turbo_c_input(uintptr_t handle, const unsigned char *bytes, size_t len) {
  TurboCWebSession *session = turbo_c_web_session_(handle);
  size_t tail, first;
  if (!session || session->stopped || (!bytes && len) ||
      len > TURBO_C_WEB_RING_BYTES || len > (size_t)INT_MAX)
    return -1;
  if (!len)
    return 0;
  if (len > TURBO_C_WEB_RING_BYTES - session->ring_used)
    return 0;
  tail = (session->ring_head + session->ring_used) % TURBO_C_WEB_RING_BYTES;
  first = TURBO_C_WEB_RING_BYTES - tail;
  if (first > len)
    first = len;
  memcpy(session->ring + tail, bytes, first);
  if (len > first)
    memcpy(session->ring, bytes + first, len - first);
  session->ring_used += len;
  return (int)len;
}

int turbo_c_resize(uintptr_t handle, int cols, int rows) {
  TurboCWebSession *session = turbo_c_web_session_(handle);
  if (!session || session->stopped || !session->app || !session->app->ui ||
      cols < 80 || cols > 160 || rows < 22 || rows > 60)
    return -1;
  if (cols == session->cols && rows == session->rows)
    return 0;
  if (timui_ui_resize(session->app->ui, cols, rows) != TIMUI_OK)
    return -1;
  session->cols = cols;
  session->rows = rows;
  timui_full_redraw(session->app->ui);
  return 0;
}

void turbo_c_stop(uintptr_t handle) {
  turbo_c_web_release_(turbo_c_web_session_(handle));
}
