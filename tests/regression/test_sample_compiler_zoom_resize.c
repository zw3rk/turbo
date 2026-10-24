/* Regression for the 2026-10-04 report: compiler output cannot resize after
 * Zoom. Use explicit production input and bounded frames on one UI clock;
 * controlled compiler bytes avoid child-readiness timing in this predicate.
 * Issue and design: docs/research/borland-editor-0.4/REVIEW.md.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#define main compiler_zoom_save_as_controls_main_
#include "test_sample_save_as.c"
#undef main

static void zoom_drain_(SaveAsFixture *fixture) {
  SampleApp *app = fixture->app;
  for (size_t round = 0; round < 32; ++round) {
    TimuiInputStatus input;
    TimuiOutputStatus output;
    TimuiBorlandWorkbenchWakeup wakeup;
    struct pollfd readable = {app->input_pipe[0], POLLIN, 0};
    step_(fixture);
    assert(timui_input_status(app->ui, &input) == TIMUI_OK);
    assert(timui_output_status(app->ui, &output) == TIMUI_OK);
    assert(timui_borland_workbench_wakeup(app->workbench, &wakeup) ==
           TIMUI_BORLAND_OK);
    assert(!app->failed && !app->error[0]);
    if (poll(&readable, 1, 0) == 0 && !input.queued &&
        !input.maintenance_pending && !output.pending_bytes &&
        !output.physical_debt && !output.redraw_pending &&
        !timui_redraw_pending(app->ui) && !app->proposal && !app->retry &&
        !wakeup.pending)
      return;
    if (!input.queued && input.maintenance_pending)
      fixture->now_ms += input.maintenance_delay_ms + 1u;
    if (wakeup.pending && wakeup.deadline_ms >= fixture->now_ms)
      fixture->now_ms = wakeup.deadline_ms + 1u;
  }
  assert(!"compiler resize input exceeded its production frame budget");
}

static void zoom_keys_(SaveAsFixture *fixture, const char *keys) {
  size_t length = strlen(keys);
  assert(write(fixture->app->input_pipe[1], keys, length) == (ssize_t)length);
  ++fixture->now_ms;
  zoom_drain_(fixture);
}

static void zoom_open_(SaveAsFixture *fixture) {
  SampleApp *app;
  open_(fixture, true, false);
  app = fixture->app;
  zoom_keys_(fixture, "X"); /* A real dirty source with Undo history. */
  assert(timui_borland_text_can_undo(app->files[0].text));
  memcpy(app->tool_text, "first\n", sizeof "first\n");
  app->tool_len = sizeof "first\n" - 1u;
  app->compile_finished = true;
  app->compile_outcome = TURBO_C_JOB_EXITED;
  app->compile_exit = 0;
  assert(sample_tool_open_(app));
  zoom_drain_(fixture);
}

static TimuiBorlandWindowState zoom_window_(SaveAsFixture *fixture,
                                            TimuiBorlandFrameLayout *layout) {
  SampleApp *app = fixture->app;
  SampleModel model;
  TimuiBorlandFrameSpec spec = {0};
  size_t window, view;
  assert(sample_model_(app, &model));
  for (window = 0; window < model.value.workspace.window_count; ++window) {
    for (view = 0; view < model.value.view_count; ++view)
      if (model.views[view].state.view_id == model.windows[window].view_id)
        break;
    assert(view < model.value.view_count);
    if (model.views[view].state.document_id == app->tool_id)
      break;
  }
  assert(window < model.value.workspace.window_count);
  spec.bounds = model.windows[window].rect;
  spec.title = model.views[view].title;
  spec.flags = model.views[view].frame_flags | TIMUI_BORLAND_FRAME_ACTIVE;
  assert(timui_borland_frame_layout(&app->context, &app->style, &spec,
                                    layout) == TIMUI_BORLAND_OK);
  assert(layout->resize.w == 1 && layout->resize.h == 1);
  return model.windows[window];
}

