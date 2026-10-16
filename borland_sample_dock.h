/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
 * Dock intent, toggles and placeholder chrome of the sample. The intent flags
 * live in SampleApp and are passed to the workbench every frame; the layout
 * itself is the pure reducer timui_borland_dock_layout. Placeholders only: the
 * Left Dock keeps the Opened files list under the title Workspace, the Right
 * (Ed) and Bottom (Message) docks are framed, titled, empty panes. Contract:
 * docs/research/turbo-modern-docking/REVIEW.md, claims K1 to K9, A2 and C1 to
 * C5. */
#ifndef TIMUI_BORLAND_SAMPLE_DOCK_H
#define TIMUI_BORLAND_SAMPLE_DOCK_H

/* Wanted sizes: the Left Dock is the 0.4 sidebar width; the Right Dock wants
 * 30 columns with its rule, the Bottom dock 6 rows with its rule. The reducer
 * clamps them (REVIEW.md, D4 to D8). */
enum {
  SAMPLE_DOCK_LEFT_COLUMNS = 20,
  SAMPLE_DOCK_RIGHT_COLUMNS = 30,
  SAMPLE_DOCK_BOTTOM_ROWS = 6
};

/* The dock spec of this frame. The Left Dock stays closed without a file,
 * exactly as the workbench decides it. */
static TimuiBorlandDockSpec sample_dock_spec_(const SampleApp *app,
                                              TimuiRect bounds) {
  TimuiBorlandDockSpec spec;
  memset(&spec, 0, sizeof spec);
  spec.bounds = bounds;
  spec.left = (TimuiBorlandDock){app->dock_left && app->file_count != 0,
                                 SAMPLE_DOCK_LEFT_COLUMNS, false};
  spec.right =
      (TimuiBorlandDock){app->dock_right, SAMPLE_DOCK_RIGHT_COLUMNS, true};
  spec.bottom =
      (TimuiBorlandDock){app->dock_bottom, SAMPLE_DOCK_BOTTOM_ROWS, true};
  return spec;
}
/* Compute the layout once per frame, after app->desktop is set. A refusal
 * (negative desktop) leaves no dock and the desktop as the canvas. */
static TimuiBorlandDockSpec sample_dock_frame_(SampleApp *app) {
  TimuiBorlandDockSpec spec = sample_dock_spec_(app, app->desktop);
  if (timui_borland_dock_layout(&spec, &app->dock_layout) != TIMUI_BORLAND_OK) {
    memset(&app->dock_layout, 0, sizeof app->dock_layout);
    app->dock_layout.center = app->desktop;
  }
  return spec;
}
/* Where cards and the compiler window go: the desktop minus the Right and
 * Bottom zones, which is the canvas plus the Left zone. It equals app->desktop
 * while those two docks are closed or not shown. */
static TimuiRect sample_window_area_(const SampleApp *app) {
  TimuiRect area = app->desktop;
  const TimuiBorlandDockLayout *l = &app->dock_layout;
  area.w -= l->right.pane.w + l->right.separator.w;
  area.h -= l->bottom.pane.h + l->bottom.separator.h;
  return area;
}
/* Where new and stacked windows go: the canvas of the last frame, which is the
 * desktop minus every shown zone, the Left zone included. It equals
 * app->desktop while no dock is shown, and before the first frame. */
static TimuiRect sample_canvas_(const SampleApp *app) {
  const TimuiRect *c = &app->dock_layout.center;
  return c->w > 0 && c->h > 0 ? *c : app->desktop;
}
/* Pure checked hook: a dock row is checked while its intent is open. */
static bool
sample_checked_(void *userdata,
                const TimuiBorlandWorkbenchEnabledContext *context) {
  const SampleApp *app = (const SampleApp *)userdata;
  return (context->command_id == SAMPLE_DOCK_LEFT && app->dock_left) ||
         (context->command_id == SAMPLE_DOCK_RIGHT && app->dock_right) ||
         (context->command_id == SAMPLE_DOCK_BOTTOM && app->dock_bottom);
}
static bool sample_dock_command_(uint64_t command) {
  return command == SAMPLE_DOCK_LEFT || command == SAMPLE_DOCK_RIGHT ||
         command == SAMPLE_DOCK_BOTTOM;
}
/* A toggle flips one intent flag and nothing else. The layout of the next
 * frame refits the windows. Toggles are disabled under a modal prompt by
 * sample_enabled_, so this runs with no prompt open. */
