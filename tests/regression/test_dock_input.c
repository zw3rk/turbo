/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
 * Regression: dock single-line input scrolling keeps multibyte text intact
 * and an in-flight Ask Ed query refuses a second submit visibly (2026-10-21).
 * Defects: "Console/config single-line input scrolls by columns but slices
 * bytes, garbling multibyte text"; "Second Ask Ed question during an
 * in-flight query is silently dropped and answered with a placeholder". */
#define TIMUI_IMPLEMENTATION
#include "timui.h"
#define TIMUI_BORLAND_IMPLEMENTATION
#include "timui_borland.h"
#include "../../borland_sample.h"
#include "../sample_native_fixture.h"
#include <sys/stat.h>

typedef struct {
  SampleApp *app;
  char path[64];
  int sink;
} DockFixture;

/* In-process, non-tty sample harness; the fake compiler lane is not needed
 * because the dock lane never compiles. */
static DockFixture open_(void) {
  DockFixture fixture;
  SampleApp *app;
  TimuiConfig config = TIMUI_CONFIG_INIT;
  TimuiOutputOptions output = TIMUI_OUTPUT_OPTIONS_INIT;
  TimuiTheme theme = timui_borland_theme();
  TimuiBorlandAppearance appearance = timui_borland_appearance(true);
  int file;
  memset(&fixture, 0, sizeof fixture);
  memcpy(fixture.path, "/tmp/timui-dock-input-XXXXXX",
         sizeof "/tmp/timui-dock-input-XXXXXX");
  file = mkstemp(fixture.path);
  fixture.sink = open("/dev/null", O_WRONLY);
  assert(file >= 0 && fixture.sink >= 0 && write(file, "alpha", 5) == 5 &&
         close(file) == 0);
  app = (SampleApp *)calloc(1, sizeof *app);
  assert(app);
  fixture.app = app;
  app->args.path = fixture.path;
  app->args.compile_timeout_ms = 10000;
  app->turbo = true;
  app->job = TURBO_C_JOB_INIT;
  app->input_pipe[0] = app->input_pipe[1] = -1;
  assert(pipe(app->input_pipe) == 0);
  assert(timui_borland_context_init(&app->context, NULL) == TIMUI_BORLAND_OK);
  assert(timui_borland_scratch_init(&app->scratch, &app->context,
                                    128u * 1024u) == TIMUI_BORLAND_OK);
  config.flags = 0;
  config.input_fd = app->input_pipe[0];
  config.output_fd = fixture.sink;
  output.mode = TIMUI_OUTPUT_RETAINED;
  output.max_pending_bytes = 1024u * 1024u;
  assert(timui_open_bounded(&config, &output, timui_now_ms() + 1000,
                            &app->ui) == TIMUI_OK);
  assert(timui_ui_resize(app->ui, 100, 30) == TIMUI_OK);
  assert(timui_routed_input_configure(app->ui, true) == TIMUI_OK);
  assert(timui_borland_style_install(&app->context, app->ui, &app->style,
                                     &theme, &appearance, NULL, 1,
                                     NULL) == TIMUI_BORLAND_OK);
  assert(sample_native_step_(app));
  assert(sample_fixture_shared_view_(app));
  return fixture;
}
static void close_(DockFixture *fixture) {
  sample_cleanup_(fixture->app);
  assert(!fixture->app->failed);
  free(fixture->app);
  assert(close(fixture->sink) == 0 && unlink(fixture->path) == 0);
}
static void paint_open_(SampleApp *app, TimuiFrame **frame,
                        TimuiCellBuffer **cells) {
  TimuiBorlandWorkbenchEditorInput input;
  assert(timui_begin_nonblocking_result(app->ui, frame) == TIMUI_OK && *frame);
  memset(&input, 0, sizeof input);
  input.now_ms = timui_now_ms();
  assert(timui_borland_workbench_draw(app->workbench, *frame, &input) ==
         TIMUI_BORLAND_OK);
  assert(sample_paint_(app, *frame, timui_root(*frame)));
  *cells = timui_frame_buffer(*frame);
}
static void paint_close_(SampleApp *app, TimuiFrame *frame) {
  timui_end(frame);
  assert(timui_output_progress(app->ui, timui_now_ms() + 1000, NULL) ==
         TIMUI_OK);
}
static bool paint_contains_(SampleApp *app, const char *needle) {
  TimuiFrame *frame = NULL;
  TimuiCellBuffer *cells;
  TimuiRect root;
  int x, y;
  bool seen = false;
  paint_open_(app, &frame, &cells);
  root = timui_root(frame);
  for (y = 0; y < root.h && !seen; ++y) {
    char row[257];
    int at = 0;
    for (x = 0; x < root.w && at < 256; ++x) {
      uint32_t cp = timui_cells_get(cells, x, y)->codepoint;
      row[at++] = cp > 0 && cp < 128 ? (char)cp : '?';
    }
    row[at] = 0;
    if (strstr(row, needle))
      seen = true;
  }
  paint_close_(app, frame);
  return seen;
}
/* Mirrors the prompt layout sample_paint_console_ paints on the input row. */
typedef struct {
  int con_h, in_x, in_w;
} ConsoleRow;
static ConsoleRow console_row_(SampleApp *app, TimuiCellBuffer *cells) {
  ConsoleRow row;
  char pbuf[128];
  (void)snprintf(pbuf, sizeof pbuf, "[%s] %s > ",
                 app->console.nick[0] ? app->console.nick : "anon",
                 app->console.channel[0] ? app->console.channel
                                         : sample_lang_irc_channel_(NULL));
  row.con_h = sample_console_height_(cells->h);
  row.in_x = 1 + (int)strlen(pbuf);
  row.in_w = cells->w - row.in_x - 1;
  return row;
}
static void console_scroll_cjk_(void) {
  DockFixture fixture = open_();
  SampleApp *app = fixture.app;
  int i, j, k, x;
  assert(sample_native_keys_(app, "\033`") && app->console.visible);
  for (i = 0; i < 48; i += 8) {
    char keys[32];
    int at = 0;
    for (j = 0; j < 8; ++j) {
      char glyph[4];
      int n = timui_utf8_encode(0x4E00u + (uint32_t)(i + j), glyph);
      assert(n == 3);
      memcpy(keys + at, glyph, (size_t)n);
      at += n;
    }
    keys[at] = 0;
    assert(sample_native_keys_(app, keys));
  }
  assert(app->console.input_len == 48u * 3u);
  {
    TimuiFrame *frame = NULL;
    TimuiCellBuffer *cells;
    ConsoleRow row;
    size_t skip_cols, first;
    int caret_x, drawn;
    paint_open_(app, &frame, &cells);
    row = console_row_(app, cells);
    /* 96 cursor columns in a narrower window must scroll by whole glyphs. */
    skip_cols = 96u >= (size_t)row.in_w ? 96u - (size_t)row.in_w + 1u : 0u;
    assert(skip_cols > 0);
    for (x = 0; x < cells->w; ++x)
      assert(timui_cells_get(cells, x, row.con_h)->codepoint != 0xFFFDu);
    first = (skip_cols + 1u) / 2u; /* first wide glyph at/past the column */
    assert(timui_cells_get(cells, row.in_x, row.con_h)->codepoint ==
           0x4E00u + (uint32_t)first);
    drawn = row.in_w / 3;
    if (drawn > 48 - (int)first)
      drawn = 48 - (int)first;
    for (k = 0; k < drawn; ++k) {
      const TimuiCell *c = timui_cells_get(cells, row.in_x + 2 * k, row.con_h);
      assert(c->codepoint == 0x4E00u + (uint32_t)(first + (size_t)k));
    }
    caret_x = row.in_x + (int)(96u - 2u * first);
    assert(caret_x < row.in_x + row.in_w);
    assert((timui_cells_get(cells, caret_x, row.con_h)->attrs &
            TIMUI_ATTR_REVERSE) != 0);
    for (x = caret_x + 1; x < row.in_x + row.in_w; ++x)
      assert((timui_cells_get(cells, x, row.con_h)->attrs &
              TIMUI_ATTR_REVERSE) == 0);
    paint_close_(app, frame);
  }
  close_(&fixture);
}
static void console_scroll_ascii_(void) {
  DockFixture fixture = open_();
  SampleApp *app = fixture.app;
  int i, j, k, x;
  assert(sample_native_keys_(app, "\033`") && app->console.visible);
  for (i = 0; i < 100; i += 20) {
    char keys[24];
    int at = 0;
    for (j = 0; j < 20; ++j)
      keys[at++] = (char)('0' + (i + j) % 10);
    keys[at] = 0;
    assert(sample_native_keys_(app, keys));
  }
  assert(app->console.input_len == 100u);
  {
    TimuiFrame *frame = NULL;
    TimuiCellBuffer *cells;
    ConsoleRow row;
    size_t skip_cols;
    int caret_x;
    paint_open_(app, &frame, &cells);
    row = console_row_(app, cells);
    skip_cols = 100u >= (size_t)row.in_w ? 100u - (size_t)row.in_w + 1u : 0u;
    assert(skip_cols > 0);
    /* ASCII control: columns are bytes, so the exact tail still paints and
     * the caret stays pinned at the right window edge. */
    for (k = 0; k < 100 - (int)skip_cols; ++k)
      assert(timui_cells_get(cells, row.in_x + k, row.con_h)->codepoint ==
             '0' + (uint32_t)((skip_cols + (size_t)k) % 10u));
    caret_x = row.in_x + (int)(100u - skip_cols);
    assert(caret_x == row.in_x + row.in_w - 1);
    assert((timui_cells_get(cells, caret_x, row.con_h)->attrs &
            TIMUI_ATTR_REVERSE) != 0);
    for (x = 0; x < cells->w; ++x)
      assert(timui_cells_get(cells, x, row.con_h)->codepoint != 0xFFFDu);
    paint_close_(app, frame);
  }
  close_(&fixture);
}
/* Ed helper stub: one log line per invocation, then a reply after a delay
 * that comfortably covers the second-submit window. */
