/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
 * Dialog card cases: the real sample, one logical clock, bounded frames.
 * Included by tests/regression/test_borland_dialog_card_sample.c; not a
 * standalone unit. */
/* ---- the real sample: one logical clock, bounded frames --------------- */
typedef struct {
  SampleApp *app;
  char directory[64], first[128], second[128];
  int sink;
} Sample;
static void app_step_(Sample *s) {
  TimuiFrame *frame = NULL;
  assert(timui_begin_nonblocking_result(s->app->ui, &frame) == TIMUI_OK);
  assert(frame && sample_frame_at_(s->app, frame, clock_ms_));
  /* /dev/null output: this real deadline only contains descriptor cleanup. */
  assert(timui_output_progress(s->app->ui, timui_now_ms(), NULL) == TIMUI_OK);
  assert(!s->app->failed);
}
static void app_keys_(Sample *s, const char *keys) {
  size_t i, length = strlen(keys);
  TimuiInputStatus input;
  assert(write(s->app->input_pipe[1], keys, length) == (ssize_t)length);
  for (i = 0; i < 64; ++i) {
    app_step_(s);
    assert(timui_input_status(s->app->ui, &input) == TIMUI_OK);
    if (!input.queued && !input.maintenance_pending)
      return;
    clock_ms_ += input.maintenance_pending ? input.maintenance_delay_ms : 1u;
  }
  assert(!"input debt must drain within 64 explicit frames");
}
static void write_file_(const char *path, const char *bytes) {
  int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
  assert(fd >= 0 && write(fd, bytes, strlen(bytes)) == (ssize_t)strlen(bytes));
  assert(close(fd) == 0);
}
static void app_open_(Sample *s, bool ascii) {
  SampleApp *app = calloc(1, sizeof *app);
  TimuiConfig config = TIMUI_CONFIG_INIT;
  TimuiOutputOptions output = TIMUI_OUTPUT_OPTIONS_INIT;
  TimuiTheme theme = timui_borland_theme();
  TimuiBorlandAppearance appearance = timui_borland_appearance(ascii);
  assert(app);
  memset(s, 0, sizeof *s);
  s->app = app;
  memcpy(s->directory, "/tmp/timui-dialog-card-XXXXXX",
         sizeof "/tmp/timui-dialog-card-XXXXXX");
  assert(mkdtemp(s->directory));
  assert(snprintf(s->first, sizeof s->first, "%s/one.c", s->directory) > 0);
  assert(snprintf(s->second, sizeof s->second, "%s/two.c", s->directory) > 0);
  write_file_(s->first, "alpha");
  write_file_(s->second, "beta");
  s->sink = open("/dev/null", O_WRONLY);
  assert(s->sink >= 0);
  app->args.path = s->first;
  app->job = TURBO_C_JOB_INIT;
  app->input_pipe[0] = app->input_pipe[1] = -1;
  assert(pipe(app->input_pipe) == 0);
  assert(timui_borland_context_init(&app->context, NULL) == TIMUI_BORLAND_OK);
  assert(timui_borland_scratch_init(&app->scratch, &app->context,
                                    128u * 1024u) == TIMUI_BORLAND_OK);
  config.flags = 0;
  config.input_fd = app->input_pipe[0];
  config.output_fd = s->sink;
  output.mode = TIMUI_OUTPUT_RETAINED;
  output.max_pending_bytes = 1024u * 1024u;
  assert(timui_open_bounded(&config, &output, timui_now_ms(), &app->ui) ==
         TIMUI_OK);
  assert(timui_ui_resize(app->ui, 100, 30) == TIMUI_OK);
  assert(timui_routed_input_configure(app->ui, true) == TIMUI_OK);
  assert(timui_borland_style_install(&app->context, app->ui, &app->style,
                                     &theme, &appearance, NULL, 1,
                                     NULL) == TIMUI_BORLAND_OK);
  app_step_(s);
}
static void app_close_all_(Sample *s) {
  sample_cleanup_(s->app);
  assert(!s->app->failed);
  free(s->app);
  assert(close(s->sink) == 0);
  (void)unlink(s->first);
  (void)unlink(s->second);
  assert(rmdir(s->directory) == 0);
}
/* Save As is a File menu entry: walk the menu exactly as a user does. */
static void app_save_as_menu_(Sample *s) {
  SampleApp *app = s->app;
  const TimuiBorlandMenuDefinition *file = NULL;
  uint64_t command = 0, child = 0;
  size_t i, j;
  for (i = 0; i < app->editor_config.command_count; ++i) {
    const TimuiBorlandCommand *c = &app->editor_config.commands[i].descriptor;
    if (c->label.len == 10 && !memcmp(c->label.ptr, "Save As...", 10))
      command = c->id;
  }
  assert(command);
  for (i = 0; i < app->editor_config.menu_count; ++i)
    if (app->editor_config.menus[i].id == app->editor_config.menu_root_id)
      for (j = 0; j < app->editor_config.menus[i].entry_count; ++j) {
        const TimuiBorlandMenuEntry *e =
            &app->editor_config.menus[i].entries[j];
        if (e->label.len == 4 && !memcmp(e->label.ptr, "File", 4))
          child = e->submenu_id;
      }
  for (i = 0; i < app->editor_config.menu_count; ++i)
    if (app->editor_config.menus[i].id == child)
      file = &app->editor_config.menus[i];
  assert(file);
  app_keys_(s, "\033[21~f");
  for (i = 0; i < file->entry_count && file->entries[i].command_id != command;
       ++i)
    if (!file->entries[i].separator)
      app_keys_(s, "\033[B");
  assert(i < file->entry_count);
  app_keys_(s, "\r");
}
static void app_mouse_(Sample *s, int x, int y, bool press) {
  char bytes[40];
  assert(snprintf(bytes, sizeof bytes, "\033[<0;%d;%d%c", x + 1, y + 1,
                  press ? 'M' : 'm') > 0);
  app_keys_(s, bytes);
}
static void app_click_(Sample *s, TimuiRect r, int dx) {
  app_mouse_(s, r.x + dx, r.y, true);
  app_mouse_(s, r.x + dx, r.y, false);
}
typedef struct {
  bool modal;
  size_t files, views, windows, documents;
  uint64_t modal_scope, popup_scope;
  char path[128];
} AppState;
static AppState state_(Sample *s) {
  SampleModel model;
  AppState a;
  memset(&a, 0, sizeof a);
  assert(sample_model_(s->app, &model));
  a.modal = s->app->modal;
  a.files = s->app->file_count;
  a.views = model.value.view_count;
  a.windows = model.value.workspace.window_count;
  a.documents = model.value.document_count;
  a.modal_scope = model.value.workspace.modal_scope;
  a.popup_scope = model.value.workspace.popup_scope;
  {
    /* Each fixture owns a directory; compare the file name only. */
    const char *base = strrchr(s->app->files[0].path, '/');
    base = base ? base + 1 : s->app->files[0].path;
    memcpy(a.path, base, strlen(base) + 1u);
  }
  return a;
}
static bool same_state_(const AppState *a, const AppState *b) {
  return a->modal == b->modal && a->files == b->files && a->views == b->views &&
         a->windows == b->windows && a->documents == b->documents &&
         a->modal_scope == b->modal_scope && a->popup_scope == b->popup_scope &&
         !strcmp(a->path, b->path);
}
/* The dialog window is the last, topmost one; its layout fixes the buttons. */
static TimuiRect app_dialog_rect_(Sample *s, uint32_t *flags) {
  SampleModel model;
  assert(sample_model_(s->app, &model));
  assert(model.value.workspace.window_count > 0);
  *flags = model.views[model.value.view_count - 1u].frame_flags;
  return model.windows[model.value.workspace.window_count - 1u].rect;
}
static void type_path_(Sample *s, const char *path) {
  app_keys_(s, "\001\177");
  app_keys_(s, path);
}

