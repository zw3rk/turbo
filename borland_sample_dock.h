/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
 * Dock intent, toggles and chrome of the sample. The intent flags
 * live in SampleApp and are passed to the workbench every frame; the layout
 * itself is the pure reducer timui_borland_dock_layout. The Left Dock keeps
 * the Workspace file list, the Right Dock hosts the Ed AI assistant, and the
 * Bottom Dock displays Messages. */
#ifndef TIMUI_BORLAND_SAMPLE_DOCK_H
#define TIMUI_BORLAND_SAMPLE_DOCK_H

/* Wanted sizes: the Left Dock uses the sidebar width; the Right Dock wants
 * 30 columns with its rule, the Bottom dock 6 rows with its rule. The reducer
 * clamps them to available terminal space. */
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
static void sample_dock_refit_(const SampleApp *app, SampleModel *model,
                               TimuiBorlandDockSpec old_spec) {
  TimuiBorlandDockSpec new_spec = sample_dock_spec_(app, app->desktop);
  TimuiBorlandDockLayout old_layout, new_layout;
  size_t i;
  if (timui_borland_dock_layout(&old_spec, &old_layout) != TIMUI_BORLAND_OK ||
      timui_borland_dock_layout(&new_spec, &new_layout) != TIMUI_BORLAND_OK ||
      (old_layout.center.x == new_layout.center.x &&
       old_layout.center.y == new_layout.center.y &&
       old_layout.center.w == new_layout.center.w &&
       old_layout.center.h == new_layout.center.h))
    return;
  for (i = 0; i < model->value.workspace.window_count; ++i) {
    TimuiBorlandWindowState *w = &model->windows[i];
    if (w->scope_id == 1 && w->rect.x == old_layout.center.x &&
        w->rect.y == old_layout.center.y && w->rect.w == old_layout.center.w &&
        w->rect.h == old_layout.center.h)
      w->rect = w->restore_rect = new_layout.center;
  }
}
/* A toggle flips one intent flag and nothing else. The layout of the next
 * frame refits the windows. Toggles are disabled under a modal prompt by
 * sample_enabled_, so this runs with no prompt open. */