static void make_ed_helper_(char *script, size_t script_cap, char *log,
                            size_t log_cap) {
  char body[256];
  int fd, n;
  (void)snprintf(script, script_cap, "/tmp/timui-dock-ed-XXXXXX");
  (void)snprintf(log, log_cap, "/tmp/timui-dock-ed-log-XXXXXX");
  fd = mkstemp(log); /* resolve the log path before baking it into the body */
  assert(fd >= 0);
  assert(close(fd) == 0);
  fd = mkstemp(script);
  assert(fd >= 0);
  n = snprintf(body, sizeof body,
               "#!/bin/sh\necho invoked >> '%s'\nsleep 3\necho \"ed reply\"\n",
               log);
  assert(n > 0 && (size_t)n < sizeof body);
  assert(write(fd, body, (size_t)n) == (ssize_t)n);
  assert(close(fd) == 0);
  assert(chmod(script, 0755) == 0);
}
static int log_lines_(const char *path) {
  char buf[64];
  ssize_t n;
  int fd = open(path, O_RDONLY), lines = 0;
  assert(fd >= 0);
  while ((n = read(fd, buf, sizeof buf)) > 0) {
    ssize_t i;
    for (i = 0; i < n; ++i)
      if (buf[i] == '\n')
        ++lines;
  }
  assert(n == 0);
  assert(close(fd) == 0);
  return lines;
}
/* The helper logs from a freshly spawned child: wait for the count bounded,
 * so an immediate count never races the child's first write. */
