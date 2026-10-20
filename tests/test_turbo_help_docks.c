/* Real sample regression for Help floating above docks and horizontal scroll.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#define TIMUI_IMPLEMENTATION
#include "timui.h"
#define TIMUI_BORLAND_IMPLEMENTATION
#include "timui_borland.h"
#include "../../examples/borland_sample.h"
#include "sample_native_fixture.h"

enum { HELP_COLS = 120, HELP_ROWS = 40 };
typedef struct HelpCell {
  uint32_t codepoint, fg, bg, attrs;
  uint8_t width, flags;
} HelpCell;
typedef struct HelpCapture {
  HelpCell cells[HELP_ROWS][HELP_COLS];
  int width, height;
} HelpCapture;

static int help_capture_(SampleApp *app, TimuiFrame *frame, void *userdata) {
  HelpCapture *out = (HelpCapture *)userdata;
  TimuiCellBuffer *buffer = timui_frame_buffer(frame);
  int x, y;
  (void)app;
  if (!buffer || buffer->w > HELP_COLS || buffer->h > HELP_ROWS)
    return 0;
  out->width = buffer->w;
  out->height = buffer->h;
  for (y = 0; y < buffer->h; ++y)
    for (x = 0; x < buffer->w; ++x) {
      const TimuiCell *cell = timui_cells_get(buffer, x, y);
      HelpCell *copy = &out->cells[y][x];
      copy->codepoint = cell->codepoint;
      copy->fg = cell->fg;
      copy->bg = cell->bg;
      copy->attrs = cell->attrs;
      copy->width = cell->width;
      copy->flags = cell->flags;
    }
  return 1;
}

static int help_cell_eq_(const HelpCell *a, const HelpCell *b) {
  return a->codepoint == b->codepoint && a->fg == b->fg && a->bg == b->bg &&
         a->attrs == b->attrs && a->width == b->width && a->flags == b->flags;
}

static void help_mouse_(SampleApp *app, int code, int x, int y, char end) {
  char input[64];
  int n = snprintf(input, sizeof input, "\033[<%d;%d;%d%c", code, x + 1, y + 1,
                   end);
  assert(n > 0 && (size_t)n < sizeof input);
  assert(sample_native_keys_(app, input));
}

static TimuiBorlandWindowState help_window_(SampleApp *app,
                                            SampleModel *model) {
  size_t i;
  assert(sample_model_(app, model));
  assert(app->path_id && app->modal && app->help_visible);
  for (i = 0; i < model->value.workspace.window_count; ++i)
    if (model->windows[i].scope_id == 2)
      return model->windows[i];
  assert(!"Help modal window is missing from the real workbench model");
  return model->windows[0];
}

static void help_idle_(SampleApp *app) {
  TimuiInputStatus input;
  assert(timui_input_status(app->ui, &input) == TIMUI_OK);
  assert(!input.queued && !input.maintenance_pending);
  assert(!app->retry && !app->failed);
}

static void help_keys_(SampleApp *app, const char *keys) {
  assert(sample_native_keys_(app, keys));
  assert(sample_native_step_(app));
  help_idle_(app);
}

static void help_native_(int width, int height) {
  char path[] = "/tmp/timui-help-docks-XXXXXX";
  int fd = mkstemp(path), sink = open("/dev/null", O_WRONLY);
  SampleApp *app;
  SampleModel model;
  TimuiBorlandTextSnapshot source;
  TimuiBorlandWindowState modal;
  TimuiBorlandFrameLayout frame;
  TimuiBorlandFrameSpec spec;
  TimuiBorlandEditorPosition position;
  char position_text[44];
  TimuiRect ed, desktop;
  HelpCapture before, opened;
  int x, y, overlap_x, overlap_y, found_text = 0, found_hint = 0;
  assert(fd >= 0 && sink >= 0);
  assert(write(fd, "workspace source", 16) == 16 && close(fd) == 0);
  app = sample_native_open_(path, sink, NULL);
  app->run_supported = true;
  app->pre_end_capture = help_capture_;
  app->pre_end_capture_userdata = &before;
  assert(timui_ui_resize(app->ui, width, height) == TIMUI_OK);
  assert(sample_native_step_(app));
  help_keys_(app, "\0331"); /* Alt+1: open Ed dock. */
  assert(app->dock_right && app->ed.used);
  help_keys_(app, "\033a"); /* Alt+A: open/focus Ask Ed. */
  assert(app->dock_right && app->ed.input_focused);
  help_keys_(app, "\033OP"); /* F1: actual Help command. */
  assert(help_window_(app, &model).rect.w > 0);
  opened = before;
  modal = help_window_(app, &model);
  desktop = app->desktop;
  ed = app->dock_layout.right.pane;
  assert(modal.rect.x >= desktop.x && modal.rect.y >= desktop.y &&
         modal.rect.x + modal.rect.w <= desktop.x + desktop.w &&
         modal.rect.y + modal.rect.h <= desktop.y + desktop.h);
  overlap_x = overlap_y = -1;
  if (ed.w && ed.h) {
    assert(modal.rect.x < ed.x + ed.w && ed.x < modal.rect.x + modal.rect.w);
    overlap_x = ed.x > modal.rect.x ? ed.x : modal.rect.x;
    overlap_y = ed.y > modal.rect.y ? ed.y : modal.rect.y;
    assert(overlap_x < ed.x + ed.w && overlap_y < ed.y + ed.h);
  }
  for (y = modal.rect.y; y < modal.rect.y + modal.rect.h; ++y)
    for (x = modal.rect.x; x < modal.rect.x + modal.rect.w; ++x) {
      const HelpCell *cell = &opened.cells[y][x];
      assert(cell->bg == 0x00aaaau);
      if (x == modal.rect.x || x == modal.rect.x + modal.rect.w - 1 ||
          y == modal.rect.y) {
        assert(cell->fg == 0xffffffu);
      }
      if (y == modal.rect.y + modal.rect.h - 1 &&
          (x == modal.rect.x || x == modal.rect.x + modal.rect.w - 1))
        assert(cell->fg == 0xffffffu && cell->codepoint != ' ');
      if (cell->codepoint == 'F' && x + 1 < modal.rect.x + modal.rect.w &&
          opened.cells[y][x + 1].codepoint == '1')
        found_text = 1;
      if (y == modal.rect.y + modal.rect.h - 1 && cell->codepoint == 'E' &&
          x + 8 < modal.rect.x + modal.rect.w &&
          opened.cells[y][x + 1].codepoint == 's' &&
          opened.cells[y][x + 2].codepoint == 'c')
        found_hint = 1;
    }
  assert(found_text);
  assert(found_hint);
  if (ed.w && ed.h) {
    /* The visible Ed area beyond Help keeps its exact real packed cells. */
    for (y = ed.y + 1; y < ed.y + ed.h - 1; ++y)
      for (x = ed.x + ed.w - 2; x < ed.x + ed.w; ++x)
        if (x >= 0 && x < opened.width && y >= 0 && y < opened.height &&
            !(x >= modal.rect.x && x < modal.rect.x + modal.rect.w &&
              y >= modal.rect.y && y < modal.rect.y + modal.rect.h))
          assert(help_cell_eq_(&before.cells[y][x], &opened.cells[y][x]));
  }
  assert(timui_borland_text_snapshot(app->files[0].text, &source) ==
             TIMUI_BORLAND_OK &&
         source.length == 16 &&
         memcmp(source.bytes.ptr, "workspace source", 16) == 0);

  /* A real Help resize creates horizontal extent, then a shifted wheel must
   * move the Help view without dispatching input into the source or Ed. */
  memset(&spec, 0, sizeof spec);
  spec.bounds = modal.rect;
  spec.title = SAMPLE_SPAN("Help");
  {
    size_t i;
    TimuiBorlandTextSnapshot help_text;
    for (i = 0; i < model.value.view_count; ++i)
      if (model.views[i].state.view_id == modal.view_id)
        break;
    assert(i < model.value.view_count);
    spec.flags = model.views[i].frame_flags | TIMUI_BORLAND_FRAME_ACTIVE;
    assert(timui_borland_text_snapshot(app->path_document, &help_text) ==
           TIMUI_BORLAND_OK);
    assert(timui_borland_editor_position(
               &app->context, &help_text, &model.views[i].state,
               &model.views[i].options, &position) == TIMUI_BORLAND_OK);
    assert(position.physical_row != SIZE_MAX &&
           position.cell_column != SIZE_MAX);
    {
      int n = snprintf(position_text, sizeof position_text, "%zu:%zu",
                       position.physical_row + 1, position.cell_column + 1);
      assert(n > 0 && (size_t)n < sizeof position_text);
      spec.position = (TimuiBorlandSpan){position_text, (size_t)n};
    }
  }
  assert(timui_borland_frame_layout(&app->context, &app->style, &spec,
                                    &frame) == TIMUI_BORLAND_OK);
  assert(frame.resize.w && frame.resize.h);
  x = frame.resize.x;
  y = frame.resize.y;
  help_mouse_(app, 0, x, y, 'M');
  help_mouse_(app, 32, x - 24, y, 'M');
  help_mouse_(app, 0, x - 24, y, 'm');
  help_idle_(app);
  modal = help_window_(app, &model);
  assert(modal.rect.w < 72 && modal.rect.x >= app->desktop.x &&
         modal.rect.x + modal.rect.w <= app->desktop.x + app->desktop.w);
  spec.bounds = modal.rect;
  assert(timui_borland_frame_layout(&app->context, &app->style, &spec,
                                    &frame) == TIMUI_BORLAND_OK);
  assert(frame.hscroll.w > 1);
  {
    uint64_t help_id = modal.view_id;
    TimuiBorlandEditorState old_state;
    size_t i;
    assert(sample_model_(app, &model));
    for (i = 0; i < model.value.view_count; ++i)
      if (model.views[i].state.view_id == help_id)
        break;
    assert(i < model.value.view_count);
    old_state = model.views[i].state;
    help_mouse_(app, 69, frame.content.x + 2, frame.content.y + 2, 'M');
    help_idle_(app);
    assert(sample_model_(app, &model));
    for (i = 0; i < model.value.view_count; ++i)
      if (model.views[i].state.view_id == help_id)
        break;
    assert(i < model.value.view_count);
    assert(model.views[i].state.scroll_x > old_state.scroll_x);
    assert(model.views[i].state.scroll_y == old_state.scroll_y);
    old_state = model.views[i].state;
    help_mouse_(app, 68, frame.content.x + 2, frame.content.y + 2, 'M');
    help_idle_(app);
    assert(sample_model_(app, &model));
    for (i = 0; i < model.value.view_count; ++i)
      if (model.views[i].state.view_id == help_id)
        break;
    assert(i < model.value.view_count);
    assert(model.views[i].state.scroll_x < old_state.scroll_x);
    assert(model.views[i].state.scroll_y == old_state.scroll_y);
    old_state = model.views[i].state;
    if (width >= 120) {
      x = frame.hscroll.x + frame.hscroll.w - 1;
      y = frame.hscroll.y;
      help_mouse_(app, 0, x, y, 'M');
      help_mouse_(app, 0, x, y, 'm');
      help_idle_(app);
      assert(sample_model_(app, &model));
      for (i = 0; i < model.value.view_count; ++i)
        if (model.views[i].state.view_id == help_id)
          break;
      assert(i < model.value.view_count);
      assert(model.views[i].state.scroll_x > old_state.scroll_x);
      assert(model.views[i].state.scroll_y == old_state.scroll_y);
    }
    assert(timui_borland_text_snapshot(app->files[0].text, &source) ==
               TIMUI_BORLAND_OK &&
           source.length == 16 &&
           memcmp(source.bytes.ptr, "workspace source", 16) == 0);
  }

  /* Click the part of Ed covered by Help: the modal remains the only active
   * window and the underlying source stays byte-for-byte unchanged. */
  modal = help_window_(app, &model);
  if (overlap_x >= 0) {
    help_mouse_(app, 0, overlap_x, overlap_y, 'M');
    help_mouse_(app, 0, overlap_x, overlap_y, 'm');
    help_idle_(app);
    assert(app->help_visible && app->dock_right && app->ed.used);
    assert(help_window_(app, &model).view_id == modal.view_id);
  }
  assert(timui_borland_text_snapshot(app->files[0].text, &source) ==
             TIMUI_BORLAND_OK &&
         source.length == 16 &&
         memcmp(source.bytes.ptr, "workspace source", 16) == 0);
  help_keys_(app, "\033"); /* Escape closes Help. */
  assert(!app->help_visible && !app->modal && app->dock_right && app->ed.used);
  assert(timui_borland_text_snapshot(app->files[0].text, &source) ==
             TIMUI_BORLAND_OK &&
         source.length == 16 &&
         memcmp(source.bytes.ptr, "workspace source", 16) == 0);
  sample_cleanup_(app);
  assert(!app->failed);
  free(app);
  assert(close(sink) == 0 && unlink(path) == 0);
}

int main(void) {
  (void)borland_sample_run;
  help_native_(80, 22);
  help_native_(120, 40);
  puts("Turbo Help floating dock/modal paint, scroll and input PASS");
  return 0;
}