/* Decision 1 (2026-10-04): the authentic card. Close box and title stay; the
 * zoom control, resize corner, both scrollbars, window number and position
 * readout are gone, so all four borders are double-line glyphs on Light Gray.
 * Counts '[' on a row: the close box, the window number, the zoom control and
 * the position readout each open with one. */
static int row_marks_(TimuiCellBuffer *b, int y, int x0, int x1) {
  int x, n = 0;
  for (x = x0; x < x1; ++x)
    n += cell_(b, x, y)->codepoint == '[';
  return n;
}
static void sample_card_frame_(Sample *s, TimuiRect r, uint32_t flags,
                               bool ascii) {
  TimuiCellBuffer *b = &s->app->ui->prev;
  const uint32_t uni[6] = {0x2554, 0x2557, 0x255A, 0x255D, 0x2550, 0x2551};
  const uint32_t asc[6] = {'+', '+', '+', '+', '-', '|'};
  const uint32_t *g = ascii ? asc : uni;
  int x, y;
  CHECK(flags & TIMUI_BORLAND_FRAME_CLOSE);
  CHECK(!(flags & (TIMUI_BORLAND_FRAME_ZOOM | TIMUI_BORLAND_FRAME_RESIZE |
                   TIMUI_BORLAND_FRAME_HSCROLL | TIMUI_BORLAND_FRAME_VSCROLL)));
  CHECK(cell_(b, r.x, r.y)->codepoint == g[0]);
  CHECK(cell_(b, r.x + r.w - 1, r.y)->codepoint == g[1]);
  CHECK(cell_(b, r.x, r.y + r.h - 1)->codepoint == g[2]);
  CHECK(cell_(b, r.x + r.w - 1, r.y + r.h - 1)->codepoint == g[3]);
  for (y = r.y + 1; y < r.y + r.h - 1; ++y) {
    CHECK(cell_(b, r.x + r.w - 1, y)->codepoint == g[5]);
    CHECK(cell_(b, r.x + r.w - 1, y)->bg == GRAY &&
          cell_(b, r.x + r.w - 1, y)->fg == WHITE);
  }
  for (x = r.x + 1; x < r.x + r.w - 1; ++x) {
    CHECK(cell_(b, x, r.y + r.h - 1)->codepoint == g[4]);
    CHECK(cell_(b, x, r.y + r.h - 1)->bg == GRAY &&
          cell_(b, x, r.y + r.h - 1)->fg == WHITE);
  }
  /* Where the number and the zoom control sat, the top border is plain. */
  for (x = r.x + r.w - 7; x < r.x + r.w - 1; ++x)
    CHECK(cell_(b, x, r.y)->codepoint == g[4]);
  CHECK(row_marks_(b, r.y, r.x, r.x + r.w) == 1); /* The close box only. */
  CHECK(row_marks_(b, r.y + r.h - 1, r.x, r.x + r.w) == 0);
}