static int sample_dock_toggle_(SampleApp *app, SampleModel *model,
                               const TimuiBorlandWorkbenchAction *action) {
  uint64_t command = action->request.command_id;
  TimuiBorlandDockSpec old_spec = sample_dock_spec_(app, app->desktop);
  if (command == SAMPLE_DOCK_LEFT)
    app->dock_left = !app->dock_left;
  else if (command == SAMPLE_DOCK_RIGHT) {
    app->dock_right = !app->dock_right;
    if (!app->dock_right)
      app->ed.input_focused = false;
    else if (app->run_supported) {
      app->ed.used = true;
      app->ed.input_focused = true;
    }
  } else
    app->dock_bottom = !app->dock_bottom;
  if (app->run_supported && app->ui)
    timui_full_redraw(app->ui);
  sample_dock_refit_(app, model, old_spec);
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

static inline void sample_draw_text_clipped_(TimuiCellBuffer *cells, int x,
                                             int y, const char *str, size_t len,
                                             size_t max_cols,
                                             TimuiStyle style) {
  size_t clip = sample_dock_utf8_prefix_(str, len, max_cols);
  if (clip > 0)
    timui_draw_text(cells, x, y, (TimuiStr){str, clip}, style);
}

static inline bool sample_text_backspace_(char *buf, size_t *len) {
  if (!buf || !len || *len == 0)
    return false;
  *len = timui_grapheme_prev(buf, *len, *len);
  buf[*len] = '\0';
  return true;
}

static inline bool sample_text_append_cp_(char *buf, size_t *len, size_t cap,
                                          uint32_t cp) {
  char utf8[4];
  int n;
  if (!buf || !len || cp < 0x20u || cp == 0x7fu)
    return false;
  n = timui_utf8_encode(cp, utf8);
  if (n <= 0 || *len + (size_t)n >= cap)
    return false;
  memcpy(buf + *len, utf8, (size_t)n);
  *len += (size_t)n;
  buf[*len] = '\0';
  return true;
}

static inline size_t sample_ed_clean_(const char *src, size_t len, char *dst,
                                      size_t cap) {
  size_t i = 0, j = 0;
  if (!src || !len || !dst || !cap) {
    if (dst && cap)
      dst[0] = 0;
    return 0;
  }
  while (i < len && j + 1 < cap) {
    if ((unsigned char)src[i] == 033 && i + 1 < len) {
      if (src[i + 1] == '[') {
        i += 2;
        while (i < len && (unsigned char)src[i] >= 0x20 &&
               (unsigned char)src[i] <= 0x3f)
          ++i;
        if (i < len && (unsigned char)src[i] >= 0x40 &&
            (unsigned char)src[i] <= 0x7e)
          ++i;
        continue;
      } else if (src[i + 1] == ']') {
        i += 2;
        while (i < len) {
          if ((unsigned char)src[i] == 0x07) {
            ++i;
            break;
          }
          if ((unsigned char)src[i] == 033 && i + 1 < len &&
              src[i + 1] == '\\') {
            i += 2;
            break;
          }
          ++i;
        }
        continue;
      }
    }
    dst[j++] = src[i++];
  }
  dst[j] = 0;
  {
    const char *body = dst;
    size_t body_len = j;
    while (body_len > 0 && (*body == '\n' || *body == '\r' || *body == ' ')) {
      ++body;
      --body_len;
    }
    if (body_len >= 7 && !memcmp(body, "> build", 7)) {
      const char *nl = (const char *)memchr(body, '\n', body_len);
      if (nl) {
        size_t skip = (size_t)(nl - body) + 1u;
        body += skip;
        body_len -= skip;
        while (body_len > 0 && (*body == '\n' || *body == '\r')) {
          ++body;
          --body_len;
        }
      }
    }
    if (body != dst)
      memmove(dst, body, body_len);
    return borland_sample_printable(dst, body_len, dst, cap);
  }
}
static size_t sample_ed_wrap_lines_(const char *text, size_t len,
                                    size_t max_cols, size_t *starts,
                                    size_t *lens, size_t max_lines) {
  size_t count = 0, pos = 0;
  if (!max_cols)
    max_cols = 1;
  while (pos < len && count < max_lines) {
    size_t line_end = pos;
    while (line_end < len && text[line_end] != '\n')
      ++line_end;
    size_t chunk_len = line_end - pos;
    if (chunk_len > 0 && text[pos + chunk_len - 1] == '\r')
      --chunk_len;
    if (chunk_len <= max_cols) {
      if (starts)
        starts[count] = pos;
      if (lens)
        lens[count] = chunk_len;
      ++count;
      pos = line_end + (line_end < len ? 1u : 0u);
    } else {
      size_t take = sample_dock_utf8_prefix_(text + pos, chunk_len, max_cols);
      if (!take)
        take = 1;
      size_t sp = take;
      while (sp > 0 && text[pos + sp - 1] != ' ')
        --sp;
      if (sp > 0) {
        if (starts)
          starts[count] = pos;
        if (lens)
          lens[count] = sp - 1u;
        ++count;
        while (pos + sp < line_end && text[pos + sp] == ' ')
          ++sp;
        pos += sp;
      } else {
        if (starts)
          starts[count] = pos;
        if (lens)
          lens[count] = take;
        ++count;
        pos += take;
      }
    }
  }
  return count;
}

static TimuiRect sample_ed_input_rect_(const SampleApp *app, TimuiRect pane,
                                       size_t *out_text_rows) {
  size_t inner_w, nlines, max_rows, text_rows;
  size_t starts[64], lens[64];
  int box_h;
  if (out_text_rows)
    *out_text_rows = 0;
  if (pane.w < 6 || pane.h < 6)
    return (TimuiRect){0, 0, 0, 0};
  inner_w = (size_t)(pane.w - 4);
  nlines = sample_ed_wrap_lines_(app->ed.input, app->ed.input_len, inner_w,
                                 starts, lens, 64);
  if (nlines == 0) {
    nlines = 1;
    lens[0] = 0;
  }
  if (app->ed.input_focused && lens[nlines - 1] >= inner_w && nlines < 64)
    ++nlines;
  max_rows = (size_t)((pane.h - 4) / 2);
  if (max_rows < 1)
    max_rows = 1;
  if (max_rows > 6)
    max_rows = 6;
  text_rows = nlines > max_rows ? max_rows : nlines;
  if (out_text_rows)
    *out_text_rows = text_rows;
  box_h = (int)text_rows + 2;
  return (TimuiRect){pane.x + 1, pane.y + pane.h - box_h, pane.w - 2, box_h};
}

static void sample_dock_draw_tail_(TimuiCellBuffer *cells, TimuiRect pane,
                                   int *row_y, const char *text,
                                   size_t text_len, size_t max_lines,
                                   TimuiStyle style) {
  size_t scan, newlines = 0, start_pos = 0;
  if (!text || !text_len || !max_lines || *row_y >= pane.y + pane.h)
    return;
  if (text_len > 0 && text[text_len - 1] == '\n')
    --text_len;
  scan = text_len;
  while (scan > 0) {
    if (text[scan - 1] == '\n') {
      ++newlines;
      if (newlines == max_lines) {
        start_pos = scan;
        break;
      }
    }
    --scan;
  }
  while (start_pos < text_len && *row_y < pane.y + pane.h) {
    size_t line_end = start_pos;
    size_t line_len, clip;
    while (line_end < text_len && text[line_end] != '\n')
      ++line_end;
    line_len = line_end - start_pos;
    if (line_len > 0 && text[start_pos + line_len - 1] == '\r')
      --line_len;
    clip = sample_dock_utf8_prefix_(text + start_pos, line_len,
                                    (size_t)(pane.w - 1));
    if (clip > 0)
      timui_draw_text(cells, pane.x + 1, *row_y,
                      (TimuiStr){text + start_pos, clip}, style);
    ++(*row_y);
    start_pos = line_end + 1;
  }
}

static size_t sample_dock_count_lines_(const char *text, size_t len) {
  size_t i, count = 1;
  if (!text || !len)
    return 0;
  if (text[len - 1] == '\n')
    --len;
  for (i = 0; i < len; ++i)
    if (text[i] == '\n')
      ++count;
  return count;
}

/* Paint before timui_borland_workbench_draw: the workbench paints the menu
 * dropdowns last, so a dropdown that overlaps a dock wins. */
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
    if ((app->ed.used || app->ed.input_focused || app->run_supported) &&
        pane.h > 1 && pane.w > 2) {
      size_t input_rows = 1;
      TimuiRect box = sample_ed_input_rect_(app, pane, &input_rows);
      int history_bottom = box.h > 0 ? box.y : pane.y + pane.h;
      int history_top = pane.y + 1;
      if (pane.w > 6) {
        char status_buf[160];
        const char *status_str;
        if (app->ed.job.state == TURBO_C_JOB_RUNNING)
          status_str = " [thinking...]";
        else {
          (void)snprintf(status_buf, sizeof status_buf, " [%s]",
                         app->ed.model[0]
                             ? app->ed.model
                             : "opencode/deepseek-v4.1-flash-free");
          status_str = status_buf;
        }
        size_t slen = strlen(status_str);
        sample_draw_text_clipped_(cells, pane.x + 3, pane.y, status_str, slen,
                                  (size_t)(pane.w - 3), title.style);
      }
      if (app->ed.query[0]) {
        char qbuf[sizeof(app->ed.query) + 4];
        int qn = snprintf(qbuf, sizeof qbuf, "> %s", app->ed.query);
        if (qn > 0 && history_top < history_bottom) {
          sample_draw_text_clipped_(cells, pane.x + 1, history_top, qbuf,
                                    (size_t)qn, (size_t)(pane.w - 2),
                                    surface.style);
        }
        ++history_top;
      }
      if (history_bottom > history_top) {
        if (app->ed.len == 0 && app->ed.job.state == TURBO_C_JOB_RUNNING) {
          static const char waiting[] = "Waiting for opencode...";
          sample_draw_text_clipped_(cells, pane.x + 1, history_top, waiting,
                                    sizeof(waiting) - 1u, (size_t)(pane.w - 2),
                                    surface.style);
        } else if (app->ed.len > 0) {
          size_t max_rows = (size_t)(history_bottom - history_top);
          size_t max_cols = (size_t)(pane.w - 2);
          size_t starts[256], lens[256];
          size_t total = sample_ed_wrap_lines_(app->ed.text, app->ed.len,
                                               max_cols, starts, lens, 256);
          size_t visible = total > max_rows ? max_rows : total;
          size_t skip = total > max_rows ? total - max_rows : 0;
          size_t r;
          for (r = 0; r < visible; ++r) {
            size_t idx = skip + r;
            if (idx < total && lens[idx] > 0) {
              sample_draw_text_clipped_(cells, pane.x + 1, history_top + (int)r,
                                        app->ed.text + starts[idx], lens[idx],
                                        max_cols, surface.style);
            }
          }
        }
      }
      if (box.w > 0 && box.h >= 3) {
        TimuiResolvedStyle box_border, box_text;
        const TimuiBorlandBorderGlyphs *bglyphs;
        size_t inner_w = (size_t)(box.w - 2);
        size_t in_starts[64], in_lens[64];
        size_t in_lines;

        if (app->ed.input_focused) {
          if (timui_borland_part_style(
                  &app->context, &app->style, TIMUI_BORLAND_PART_BORDER_ACTIVE,
                  0, NULL, NULL, NULL, &box_border) != TIMUI_BORLAND_OK ||
              timui_borland_part_style(&app->context, &app->style,
                                       TIMUI_BORLAND_PART_TEXT, 0, NULL, NULL,
                                       NULL, &box_text) != TIMUI_BORLAND_OK)
            return 0;
          bglyphs = &app->style.appearance.border_active;
        } else {
          if (timui_borland_part_style(&app->context, &app->style,
                                       TIMUI_BORLAND_PART_BORDER_INACTIVE, 0,
                                       NULL, NULL, NULL,
                                       &box_border) != TIMUI_BORLAND_OK ||
              timui_borland_part_style(
                  &app->context, &app->style, TIMUI_BORLAND_PART_SURFACE, 0,
                  NULL, NULL, NULL, &box_text) != TIMUI_BORLAND_OK)
            return 0;
          bglyphs = &app->style.appearance.border_inactive;
        }

        sample_draw_box_(cells, box, bglyphs, box_border.style, &box_text.style,
                         box.w > 10 ? (TimuiStr){" Ask Ed ", 8}
                                    : (TimuiStr){NULL, 0});

        in_lines = sample_ed_wrap_lines_(app->ed.input, app->ed.input_len,
                                         inner_w, in_starts, in_lens, 64);
        if (in_lines == 0) {
          in_lines = 1;
          in_starts[0] = 0;
          in_lens[0] = 0;
        }
        if (app->ed.input_focused && in_lens[in_lines - 1] >= inner_w &&
            in_lines < 64) {
          in_starts[in_lines] = app->ed.input_len;
          in_lens[in_lines] = 0;
          ++in_lines;
        }

        if (app->ed.input_len == 0 && !app->ed.input_focused) {
          static const char ph[] = "Ask a question...";
          sample_draw_text_clipped_(cells, box.x + 1, box.y + 1, ph,
                                    sizeof(ph) - 1u, inner_w, rule.style);
        } else {
          size_t skip_in = in_lines > input_rows ? in_lines - input_rows : 0;
          size_t r;
          for (r = 0; r < input_rows; ++r) {
            size_t idx = skip_in + r;
            if (idx < in_lines && in_lens[idx] > 0) {
              sample_draw_text_clipped_(cells, box.x + 1, box.y + 1 + (int)r,
                                        app->ed.input + in_starts[idx],
                                        in_lens[idx], inner_w, box_text.style);
            }
          }
          if (app->ed.input_focused) {
            size_t last_idx = skip_in + input_rows - 1;
            int col = 0, caret_x, caret_y;
            if (last_idx < in_lines) {
              size_t off = in_starts[last_idx];
              size_t end_off = off + in_lens[last_idx];
              while (off < end_off) {
                size_t n = timui_grapheme_next(app->ed.input, end_off, off);
                if (n <= off)
                  break;
                col += timui_grapheme_width(app->ed.input + off, n - off);
                off = n;
              }
            }
            caret_x = box.x + 1 + col;
            if (caret_x < box.x + 1)
              caret_x = box.x + 1;
            if (caret_x > box.x + box.w - 2)
              caret_x = box.x + box.w - 2;
            caret_y = box.y + 1 + (int)(input_rows - 1);
            {
              TimuiStyle caret_style = box_text.style;
              caret_style.attrs ^= TIMUI_ATTR_REVERSE;
              timui_draw_text(cells, caret_x, caret_y, (TimuiStr){" ", 1},
                              caret_style);
            }
          }
        }
      }
    }
  }
  if (l->bottom.pane.w) {
    TimuiRect line = l->bottom.separator;
    timui_draw_fill(cells, l->bottom.pane, surface.style);
    sample_dock_glyphs_(cells, line, &glyphs->horizontal, rule.style);
    timui_draw_text(cells, line.x + 1, line.y, (TimuiStr){"Message", 7},
                    rule.style);
    if (l->bottom.pane.h > 0) {
      bool has_compiler = (app->job.state != TURBO_C_JOB_IDLE ||
                           app->compile_finished || app->tool_len > 0);
      int row_y = l->bottom.pane.y;
      if (has_compiler) {
        char header[sizeof app->tool_title];
        if (sample_tool_title_(app, header, sizeof header) &&
            l->bottom.pane.w > 1) {
          sample_draw_text_clipped_(
              cells, l->bottom.pane.x + 1, row_y, header, strlen(header),
              (size_t)(l->bottom.pane.w - 1), surface.style);
        }
        ++row_y;
      }
      if (row_y < l->bottom.pane.y + l->bottom.pane.h && l->bottom.pane.w > 1 &&
          (app->tool_len > 0 || app->messages_len > 0)) {
        size_t max_lines =
            (size_t)(l->bottom.pane.y + l->bottom.pane.h - row_y);
        size_t msg_lines =
            sample_dock_count_lines_(app->messages_text, app->messages_len);
        if (app->tool_len > 0) {
          size_t tool_budget =
              msg_lines >= max_lines ? 0 : max_lines - msg_lines;
          if (tool_budget > 0)
            sample_dock_draw_tail_(cells, l->bottom.pane, &row_y,
                                   app->tool_text, app->tool_len, tool_budget,
                                   surface.style);
        }
        if (app->messages_len > 0 &&
            row_y < l->bottom.pane.y + l->bottom.pane.h) {
          size_t msg_budget =
              (size_t)(l->bottom.pane.y + l->bottom.pane.h - row_y);
          sample_dock_draw_tail_(cells, l->bottom.pane, &row_y,
                                 app->messages_text, app->messages_len,
                                 msg_budget, surface.style);
        }
      }
    }
  }
  return 1;
}

