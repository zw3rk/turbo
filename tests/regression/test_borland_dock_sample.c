/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
 *
 * Dock toggles, placement and chrome at the real sample application.
 * Contract: docs/research/turbo-modern-docking/REVIEW.md, claims K1 to K9,
 * A1 to A5, C1 to C5 and P1. One binary, many cases; run one with
 * `test_borland_dock_sample <case>`. This is the sample-driven `sample-*`
 * half of the upstream tests/regression/test_borland_dock.c binary; the
 * direct workbench half stayed with the library. One logical clock drives
 * parser, routing and frames; no test sleeps and no PTY is used.
 *
 * The cases live in dock_sample.inc, included below; the case table and
 * main() stay here. */
struct Timui;
static unsigned long long dock_now_(const struct Timui *ui);
#define TIMUI_INPUT_NOW_MS_(ui) dock_now_(ui)
#define TIMUI_IMPLEMENTATION
#include "timui.h"
#define TIMUI_BORLAND_IMPLEMENTATION
#include "timui_borland.h"
/* Probe for the paint order: the cell that the frame holds when the draw of
 * the workbench starts. Defined before the sample header so that the frame
 * function of the sample calls the wrapper; the wrapper calls the real draw. */
static struct {
  int x, y, draws;
  uint32_t cell;
} dock_probe_;
static TimuiBorlandResult
dock_probe_draw_(TimuiBorlandWorkbench *wb, TimuiFrame *frame,
                 const TimuiBorlandWorkbenchEditorInput *input) {
  const TimuiCell *c =
      timui_cells_get(timui_frame_buffer(frame), dock_probe_.x, dock_probe_.y);
  ++dock_probe_.draws;
  dock_probe_.cell = c ? c->codepoint : 0;
  return timui_borland_workbench_draw(wb, frame, input);
}
#define timui_borland_workbench_draw dock_probe_draw_
#include "../../borland_sample.h"
#undef timui_borland_workbench_draw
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
static unsigned long long dock_now_(const struct Timui *ui) {
  (void)ui;
  return clock_ms_;
}

#include "dock_sample.inc"

typedef struct {
  const char *name;
  void (*run)(void);
} Case;

int main(int argc, char **argv) {
  static const Case cases[] = {
      {"sample-alt-0-toggles-left", sample_alt_0_toggles_left_},
      {"sample-alt-1-toggles-right", sample_alt_1_toggles_right_},
      {"sample-bottom-toggle-menu", sample_bottom_toggle_menu_},
      {"sample-alt-m-toggles-bottom", sample_alt_m_toggles_bottom_},
      {"sample-toggle-then-resize", sample_toggle_then_resize_},
      {"sample-collapse-order-terminal", sample_collapse_order_terminal_},
      {"sample-80x25-usable", sample_80x25_usable_},
      {"sample-stack-in-canvas", sample_stack_in_canvas_},
      {"sample-stack-left-open-in-canvas", sample_stack_left_open_in_canvas_},
      {"sample-stack-left-closed-unchanged",
       sample_stack_left_closed_unchanged_},
      {"sample-startup-window-in-canvas", sample_startup_window_in_canvas_},
      {"sample-opened-windows-left-in-canvas",
       sample_opened_windows_left_in_canvas_},
      {"sample-new-window-in-canvas", sample_new_window_in_canvas_},
      {"sample-card-centered-in-window-area",
       sample_card_centered_in_window_area_},
      {"sample-list-window-in-canvas", sample_list_window_in_canvas_},
      {"sample-left-title-workspace", sample_left_title_workspace_},
      {"sample-placeholders-unicode", sample_placeholders_unicode_},
      {"sample-placeholders-ascii", sample_placeholders_ascii_},
      {"sample-menu-paints-over-dock", sample_menu_paints_over_dock_},
      {"sample-dock-painted-before-draw", sample_dock_painted_before_draw_},
      {"sample-checked-rows", sample_checked_rows_},
      {"sample-fresh-ui-keeps-docks", sample_fresh_ui_keeps_docks_},
      {"sample-toggle-refused-in-modal", sample_toggle_refused_in_modal_},
      {"sample-alt-e-with-menu-bar", sample_alt_e_with_menu_bar_},
      {"sample-wrong-keys", sample_wrong_keys_},
      {"sample-alt-f3-and-f6-unchanged", sample_alt_f3_and_f6_unchanged_},
      {"sample-toggle-no-room", sample_toggle_no_room_},
      {"sample-below-floor", sample_below_floor_},
      {"sample-ctrl-o-left-closed", sample_ctrl_o_left_closed_}};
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
    printf("dock sample: %zu case(s) passed\n", ran);
  return failures ? 1 : 0;
}