static void zoom_mouse_(SaveAsFixture *fixture, int button, int x, int y,
                        bool release) {
  char keys[64];
  int length = snprintf(keys, sizeof keys, "\033[<%d;%d;%d%c", button, x + 1,
                        y + 1, release ? 'm' : 'M');
  assert(length > 0 && (size_t)length < sizeof keys);
  zoom_keys_(fixture, keys);
}

static void zoom_focus_(SaveAsFixture *fixture) {
  SampleModel model;
  zoom_keys_(fixture, "\033[17~"); /* F6: source -> compiler. */
  assert(sample_model_(fixture->app, &model));
  assert(model.value.workspace.active_window ==
         model.windows[model.value.workspace.window_count - 1u].id);
}

static void zoom_settled_(SaveAsFixture *fixture) {
  SampleModel model;
  TimuiInputStatus input;
  assert(sample_model_(fixture->app, &model));
  assert(model.value.workspace.capture.kind == TIMUI_BORLAND_GESTURE_NONE);
  assert(model.value.workspace.barrier.status !=
         TIMUI_BORLAND_BARRIER_UNRESOLVED);
  assert(timui_input_status(fixture->app->ui, &input) == TIMUI_OK);
  assert(!input.queued && !input.maintenance_pending && !fixture->app->failed &&
         !fixture->app->retry);
}

static void zoom_resize_(bool restore_first, bool cancel) {
  SaveAsFixture fixture;
  SaveAsBefore source;
  TimuiBorlandFrameLayout layout;
  TimuiBorlandWindowState initial, zoomed, resized, final;
  TimuiRect desktop;
  TimuiBorlandTextBuffer *tool;
  SampleModel model;
  zoom_open_(&fixture);
  source = before_(&fixture);
  tool = fixture.app->tool_document;
  desktop = fixture.app->desktop;
  /* The fixture has a visible, fixed 20-cell Files sidebar. */
  assert(fixture.app->file_count == 1);
  desktop.x += 20;
  desktop.w -= 20;
  initial = zoom_window_(&fixture, &layout);
  zoom_focus_(&fixture);
  zoom_keys_(&fixture, "\033[15~"); /* F5 maximizes. */
  zoomed = zoom_window_(&fixture, &layout);
  assert(zoomed.maximized && borland_rect_equal_(zoomed.rect, desktop));
  assert(borland_rect_equal_(zoomed.restore_rect, initial.rect));
  if (restore_first) {
    zoom_keys_(&fixture, "\033[15~");
    zoomed = zoom_window_(&fixture, &layout);
    assert(!zoomed.maximized &&
           borland_rect_equal_(zoomed.rect,
                               TIMUI_RECT(20, initial.rect.y, 80, 8)));
  }
  zoom_mouse_(&fixture, 0, layout.resize.x, layout.resize.y, false);
  assert(sample_model_(fixture.app, &model));
  assert(model.value.workspace.capture.kind == TIMUI_BORLAND_GESTURE_RESIZE);
  zoom_mouse_(&fixture, 32, layout.resize.x - 7, layout.resize.y - 3, false);
  resized = zoom_window_(&fixture, &layout);
  assert(resized.rect.w == zoomed.rect.w - 7 &&
         resized.rect.h == zoomed.rect.h - 3);
  if (cancel) {
    /* An unrelated button cannot finish the captured resize. */
    zoom_mouse_(&fixture, 2, layout.resize.x, layout.resize.y, true);
    assert(sample_model_(fixture.app, &model));
    assert(model.value.workspace.capture.kind == TIMUI_BORLAND_GESTURE_RESIZE);
    zoom_keys_(&fixture, "\033");
  } else
    zoom_mouse_(&fixture, 0, layout.resize.x, layout.resize.y, true);
  final = zoom_window_(&fixture, &layout);
  zoom_settled_(&fixture);
  if (cancel) {
    assert(borland_rect_equal_(final.rect, zoomed.rect));
    assert(final.maximized == zoomed.maximized);
    assert(borland_rect_equal_(final.restore_rect, zoomed.restore_rect));
  } else {
    assert(borland_rect_equal_(final.rect, resized.rect));
    assert(!final.maximized);
    assert(borland_rect_equal_(final.restore_rect, final.rect));
    /* Terminal growth must retain the user's manual size. Zoom still saves
     * and restores that accepted size on the new desktop. */
    assert(timui_ui_resize(fixture.app->ui, 110, 35) == TIMUI_OK);
    zoom_drain_(&fixture);
    resized = zoom_window_(&fixture, &layout);
    assert(borland_rect_equal_(resized.rect, final.rect));
    zoom_keys_(&fixture, "\033[15~\033[15~");
    resized = zoom_window_(&fixture, &layout);
    assert(!resized.maximized && borland_rect_equal_(resized.rect, final.rect));
  }
  unchanged_(&fixture, &source);
  assert(fixture.app->tool_document == tool && fixture.app->tool_visible &&
         fixture.app->job.state == TURBO_C_JOB_IDLE);
  text_bytes_(tool, "first\n");
  close_(&fixture);
}

