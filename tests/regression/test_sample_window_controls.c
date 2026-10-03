/* Regression guard for the 2026-10-03 report of Turbo C becoming stuck after
 * a downward title drag or a top-left close click. Drive the production sample
 * through native input and the public routing/transaction entry points.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#define TIMUI_IMPLEMENTATION
#include "timui.h"
#define TIMUI_BORLAND_IMPLEMENTATION
#include "timui_borland.h"
#include "../../../examples/borland_sample.h"
#include "../sample_native_fixture.h"

/* The file sidebar clips logical windows. Query the public painted cells so
 * the test presses the visible close glyph rather than an obscured edge. */
static int controls_painted_close_(SampleApp *app, int y) {
  TimuiFrame *frame = NULL;
  TimuiBorlandWorkbenchEditorInput input = {0};
  TimuiCellBuffer *cells;
  int x, found = -1;
  assert(timui_begin_nonblocking_result(app->ui, &frame) == TIMUI_OK);
  assert(timui_borland_workbench_draw(app->workbench, frame, &input) ==
         TIMUI_BORLAND_OK);
  cells = timui_frame_buffer(frame);
  for (x = 1; x < cells->w - 1; ++x)
    if (timui_cells_get(cells, x - 1, y)->codepoint == '[' &&
        timui_cells_get(cells, x, y)->codepoint == 'x' &&
        timui_cells_get(cells, x + 1, y)->codepoint == ']') {
      assert(found == -1);
      found = x;
    }
  assert(found >= 0);
  assert(timui_end_result(frame) == TIMUI_OK);
  assert(timui_output_progress(app->ui, timui_now_ms() + 1000, NULL) ==
         TIMUI_OK);
  return found;
}

static TimuiBorlandWindowState controls_front_(SampleApp *app,
                                               TimuiBorlandFrameLayout *layout) {
  SampleModel model;
  TimuiBorlandFrameSpec spec = {0};
  TimuiBorlandWindowState window;
  size_t i;
  assert(sample_model_(app, &model));
  assert(model.value.workspace.window_count);
  window = model.windows[model.value.workspace.window_count - 1u];
  for (i = 0; i < model.value.view_count; ++i)
    if (model.views[i].state.view_id == window.view_id)
      break;
  assert(i < model.value.view_count);
  spec.bounds = window.rect;
  spec.title = model.views[i].title;
  spec.flags = model.views[i].frame_flags | TIMUI_BORLAND_FRAME_ACTIVE;
  assert(timui_borland_frame_layout(&app->context, &app->style, &spec,
                                    layout) == TIMUI_BORLAND_OK);
  {
    int visible_close = controls_painted_close_(app, window.rect.y);
    int shift = visible_close - (layout->close.x + 1);
    spec.bounds.x += shift;
    spec.bounds.w -= shift;
    assert(timui_borland_frame_layout(&app->context, &app->style, &spec,
                                      layout) == TIMUI_BORLAND_OK);
    /* Use the glyph cell itself for a circle click. */
    layout->close = TIMUI_RECT(visible_close, window.rect.y, 1, 1);
  }
  return window;
}

static void controls_mouse_(SampleApp *app, int code, int x, int y,
                             bool release) {
  char input[80];
  int length = snprintf(input, sizeof input, "\033[<%d;%d;%d%c", code, x + 1,
                        y + 1, release ? 'm' : 'M');
  assert(length > 0 && (size_t)length < sizeof input);
  if (!sample_native_keys_(app, input)) {
    TimuiInputStatus status;
    SampleModel model;
    assert(timui_input_status(app->ui, &status) == TIMUI_OK);
    assert(sample_model_(app, &model));
    fprintf(stderr, "mouse code=%d at %d,%d release=%d stalled: queued=%d "
                    "maintenance=%d retry=%d failed=%d capture=%d error=%s\n",
            code, x, y, release, status.queued, status.maintenance_pending,
            app->retry, app->failed, model.value.workspace.capture.kind,
            app->error);
    assert(false);
  }
}

static void controls_burst_drag_(SampleApp *app, int x, int y, int dy) {
  char input[160];
  int length = snprintf(input, sizeof input,
                        "\033[<0;%d;%dM\033[<32;%d;%dM\033[<0;%d;%dm",
                        x + 1, y + 1, x + 1, y + dy + 1, x + 1, y + dy + 1);
  assert(length > 0 && (size_t)length < sizeof input);
  assert(sample_native_keys_(app, input));
}

static void controls_settled_(SampleApp *app, size_t windows) {
  SampleModel model;
  TimuiInputStatus input;
  assert(sample_model_(app, &model));
  assert(model.value.workspace.window_count == windows);
  assert(model.value.workspace.capture.kind == TIMUI_BORLAND_GESTURE_NONE);
  assert(model.value.workspace.barrier.status !=
         TIMUI_BORLAND_BARRIER_UNRESOLVED);
  assert(timui_input_status(app->ui, &input) == TIMUI_OK);
  assert(!input.queued && !input.maintenance_pending);
  assert(!app->retry && !app->failed);
}