/* Bevel cells never hit: click every painted bevel glyph of the card. */
static void sample_card_bevel_no_hit_(void) {
  Sample s;
  uint32_t flags;
  TimuiRect rect;
  TimuiBorlandFrameLayout l;
  AppState before, after;
  int x, found = 0, round;
  app_open_(&s, false);
  app_keys_(&s, "\033OR");
  assert(s.app->modal);
  rect = app_dialog_rect_(&s, &flags);
  l = card_layout_(rect, flags | TIMUI_BORLAND_FRAME_ACTIVE);
  before = state_(&s);
  for (x = rect.x; x < rect.x + rect.w; ++x)
    if (cell_(&s.app->ui->prev, x, l.ok.y)->codepoint == 0x2584) {
      CHECK(x == l.ok.x + l.ok.w || x == l.cancel.x + l.cancel.w);
      ++found;
      for (round = 0; round < 2; ++round)
        app_mouse_(&s, x, l.ok.y, round == 0);
    }
  CHECK(found == 2);
  for (x = rect.x; x < rect.x + rect.w; ++x)
    if (cell_(&s.app->ui->prev, x, l.ok.y + 1)->codepoint == 0x2580) {
      for (round = 0; round < 2; ++round)
        app_mouse_(&s, x, l.ok.y + 1, round == 0);
    }
  after = state_(&s);
  CHECK(s.app->modal && same_state_(&before, &after));
  app_close_all_(&s);
}

