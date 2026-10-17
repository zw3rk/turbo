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
  TimuiBorlandDockSpec old_spec = sample_dock_spec_(app, app->desktop),
                       new_spec;
  TimuiBorlandDockLayout old_layout, new_layout;
  bool old_ok =
      timui_borland_dock_layout(&old_spec, &old_layout) == TIMUI_BORLAND_OK;
  if (command == SAMPLE_DOCK_LEFT)
    app->dock_left = !app->dock_left;
  else if (command == SAMPLE_DOCK_RIGHT) {
    app->dock_right = !app->dock_right;
    if (!app->dock_right)
      app->ed_input_focused = false;
    else if (app->run_supported) {
      app->ed_used = true;
      app->ed_input_focused = true;
    }
  } else
    app->dock_bottom = !app->dock_bottom;
  if (app->run_supported && app->ui)
    timui_full_redraw(app->ui);
  new_spec = sample_dock_spec_(app, app->desktop);
  if (old_ok &&
      timui_borland_dock_layout(&new_spec, &new_layout) == TIMUI_BORLAND_OK &&
      (old_layout.center.x != new_layout.center.x ||
       old_layout.center.y != new_layout.center.y ||
       old_layout.center.w != new_layout.center.w ||
       old_layout.center.h != new_layout.center.h)) {
    size_t i;
    for (i = 0; i < model->value.workspace.window_count; ++i) {
      TimuiBorlandWindowState *w = &model->windows[i];
      if (w->scope_id == 1 && w->rect.x == old_layout.center.x &&
          w->rect.y == old_layout.center.y &&
          w->rect.w == old_layout.center.w &&
          w->rect.h == old_layout.center.h) {
        w->rect = w->restore_rect = new_layout.center;
      }
    }
  }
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
static inline size_t sample_ed_clean_(const char *src, size_t len, char *dst,
                                      size_t cap) {
  char *stripped;
  size_t i = 0, j = 0, result;
  if (!src || !len || !dst || !cap) {
    if (dst && cap)
      dst[0] = 0;
    return 0;
  }
  stripped = (char *)malloc(len + 1u);
  if (!stripped) {
    dst[0] = 0;
    return 0;
  }
  while (i < len) {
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
    stripped[j++] = src[i++];
  }
  stripped[j] = 0;
  {
    const char *body = stripped;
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
    result = borland_sample_printable(body, body_len, dst, cap);
  }
  free(stripped);
  return result;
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
  nlines = sample_ed_wrap_lines_(app->ed_input, app->ed_input_len, inner_w,
                                 starts, lens, 64);
  if (nlines == 0) {
    nlines = 1;
    lens[0] = 0;
  }
  if (app->ed_input_focused && lens[nlines - 1] >= inner_w && nlines < 64)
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
    if ((app->ed_used || app->ed_input_focused || app->run_supported) &&
        pane.h > 1 && pane.w > 2) {
      size_t input_rows = 1;
      TimuiRect box = sample_ed_input_rect_(app, pane, &input_rows);
      int history_bottom = box.h > 0 ? box.y : pane.y + pane.h;
      int history_top = pane.y + 1;
      if (pane.w > 6) {
        char status_buf[160];
        const char *status_str;
        if (app->ed_job.state == TURBO_C_JOB_RUNNING)
          status_str = " [thinking...]";
        else {
          (void)snprintf(status_buf, sizeof status_buf, " [%s]",
                         app->ed_model[0]
                             ? app->ed_model
                             : "opencode/deepseek-v4.1-flash-free");
          status_str = status_buf;
        }
        size_t slen = strlen(status_str);
        size_t sclip =
            sample_dock_utf8_prefix_(status_str, slen, (size_t)(pane.w - 3));
        if (sclip > 0)
          timui_draw_text(cells, pane.x + 3, pane.y,
                          (TimuiStr){status_str, sclip}, title.style);
      }
      if (app->ed_query[0]) {
        char qbuf[sizeof(app->ed_query) + 4];
        int qn = snprintf(qbuf, sizeof qbuf, "> %s", app->ed_query);
        if (qn > 0) {
          size_t qclip =
              sample_dock_utf8_prefix_(qbuf, (size_t)qn, (size_t)(pane.w - 2));
          if (qclip > 0 && history_top < history_bottom)
            timui_draw_text(cells, pane.x + 1, history_top,
                            (TimuiStr){qbuf, qclip}, surface.style);
        }
        ++history_top;
      }
      if (history_bottom > history_top) {
        if (app->ed_len == 0 && app->ed_job.state == TURBO_C_JOB_RUNNING) {
          static const char waiting[] = "Waiting for opencode...";
          size_t wclip = sample_dock_utf8_prefix_(waiting, sizeof(waiting) - 1u,
                                                  (size_t)(pane.w - 2));
          if (wclip > 0)
            timui_draw_text(cells, pane.x + 1, history_top,
                            (TimuiStr){waiting, wclip}, surface.style);
        } else if (app->ed_len > 0) {
          size_t max_rows = (size_t)(history_bottom - history_top);
          size_t max_cols = (size_t)(pane.w - 2);
          size_t starts[1024], lens[1024];
          size_t total = sample_ed_wrap_lines_(app->ed_text, app->ed_len,
                                               max_cols, starts, lens, 1024);
          size_t visible = total > max_rows ? max_rows : total;
          size_t skip = total > max_rows ? total - max_rows : 0;
          size_t r;
          for (r = 0; r < visible; ++r) {
            size_t idx = skip + r;
            if (idx < total && lens[idx] > 0) {
              size_t clip = sample_dock_utf8_prefix_(app->ed_text + starts[idx],
                                                     lens[idx], max_cols);
              if (clip > 0)
                timui_draw_text(cells, pane.x + 1, history_top + (int)r,
                                (TimuiStr){app->ed_text + starts[idx], clip},
                                surface.style);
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
        int bx, by;

        if (app->ed_input_focused) {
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

        timui_draw_text(
            cells, box.x, box.y,
            (TimuiStr){bglyphs->top_left.bytes, bglyphs->top_left.len},
            box_border.style);
        timui_draw_text(
            cells, box.x + box.w - 1, box.y,
            (TimuiStr){bglyphs->top_right.bytes, bglyphs->top_right.len},
            box_border.style);
        timui_draw_text(
            cells, box.x, box.y + box.h - 1,
            (TimuiStr){bglyphs->bottom_left.bytes, bglyphs->bottom_left.len},
            box_border.style);
        timui_draw_text(
            cells, box.x + box.w - 1, box.y + box.h - 1,
            (TimuiStr){bglyphs->bottom_right.bytes, bglyphs->bottom_right.len},
            box_border.style);
        for (bx = box.x + 1; bx < box.x + box.w - 1; ++bx) {
          timui_draw_text(
              cells, bx, box.y,
              (TimuiStr){bglyphs->horizontal.bytes, bglyphs->horizontal.len},
              box_border.style);
          timui_draw_text(
              cells, bx, box.y + box.h - 1,
              (TimuiStr){bglyphs->horizontal.bytes, bglyphs->horizontal.len},
              box_border.style);
        }
        for (by = box.y + 1; by < box.y + box.h - 1; ++by) {
          timui_draw_text(
              cells, box.x, by,
              (TimuiStr){bglyphs->vertical.bytes, bglyphs->vertical.len},
              box_border.style);
          timui_draw_text(
              cells, box.x + box.w - 1, by,
              (TimuiStr){bglyphs->vertical.bytes, bglyphs->vertical.len},
              box_border.style);
        }
        if (box.w > 10) {
          timui_draw_text(cells, box.x + 2, box.y, (TimuiStr){" Ask Ed ", 8},
                          box_border.style);
        }

        timui_draw_fill(
            cells,
            (TimuiRect){box.x + 1, box.y + 1, box.w - 2, (int)input_rows},
            box_text.style);

        in_lines = sample_ed_wrap_lines_(app->ed_input, app->ed_input_len,
                                         inner_w, in_starts, in_lens, 64);
        if (in_lines == 0) {
          in_lines = 1;
          in_starts[0] = 0;
          in_lens[0] = 0;
        }
        if (app->ed_input_focused && in_lens[in_lines - 1] >= inner_w &&
            in_lines < 64) {
          in_starts[in_lines] = app->ed_input_len;
          in_lens[in_lines] = 0;
          ++in_lines;
        }

        if (app->ed_input_len == 0 && !app->ed_input_focused) {
          static const char ph[] = "Ask a question...";
          size_t ph_clip =
              sample_dock_utf8_prefix_(ph, sizeof(ph) - 1u, inner_w);
          if (ph_clip > 0)
            timui_draw_text(cells, box.x + 1, box.y + 1,
                            (TimuiStr){ph, ph_clip}, rule.style);
          app->ed_caret_x = app->ed_caret_y = 0;
        } else {
          size_t skip_in = in_lines > input_rows ? in_lines - input_rows : 0;
          size_t r;
          for (r = 0; r < input_rows; ++r) {
            size_t idx = skip_in + r;
            if (idx < in_lines && in_lens[idx] > 0) {
              size_t clip = sample_dock_utf8_prefix_(
                  app->ed_input + in_starts[idx], in_lens[idx], inner_w);
              if (clip > 0)
                timui_draw_text(
                    cells, box.x + 1, box.y + 1 + (int)r,
                    (TimuiStr){app->ed_input + in_starts[idx], clip},
                    box_text.style);
            }
          }
          if (app->ed_input_focused) {
            size_t last_idx = skip_in + input_rows - 1;
            int col = 0;
            if (last_idx < in_lines) {
              size_t off = in_starts[last_idx];
              size_t end_off = off + in_lens[last_idx];
              while (off < end_off) {
                size_t n = timui_grapheme_next(app->ed_input, end_off, off);
                if (n <= off)
                  break;
                col += timui_grapheme_width(app->ed_input + off, n - off);
                off = n;
              }
            }
            app->ed_caret_x = box.x + 1 + col;
            if (app->ed_caret_x < box.x + 1)
              app->ed_caret_x = box.x + 1;
            if (app->ed_caret_x > box.x + box.w - 2)
              app->ed_caret_x = box.x + box.w - 2;
            app->ed_caret_y = box.y + 1 + (int)(input_rows - 1);
            {
              TimuiStyle caret_style = box_text.style;
              caret_style.attrs ^= TIMUI_ATTR_REVERSE;
              timui_draw_text(cells, app->ed_caret_x, app->ed_caret_y,
                              (TimuiStr){" ", 1}, caret_style);
            }
          } else {
            app->ed_caret_x = app->ed_caret_y = 0;
          }
        }
      } else {
        app->ed_caret_x = app->ed_caret_y = 0;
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
          size_t hlen = strlen(header);
          size_t clip = sample_dock_utf8_prefix_(
              header, hlen, (size_t)(l->bottom.pane.w - 1));
          if (clip > 0)
            timui_draw_text(cells, l->bottom.pane.x + 1, row_y,
                            (TimuiStr){header, clip}, surface.style);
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
#endif
