/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
 * Native facade captions and footer share the projected cell position. */
#define TIMUI_IMPLEMENTATION
#include "timui.h"
#define TIMUI_BORLAND_IMPLEMENTATION
#include "timui_borland.h"
#include "../../borland_sample.h"
#include "../sample_native_fixture.h"
#include <inttypes.h>
static bool sample_caption_row_(TimuiCellBuffer *cells, int y,
                                const char *text) {
  int x;
  size_t length = strlen(text);
  for (x = 0; length <= (size_t)(cells->w - x); ++x) {
    size_t i;
    for (i = 0; i < length; ++i) {
      TimuiCell *cell = timui_cells_get(cells, x + (int)i, y);
      if (!cell || cell->codepoint != (unsigned char)text[i])
        break;
    }
    if (i == length)
      return true;
  }
  return false;
}
static void sample_caption_paint_(SampleApp *app, const char *position) {
  TimuiFrame *frame = NULL;
  TimuiBorlandWorkbenchEditorInput input = {0};
  SampleModel model;
  size_t i;
  assert(sample_model_(app, &model));
  assert(timui_begin_nonblocking_result(app->ui, &frame) == TIMUI_OK);
  assert(timui_borland_workbench_draw(app->workbench, frame, &input) ==
         TIMUI_BORLAND_OK);
  for (i = 0; i < model.value.workspace.window_count; ++i) {
    const TimuiBorlandWindowState *window = &model.windows[i];
    char number[22];
    int n = snprintf(number, sizeof number, "%" PRIu64, window->id);
    assert(n > 0 && (size_t)n < sizeof number);
    assert(
        sample_caption_row_(timui_frame_buffer(frame), window->rect.y, number));
  }
  assert(sample_caption_row_(
      timui_frame_buffer(frame),
      model.windows[0].rect.y + model.windows[0].rect.h - 1, position));
  assert(sample_caption_row_(timui_frame_buffer(frame), timui_root(frame).h - 1,
                             position));
  assert(timui_end_result(frame) == TIMUI_OK);
  assert(timui_output_progress(app->ui, timui_now_ms() + 1000, NULL) ==
         TIMUI_OK);
}
static void sample_caption_footer_(SampleApp *app, const char *footer) {
  TimuiFrame *frame = NULL;
  TimuiBorlandWorkbenchEditorInput input = {0};
  assert(timui_begin_nonblocking_result(app->ui, &frame) == TIMUI_OK);
  assert(timui_borland_workbench_draw(app->workbench, frame, &input) ==
         TIMUI_BORLAND_OK);
  assert(sample_caption_row_(timui_frame_buffer(frame), timui_root(frame).h - 1,
                             footer));
  assert(timui_end_result(frame) == TIMUI_OK);
  assert(timui_output_progress(app->ui, timui_now_ms() + 1000, NULL) ==
         TIMUI_OK);
}
int main(void) {
  char path[] = "/tmp/timui-caption-XXXXXX";
  int fd = mkstemp(path), sink = open("/dev/null", O_WRONLY);
  SampleApp *app;
  TimuiBorlandTextSnapshot source;
  (void)borland_sample_run;
  assert(fd >= 0 && sink >= 0 && write(fd, "\tX\nB", 4) == 4 && close(fd) == 0);
  app = sample_native_open_(path, sink, NULL);
  assert(sample_native_keys_(app, "\033[F"));
  sample_caption_paint_(app, "1:6");
  assert(sample_native_keys_(app, "\033[1;5F"));
  sample_caption_paint_(app, "2:2");
  assert(timui_borland_text_snapshot(app->files[0].text, &source) ==
             TIMUI_BORLAND_OK &&
         source.length == 4 && !memcmp(source.bytes.ptr, "\tX\nB", 4) &&
         !timui_borland_text_dirty(app->files[0].text));
  sample_caption_footer_(app, "2:2 INS Saved");
  {
    size_t pass;
    for (pass = 0; pass < 2; ++pass) {
      SampleModel model;
      size_t view;
      assert(sample_model_(app, &model));
      for (view = 0; view < model.value.view_count; ++view)
        if (model.views[view].state.view_id == model.value.workspace.focus &&
            model.views[view].state.generation ==
                model.value.workspace.focus_generation)
          break;
      assert(view < model.value.view_count);
      model.views[view].options.read_only = pass == 0;
      model.views[view].options.writable = pass == 0;
      model.views[view].state.overwrite = true;
      assert(timui_borland_workbench_editor_replace(
                 app->workbench, &model.value) == TIMUI_BORLAND_OK);
      assert(sample_native_keys_(app, "z"));
      sample_caption_footer_(app, "2:2 RO Saved");
      assert(timui_borland_text_snapshot(app->files[0].text, &source) ==
                 TIMUI_BORLAND_OK &&
             source.length == 4 && !memcmp(source.bytes.ptr, "\tX\nB", 4) &&
             !timui_borland_text_dirty(app->files[0].text));
    }
  }
  sample_cleanup_(app);
  assert(!app->failed);
  free(app);
  assert(close(sink) == 0 && unlink(path) == 0);
  puts("native sample captions: exact projected footer/border / stable window "
       "number PASS");
  return 0;
}