/* Open: a typed path and a click on OK opens the file; Cancel closes. */
static void sample_card_open_(bool ascii) {
  Sample s;
  uint32_t flags;
  TimuiRect rect;
  TimuiBorlandFrameLayout l;
  int y;
  app_open_(&s, ascii);
  app_keys_(&s, "\033OR");
  assert(s.app->modal);
  rect = app_dialog_rect_(&s, &flags);
  CHECK(flags & TIMUI_BORLAND_FRAME_CARD);
  CHECK(rect.w == 60 && rect.h == 7); /* M3: size unchanged. */
  sample_card_frame_(&s, rect, flags, ascii);
  l = card_layout_(rect, flags | TIMUI_BORLAND_FRAME_ACTIVE);
  CHECK(l.ok.w > 0 && l.cancel.w > 0);
  /* Painted as a card with buttons. */
  /* The path field keeps the editor palette; border and button row are
   * card gray. */
  CHECK(cell_(&s.app->ui->prev, l.ok.x + l.ok.w + 1, l.ok.y)->bg == GRAY);
  CHECK(cell_(&s.app->ui->prev, l.ok.x + 2, l.ok.y)->codepoint == 'O');
  CHECK(cell_(&s.app->ui->prev, l.ok.x + 2, l.ok.y)->bg == GREEN);
  CHECK(cell_(&s.app->ui->prev, rect.x + rect.w, rect.y + 1)->bg == SHADOW);
  for (y = rect.y; y < rect.y + rect.h; ++y)
    CHECK(cell_(&s.app->ui->prev, rect.x, y)->bg == GRAY);
  type_path_(&s, s.second);
  app_mouse_(&s, l.ok.x + 1, l.ok.y, true);
  app_step_(&s);
  CHECK(cell_(&s.app->ui->prev, l.ok.x, l.ok.y)->codepoint == ' ');
  CHECK(cell_(&s.app->ui->prev, l.ok.x, l.ok.y)->bg == GRAY);
  CHECK(cell_(&s.app->ui->prev, l.ok.x + l.ok.w, l.ok.y)->codepoint == ' ');
  CHECK(cell_(&s.app->ui->prev, l.ok.x + l.ok.w, l.ok.y)->bg == GREEN);
  CHECK(cell_(&s.app->ui->prev, l.ok.x + 1, l.ok.y + 1)->codepoint == ' ');
  CHECK(cell_(&s.app->ui->prev, l.ok.x + 1, l.ok.y + 1)->bg == GRAY);
  CHECK(cell_(&s.app->ui->prev, l.ok.x + 3, l.ok.y)->codepoint == 'O');
  app_mouse_(&s, l.ok.x + 1, l.ok.y, false);
  CHECK(!s.app->modal && !s.app->failed);
  CHECK(s.app->file_count == 2);
  app_close_all_(&s);

  /* Cancel clears the modal and leaves the documents unchanged. */
  app_open_(&s, ascii);
  {
    AppState before = state_(&s), after;
    app_keys_(&s, "\033OR");
    assert(s.app->modal);
    rect = app_dialog_rect_(&s, &flags);
    l = card_layout_(rect, flags | TIMUI_BORLAND_FRAME_ACTIVE);
    type_path_(&s, s.second);
    app_click_(&s, l.cancel, 3);
    after = state_(&s);
    CHECK(!s.app->modal && same_state_(&before, &after));
    CHECK(s.app->file_count == 1);
  }
  app_close_all_(&s);

  /* About card: static black/blue text (no yellow text), non-scrolling, and
   * centered OK button depresses on press-down and closes on release. */
  app_open_(&s, ascii);
  {
    int cx, x;
    app_keys_(&s, "\033h");
    app_keys_(&s, "a");
    assert(s.app->modal && s.app->about_visible);
    rect = app_dialog_rect_(&s, &flags);
    l = card_layout_(rect, flags | TIMUI_BORLAND_FRAME_ACTIVE);
    cx = rect.x + (rect.w - l.ok.w) / 2;
    for (y = rect.y + 2; y <= rect.y + 6; ++y)
      for (x = rect.x + 2; x < rect.x + rect.w - 2; ++x)
        CHECK(cell_(&s.app->ui->prev, x, y)->fg != 0xffff55u);
    app_keys_(&s, "\033[B\033[B\033[B");
    CHECK(cell_(&s.app->ui->prev,
                rect.x + (rect.w - (int)(sizeof("Text Editor") - 1u)) / 2,
                rect.y + 2)
              ->codepoint == 'T');
    CHECK(cell_(&s.app->ui->prev, cx + 2, l.ok.y)->codepoint == 'O');
    app_mouse_(&s, cx + 3, l.ok.y, true);
    app_step_(&s);
    CHECK(cell_(&s.app->ui->prev, cx, l.ok.y)->codepoint == ' ');
    CHECK(cell_(&s.app->ui->prev, cx, l.ok.y)->bg == GRAY);
    CHECK(cell_(&s.app->ui->prev, cx + 3, l.ok.y)->codepoint == 'O');
    CHECK(cell_(&s.app->ui->prev, cx + l.ok.w, l.ok.y)->bg == GREEN);
    CHECK(cell_(&s.app->ui->prev, cx + 1, l.ok.y + 1)->codepoint == ' ');
    CHECK(cell_(&s.app->ui->prev, cx + 1, l.ok.y + 1)->bg == GRAY);
    app_mouse_(&s, cx + 3, l.ok.y, false);
    CHECK(!s.app->modal && !s.app->about_visible && !s.app->failed);
  }
  app_close_all_(&s);
}