static FILE *sample_ed_config_open_(const char *mode) {
  const char *home = getenv("HOME");
  if (!home || !home[0])
    return NULL;
  char dir[512], file[512];
  if (mode && mode[0] == 'w') {
    (void)snprintf(dir, sizeof dir, "%s/.config", home);
    (void)mkdir(dir, 0755);
    (void)snprintf(dir, sizeof dir, "%s/.config/timui", home);
    (void)mkdir(dir, 0755);
  }
  (void)snprintf(file, sizeof file, "%s/.config/timui/ed.conf", home);
  return fopen(file, mode);
}

static void sample_ed_config_save_(SampleApp *app) {
  FILE *fp = sample_ed_config_open_("w");
  if (!fp)
    return;
  fprintf(fp, "provider=%s\nendpoint=%s\nmodel=%s\nkey_env=%s\n",
          app->ed.provider, app->ed.endpoint, app->ed.model, app->ed.key_env);
  fclose(fp);
}

static void sample_ed_config_load_(SampleApp *app) {
  FILE *fp = sample_ed_config_open_("r");
  if (!fp)
    return;
  char buf[512];
  while (fgets(buf, sizeof buf, fp)) {
    char *nl = strchr(buf, '\n');
    if (nl)
      *nl = '\0';
    char *cr = strchr(buf, '\r');
    if (cr)
      *cr = '\0';
    if (!strncmp(buf, "provider=", 9))
      (void)snprintf(app->ed.provider, sizeof app->ed.provider, "%s", buf + 9);
    else if (!strncmp(buf, "endpoint=", 9))
      (void)snprintf(app->ed.endpoint, sizeof app->ed.endpoint, "%s", buf + 9);
    else if (!strncmp(buf, "model=", 6))
      (void)snprintf(app->ed.model, sizeof app->ed.model, "%s", buf + 6);
    else if (!strncmp(buf, "key_env=", 8))
      (void)snprintf(app->ed.key_env, sizeof app->ed.key_env, "%s", buf + 8);
  }
  fclose(fp);
}

