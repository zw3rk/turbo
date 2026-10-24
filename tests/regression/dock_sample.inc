/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
 * Dock cases at the real sample: production parser, routing and frame code,
 * one logical clock, bounded frames, no PTY. Claims K1 to K9, A1 to A5, C1 to
 * C5 and P1 of docs/research/turbo-modern-docking/REVIEW.md. Included by
 * tests/regression/test_borland_dock.c; not a standalone unit. */

/* ---- the real sample: one logical clock, bounded frames --------------- */
typedef struct {
  SampleApp *app;
  char directory[64], first[128], second[128];
  int sink;
  TimuiConfig config;
  TimuiOutputOptions output;
} Ds;
static void ds_step_(Ds *s) {
  TimuiFrame *frame = NULL;
  assert(timui_begin_nonblocking_result(s->app->ui, &frame) == TIMUI_OK);
  assert(frame && sample_frame_at_(s->app, frame, clock_ms_));
  /* /dev/null output: this real deadline only contains descriptor cleanup. */
  assert(timui_output_progress(s->app->ui, timui_now_ms(), NULL) == TIMUI_OK);
  assert(!s->app->failed);
}
/* Two frames after the input drained: an effect of the last frame (a toggle)
 * reaches the layout of the next one. */
static void ds_settle_(Ds *s) {
  ds_step_(s);
  ds_step_(s);
}
static void ds_keys_(Ds *s, const char *keys) {
  size_t i, length = strlen(keys);
  TimuiInputStatus input;
  assert(write(s->app->input_pipe[1], keys, length) == (ssize_t)length);
  for (i = 0; i < 64; ++i) {
    ds_step_(s);
    assert(timui_input_status(s->app->ui, &input) == TIMUI_OK);
    if (!input.queued && !input.maintenance_pending) {
      ds_settle_(s);
      return;
    }
    clock_ms_ += input.maintenance_pending ? input.maintenance_delay_ms : 1u;
  }
  assert(!"input debt must drain within 64 explicit frames");
}
static void ds_write_file_(const char *path, const char *bytes) {
  int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
  assert(fd >= 0 && write(fd, bytes, strlen(bytes)) == (ssize_t)strlen(bytes));
  assert(close(fd) == 0);
}
static void ds_open_(Ds *s, int w, int h, bool ascii) {
  SampleApp *app = calloc(1, sizeof *app);
  TimuiTheme theme = timui_borland_theme();
  TimuiBorlandAppearance appearance = timui_borland_appearance(ascii);
  TimuiConfig config = TIMUI_CONFIG_INIT;
  TimuiOutputOptions output = TIMUI_OUTPUT_OPTIONS_INIT;
  assert(app);
  memset(s, 0, sizeof *s);
  s->app = app;
  memcpy(s->directory, "/tmp/timui-dock-XXXXXX",
         sizeof "/tmp/timui-dock-XXXXXX");
  assert(mkdtemp(s->directory));
  assert(snprintf(s->first, sizeof s->first, "%s/one.c", s->directory) > 0);
  assert(snprintf(s->second, sizeof s->second, "%s/two.c", s->directory) > 0);
  ds_write_file_(s->first, "alpha");
  ds_write_file_(s->second, "beta");
  s->sink = open("/dev/null", O_WRONLY);
  assert(s->sink >= 0);
  app->args.path = s->first;
  app->job = TURBO_C_JOB_INIT;
  app->input_pipe[0] = app->input_pipe[1] = -1;
  assert(pipe(app->input_pipe) == 0);
  assert(timui_borland_context_init(&app->context, NULL) == TIMUI_BORLAND_OK);
  assert(timui_borland_scratch_init(&app->scratch, &app->context,
                                    128u * 1024u) == TIMUI_BORLAND_OK);
  s->config = config;
  s->output = output;
  s->config.flags = 0;
  s->config.input_fd = app->input_pipe[0];
  s->config.output_fd = s->sink;
  s->output.mode = TIMUI_OUTPUT_RETAINED;
  s->output.max_pending_bytes = 1024u * 1024u;
  assert(timui_open_bounded(&s->config, &s->output, timui_now_ms(), &app->ui) ==
         TIMUI_OK);
  assert(timui_ui_resize(app->ui, w, h) == TIMUI_OK);
  assert(timui_routed_input_configure(app->ui, true) == TIMUI_OK);
  assert(timui_borland_style_install(&app->context, app->ui, &app->style,
                                     &theme, &appearance, NULL, 1,
                                     NULL) == TIMUI_BORLAND_OK);
  ds_step_(s);
  ds_settle_(s);
}
static void ds_resize_(Ds *s, int w, int h) {
  assert(timui_ui_resize(s->app->ui, w, h) == TIMUI_OK);
  ds_settle_(s);
}
static void ds_close_(Ds *s) {
  sample_cleanup_(s->app);
  assert(!s->app->failed);
  free(s->app);
  assert(close(s->sink) == 0);
  (void)unlink(s->first);
  (void)unlink(s->second);
  assert(rmdir(s->directory) == 0);
}
static void ds_open_path_(Ds *s, const char *path) {
  ds_keys_(s, "\033[13~"); /* F3 */
  ds_keys_(s, "\001\177");
  ds_keys_(s, path);
  ds_keys_(s, "\r");
}
/* F10, Right x4, Down: the Window dropdown, as the Stack lane walks it. */
static void ds_window_menu_(Ds *s) {
  ds_keys_(s, "\033[21~\033[C\033[C\033[C\033[C\033[B");
}