int main(void) {
  char path[] = "/tmp/timui-window-controls-XXXXXX";
  int fd = mkstemp(path), sink = open("/dev/null", O_WRONLY);
  SampleApp *app;
  TimuiBorlandFrameLayout layout;
  TimuiBorlandWindowState before, after;
  TimuiBorlandTextSnapshot source;
  int x, y;
  (void)borland_sample_run;
  assert(fd >= 0 && sink >= 0);
  assert(write(fd, "original", 8) == 8 && close(fd) == 0);
  app = sample_native_open_(path, sink, NULL);
  before = controls_front_(app, &layout);
  printf("initial logical rectangle %d,%d %dx%d; visible title %d,%d %dx%d; "
         "close glyph %d,%d\n", before.rect.x, before.rect.y, before.rect.w,
         before.rect.h, layout.title.x, layout.title.y, layout.title.w,
         layout.title.h, layout.close.x, layout.close.y);
  fflush(stdout);
  x = layout.title.x + layout.title.w / 2;
  y = layout.title.y;
  /* The reported downward drag must finish even when bounds prevent a move. */
  controls_mouse_(app, 0, x, y, false);
  controls_mouse_(app, 32, x, y + 5, false);
  controls_mouse_(app, 0, x, y + 5, true);
  controls_settled_(app, 2);
  after = controls_front_(app, &layout);
  printf("after downward drag rectangle %d,%d %dx%d; close glyph %d,%d\n",
         after.rect.x, after.rect.y, after.rect.w, after.rect.h,
         layout.close.x, layout.close.y);
  fflush(stdout);
  assert(after.id == before.id);
  /* Control: moving upward does change the window, then moving downward
   * returns it to the desktop's bottom limit without losing the gesture. */
  x = layout.title.x + layout.title.w / 2;
  y = layout.title.y;
  controls_mouse_(app, 0, x, y, false);
  controls_mouse_(app, 32, x, y - 2, false);
  controls_mouse_(app, 0, x, y - 2, true);
  controls_settled_(app, 2);
  after = controls_front_(app, &layout);
  assert(after.rect.y < before.rect.y);
  x = layout.title.x + layout.title.w / 2;
  y = layout.title.y;
  controls_mouse_(app, 0, x, y, false);
  controls_mouse_(app, 32, x, y + 2, false);
  controls_mouse_(app, 0, x, y + 2, true);
  controls_settled_(app, 2);
  after = controls_front_(app, &layout);
  assert(after.rect.y == before.rect.y);
  /* A terminal may deliver the complete gesture in one native read. */
  x = layout.title.x + layout.title.w / 2;
  y = layout.title.y;
  controls_burst_drag_(app, x, y, 5);
  controls_settled_(app, 2);
  after = controls_front_(app, &layout);
  assert(after.id == before.id && after.rect.y == before.rect.y);
  {
    size_t i;
    for (i = 0; i < 16; ++i) {
      controls_burst_drag_(app, x, y, 5);
      controls_settled_(app, 2);
    }
  }
  /* A terminal resize during capture cancels the old geometry. Its matching
   * release outside the new desktop still clears the tombstone. */
  controls_mouse_(app, 0, x, y, false);
  assert(timui_ui_resize_pixels(app->ui, 40, 12, 0, 0) == TIMUI_OK);
  controls_mouse_(app, 0, 100, 100, true);
  controls_settled_(app, 2);
  assert(timui_ui_resize_pixels(app->ui, 80, 25, 0, 0) == TIMUI_OK);
  assert(sample_native_step_(app));
  controls_settled_(app, 2);
  after = controls_front_(app, &layout);
  /* Negative: dragging away from the close circle before releasing must not
   * close either shared view. Positive: an inside release closes one view. */
  assert(layout.close.w > 0 && layout.close.h > 0);
  controls_mouse_(app, 0, layout.close.x, layout.close.y, false);
  controls_mouse_(app, 0, layout.close.x, layout.close.y + 2, true);
  controls_settled_(app, 2);
  controls_mouse_(app, 0, layout.close.x, layout.close.y, false);
  controls_mouse_(app, 0, layout.close.x, layout.close.y, true);
  controls_settled_(app, 1);
  assert(timui_borland_text_snapshot(app->files[0].text, &source) ==
             TIMUI_BORLAND_OK &&
         source.length == 8 && memcmp(source.bytes.ptr, "original", 8) == 0);
  assert(sample_native_keys_(app, "Z"));
  controls_settled_(app, 1);
  assert(timui_borland_text_snapshot(app->files[0].text, &source) ==
             TIMUI_BORLAND_OK &&
         source.length == 9);
  /* Last dirty view: one close click is refused, a second confirmed click
   * closes it. Neither the refusal nor repeated control dispatch may stall. */
  after = controls_front_(app, &layout);
  controls_mouse_(app, 0, layout.close.x, layout.close.y, false);
  controls_mouse_(app, 0, layout.close.x, layout.close.y, true);
  controls_settled_(app, 1);
  assert(!app->done);
  controls_mouse_(app, 0, layout.close.x, layout.close.y, false);
  controls_mouse_(app, 0, layout.close.x, layout.close.y, true);
  controls_settled_(app, 0);
  assert(app->done);
  sample_cleanup_(app);
  assert(!app->failed);
  free(app);
  assert(close(sink) == 0 && unlink(path) == 0);
  puts("native window controls: downward/upward drag, close refusal/acceptance "
       "and continued editing PASS");
  return 0;
}