static void sample_ed_init_(SampleApp *app) {
  if (app->ed.provider[0])
    return;
  const char *p = getenv("TIMUI_ED_PROVIDER");
  const char *ep = getenv("TIMUI_ED_ENDPOINT");
  const char *m = getenv("TIMUI_ED_MODEL");
  const char *k = getenv("TIMUI_ED_KEY_ENV");
  (void)snprintf(app->ed.provider, sizeof app->ed.provider, "%s",
                 p && p[0] ? p : "opencode-go");
  (void)snprintf(
      app->ed.endpoint, sizeof app->ed.endpoint, "%s",
      ep && ep[0] ? ep : "https://opencode.ai/zen/go/v1/chat/completions");
  (void)snprintf(app->ed.model, sizeof app->ed.model, "%s",
                 m && m[0] ? m : "opencode/deepseek-v4.1-flash-free");
  (void)snprintf(app->ed.key_env, sizeof app->ed.key_env, "%s",
                 k && k[0] ? k : "OPENCODE_API_KEY");
  if (app->run_supported)
    sample_ed_config_load_(app);
}

static void sample_ed_poll_(SampleApp *app) {
  size_t old = app->ed.len;
  if (app->ed.job.state == TURBO_C_JOB_IDLE)
    return;
  TurboCResult poll_res = turbo_c_job_poll(&app->ed.job, timui_now_ms());
  if (poll_res == TURBO_C_IO_ERROR)
    sample_log_message_(app, "Ed poll: I/O failure");
  if (app->ed.job.output_len > 0) {
    app->ed.len = sample_ed_clean_(app->ed.job.output, app->ed.job.output_len,
                                   app->ed.text, sizeof app->ed.text);
    if (old != app->ed.len)
      timui_request_redraw(app->ui);
  }
  if (app->ed.job.state == TURBO_C_JOB_DONE) {
    if (app->ed.job.outcome == TURBO_C_JOB_TIMED_OUT) {
      sample_log_message_(app, "Ed: request timed out");
      if (!app->ed.text[0]) {
        static const char msg[] = "Ed: request timed out";
        memcpy(app->ed.text, msg, sizeof(msg));
        app->ed.len = sizeof(msg) - 1u;
      }
      if (app->run_supported)
        app->dock_bottom = true;
    } else if (app->ed.job.outcome == TURBO_C_JOB_CANCELLED) {
      sample_log_message_(app, "Ed: request cancelled");
    } else if (app->ed.job.outcome == TURBO_C_JOB_IO_FAILED) {
      sample_log_message_(app, "Ed: I/O failure");
      if (!app->ed.text[0]) {
        static const char msg[] = "Ed: I/O failure";
        memcpy(app->ed.text, msg, sizeof(msg));
        app->ed.len = sizeof(msg) - 1u;
      }
      if (app->run_supported)
        app->dock_bottom = true;
    } else if (app->ed.job.outcome == TURBO_C_JOB_EXITED &&
               app->ed.job.exit_code != 0) {
      char msg[128];
      (void)snprintf(msg, sizeof msg, "Ed: exited with code %d",
                     app->ed.job.exit_code);
      sample_log_message_(app, msg);
      if (!app->ed.text[0]) {
        size_t mlen = strlen(msg);
        memcpy(app->ed.text, msg, mlen + 1u);
        app->ed.len = mlen;
      }
      if (app->run_supported)
        app->dock_bottom = true;
    }
    if (app->ed.len == 0) {
      static const char no_resp[] = "(No response received)";
      memcpy(app->ed.text, no_resp, sizeof(no_resp));
      app->ed.len = sizeof(no_resp) - 1u;
    }
    if (turbo_c_job_release(&app->ed.job) != TURBO_C_OK)
      return;
    timui_request_redraw(app->ui);
  }
}