/* ---- observation ------------------------------------------------------ */
static uint32_t ds_cell_(Ds *s, int x, int y) {
  const TimuiCell *cell;
  if (x < 0 || y < 0 || x >= s->app->ui->prev.w || y >= s->app->ui->prev.h)
    return 0;
  cell = timui_cells_get(&s->app->ui->prev, x, y);
  return cell ? cell->codepoint : 0;
}
static uint32_t ds_glyph_(const TimuiBorlandGlyph *g) {
  uint32_t cp = 0;
  (void)timui_utf8_decode(g->bytes, g->len, &cp);
  return cp;
}
static uint32_t ds_vertical_(Ds *s) {
  return ds_glyph_(&s->app->style.appearance.border_inactive.vertical);
}
static uint32_t ds_horizontal_(Ds *s) {
  return ds_glyph_(&s->app->style.appearance.border_inactive.horizontal);
}
static bool ds_text_at_(Ds *s, int x, int y, const char *text) {
  size_t i;
  for (i = 0; text[i]; ++i)
    if (ds_cell_(s, x + (int)i, y) != (uint32_t)(unsigned char)text[i])
      return false;
  return true;
}
/* Column of the first occurrence of text on row y, or -1. */
static int ds_find_(Ds *s, int y, const char *text) {
  int x;
  for (x = 0; x < s->app->ui->prev.w; ++x)
    if (ds_text_at_(s, x, y, text))
      return x;
  return -1;
}
static bool ds_screen_has_(Ds *s, const char *text) {
  int y;
  for (y = 0; y < s->app->ui->prev.h; ++y)
    if (ds_find_(s, y, text) >= 0)
      return true;
  return false;
}
/* Every cell of the screen, for before-and-after comparisons. */
typedef struct {
  int w, h;
  uint32_t cp[200 * 60];
} DsScreen;
static void ds_snap_(Ds *s, DsScreen *out) {
  int x, y;
  out->w = s->app->ui->prev.w;
  out->h = s->app->ui->prev.h;
  assert(out->w <= 200 && out->h <= 60);
  for (y = 0; y < out->h; ++y)
    for (x = 0; x < out->w; ++x)
      out->cp[y * out->w + x] = ds_cell_(s, x, y);
}
static bool ds_same_row_(const DsScreen *a, const DsScreen *b, int y) {
  int x;
  for (x = 0; x < a->w; ++x)
    if (a->cp[y * a->w + x] != b->cp[y * b->w + x])
      return false;
  return a->w == b->w;
}
static bool ds_same_rect_(TimuiRect a, TimuiRect b) {
  return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}
static bool ds_inside_(TimuiRect r, TimuiRect area) {
  return r.x >= area.x && r.y >= area.y && r.x + r.w <= area.x + area.w &&
         r.y + r.h <= area.y + area.h;
}
static bool ds_same_layout_(const TimuiBorlandDockLayout *a,
                            const TimuiBorlandDockLayout *b) {
  return ds_same_rect_(a->left.pane, b->left.pane) &&
         ds_same_rect_(a->left.separator, b->left.separator) &&
         ds_same_rect_(a->right.pane, b->right.pane) &&
         ds_same_rect_(a->right.separator, b->right.separator) &&
         ds_same_rect_(a->bottom.pane, b->bottom.pane) &&
         ds_same_rect_(a->bottom.separator, b->bottom.separator) &&
         ds_same_rect_(a->center, b->center);
}
/* The desktop of a w x h terminal: menu row above, two status rows below. */
static TimuiRect ds_desktop_(int w, int h) {
  TimuiRect d = TIMUI_RECT(0, 0, w, h);
  if (d.h >= 4) {
    ++d.y;
    d.h -= 3;
  } else if (d.h > 0)
    --d.h;
  return d;
}
/* The reducer, called as the sample's wanted sizes say: 20 columns on the
 * left, 30 with a rule on the right, 6 rows with a rule at the bottom. */