static void zoom_click_(void) {
  SaveAsFixture fixture;
  TimuiBorlandFrameLayout layout;
  TimuiBorlandWindowState before, after;
  zoom_open_(&fixture);
  zoom_focus_(&fixture);
  zoom_keys_(&fixture, "\033[15~");
  before = zoom_window_(&fixture, &layout);
  assert(before.maximized);
  zoom_mouse_(&fixture, 0, layout.resize.x, layout.resize.y, false);
  zoom_mouse_(&fixture, 0, layout.resize.x, layout.resize.y, true);
  after = zoom_window_(&fixture, &layout);
  zoom_settled_(&fixture);
  assert(after.maximized && borland_rect_equal_(after.rect, before.rect) &&
         borland_rect_equal_(after.restore_rect, before.restore_rect));
  close_(&fixture);
}

static void zoom_terminal_(void) {
  SaveAsFixture fixture;
  SaveAsBefore source;
  TimuiBorlandFrameLayout layout;
  TimuiBorlandWindowState initial, zoomed;
  zoom_open_(&fixture);
  source = before_(&fixture);
  initial = zoom_window_(&fixture, &layout);
  zoom_focus_(&fixture);
  zoom_keys_(&fixture, "\033[15~");
  assert(timui_ui_resize(fixture.app->ui, 110, 35) == TIMUI_OK);
  zoom_drain_(&fixture);
  zoomed = zoom_window_(&fixture, &layout);
  assert(zoomed.maximized &&
         borland_rect_equal_(zoomed.rect, TIMUI_RECT(20, 1, 90, 32)));
  assert(borland_rect_equal_(zoomed.restore_rect, initial.rect));
  zoom_keys_(&fixture, "\033[15~");
  zoomed = zoom_window_(&fixture, &layout);
  assert(
      !zoomed.maximized &&
      borland_rect_equal_(zoomed.rect, TIMUI_RECT(20, initial.rect.y, 90, 8)));
  zoom_settled_(&fixture);
  unchanged_(&fixture, &source);
  close_(&fixture);
}

int main(int argc, char **argv) {
  const char *name = argc > 1 ? argv[1] : "all";
  if (!strcmp(name, "all") || !strcmp(name, "restore"))
    zoom_resize_(true, false);
  if (!strcmp(name, "all") || !strcmp(name, "zoom"))
    zoom_resize_(false, false);
  if (!strcmp(name, "all") || !strcmp(name, "cancel"))
    zoom_resize_(false, true);
  if (!strcmp(name, "all") || !strcmp(name, "click"))
    zoom_click_();
  if (!strcmp(name, "all") || !strcmp(name, "terminal"))
    zoom_terminal_();
  puts("compiler Zoom/resize regression passed");
  return 0;
}