static bool sample_ed_is_macos_option_hotkey_(uint32_t cp) {
  switch (cp) {
  case 0x2248u: /* ≈ (Alt-X) */
  case 0x00BAu: /* º (Alt-0) */
  case 0x00B5u: /* µ (Alt-M) */
  case 0x0192u: /* ƒ (Alt-F) */
  case 0x2211u: /* ∑ (Alt-W) */
  case 0x00B4u: /* ´ (Alt-E) */
  case 0x00DFu: /* ß (Alt-S) */
  case 0x00E7u: /* ç (Alt-C) */
  case 0x00C7u:
  case 0x02D9u: /* ˙ (Alt-H) */
  case 0x02DCu: /* ˜ (Alt-N) */
  case 0x222Bu: /* ∫ (Alt-B) */
  case 0x2202u: /* ∂ (Alt-D) */
  case 0x00AEu: /* ® (Alt-R) */
  case 0x2020u: /* † (Alt-T) */
  case 0x221Au: /* √ (Alt-V) */
    return true;
  default:
    return false;
  }
}

static void sample_ed_start_query_(SampleApp *app, const SampleModel *model,
                                   const char *raw_query, size_t raw_len) {
  char prompt[4096];
  char outline_buf[768];
  size_t outline_at = 0;
  const SampleFile *active_file = app->file_count > 0 ? &app->files[0] : NULL;
  TimuiBorlandTextSnapshot doc_snap;
  size_t doc_bytes = 0;
  const char *doc_ptr = "";
  size_t i;

  if (!raw_query || !raw_len)
    return;

  (void)borland_sample_printable(raw_query, raw_len, app->ed.query,
                                 sizeof app->ed.query);

  if (model) {
    SampleFile *f = NULL;
    (void)sample_active_editor_view_(app, (SampleModel *)model, &f, NULL);
    if (f)
      active_file = f;
  }

  outline_buf[0] = '\0';
  if (active_file && active_file->text &&
      timui_borland_text_snapshot(active_file->text, &doc_snap) ==
          TIMUI_BORLAND_OK) {
    SampleSymbol syms[24];
    const SampleLanguageProfile *lang =
        sample_app_language_(app, active_file ? active_file->path : NULL);
    size_t scount = (lang && lang->parse_outline)
                        ? lang->parse_outline(&doc_snap, syms, 24)
                        : 0;
    doc_ptr = doc_snap.bytes.ptr;
    doc_bytes = doc_snap.length > 1800u ? 1800u : doc_snap.length;
    for (i = 0; i < scount && outline_at + 80 < sizeof(outline_buf); ++i) {
      int n =
          snprintf(outline_buf + outline_at, sizeof(outline_buf) - outline_at,
                   "  L%zu [%s] %s\n", syms[i].line + 1u,
                   sample_symbol_kind_tag_(syms[i].kind), syms[i].signature);
      if (n > 0 && outline_at + (size_t)n < sizeof(outline_buf))
        outline_at += (size_t)n;
    }
  }

  if (app->tool_len > 0 || app->messages_len > 0) {
    (void)snprintf(prompt, sizeof prompt,
                   "File: %s\nAST Outline:\n%s```\n%.*s\n```\nDiagnostics / "
                   "Debugger:\n%.*s\n%.*s\nQuestion: %s\n",
                   active_file ? active_file->path : "unnamed",
                   outline_buf[0] ? outline_buf : "  (none)\n", (int)doc_bytes,
                   doc_ptr, (int)(app->tool_len > 600u ? 600u : app->tool_len),
                   app->tool_text,
                   (int)(app->messages_len > 400u ? 400u : app->messages_len),
                   app->messages_text, app->ed.query);
  } else {
    (void)snprintf(prompt, sizeof prompt,
                   "File: %s\nAST Outline:\n%s```\n%.*s\n```\nQuestion: %s\n",
                   active_file ? active_file->path : "unnamed",
                   outline_buf[0] ? outline_buf : "  (none)\n", (int)doc_bytes,
                   doc_ptr, app->ed.query);
  }

  turbo_c_job_reset(&app->ed.job, timui_now_ms());

  app->ed.used = true;
  app->ed.len = 0;
  app->ed.text[0] = 0;

  if (app->ed.job.state == TURBO_C_JOB_IDLE) {
    TurboCJobOptions opt = {60000, 100, TURBO_C_OUTPUT_BYTES};
    TurboCResult res = turbo_c_ed_http_start(
        &app->ed.job, app->ed.provider, app->ed.endpoint, app->ed.model,
        app->ed.key_env, prompt, opt, timui_now_ms());
    if (res != TURBO_C_OK) {
      static const char err_msg[] =
          "Failed to start Ed query. Check configuration or opencode.";
      memcpy(app->ed.text, err_msg, sizeof(err_msg));
      app->ed.len = sizeof(err_msg) - 1u;
      sample_log_message_(app, "Ed: failed to start query");
      if (app->run_supported)
        app->dock_bottom = true;
    }
  }
}