static TimuiBorlandDockLayout ds_reduce_(int w, int h, bool l, bool r, bool b) {
  TimuiBorlandDockSpec spec;
  TimuiBorlandDockLayout layout;
  memset(&spec, 0, sizeof spec);
  spec.bounds = ds_desktop_(w, h);
  spec.left = (TimuiBorlandDock){l, 20, false};
  spec.right = (TimuiBorlandDock){r, 30, true};
  spec.bottom = (TimuiBorlandDock){b, 6, true};
  CHECK(timui_borland_dock_layout(&spec, &layout) == TIMUI_BORLAND_OK);
  return layout;
}
/* The window area: the desktop minus the Right and Bottom zones. */
static TimuiRect ds_area_(int w, int h, const TimuiBorlandDockLayout *l) {
  TimuiRect a = ds_desktop_(w, h);
  a.w -= l->right.pane.w + l->right.separator.w;
  a.h -= l->bottom.pane.h + l->bottom.separator.h;
  return a;
}
static TimuiRect ds_screen_area_(Ds *s) {
  return ds_area_(s->app->ui->prev.w, s->app->ui->prev.h, &s->app->dock_layout);
}
/* The canvas of the last frame: the desktop minus every shown dock zone. */
static TimuiRect ds_canvas_(Ds *s) { return s->app->dock_layout.center; }
typedef struct {
  size_t count;
  TimuiRect rect[SAMPLE_VIEWS + 2u];
  bool maximized[SAMPLE_VIEWS + 2u];
  uint64_t epoch, active;
} DsWindows;
static DsWindows ds_windows_(Ds *s) {
  SampleModel model;
  DsWindows w;
  size_t i;
  memset(&w, 0, sizeof w);
  assert(sample_model_(s->app, &model));
  w.count = model.value.workspace.window_count;
  for (i = 0; i < w.count; ++i) {
    w.rect[i] = model.windows[i].rect;
    w.maximized[i] = model.windows[i].maximized;
  }
  w.epoch = model.value.workspace.epoch;
  w.active = model.value.workspace.active_window;
  return w;
}
static bool ds_same_windows_(const DsWindows *a, const DsWindows *b) {
  size_t i;
  if (a->count != b->count || a->epoch != b->epoch || a->active != b->active)
    return false;
  for (i = 0; i < a->count; ++i)
    if (!ds_same_rect_(a->rect[i], b->rect[i]) ||
        a->maximized[i] != b->maximized[i])
      return false;
  return true;
}
static void ds_doc_(Ds *s, const char *expected) {
  TimuiBorlandTextSnapshot snapshot;
  CHECK(timui_borland_text_snapshot(s->app->files[0].text, &snapshot) ==
        TIMUI_BORLAND_OK);
  CHECK(snapshot.length == strlen(expected) &&
        memcmp(snapshot.bytes.ptr, expected, snapshot.length) == 0);
}
static bool ds_intent_(Ds *s, bool l, bool r, bool b) {
  return s->app->dock_left == l && s->app->dock_right == r &&
         s->app->dock_bottom == b;
}
/* The layout that the frame computed equals the reducer for these intents. */
static void ds_layout_is_(Ds *s, bool l, bool r, bool b) {
  TimuiBorlandDockLayout expected =
      ds_reduce_(s->app->ui->prev.w, s->app->ui->prev.h, l, r, b);
  CHECK(ds_same_layout_(&s->app->dock_layout, &expected));
}

/* ---- positive cases --------------------------------------------------- */

/* K1, K2, C1: Alt-0 toggles the Left Dock; the title is Workspace. */
static void sample_alt_0_toggles_left_(void) {
  Ds s;
  ds_open_(&s, 100, 30, false);
  CHECK(ds_intent_(&s, true, false, false));
  CHECK(ds_text_at_(&s, 1, 1, "Workspace"));
  ds_keys_(&s, "\0330");
  CHECK(ds_intent_(&s, false, false, false));
  CHECK(s.app->dock_layout.left.pane.w == 0 &&
        !ds_text_at_(&s, 1, 1, "Workspace"));
  ds_keys_(&s, "\0330");
  CHECK(ds_intent_(&s, true, false, false));
  CHECK(s.app->dock_layout.left.pane.w == 20 &&
        ds_text_at_(&s, 1, 1, "Workspace"));
  ds_doc_(&s, "alpha");
  ds_close_(&s);
}
/* K1, K2: Alt-1 toggles the Right Dock. */
static void sample_alt_1_toggles_right_(void) {
  Ds s;
  ds_open_(&s, 100, 30, false);
  ds_keys_(&s, "\0331");
  CHECK(ds_intent_(&s, true, true, false));
  ds_layout_is_(&s, true, true, false);
  CHECK(s.app->dock_layout.right.separator.x == 80);
  CHECK(ds_cell_(&s, 80, 5) == ds_vertical_(&s));
  ds_keys_(&s, "\0331");
  CHECK(ds_intent_(&s, true, false, false));
  CHECK(s.app->dock_layout.right.pane.w == 0 &&
        ds_cell_(&s, 80, 5) != ds_vertical_(&s));
  ds_doc_(&s, "alpha");
  ds_close_(&s);
}
/* K7: the Bottom Dock toggles by its Window-menu row (mnemonic M). */
static void sample_bottom_toggle_menu_(void) {
  Ds s;
  ds_open_(&s, 100, 30, false);
  ds_window_menu_(&s);
  CHECK(ds_screen_has_(&s, "Messages"));
  ds_keys_(&s, "m");
  CHECK(ds_intent_(&s, true, false, true));
  ds_layout_is_(&s, true, false, true);
  CHECK(s.app->dock_layout.bottom.separator.y == 22 &&
        s.app->dock_layout.bottom.pane.h == 5);
  ds_window_menu_(&s);
  ds_keys_(&s, "m");
  CHECK(ds_intent_(&s, true, false, false));
  ds_close_(&s);
}
/* Q4: Alt-M is the provisional key of the Bottom Dock. One case, so the
 * user's later choice of key changes this case only. */
static void sample_alt_m_toggles_bottom_(void) {
  Ds s;
  ds_open_(&s, 100, 30, false);
  ds_keys_(&s, "\033m");
  CHECK(ds_intent_(&s, true, false, true));
  ds_keys_(&s, "\033m");
  CHECK(ds_intent_(&s, true, false, false));
  ds_doc_(&s, "alpha");
  ds_close_(&s);
}
/* K8: intent survives a shrink and a growth; a closed dock stays closed. */
static void sample_toggle_then_resize_(void) {
  Ds s;
  ds_open_(&s, 100, 30, false);
  ds_keys_(&s, "\0331\033m");
  ds_layout_is_(&s, true, true, true);
  ds_resize_(&s, 80, 25);
  CHECK(ds_intent_(&s, true, true, true));
  ds_layout_is_(&s, true, true, true);
  CHECK(s.app->dock_layout.right.pane.w == 0);
  ds_resize_(&s, 160, 50);
  CHECK(ds_intent_(&s, true, true, true));
  ds_layout_is_(&s, true, true, true);
  CHECK(s.app->dock_layout.right.pane.w > 0);
  ds_resize_(&s, 30, 10); /* below the floor: no dock, intent kept */
  CHECK(ds_intent_(&s, true, true, true));
  CHECK(s.app->dock_layout.left.pane.w == 0 &&
        s.app->dock_layout.bottom.pane.h == 0);
  ds_keys_(&s, "\0331"); /* close the Right Dock where it is not shown */
  ds_resize_(&s, 160, 50);
  CHECK(ds_intent_(&s, true, false, true));
  ds_layout_is_(&s, true, false, true);
  CHECK(s.app->dock_layout.right.pane.w == 0);
  ds_close_(&s);
}
/* D7 through the production frame path: a walk of terminal widths, then of
 * heights, with every dock open. */
