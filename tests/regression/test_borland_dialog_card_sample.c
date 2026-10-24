/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
 *
 * Light Gray modal dialog card at the real sample application: the Open and
 * Save As cards, their bevel buttons, the equals-key accelerator and the
 * zoom refusal behind a modal card. Contract: docs/research/turbo-modern/
 * REVIEW.md, claims M1 to M7 and B1 to B7. One binary, many cases; run one
 * with `test_borland_dialog_card_sample <case>`. This is the sample-driven
 * `sample-*` half of the upstream tests/regression/test_borland_dialog_card.c
 * binary; the pure chrome, reducer and workbench halves stayed with the
 * library. One logical clock drives parser, routing and frames; no test
 * sleeps.
 *
 * The cases live in dialog_card_sample.inc, included below; the case table
 * and main() stay here.
 *
 * Coordinate convention (B7): routed events and layouts are zero-based. SGR
 * mouse reports written to the parser are one-based; mouse_() converts. */
struct Timui;
static unsigned long long card_now_(const struct Timui *ui);
#define TIMUI_INPUT_NOW_MS_(ui) card_now_(ui)
#define TIMUI_IMPLEMENTATION
#include "timui.h"
#define TIMUI_BORLAND_IMPLEMENTATION
#include "timui_borland.h"
#include "../../borland_sample.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(condition)                                                       \
  do {                                                                         \
    if (!(condition)) {                                                        \
      fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);          \
      ++failures;                                                              \
    }                                                                          \
  } while (0)

/* The single logical clock of every case in this binary. */
static unsigned long long clock_ms_ = 100;
static unsigned long long card_now_(const struct Timui *ui) {
  (void)ui;
  return clock_ms_;
}

#define GRAY 0xaaaaaau
#define BLUE 0x0000aau
#define GREEN 0x00aa00u
#define WHITE 0xffffffu
#define SHADOW 0x000000u /* User decision 2026-10-04: spec shadow, black. */
static const TimuiCell *cell_(TimuiCellBuffer *b, int x, int y) {
  return timui_cells_get(b, x, y);
}

/* ---- chrome fixture: pure layout and draw, no frame, no clock ----------
 * The minimal library-side fixture the sample cases reach through
 * card_layout_(); the full chrome/reducer case families stayed with the
 * library. */
#define PLAIN_FLAGS                                                            \
  (TIMUI_BORLAND_FRAME_ACTIVE | TIMUI_BORLAND_FRAME_CLOSE |                    \
   TIMUI_BORLAND_FRAME_ZOOM)
#define CARD_FLAGS (PLAIN_FLAGS | TIMUI_BORLAND_FRAME_CARD)
static TimuiBorlandContext ctx;
static TimuiBorlandStyleContext sty;

static void chrome_(bool ascii) {
  TimuiTheme theme = timui_borland_theme();
  TimuiBorlandAppearance profile = timui_borland_appearance(ascii);
  TimuiAllocator allocator = timui_default_allocator();
  CHECK(timui_borland_context_init(&ctx, &allocator) == TIMUI_BORLAND_OK);
  CHECK(timui_borland_style_context_init(&ctx, &sty, &theme, &profile, NULL, 1,
                                         NULL) == TIMUI_BORLAND_OK);
}
static TimuiBorlandFrameSpec spec_(TimuiRect bounds, uint32_t flags) {
  TimuiBorlandFrameSpec spec;
  memset(&spec, 0, sizeof spec);
  spec.bounds = bounds;
  spec.title = (TimuiBorlandSpan){"Open", sizeof("Open") - 1u};
  spec.flags = flags;
  return spec;
}
static TimuiBorlandFrameLayout card_layout_(TimuiRect card, uint32_t flags) {
  TimuiBorlandFrameSpec spec = spec_(card, flags);
  TimuiBorlandFrameLayout l;
  chrome_(false);
  CHECK(timui_borland_frame_layout(&ctx, &sty, &spec, &l) == TIMUI_BORLAND_OK);
  return l;
}

#include "dialog_card_sample.inc"

/* ---- modal zoom refusal (recovered with the sample family) ------------ */
#define F5 "\033[15~"
static bool rect_same_(TimuiRect a, TimuiRect b) {
  return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}
static bool win_same_(TimuiBorlandWindowState a, TimuiBorlandWindowState b) {
  return rect_same_(a.rect, b.rect) &&
         rect_same_(a.restore_rect, b.restore_rect) &&
         a.maximized == b.maximized;
}
static void sample_card_zoom_key_refused_(void) {
  Sample s;
  SampleModel model;
  TimuiBorlandWindowState before, after;
  size_t last;
  app_open_(&s, false);
  app_keys_(&s, "\033OR");
  assert(s.app->modal);
  assert(sample_model_(s.app, &model));
  last = model.value.workspace.window_count - 1u;
  CHECK(!(model.views[model.value.view_count - 1u].frame_flags &
          TIMUI_BORLAND_FRAME_ZOOM));
  before = model.value.workspace.windows[last];
  app_keys_(&s, F5);
  assert(sample_model_(s.app, &model));
  after = model.value.workspace.windows[last];
  CHECK(win_same_(before, after));
  CHECK(s.app->modal);
  app_close_all_(&s);
}

typedef struct {
  const char *name;
  void (*run)(void);
} Case;
static void open_u_(void) { sample_card_open_(false); }
static void open_a_(void) { sample_card_open_(true); }
static void save_u_(void) { sample_card_save_as_(false); }
static void save_a_(void) { sample_card_save_as_(true); }

int main(int argc, char **argv) {
  static const Case cases[] = {
      {"sample-card-open-unicode", open_u_},
      {"sample-card-open-ascii", open_a_},
      {"sample-card-save-as-unicode", save_u_},
      {"sample-card-save-as-ascii", save_a_},
      {"sample-card-equals-key", sample_card_equals_key_},
      {"sample-not-card", sample_not_card_},
      {"sample-card-bevel-no-hit", sample_card_bevel_no_hit_},
      {"sample-card-zoom-key-refused", sample_card_zoom_key_refused_}};
  size_t i, ran = 0;
  if (argc > 2) {
    fprintf(stderr, "usage: %s [case]\n", argv[0]);
    return 2;
  }
  (void)borland_sample_run;
  for (i = 0; i < sizeof cases / sizeof cases[0]; ++i)
    if (argc < 2 || !strcmp(argv[1], cases[i].name)) {
      int before = failures;
      cases[i].run();
      if (failures != before)
        fprintf(stderr, "FAIL %s\n", cases[i].name);
      ++ran;
    }
  if (!ran) {
    fprintf(stderr, "unknown case: %s\n", argv[1]);
    return 2;
  }
  if (!failures)
    printf("dialog card sample: %zu case(s) passed\n", ran);
  return failures ? 1 : 0;
}
