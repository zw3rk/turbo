/* Regression: the sample painted a horizontal bar but opened a duplicate
 * vertical root instead. User report 2026-10-04; design in
 * docs/research/borland-editor-0.4/REVIEW.md (horizontal menu bar).
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#include <stdint.h>
struct Timui;
static uint64_t menu_now_(const struct Timui *ui);
#define TIMUI_INPUT_NOW_MS_(ui) menu_now_(ui)
#define TIMUI_IMPLEMENTATION
#include "timui.h"
#define TIMUI_BORLAND_IMPLEMENTATION
#include "timui_borland.h"
#include "../../borland_sample.h"
#include "../sample_native_fixture.h"
typedef struct {
  SampleApp *app;
  uint64_t now;
  int sink;
  char path[64];
} MenuFixture;
static uint64_t menu_now_(const Timui *ui) {
  const uint64_t *now = timui_userdata(ui);
  return now ? *now : 1000;
}
static void open_(MenuFixture *f) {
  int file;
  memset(f, 0, sizeof *f);
  memcpy(f->path, "/tmp/timui-menu-bar-XXXXXX", 27);
  file = mkstemp(f->path);
  f->sink = open("/dev/null", O_WRONLY);
  assert(file >= 0 && f->sink >= 0);
  assert(write(file, "alpha", 5) == 5 && close(file) == 0);
  f->now = 1000;
  f->app = sample_native_open_(f->path, f->sink, NULL);
  f->app->ui->cfg.userdata = &f->now;
  assert(timui_ui_resize(f->app->ui, 80, 25) == TIMUI_OK);
}
static void step_(MenuFixture *f) {
  TimuiFrame *frame = NULL;
  assert(timui_begin_nonblocking_result(f->app->ui, &frame) == TIMUI_OK);
  assert(frame && sample_frame_at_(f->app, frame, f->now));
  assert(!f->app->retry && !f->app->failed);
  assert(timui_output_progress(f->app->ui, timui_now_ms() + 1000, NULL) ==
         TIMUI_OK);
}
static void keys_(MenuFixture *f, const char *keys) {
  size_t n = strlen(keys), i;
  assert(write(f->app->input_pipe[1], keys, n) == (ssize_t)n);
  for (i = 0; i < 32; ++i) {
    TimuiInputStatus debt;
    step_(f);
    assert(timui_input_status(f->app->ui, &debt) == TIMUI_OK);
    if (!debt.queued && !debt.maintenance_pending) {
      step_(f); /* Paint the accepted frontend, after its update. */
      return;
    }
    if (debt.maintenance_pending)
      f->now += debt.maintenance_delay_ms;
  }
  assert(!"menu input did not settle in 32 explicit frames");
}
static const TimuiCell *cell_(MenuFixture *f, int x, int y) {
  return timui_cells_get(&f->app->ui->prev, x, y);
}
static bool row_has_(MenuFixture *f, int y, const char *text) {
  int x, w = f->app->ui->w;
  size_t n = strlen(text), i;
  for (x = 0; x + (int)n <= w; ++x) {
    for (i = 0; i < n; ++i)
      if (cell_(f, x + (int)i, y)->codepoint != (unsigned char)text[i])
        break;
    if (i == n)
      return true;
  }
  return false;
}
static void unchanged_(MenuFixture *f) {
  TimuiBorlandTextSnapshot source;
  assert(timui_borland_text_snapshot(f->app->files[0].text, &source) ==
         TIMUI_BORLAND_OK);
  assert(source.length == 5 && !memcmp(source.bytes.ptr, "alpha", 5));
  assert(!timui_borland_text_dirty(f->app->files[0].text));
}
static void close_(MenuFixture *f) {
  sample_cleanup_(f->app);
  assert(!f->app->failed);
  free(f->app);
  assert(close(f->sink) == 0 && unlink(f->path) == 0);
}
static void keyboard_(void) {
  MenuFixture f;
  uint32_t idle;
  open_(&f);
  step_(&f);
  idle = cell_(&f, 1, 0)->bg;
  keys_(&f, "\033[21~");
  assert(row_has_(&f, 0,
                  "File  Edit  Search  Compile  Chain  Options  Window  Help"));
  assert(cell_(&f, 1, 0)->bg != idle);
  assert(!row_has_(&f, 2, "File")); /* No duplicate vertical root. */
  keys_(&f, "\033[C\033[B");
  assert(cell_(&f, 7, 0)->bg != idle && row_has_(&f, 2, "Undo"));
  keys_(&f, "\033[27u");
  assert(!row_has_(&f, 2, "Undo") && cell_(&f, 7, 0)->bg != idle);
  keys_(&f, "\033[27u");
  assert(cell_(&f, 7, 0)->bg == idle);
  keys_(&f, "\033[21~f\r");
  assert(f.app->modal && !f.app->help_visible);
  keys_(&f, "\033[27u");
  assert(!f.app->modal);
  keys_(&f, "\033f\r");
  assert(f.app->modal && !f.app->help_visible);
  keys_(&f, "\033[27u");
  assert(!f.app->modal);
  unchanged_(&f);
  close_(&f);
}
static void pointer_(void) {
  MenuFixture f;
  open_(&f);
  step_(&f);
  keys_(&f, "\033[<0;2;1M\033[<0;2;1m");
  assert(row_has_(&f, 2, "Open"));
  assert(!row_has_(&f, 2, "File"));
  keys_(&f, "\033[<32;14;1M"); /* Switch to Search while menu active. */
  assert(row_has_(&f, 2, "Find") && !row_has_(&f, 2, "Open"));
  keys_(&f, "\033[<0;15;3M\033[<0;15;3m");
  assert(f.app->modal && !f.app->help_visible);
  keys_(&f, "\033[27u");
  unchanged_(&f);
  close_(&f);
}
static void containment_(void) {
  MenuFixture f;
  open_(&f);
  step_(&f);
  keys_(&f, "\033[21~\033[200~must not enter the editor\033[201~");
  unchanged_(&f);
  keys_(&f, "\033[<0;79;20M\033[<0;79;20m");
  assert(!f.app->modal);
  unchanged_(&f);
  keys_(&f, "\033OR"); /* Open modal owns subsequent header clicks. */
  assert(f.app->modal);
  keys_(&f, "\033[<0;14;1M\033[<0;14;1m");
  assert(f.app->modal && !row_has_(&f, 2, "Find"));
  keys_(&f, "\033[27u");
  assert(!f.app->modal);
  unchanged_(&f);
  close_(&f);
}
static void release_(void) {
  MenuFixture f;
  open_(&f);
  step_(&f);
  keys_(&f, "\033[<0;2;1M\033[<0;14;1m");
  assert(!f.app->modal);
  keys_(&f, "\033[<0;15;3m"); /* Release without matching popup press. */
  assert(!f.app->modal);
  keys_(&f, "\033[27u\033[27u");
  keys_(&f, "\033[21~\033[B\033[<0;3;3M");
  assert(timui_ui_resize(f.app->ui, 1, 2) == TIMUI_OK);
  step_(&f);
  keys_(&f, "\033[<0;3;3m");
  assert(!f.app->modal && !f.app->failed);
  assert(timui_ui_resize(f.app->ui, 80, 25) == TIMUI_OK);
  step_(&f);
  unchanged_(&f);
  close_(&f);
}
int main(int argc, char **argv) {
  (void)borland_sample_run;
  (void)sample_native_keys_;
  (void)sample_native_step_;
  assert(argc == 2);
  if (!strcmp(argv[1], "keyboard"))
    keyboard_();
  else if (!strcmp(argv[1], "pointer"))
    pointer_();
  else if (!strcmp(argv[1], "containment"))
    containment_();
  else if (!strcmp(argv[1], "release"))
    release_();
  else
    assert(!"unknown test case");
  puts("sample horizontal menu bar: PASS");
  return 0;
}