static void sample_collapse_order_terminal_(void) {
  static const int widths[] = {170, 130, 110, 105, 100, 99, 95,
                               90,  85,  80,  79,  70,  60};
  static const int heights[] = {50, 40, 30, 28, 27, 26, 25, 24, 23, 20};
  Ds s;
  size_t i;
  int previous_right = 1 << 20, previous_bottom = 1 << 20;
  ds_open_(&s, 170, 40, false);
  ds_keys_(&s, "\0331\033m");
  for (i = 0; i < sizeof widths / sizeof widths[0]; ++i) {
    TimuiBorlandDockLayout *l;
    DsWindows w;
    ds_resize_(&s, widths[i], 40);
    ds_layout_is_(&s, true, true, true);
    l = &s.app->dock_layout;
    CHECK(l->right.pane.w + l->right.separator.w <= previous_right);
    previous_right = l->right.pane.w + l->right.separator.w;
    CHECK(l->left.pane.w == 0 || l->center.w >= 60);
    /* The Right Dock gives way before the Left Dock shrinks. */
    CHECK(l->left.pane.w == 0 || l->left.pane.w == 20);
    CHECK(ds_text_at_(&s, 1, 1, "Workspace") == (l->left.pane.w > 0));
    w = ds_windows_(&s);
    CHECK(ds_inside_(w.rect[0], ds_screen_area_(&s)));
  }
  ds_resize_(&s, 160, 50);
  for (i = 0; i < sizeof heights / sizeof heights[0]; ++i) {
    TimuiBorlandDockLayout *l;
    int rows;
    ds_resize_(&s, 160, heights[i]);
    ds_layout_is_(&s, true, true, true);
    l = &s.app->dock_layout;
    rows = l->bottom.pane.h + l->bottom.separator.h;
    CHECK(rows <= previous_bottom || previous_bottom == 1 << 20 || i == 0);
    previous_bottom = rows;
    CHECK(rows == 0 || l->center.h >= 18);
  }
  ds_close_(&s);
}
/* A terminal of 80x25 with every dock open stays usable. */
static void sample_80x25_usable_(void) {
  Ds s;
  TimuiRect card, area;
  DsWindows w;
  ds_open_(&s, 80, 25, false);
  ds_keys_(&s, "\0331\033m");
  ds_layout_is_(&s, true, true, true);
  CHECK(ds_same_rect_(s.app->dock_layout.center, TIMUI_RECT(20, 1, 60, 18)));
  ds_keys_(&s, "x");
  ds_doc_(&s, "xalpha");
  ds_keys_(&s, "\033[13~");
  CHECK(s.app->modal);
  w = ds_windows_(&s);
  card = w.rect[w.count - 1u];
  area = ds_screen_area_(&s);
  CHECK(ds_inside_(card, area));
  ds_keys_(&s, "\033");
  CHECK(!s.app->modal);
  ds_close_(&s);
}
/* A5, A2, A3: Stack in the canvas with the Left, Right and Bottom docks
 * open. The canvas is the desktop minus every shown zone. */
static void sample_stack_in_canvas_(void) {
  Ds s;
  TimuiRect canvas;
  DsWindows w;
  size_t i;
  ds_open_(&s, 100, 30, false);
  ds_open_path_(&s, s.second);
  ds_keys_(&s, "\0331\033m");
  canvas = ds_canvas_(&s);
  CHECK(ds_same_rect_(canvas, TIMUI_RECT(20, 1, 60, 21)));
  ds_window_menu_(&s);
  ds_keys_(&s, "s");
  w = ds_windows_(&s);
  CHECK(w.count == 2);
  CHECK(ds_same_rect_(w.rect[0], canvas));
  for (i = 0; i < w.count; ++i)
    CHECK(ds_inside_(w.rect[i], canvas));
  CHECK(w.rect[1].x == canvas.x + 3 && w.rect[1].y == canvas.y + 2);
  ds_close_(&s);
}
/* A5: with the Left Dock alone, Stack starts at its right edge. */
static void sample_stack_left_open_in_canvas_(void) {
  Ds s;
  TimuiRect canvas;
  DsWindows w;
  ds_open_(&s, 100, 30, false);
  ds_open_path_(&s, s.second);
  canvas = ds_canvas_(&s);
  CHECK(ds_same_rect_(canvas, TIMUI_RECT(20, 1, 80, 27)));
  ds_window_menu_(&s);
  ds_keys_(&s, "s");
  w = ds_windows_(&s);
  CHECK(w.count == 2);
  CHECK(ds_same_rect_(w.rect[0], canvas));
  CHECK(ds_same_rect_(w.rect[1], TIMUI_RECT(23, 3, 77, 25)));
  ds_close_(&s);
}
/* A5: with the Left Dock closed, Stack starts at the left edge as before. */
static void sample_stack_left_closed_unchanged_(void) {
  Ds s;
  DsWindows w;
  ds_open_(&s, 100, 30, false);
  ds_open_path_(&s, s.second);
  ds_keys_(&s, "\0330");
  ds_window_menu_(&s);
  ds_keys_(&s, "s");
  w = ds_windows_(&s);
  CHECK(w.count == 2);
  CHECK(ds_same_rect_(w.rect[0], TIMUI_RECT(0, 1, 100, 27)));
  CHECK(ds_same_rect_(w.rect[1], TIMUI_RECT(3, 3, 97, 25)));
  ds_close_(&s);
}
/* A5: the startup window fills the canvas; without a shown Left Dock it
 * fills the desktop. A 70x20 terminal shows no dock. */