static void wait_log_lines_(const char *path, int want) {
  uint64_t deadline = timui_now_ms() + 3000;
  while (log_lines_(path) < want && timui_now_ms() < deadline)
    (void)poll(NULL, 0, 20);
  assert(log_lines_(path) == want);
}
static void wait_ed_idle_(SampleApp *app) {
  uint64_t deadline = timui_now_ms() + 15000;
  while (app->ed.job.state != TURBO_C_JOB_IDLE && timui_now_ms() < deadline) {
    assert(sample_job_poll_(app));
    (void)poll(NULL, 0, 10);
  }
  assert(app->ed.job.state == TURBO_C_JOB_IDLE);
}
static void ed_busy_refusal_(void) {
  DockFixture fixture = open_();
  SampleApp *app = fixture.app;
  char script[64], log[64];
  pid_t pid1;
  make_ed_helper_(script, sizeof script, log, sizeof log);
  assert(setenv("TIMUI_ED_BIN", script, 1) == 0);
  /* Alt-A opens Ask Ed and focuses the dock input like the menu command. */
  assert(sample_native_keys_(app, "\033a"));
  assert(app->dock_right && app->ed.used && app->ed.input_focused);
  assert(sample_native_keys_(app, "q1\r"));
  assert(app->ed.job.state == TURBO_C_JOB_RUNNING);
  pid1 = app->ed.job.pid;
  assert(pid1 > 0 && kill(pid1, 0) == 0);
  assert(app->ed.turn_count == 1 &&
         app->ed.turns[0].role == SAMPLE_ED_ROLE_USER);
  assert(app->ed.turns[0].len == 2 && !memcmp(app->ed.turns[0].text, "q1", 2));
  assert(app->ed.input_len == 0);
  wait_log_lines_(log, 1);
  assert(sample_job_poll_(app));
  assert(app->ed.job.state == TURBO_C_JOB_RUNNING); /* helper still asleep */
  /* Defect trigger: a second submit while the first query is in flight is
   * refused visibly — the running job and the typed question survive. */
  assert(sample_native_keys_(app, "q2\r"));
  assert(app->ed.input_len == 2 && !memcmp(app->ed.input, "q2", 2));
  assert(app->ed.turn_count == 1);
  assert(app->ed.job.state == TURBO_C_JOB_RUNNING);
  assert(app->ed.job.pid == pid1 && kill(pid1, 0) == 0);
  assert(log_lines_(log) == 1); /* no second invocation while in flight */
  assert(paint_contains_(app, "still thinking"));
  /* The in-flight query still completes and answers normally. */
  wait_ed_idle_(app);
  assert(app->ed.turn_count == 2 &&
         app->ed.turns[1].role == SAMPLE_ED_ROLE_ASSISTANT);
  assert(app->ed.turns[1].len >= 8 &&
         !memcmp(app->ed.turns[1].text, "ed reply", 8));
  /* Sibling: idle again — the kept question submits exactly as today. */
  assert(sample_native_keys_(app, "\r"));
  assert(app->ed.job.state == TURBO_C_JOB_RUNNING);
  assert(app->ed.turn_count == 3 &&
         app->ed.turns[2].role == SAMPLE_ED_ROLE_USER);
  assert(app->ed.input_len == 0);
  wait_log_lines_(log, 2);
  close_(&fixture);
  assert(unlink(script) == 0 && unlink(log) == 0);
}
int main(void) {
  (void)borland_sample_run;
  (void)sample_native_open_;
  console_scroll_cjk_();
  console_scroll_ascii_();
  ed_busy_refusal_();
  puts("dock input: multibyte scroll boundary and in-flight Ed refusal PASS");
  return 0;
}
