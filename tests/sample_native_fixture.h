/* Shared public native fixture for application-owned transaction controls.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#ifndef TIMUI_BORLAND_SAMPLE_NATIVE_FIXTURE_H
#define TIMUI_BORLAND_SAMPLE_NATIVE_FIXTURE_H
#include <assert.h>
#include "sample_shared_view_fixture.h"

static SampleApp *sample_native_open_(const char *path, int sink,
                                      const TimuiAllocator *allocator) {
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
  assert(timui_borland_context_init(&app->context, allocator) ==
         TIMUI_BORLAND_OK);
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
  assert(sample_fixture_shared_view_(app));
  assert(timui_output_progress(app->ui, timui_now_ms() + 1000, NULL) ==
         TIMUI_OK);
  return app;
}

static bool sample_native_step_(SampleApp *app) {
  TimuiFrame *frame = NULL;
  bool ok;
  assert(timui_begin_nonblocking_result(app->ui, &frame) == TIMUI_OK && frame);
  ok = sample_frame_(app, frame);
  assert(timui_output_progress(app->ui, timui_now_ms() + 1000, NULL) ==
         TIMUI_OK);
  return ok;
}

static bool sample_native_keys_(SampleApp *app, const char *keys) {
  size_t i, length = strlen(keys);
  assert(write(app->input_pipe[1], keys, length) == (ssize_t)length);
  for (i = 0; i < 16; ++i) {
    TimuiInputStatus input;
    if (!sample_native_step_(app))
      return false;
    assert(timui_input_status(app->ui, &input) == TIMUI_OK);
    if (!input.queued && !input.maintenance_pending)
      return true;
    if (!input.queued && input.maintenance_pending) {
      uint64_t delay = input.maintenance_delay_ms;
      if (delay > 50)
        delay = 50;
      (void)poll(NULL, 0, (int)delay + 1);
    }
  }
  return false;
}
#endif