static void sample_startup_window_in_canvas_(void) {
  Ds s;
  DsWindows w;
  ds_open_(&s, 100, 30, false);
  w = ds_windows_(&s);
  CHECK(w.count == 1);
  CHECK(ds_same_rect_(w.rect[0], TIMUI_RECT(20, 1, 80, 27)));
  CHECK(ds_same_rect_(w.rect[0], ds_canvas_(&s)));
  ds_close_(&s);
  ds_open_(&s, 70, 20, false);
  w = ds_windows_(&s);
  CHECK(w.count == 1);
  CHECK(s.app->dock_layout.left.pane.w == 0);
  CHECK(ds_same_rect_(w.rect[0], ds_desktop_(70, 20)));
  ds_close_(&s);
}
/* A5: a window opened by File / Open or from the Workspace list starts in
 * the canvas with the Left Dock open, and in the desktop with it closed. */
static void sample_opened_windows_left_in_canvas_(void) {
  Ds s;
  DsWindows w;
  ds_open_(&s, 100, 30, false);
  ds_open_path_(&s, s.second);
  w = ds_windows_(&s);
  CHECK(w.count == 2 && ds_same_rect_(w.rect[1], TIMUI_RECT(20, 1, 80, 27)));
  ds_keys_(&s, "\017\r");
  w = ds_windows_(&s);
  CHECK(w.count == 3 && ds_same_rect_(w.rect[2], TIMUI_RECT(20, 1, 80, 27)));
  ds_close_(&s);
  ds_open_(&s, 100, 30, false);
  ds_keys_(&s, "\0330");
  ds_open_path_(&s, s.second);
  w = ds_windows_(&s);
  CHECK(w.count == 2 && ds_same_rect_(w.rect[1], TIMUI_RECT(0, 1, 100, 27)));
  ds_close_(&s);
}
/* A5, A2: a new source window starts in the canvas. The compiler window
 * still starts in the window area (the canvas plus the Left zone): the frozen
 * test_sample_compiler_zoom_resize.c line 223 pins the width that it has after
 * the terminal grows. See the approval request in the report of 2026-10-07. */
static void sample_new_window_in_canvas_(void) {
  Ds s;
  TimuiRect canvas, area;
  DsWindows w;
  ds_open_(&s, 100, 30, false);
  ds_keys_(&s, "\0331\033m");
  canvas = ds_canvas_(&s);
  ds_open_path_(&s, s.second);
  w = ds_windows_(&s);
  CHECK(w.count == 2 && ds_same_rect_(w.rect[1], canvas));
  s.app->compile_finished = true;
  assert(sample_tool_open_(s.app));
  ds_settle_(&s);
  w = ds_windows_(&s);
  CHECK(w.count == 3);
  area = ds_screen_area_(&s);
  CHECK(ds_inside_(w.rect[2], area) && w.rect[2].h == 8 &&
        w.rect[2].y + w.rect[2].h == area.y + area.h);
  ds_close_(&s);
}
/* A2: the modal card is centered in the window area, not in the desktop.
 * With the Left Dock closed and the Right Dock open that area has 70 columns,
 * so a 60 column card starts at column 5. */