static void sample_card_save_as_(bool ascii) {
  Sample s;
  uint32_t flags;
  TimuiRect rect;
  TimuiBorlandFrameLayout l;
  char target[160];
  app_open_(&s, ascii);
  assert(snprintf(target, sizeof target, "%s/saved.c", s.directory) > 0);
  app_save_as_menu_(&s);
  assert(s.app->modal);
  rect = app_dialog_rect_(&s, &flags);
  CHECK(flags & TIMUI_BORLAND_FRAME_CARD && rect.w == 60 && rect.h == 7);
  sample_card_frame_(&s, rect, flags, ascii);
  l = card_layout_(rect, flags | TIMUI_BORLAND_FRAME_ACTIVE);
  CHECK(cell_(&s.app->ui->prev, l.cancel.x + 1, l.cancel.y)->codepoint == 'C');
  type_path_(&s, target);
  app_click_(&s, l.ok, 0);
  CHECK(!s.app->modal && !s.app->failed);
  CHECK(!strcmp(s.app->files[0].path, target));
  (void)unlink(target);
  app_close_all_(&s);
}

/* B3 at application level: the click and the key end in the same state. */
static void sample_card_equals_key_(void) {
  int which;
  for (which = 0; which < 2; ++which) {
    Sample click, key;
    AppState a, b;
    uint32_t flags;
    TimuiRect rect;
    TimuiBorlandFrameLayout l;
    app_open_(&click, false);
    app_open_(&key, false);
    app_keys_(&click, "\033OR");
    app_keys_(&key, "\033OR");
    type_path_(&click, click.second);
    type_path_(&key, key.second);
    rect = app_dialog_rect_(&click, &flags);
    l = card_layout_(rect, flags | TIMUI_BORLAND_FRAME_ACTIVE);
    app_click_(&click, which ? l.cancel : l.ok, 2);
    app_keys_(&key, which ? "\033" : "\r");
    a = state_(&click);
    b = state_(&key);
    CHECK(same_state_(&a, &b));
    CHECK(!a.modal);
    CHECK(a.files == (which ? 1u : 2u));
    app_close_all_(&click);
    app_close_all_(&key);
  }
}