static void sample_ed_input_handle_(SampleApp *app, TimuiFrame *frame) {
  const TimuiRoutedEvent *events = NULL;
  size_t count = 0, i;
  TimuiRect pane, box;
  if (timui_frame_events(frame, &events, &count) != TIMUI_OK || !events ||
      !count)
    return;
  pane = app->dock_layout.right.pane;
  box = sample_ed_input_rect_(app, pane, NULL);
  for (i = 0; i < count; ++i) {
    TimuiEvent ev;
    if (events[i].claimed)
      continue;
    ev = events[i].event;
    if (ev.kind == TIMUI_EVENT_MOUSE) {
      if (ev.as.mouse.pressed && !ev.as.mouse.motion) {
        if (box.w > 0 && ev.as.mouse.x >= box.x &&
            ev.as.mouse.x < box.x + box.w && ev.as.mouse.y >= box.y &&
            ev.as.mouse.y < box.y + box.h) {
          (void)timui_frame_event_claim(frame, events[i].token);
          app->ed.used = true;
          app->ed.input_focused = true;
          timui_request_redraw(app->ui);
        } else if (app->ed.input_focused) {
          app->ed.input_focused = false;
          timui_request_redraw(app->ui);
        }
      }
    } else if (app->ed.input_focused && app->dock_right) {
      bool is_alt_a = false;
      bool is_other_hotkey = false;

      if (ev.kind == TIMUI_EVENT_KEY) {
        if (ev.as.key.mods & TIMUI_MOD_ALT) {
          if (ev.as.key.codepoint == 'a' || ev.as.key.codepoint == 'A' ||
              ev.as.key.codepoint == 0x00E5u || ev.as.key.codepoint == 0x00C5u)
            is_alt_a = true;
          else
            is_other_hotkey = true;
        } else if (ev.as.key.codepoint == 0x00E5u ||
                   ev.as.key.codepoint == 0x00C5u) {
          is_alt_a = true;
        } else if (ev.as.key.key >= TIMUI_KEY_F1 &&
                   ev.as.key.key <= TIMUI_KEY_F12) {
          is_other_hotkey = true;
        } else if (sample_ed_is_macos_option_hotkey_(ev.as.key.codepoint)) {
          is_other_hotkey = true;
        }
      } else if (ev.kind == TIMUI_EVENT_TEXT) {
        if (ev.as.text.codepoint == 0x00E5u || ev.as.text.codepoint == 0x00C5u)
          is_alt_a = true;
        else if (sample_ed_is_macos_option_hotkey_(ev.as.text.codepoint))
          is_other_hotkey = true;
      }

      if (is_alt_a) {
        (void)timui_frame_event_claim(frame, events[i].token);
        app->ed.input_focused = true;
        continue;
      }
      if (is_other_hotkey) {
        app->ed.input_focused = false;
        timui_request_redraw(app->ui);
        continue;
      }

      if (ev.kind == TIMUI_EVENT_KEY && ev.as.key.action != TIMUI_KEY_RELEASE) {
        if (ev.as.key.key == TIMUI_KEY_ESCAPE) {
          (void)timui_frame_event_claim(frame, events[i].token);
          app->ed.input_focused = false;
          timui_request_redraw(app->ui);
        } else if (ev.as.key.key == TIMUI_KEY_ENTER ||
                   ev.as.key.codepoint == '\r' || ev.as.key.codepoint == '\n') {
          (void)timui_frame_event_claim(frame, events[i].token);
          if (app->ed.input_len > 0) {
            SampleModel model;
            if (sample_model_(app, &model))
              sample_ed_start_query_(app, &model, app->ed.input,
                                     app->ed.input_len);
            app->ed.input_len = 0;
            app->ed.input[0] = '\0';
            timui_request_redraw(app->ui);
          }
        } else if (ev.as.key.key == TIMUI_KEY_BACKSPACE ||
                   ev.as.key.codepoint == 0x08 || ev.as.key.codepoint == 0x7f) {
          (void)timui_frame_event_claim(frame, events[i].token);
          if (sample_text_backspace_(app->ed.input, &app->ed.input_len))
            timui_request_redraw(app->ui);
        }
      } else if (ev.kind == TIMUI_EVENT_TEXT) {
        if (sample_text_append_cp_(app->ed.input, &app->ed.input_len,
                                   sizeof(app->ed.input),
                                   ev.as.text.codepoint)) {
          (void)timui_frame_event_claim(frame, events[i].token);
          timui_request_redraw(app->ui);
        }
      }
    }
  }
}