static void sample_card_centered_in_window_area_(void) {
  Ds s;
  TimuiRect area, card;
  DsWindows w;
  ds_open_(&s, 100, 30, false);
  ds_keys_(&s, "\0330\0331");
  area = ds_screen_area_(&s);
  CHECK(ds_same_rect_(area, TIMUI_RECT(0, 1, 70, 27)));
  ds_keys_(&s, "\033[13~");
  CHECK(s.app->modal);
  w = ds_windows_(&s);
  card = w.rect[w.count - 1u];
  CHECK(card.x == 5 && card.w == 60);
  CHECK(card.y == area.y + (area.h - card.h) / 2 && card.h == 7);
  ds_close_(&s);
}
/* A5, A2: a window opened from the Workspace list starts in the canvas. */
static void sample_list_window_in_canvas_(void) {
  Ds s;
  TimuiRect canvas;
  DsWindows w;
  ds_open_(&s, 100, 30, false);
  ds_keys_(&s, "\0331\033m");
  canvas = ds_canvas_(&s);
  CHECK(ds_same_rect_(canvas, TIMUI_RECT(20, 1, 60, 21)));
  ds_keys_(&s, "\017\r");
  w = ds_windows_(&s);
  CHECK(w.count == 2 && ds_same_rect_(w.rect[1], canvas));
  ds_close_(&s);
}
/* C1: the Left Dock title. */
static void sample_left_title_workspace_(void) {
  Ds s;
  ds_open_(&s, 100, 30, false);
  CHECK(ds_text_at_(&s, 1, 1, "Workspace"));
  CHECK(ds_text_at_(&s, 1, 2, "one.c"));
  ds_close_(&s);
}
/* C2, C3, C5: separators, titles and empty bodies of the placeholders. */
static void ds_placeholders_(bool ascii) {
  Ds s;
  DsScreen closed, open;
  TimuiBorlandDockLayout *l;
  DsWindows before, after;
  int x, y;
  ds_open_(&s, 100, 30, ascii);
  ds_snap_(&s, &closed);
  ds_keys_(&s, "\0331\033m");
  l = &s.app->dock_layout;
  ds_snap_(&s, &open);
  CHECK(ds_vertical_(&s) == (ascii ? '|' : 0x2502));
  CHECK(ds_horizontal_(&s) == (ascii ? '-' : 0x2500));
  for (y = l->right.separator.y;
       y < l->right.separator.y + l->right.separator.h; ++y)
    CHECK(ds_cell_(&s, l->right.separator.x, y) == ds_vertical_(&s));
  CHECK(ds_text_at_(&s, l->right.pane.x + 1, l->right.pane.y, "Ed"));
  for (y = l->right.pane.y + 1; y < l->right.pane.y + l->right.pane.h; ++y)
    for (x = l->right.pane.x; x < l->right.pane.x + l->right.pane.w; ++x)
      CHECK(ds_cell_(&s, x, y) == ' ');
  y = l->bottom.separator.y;
  CHECK(ds_text_at_(&s, l->bottom.separator.x + 1, y, "Message"));
  for (x = l->bottom.separator.x;
       x < l->bottom.separator.x + l->bottom.separator.w; ++x)
    if (x < l->bottom.separator.x + 1 || x >= l->bottom.separator.x + 8)
      CHECK(ds_cell_(&s, x, y) == ds_horizontal_(&s));
  for (y = l->bottom.pane.y; y < l->bottom.pane.y + l->bottom.pane.h; ++y)
    for (x = l->bottom.pane.x; x < l->bottom.pane.x + l->bottom.pane.w; ++x)
      CHECK(ds_cell_(&s, x, y) == ' ');
  /* C5: the menu row and the two status rows do not change. */
  CHECK(ds_same_row_(&closed, &open, 0));
  CHECK(ds_same_row_(&closed, &open, 28));
  CHECK(ds_same_row_(&closed, &open, 29));
  /* C4: a click in a dock selects nothing, starts nothing, edits nothing. */
  before = ds_windows_(&s);
  for (y = 0; y < 2; ++y) {
    char bytes[40];
    TimuiRect r = y ? l->bottom.pane : l->right.pane;
    assert(snprintf(bytes, sizeof bytes, "\033[<0;%d;%dM\033[<0;%d;%dm",
                    r.x + 3, r.y + 2, r.x + 3, r.y + 2) > 0);
    ds_keys_(&s, bytes);
  }
  after = ds_windows_(&s);
  CHECK(ds_same_windows_(&before, &after));
  ds_doc_(&s, "alpha");
  ds_close_(&s);
}
static void sample_placeholders_unicode_(void) { ds_placeholders_(false); }
static void sample_placeholders_ascii_(void) { ds_placeholders_(true); }
/* One frame that paints the placeholders and then draws the workbench, as
 * sample_frame_at_ does, but with the dock layout that the caller injected. */
static void ds_manual_frame_(Ds *s, const TimuiBorlandDockLayout *layout) {
  TimuiBorlandWorkbenchEditorInput input;
  TimuiFrame *frame = NULL;
  TimuiResult ended;
  memset(&input, 0, sizeof input);
  input.now_ms = clock_ms_;
  s->app->dock_layout = *layout;
  assert(timui_begin_nonblocking_result(s->app->ui, &frame) == TIMUI_OK);
  assert(sample_dock_paint_(s->app, frame));
  assert(timui_borland_workbench_draw(s->app->workbench, frame, &input) ==
         TIMUI_BORLAND_OK);
  ended = timui_end_result(frame);
  assert(ended == TIMUI_OK || ended == TIMUI_ERR_WOULD_BLOCK);
  assert(timui_output_progress(s->app->ui, timui_now_ms(), NULL) == TIMUI_OK);
}
/* C2: the paint order. The real menus end at column 56 and a Right Dock
 * starts at column 60 or later, so no real terminal puts a dropdown over a
 * dock. Two facts remain testable. First, the dock is painted before the
 * workbench draw, so the draw must not erase it, and an open dropdown leaves
 * the dock cells alone and the dock cells are the same again when the menu is
 * closed. Second, where a dock lies under a dropdown (an injected layout,
 * which a window covers in real use), the dropdown wins. */