/* Search dialogs are now 60x7 Light Gray cards with OK/Cancel; Help remains a
 * blue window. */
static void sample_not_card_(void) {
  int which;
  for (which = 0; which < 3; ++which) {
    Sample s;
    uint32_t flags;
    TimuiRect rect;
    int x, y;
    app_open_(&s, false);
    app_keys_(&s, which == 0 ? "\006" : which == 1 ? "\022" : "\033OP");
    assert(s.app->modal || which == 2);
    rect = app_dialog_rect_(&s, &flags);
    if (which < 2) {
      TimuiBorlandFrameLayout l;
      CHECK(flags & TIMUI_BORLAND_FRAME_CARD);
      CHECK(rect.w == 60 && rect.h == 7);
      sample_card_frame_(&s, rect, flags, false);
      l = card_layout_(rect, flags | TIMUI_BORLAND_FRAME_ACTIVE);
      CHECK(l.ok.w > 0 && l.cancel.w > 0);
      app_click_(&s, l.cancel, 2);
      CHECK(!s.app->modal);
    } else {
      CHECK(!(flags & TIMUI_BORLAND_FRAME_CARD));
      /* Decision 1: only the cards lose their controls. */
      CHECK((flags & (TIMUI_BORLAND_FRAME_CLOSE | TIMUI_BORLAND_FRAME_ZOOM |
                      TIMUI_BORLAND_FRAME_RESIZE | TIMUI_BORLAND_FRAME_HSCROLL |
                      TIMUI_BORLAND_FRAME_VSCROLL)) ==
            (TIMUI_BORLAND_FRAME_CLOSE | TIMUI_BORLAND_FRAME_ZOOM |
             TIMUI_BORLAND_FRAME_RESIZE | TIMUI_BORLAND_FRAME_HSCROLL |
             TIMUI_BORLAND_FRAME_VSCROLL));
      /* Close box, window number and zoom control. */
      CHECK(row_marks_(&s.app->ui->prev, rect.y, rect.x, rect.x + rect.w) == 3);
      CHECK(row_marks_(&s.app->ui->prev, rect.y + rect.h - 1, rect.x,
                       rect.x + rect.w) == 1);
      CHECK(cell_(&s.app->ui->prev, rect.x + rect.w - 1, rect.y + rect.h - 1)
                ->codepoint == 0x2518);
      CHECK(cell_(&s.app->ui->prev, rect.x + 2, rect.y + 1)->bg == BLUE);
      for (y = rect.y; y < rect.y + rect.h; ++y)
        for (x = rect.x; x < rect.x + rect.w; ++x)
          CHECK(cell_(&s.app->ui->prev, x, y)->bg != GRAY &&
                cell_(&s.app->ui->prev, x, y)->bg != GREEN);
      for (y = rect.y + 1; y < rect.y + rect.h; ++y)
        CHECK(cell_(&s.app->ui->prev, rect.x + rect.w, y)->bg != SHADOW);
      for (x = rect.x + 1; x < rect.x + rect.w; ++x)
        CHECK(cell_(&s.app->ui->prev, x, rect.y + rect.h)->bg != SHADOW);
    }
    app_close_all_(&s);
  }
}