static void sample_ed_config_handle_(SampleApp *app, TimuiFrame *frame) {
  const TimuiRoutedEvent *events = NULL;
  size_t count = 0, i;
  SampleModel model;
  TimuiRect card_rect = {0, 0, 0, 0};
  if (!app->ed.config_visible ||
      timui_frame_events(frame, &events, &count) != TIMUI_OK || !events ||
      !count)
    return;
  if (app->workbench && sample_model_(app, &model) &&
      model.value.workspace.window_count > 0)
    card_rect = model.windows[model.value.workspace.window_count - 1u].rect;
  for (i = 0; i < count; ++i) {
    TimuiEvent ev;
    int fld = app->ed.config_field;
    if (fld < 0 || fld > 2)
      fld = 0;
    if (events[i].claimed)
      continue;
    ev = events[i].event;
    if (ev.kind == TIMUI_EVENT_MOUSE) {
      if (ev.as.mouse.pressed && !ev.as.mouse.motion && card_rect.w >= 36 &&
          card_rect.h >= 11) {
        int f_idx;
        int vx = card_rect.x + 3;
        int vw = card_rect.w - 6;
        for (f_idx = 0; f_idx < 3; ++f_idx) {
          int fy = card_rect.y + 2 + f_idx * 2;
          if (ev.as.mouse.y == fy && ev.as.mouse.x >= vx &&
              ev.as.mouse.x < vx + vw) {
            (void)timui_frame_event_claim(frame, events[i].token);
            app->ed.config_field = f_idx;
            timui_request_redraw(app->ui);
            break;
          }
        }
      }
    } else if (ev.kind == TIMUI_EVENT_KEY &&
               ev.as.key.action != TIMUI_KEY_RELEASE) {
      if (ev.as.key.key == TIMUI_KEY_ENTER ||
          ev.as.key.key == TIMUI_KEY_ESCAPE ||
          (ev.as.key.key == TIMUI_KEY_F3 && (ev.as.key.mods & TIMUI_MOD_ALT))) {
        break;
      }
      if (ev.as.key.key == TIMUI_KEY_TAB || ev.as.key.codepoint == '\t') {
        (void)timui_frame_event_claim(frame, events[i].token);
        if (ev.as.key.mods & TIMUI_MOD_SHIFT)
          app->ed.config_field = (fld + 2) % 3;
        else
          app->ed.config_field = (fld + 1) % 3;
        timui_request_redraw(app->ui);
      } else if (ev.as.key.key == TIMUI_KEY_DOWN) {
        (void)timui_frame_event_claim(frame, events[i].token);
        app->ed.config_field = (fld + 1) % 3;
        timui_request_redraw(app->ui);
      } else if (ev.as.key.key == TIMUI_KEY_UP) {
        (void)timui_frame_event_claim(frame, events[i].token);
        app->ed.config_field = (fld + 2) % 3;
        timui_request_redraw(app->ui);
      } else if (ev.as.key.key == TIMUI_KEY_BACKSPACE ||
                 ev.as.key.codepoint == 0x08 || ev.as.key.codepoint == 0x7f) {
        (void)timui_frame_event_claim(frame, events[i].token);
        if (sample_text_backspace_(app->ed.cfg_buf[fld], &app->ed.cfg_len[fld]))
          timui_request_redraw(app->ui);
      } else if ((ev.as.key.mods & TIMUI_MOD_CTRL) &&
                 (ev.as.key.codepoint == 'u' || ev.as.key.codepoint == 'U')) {
        (void)timui_frame_event_claim(frame, events[i].token);
        app->ed.cfg_len[fld] = 0;
        app->ed.cfg_buf[fld][0] = '\0';
        timui_request_redraw(app->ui);
      } else if (ev.as.key.mods & TIMUI_MOD_ALT) {
        if (ev.as.key.codepoint == 'e' || ev.as.key.codepoint == 'E') {
          (void)timui_frame_event_claim(frame, events[i].token);
          app->ed.config_field = 0;
          timui_request_redraw(app->ui);
        } else if (ev.as.key.codepoint == 'a' || ev.as.key.codepoint == 'A') {
          (void)timui_frame_event_claim(frame, events[i].token);
          app->ed.config_field = 1;
          timui_request_redraw(app->ui);
        } else if (ev.as.key.codepoint == 'm' || ev.as.key.codepoint == 'M') {
          (void)timui_frame_event_claim(frame, events[i].token);
          app->ed.config_field = 2;
          timui_request_redraw(app->ui);
        }
      }
    } else if (ev.kind == TIMUI_EVENT_TEXT) {
      (void)timui_frame_event_claim(frame, events[i].token);
      if (sample_text_append_cp_(app->ed.cfg_buf[fld], &app->ed.cfg_len[fld],
                                 sizeof(app->ed.cfg_buf[fld]),
                                 ev.as.text.codepoint))
        timui_request_redraw(app->ui);
    }
  }
}