static void sample_menu_paints_over_dock_(void) {
  Ds s;
  DsScreen plain, menu_only, both, before, during, after;
  TimuiBorlandDockLayout layout;
  int x, y, overlap = 0;
  /* Real flow: the Right Dock stays while a dropdown is open. */
  ds_open_(&s, 100, 30, false);
  ds_keys_(&s, "\0331");
  ds_snap_(&s, &before);
  ds_window_menu_(&s);
  ds_snap_(&s, &during);
  for (y = s.app->dock_layout.right.separator.y;
       y < s.app->dock_layout.right.separator.y +
               s.app->dock_layout.right.separator.h;
       ++y)
    CHECK(ds_cell_(&s, s.app->dock_layout.right.separator.x, y) ==
          ds_vertical_(&s));
  CHECK(ds_text_at_(&s, s.app->dock_layout.right.pane.x + 1,
                    s.app->dock_layout.right.pane.y, "Ed"));
  ds_keys_(&s, "\033");
  ds_keys_(&s, "\033");
  ds_snap_(&s, &after);
  for (y = 1; y < 28; ++y)
    CHECK(ds_same_row_(&before, &after, y));
  ds_close_(&s);
  /* Injected overlap: the dropdown wins over a dock under it. */
  ds_open_(&s, 100, 30, false);
  memset(&layout, 0, sizeof layout);
  layout.right.separator = TIMUI_RECT(30, 1, 1, 21);
  layout.right.pane = TIMUI_RECT(31, 1, 30, 21);
  ds_snap_(&s, &plain);
  ds_window_menu_(&s);
  ds_snap_(&s, &menu_only);
  ds_manual_frame_(&s, &layout);
  ds_snap_(&s, &both);
  for (y = 1; y < 22; ++y)
    for (x = 30; x < 61; ++x) {
      int at = y * plain.w + x;
      if (menu_only.cp[at] != plain.cp[at]) {
        ++overlap;
        CHECK(both.cp[at] == menu_only.cp[at]); /* the menu wins */
      }
    }
  CHECK(overlap > 0); /* the dropdown does lie over the injected dock */
  ds_close_(&s);
}
/* C2: the paint order of the real frame function. No real window or dropdown
 * reaches a dock cell (the workbench clips windows to the canvas), so the
 * order cannot be seen in the finished frame. The binary therefore wraps
 * timui_borland_workbench_draw (see test_borland_dock.c): the wrapper records
 * the cell that the frame holds when the draw starts. With the placeholders
 * painted before the draw the title of the Right Dock is there; painted after
 * the draw it is not. The injected frame above calls the steps itself and
 * cannot tell. */
static void sample_dock_painted_before_draw_(void) {
  Ds s;
  TimuiRect pane;
  ds_open_(&s, 100, 30, false);
  ds_keys_(&s, "\0331");
  pane = s.app->dock_layout.right.pane;
  CHECK(pane.w > 0);
  dock_probe_.x = pane.x + 1;
  dock_probe_.y = pane.y;
  dock_probe_.draws = 0;
  dock_probe_.cell = 0;
  ds_step_(&s); /* the real frame function */
  CHECK(dock_probe_.draws == 1);
  CHECK(dock_probe_.cell == 'E');
  /* Closed: nothing is painted there before the draw. */
  ds_keys_(&s, "\0331");
  dock_probe_.draws = 0;
  dock_probe_.cell = 0;
  ds_step_(&s);
  CHECK(dock_probe_.draws == 1 && dock_probe_.cell != 'E');
  ds_close_(&s);
}
/* K7: a row is checked when its intent is open. */
static bool ds_checked_(Ds *s, const char *label) {
  int y, x = -1;
  bool star = false;
  ds_window_menu_(s);
  /* The dropdown lies between the Left and Right docks, not in them. */
  for (y = 1; y < 20 && x < 0; ++y) {
    x = ds_find_(s, y, label);
    if (x >= 0 && (x < 21 || x >= 70))
      x = -1;
    if (x >= 0)
      star = ds_cell_(s, x - 1, y) == '*' || ds_cell_(s, x - 2, y) == '*' ||
             ds_cell_(s, x - 3, y) == '*';
  }
  CHECK(x >= 0);
  ds_keys_(s, "\033");
  ds_keys_(s, "\033");
  return star;
}
static void sample_checked_rows_(void) {
  Ds s;
  ds_open_(&s, 100, 30, false);
  CHECK(ds_checked_(&s, "Workspace"));
  CHECK(!ds_checked_(&s, "Ed"));
  CHECK(!ds_checked_(&s, "Messages"));
  ds_keys_(&s, "\0331\033m\0330");
  CHECK(!ds_checked_(&s, "Workspace"));
  CHECK(ds_checked_(&s, "Ed"));
  CHECK(ds_checked_(&s, "Messages"));
  ds_close_(&s);
}
/* P1: the intent survives a closed and reopened UI owner (the Run handoff
 * closes the owner and opens a fresh one in the same process). */
static void sample_fresh_ui_keeps_docks_(void) {
  Ds s;
  TimuiBorlandDockLayout before;
  ds_open_(&s, 100, 30, false);
  ds_keys_(&s, "\0331\033m");
  before = s.app->dock_layout;
  timui_close(s.app->ui);
  s.app->ui = NULL;
  assert(sample_ui_open_(s.app, &s.config, &s.output));
  assert(timui_ui_resize(s.app->ui, 100, 30) == TIMUI_OK);
  ds_settle_(&s);
  CHECK(ds_intent_(&s, true, true, true));
  CHECK(ds_same_layout_(&s.app->dock_layout, &before));
  CHECK(ds_cell_(&s, 80, 5) == ds_vertical_(&s));
  ds_close_(&s);
}

/* ---- negative cases --------------------------------------------------- */