static int sample_dock_toggle_(SampleApp *app, SampleModel *model,
                               const TimuiBorlandWorkbenchAction *action) {
  uint64_t command = action->request.command_id;
  if (command == SAMPLE_DOCK_LEFT)
    app->dock_left = !app->dock_left;
  else if (command == SAMPLE_DOCK_RIGHT)
    app->dock_right = !app->dock_right;
  else
    app->dock_bottom = !app->dock_bottom;
  return sample_ack_(app, model, action, true) == TIMUI_BORLAND_OK;
}
static void sample_dock_glyphs_(TimuiCellBuffer *cells, TimuiRect r,
                                const TimuiBorlandGlyph *glyph,
                                TimuiStyle style) {
  int x, y;
  for (y = r.y; y < r.y + r.h; ++y)
    for (x = r.x; x < r.x + r.w; ++x)
      timui_draw_text(cells, x, y, (TimuiStr){glyph->bytes, glyph->len}, style);
}
static size_t sample_dock_utf8_prefix_(const char *s, size_t len,
                                       size_t max_bytes) {
  size_t i = 0;
  while (i < len) {
    uint32_t cp;
    int adv = timui_utf8_decode(s + i, len - i, &cp);
    if (adv <= 0 || i + (size_t)adv > max_bytes)
      break;
    i += (size_t)adv;
  }
  return i;
}
/* Paint before timui_borland_workbench_draw: the workbench paints the menu
 * dropdowns last, so a dropdown that overlaps a dock wins. Placeholders have
 * no hit target and take no focus. */
static int sample_dock_paint_(SampleApp *app, TimuiFrame *frame) {
  TimuiCellBuffer *cells = timui_frame_buffer(frame);
  const TimuiBorlandDockLayout *l = &app->dock_layout;
  const TimuiBorlandBorderGlyphs *glyphs =
      &app->style.appearance.border_inactive;
  TimuiResolvedStyle surface, title, rule;
  if (!l->right.pane.w && !l->bottom.pane.w)
    return 1;
  if (timui_borland_part_style(&app->context, &app->style,
                               TIMUI_BORLAND_PART_SURFACE, 0, NULL, NULL, NULL,
                               &surface) != TIMUI_BORLAND_OK ||
      timui_borland_part_style(&app->context, &app->style,
                               TIMUI_BORLAND_PART_TITLE_INACTIVE, 0, NULL, NULL,
                               NULL, &title) != TIMUI_BORLAND_OK ||
      timui_borland_part_style(&app->context, &app->style,
                               TIMUI_BORLAND_PART_BORDER_INACTIVE, 0, NULL,
                               NULL, NULL, &rule) != TIMUI_BORLAND_OK)
    return 0;
  if (l->right.pane.w) {
    TimuiRect pane = l->right.pane;
    timui_draw_fill(cells, pane, surface.style);
    timui_draw_fill(cells, TIMUI_RECT(pane.x, pane.y, pane.w, 1), title.style);
    timui_draw_text(cells, pane.x + 1, pane.y, (TimuiStr){"Ed", 2},
                    title.style);
    sample_dock_glyphs_(cells, l->right.separator, &glyphs->vertical,
                        rule.style);
  }
  if (l->bottom.pane.w) {
    TimuiRect line = l->bottom.separator;
    timui_draw_fill(cells, l->bottom.pane, surface.style);
    sample_dock_glyphs_(cells, line, &glyphs->horizontal, rule.style);
    timui_draw_text(cells, line.x + 1, line.y, (TimuiStr){"Message", 7},
                    rule.style);
    if (l->bottom.pane.h > 0 && (app->job.state != TURBO_C_JOB_IDLE ||
                                 app->compile_finished || app->tool_len > 0)) {
      char header[sizeof app->tool_title];
      if (sample_tool_title_(app, header, sizeof header) &&
          l->bottom.pane.w > 1) {
        size_t hlen = strlen(header);
        size_t clip = sample_dock_utf8_prefix_(header, hlen,
                                               (size_t)(l->bottom.pane.w - 1));
        if (clip > 0)
          timui_draw_text(cells, l->bottom.pane.x + 1, l->bottom.pane.y,
                          (TimuiStr){header, clip}, surface.style);
      }
      if (l->bottom.pane.h > 1 && app->tool_len > 0 && l->bottom.pane.w > 1) {
        size_t max_lines = (size_t)(l->bottom.pane.h - 1);
        size_t text_len = app->tool_len;
        size_t scan, newlines = 0, start_pos = 0;
        int row_y = l->bottom.pane.y + 1;
        if (text_len > 0 && app->tool_text[text_len - 1] == '\n')
          --text_len;
        scan = text_len;
        while (scan > 0) {
          if (app->tool_text[scan - 1] == '\n') {
            ++newlines;
            if (newlines == max_lines) {
              start_pos = scan;
              break;
            }
          }
          --scan;
        }
        while (start_pos < text_len &&
               row_y < l->bottom.pane.y + l->bottom.pane.h) {
          size_t line_end = start_pos;
          size_t line_len, clip;
          while (line_end < text_len && app->tool_text[line_end] != '\n')
            ++line_end;
          line_len = line_end - start_pos;
          if (line_len > 0 && app->tool_text[start_pos + line_len - 1] == '\r')
            --line_len;
          clip = sample_dock_utf8_prefix_(app->tool_text + start_pos, line_len,
                                          (size_t)(l->bottom.pane.w - 1));
          if (clip > 0)
            timui_draw_text(cells, l->bottom.pane.x + 1, row_y,
                            (TimuiStr){app->tool_text + start_pos, clip},
                            surface.style);
          ++row_y;
          start_pos = line_end + 1;
        }
      }
    }
  }
  return 1;
}
#endif