static void sample_paint_ed_config_(SampleApp *app, TimuiCellBuffer *buffer,
                                    const TimuiBorlandWindowState *mw) {
  /* Multi-field Configure Ed form card (only field values are editable). */
  if (app->ed.config_visible && mw->rect.h >= 11 && mw->rect.w >= 36) {
    static const char *const labels[3] = {
        "Endpoint:", "API Key :", "Model ID:"};
    static const char hint[] =
        "Tab/Up/Down: switch field   Enter: save   cli:<cmd> for CLI";
    TimuiStyle surface_st = {0x000000u, 0xaaaaaau, 0};
    TimuiStyle key_st = {0xffff55u, 0xaaaaaau, TIMUI_ATTR_BOLD};
    TimuiStyle hint_st = {0x000000u, 0xaaaaaau, 0};
    int f_idx;
    int lx = mw->rect.x + 3;
    int vx = mw->rect.x + 14;
    int vw = mw->rect.w - 17;
    if (vw < 8)
      vw = 8;
    timui_draw_fill(buffer,
                    (TimuiRect){mw->rect.x + 2, mw->rect.y + 2, mw->rect.w - 4,
                                mw->rect.h - 6},
                    surface_st);
    for (f_idx = 0; f_idx < 3; ++f_idx) {
      int fy = mw->rect.y + 2 + f_idx * 2;
      bool active = (app->ed.config_field == f_idx);
      TimuiStyle val_st = {0xffffffu, active ? 0x00aaaau : 0x0000aau,
                           active ? TIMUI_ATTR_BOLD : 0};
      const char *val = app->ed.cfg_buf[f_idx];
      size_t vlen = app->ed.cfg_len[f_idx];
      size_t skip = 0;
      if (vlen >= (size_t)vw)
        skip = vlen - (size_t)vw + 1u;
      timui_draw_text(buffer, lx, fy, (TimuiStr){labels[f_idx], 9}, surface_st);
      timui_draw_text(buffer, lx, fy, (TimuiStr){labels[f_idx], 1}, key_st);
      timui_draw_fill(buffer, (TimuiRect){vx, fy, vw, 1}, val_st);
      if (vlen > skip)
        timui_draw_text(buffer, vx, fy, (TimuiStr){val + skip, vlen - skip},
                        val_st);
      if (active) {
        int cx = vx + (int)(vlen - skip);
        if (cx >= vx + vw)
          cx = vx + vw - 1;
        {
          TimuiCell *cc = timui_cells_get(buffer, cx, fy);
          if (cc) {
            cc->fg = 0x000000u;
            cc->bg = 0xffff55u;
          }
        }
      }
    }
    if (mw->rect.w > 20) {
      size_t hlen = sizeof(hint) - 1u;
      if ((int)hlen > mw->rect.w - 6)
        hlen = (size_t)(mw->rect.w - 6);
      timui_draw_text(buffer, lx, mw->rect.y + 7, (TimuiStr){hint, hlen},
                      hint_st);
    }
  }
}

static int sample_ask_ed_open_(SampleApp *app, SampleModel *model,
                               const TimuiBorlandWorkbenchAction *action) {
  TimuiBorlandDockSpec old_spec = sample_dock_spec_(app, app->desktop);
  if (!app->dock_right) {
    app->dock_right = true;
    sample_dock_refit_(app, model, old_spec);
  }
  app->ed.used = true;
  app->ed.input_focused = true;
  model->value.sidebar.focused = false;
  return sample_ack_(app, model, action, true) == TIMUI_BORLAND_OK;
}

static int
sample_configure_ed_open_(SampleApp *app, SampleModel *model,
                          const TimuiBorlandWorkbenchAction *action) {
  const char *src[3] = {app->ed.endpoint, app->ed.key_env, app->ed.model};
  const char *def[3] = {"https://opencode.ai/zen/go/v1/chat/completions",
                        "OPENCODE_API_KEY",
                        "opencode/deepseek-v4.1-flash-free"};
  size_t i;
  for (i = 0; i < 3; ++i) {
    (void)snprintf(app->ed.cfg_buf[i], sizeof app->ed.cfg_buf[i], "%s",
                   src[i][0] ? src[i] : def[i]);
    app->ed.cfg_len[i] = strlen(app->ed.cfg_buf[i]);
  }
  app->ed.config_field = 0;
  if (!sample_dialog_(app, model, action, SAMPLE_SPAN("Configure Ed"), false,
                      (TimuiBorlandSpan){"", 0}, false))
    return 0;
  app->ed.config_visible = true;
  return 1;
}

static int
sample_configure_ed_submit_(SampleApp *app, SampleModel *model,
                            const TimuiBorlandWorkbenchAction *action) {
  if (!app->modal || !app->path_document)
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  sample_remove_modal_(app, model);
  if (sample_ack_(app, model, action, true) != TIMUI_BORLAND_OK)
    return 0;
  if (app->ed.cfg_buf[0][0])
    (void)snprintf(app->ed.endpoint, sizeof app->ed.endpoint, "%s",
                   app->ed.cfg_buf[0]);
  if (app->ed.cfg_buf[1][0])
    (void)snprintf(app->ed.key_env, sizeof app->ed.key_env, "%s",
                   app->ed.cfg_buf[1]);
  if (app->ed.cfg_buf[2][0])
    (void)snprintf(app->ed.model, sizeof app->ed.model, "%s",
                   app->ed.cfg_buf[2]);
  if (!strncmp(app->ed.endpoint, "cli", 3) ||
      !strcmp(app->ed.endpoint, "opencode"))
    (void)snprintf(app->ed.provider, sizeof app->ed.provider, "%s", "opencode");
  else if (strstr(app->ed.endpoint, "opencode.ai") != NULL)
    (void)snprintf(app->ed.provider, sizeof app->ed.provider, "%s",
                   "opencode-go");
  else if (strstr(app->ed.endpoint, "/v1/messages") != NULL &&
           strstr(app->ed.endpoint, "/chat/completions") == NULL)
    (void)snprintf(app->ed.provider, sizeof app->ed.provider, "%s",
                   "anthropic");
  else
    (void)snprintf(app->ed.provider, sizeof app->ed.provider, "%s", "openai");
  if (app->run_supported)
    sample_ed_config_save_(app);
  sample_log_message_(app, "Ed configured");
  sample_close_modal_(app);
  return 1;
}

#endif
