/* Rejected application barriers keep their current geometry epoch.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#define TIMUI_IMPLEMENTATION
#include "timui.h"
#define TIMUI_BORLAND_IMPLEMENTATION
#include "timui_borland.h"
#include "../../../examples/borland_sample.h"
#include <assert.h>

static SampleApp *sample_barrier_open_(const char *path, int sink) {
  SampleApp *app = (SampleApp *)calloc(1, sizeof *app);
  TimuiConfig config = TIMUI_CONFIG_INIT;
  TimuiOutputOptions output = TIMUI_OUTPUT_OPTIONS_INIT;
  TimuiTheme theme = timui_borland_theme();
  TimuiBorlandAppearance appearance = timui_borland_appearance(true);
  TimuiFrame *frame = NULL;
  assert(app);
  app->args.path = path;
  app->job = TURBO_C_JOB_INIT;
  app->input_pipe[0] = app->input_pipe[1] = -1;
  assert(pipe(app->input_pipe) == 0);
  assert(timui_borland_context_init(&app->context, NULL) == TIMUI_BORLAND_OK);
  assert(timui_borland_scratch_init(&app->scratch, &app->context,
                                    128u * 1024u) == TIMUI_BORLAND_OK);
  config.flags = 0;
  config.input_fd = app->input_pipe[0];
  config.output_fd = sink;
  output.mode = TIMUI_OUTPUT_RETAINED;
  output.max_pending_bytes = 1024u * 1024u;
  assert(timui_open_bounded(&config, &output, timui_now_ms() + 1000,
                            &app->ui) == TIMUI_OK);
  assert(timui_routed_input_configure(app->ui, true) == TIMUI_OK);
  assert(timui_borland_style_install(&app->context, app->ui, &app->style,
                                     &theme, &appearance, NULL, 1,
                                     NULL) == TIMUI_BORLAND_OK);
  assert(timui_begin_nonblocking_result(app->ui, &frame) == TIMUI_OK);
  assert(sample_frame_(app, frame));
  assert(timui_output_progress(app->ui, timui_now_ms() + 1000, NULL) ==
         TIMUI_OK);
  return app;
}

static bool sample_barrier_keys_(SampleApp *app, const char *keys) {
  size_t i, length = strlen(keys);
  assert(write(app->input_pipe[1], keys, length) == (ssize_t)length);
  for (i = 0; i < 16; ++i) {
    TimuiFrame *frame = NULL;
    TimuiInputStatus input;
    bool ok;
    assert(timui_begin_nonblocking_result(app->ui, &frame) == TIMUI_OK);
    assert(frame);
    ok = sample_frame_(app, frame);
    assert(timui_output_progress(app->ui, timui_now_ms() + 1000, NULL) ==
           TIMUI_OK);
    if (!ok)
      return false;
    assert(timui_input_status(app->ui, &input) == TIMUI_OK);
    if (!input.queued)
      return true;
  }
  return false;
}

static void sample_barrier_case_(bool dirty, bool empty_path) {
  char path[] = "/tmp/timui-sample-barrier-XXXXXX";
  int file = mkstemp(path), sink = open("/dev/null", O_WRONLY);
  SampleApp *app;
  TimuiBorlandTextSnapshot source;
  assert(file >= 0 && sink >= 0);
  assert(write(file, "alpha", 5) == 5 && close(file) == 0);
  app = sample_barrier_open_(path, sink);
  if (empty_path) {
    assert(sample_barrier_keys_(app, "\033OR"));
    assert(app->modal && app->path_document);
    assert(sample_barrier_keys_(app, "\r"));
    assert(app->modal && !app->done && !app->failed);
    assert(timui_borland_text_snapshot(app->files[0].text, &source) ==
           TIMUI_BORLAND_OK);
    assert(source.length == 5 && !memcmp(source.bytes.ptr, "alpha", 5));
    assert(sample_barrier_keys_(app, "\033[18~")); /* F7 closes the modal. */
    assert(!app->modal);
    assert(sample_barrier_keys_(app, "\033x") && app->done);
  } else if (dirty) {
    assert(sample_barrier_keys_(app, "A\033x"));
    assert(!app->done && !app->failed &&
           strstr(app->status, "Unsaved changes"));
    assert(timui_borland_text_snapshot(app->files[0].text, &source) ==
           TIMUI_BORLAND_OK);
    assert(source.length == 6 && !memcmp(source.bytes.ptr, "Aalpha", 6));
    /* A new edit must invalidate the prior confirmation, then a fresh retry
     * can discard. Every refusal keeps both document bytes and routing alive.
     */
    assert(sample_barrier_keys_(app, "B\033x"));
    assert(!app->done && !app->failed &&
           strstr(app->status, "Unsaved changes"));
    assert(timui_borland_text_snapshot(app->files[0].text, &source) ==
           TIMUI_BORLAND_OK);
    assert(source.length == 7 && !memcmp(source.bytes.ptr, "ABalpha", 7));
    assert(sample_barrier_keys_(app, "\033x") && app->done);
  } else {
    assert(sample_barrier_keys_(app, "\033x") && app->done && !app->failed);
    assert(!timui_borland_text_dirty(app->files[0].text));
  }
  sample_cleanup_(app);
  assert(!app->failed);
  free(app);
  assert(close(sink) == 0);
  file = open(path, O_RDONLY);
  {
    char saved[6] = {0};
    assert(file >= 0 && read(file, saved, sizeof saved) == 5);
    assert(!memcmp(saved, "alpha", 5));
  }
  assert(close(file) == 0 && unlink(path) == 0);
}

int main(void) {
  (void)borland_sample_run;
  sample_barrier_case_(false, false);
  sample_barrier_case_(true, false);
  sample_barrier_case_(false, true);
  puts("sample barriers: accepted Quit / dirty refusal + fresh retry / empty "
       "Open refusal PASS");
  return 0;
}
