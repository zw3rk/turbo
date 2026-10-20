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

static TimuiBorlandFrameLayout help_frame_(SampleApp *app, SampleModel *model,
                                           TimuiBorlandWindowState modal) {
  TimuiBorlandFrameLayout layout;
  TimuiBorlandFrameSpec spec;
  TimuiBorlandEditorPosition position;
  TimuiBorlandTextSnapshot text;
  char position_text[44];
  size_t i;
  int n;
  memset(&spec, 0, sizeof spec);
  spec.bounds = modal.rect;
  spec.title = SAMPLE_SPAN("Help");
  for (i = 0; i < model->value.view_count; ++i)
    if (model->views[i].state.view_id == modal.view_id)
      break;
  assert(i < model->value.view_count);
  spec.flags = model->views[i].frame_flags | TIMUI_BORLAND_FRAME_ACTIVE;
  assert(timui_borland_text_snapshot(app->path_document, &text) ==
         TIMUI_BORLAND_OK);
  assert(timui_borland_editor_position(
             &app->context, &text, &model->views[i].state,
             &model->views[i].options, &position) == TIMUI_BORLAND_OK);
  assert(position.physical_row != SIZE_MAX && position.cell_column != SIZE_MAX);
  n = snprintf(position_text, sizeof position_text, "%zu:%zu",
               position.physical_row + 1, position.cell_column + 1);
  assert(n > 0 && (size_t)n < sizeof position_text);
  spec.position = (TimuiBorlandSpan){position_text, (size_t)n};
  assert(timui_borland_frame_layout(&app->context, &app->style, &spec,
                                    &layout) == TIMUI_BORLAND_OK);
  return layout;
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
  TimuiBorlandFrameLayout frame, initial_frame;
  TimuiRect ed, desktop;
  HelpCapture live, before, opened;
  static const char first_help_line[] =
      "  --- File & Workspace -------------------------------------------";
  int x, y, overlap_x, overlap_y, found_dash_over_ed = 0, found_hint = 0;
  assert(fd >= 0 && sink >= 0);
  assert(write(fd, "workspace source", 16) == 16 && close(fd) == 0);
  app = sample_native_open_(path, sink, NULL);
  app->run_supported = true;
  app->pre_end_capture = help_capture_;
  app->pre_end_capture_userdata = &live;
  assert(timui_ui_resize(app->ui, width, height) == TIMUI_OK);
  assert(sample_native_step_(app));
  help_keys_(app, "\0331"); /* Alt+1: open Ed dock. */
  assert(app->dock_right && app->ed.used);
  help_keys_(app, "\033a"); /* Alt+A: open/focus Ask Ed. */
  assert(app->dock_right && app->ed.input_focused);
  before = live; /* Immutable real Ed frame before Help overlays it. */
  help_keys_(app, "\033OP"); /* F1: actual Help command. */
  assert(help_window_(app, &model).rect.w > 0);
  opened = live;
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
  initial_frame = help_frame_(app, &model, modal);
  assert(initial_frame.content.w >= (int)(sizeof first_help_line - 1u));
  for (x = 0; x < (int)(sizeof first_help_line - 1u); ++x)
    assert(opened.cells[initial_frame.content.y][initial_frame.content.x + x]
               .codepoint == (unsigned char)first_help_line[x]);
  if (ed.w && ed.h) {
    for (x = 0; x < (int)(sizeof first_help_line - 1u); ++x) {
      int cell_x = initial_frame.content.x + x;
      if (cell_x >= ed.x && cell_x < ed.x + ed.w && first_help_line[x] == '-') {
        found_dash_over_ed = 1;
        assert(before.cells[initial_frame.content.y][cell_x].codepoint != '-' ||
               before.cells[initial_frame.content.y][cell_x].bg != 0x00aaaau);
      }
    }
    assert(found_dash_over_ed);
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
      if (y == modal.rect.y + modal.rect.h - 1 && cell->codepoint == 'E' &&
          x + 8 < modal.rect.x + modal.rect.w &&
          opened.cells[y][x + 1].codepoint == 's' &&
          opened.cells[y][x + 2].codepoint == 'c')
        found_hint = 1;
    }
  assert(found_hint);
  assert(opened.cells[modal.rect.y + 2][modal.rect.x + modal.rect.w - 1]
             .codepoint != ' ');
  if (ed.w && ed.h) {
    /* The visible Ed area beyond Help keeps its exact real packed cells. */
    for (y = ed.y + 1; y < ed.y + ed.h - 1; ++y)
      for (x = ed.x + ed.w - 2; x < ed.x + ed.w; ++x)
        if (x >= 0 && x < opened.width && y >= 0 && y < opened.height &&
            !(x >= modal.rect.x && x < modal.rect.x + modal.rect.w &&
              y >= modal.rect.y && y < modal.rect.y + modal.rect.h))
          assert(help_cell_eq_(&before.cells[y][x], &opened.cells[y][x]));
  }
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

  /* A real Help resize creates horizontal extent, then a shifted wheel must
   * move the Help view without dispatching input into the source or Ed. */
  frame = help_frame_(app, &model, modal);
  assert(frame.resize.w && frame.resize.h);
  x = frame.resize.x;
  y = frame.resize.y;
  help_mouse_(app, 0, x, y, 'M');
  help_mouse_(app, 32, x - 24, y, 'M');
  help_mouse_(app, 0, x - 24, y, 'm');
  help_idle_(app);
  modal = help_window_(app, &model);
  frame = help_frame_(app, &model, modal);
  assert(modal.rect.w < 72 && modal.rect.x >= app->desktop.x &&
         modal.rect.x + modal.rect.w <= app->desktop.x + app->desktop.w);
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

  /* After narrowing Help, clicks in the uncovered Ed input and menu bar are
   * still blocked by the modal scope, with no state or overlay change. */
  modal = help_window_(app, &model);
  if (ed.w && ed.h) {
    TimuiRect input_box =
        sample_ed_input_rect_(app, ed, NULL, NULL, 0, NULL, NULL);
    TimuiBorlandWindowState active = modal;
    uint64_t active_window = model.value.workspace.active_window;
    uint64_t focus = model.value.workspace.focus;
    uint64_t focus_generation = model.value.workspace.focus_generation;
    uint64_t modal_scope = model.value.workspace.modal_scope;
    uint64_t popup_scope = model.value.workspace.popup_scope;
    size_t ed_input_len = app->ed.input_len;
    bool ed_input_focused = app->ed.input_focused;
    char ed_input[sizeof app->ed.input];
    memcpy(ed_input, app->ed.input, sizeof ed_input);
    assert(input_box.w > 4 && input_box.h > 0);
    assert(modal_scope != 0 && popup_scope == 0);
    x = input_box.x + 2;
    y = input_box.y + input_box.h / 2;
    help_mouse_(app, 0, x, y, 'M');
    help_mouse_(app, 0, x, y, 'm');
    help_idle_(app);
    assert(sample_model_(app, &model));
    assert(model.value.workspace.modal_scope == modal_scope &&
           model.value.workspace.popup_scope == popup_scope &&
           model.value.workspace.active_window == active_window &&
           model.value.workspace.focus == focus &&
           model.value.workspace.focus_generation == focus_generation);
    assert(app->ed.input_focused == ed_input_focused &&
           app->ed.input_len == ed_input_len &&
           memcmp(app->ed.input, ed_input, sizeof ed_input) == 0 &&
           !app->workbench->frontend.menu.open);
    assert(help_window_(app, &model).view_id == active.view_id);
    /* The top menu is likewise inert while the modal owns the desktop. */
    help_mouse_(app, 0, 3, 0, 'M');
    help_mouse_(app, 0, 3, 0, 'm');
    help_idle_(app);
    assert(sample_model_(app, &model));
    assert(model.value.workspace.modal_scope == modal_scope &&
           model.value.workspace.popup_scope == popup_scope &&
           model.value.workspace.active_window == active_window &&
           model.value.workspace.focus == focus &&
           model.value.workspace.focus_generation == focus_generation &&
           !app->workbench->frontend.menu.open);
    assert(app->ed.input_focused == ed_input_focused &&
           app->ed.input_len == ed_input_len &&
           memcmp(app->ed.input, ed_input, sizeof ed_input) == 0);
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
  help_native_(90, 35);
  puts("Turbo Help floating dock/modal paint, scroll and input PASS");
  return 0;
}