/* K5: a toggle is refused under a modal card and works after Escape. */
static void sample_toggle_refused_in_modal_(void) {
  static const char *const keys[] = {"\0330", "\0331", "\033m"};
  Ds s;
  size_t i;
  ds_open_(&s, 100, 30, false);
  ds_keys_(&s, "\033[13~");
  CHECK(s.app->modal);
  for (i = 0; i < 3; ++i) {
    DsWindows before = ds_windows_(&s), after;
    ds_keys_(&s, keys[i]);
    after = ds_windows_(&s);
    CHECK(ds_intent_(&s, true, false, false));
    CHECK(ds_same_windows_(&before, &after));
    CHECK(s.app->modal);
  }
  ds_keys_(&s, "\033");
  CHECK(!s.app->modal);
  ds_keys_(&s, "\0331");
  CHECK(ds_intent_(&s, true, true, false));
  ds_close_(&s);
}
/* K4: with the menu bar active the key is menu input. */
static void sample_alt_e_with_menu_bar_(void) {
  Ds s;
  ds_open_(&s, 100, 30, false);
  ds_keys_(&s, "\033[21~"); /* F10 */
  ds_keys_(&s, "\0331");
  CHECK(ds_intent_(&s, true, false, false));
  ds_keys_(&s, "\033");
  ds_keys_(&s, "\033");
  ds_keys_(&s, "\033[21~\033[A"); /* F10, Up */
  ds_keys_(&s, "\033e");
  CHECK(ds_intent_(&s, true, false, false));
  CHECK(ds_screen_has_(&s, "Undo")); /* the Edit dropdown is open */
  ds_keys_(&s, "\033");
  ds_keys_(&s, "\033");
  ds_keys_(&s, "\0331");
  CHECK(ds_intent_(&s, true, true, false));
  ds_close_(&s);
}
/* K2: other keys do not toggle; plain 0 and 1 are text. Re-pinned when
 * Alt+uppercase opened the closed menu (26586618): ESC+'E' now opens the Edit
 * dropdown instead of being dropped, so the case asserts the dropdown,
 * dismisses it and only then checks the digits as text. */
static void sample_wrong_keys_(void) {
  Ds s;
  ds_open_(&s, 100, 30, false);
  ds_keys_(&s, "\033E");
  CHECK(ds_intent_(&s, true, false, false));
  CHECK(ds_screen_has_(&s, "Undo")); /* the Edit dropdown is open */
  ds_keys_(&s, "\033");
  ds_keys_(&s, "\033");
  CHECK(!ds_screen_has_(&s, "Undo"));
  ds_doc_(&s, "alpha"); /* the menu gesture edits nothing */
  ds_keys_(&s, "\005"); /* Ctrl-E */
  ds_keys_(&s, "\004"); /* Ctrl-D */
  CHECK(ds_intent_(&s, true, false, false));
  ds_doc_(&s, "alpha");
  ds_keys_(&s, "0");
  ds_keys_(&s, "1");
  ds_doc_(&s, "01alpha");
  CHECK(ds_intent_(&s, true, false, false));
  ds_close_(&s);
}
/* K6: Alt-F3 and F6 keep their meaning with the Bottom Dock open. */
static void sample_alt_f3_and_f6_unchanged_(void) {
  Ds s;
  DsWindows w, next, closed;
  ds_open_(&s, 100, 30, false);
  ds_keys_(&s, "\033m");
  ds_open_path_(&s, s.second);
  s.app->compile_finished = true;
  assert(sample_tool_open_(s.app));
  ds_settle_(&s);
  w = ds_windows_(&s);
  CHECK(w.count == 3);
  ds_keys_(&s, "\033[17~"); /* F6 */
  next = ds_windows_(&s);
  CHECK(next.count == 3 && next.active != w.active);
  CHECK(ds_intent_(&s, true, false, true));
  ds_keys_(&s, "\033[13;3~"); /* Alt-F3 */
  closed = ds_windows_(&s);
  CHECK(closed.count == 2);
  CHECK(ds_intent_(&s, true, false, true));
  ds_close_(&s);
}
/* K8: with no room the toggle flips the intent and moves no window. */
static void sample_toggle_no_room_(void) {
  Ds s;
  DsWindows before, after;
  ds_open_(&s, 80, 25, false);
  before = ds_windows_(&s);
  ds_keys_(&s, "\0331");
  after = ds_windows_(&s);
  CHECK(ds_intent_(&s, true, true, false));
  CHECK(s.app->dock_layout.right.pane.w == 0);
  CHECK(after.count == before.count);
  CHECK(ds_same_rect_(after.rect[0], before.rect[0]));
  ds_close_(&s);
}
/* A4: below the dock floor nothing differs from today. */
static void sample_below_floor_(void) {
  static const int sizes[][2] = {{36, 15}, {7, 5}, {3, 2}};
  size_t i;
  for (i = 0; i < 3; ++i) {
    Ds a, b;
    DsWindows closed, open;
    TimuiRect desktop = ds_desktop_(sizes[i][0], sizes[i][1]);
    ds_open_(&a, sizes[i][0], sizes[i][1], false);
    a.app->dock_left = false;
    ds_settle_(&a);
    closed = ds_windows_(&a);
    ds_open_(&b, sizes[i][0], sizes[i][1], false);
    b.app->dock_left = b.app->dock_right = b.app->dock_bottom = true;
    ds_settle_(&b);
    open = ds_windows_(&b);
    CHECK(b.app->dock_layout.left.pane.w == 0 &&
          b.app->dock_layout.right.pane.w == 0 &&
          b.app->dock_layout.bottom.pane.h == 0);
    CHECK(ds_same_rect_(b.app->dock_layout.center, desktop));
    CHECK(open.count == closed.count &&
          ds_same_rect_(open.rect[0], closed.rect[0]));
    CHECK(ds_inside_(open.rect[0], desktop));
    ds_close_(&a);
    ds_close_(&b);
  }
}
/* K9: with the Left Dock closed Ctrl-O gives no list focus. */
static void sample_ctrl_o_left_closed_(void) {
  Ds s;
  SampleModel model;
  ds_open_(&s, 100, 30, false);
  ds_keys_(&s, "\0330");
  ds_keys_(&s, "\017");
  assert(sample_model_(s.app, &model));
  CHECK(!model.value.sidebar.focused);
  ds_keys_(&s, "x");
  ds_doc_(&s, "xalpha");
  ds_close_(&s);
}
