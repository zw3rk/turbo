/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
 * Dock layout, toggles, chrome, Ed AI assistant, Configure Ed modal, and
 * drop-down IRC/SimpleX console. */
#ifndef TIMUI_BORLAND_SAMPLE_DOCK_H
#define TIMUI_BORLAND_SAMPLE_DOCK_H

enum {
  SAMPLE_DOCK_LEFT_COLUMNS = 20,
  SAMPLE_DOCK_RIGHT_COLUMNS = 30,
  SAMPLE_DOCK_BOTTOM_ROWS = 6
};

#define SAMPLE_ED_DEFAULT_ENDPOINT                                             \
  "https://opencode.ai/zen/go/v1/chat/completions"
#define SAMPLE_ED_DEFAULT_MODEL "opencode/deepseek-v4.1-flash-free"
#define SAMPLE_ED_DEFAULT_KEY_ENV "OPENCODE_API_KEY"

static TimuiBorlandDockSpec sample_dock_spec_(const SampleApp *app,
                                              TimuiRect bounds) {
  TimuiBorlandDockSpec spec;
  memset(&spec, 0, sizeof spec);
  spec.bounds = bounds;
  spec.left = (TimuiBorlandDock){app->dock_left && app->file_count != 0,
                                 SAMPLE_DOCK_LEFT_COLUMNS, false};
  {
    int right_columns = SAMPLE_DOCK_RIGHT_COLUMNS;
    if (app->right_pane == SAMPLE_RIGHT_UPLC && bounds.w > 0) {
      /* The UPLC Inspector splits the desk: about half the root width. */
      right_columns = bounds.w / 2;
      if (right_columns < SAMPLE_DOCK_RIGHT_COLUMNS)
        right_columns = SAMPLE_DOCK_RIGHT_COLUMNS;
    }
    spec.right = (TimuiBorlandDock){app->dock_right, right_columns, true};
  }
  spec.bottom =
      (TimuiBorlandDock){app->dock_bottom, SAMPLE_DOCK_BOTTOM_ROWS, true};
  return spec;
}
static TimuiBorlandDockSpec sample_dock_frame_(SampleApp *app) {
  TimuiBorlandDockSpec spec = sample_dock_spec_(app, app->desktop);
  if (timui_borland_dock_layout(&spec, &app->dock_layout) != TIMUI_BORLAND_OK) {
    memset(&app->dock_layout, 0, sizeof app->dock_layout);
    app->dock_layout.center = app->desktop;
  }
  return spec;
}
/* Desktop minus Right and Bottom docks (used for dialogs and tool windows). */
static TimuiRect sample_window_area_(const SampleApp *app) {
  TimuiRect area = app->desktop;
  const TimuiBorlandDockLayout *l = &app->dock_layout;
  area.w -= l->right.pane.w + l->right.separator.w;
  area.h -= l->bottom.pane.h + l->bottom.separator.h;
  return area;
}
/* Center canvas remaining after all active docks. */
static TimuiRect sample_canvas_(const SampleApp *app) {
  const TimuiRect *c = &app->dock_layout.center;
  return c->w > 0 && c->h > 0 ? *c : app->desktop;
}
static bool
sample_checked_(void *userdata,
                const TimuiBorlandWorkbenchEnabledContext *context) {
  const SampleApp *app = (const SampleApp *)userdata;
  return (context->command_id == SAMPLE_DOCK_LEFT && app->dock_left) ||
         (context->command_id == SAMPLE_DOCK_RIGHT && app->dock_right) ||
         (context->command_id == SAMPLE_DOCK_BOTTOM && app->dock_bottom) ||
         (context->command_id == SAMPLE_CHECK_CHECKED &&
          app->check_mode == SAMPLE_CHECK_CHECKED) ||
         (context->command_id == SAMPLE_CHECK_UNCHECKED &&
          app->check_mode == SAMPLE_CHECK_UNCHECKED) ||
         (context->command_id == SAMPLE_THEME_COBALT &&
          app->theme_id == SAMPLE_THEME_COBALT_ID) ||
         (context->command_id == SAMPLE_THEME_AMBER &&
          app->theme_id == SAMPLE_THEME_AMBER_ID) ||
         (context->command_id == SAMPLE_THEME_EMERALD &&
          app->theme_id == SAMPLE_THEME_EMERALD_ID) ||
         (context->command_id == SAMPLE_CRT_TOGGLE && app->crt) ||
         (context->command_id == SAMPLE_UPLC_INSPECTOR && app->dock_right &&
          app->right_pane == SAMPLE_RIGHT_UPLC);
}
static bool sample_dock_command_(uint64_t command) {
  return command == SAMPLE_DOCK_LEFT || command == SAMPLE_DOCK_RIGHT ||
         command == SAMPLE_DOCK_BOTTOM || command == SAMPLE_UPLC_INSPECTOR;
}
static void sample_dock_refit_(const SampleApp *app, SampleModel *model,
                               TimuiBorlandDockSpec old_spec) {
  TimuiBorlandDockSpec new_spec = sample_dock_spec_(app, app->desktop);
  TimuiBorlandDockLayout old_layout, new_layout;
  size_t i;
  if (timui_borland_dock_layout(&old_spec, &old_layout) != TIMUI_BORLAND_OK ||
      timui_borland_dock_layout(&new_spec, &new_layout) != TIMUI_BORLAND_OK ||
      sample_rect_eq_(old_layout.center, new_layout.center))
    return;
  for (i = 0; i < model->value.workspace.window_count; ++i) {
    TimuiBorlandWindowState *w = &model->windows[i];
    if (w->scope_id == 1 && sample_rect_eq_(w->rect, old_layout.center))
      w->rect = w->restore_rect = new_layout.center;
  }
}
static int sample_dock_toggle_(SampleApp *app, SampleModel *model,
                               const TimuiBorlandWorkbenchAction *action) {
  uint64_t command = action->request.command_id;
  TimuiBorlandDockSpec old_spec = sample_dock_spec_(app, app->desktop);
  if (command == SAMPLE_UPLC_INSPECTOR) {
    if (app->right_pane == SAMPLE_RIGHT_UPLC && app->dock_right) {
      app->dock_right = false;
    } else {
      app->right_pane = SAMPLE_RIGHT_UPLC;
      app->dock_right = true;
      app->ed.input_focused = false;
    }
    if (app->run_supported && app->ui)
      timui_full_redraw(app->ui);
    sample_dock_refit_(app, model, old_spec);
    return sample_ack_(app, model, action, true) == TIMUI_BORLAND_OK;
  }
  if (command == SAMPLE_DOCK_LEFT)
    app->dock_left = !app->dock_left;
  else if (command == SAMPLE_DOCK_RIGHT) {
    app->dock_right = !app->dock_right;
    if (app->dock_right)
      app->right_pane = SAMPLE_RIGHT_ED;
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
static size_t sample_ed_wrap_lines_(const char *text, size_t len,
                                    size_t max_cols, size_t *starts,
                                    size_t *lens, size_t max_lines) {
  size_t count = 0, pos = 0;
  if (!max_cols)
    max_cols = 1;
  while (pos < len && count < max_lines) {
    size_t chunk_len = 0,
           next_line = sample_line_span_(text, len, pos, &chunk_len);
    size_t out_len = chunk_len, next_pos = next_line;
    if (chunk_len > max_cols) {
      size_t line_end = pos + chunk_len;
      size_t take = sample_dock_utf8_prefix_(text + pos, chunk_len, max_cols);
      size_t sp = take ? take : (take = 1);
      while (sp > 0 && text[pos + sp - 1] != ' ')
        --sp;
      if (sp > 0) {
        out_len = sp - 1u;
        while (pos + sp < line_end && text[pos + sp] == ' ')
          ++sp;
        next_pos = pos + sp;
      } else {
        out_len = take;
        next_pos = pos + take;
      }
    }
    if (starts)
      starts[count] = pos;
    if (lens)
      lens[count] = out_len;
    ++count;
    pos = next_pos;
  }
  return count;
}

static size_t sample_utf8_cols_(const char *s, size_t len) {
  size_t off = 0, cols = 0;
  if (!s || !len)
    return 0;
  while (off < len) {
    size_t n = timui_grapheme_next(s, len, off);
    if (n <= off)
      break;
    int w = timui_grapheme_width(s + off, n - off);
    if (w > 0)
      cols += (size_t)w;
    off = n;
  }
  return cols;
}

typedef struct {
  SampleEdRole role;
  const char *text;
  size_t len;
} SampleEdDisplayTurn;

static void sample_ed_push_turn_(SampleApp *app, SampleEdRole role,
                                 const char *text, size_t len) {
  SampleEdTurn *turn;
  if (!app || !text || len == 0)
    return;
  if (app->ed.turn_count >= SAMPLE_ED_TURNS_CAP) {
    memmove(&app->ed.turns[0], &app->ed.turns[1],
            (SAMPLE_ED_TURNS_CAP - 1u) * sizeof(SampleEdTurn));
    app->ed.turn_count = SAMPLE_ED_TURNS_CAP - 1u;
  }
  turn = &app->ed.turns[app->ed.turn_count++];
  turn->role = role;
  turn->len = sample_copy_span_(turn->text, sizeof(turn->text), text, len);
}

static inline void sample_ed_scroll_by_(SampleApp *app, int delta) {
  app->ed.scroll_y += delta;
  if (app->ed.scroll_y > app->ed.max_scroll_y)
    app->ed.scroll_y = app->ed.max_scroll_y;
  if (app->ed.scroll_y < 0)
    app->ed.scroll_y = 0;
}

typedef struct {
  bool in_code_block;
  bool bold;
  bool italic;
  bool code;
} SampleMdState;

/* Draws (when cells != NULL) and measures a single line with light Markdown,
 * highlighting selected columns [sel_c0, sel_c1] and recording plain text. */
static size_t sample_draw_md_line_(TimuiCellBuffer *cells, int x, int y,
                                   const char *s, size_t len, size_t max_cols,
                                   bool ascii, bool line_start,
                                   SampleMdState *md, TimuiStyle base_st,
                                   int sel_c0, int sel_c1, char *out_plain,
                                   size_t out_cap) {
  size_t off = 0, used = 0, p_len = 0;
  bool heading = false;
  if (out_plain && out_cap > 0)
    out_plain[0] = '\0';
  if (!s || max_cols == 0)
    return 0;
  if (line_start)
    md->bold = md->italic = md->code = false;
  if (line_start && len >= 3 && s[0] == '`' && s[1] == '`' && s[2] == '`') {
    md->in_code_block = !md->in_code_block;
    if (cells) {
      const char *rule_str =
          ascii ? "--- code ---"
                : "\342\224\200\342\224\200 code \342\224\200\342\224\200";
      sample_draw_text_clipped_(cells, x, y, rule_str, strlen(rule_str),
                                max_cols,
                                (TimuiStyle){0x00aaaau, base_st.bg, 0});
    }
    return 10 < max_cols ? 10 : max_cols;
  }
  if (!md->in_code_block && line_start) {
    while (off < len && s[off] == '#')
      ++off;
    if (off > 0 && off < len && s[off] == ' ') {
      heading = true;
      ++off;
    } else
      off = 0;
    if (!heading && off + 2 <= len && (s[off] == '-' || s[off] == '*') &&
        s[off + 1] == ' ' && max_cols >= 2) {
      if (cells) {
        TimuiStyle bst =
            (0 >= sel_c0 && 0 <= sel_c1)
                ? (TimuiStyle){0x000000u, 0x55ffffu, TIMUI_ATTR_BOLD}
                : (TimuiStyle){0x00aaaau, base_st.bg, TIMUI_ATTR_BOLD};
        timui_draw_text(
            cells, x, y,
            (TimuiStr){ascii ? "* " : "\342\200\242 ", ascii ? 2u : 4u}, bst);
      }
      if (out_plain && p_len + 2 < out_cap) {
        memcpy(out_plain + p_len, "* ", 3);
        p_len += 2;
      }
      used += 2;
      off += 2;
    }
  }
  while (off < len && used < max_cols) {
    if (!md->in_code_block) {
      if (off + 1 < len && s[off] == '*' && s[off + 1] == '*') {
        md->bold = !md->bold;
        off += 2;
        continue;
      }
      if (s[off] == '`') {
        md->code = !md->code;
        ++off;
        continue;
      }
      if (s[off] == '*' &&
          (md->italic || (off + 1 < len && s[off + 1] != ' '))) {
        md->italic = !md->italic;
        ++off;
        continue;
      }
    }
    size_t n = timui_grapheme_next(s, len, off);
    if (n <= off)
      break;
    int gw = timui_grapheme_width(s + off, n - off);
    if (gw < 0)
      gw = 0;
    if (used + (size_t)gw > max_cols)
      break;
    if (cells) {
      TimuiStyle st = base_st;
      if (md->in_code_block || md->code)
        st = (TimuiStyle){0xffff55u, st.bg, st.attrs | TIMUI_ATTR_BOLD};
      else if (heading)
        st = (TimuiStyle){0x55ffffu, st.bg, st.attrs | TIMUI_ATTR_BOLD};
      else if (md->bold)
        st = (TimuiStyle){0xffffffu, st.bg, st.attrs | TIMUI_ATTR_BOLD};
      else if (md->italic)
        st = (TimuiStyle){0x55ffffu, st.bg, st.attrs | TIMUI_ATTR_ITALIC};
      if ((int)used >= sel_c0 && (int)used <= sel_c1) {
        st.fg = 0x000000u;
        st.bg = 0x55ffffu;
      }
      timui_draw_text(cells, x + (int)used, y, (TimuiStr){s + off, n - off},
                      st);
    }
    if (out_plain && p_len + (n - off) < out_cap) {
      memcpy(out_plain + p_len, s + off, n - off);
      p_len += (n - off);
      out_plain[p_len] = '\0';
    }
    used += (size_t)gw;
    off = n;
  }
  return used;
}

static size_t sample_md_cols_(const char *s, size_t len, bool ascii) {
  SampleMdState md = {false, false, false, false};
  return sample_draw_md_line_(NULL, 0, 0, s, len, SIZE_MAX, ascii, true, &md,
                              (TimuiStyle){0, 0, 0}, -1, -2, NULL, 0);
}

static inline void sample_ed_norm_sel_(const SampleApp *app, int *sx0, int *sy0,
                                       int *sx1, int *sy1) {
  *sx0 = app->ed.sel_start_x;
  *sy0 = app->ed.sel_start_y;
  *sx1 = app->ed.sel_end_x;
  *sy1 = app->ed.sel_end_y;
  if (*sy0 > *sy1 || (*sy0 == *sy1 && *sx0 > *sx1)) {
    int tx = *sx0, ty = *sy0;
    *sx0 = *sx1;
    *sy0 = *sy1;
    *sx1 = tx;
    *sy1 = ty;
  }
}

static inline void sample_draw_dock_btn_(TimuiCellBuffer *cells, int x, int y,
                                         bool is_left, bool ascii,
                                         TimuiStyle base) {
  if (ascii) {
    timui_draw_text(cells, x, y, (TimuiStr){is_left ? "[<-]" : "[->]", 4},
                    base);
  } else {
    TimuiStyle ast = {0x00aaaau, base.bg, TIMUI_ATTR_BOLD};
    timui_draw_text(
        cells, x, y,
        (TimuiStr){is_left ? "[\342\206\220]" : "[\342\206\222]", 5}, base);
    timui_draw_text(cells, x + 1, y,
                    (TimuiStr){is_left ? "\342\206\220" : "\342\206\222", 3},
                    ast);
  }
}

static inline void sample_draw_caret_(TimuiCellBuffer *cells, int x, int y,
                                      const char *text, size_t len, size_t cur,
                                      TimuiStyle style) {
  if (cur < len) {
    size_t next = timui_grapheme_next(text, len, cur);
    timui_draw_text(cells, x, y, (TimuiStr){text + cur, next - cur}, style);
  } else {
    timui_draw_text(cells, x, y, (TimuiStr){" ", 1}, style);
  }
}

static void sample_draw_scrolled_input_(TimuiCellBuffer *cells, int x, int y,
                                        int w, const char *text, size_t len,
                                        size_t cur, TimuiStyle text_st,
                                        bool draw_caret, TimuiStyle caret_st) {
  size_t cur_col, skip_cols, skip, win_col;
  if (w <= 0)
    return;
  if (cur > len)
    cur = len;
  cur_col = sample_utf8_cols_(text, cur);
  skip_cols = cur_col >= (size_t)w ? cur_col - (size_t)w + 1u : 0u;
  /* skip_cols counts display columns; the window offset must be bytes. Walk
   * graphemes to the first one starting at or past that column so the slice
   * never begins mid-codepoint (which would render U+FFFD), and keep the
   * boundary column for the caret so text and caret stay aligned. */
  skip = 0;
  win_col = 0;
  while (skip < len && win_col < skip_cols) {
    size_t n = timui_grapheme_next(text, len, skip);
    int gw;
    if (n <= skip)
      break;
    gw = timui_grapheme_width(text + skip, n - skip);
    win_col += gw > 0 ? (size_t)gw : 0u;
    skip = n;
  }
  if (len > skip)
    sample_draw_text_clipped_(cells, x, y, text + skip, len - skip, (size_t)w,
                              text_st);
  if (draw_caret) {
    int cx = x + (int)(cur_col - win_col);
    if (cx >= x + w)
      cx = x + w - 1;
    sample_draw_caret_(cells, cx, y, text, len, cur, caret_st);
  }
}

/* Draws a single row `ry` of a rounded Unicode box `r` if `ry` is within
 * `[clip_top, clip_bot)`. Uses `╭ ╮ ╰ ╯ ─ │` (`. - ' |` in --ascii). */
static void sample_draw_rounded_box_row_(TimuiCellBuffer *cells, TimuiRect r,
                                         int ry, int clip_top, int clip_bot,
                                         bool ascii, TimuiStyle bdr_st,
                                         TimuiStyle fill_st) {
  size_t clen = ascii ? 1u : 3u;
  if (ry < clip_top || ry >= clip_bot || r.w < 2 || r.h < 2)
    return;
  if (ry == r.y || ry == r.y + r.h - 1) {
    bool top = (ry == r.y);
    const char *lc =
        ascii ? (top ? "." : "'") : (top ? "\342\225\255" : "\342\225\260");
    const char *rc =
        ascii ? (top ? "." : "'") : (top ? "\342\225\256" : "\342\225\257");
    const char *hz = ascii ? "-" : "\342\224\200";
    timui_draw_text(cells, r.x, ry, (TimuiStr){lc, clen}, bdr_st);
    for (int ix = r.x + 1; ix < r.x + r.w - 1; ++ix)
      timui_draw_text(cells, ix, ry, (TimuiStr){hz, clen}, bdr_st);
    timui_draw_text(cells, r.x + r.w - 1, ry, (TimuiStr){rc, clen}, bdr_st);
  } else {
    const char *vt = ascii ? "|" : "\342\224\202";
    timui_draw_fill(cells, (TimuiRect){r.x + 1, ry, r.w - 2, 1}, fill_st);
    timui_draw_text(cells, r.x, ry, (TimuiStr){vt, clen}, bdr_st);
    timui_draw_text(cells, r.x + r.w - 1, ry, (TimuiStr){vt, clen}, bdr_st);
  }
}

static TimuiRect sample_ed_input_rect_(const SampleApp *app, TimuiRect pane,
                                       size_t *starts, size_t *lens,
                                       size_t max_lines, size_t *out_lines,
                                       size_t *out_text_rows) {
  size_t local_starts[64], local_lens[64], limit, nlines, max_rows, text_rows;
  if (out_text_rows)
    *out_text_rows = 0;
  if (out_lines)
    *out_lines = 0;
  if (pane.w < 8 || pane.h < 5)
    return (TimuiRect){0, 0, 0, 0};
  if (!starts || !lens || max_lines == 0) {
    starts = local_starts;
    lens = local_lens;
    max_lines = 64;
  }
  limit = (size_t)(pane.w - 4);
  nlines = sample_ed_wrap_lines_(app->ed.input, app->ed.input_len, limit,
                                 starts, lens, max_lines);
  if (nlines == 0) {
    starts[0] = lens[0] = 0;
    nlines = 1;
  }
  if (app->ed.input_focused && lens[nlines - 1] >= limit &&
      nlines < max_lines) {
    starts[nlines] = app->ed.input_len;
    lens[nlines++] = 0;
  }
  if (out_lines)
    *out_lines = nlines;
  max_rows = (size_t)((pane.h - 3) / 2);
  max_rows = max_rows < 1 ? 1 : (max_rows > 6 ? 6 : max_rows);
  text_rows = nlines > max_rows ? max_rows : nlines;
  if (out_text_rows)
    *out_text_rows = text_rows;
  return (TimuiRect){pane.x, pane.y + pane.h - ((int)text_rows + 2), pane.w,
                     (int)text_rows + 2};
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
    size_t line_len = 0;
    size_t next_pos = sample_line_span_(text, text_len, start_pos, &line_len);
    sample_draw_text_clipped_(cells, pane.x + 1, *row_y, text + start_pos,
                              line_len, (size_t)(pane.w - 1), style);
    ++(*row_y);
    start_pos = next_pos;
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

/* UPLC Inspector body rows: title + header + footer are reserved. */
static int sample_uplc_body_rows_(TimuiRect pane) {
  return pane.h > 3 ? pane.h - 3 : 0;
}

static void sample_uplc_draw_span_(TimuiCellBuffer *cells, int x, int y,
                                   const char *text, size_t len, size_t max_w,
                                   TimuiStyle kw, TimuiStyle ty, TimuiStyle str,
                                   TimuiStyle num, TimuiStyle plain) {
  size_t off = 0, budget = max_w;
  int cx = x;
  while (off < len && budget > 0) {
    TimuiStyle style = plain;
    size_t end = off + 1u;
    unsigned char c = (unsigned char)text[off];
    if (c == '"') {
      style = str;
      end = off + 1u;
      while (end < len) {
        if (text[end] == '\\' && end + 1u < len)
          end += 2u;
        else if (text[end] == '"') {
          ++end;
          break;
        } else
          ++end;
      }
    } else if (c == '#' && off + 1u < len &&
               ((text[off + 1u] >= '0' && text[off + 1u] <= '9') ||
                (text[off + 1u] >= 'a' && text[off + 1u] <= 'f') ||
                (text[off + 1u] >= 'A' && text[off + 1u] <= 'F'))) {
      style = str;
      end = off + 1u;
      while (end < len && ((text[end] >= '0' && text[end] <= '9') ||
                           (text[end] >= 'a' && text[end] <= 'f') ||
                           (text[end] >= 'A' && text[end] <= 'F')))
        ++end;
    } else if ((c >= '0' && c <= '9') ||
               (c == '-' && off + 1u < len && text[off + 1u] >= '0' &&
                text[off + 1u] <= '9')) {
      style = num;
      end = off + 1u;
      if (c == '-')
        ++end;
      while (end < len &&
             ((text[end] >= '0' && text[end] <= '9') ||
              (text[end] >= 'a' && text[end] <= 'f') ||
              (text[end] >= 'A' && text[end] <= 'F') || text[end] == '.' ||
              text[end] == 'x' || text[end] == 'X'))
        ++end;
    } else if (sample_intel_is_ident_start_((char)c)) {
      end = sample_scan_ident_(text, len, off, sample_intel_is_ident_char_);
      if (sample_kw_match_(text + off, end - off, sample_uplc_keywords_,
                           sizeof sample_uplc_keywords_ /
                               sizeof sample_uplc_keywords_[0]))
        style = kw;
      else if (sample_kw_match_(text + off, end - off, sample_uplc_types_,
                                sizeof sample_uplc_types_ /
                                    sizeof sample_uplc_types_[0]))
        style = ty;
    }
    if (end > len)
      end = len;
    sample_draw_text_clipped_(cells, cx, y, text + off, end - off, budget,
                              style);
    if (end - off >= budget)
      break;
    budget -= end - off;
    cx += (int)(end - off);
    off = end;
  }
}

/* UPLC Inspector pane (§10): metrics header (same source as the status
 * right slot), highlighted term body with the caret-synced row marked in
 * the selection slot, and the `.uplc.map` statistics footer. */
static void sample_uplc_paint_(SampleApp *app, TimuiCellBuffer *cells,
                               TimuiRect pane, TimuiResolvedStyle surface,
                               TimuiResolvedStyle title) {
  SampleUplcView *view = &app->uplc_view;
  TimuiResolvedStyle kw = surface, ty = surface, str = surface, num = surface,
                     sel = surface;
  int rows = sample_uplc_body_rows_(pane), r = 0, mapped = 0, hn, i;
  int body_y = pane.y + 2;
  char header[192];
  const char *check_text =
      app->check_mode == SAMPLE_CHECK_UNCHECKED ? "[--unchecked]" : "[Checked]";
  const char *stale_part =
      view->text && view->stale ? "  stale: F9 to rebuild" : "";
  (void)timui_borland_part_style(&app->context, &app->style,
                                 TIMUI_BORLAND_PART_SYNTAX_KEYWORD, 0, NULL,
                                 NULL, NULL, &kw);
  (void)timui_borland_part_style(&app->context, &app->style,
                                 TIMUI_BORLAND_PART_TITLE_ACTIVE, 0, NULL, NULL,
                                 NULL, &ty);
  (void)timui_borland_part_style(&app->context, &app->style,
                                 TIMUI_BORLAND_PART_SYNTAX_STRING, 0, NULL,
                                 NULL, NULL, &str);
  (void)timui_borland_part_style(&app->context, &app->style,
                                 TIMUI_BORLAND_PART_SYNTAX_PREPROC, 0, NULL,
                                 NULL, NULL, &num);
  (void)timui_borland_part_style(&app->context, &app->style,
                                 TIMUI_BORLAND_PART_SELECTION, 0, NULL, NULL,
                                 NULL, &sel);
  if (pane.w >= 10)
    sample_draw_dock_btn_(cells, pane.x + pane.w - (app->args.ascii ? 5 : 4),
                          pane.y, false, app->args.ascii, title.style);
  if (pane.h > 2 && pane.w > 3) {
    if (app->metrics.valid) {
      const char *tilde = app->metrics.estimate ? "~" : "";
      hn = snprintf(header, sizeof header,
                    "Flat %s%lu B  CPU %s%llu  Mem %s%llu  %s%s", tilde,
                    app->metrics.flat_bytes, tilde, app->metrics.cpu, tilde,
                    app->metrics.mem, check_text, stale_part);
    } else {
      hn = snprintf(header, sizeof header, "Flat -  CPU -  Mem -  %s%s",
                    check_text, stale_part);
    }
    if (hn > 0)
      sample_draw_text_clipped_(cells, pane.x + 1, pane.y + 1, header,
                                (size_t)hn < sizeof header ? (size_t)hn
                                                           : sizeof header - 1u,
                                (size_t)(pane.w - 1), surface.style);
  }
  if (rows > 0 && pane.w > 3) {
    if (!view->text || !view->len) {
      static const char kNone[] = "(no UPLC yet; F9 Make)";
      sample_draw_text_clipped_(cells, pane.x + 1, body_y, kNone,
                                sizeof kNone - 1u, (size_t)(pane.w - 1),
                                surface.style);
    } else {
      size_t pos = 0;
      int row = 0;
      if (view->scroll < 0)
        view->scroll = 0;
      if (view->scroll > view->lines)
        view->scroll = view->lines;
      while (pos < view->len && r < rows) {
        size_t ls = pos, le = pos;
        bool highlighted;
        while (le < view->len && view->text[le] != '\n')
          ++le;
        if (row >= view->scroll) {
          highlighted =
              row == view->sync_row ||
              (view->sync_source >= 0 && view->u2s && row < view->lines &&
               view->u2s[row] == view->sync_source);
          if (highlighted) {
            TimuiStyle kw_h = kw.style, ty_h = ty.style, str_h = str.style,
                       num_h = num.style;
            kw_h.bg = sel.style.bg;
            ty_h.bg = sel.style.bg;
            str_h.bg = sel.style.bg;
            num_h.bg = sel.style.bg;
            timui_draw_fill(cells, TIMUI_RECT(pane.x, body_y + r, pane.w, 1),
                            sel.style);
            sample_uplc_draw_span_(
                cells, pane.x + 1, body_y + r, view->text + ls, le - ls,
                (size_t)(pane.w - 1), kw_h, ty_h, str_h, num_h, sel.style);
          } else {
            sample_uplc_draw_span_(cells, pane.x + 1, body_y + r,
                                   view->text + ls, le - ls,
                                   (size_t)(pane.w - 1), kw.style, ty.style,
                                   str.style, num.style, surface.style);
          }
          ++r;
        }
        ++row;
        pos = le < view->len ? le + 1u : le;
      }
    }
  }
  for (i = 0; view->u2s && i < view->lines; ++i)
    if (view->u2s[i] >= 0)
      ++mapped;
  if (pane.h > 2 && pane.w > 3) {
    char footer[128];
    int fn = view->text ? snprintf(footer, sizeof footer,
                                   ".uplc.map: %d lines, %d mapped",
                                   view->lines, mapped)
                        : snprintf(footer, sizeof footer, ".uplc.map: (none)");
    if (fn > 0)
      sample_draw_text_clipped_(cells, pane.x + 1, pane.y + pane.h - 1, footer,
                                (size_t)fn < sizeof footer ? (size_t)fn
                                                           : sizeof footer - 1u,
                                (size_t)(pane.w - 1), surface.style);
  }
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
    if (app->right_pane == SAMPLE_RIGHT_UPLC)
      timui_draw_text(cells, pane.x + 1, pane.y,
                      (TimuiStr){"UPLC Inspector", 14}, title.style);
    else
      timui_draw_text(cells, pane.x + 1, pane.y, (TimuiStr){"Ed", 2},
                      title.style);
    sample_dock_glyphs_(cells, l->right.separator, &glyphs->vertical,
                        rule.style);
    if (app->right_pane == SAMPLE_RIGHT_UPLC) {
      sample_uplc_paint_(app, cells, pane, surface, title);
    } else if ((app->ed.used || app->ed.input_focused || app->run_supported ||
                app->tty_session) &&
               pane.h > 1 && pane.w > 2) {
      size_t input_rows = 1, in_starts[64], in_lens[64], in_lines = 0;
      TimuiRect box = sample_ed_input_rect_(app, pane, in_starts, in_lens, 64,
                                            &in_lines, &input_rows);
      int chat_top = pane.y + 1,
          chat_bot = box.h > 0 ? box.y : (pane.y + pane.h);
      if (pane.w > 6) {
        char status_buf[160];
        const char *status_str;
        size_t max_status =
            pane.w > 11 ? (size_t)(pane.w - 8) : (size_t)(pane.w - 3);
        if (app->ed.job.state == TURBO_C_JOB_RUNNING)
          status_str = " [thinking...]";
        else {
          (void)snprintf(status_buf, sizeof status_buf, " [%s]",
                         app->ed.model[0] ? app->ed.model
                                          : SAMPLE_ED_DEFAULT_MODEL);
          status_str = status_buf;
        }
        size_t slen = strlen(status_str);
        sample_draw_text_clipped_(cells, pane.x + 3, pane.y, status_str, slen,
                                  max_status, title.style);
      }
      if (pane.w >= 10)
        sample_draw_dock_btn_(cells,
                              pane.x + pane.w - (app->args.ascii ? 5 : 4),
                              pane.y, false, app->args.ascii, title.style);
      SampleEdDisplayTurn disp_turns[32];
      size_t disp_count = 0;
      for (size_t t = 0; t < app->ed.turn_count && disp_count < 31; ++t)
        disp_turns[disp_count++] = (SampleEdDisplayTurn){
            app->ed.turns[t].role, app->ed.turns[t].text, app->ed.turns[t].len};
      if (app->ed.job.state == TURBO_C_JOB_RUNNING) {
        const char *ptext = app->ed.len > 0 ? app->ed.text : "Thinking...";
        disp_turns[disp_count++] = (SampleEdDisplayTurn){
            SAMPLE_ED_ROLE_ASSISTANT, ptext, strlen(ptext)};
      }
      if (pane.w >= 10 && chat_bot > chat_top && disp_count > 0) {
        int av_cols = app->args.ascii ? 2 : 3;
        bool bordered = app->ed.show_borders;
        int max_in_w = pane.w - av_cols - (bordered ? 6 : 2);
        int chat_h = chat_bot - chat_top;
        int turn_y[32], turn_h[32];
        int total_rows = 0, latest_user_y = 0, sx0, sy0, sx1, sy1;
        size_t i;
        sample_ed_norm_sel_(app, &sx0, &sy0, &sx1, &sy1);
        app->ed.chat_row_top = chat_top;
        app->ed.chat_row_count = chat_h > 128 ? 128 : (chat_h > 0 ? chat_h : 0);
        for (int r = 0; r < app->ed.chat_row_count; ++r) {
          app->ed.chat_rows[r][0] = '\0';
          app->ed.chat_row_x[r] = pane.x + 1 + av_cols;
        }
        if (max_in_w < 4)
          max_in_w = 4;
        for (i = 0; i < disp_count; ++i) {
          size_t nlines =
              sample_ed_wrap_lines_(disp_turns[i].text, disp_turns[i].len,
                                    (size_t)max_in_w, NULL, NULL, 256);
          if (nlines == 0)
            nlines = 1;
          turn_y[i] = total_rows;
          turn_h[i] = (int)nlines + (bordered ? 2 : 0);
          if (disp_turns[i].role == SAMPLE_ED_ROLE_USER)
            latest_user_y = turn_y[i];
          total_rows += turn_h[i] + (bordered ? 0 : 1);
        }
        app->ed.max_scroll_y = total_rows > chat_h ? total_rows - chat_h : 0;
        if (app->ed.scroll_to_latest) {
          app->ed.scroll_y = app->ed.max_scroll_y < latest_user_y
                                 ? app->ed.max_scroll_y
                                 : latest_user_y;
          app->ed.scroll_to_latest = false;
        }
        sample_ed_scroll_by_(app, 0);

        for (i = 0; i < disp_count; ++i) {
          const char *t_ptr = disp_turns[i].text;
          size_t t_len = disp_turns[i].len;
          bool is_user = (disp_turns[i].role == SAMPLE_ED_ROLE_USER);
          int v_by = chat_top + turn_y[i] - app->ed.scroll_y;
          int bh = turn_h[i];
          if (v_by + bh <= chat_top || v_by >= chat_bot)
            continue;
          size_t starts[256], lens[256];
          size_t nlines = sample_ed_wrap_lines_(t_ptr, t_len, (size_t)max_in_w,
                                                starts, lens, 256);
          if (nlines == 0) {
            starts[0] = lens[0] = 0;
            nlines = 1;
          }
          size_t max_lw = 2, k;
          for (k = 0; k < nlines; ++k) {
            size_t lw =
                sample_md_cols_(t_ptr + starts[k], lens[k], app->args.ascii);
            if (lw > max_lw)
              max_lw = lw;
          }
          if (max_lw > (size_t)max_in_w)
            max_lw = (size_t)max_in_w;

          TimuiStyle bdr_st =
              is_user ? (TimuiStyle){0x55ffffu, surface.style.bg, 0}
                      : (TimuiStyle){0xaaaaaau, surface.style.bg, 0};
          TimuiStyle txt_st =
              is_user
                  ? (TimuiStyle){0x55ffffu, surface.style.bg, TIMUI_ATTR_BOLD}
                  : surface.style;
          const char *av = app->args.ascii ? (is_user ? "@" : "*")
                                           : (is_user ? "\360\237\221\244"
                                                      : "\360\237\244\226");
          size_t av_len = app->args.ascii ? 1u : 4u;
          SampleMdState md = {false, false, false, false};
          int bw = (int)max_lw + 4;
          int bx = (bordered && is_user) ? (pane.x + pane.w - 1 - av_cols - bw)
                                         : (pane.x + 1 + av_cols);
          if (bx < pane.x + 1)
            bx = pane.x + 1;
          int tx = bordered ? (bx + 2) : (pane.x + 1 + av_cols);
          size_t line_w = bordered ? max_lw : (size_t)max_in_w;
          TimuiRect brect = {bx, v_by, bw, bh};
          if (bordered)
            sample_draw_rounded_box_row_(cells, brect, v_by, chat_top, chat_bot,
                                         app->args.ascii, bdr_st, txt_st);
          for (k = 0; k < nlines; ++k) {
            int ry = v_by + (bordered ? 1 : 0) + (int)k;
            bool line_start =
                (k == 0 || (starts[k] > 0 && t_ptr[starts[k] - 1] == '\n'));
            if (bordered)
              sample_draw_rounded_box_row_(cells, brect, ry, chat_top, chat_bot,
                                           app->args.ascii, bdr_st, txt_st);
            if (ry >= chat_top && ry < chat_bot && lens[k] > 0) {
              int r_idx = ry - chat_top;
              int c0 = -1, c1 = -2;
              if (app->ed.sel_active && ry >= sy0 && ry <= sy1) {
                c0 = (ry == sy0) ? (sx0 - tx) : 0;
                c1 = (ry == sy1) ? (sx1 - tx) : (int)line_w;
              }
              if (r_idx >= 0 && r_idx < 128)
                app->ed.chat_row_x[r_idx] = tx;
              (void)sample_draw_md_line_(
                  cells, tx, ry, t_ptr + starts[k], lens[k], line_w,
                  app->args.ascii, line_start, &md, txt_st, c0, c1,
                  (r_idx >= 0 && r_idx < 128) ? app->ed.chat_rows[r_idx] : NULL,
                  256);
            }
          }
          if (bordered)
            sample_draw_rounded_box_row_(cells, brect, v_by + bh - 1, chat_top,
                                         chat_bot, app->args.ascii, bdr_st,
                                         txt_st);
          int av_y = v_by + (bordered ? 1 : 0);
          if (av_y >= chat_top && av_y < chat_bot) {
            int av_x = (bordered && is_user) ? (bx + bw + 1) : (pane.x + 1);
            timui_draw_text(cells, av_x, av_y, (TimuiStr){av, av_len}, bdr_st);
          }
        }
        if (app->ed.max_scroll_y > 0 && chat_h >= 2) {
          int sb_x = pane.x + pane.w - 1;
          int thumb_off =
              (app->ed.scroll_y * (chat_h - 1)) / app->ed.max_scroll_y;
          for (int sy = 0; sy < chat_h; ++sy) {
            bool is_thumb = (sy == thumb_off);
            const char *sg = app->args.ascii
                                 ? (is_thumb ? "#" : "|")
                                 : (is_thumb ? "\342\226\210" : "\342\224\202");
            TimuiStyle sst = is_thumb
                                 ? (TimuiStyle){0x55ffffu, surface.style.bg, 0}
                                 : rule.style;
            timui_draw_text(cells, sb_x, chat_top + sy,
                            (TimuiStr){sg, strlen(sg)}, sst);
          }
        }
      }
      if (box.w >= 6 && box.h >= 3) {
        size_t inner_w = box.w > 4 ? (size_t)(box.w - 4) : 1u;
        TimuiStyle bdr_st =
            app->ed.input_focused
                ? (TimuiStyle){0x55ffffu, surface.style.bg, TIMUI_ATTR_BOLD}
                : (TimuiStyle){0x00aaaau, surface.style.bg, 0};
        TimuiStyle txt_st = app->ed.input_focused
                                ? (TimuiStyle){0xffffffu, surface.style.bg, 0}
                                : surface.style;
        size_t skip_in = in_lines > input_rows ? in_lines - input_rows : 0;
        for (int ry = box.y; ry < box.y + box.h; ++ry)
          sample_draw_rounded_box_row_(cells, box, ry, pane.y + 1,
                                       pane.y + pane.h, app->args.ascii, bdr_st,
                                       txt_st);
        for (size_t r = 0; r < input_rows; ++r) {
          int ty = box.y + 1 + (int)r;
          if (app->ed.input_len == 0 && r == 0) {
            static const char ph[] = "Ask Ed...";
            int ph_off = app->ed.input_focused ? 1 : 0;
            if (inner_w > (size_t)ph_off)
              sample_draw_text_clipped_(cells, box.x + 2 + ph_off, ty, ph,
                                        sizeof(ph) - 1u,
                                        inner_w - (size_t)ph_off, bdr_st);
          } else {
            size_t idx = skip_in + r;
            if (idx < in_lines && in_lens[idx] > 0)
              sample_draw_text_clipped_(cells, box.x + 2, ty,
                                        app->ed.input + in_starts[idx],
                                        in_lens[idx], inner_w, txt_st);
          }
        }
        if (app->ed.input_focused) {
          size_t cur = app->ed.input_cursor, cur_line = 0;
          if (cur > app->ed.input_len)
            cur = app->ed.input_len;
          while (cur_line + 1 < in_lines && in_starts[cur_line + 1] <= cur)
            cur_line++;
          int col = (int)sample_utf8_cols_(app->ed.input + in_starts[cur_line],
                                           cur - in_starts[cur_line]);
          int r_idx = (int)cur_line - (int)skip_in;
          if (r_idx >= 0 && r_idx < (int)input_rows) {
            int caret_x = box.x + 2 + col, caret_y = box.y + 1 + r_idx;
            if (caret_x < box.x + 2)
              caret_x = box.x + 2;
            if (caret_x > box.x + 1 + (int)inner_w)
              caret_x = box.x + 1 + (int)inner_w;
            sample_draw_caret_(
                cells, caret_x, caret_y, app->ed.input, app->ed.input_len, cur,
                (TimuiStyle){0x000000u, 0x55ffffu, TIMUI_ATTR_BOLD});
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
            l->bottom.pane.w > 1)
          sample_draw_text_clipped_(
              cells, l->bottom.pane.x + 1, row_y, header, strlen(header),
              (size_t)(l->bottom.pane.w - 1), surface.style);
        ++row_y;
      }
      if (row_y < l->bottom.pane.y + l->bottom.pane.h && l->bottom.pane.w > 1 &&
          (app->tool_len > 0 || app->messages_len > 0)) {
        size_t max_lines =
            (size_t)(l->bottom.pane.y + l->bottom.pane.h - row_y);
        size_t msg_lines =
            sample_dock_count_lines_(app->messages_text, app->messages_len);
        size_t tool_lines =
            sample_dock_count_lines_(app->tool_text, app->tool_len);
        if (app->tool_len > 0) {
          size_t reserve_msg = (msg_lines > 0 && max_lines > 2) ? 1u : 0u;
          size_t tool_budget = max_lines - reserve_msg;
          if (tool_budget > tool_lines)
            tool_budget = tool_lines;
          if (tool_budget > 0)
            sample_dock_draw_tail_(cells, l->bottom.pane, &row_y,
                                   app->tool_text, app->tool_len, tool_budget,
                                   surface.style);
        }
        if (app->messages_len > 0 &&
            row_y < l->bottom.pane.y + l->bottom.pane.h)
          sample_dock_draw_tail_(
              cells, l->bottom.pane, &row_y, app->messages_text,
              app->messages_len,
              (size_t)(l->bottom.pane.y + l->bottom.pane.h - row_y),
              surface.style);
      }
    }
  }
  return 1;
}

/* Colour schemes (§9): every scheme starts from timui_borland_theme();
 * Amber and Emerald override the slots below. The generated Borland header
 * is never edited. */
static const char *sample_theme_name_(int theme_id) {
  if (theme_id == SAMPLE_THEME_AMBER_ID)
    return "amber";
  if (theme_id == SAMPLE_THEME_EMERALD_ID)
    return "emerald";
  return "cobalt";
}

static void sample_theme_slot_(TimuiTheme *theme, TimuiStyleSlot slot,
                               uint32_t fg, uint32_t bg) {
  theme->slots[slot].fg = fg;
  theme->slots[slot].bg = bg;
}

static TimuiTheme sample_theme_build_(int theme_id) {
  TimuiTheme theme = timui_borland_theme();
  uint32_t desk, window_bg, text, dim, frame, menu_fg, menu_bg, keyword, sel_fg,
      sel_bg, err_bg;
  int i;
  if (theme_id == SAMPLE_THEME_AMBER_ID) {
    desk = 0x0b0601u;
    window_bg = 0x120a02u;
    text = 0xffb000u;
    dim = 0x8a6420u;
    frame = 0xffcc66u;
    menu_fg = 0x140b00u;
    menu_bg = 0xffb000u;
    keyword = 0xffe08au;
    sel_fg = 0xffe08au;
    sel_bg = 0x5a3a00u;
    err_bg = 0x7a2a00u;
  } else if (theme_id == SAMPLE_THEME_EMERALD_ID) {
    desk = 0x020b06u;
    window_bg = 0x03110au;
    text = 0x41ff8au;
    dim = 0x2f8a55u;
    frame = 0x9dffc0u;
    menu_fg = 0x02140au;
    menu_bg = 0x41ff8au;
    keyword = 0xd8ffe6u;
    sel_fg = 0xd8ffe6u;
    sel_bg = 0x0f4a2au;
    err_bg = 0x5a1a1au;
  } else {
    return theme;
  }
  for (i = 0; i < TIMUI_SLOT_COUNT; ++i)
    theme.slots[i].bg = desk;
  sample_theme_slot_(&theme, TIMUI_SLOT_TEXT, text, desk);
  sample_theme_slot_(&theme, TIMUI_SLOT_TEXT_DIM, dim, desk);
  sample_theme_slot_(&theme, TIMUI_SLOT_PANEL, text, window_bg);
  sample_theme_slot_(&theme, TIMUI_SLOT_PANEL_TITLE, frame, window_bg);
  sample_theme_slot_(&theme, TIMUI_SLOT_BORDER, frame, desk);
  sample_theme_slot_(&theme, TIMUI_SLOT_BUTTON, menu_fg, menu_bg);
  sample_theme_slot_(&theme, TIMUI_SLOT_BUTTON_HOVERED, menu_fg, menu_bg);
  sample_theme_slot_(&theme, TIMUI_SLOT_BUTTON_FOCUSED, 0x000000u, frame);
  sample_theme_slot_(&theme, TIMUI_SLOT_BUTTON_ACTIVE, text, sel_bg);
  sample_theme_slot_(&theme, TIMUI_SLOT_INPUT, text, window_bg);
  sample_theme_slot_(&theme, TIMUI_SLOT_INPUT_FOCUSED, text, window_bg);
  sample_theme_slot_(&theme, TIMUI_SLOT_SELECTION, sel_fg, sel_bg);
  sample_theme_slot_(&theme, TIMUI_SLOT_MENU, menu_fg, menu_bg);
  sample_theme_slot_(&theme, TIMUI_SLOT_MENU_ACTIVE, text, sel_bg);
  theme.slots[TIMUI_SLOT_STATUS] = theme.slots[TIMUI_SLOT_MENU];
  sample_theme_slot_(&theme, TIMUI_SLOT_ERROR, keyword, err_bg);
  sample_theme_slot_(&theme, TIMUI_SLOT_WARNING, text, desk);
  sample_theme_slot_(&theme, TIMUI_SLOT_SUCCESS, frame, desk);
  return theme;
}

/* Syntax/breakpoint colours that live in appearance parts, not theme
 * slots. Preserves masks, borders and padding from borland appearance. */
static void sample_theme_apply_appearance_(const SampleApp *app,
                                           const TimuiTheme *theme,
                                           TimuiBorlandAppearance *appearance) {
  uint32_t keyword, comment, breakpoint;
  if (!app || !theme || !appearance)
    return;
  if (app->theme_id == SAMPLE_THEME_AMBER_ID) {
    keyword = 0xffe08au;
    comment = 0x8a6420u;
    breakpoint = 0x7a2a00u;
  } else if (app->theme_id == SAMPLE_THEME_EMERALD_ID) {
    keyword = 0xd8ffe6u;
    comment = 0x2f8a55u;
    breakpoint = 0x5a1a1au;
  } else {
    keyword = 0xffffffu;
    comment = 0x00aaaau;
    breakpoint = 0xaa0000u;
  }
  /* Only the mapped parts follow the scheme; BUTTON and CARD keep their
   * Borland appearance (green button, Light Gray card) untouched. */
  appearance->parts[TIMUI_BORLAND_PART_SURFACE].style =
      theme->slots[TIMUI_SLOT_PANEL];
  appearance->parts[TIMUI_BORLAND_PART_TEXT].style =
      theme->slots[TIMUI_SLOT_TEXT];
  appearance->parts[TIMUI_BORLAND_PART_CLOSE].style =
      theme->slots[TIMUI_SLOT_TEXT];
  appearance->parts[TIMUI_BORLAND_PART_ZOOM].style =
      theme->slots[TIMUI_SLOT_TEXT];
  appearance->parts[TIMUI_BORLAND_PART_NUMBER].style =
      theme->slots[TIMUI_SLOT_TEXT];
  appearance->parts[TIMUI_BORLAND_PART_POSITION].style =
      theme->slots[TIMUI_SLOT_TEXT];
  appearance->parts[TIMUI_BORLAND_PART_TEXT_DIM].style =
      theme->slots[TIMUI_SLOT_TEXT_DIM];
  appearance->parts[TIMUI_BORLAND_PART_TITLE_ACTIVE].style =
      theme->slots[TIMUI_SLOT_PANEL_TITLE];
  appearance->parts[TIMUI_BORLAND_PART_TITLE_INACTIVE].style =
      theme->slots[TIMUI_SLOT_TEXT_DIM];
  appearance->parts[TIMUI_BORLAND_PART_BORDER_ACTIVE].style =
      theme->slots[TIMUI_SLOT_BORDER];
  appearance->parts[TIMUI_BORLAND_PART_BORDER_INACTIVE].style =
      theme->slots[TIMUI_SLOT_TEXT_DIM];
  appearance->parts[TIMUI_BORLAND_PART_MENU].style =
      theme->slots[TIMUI_SLOT_MENU];
  appearance->parts[TIMUI_BORLAND_PART_MENU_MNEMONIC].style.fg = breakpoint;
  appearance->parts[TIMUI_BORLAND_PART_MENU_MNEMONIC].style.bg =
      theme->slots[TIMUI_SLOT_MENU].bg;
  appearance->parts[TIMUI_BORLAND_PART_MENU_SHORTCUT].style =
      theme->slots[TIMUI_SLOT_MENU];
  appearance->parts[TIMUI_BORLAND_PART_STATUS].style =
      theme->slots[TIMUI_SLOT_STATUS];
  appearance->parts[TIMUI_BORLAND_PART_SELECTION].style =
      theme->slots[TIMUI_SLOT_SELECTION];
  appearance->parts[TIMUI_BORLAND_PART_GUTTER].style =
      theme->slots[TIMUI_SLOT_TEXT_DIM];
  appearance->parts[TIMUI_BORLAND_PART_SYNTAX_KEYWORD].style.fg = keyword;
  appearance->parts[TIMUI_BORLAND_PART_SYNTAX_KEYWORD].style.bg =
      theme->slots[TIMUI_SLOT_TEXT].bg;
  appearance->parts[TIMUI_BORLAND_PART_SYNTAX_COMMENT].style.fg = comment;
  appearance->parts[TIMUI_BORLAND_PART_SYNTAX_COMMENT].style.bg =
      theme->slots[TIMUI_SLOT_TEXT].bg;
  appearance->parts[TIMUI_BORLAND_PART_SYNTAX_STRING].style.fg =
      theme->slots[TIMUI_SLOT_BORDER].fg;
  appearance->parts[TIMUI_BORLAND_PART_SYNTAX_STRING].style.bg =
      theme->slots[TIMUI_SLOT_TEXT].bg;
  appearance->parts[TIMUI_BORLAND_PART_SYNTAX_PREPROC].style.fg =
      theme->slots[TIMUI_SLOT_TEXT_DIM].fg;
  appearance->parts[TIMUI_BORLAND_PART_SYNTAX_PREPROC].style.bg =
      theme->slots[TIMUI_SLOT_TEXT].bg;
  appearance->parts[TIMUI_BORLAND_PART_SCROLL_TRACK].style.fg =
      theme->slots[TIMUI_SLOT_TEXT].fg;
  appearance->parts[TIMUI_BORLAND_PART_SCROLL_TRACK].style.bg =
      theme->slots[TIMUI_SLOT_TEXT].bg;
  appearance->parts[TIMUI_BORLAND_PART_SCROLL_THUMB].style.fg =
      theme->slots[TIMUI_SLOT_TEXT].bg;
  appearance->parts[TIMUI_BORLAND_PART_SCROLL_THUMB].style.bg =
      theme->slots[TIMUI_SLOT_TEXT].fg;
  appearance->parts[TIMUI_BORLAND_PART_SCROLL_ARROW].style =
      appearance->parts[TIMUI_BORLAND_PART_SCROLL_TRACK].style;
}

static void sample_theme_apply_(SampleApp *app, int theme_id) {
  TimuiTheme theme;
  if (!app)
    return;
  theme_id =
      (theme_id == SAMPLE_THEME_AMBER_ID || theme_id == SAMPLE_THEME_EMERALD_ID)
          ? theme_id
          : SAMPLE_THEME_COBALT_ID;
  app->theme_id = theme_id;
  theme = sample_theme_build_(theme_id);
  app->theme = theme;
  if (app->ui) {
    TimuiBorlandAppearance appearance =
        timui_borland_appearance(app->args.ascii != 0);
    if (app->run_supported) {
      appearance.parts[TIMUI_BORLAND_PART_TITLE_ACTIVE].padding = 1;
      appearance.parts[TIMUI_BORLAND_PART_TITLE_INACTIVE].padding = 1;
    }
    sample_theme_apply_appearance_(app, &theme, &appearance);
    (void)timui_set_theme(app->ui, &theme);
    if (timui_borland_style_install(&app->context, app->ui, &app->style, &theme,
                                    &appearance, NULL, 1,
                                    NULL) == TIMUI_BORLAND_OK &&
        app->workbench) {
      app->editor_config.style = app->style;
      (void)sample_refresh_files_(app);
    }
    timui_request_redraw(app->ui);
  } else {
    TimuiBorlandAppearance appearance = app->style.appearance;
    app->style.theme = theme;
    sample_theme_apply_appearance_(app, &theme, &appearance);
    app->style.appearance = appearance;
  }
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
  FILE *fp;
  /* The API Key field is an environment-variable NAME, strictly: a value that
   * does not currently name a set variable is cleared with a warning and is
   * never persisted. */
  if (app->ed.key_env[0] && !getenv(app->ed.key_env)) {
    char warn[sizeof app->ed.key_env + 64u];
    (void)snprintf(warn, sizeof warn,
                   "API key environment variable '%s' is not set; key_env "
                   "cleared.",
                   app->ed.key_env);
    app->ed.key_env[0] = '\0';
    sample_msg_and_log_(app, warn, false);
  }
  fp = sample_ed_config_open_("w");
  if (!fp)
    return;
  fprintf(fp,
          "provider=%s\nendpoint=%s\nmodel=%s\nkey_env=%s\nborders=%d\n"
          "theme=%s\ncrt=%d\nchain_skey=%s\nchain_network=%s\n"
          "chain_submit_url=%s\n",
          app->ed.provider, app->ed.endpoint, app->ed.model, app->ed.key_env,
          app->ed.show_borders ? 1 : 0, sample_theme_name_(app->theme_id),
          app->crt ? 1 : 0, app->chain.skey_path, app->chain.network,
          app->chain.submit_url);
  fclose(fp);
}

static void sample_ed_config_load_(SampleApp *app) {
  FILE *fp = sample_ed_config_open_("r");
  if (!fp)
    return;
  char buf[512];
  while (fgets(buf, sizeof buf, fp)) {
    buf[strcspn(buf, "\r\n")] = '\0';
    if (!strncmp(buf, "provider=", 9) && buf[9])
      (void)sample_copy_str_(app->ed.provider, sizeof app->ed.provider,
                             buf + 9);
    else if (!strncmp(buf, "endpoint=", 9) && buf[9])
      (void)sample_copy_str_(app->ed.endpoint, sizeof app->ed.endpoint,
                             buf + 9);
    else if (!strncmp(buf, "model=", 6) && buf[6])
      (void)sample_copy_str_(app->ed.model, sizeof app->ed.model, buf + 6);
    else if (!strncmp(buf, "key_env=", 8))
      (void)sample_copy_str_(app->ed.key_env, sizeof app->ed.key_env, buf + 8);
    else if (!strncmp(buf, "borders=", 8))
      app->ed.show_borders = (buf[8] == '1' || buf[8] == 't' || buf[8] == 'y');
    else if (!strncmp(buf, "theme=", 6)) {
      const char *value = buf + 6;
      if (!strcmp(value, "amber"))
        app->theme_id = SAMPLE_THEME_AMBER_ID;
      else if (!strcmp(value, "emerald") || !strcmp(value, "green"))
        app->theme_id = SAMPLE_THEME_EMERALD_ID;
      else if (!strcmp(value, "cobalt") || !strcmp(value, "borland"))
        app->theme_id = SAMPLE_THEME_COBALT_ID;
      /* Unknown schemes keep the current (Cobalt) scheme. */
    } else if (!strncmp(buf, "crt=", 4))
      app->crt = (buf[4] == '1' || buf[4] == 't' || buf[4] == 'y');
    else if (!strncmp(buf, "chain_skey=", 11u))
      (void)sample_copy_str_(app->chain.skey_path, sizeof app->chain.skey_path,
                             buf + 11);
    else if (!strncmp(buf, "chain_network=", 14u) &&
             sample_chain_network_(buf + 14))
      (void)sample_copy_str_(app->chain.network, sizeof app->chain.network,
                             buf + 14);
    else if (!strncmp(buf, "chain_submit_url=", 17u))
      (void)sample_copy_str_(app->chain.submit_url,
                             sizeof app->chain.submit_url, buf + 17);
  }
  fclose(fp);
}

static void sample_theme_set_(SampleApp *app, int theme_id) {
  char message[64];
  int n;
  if (!app)
    return;
  sample_theme_apply_(app, theme_id);
  sample_ed_config_save_(app);
  n = snprintf(message, sizeof message, "Colour scheme: %s",
               sample_theme_name_(app->theme_id));
  if (n > 0 && (size_t)n < sizeof message)
    sample_message_(app, message, false);
}

static void sample_crt_toggle_(SampleApp *app) {
  if (!app)
    return;
  app->crt = !app->crt;
  sample_ed_config_save_(app);
  sample_message_(app, app->crt ? "CRT scanlines on" : "CRT scanlines off",
                  false);
  if (app->ui)
    timui_request_redraw(app->ui);
}

#define SAMPLE_UPLC_MAX_TEXT (1u * 1024u * 1024u)
#define SAMPLE_UPLC_MAX_MAP (4u * 1024u * 1024u)

static void sample_uplc_view_clear_(SampleApp *app) {
  if (!app)
    return;
  free(app->uplc_view.text);
  free(app->uplc_view.u2s);
  memset(&app->uplc_view, 0, sizeof app->uplc_view);
  app->uplc_view.sync_source = -1;
  app->uplc_view.sync_row = -1;
}

static int sample_uplc_read_bounded_(const char *path, char **out,
                                     size_t *len_out, size_t cap) {
  FILE *fp = fopen(path, "rb");
  char *buf;
  size_t len = 0;
  if (!fp)
    return 0;
  buf = (char *)malloc(cap + 2u);
  if (!buf) {
    (void)fclose(fp);
    return 0;
  }
  while (len <= cap) {
    size_t got = fread(buf + len, 1, cap + 1u - len, fp);
    if (!got)
      break;
    len += got;
  }
  if (len <= cap && !ferror(fp)) {
    buf[len] = '\0';
    *out = buf;
    *len_out = len;
    (void)fclose(fp);
    return 1;
  }
  free(buf);
  (void)fclose(fp);
  return 0;
}

/* Loads `<stem>.uplc` (<= 1 MiB) and `<stem>.uplc.map` (<= 4 MiB) for a
 * just-built family source into the Inspector view. A missing or malformed
 * map leaves every line unmapped and the view stale. */
static int sample_uplc_view_load_(SampleApp *app, const char *source_path) {
  const SampleLanguageProfile *lang;
  char output[TURBO_C_PATH_BYTES + 32u], map_path[TURBO_C_PATH_BYTES + 40u];
  char *text = NULL, *map = NULL;
  size_t text_len = 0, map_len = 0, i;
  int *u2s = NULL, lines, decoded = -1, n;
  if (!app || !source_path)
    return 0;
  lang = sample_app_language_(app, source_path);
  if (!sample_is_family_lang_(lang))
    return 0;
  sample_uplc_view_clear_(app);
  if (!sample_compile_output_path_(lang, source_path, output, sizeof output))
    return 0;
  n = snprintf(map_path, sizeof map_path, "%s.map", output);
  if (n < 0 || (size_t)n >= sizeof map_path)
    return 0;
  if (!sample_uplc_read_bounded_(output, &text, &text_len,
                                 SAMPLE_UPLC_MAX_TEXT))
    return 0;
  lines = (int)sample_dock_count_lines_(text, text_len);
  if (lines < 1)
    lines = 1;
  u2s = (int *)malloc(sizeof(int) * (size_t)lines);
  if (!u2s) {
    free(text);
    return 0;
  }
  for (i = 0; i < (size_t)lines; ++i)
    u2s[i] = -1;
  if (sample_uplc_read_bounded_(map_path, &map, &map_len,
                                SAMPLE_UPLC_MAX_MAP)) {
    decoded = sample_uplc_map_decode_(map, map_len, u2s, (size_t)lines);
    free(map);
  }
  n = snprintf(app->uplc_view.source_path, sizeof app->uplc_view.source_path,
               "%s", source_path);
  if (n < 0 || (size_t)n >= sizeof app->uplc_view.source_path) {
    free(text);
    free(u2s);
    return 0;
  }
  app->uplc_view.text = text;
  app->uplc_view.len = text_len;
  app->uplc_view.u2s = u2s;
  app->uplc_view.lines = lines;
  app->uplc_view.stale = decoded < 0;
  app->uplc_view.scroll = 0;
  app->uplc_view.sync_source = -1;
  app->uplc_view.sync_row = -1;
  {
    SampleFile *file = sample_file_by_path_(app, source_path);
    TimuiBorlandTextSnapshot snap;
    if (file && file->text &&
        timui_borland_text_snapshot(file->text, &snap) == TIMUI_BORLAND_OK) {
      app->uplc_view.doc_id = snap.document_id;
      app->uplc_view.generation = snap.generation;
      app->uplc_view.revision = snap.revision;
    }
  }
  return 1;
}

/* First UPLC row for `source_line`, snapping up to the nearest mapped
 * source line above it (comment lines cannot be mapped directly). */
static int sample_uplc_s2u_above_(const SampleUplcView *view, int source_line) {
  int s;
  if (!view || !view->u2s)
    return -1;
  for (s = source_line; s >= 0; --s) {
    int row = sample_uplc_map_s2u_(view->u2s, (size_t)view->lines, s);
    if (row >= 0)
      return row;
  }
  return -1;
}

/* Per-frame Inspector upkeep: edits mark the view stale, and while the
 * pane is open the editor caret line drives the UPLC highlight + scroll. */
static void sample_uplc_poll_(SampleApp *app) {
  SampleUplcView *view;
  SampleFile *file;
  if (!app || !app->uplc_view.text)
    return;
  view = &app->uplc_view;
  file = sample_file_by_path_(app, view->source_path);
  if (file && file->text) {
    TimuiBorlandTextSnapshot snap;
    if (timui_borland_text_snapshot(file->text, &snap) == TIMUI_BORLAND_OK &&
        view->doc_id &&
        (snap.document_id != view->doc_id ||
         snap.generation != view->generation ||
         snap.revision != view->revision))
      view->stale = true;
  }
  if (!app->dock_right || app->right_pane != SAMPLE_RIGHT_UPLC || app->modal)
    return;
  {
    SampleModel model;
    size_t line1;
    int src0, row, rows;
    if (!sample_model_(app, &model))
      return;
    line1 = sample_active_cursor_line1_(app, &model, NULL);
    if (!line1)
      return;
    src0 = (int)line1 - 1;
    row = sample_uplc_s2u_above_(view, src0);
    view->sync_source = src0;
    view->sync_row = row;
    if (row < 0)
      return;
    rows = sample_uplc_body_rows_(app->dock_layout.right.pane);
    if (rows < 1)
      rows = 1;
    if (row < view->scroll)
      view->scroll = row;
    else if (row >= view->scroll + rows)
      view->scroll = row - rows + 1;
    if (view->scroll < 0)
      view->scroll = 0;
  }
}

/* Click sync: move the editor caret to the 1-based source line mapped
 * from the clicked UPLC row. */
static void sample_uplc_jump_(SampleApp *app, int source_line0) {
  SampleModel model;
  SampleFile *file = NULL;
  TimuiBorlandWorkbenchEditorView *view;
  TimuiBorlandTextSnapshot snap;
  size_t ls = 0, le = 0, lde = 0;
  if (!app || source_line0 < 0 || !app->workbench)
    return;
  if (!sample_model_(app, &model))
    return;
  view = sample_active_editor_view_(app, &model, &file, NULL);
  if (!view || !file || !file->text)
    return;
  if (timui_borland_text_snapshot(file->text, &snap) != TIMUI_BORLAND_OK ||
      !snap.line_count)
    return;
  if ((size_t)source_line0 >= snap.line_count)
    source_line0 = (int)snap.line_count - 1;
  if (timui_borland_text_line(&snap, (size_t)source_line0, &ls, &le, &lde) !=
          TIMUI_BORLAND_OK ||
      ls > snap.length)
    return;
  sample_editor_reveal_offset_(app, view, &snap, ls);
  (void)timui_borland_workbench_editor_replace(app->workbench, &model.value);
  app->uplc_view.sync_source = source_line0;
  app->uplc_view.sync_row = sample_uplc_map_s2u_(
      app->uplc_view.u2s, (size_t)app->uplc_view.lines, source_line0);
  if (app->ui)
    timui_request_redraw(app->ui);
}

/* Check-mode persistence lives in its own file next to ed.conf, never
 * inside the strict 4-field Ed settings record (web/settings.js). */
static FILE *sample_check_mode_open_(const char *mode) {
  const char *home = getenv("HOME");
  char dir[512], file[512];
  int n;
  if (!home || !home[0])
    return NULL;
  if (mode && mode[0] == 'w') {
    (void)snprintf(dir, sizeof dir, "%s/.config", home);
    (void)mkdir(dir, 0755);
    (void)snprintf(dir, sizeof dir, "%s/.config/timui", home);
    (void)mkdir(dir, 0755);
  }
  n = snprintf(file, sizeof file, "%s/.config/timui/check_mode.conf", home);
  if (n < 0 || (size_t)n >= sizeof file)
    return NULL;
  return fopen(file, mode);
}

static void sample_check_mode_save_(const SampleApp *app) {
  FILE *fp = sample_check_mode_open_("w");
  if (!fp)
    return;
  (void)fprintf(fp, "check_mode=%s\n",
                app->check_mode == SAMPLE_CHECK_UNCHECKED ? "unchecked"
                                                          : "checked");
  (void)fclose(fp);
}

static void sample_check_mode_load_(SampleApp *app) {
  FILE *fp = sample_check_mode_open_("r");
  char buf[128];
  if (!fp)
    return;
  while (fgets(buf, sizeof buf, fp)) {
    buf[strcspn(buf, "\r\n")] = '\0';
    if (!strcmp(buf, "check_mode=unchecked"))
      app->check_mode = SAMPLE_CHECK_UNCHECKED;
    else if (!strcmp(buf, "check_mode=checked"))
      app->check_mode = SAMPLE_CHECK_CHECKED;
  }
  (void)fclose(fp);
}

static void sample_check_set_(SampleApp *app, int mode) {
  if (!app)
    return;
  app->check_mode = mode == SAMPLE_CHECK_UNCHECKED ? SAMPLE_CHECK_UNCHECKED
                                                   : SAMPLE_CHECK_CHECKED;
  if (app->uplc_view.text)
    app->uplc_view.stale = true;
  sample_check_mode_save_(app);
  sample_message_(app,
                  app->check_mode == SAMPLE_CHECK_UNCHECKED
                      ? "Check mode: --unchecked (ledger-trust)"
                      : "Check mode: Checked (defensive)",
                  false);
  if (app->ui)
    timui_request_redraw(app->ui);
}

static const char *sample_ed_provider_for_endpoint_(const char *ep) {
  if (!ep || !ep[0])
    return "opencode-go";
  if (!strncmp(ep, "cli", 3) || !strcmp(ep, "opencode"))
    return "opencode";
  if (strstr(ep, "opencode.ai") != NULL)
    return "opencode-go";
  if (strstr(ep, "/v1/messages") != NULL &&
      strstr(ep, "/chat/completions") == NULL)
    return "anthropic";
  return "openai";
}

static void sample_ed_init_(SampleApp *app) {
  if (app->ed.provider[0])
    return;
  const char *p = getenv("TIMUI_ED_PROVIDER");
  const char *ep = getenv("TIMUI_ED_ENDPOINT");
  const char *m = getenv("TIMUI_ED_MODEL");
  const char *k = getenv("TIMUI_ED_KEY_ENV");
  const char *b = getenv("TIMUI_ED_BORDERS");
  app->ed.show_borders = (b && (b[0] == '1' || b[0] == 't' || b[0] == 'y'));
  (void)sample_copy_str_(app->ed.endpoint, sizeof app->ed.endpoint,
                         ep && ep[0] ? ep : SAMPLE_ED_DEFAULT_ENDPOINT);
  (void)sample_copy_str_(
      app->ed.provider, sizeof app->ed.provider,
      p && p[0] ? p : sample_ed_provider_for_endpoint_(app->ed.endpoint));
  (void)sample_copy_str_(app->ed.model, sizeof app->ed.model,
                         m && m[0] ? m : SAMPLE_ED_DEFAULT_MODEL);
  (void)sample_copy_str_(app->ed.key_env, sizeof app->ed.key_env,
                         k && k[0] ? k : SAMPLE_ED_DEFAULT_KEY_ENV);
  if (app->run_supported)
    sample_ed_config_load_(app);
  /* Chain wallet defaults: env wins over config; only the .skey PATH and
   * network are ever stored (see borland_sample_chain.h). */
  {
    const char *sk = getenv("TURBO_WALLET_SKEY");
    const char *cn = getenv("TURBO_CHAIN_NETWORK");
    const char *cu = getenv("TURBO_CHAIN_SUBMIT_URL");
    if ((!sk || !sk[0]) && app->chain.skey_path[0] == '\0')
      sk = getenv("CARDANO_PAYMENT_SKEY");
    if (sk && sk[0] && app->chain.skey_path[0] == '\0')
      (void)sample_copy_str_(app->chain.skey_path, sizeof app->chain.skey_path,
                             sk);
    if (cn && cn[0] && sample_chain_network_(cn))
      (void)sample_copy_str_(app->chain.network, sizeof app->chain.network, cn);
    if (!app->chain.network[0])
      (void)sample_copy_str_(app->chain.network, sizeof app->chain.network,
                             "preprod");
    if (cu && cu[0] && app->chain.submit_url[0] == '\0')
      (void)sample_copy_str_(app->chain.submit_url,
                             sizeof app->chain.submit_url, cu);
#ifndef __EMSCRIPTEN__
    if (app->chain.skey_path[0] &&
        sample_chain_validate_skey_file_(app->chain.skey_path,
                                         app->chain.key_type,
                                         sizeof app->chain.key_type, NULL))
      ;
    else
      app->chain.key_type[0] = '\0';
#endif
  }
  sample_theme_apply_(app, app->theme_id);
}

static void sample_console_push_(SampleApp *app, const char *sender,
                                 const char *text) {
  if (!app || !sender || !text)
    return;
  if (app->console.line_count >= 32) {
    memmove(&app->console.lines[0], &app->console.lines[1],
            sizeof(app->console.lines[0]) * 31);
    app->console.line_count = 31;
  }
  SampleIrcLine *line = &app->console.lines[app->console.line_count++];
  (void)sample_copy_str_(line->sender, sizeof(line->sender), sender);
  (void)sample_copy_str_(line->text, sizeof(line->text), text);
  timui_request_redraw(app->ui);
}

static void sample_ed_poll_(SampleApp *app) {
  size_t old = app->ed.len;
  if (app->ed.job.state == TURBO_C_JOB_IDLE)
    return;
  TurboCResult poll_res = turbo_c_job_poll(&app->ed.job, timui_now_ms());
  if (poll_res == TURBO_C_IO_ERROR)
    sample_log_message_(app, "Ed poll: I/O failure");
  if (app->ed.job.output_len > 0) {
    app->ed.len =
        borland_sample_ed_clean(app->ed.job.output, app->ed.job.output_len,
                                app->ed.text, sizeof app->ed.text);
    if (old != app->ed.len) {
      app->ed.scroll_to_latest = true;
      timui_request_redraw(app->ui);
    }
  }
  if (app->ed.job.state == TURBO_C_JOB_DONE) {
    char exit_msg[64];
    const char *err =
        app->ed.job.outcome == TURBO_C_JOB_TIMED_OUT   ? "Ed: request timed out"
        : app->ed.job.outcome == TURBO_C_JOB_CANCELLED ? "Ed: request cancelled"
        : app->ed.job.outcome == TURBO_C_JOB_IO_FAILED ? "Ed: I/O failure"
        : (app->ed.job.outcome == TURBO_C_JOB_EXITED &&
           app->ed.job.exit_code != 0)
            ? (snprintf(exit_msg, sizeof exit_msg, "Ed: exited with code %d",
                        app->ed.job.exit_code),
               exit_msg)
            : NULL;
    if (err) {
      sample_log_message_(app, err);
      if (app->ed.job.outcome != TURBO_C_JOB_CANCELLED) {
        if (!app->ed.text[0])
          app->ed.len =
              sample_copy_str_(app->ed.text, sizeof app->ed.text, err);
        if (app->run_supported)
          app->dock_bottom = true;
      }
    }
    if (app->ed.len == 0)
      app->ed.len = sample_copy_str_(app->ed.text, sizeof app->ed.text,
                                     "(No response received)");
    sample_ed_push_turn_(app, SAMPLE_ED_ROLE_ASSISTANT, app->ed.text,
                         app->ed.len);
    app->ed.scroll_to_latest = true;
    if (app->console.query_active) {
      char first_line[256];
      sample_first_line_(app->ed.text, app->ed.len, first_line,
                         sizeof(first_line));
      app->console.query_active = false;
      sample_console_push_(app, "ed", first_line[0] ? first_line : "(Done)");
    }
    if (turbo_c_job_release(&app->ed.job) != TURBO_C_OK)
      return;
    timui_request_redraw(app->ui);
  }
}

static bool sample_ed_start_query_(SampleApp *app, const SampleModel *model,
                                   const char *raw_query, size_t raw_len) {
  char prompt[8192];
  char query[1024];
  char outline_buf[768];
  char history_buf[1536];
  size_t outline_at = 0, hist_at = 0;
  const SampleFile *active_file = app->file_count > 0 ? &app->files[0] : NULL;
  TimuiBorlandWorkbenchEditorView *view = NULL;
  TimuiBorlandTextSnapshot doc_snap;
  size_t doc_bytes = 0;
  const char *doc_ptr = "";
  size_t i;
  size_t cur_line = 1, cur_col = 1;
  memset(&doc_snap, 0, sizeof doc_snap);

  if (!raw_query || !raw_len)
    return false;
  /* A query already in flight owns the job: refuse the submit visibly
   * instead of pushing a turn and resetting (the reset would cancel the
   * running query, the spawn would be skipped while the job drains, and the
   * cancelled placeholder would be attributed to the new question). The
   * caller keeps the typed text; submitting works again once the job is
   * idle. */
  if (app->ed.job.state != TURBO_C_JOB_IDLE) {
    sample_message_(app, "Ed is still thinking", false);
    return false;
  }

  (void)borland_sample_printable(raw_query, raw_len, query, sizeof query);

  /* Capture up to 4 prior turns before pushing the current user turn. */
  history_buf[0] = '\0';
  if (app->ed.turn_count > 0) {
    size_t start_t = app->ed.turn_count > 4u ? app->ed.turn_count - 4u : 0u;
    for (i = start_t;
         i < app->ed.turn_count && hist_at + 128 < sizeof(history_buf); ++i) {
      const SampleEdTurn *t = &app->ed.turns[i];
      const char *who = t->role == SAMPLE_ED_ROLE_USER ? "User" : "Ed";
      size_t clip = t->len > 280u ? 280u : t->len;
      int n = snprintf(history_buf + hist_at, sizeof(history_buf) - hist_at,
                       "  %s: %.*s\n", who, (int)clip, t->text);
      if (n > 0 && hist_at + (size_t)n < sizeof(history_buf))
        hist_at += (size_t)n;
    }
  }

  sample_ed_push_turn_(app, SAMPLE_ED_ROLE_USER, query, strlen(query));
  app->ed.scroll_to_latest = true;

  if (model) {
    SampleFile *f = NULL;
    view = sample_active_editor_view_(app, (SampleModel *)model, &f, NULL);
    if (f)
      active_file = f;
  }

  const SampleLanguageProfile *lang =
      sample_app_language_(app, active_file ? active_file->path : NULL);
  const char *fence = lang ? lang->lsp_language_id : "";

  char sel_buf[1200];
  sel_buf[0] = '\0';
  outline_buf[0] = '\0';
  if (active_file && active_file->text &&
      timui_borland_text_snapshot(active_file->text, &doc_snap) ==
          TIMUI_BORLAND_OK) {
    size_t scount =
        lang ? lang->parse_outline(&doc_snap, app->outline.symbols, 24) : 0;
    doc_ptr = doc_snap.bytes.ptr;
    doc_bytes = doc_snap.length > 1800u ? 1800u : doc_snap.length;
    for (i = 0; i < scount && outline_at + 80 < sizeof(outline_buf); ++i) {
      int n =
          snprintf(outline_buf + outline_at, sizeof(outline_buf) - outline_at,
                   "  L%zu [%s] %s\n", app->outline.symbols[i].line + 1u,
                   sample_symbol_kind_tag_(app->outline.symbols[i].kind),
                   app->outline.symbols[i].signature);
      if (n > 0 && outline_at + (size_t)n < sizeof(outline_buf))
        outline_at += (size_t)n;
    }
    if (view) {
      size_t off = view->state.cursor < doc_snap.length ? view->state.cursor
                                                        : doc_snap.length;
      size_t anc = view->state.anchor < doc_snap.length ? view->state.anchor
                                                        : doc_snap.length;
      size_t s0 = off < anc ? off : anc, s1 = off < anc ? anc : off;
      size_t p, lstart = 0, sl0 = 1, sl1 = 1;
      for (p = 0; p < s1 && doc_snap.bytes.ptr; ++p) {
        if (doc_snap.bytes.ptr[p] == '\n') {
          if (p < off) {
            cur_line++;
            lstart = p + 1;
          }
          if (p < s0)
            sl0++;
          sl1++;
        }
      }
      cur_col = (off - lstart) + 1;
      if (off != anc && doc_snap.bytes.ptr) {
        size_t slen = s1 - s0 > 900u ? 900u : s1 - s0;
        (void)snprintf(sel_buf, sizeof sel_buf,
                       "SelectedCode (L%zu-L%zu):\n```%s\n%.*s\n```\n", sl0,
                       sl1, fence, (int)slen, doc_snap.bytes.ptr + s0);
      }
    }
  }

  const char *ide_name =
      (app->profile && app->profile->title) ? app->profile->title : "Turbo C";
  (void)snprintf(
      prompt, sizeof prompt,
      "System: You are Ed, a Socratic programming tutor in the %s retro "
      "terminal IDE (timui.h). Reply in 1-3 short sentences; explain why "
      "rather than writing code.\n"
      "IDE FACTS:\n"
      "- DIAGNOSTICS: LSP (`%s` with `%s -std=c11 -Wall -Wextra "
      "-pedantic` fallback) populates LSPDiagnostics; Alt-F9/Ctrl-F9 "
      "populates CompilerDiagnostics. Editor lines highlight ONLY when "
      "either is non-empty (never claim warnings if both are `(none)`). In "
      "ISO C11 5.1.2.2.3, `int main(void) {}` implicitly returns 0 with 0 "
      "warnings.\n"
      "- KEYS: Alt-F9 Compile, Ctrl-F9 Run, F2 Save, F3 Open, F5 Zoom, F6 "
      "Next, F10 Menu, Alt-G Def, Alt-I Hover, Alt-Shift-O Outline, "
      "Alt-O Options, Alt-U UPLC Inspector, "
      "Ctrl-Space Complete (kitty-keyboard only; the LSP menu's Complete "
      "Symbol works everywhere), Alt-. Quick Fix, Ctrl-F8 Breakpoint, "
      "F7/F8/F4 Debug, Alt-0 Workspace ([<-]), Alt-1 Ed ([->]), Alt-A Ask "
      "Ed, Alt-M Messages, Alt-`/F12 IRC.\n"
      "IDE State: Files=%zu | Active=%s (%s, %s) | Cursor=%zu:%zu | Docks: "
      "Workspace=%s Ed=%s Messages=%s | Breakpoints=%zu\n"
      "AST Outline:\n%s```%s\n%.*s\n```\n%s"
      "LSPDiagnostics:\n%.*s\nCompilerDiagnostics:\n%.*s\nMessagesLog:\n%.*s\n"
      "%s%sQuestion: %s\n",
      ide_name,
      (lang && lang->lsp_server_bin) ? lang->lsp_server_bin : "clangd",
      sample_lang_compiler_(lang), app->file_count,
      active_file ? active_file->path : "unnamed",
      lang ? lang->name : "Plain Text",
      (active_file && active_file->text &&
       timui_borland_text_dirty(active_file->text))
          ? "modified"
          : "saved",
      cur_line, cur_col, app->dock_left ? "open" : "closed",
      app->dock_right ? "open" : "closed", app->dock_bottom ? "open" : "closed",
      app->dbg.breakpoint_count, outline_buf[0] ? outline_buf : "  (none)\n",
      fence, (int)doc_bytes, doc_ptr, sel_buf,
      (int)(app->lsp_diag_len > 450u ? 450u : app->lsp_diag_len),
      app->lsp_diag_len > 0 ? app->lsp_diag_text
                            : "(none — 0 live LSP warnings/errors)",
      (int)(app->tool_len > 450u ? 450u : app->tool_len),
      app->tool_len > 0 ? app->tool_text
                        : "(none — not compiled yet or 0 compiler warnings)",
      (int)(app->messages_len > 350u ? 350u : app->messages_len),
      app->messages_len > 0 ? app->messages_text : "(empty)",
      history_buf[0] ? "Recent Chat:\n" : "", history_buf, query);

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
      /* A configured key_env that names no set variable refused before any
       * spawn; surface the expected name instead of the generic failure. */
      int key_missing = res == TURBO_C_INVALID_ARGUMENT && app->ed.key_env[0] &&
                        getenv(app->ed.key_env) == NULL;
      if (key_missing) {
        char key_err[128];
        (void)snprintf(key_err, sizeof key_err,
                       "API key environment variable '%s' is not set.",
                       app->ed.key_env);
        app->ed.len =
            sample_copy_str_(app->ed.text, sizeof app->ed.text, key_err);
      } else {
        app->ed.len = sample_copy_str_(
            app->ed.text, sizeof app->ed.text,
            res == TURBO_C_UNSUPPORTED
                ? "This preview has no network helper."
                : "Failed to start Ed query. Check configuration or opencode.");
      }
      sample_ed_push_turn_(app, SAMPLE_ED_ROLE_ASSISTANT, app->ed.text,
                           app->ed.len);
      if (key_missing)
        sample_log_message_(app, app->ed.text);
      else
        sample_log_message_(app, res == TURBO_C_UNSUPPORTED
                                     ? "This preview has no network helper."
                                     : "Ed: failed to start query");
      if (res == TURBO_C_UNSUPPORTED)
        sample_message_(app, "This preview has no network helper.", true);
      if (app->run_supported)
        app->dock_bottom = true;
    }
  }
  return true;
}

static bool sample_buf_insert_bytes_(char *buf, size_t *len, size_t *cursor,
                                     size_t cap, const char *src,
                                     size_t src_len, bool allow_newlines) {
  size_t ins_len = 0;
  size_t max_ins;
  size_t j;
  char temp[1024];
  if (!buf || !len || !cursor || cap == 0 || !src || src_len == 0)
    return false;
  if (*cursor > *len)
    *cursor = *len;
  if (*len >= cap - 1u)
    return false;
  max_ins = (cap - 1u) - *len;
  for (j = 0; j < src_len && ins_len < max_ins && ins_len < sizeof(temp); ++j) {
    unsigned char c = (unsigned char)src[j];
    if (c == '\r')
      continue;
    if (c == '\n')
      temp[ins_len++] = allow_newlines ? '\n' : ' ';
    else if (c == '\t')
      temp[ins_len++] = ' ';
    else if (c >= 0x20 && c != 0x7f)
      temp[ins_len++] = (char)c;
  }
  if (ins_len == 0)
    return false;
  memmove(buf + *cursor + ins_len, buf + *cursor, *len - *cursor);
  memcpy(buf + *cursor, temp, ins_len);
  *cursor += ins_len;
  *len += ins_len;
  buf[*len] = '\0';
  return true;
}

static bool sample_buf_edit_key_(char *buf, size_t *len, size_t *cursor,
                                 const TimuiEvent *ev) {
  TimuiKey key;
  uint32_t cp, mods;
  size_t del_s = 0, del_e = 0;
  if (!buf || !len || !cursor || !ev || ev->kind != TIMUI_EVENT_KEY ||
      ev->as.key.action == TIMUI_KEY_RELEASE)
    return false;
  if (*cursor > *len)
    *cursor = *len;
  key = ev->as.key.key;
  cp = ev->as.key.codepoint;
  mods = ev->as.key.mods;
  if (cp >= 'A' && cp <= 'Z')
    cp += 32u;

  if (key == TIMUI_KEY_LEFT || ((mods & TIMUI_MOD_CTRL) && cp == 'b')) {
    if (*cursor == 0)
      return false;
    *cursor = timui_grapheme_prev(buf, *len, *cursor);
    return true;
  }
  if (key == TIMUI_KEY_RIGHT || ((mods & TIMUI_MOD_CTRL) && cp == 'f')) {
    if (*cursor >= *len)
      return false;
    *cursor = timui_grapheme_next(buf, *len, *cursor);
    return true;
  }
  if (key == TIMUI_KEY_HOME || ((mods & TIMUI_MOD_CTRL) && cp == 'a')) {
    if (*cursor == 0)
      return false;
    *cursor = 0;
    return true;
  }
  if (key == TIMUI_KEY_END || ((mods & TIMUI_MOD_CTRL) && cp == 'e')) {
    if (*cursor == *len)
      return false;
    *cursor = *len;
    return true;
  }
  if (key == TIMUI_KEY_BACKSPACE || cp == 0x08 || cp == 0x7f) {
    if (*cursor > 0) {
      del_s = timui_grapheme_prev(buf, *len, *cursor);
      del_e = *cursor;
    }
  } else if (key == TIMUI_KEY_DELETE ||
             ((mods & TIMUI_MOD_CTRL) && cp == 'd')) {
    if (*cursor < *len) {
      del_s = *cursor;
      del_e = timui_grapheme_next(buf, *len, *cursor);
    }
  } else if ((mods & TIMUI_MOD_CTRL) && cp == 'u') {
    del_e = *cursor;
  } else if ((mods & TIMUI_MOD_CTRL) && cp == 'k') {
    del_s = *cursor;
    del_e = *len;
  }
  if (del_e > del_s) {
    memmove(buf + del_s, buf + del_e, *len - del_e);
    *len -= del_e - del_s;
    *cursor = del_s;
    buf[*len] = '\0';
    return true;
  }
  return false;
}

static bool sample_is_paste_key_(const TimuiEvent *ev) {
  if (!ev)
    return false;
  if (ev->kind == TIMUI_EVENT_TEXT)
    return sample_macos_option_key_(ev->as.text.codepoint) == 'v';
  if (ev->kind != TIMUI_EVENT_KEY || ev->as.key.action == TIMUI_KEY_RELEASE)
    return false;
  uint32_t cp = ev->as.key.codepoint, mods = ev->as.key.mods;
  if (sample_macos_option_key_(cp) == 'v')
    return true;
  if (cp >= 'A' && cp <= 'Z')
    cp += 32u;
  return (ev->as.key.key == TIMUI_KEY_INSERT && (mods & TIMUI_MOD_SHIFT)) ||
         ((mods & (TIMUI_MOD_CTRL | TIMUI_MOD_SUPER | TIMUI_MOD_ALT)) &&
          (cp == 'v' || cp == 0x16u)) ||
         ((mods & TIMUI_MOD_CTRL) && (cp == 'y' || cp == 0x19u));
}

static bool sample_paste_from_clipboard_(SampleApp *app, char *buf, size_t *len,
                                         size_t *cursor, size_t cap,
                                         bool allow_newlines) {
  char clip[1024];
  size_t clen = 0;
  if (!app || !buf || !len || !cursor)
    return false;
  if ((app->tty_session && !getenv("TIMUI_NO_OS_CLIPBOARD")) ||
      getenv("TIMUI_CLIPBOARD_TEXT") != NULL)
    clen = turbo_c_clipboard_paste(clip, sizeof(clip));
  if (clen == 0 && app->ed.copied_len > 0)
    clen = sample_copy_span_(clip, sizeof(clip), app->ed.copied,
                             app->ed.copied_len);
  if (clen == 0 && app->workbench) {
    TimuiBorlandWorkbenchModel raw;
    if (timui_borland_workbench_snapshot(app->workbench, &raw) ==
        TIMUI_BORLAND_OK)
      clen = sample_copy_span_(clip, sizeof(clip), raw.clipboard.ptr,
                               raw.clipboard.len);
  }
  if (clen == 0)
    return false;
  return sample_buf_insert_bytes_(buf, len, cursor, cap, clip, clen,
                                  allow_newlines);
}

static bool sample_buf_try_paste_(SampleApp *app, char *buf, size_t *len,
                                  size_t *cursor, size_t cap, TimuiFrame *frame,
                                  const TimuiRoutedEvent *re,
                                  bool *paste_active) {
  bool redraw = true;
  if (!re)
    return false;
  if (re->kind == TIMUI_ROUTED_PASTE_BEGIN ||
      re->kind == TIMUI_ROUTED_PASTE_END ||
      re->kind == TIMUI_ROUTED_PASTE_ABORT) {
    if (paste_active)
      *paste_active = (re->kind == TIMUI_ROUTED_PASTE_BEGIN);
  } else if (re->event.kind == TIMUI_EVENT_PASTE) {
    if (re->event.as.paste.ptr && re->event.as.paste.len > 0)
      (void)sample_buf_insert_bytes_(buf, len, cursor, cap,
                                     re->event.as.paste.ptr,
                                     re->event.as.paste.len, false);
  } else if (sample_is_paste_key_(&re->event)) {
    redraw = sample_paste_from_clipboard_(app, buf, len, cursor, cap, false);
  } else {
    return false;
  }
  (void)timui_frame_event_claim(frame, re->token);
  if (redraw)
    timui_request_redraw(app->ui);
  return true;
}

static inline bool sample_buf_insert_cp_(char *buf, size_t *len, size_t *cursor,
                                         size_t cap, uint32_t cp) {
  char utf8[4];
  int n;
  if (!buf || !len || !cursor || cp < 0x20u || cp == 0x7fu)
    return false;
  n = timui_utf8_encode(cp, utf8);
  if (n <= 0)
    return false;
  return sample_buf_insert_bytes_(buf, len, cursor, cap, utf8, (size_t)n,
                                  false);
}

static bool sample_buf_try_key_or_text_(SampleApp *app, char *buf, size_t *len,
                                        size_t *cursor, size_t cap,
                                        TimuiFrame *frame,
                                        const TimuiRoutedEvent *re,
                                        bool claim_all) {
  const TimuiEvent *ev = &re->event;
  bool edited = false;
  if (ev->kind == TIMUI_EVENT_KEY && ev->as.key.action != TIMUI_KEY_RELEASE)
    edited = sample_buf_edit_key_(buf, len, cursor, ev);
  else if (ev->kind == TIMUI_EVENT_TEXT)
    edited =
        sample_buf_insert_cp_(buf, len, cursor, cap, ev->as.text.codepoint);
  else
    return false;
  if (edited || claim_all || ev->kind == TIMUI_EVENT_TEXT)
    (void)timui_frame_event_claim(frame, re->token);
  if (edited)
    timui_request_redraw(app->ui);
  return edited || claim_all;
}

/* Write all of buf to fd without ever blocking past a 2 s deadline — the
 * turbo_c_clipboard_copy discipline (poll-sliced EINTR/EAGAIN retries under
 * one monotonic budget; a local constant for it, because the adapter's
 * TURBO_C_CLIPBOARD_TIMEOUT_MS and clipboard clock are host-only and this
 * header also builds under TURBO_C_NO_HOST). The library keeps the tty
 * O_NONBLOCK session-long, so a backpressured terminal makes write() fail
 * with EAGAIN instead of blocking, and a discarded single write() silently
 * truncated or dropped the OSC 52 copy under backpressure. Returns full
 * delivery only, so the caller can surface a clipboard failure instead of
 * pretending the copy succeeded. */
#define SAMPLE_OSC52_TIMEOUT_MS 2000u
static bool sample_write_all_bounded_(int fd, const char *buf, size_t len) {
  uint64_t deadline = turbo_c_add_ms_(timui_now_ms(), SAMPLE_OSC52_TIMEOUT_MS);
  size_t off = 0;
  while (off < len) {
    struct pollfd out = {fd, POLLOUT, 0};
    uint64_t now = timui_now_ms(), remaining;
    int timeout_ms;
    ssize_t written;
    if (now >= deadline)
      return false; /* a dead clock yields UINT64_MAX: fail bounded */
    remaining = deadline - now;
    timeout_ms = remaining > 1000u ? 1000 : (int)remaining;
    if (poll(&out, 1, timeout_ms) < 0) {
      if (errno == EINTR)
        continue;
      return false;
    }
    if (!out.revents)
      continue; /* poll slice elapsed; the loop head re-checks the deadline */
    written = write(fd, buf + off, len - off);
    if (written < 0) {
      if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
        continue;
      return false;
    }
    if (written == 0)
      return false;
    off += (size_t)written;
  }
  return true;
}

/* Copies text into app->ed.copied, syncs to the OS clipboard when available,
 * and emits OSC 52 to the terminal clipboard in an interactive TTY session. */
static void sample_ed_copy_to_clipboard_(SampleApp *app, const char *src,
                                         size_t len) {
  static const char b64[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  size_t copy_len;
  if (!app || !src || len == 0)
    return;
  copy_len = app->ed.copied_len =
      sample_copy_span_(app->ed.copied, sizeof(app->ed.copied), src, len);
  if (app->tty_session && !getenv("TIMUI_NO_OS_CLIPBOARD"))
    (void)turbo_c_clipboard_copy(app->ed.copied, copy_len);
  if (app->tty_session && isatty(STDOUT_FILENO)) {
    char osc[6000];
    size_t pos = 0, i = 0;
    memcpy(osc, "\033]52;c;", 7);
    pos = 7;
    while (i < copy_len && pos + 6 < sizeof(osc)) {
      unsigned int v = ((unsigned char)src[i]) << 16;
      int rem = (int)(copy_len - i);
      if (rem > 1)
        v |= ((unsigned char)src[i + 1]) << 8;
      if (rem > 2)
        v |= (unsigned char)src[i + 2];
      osc[pos++] = b64[(v >> 18) & 0x3fu];
      osc[pos++] = b64[(v >> 12) & 0x3fu];
      osc[pos++] = rem > 1 ? b64[(v >> 6) & 0x3fu] : '=';
      osc[pos++] = rem > 2 ? b64[v & 0x3fu] : '=';
      i += 3;
    }
    osc[pos++] = '\a';
    /* Never silent: a dropped or truncated OSC 52 must say so, not leave
     * the user copying into a clipboard that never received the bytes. */
    if (sample_write_all_bounded_(STDOUT_FILENO, osc, pos))
      sample_message_(app, "Copied from Ed chat to clipboard", false);
    else
      sample_message_(
          app, "Clipboard copy failed: terminal write incomplete or timed out",
          true);
    return;
  }
  sample_message_(app, "Copied from Ed chat to clipboard", false);
}

static void sample_ed_copy_selection_(SampleApp *app) {
  char buf[4096];
  size_t len = 0;
  int sx0, sy0, sx1, sy1, ry;
  if (!app->ed.sel_active)
    return;
  sample_ed_norm_sel_(app, &sx0, &sy0, &sx1, &sy1);
  for (ry = sy0; ry <= sy1; ++ry) {
    int r_idx = ry - app->ed.chat_row_top;
    if (r_idx < 0 || r_idx >= app->ed.chat_row_count)
      continue;
    const char *row_str = app->ed.chat_rows[r_idx];
    size_t rlen = strlen(row_str);
    int tx = app->ed.chat_row_x[r_idx];
    int c0 = (ry == sy0) ? (sx0 - tx) : 0;
    int c1 = (ry == sy1) ? (sx1 - tx) : 255;
    size_t off = 0;
    int col = 0;
    bool added_line = false;
    while (off < rlen) {
      size_t n = timui_grapheme_next(row_str, rlen, off);
      if (n <= off)
        break;
      int gw = timui_grapheme_width(row_str + off, n - off);
      if (gw < 0)
        gw = 0;
      if (col >= c0 && col <= c1 && len + (n - off) + 2 < sizeof(buf)) {
        memcpy(buf + len, row_str + off, n - off);
        len += (n - off);
        added_line = true;
      }
      col += gw;
      off = n;
    }
    if (added_line && ry < sy1 && len + 1 < sizeof(buf))
      buf[len++] = '\n';
  }
  if (len > 0) {
    buf[len] = '\0';
    sample_ed_copy_to_clipboard_(app, buf, len);
  }
}

static void sample_ed_copy_active_(SampleApp *app) {
  if (app->ed.sel_active)
    sample_ed_copy_selection_(app);
  else if (app->ed.len > 0)
    sample_ed_copy_to_clipboard_(app, app->ed.text, app->ed.len);
}

static void sample_ed_input_handle_(SampleApp *app, TimuiFrame *frame) {
  const TimuiRoutedEvent *events = NULL;
  size_t count = 0, i;
  TimuiRect pane, box;
  int chat_bot;
  if (timui_frame_events(frame, &events, &count) != TIMUI_OK || !events ||
      !count)
    return;
  pane = app->dock_layout.right.pane;
  box = sample_ed_input_rect_(app, pane, NULL, NULL, 0, NULL, NULL);
  chat_bot = box.h > 0 ? box.y : (pane.y + pane.h);
  for (i = 0; i < count; ++i) {
    TimuiEvent ev;
    if (events[i].claimed)
      continue;
    ev = events[i].event;
    if (app->dock_right && (app->ed.input_focused || app->ed.paste_active) &&
        sample_buf_try_paste_(app, app->ed.input, &app->ed.input_len,
                              &app->ed.input_cursor, sizeof(app->ed.input),
                              frame, &events[i], &app->ed.paste_active)) {
      app->ed.used = true;
      app->ed.input_focused = true;
      continue;
    }
    if (ev.kind == TIMUI_EVENT_MOUSE) {
      if (ev.as.mouse.wheel_y != 0 && app->dock_right &&
          sample_rect_contains_(pane, ev.as.mouse.x, ev.as.mouse.y)) {
        (void)timui_frame_event_claim(frame, events[i].token);
        if (app->right_pane == SAMPLE_RIGHT_UPLC) {
          int max_scroll =
              app->uplc_view.lines > 0
                  ? app->uplc_view.lines - sample_uplc_body_rows_(pane)
                  : 0;
          app->uplc_view.scroll -= ev.as.mouse.wheel_y * 2;
          if (app->uplc_view.scroll < 0)
            app->uplc_view.scroll = 0;
          if (app->uplc_view.scroll > max_scroll)
            app->uplc_view.scroll = max_scroll;
        } else {
          sample_ed_scroll_by_(app, -ev.as.mouse.wheel_y * 2);
        }
        timui_request_redraw(app->ui);
        continue;
      }
      if (app->ed.sel_dragging &&
          (ev.as.mouse.motion || ev.as.mouse.released)) {
        (void)timui_frame_event_claim(frame, events[i].token);
        if (ev.as.mouse.released || ev.as.mouse.button == 0) {
          app->ed.sel_end_x = ev.as.mouse.x;
          app->ed.sel_end_y = ev.as.mouse.y;
          app->ed.sel_active = (app->ed.sel_start_x != app->ed.sel_end_x ||
                                app->ed.sel_start_y != app->ed.sel_end_y);
        }
        if (ev.as.mouse.released || ev.as.mouse.button != 0) {
          app->ed.sel_dragging = false;
          if (app->ed.sel_active)
            sample_ed_copy_selection_(app);
        }
        timui_request_redraw(app->ui);
        continue;
      }
      if (ev.as.mouse.pressed && !ev.as.mouse.motion) {
        TimuiRect lp = app->dock_layout.left.pane;
        int btn_w = app->args.ascii ? 4 : 3;
        int lbtn_x = lp.x + lp.w - btn_w - 1;
        int rbtn_x = pane.x + pane.w - btn_w - 1;
        bool close_left =
            (ev.as.mouse.button == 0 && app->dock_left && lp.w >= 12 &&
             ev.as.mouse.y == lp.y && ev.as.mouse.x >= lbtn_x &&
             ev.as.mouse.x < lp.x + lp.w);
        bool close_right =
            (!close_left && ev.as.mouse.button == 0 && app->dock_right &&
             pane.w >= 10 && ev.as.mouse.y == pane.y &&
             ev.as.mouse.x >= rbtn_x && ev.as.mouse.x < pane.x + pane.w);
        if (close_left || close_right) {
          SampleModel model;
          TimuiBorlandDockSpec old_spec = sample_dock_spec_(app, app->desktop);
          (void)timui_frame_event_claim(frame, events[i].token);
          if (close_left)
            app->dock_left = false;
          else
            app->dock_right = app->ed.input_focused = false;
          if (sample_model_(app, &model)) {
            if (close_left)
              model.value.sidebar.focused = false;
            sample_dock_refit_(app, &model, old_spec);
            (void)timui_borland_workbench_editor_replace(app->workbench,
                                                         &model.value);
          }
          if (app->run_supported && app->ui)
            timui_full_redraw(app->ui);
          timui_request_redraw(app->ui);
          continue;
        }
        if (app->right_pane == SAMPLE_RIGHT_UPLC && app->dock_right &&
            ev.as.mouse.button == 0 &&
            sample_rect_contains_(pane, ev.as.mouse.x, ev.as.mouse.y)) {
          int row_rel = ev.as.mouse.y - (pane.y + 2);
          int rows = sample_uplc_body_rows_(pane);
          (void)timui_frame_event_claim(frame, events[i].token);
          app->ed.input_focused = false;
          if (app->uplc_view.text && row_rel >= 0 && row_rel < rows) {
            int row = app->uplc_view.scroll + row_rel;
            if (row >= 0 && row < app->uplc_view.lines && app->uplc_view.u2s &&
                app->uplc_view.u2s[row] >= 0)
              sample_uplc_jump_(app, app->uplc_view.u2s[row]);
          }
          timui_request_redraw(app->ui);
          continue;
        }
        if (app->dock_right &&
            (app->ed.used || app->ed.input_focused || app->run_supported ||
             app->tty_session) &&
            sample_rect_contains_(pane, ev.as.mouse.x, ev.as.mouse.y)) {
          (void)timui_frame_event_claim(frame, events[i].token);
          app->ed.used = true;
          app->ed.input_focused = true;
          if (ev.as.mouse.button == 1)
            (void)sample_paste_from_clipboard_(
                app, app->ed.input, &app->ed.input_len, &app->ed.input_cursor,
                sizeof(app->ed.input), false);
          else if (ev.as.mouse.button == 0) {
            app->ed.sel_active = false;
            if (ev.as.mouse.y > pane.y && ev.as.mouse.y < chat_bot) {
              app->ed.sel_dragging = true;
              app->ed.sel_start_x = app->ed.sel_end_x = ev.as.mouse.x;
              app->ed.sel_start_y = app->ed.sel_end_y = ev.as.mouse.y;
            }
          }
          timui_request_redraw(app->ui);
          continue;
        }
        if (ev.as.mouse.button == 0 &&
            (app->ed.input_focused || app->ed.sel_active)) {
          app->ed.input_focused = false;
          app->ed.sel_active = false;
          timui_request_redraw(app->ui);
        }
      }
    } else if (app->ed.input_focused && app->dock_right) {
      bool has_alt = false;
      char alt_ch = sample_event_alt_char_(&ev, &has_alt);
      if (alt_ch == 'a') {
        (void)timui_frame_event_claim(frame, events[i].token);
        continue;
      }
      if (alt_ch == 'c') {
        (void)timui_frame_event_claim(frame, events[i].token);
        sample_ed_copy_active_(app);
        timui_request_redraw(app->ui);
        continue;
      }
      if (has_alt ||
          (ev.kind == TIMUI_EVENT_KEY &&
           ev.as.key.action != TIMUI_KEY_RELEASE &&
           ev.as.key.key >= TIMUI_KEY_F1 && ev.as.key.key <= TIMUI_KEY_F12)) {
        app->ed.input_focused = false;
        timui_request_redraw(app->ui);
        continue;
      }

      if (ev.kind == TIMUI_EVENT_KEY && ev.as.key.action != TIMUI_KEY_RELEASE) {
        if (ev.as.key.key == TIMUI_KEY_ESCAPE) {
          (void)timui_frame_event_claim(frame, events[i].token);
          if (app->ed.sel_active)
            app->ed.sel_active = false;
          else
            app->ed.input_focused = false;
          timui_request_redraw(app->ui);
          continue;
        } else if ((ev.as.key.mods & (TIMUI_MOD_CTRL | TIMUI_MOD_SUPER)) &&
                   ((ev.as.key.codepoint | 0x20u) == 'c' ||
                    ev.as.key.codepoint == 0x03u) &&
                   (app->ed.sel_active || app->ed.input_len == 0)) {
          (void)timui_frame_event_claim(frame, events[i].token);
          sample_ed_copy_active_(app);
          timui_request_redraw(app->ui);
          continue;
        } else if ((ev.as.key.mods & TIMUI_MOD_CTRL) &&
                   ((ev.as.key.codepoint | 0x20u) == 'o' ||
                    ev.as.key.codepoint == 0x0fu)) {
          (void)timui_frame_event_claim(frame, events[i].token);
          app->ed.show_borders = !app->ed.show_borders;
          timui_request_redraw(app->ui);
          continue;
        } else if (ev.as.key.key == TIMUI_KEY_PAGE_UP ||
                   ev.as.key.key == TIMUI_KEY_PAGE_DOWN ||
                   ((ev.as.key.key == TIMUI_KEY_UP ||
                     ev.as.key.key == TIMUI_KEY_DOWN) &&
                    (app->ed.input_len == 0 ||
                     (ev.as.key.mods & (TIMUI_MOD_SHIFT | TIMUI_MOD_CTRL))))) {
          int step = (ev.as.key.key == TIMUI_KEY_PAGE_UP ||
                      ev.as.key.key == TIMUI_KEY_PAGE_DOWN)
                         ? 4
                         : 2;
          bool up = (ev.as.key.key == TIMUI_KEY_PAGE_UP ||
                     ev.as.key.key == TIMUI_KEY_UP);
          (void)timui_frame_event_claim(frame, events[i].token);
          sample_ed_scroll_by_(app, up ? -step : step);
          timui_request_redraw(app->ui);
          continue;
        } else if (ev.as.key.key == TIMUI_KEY_ENTER ||
                   ev.as.key.codepoint == '\r' || ev.as.key.codepoint == '\n') {
          (void)timui_frame_event_claim(frame, events[i].token);
          if (app->ed.input_len > 0) {
            SampleModel model;
            bool started = false;
            if (sample_model_(app, &model))
              started = sample_ed_start_query_(app, &model, app->ed.input,
                                               app->ed.input_len);
            if (started) {
              app->ed.input_len = app->ed.input_cursor = 0;
              app->ed.input[0] = '\0';
            }
            timui_request_redraw(app->ui);
          }
          continue;
        }
      }
      (void)sample_buf_try_key_or_text_(
          app, app->ed.input, &app->ed.input_len, &app->ed.input_cursor,
          sizeof(app->ed.input), frame, &events[i], false);
    }
  }
}

static void sample_console_seed_(SampleApp *app) {
  if (app->console.seeded)
    return;
  app->console.seeded = true;
  (void)sample_copy_str_(app->console.nick, sizeof(app->console.nick), "anon");
  const SampleFile *active_file = app->file_count > 0 ? &app->files[0] : NULL;
  SampleModel model;
  if (sample_model_(app, &model)) {
    SampleFile *f = NULL;
    (void)sample_active_editor_view_(app, &model, &f, NULL);
    if (f)
      active_file = f;
  }
  const SampleLanguageProfile *lang =
      sample_app_language_(app, active_file ? active_file->path : NULL);
  (void)sample_copy_str_(app->console.channel, sizeof(app->console.channel),
                         sample_lang_irc_channel_(lang));
  sample_console_push_(app, "*",
                       "Joined language channel — type a question, /nick "
                       "<name>, /join #<chan>, or /clear");
}

static int sample_console_toggle_(SampleApp *app, SampleModel *model,
                                  const TimuiBorlandWorkbenchAction *action) {
  app->console.visible = !app->console.visible;
  if (app->console.visible)
    sample_console_seed_(app);
  timui_request_redraw(app->ui);
  if (action)
    return sample_ack_(app, model, action, true) == TIMUI_BORLAND_OK;
  return 1;
}

static inline int sample_console_height_(int buf_h) {
  int h = buf_h - 3 < 12 ? buf_h - 3 : 12;
  return h < 4 ? 4 : h;
}

static void sample_console_handle_(SampleApp *app, TimuiFrame *frame) {
  const TimuiRoutedEvent *events = NULL;
  size_t count = 0, i;
  if (!app || timui_frame_events(frame, &events, &count) != TIMUI_OK ||
      !events || !count)
    return;
  TimuiCellBuffer *buffer = timui_frame_buffer(frame);
  int buf_w = buffer ? buffer->w : app->terminal_w;
  int buf_h = buffer ? buffer->h : app->terminal_h;
  int con_h = sample_console_height_(buf_h);
  TimuiRect con_rect = {0, 1, buf_w, con_h + 1};

  for (i = 0; i < count; ++i) {
    TimuiEvent ev;
    if (events[i].claimed)
      continue;
    ev = events[i].event;
    if (sample_event_alt_char_(&ev, NULL) == '`' ||
        (ev.kind == TIMUI_EVENT_KEY && ev.as.key.action != TIMUI_KEY_RELEASE &&
         ev.as.key.key == TIMUI_KEY_F12 && !app->args.demo &&
         (app->run_supported || app->tty_session))) {
      (void)timui_frame_event_claim(frame, events[i].token);
      sample_console_toggle_(app, NULL, NULL);
      continue;
    }

    if (!app->console.visible)
      continue;

    if (ev.kind == TIMUI_EVENT_MOUSE) {
      if (sample_rect_contains_(con_rect, ev.as.mouse.x, ev.as.mouse.y))
        (void)timui_frame_event_claim(frame, events[i].token);
      continue;
    }

    if (sample_buf_try_paste_(app, app->console.input, &app->console.input_len,
                              &app->console.input_cursor,
                              sizeof(app->console.input), frame, &events[i],
                              NULL))
      continue;

    if (ev.kind == TIMUI_EVENT_KEY && ev.as.key.action != TIMUI_KEY_RELEASE) {
      if (ev.as.key.key == TIMUI_KEY_ESCAPE) {
        (void)timui_frame_event_claim(frame, events[i].token);
        app->console.visible = false;
        timui_request_redraw(app->ui);
        continue;
      }
      if (ev.as.key.key == TIMUI_KEY_ENTER || ev.as.key.codepoint == '\r' ||
          ev.as.key.codepoint == '\n') {
        (void)timui_frame_event_claim(frame, events[i].token);
        if (app->console.input_len > 0) {
          const char *cmd = app->console.input;
          bool refused = false;
          while (*cmd == ' ')
            cmd++;
          if (strcmp(cmd, "/clear") == 0)
            app->console.line_count = 0;
          else if (strncmp(cmd, "/nick ", 6) == 0 ||
                   strncmp(cmd, "/join ", 6) == 0) {
            bool is_nick = (cmd[1] == 'n');
            const char *arg = cmd + 6;
            while (*arg == ' ')
              arg++;
            if (*arg) {
              char *dst = is_nick ? app->console.nick : app->console.channel;
              size_t dcap = is_nick ? sizeof(app->console.nick)
                                    : sizeof(app->console.channel);
              char msg[128];
              (void)sample_copy_str_(dst, dcap, arg);
              (void)snprintf(msg, sizeof(msg), "%s%s",
                             is_nick ? "You are now known as " : "Joined ",
                             dst);
              sample_console_push_(app, "*", msg);
            }
          } else {
            SampleModel model;
            const SampleModel *mp = sample_model_(app, &model) ? &model : NULL;
            if (sample_ed_start_query_(app, mp, app->console.input,
                                       app->console.input_len)) {
              sample_console_push_(app, app->console.nick, app->console.input);
              app->console.query_active = true;
            } else
              refused = true; /* Query in flight: keep the typed question. */
          }
          if (!refused) {
            app->console.input[0] = '\0';
            app->console.input_len = app->console.input_cursor = 0;
          }
          timui_request_redraw(app->ui);
        }
        continue;
      }
    }
    (void)sample_buf_try_key_or_text_(
        app, app->console.input, &app->console.input_len,
        &app->console.input_cursor, sizeof(app->console.input), frame,
        &events[i], true);
  }
}

static void sample_paint_console_(SampleApp *app, TimuiCellBuffer *buffer) {
  if (!app->console.visible || app->modal || !buffer || buffer->h < 5 ||
      buffer->w < 10)
    return;
  int con_h = sample_console_height_(buffer->h);

  TimuiStyle bg_st = {0xaaaaaau, 0x000000u, 0};
  TimuiRect fill_rc = {0, 1, buffer->w, con_h};
  timui_draw_fill(buffer, fill_rc, bg_st);

  int hist_rows = con_h - 1;
  size_t nlines = app->console.line_count;
  size_t skip = nlines > (size_t)hist_rows ? nlines - (size_t)hist_rows : 0;
  size_t vcount = nlines - skip;
  size_t r;
  for (r = 0; r < vcount; ++r) {
    int hy = 1 + (hist_rows - (int)vcount) + (int)r;
    const SampleIrcLine *line = &app->console.lines[skip + r];
    bool is_star = line->sender[0] == '*';
    bool is_ed = !is_star && strcmp(line->sender, "ed") == 0;
    TimuiStyle pfx_st = {is_star ? 0xffff55u : (is_ed ? 0x55ff55u : 0x55ffffu),
                         0x000000u, is_star ? 0 : TIMUI_ATTR_BOLD};
    TimuiStyle txt_st = {is_star ? 0xffff55u : (is_ed ? 0x55ff55u : 0xffffffu),
                         0x000000u, 0};
    char tag[32];
    const char *pfx =
        is_star ? "* "
                : (snprintf(tag, sizeof(tag), "<%s> ", line->sender), tag);
    size_t tlen = strlen(pfx);
    timui_draw_text(buffer, 1, hy, (TimuiStr){pfx, tlen}, pfx_st);
    if (buffer->w > 2 + (int)tlen)
      sample_draw_text_clipped_(buffer, 1 + (int)tlen, hy, line->text,
                                strlen(line->text),
                                (size_t)(buffer->w - 2 - (int)tlen), txt_st);
  }

  const char *chan = app->console.channel[0] ? app->console.channel
                                             : sample_lang_irc_channel_(NULL);
  char pbuf[128];
  (void)snprintf(pbuf, sizeof(pbuf), "[%s] %s > ",
                 app->console.nick[0] ? app->console.nick : "anon", chan);
  size_t plen = strlen(pbuf);
  TimuiStyle pst = {0xffff55u, 0x000000u, TIMUI_ATTR_BOLD};
  timui_draw_text(buffer, 1, con_h, (TimuiStr){pbuf, plen}, pst);

  int in_x = 1 + (int)plen;
  int in_w = buffer->w - in_x - 1;
  if (in_w > 0) {
    TimuiStyle cur_st = bg_st;
    cur_st.attrs ^= TIMUI_ATTR_REVERSE;
    sample_draw_scrolled_input_(buffer, in_x, con_h, in_w, app->console.input,
                                app->console.input_len,
                                app->console.input_cursor, bg_st, true, cur_st);
  }

  int bar_y = 1 + con_h;
  TimuiStyle bar_st = {0x00aaaau, 0x000000u, 0};
  TimuiStyle title_st = {0xffffffu, 0x000000u, TIMUI_ATTR_BOLD};
  const char *bar_glyph = app->args.ascii ? "=" : "\342\225\220";
  size_t bg_len = app->args.ascii ? 1u : 3u;
  int x;
  for (x = 0; x < buffer->w; ++x)
    timui_draw_text(buffer, x, bar_y, (TimuiStr){bar_glyph, bg_len}, bar_st);

  char title_buf[160];
  (void)snprintf(title_buf, sizeof(title_buf),
                 "[ %s | IRC/SimpleX Drop-Down Console (F12 / Alt-`) ]", chan);
  size_t tlen = strlen(title_buf);
  if ((int)tlen + 4 <= buffer->w)
    timui_draw_text(buffer, 3, bar_y, (TimuiStr){title_buf, tlen}, title_st);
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
    if (sample_buf_try_paste_(app, app->ed.cfg_buf[fld], &app->ed.cfg_len[fld],
                              &app->ed.cfg_cursor[fld],
                              sizeof(app->ed.cfg_buf[fld]), frame, &events[i],
                              &app->ed.paste_active))
      continue;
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
      continue;
    }
    char alt_ch = sample_event_alt_char_(&ev, NULL);
    if (alt_ch != 0) {
      (void)timui_frame_event_claim(frame, events[i].token);
      if (alt_ch == 'e' || alt_ch == 'a' || alt_ch == 'm') {
        app->ed.config_field = alt_ch == 'e' ? 0 : (alt_ch == 'a' ? 1 : 2);
        timui_request_redraw(app->ui);
      }
      continue;
    }
    if (ev.kind == TIMUI_EVENT_KEY && ev.as.key.action != TIMUI_KEY_RELEASE) {
      if (sample_modal_dismiss_key_(&ev))
        break;
      if (ev.as.key.key == TIMUI_KEY_TAB || ev.as.key.key == TIMUI_KEY_DOWN ||
          ev.as.key.key == TIMUI_KEY_UP) {
        int delta = (ev.as.key.key == TIMUI_KEY_UP ||
                     (ev.as.key.mods & TIMUI_MOD_SHIFT))
                        ? 2
                        : 1;
        app->ed.config_field = (fld + delta) % 3;
        (void)timui_frame_event_claim(frame, events[i].token);
        timui_request_redraw(app->ui);
        continue;
      }
    }
    (void)sample_buf_try_key_or_text_(
        app, app->ed.cfg_buf[fld], &app->ed.cfg_len[fld],
        &app->ed.cfg_cursor[fld], sizeof(app->ed.cfg_buf[fld]), frame,
        &events[i], false);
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
    int f_idx;
    int lx = mw->rect.x + 3;
    int vx = mw->rect.x + 14;
    int vw = mw->rect.w - 17;
    if (vw < 8)
      vw = 8;
    (void)sample_card_fill_interior_(buffer, mw);
    for (f_idx = 0; f_idx < 3; ++f_idx) {
      int fy = mw->rect.y + 2 + f_idx * 2;
      bool active = (app->ed.config_field == f_idx);
      TimuiStyle val_st = {0xffffffu, active ? 0x00aaaau : 0x0000aau,
                           active ? TIMUI_ATTR_BOLD : 0};
      TimuiStyle cur_st = val_st;
      cur_st.attrs ^= TIMUI_ATTR_REVERSE;
      sample_draw_hotkey_label_(buffer, lx, fy, labels[f_idx],
                                SAMPLE_CARD_BOLD_STYLE);
      timui_draw_fill(buffer, (TimuiRect){vx, fy, vw, 1}, val_st);
      sample_draw_scrolled_input_(
          buffer, vx, fy, vw, app->ed.cfg_buf[f_idx], app->ed.cfg_len[f_idx],
          app->ed.cfg_cursor[f_idx], val_st, active, cur_st);
    }
    if (mw->rect.w > 20)
      sample_draw_text_clipped_(buffer, lx, mw->rect.y + 7, hint,
                                sizeof(hint) - 1u, (size_t)(mw->rect.w - 6),
                                SAMPLE_CARD_BASE_STYLE);
  }
}

/* --- Unified 4-tab Chain dialog (native Turbo Vision cell grid) ----------
 * Rendered into TimuiCellBuffer in BOTH builds from app->chain; web JS
 * executes backend requests only (zero dialog HTML). Tabs: 1 Wallet,
 * 2 Deploy, 3 Interact, 4 Raw Tx. Switch via mouse click, Alt+1..4,
 * F5/F6, or Ctrl+Tab. Tab/Shift+Tab cycles fields+buttons; Enter/Space
 * activates; Esc falls through to the workbench modal-cancel close. */
enum {
  SAMPLE_CHAIN_CTL_TEXT = 0,
  SAMPLE_CHAIN_CTL_WALLETS,
  SAMPLE_CHAIN_CTL_NET,
  SAMPLE_CHAIN_CTL_TRANSPORT,
  SAMPLE_CHAIN_CTL_MODE,
  SAMPLE_CHAIN_CTL_CHECK,
  SAMPLE_CHAIN_CTL_BUTTON
};
enum {
  SAMPLE_CHAIN_CTL_RAW = -4,
  SAMPLE_CHAIN_CTL_USE_REF = -3,
  SAMPLE_CHAIN_CTL_REQ_SIGNER = -2
};
typedef struct {
  int kind;
  int field; /* SAMPLE_CHAIN_F_* / ctl sentinels / button action */
  const char *label;
} SampleChainControl;
#ifdef TURBO_C_NO_HOST
static const SampleChainControl sample_chain_ctl_wallet_web_[] = {
    {SAMPLE_CHAIN_CTL_WALLETS, 0, "Wallets"},
    {SAMPLE_CHAIN_CTL_NET, 0, "Network"},
    {SAMPLE_CHAIN_CTL_TRANSPORT, 0, "Submit via"},
    {SAMPLE_CHAIN_CTL_BUTTON, SAMPLE_CHAIN_ACT_CONNECT, "Connect"},
    {SAMPLE_CHAIN_CTL_BUTTON, SAMPLE_CHAIN_ACT_REFRESH, "Refresh"},
    {SAMPLE_CHAIN_CTL_BUTTON, SAMPLE_CHAIN_ACT_DISCONNECT, "Disconnect"},
    {SAMPLE_CHAIN_CTL_BUTTON, SAMPLE_CHAIN_ACT_CLOSE, "Close"}};
#else
static const SampleChainControl sample_chain_ctl_wallet_native_[] = {
    {SAMPLE_CHAIN_CTL_TEXT, SAMPLE_CHAIN_F_SKEY, ".skey Path"},
    {SAMPLE_CHAIN_CTL_NET, 0, "Network"},
    {SAMPLE_CHAIN_CTL_TEXT, SAMPLE_CHAIN_F_SUBMIT_URL, "Submit URL"},
    {SAMPLE_CHAIN_CTL_BUTTON, SAMPLE_CHAIN_ACT_CONNECT, "Connect"},
    {SAMPLE_CHAIN_CTL_BUTTON, SAMPLE_CHAIN_ACT_DISCONNECT, "Disconnect"},
    {SAMPLE_CHAIN_CTL_BUTTON, SAMPLE_CHAIN_ACT_CLOSE, "Close"}};
#endif
static const SampleChainControl sample_chain_ctl_deploy_web_[] = {
    {SAMPLE_CHAIN_CTL_MODE, 0, "Mode"},
    {SAMPLE_CHAIN_CTL_TEXT, SAMPLE_CHAIN_F_AMOUNT, "Amount"},
    {SAMPLE_CHAIN_CTL_TEXT, SAMPLE_CHAIN_F_DEPLOY_DATUM, "Datum"},
    {SAMPLE_CHAIN_CTL_NET, 0, "Network"},
    {SAMPLE_CHAIN_CTL_BUTTON, SAMPLE_CHAIN_ACT_RECOMPILE, "Recompile"},
    {SAMPLE_CHAIN_CTL_BUTTON, SAMPLE_CHAIN_ACT_DEPLOY_LOCK, "Deploy"},
    {SAMPLE_CHAIN_CTL_BUTTON, SAMPLE_CHAIN_ACT_EXPORT, "Export .plutus"},
    {SAMPLE_CHAIN_CTL_BUTTON, SAMPLE_CHAIN_ACT_CLOSE, "Close"}};
static const SampleChainControl sample_chain_ctl_deploy_native_[] = {
    {SAMPLE_CHAIN_CTL_MODE, 0, "Mode"},
    {SAMPLE_CHAIN_CTL_TEXT, SAMPLE_CHAIN_F_AMOUNT, "Amount"},
    {SAMPLE_CHAIN_CTL_TEXT, SAMPLE_CHAIN_F_DEPLOY_DATUM, "Datum"},
    {SAMPLE_CHAIN_CTL_NET, 0, "Network"},
    {SAMPLE_CHAIN_CTL_TEXT, SAMPLE_CHAIN_F_DEPLOY_PLUTUS, ".plutus"},
    {SAMPLE_CHAIN_CTL_TEXT, SAMPLE_CHAIN_F_DEPLOY_CHANGE, "Change"},
    {SAMPLE_CHAIN_CTL_BUTTON, SAMPLE_CHAIN_ACT_RECOMPILE, "Recompile"},
    {SAMPLE_CHAIN_CTL_BUTTON, SAMPLE_CHAIN_ACT_DEPLOY_LOCK, "Deploy"},
    {SAMPLE_CHAIN_CTL_BUTTON, SAMPLE_CHAIN_ACT_EXPORT, "Export .plutus"},
    {SAMPLE_CHAIN_CTL_BUTTON, SAMPLE_CHAIN_ACT_CLOSE, "Close"}};
static const SampleChainControl sample_chain_ctl_interact_[] = {
    {SAMPLE_CHAIN_CTL_TEXT, SAMPLE_CHAIN_F_UTXO, "UTxO"},
    {SAMPLE_CHAIN_CTL_TEXT, SAMPLE_CHAIN_F_LOVELACE, "Lovelace"},
    {SAMPLE_CHAIN_CTL_TEXT, SAMPLE_CHAIN_F_SPEND_DATUM, "Datum"},
    {SAMPLE_CHAIN_CTL_TEXT, SAMPLE_CHAIN_F_REDEEMER, "Redeemer"},
    {SAMPLE_CHAIN_CTL_TEXT, SAMPLE_CHAIN_F_RECIPIENT, "Recipient"},
    {SAMPLE_CHAIN_CTL_CHECK, SAMPLE_CHAIN_CTL_REQ_SIGNER, "Req Signer"},
    {SAMPLE_CHAIN_CTL_CHECK, SAMPLE_CHAIN_CTL_USE_REF, "Ref Script"},
    {SAMPLE_CHAIN_CTL_TEXT, SAMPLE_CHAIN_F_REF_UTXO, "Ref UTxO"},
    {SAMPLE_CHAIN_CTL_TEXT, SAMPLE_CHAIN_F_SLOTS, "Slots"},
    {SAMPLE_CHAIN_CTL_BUTTON, SAMPLE_CHAIN_ACT_TEST_CEK, "Test Local CEK"},
    {SAMPLE_CHAIN_CTL_BUTTON, SAMPLE_CHAIN_ACT_SPEND, "Spend On-Chain"},
    {SAMPLE_CHAIN_CTL_BUTTON, SAMPLE_CHAIN_ACT_CLOSE, "Close"}};
#ifdef TURBO_C_NO_HOST
static const SampleChainControl sample_chain_ctl_raw_web_[] = {
    {SAMPLE_CHAIN_CTL_TEXT, SAMPLE_CHAIN_CTL_RAW, "Tx Input"},
    {SAMPLE_CHAIN_CTL_NET, 0, "Network"},
    {SAMPLE_CHAIN_CTL_TRANSPORT, 0, "Transport"},
    {SAMPLE_CHAIN_CTL_BUTTON, SAMPLE_CHAIN_ACT_SUBMIT_RAW, "Sign & Submit"},
    {SAMPLE_CHAIN_CTL_BUTTON, SAMPLE_CHAIN_ACT_LOAD_FILE, "Load File..."},
    {SAMPLE_CHAIN_CTL_BUTTON, SAMPLE_CHAIN_ACT_CLOSE, "Close"}};
#else
static const SampleChainControl sample_chain_ctl_raw_native_[] = {
    {SAMPLE_CHAIN_CTL_TEXT, SAMPLE_CHAIN_CTL_RAW, "Tx File"},
    {SAMPLE_CHAIN_CTL_NET, 0, "Network"},
    {SAMPLE_CHAIN_CTL_TEXT, SAMPLE_CHAIN_F_SUBMIT_URL, "Submit URL"},
    {SAMPLE_CHAIN_CTL_BUTTON, SAMPLE_CHAIN_ACT_SUBMIT_RAW, "Sign & Submit"},
    {SAMPLE_CHAIN_CTL_BUTTON, SAMPLE_CHAIN_ACT_CLOSE, "Close"}};
#endif
static const SampleChainControl *sample_chain_controls_(const SampleApp *app,
                                                        int *count) {
  const SampleChainControl *t = NULL;
  int n = 0;
  switch (app->chain.tab) {
  case SAMPLE_CHAIN_TAB_DEPLOY:
#ifdef TURBO_C_NO_HOST
    t = sample_chain_ctl_deploy_web_;
    n = (int)(sizeof sample_chain_ctl_deploy_web_ /
              sizeof sample_chain_ctl_deploy_web_[0]);
#else
    t = sample_chain_ctl_deploy_native_;
    n = (int)(sizeof sample_chain_ctl_deploy_native_ /
              sizeof sample_chain_ctl_deploy_native_[0]);
#endif
    break;
  case SAMPLE_CHAIN_TAB_INTERACT:
    t = sample_chain_ctl_interact_;
    n = (int)(sizeof sample_chain_ctl_interact_ /
              sizeof sample_chain_ctl_interact_[0]);
    break;
  case SAMPLE_CHAIN_TAB_RAW:
#ifdef TURBO_C_NO_HOST
    t = sample_chain_ctl_raw_web_;
    n = (int)(sizeof sample_chain_ctl_raw_web_ /
              sizeof sample_chain_ctl_raw_web_[0]);
#else
    t = sample_chain_ctl_raw_native_;
    n = (int)(sizeof sample_chain_ctl_raw_native_ /
              sizeof sample_chain_ctl_raw_native_[0]);
#endif
    break;
  default:
#ifdef TURBO_C_NO_HOST
    t = sample_chain_ctl_wallet_web_;
    n = (int)(sizeof sample_chain_ctl_wallet_web_ /
              sizeof sample_chain_ctl_wallet_web_[0]);
#else
    t = sample_chain_ctl_wallet_native_;
    n = (int)(sizeof sample_chain_ctl_wallet_native_ /
              sizeof sample_chain_ctl_wallet_native_[0]);
#endif
    break;
  }
  if (count)
    *count = n;
  return t;
}
static int sample_chain_ctl_height_(const SampleApp *app,
                                    const SampleChainControl *ctl) {
  int h = 1;
  if (ctl->kind == SAMPLE_CHAIN_CTL_WALLETS)
    h = (app->chain.wallet_count == 0
             ? 1
             : (app->chain.wallet_count > 4 ? 4 : app->chain.wallet_count)) +
        2; /* wallet status lines inside the control */
#ifndef TURBO_C_NO_HOST
  if (ctl->kind == SAMPLE_CHAIN_CTL_TEXT && ctl->field == SAMPLE_CHAIN_F_SKEY)
    h = 2; /* live key-type readout row */
#endif
  if (app->chain.tab == SAMPLE_CHAIN_TAB_INTERACT &&
      ctl->field == SAMPLE_CHAIN_F_SLOTS)
    h = 2; /* CEK readout row */
  return h < 1 ? 1 : h;
}
static int sample_chain_content_y_(const SampleApp *app, const TimuiRect *r) {
  return r->y + 3 + (app->chain.tab == SAMPLE_CHAIN_TAB_DEPLOY ? 3 : 0);
}
static TimuiRect sample_chain_control_rect_(const SampleApp *app,
                                            const TimuiRect *mw, int idx) {
  int count = 0, i, y = sample_chain_content_y_(app, mw);
  int btn_x = mw->x + 3;
  TimuiRect out = {0, 0, 0, 0};
  const SampleChainControl *ctls = sample_chain_controls_(app, &count);
  for (i = 0; i < count; ++i) {
    const SampleChainControl *c = &ctls[i];
    if (c->kind == SAMPLE_CHAIN_CTL_BUTTON) {
      int w = (int)strlen(c->label) + 4;
      if (i == idx) {
        out = (TimuiRect){btn_x, y, w, 1};
        return out;
      }
      btn_x += w + 1;
      continue;
    }
    if (i == idx) {
      out = (TimuiRect){mw->x + 3, y, mw->w - 6,
                        sample_chain_ctl_height_(app, c)};
      return out;
    }
    y += sample_chain_ctl_height_(app, c);
  }
  return out;
}
static TimuiRect sample_chain_tab_rect_(const TimuiRect *mw, int tab) {
  static const char *const kLabels[4] = {"1 Wallet", "2 Deploy", "3 Interact",
                                         "4 Raw Tx"};
  int x = mw->x + 2, t;
  TimuiRect out = {0, 0, 0, 0};
  for (t = 0; t < 4; ++t) {
    int w = (int)strlen(kLabels[t]) + 2;
    if (t == tab) {
      out = (TimuiRect){x, mw->y + 1, w, 1};
      return out;
    }
    x += w + 1;
  }
  return out;
}
static int sample_chain_effective_action_(const SampleApp *app, int act) {
  if (act == SAMPLE_CHAIN_ACT_DEPLOY_LOCK && app->chain.deploy_mode == 1)
    return SAMPLE_CHAIN_ACT_DEPLOY_REF;
  return act;
}
static int sample_chain_primary_action_(const SampleApp *app) {
  switch (app->chain.tab) {
  case SAMPLE_CHAIN_TAB_DEPLOY:
    return sample_chain_effective_action_(app, SAMPLE_CHAIN_ACT_DEPLOY_LOCK);
  case SAMPLE_CHAIN_TAB_INTERACT:
    return SAMPLE_CHAIN_ACT_SPEND;
  case SAMPLE_CHAIN_TAB_RAW:
    return SAMPLE_CHAIN_ACT_SUBMIT_RAW;
  default:
    return SAMPLE_CHAIN_ACT_CONNECT;
  }
}
static void sample_chain_disarm_mainnet_(SampleApp *app) {
  app->chain.mainnet_armed = false;
  app->chain.armed_tx[0] = '\0';
  app->chain.armed_network[0] = '\0';
}
static void sample_chain_cycle_control_(SampleApp *app,
                                        const SampleChainControl *ctl,
                                        int dir) {
  if (ctl->kind == SAMPLE_CHAIN_CTL_NET) {
    const char *next = sample_chain_network_cycle_(
        app->chain.network[0] ? app->chain.network : "preprod", dir);
    (void)sample_copy_str_(app->chain.network, sizeof app->chain.network, next);
    sample_chain_disarm_mainnet_(app);
  } else if (ctl->kind == SAMPLE_CHAIN_CTL_TRANSPORT) {
    app->chain.transport = app->chain.transport == 1 ? 0 : 1;
  } else if (ctl->kind == SAMPLE_CHAIN_CTL_MODE) {
    app->chain.deploy_mode = app->chain.deploy_mode == 1 ? 0 : 1;
    sample_chain_disarm_mainnet_(app);
  }
}
static void sample_chain_toggle_check_(SampleApp *app,
                                       const SampleChainControl *ctl) {
  if (ctl->field == SAMPLE_CHAIN_CTL_REQ_SIGNER)
    app->chain.req_signer = !app->chain.req_signer;
  else if (ctl->field == SAMPLE_CHAIN_CTL_USE_REF)
    app->chain.use_ref = !app->chain.use_ref;
}
static void sample_chain_activate_control_(SampleApp *app, int idx) {
  int count = 0;
  const SampleChainControl *ctls = sample_chain_controls_(app, &count);
  const SampleChainControl *ctl;
  if (idx < 0 || idx >= count)
    return;
  ctl = &ctls[idx];
  switch (ctl->kind) {
  case SAMPLE_CHAIN_CTL_BUTTON:
    if (ctl->field != SAMPLE_CHAIN_ACT_CLOSE)
      (void)sample_chain_button_(
          app, sample_chain_effective_action_(app, ctl->field));
    break;
  case SAMPLE_CHAIN_CTL_NET:
  case SAMPLE_CHAIN_CTL_TRANSPORT:
  case SAMPLE_CHAIN_CTL_MODE:
    sample_chain_cycle_control_(app, ctl, 1);
    break;
  case SAMPLE_CHAIN_CTL_CHECK:
    sample_chain_toggle_check_(app, ctl);
    break;
  case SAMPLE_CHAIN_CTL_WALLETS:
    (void)sample_chain_button_(app, SAMPLE_CHAIN_ACT_CONNECT);
    break;
  default:
    (void)sample_chain_button_(app, sample_chain_primary_action_(app));
    break;
  }
  if (app->ui)
    timui_request_redraw(app->ui);
}
static void sample_chain_switch_tab_(SampleApp *app, int tab) {
  static const int kKind[4] = {
      SAMPLE_CHAIN_DIALOG_CONNECT, SAMPLE_CHAIN_DIALOG_DEPLOY,
      SAMPLE_CHAIN_DIALOG_INTERACT, SAMPLE_CHAIN_DIALOG_SUBMIT};
  if (tab < 0 || tab > 3)
    return;
  app->chain.tab = tab;
  app->chain.dialog_kind = kKind[tab];
  app->chain.focus = 0;
  sample_chain_tab_enter_(app);
  if (app->ui)
    timui_request_redraw(app->ui);
}
static int sample_chain_close_direct_(SampleApp *app) {
  SampleModel model;
  if (!app->modal || !app->path_document || !sample_model_(app, &model))
    return 0;
  sample_remove_modal_(app, &model);
  ++model.value.workspace.epoch;
  if (timui_borland_workbench_editor_replace(app->workbench, &model.value) !=
      TIMUI_BORLAND_OK)
    return 0;
  sample_close_modal_(app);
  if (app->ui)
    timui_request_redraw(app->ui);
  return 1;
}
static int sample_chain_ctl_at_(const SampleApp *app, const TimuiRect *mw,
                                int mx, int my) {
  int count = 0, i;
  (void)sample_chain_controls_(app, &count);
  for (i = 0; i < count; ++i) {
    TimuiRect r = sample_chain_control_rect_(app, mw, i);
    if (r.w > 0 && mx >= r.x && mx < r.x + r.w && my >= r.y && my < r.y + r.h)
      return i;
  }
  return -1;
}
static int sample_chain_field_ptrs_(SampleApp *app, int field, char **buf,
                                    size_t *len, size_t *cursor, size_t *cap) {
  if (field == SAMPLE_CHAIN_CTL_RAW) {
    *buf = app->chain.raw_tx;
    *len = app->chain.raw_len;
    *cursor = app->chain.raw_cursor;
    *cap = sizeof app->chain.raw_tx;
    return 1;
  }
  if (field < 0 || field >= SAMPLE_CHAIN_F_COUNT)
    return 0;
  *buf = app->chain.f_buf[field];
  *len = app->chain.f_len[field];
  *cursor = app->chain.f_cursor[field];
  *cap = sizeof app->chain.f_buf[field];
  return 1;
}
static bool sample_chain_ctl_disabled_(const SampleApp *app,
                                       const SampleChainControl *ctl) {
  if (app->chain.tab == SAMPLE_CHAIN_TAB_DEPLOY &&
      app->chain.deploy_mode == 1 &&
      (ctl->field == SAMPLE_CHAIN_F_AMOUNT ||
       ctl->field == SAMPLE_CHAIN_F_DEPLOY_DATUM))
    return true;
  if (ctl->field == SAMPLE_CHAIN_F_REF_UTXO && !app->chain.use_ref)
    return true;
  return false;
}
static void sample_chain_config_handle_(SampleApp *app, TimuiFrame *frame) {
  const TimuiRoutedEvent *events = NULL;
  size_t count = 0, i;
  TimuiRect card_rect = {0, 0, 0, 0};
  if (!app->chain.dialog_visible ||
      timui_frame_events(frame, &events, &count) != TIMUI_OK || !events ||
      !count)
    return;
  {
    SampleModel model;
    if (app->workbench && sample_model_(app, &model) &&
        model.value.workspace.window_count > 0)
      card_rect = model.windows[model.value.workspace.window_count - 1u].rect;
  }
  for (i = 0; i < count; ++i) {
    TimuiEvent ev;
    int nctl = 0, focus;
    const SampleChainControl *ctls;
    const SampleChainControl *ctl;
    if (events[i].claimed)
      continue;
    ev = events[i].event;
    ctls = sample_chain_controls_(app, &nctl);
    if (!nctl)
      return;
    if (app->chain.focus < 0 || app->chain.focus >= nctl)
      app->chain.focus = 0;
    focus = app->chain.focus;
    ctl = &ctls[focus];
    /* Paste into the focused text field (Ctrl+V / bracketed paste). */
    if (ctl->kind == SAMPLE_CHAIN_CTL_TEXT) {
      char *buf;
      size_t len, cursor, cap;
      if (sample_chain_field_ptrs_(app, ctl->field, &buf, &len, &cursor,
                                   &cap) &&
          sample_buf_try_paste_(app, buf, &len, &cursor, cap, frame, &events[i],
                                &app->ed.paste_active)) {
        if (ctl->field == SAMPLE_CHAIN_CTL_RAW) {
          app->chain.raw_len = len;
          app->chain.raw_cursor = cursor;
        } else {
          app->chain.f_len[ctl->field] = len;
          app->chain.f_cursor[ctl->field] = cursor;
        }
        continue;
      }
    }
    if (ev.kind == TIMUI_EVENT_MOUSE) {
      if (ev.as.mouse.pressed && !ev.as.mouse.motion && card_rect.w >= 36 &&
          card_rect.h >= 11) {
        int t, idx;
        bool hit = false;
        for (t = 0; t < 4; ++t) {
          TimuiRect tr = sample_chain_tab_rect_(&card_rect, t);
          if (ev.as.mouse.y == tr.y && ev.as.mouse.x >= tr.x &&
              ev.as.mouse.x < tr.x + tr.w) {
            (void)timui_frame_event_claim(frame, events[i].token);
            sample_chain_switch_tab_(app, t);
            hit = true;
            break;
          }
        }
        if (hit)
          continue;
        if (ev.as.mouse.wheel_y != 0 && ctl->kind == SAMPLE_CHAIN_CTL_WALLETS &&
            app->chain.wallet_count > 0) {
          int sel = app->chain.wallet_sel + (ev.as.mouse.wheel_y < 0 ? 1 : -1);
          if (sel < 0)
            sel = 0;
          if (sel >= app->chain.wallet_count)
            sel = app->chain.wallet_count - 1;
          app->chain.wallet_sel = sel;
          (void)timui_frame_event_claim(frame, events[i].token);
          timui_request_redraw(app->ui);
          continue;
        }
        idx =
            sample_chain_ctl_at_(app, &card_rect, ev.as.mouse.x, ev.as.mouse.y);
        if (idx >= 0) {
          const SampleChainControl *c = &ctls[idx];
          TimuiRect r = sample_chain_control_rect_(app, &card_rect, idx);
          (void)timui_frame_event_claim(frame, events[i].token);
          app->chain.focus = idx;
          if (c->kind == SAMPLE_CHAIN_CTL_WALLETS) {
            int rows = app->chain.wallet_count;
            int sel = ev.as.mouse.y - r.y;
            if (sel >= 0 && sel < rows)
              app->chain.wallet_sel = sel;
          } else if (c->kind == SAMPLE_CHAIN_CTL_NET ||
                     c->kind == SAMPLE_CHAIN_CTL_TRANSPORT ||
                     c->kind == SAMPLE_CHAIN_CTL_MODE) {
            sample_chain_cycle_control_(
                app, c, (ev.as.mouse.mods & TIMUI_MOD_SHIFT) ? -1 : 1);
          } else if (c->kind == SAMPLE_CHAIN_CTL_CHECK) {
            sample_chain_toggle_check_(app, c);
          } else if (c->kind == SAMPLE_CHAIN_CTL_BUTTON) {
            if (c->field == SAMPLE_CHAIN_ACT_CLOSE)
              (void)sample_chain_close_direct_(app);
            else
              (void)sample_chain_button_(
                  app, sample_chain_effective_action_(app, c->field));
          }
          timui_request_redraw(app->ui);
        }
      }
      continue;
    }
    {
      char alt_ch = sample_event_alt_char_(&ev, NULL);
      uint32_t cp = ev.kind == TIMUI_EVENT_KEY    ? ev.as.key.codepoint
                    : ev.kind == TIMUI_EVENT_TEXT ? ev.as.text.codepoint
                                                  : 0;
      bool has_alt = ev.kind == TIMUI_EVENT_KEY &&
                     (ev.as.key.mods & TIMUI_MOD_ALT) != 0 && alt_ch != 0;
      if ((alt_ch >= '1' && alt_ch <= '4') ||
          (ev.kind == TIMUI_EVENT_KEY && (ev.as.key.mods & TIMUI_MOD_ALT) &&
           cp >= '1' && cp <= '4')) {
        int t = ((alt_ch >= '1' && alt_ch <= '4') ? alt_ch : (char)cp) - '1';
        (void)timui_frame_event_claim(frame, events[i].token);
        sample_chain_switch_tab_(app, t);
        continue;
      }
      (void)has_alt;
    }
    if (ev.kind == TIMUI_EVENT_KEY && ev.as.key.action != TIMUI_KEY_RELEASE) {
      bool ctrl = (ev.as.key.mods & TIMUI_MOD_CTRL) != 0;
      bool shift = (ev.as.key.mods & TIMUI_MOD_SHIFT) != 0;
      uint32_t kcp = ev.as.key.codepoint;
      if (ev.as.key.key == TIMUI_KEY_ESCAPE)
        break; /* unclaimed: workbench modal-cancel closes the dialog */
      if (ev.as.key.key == TIMUI_KEY_F5 || ev.as.key.key == TIMUI_KEY_F6) {
        int t = app->chain.tab + (ev.as.key.key == TIMUI_KEY_F6 ? 1 : 3);
        (void)timui_frame_event_claim(frame, events[i].token);
        sample_chain_switch_tab_(app, t % 4);
        continue;
      }
      if (ev.as.key.key == TIMUI_KEY_TAB && ctrl) {
        (void)timui_frame_event_claim(frame, events[i].token);
        sample_chain_switch_tab_(app, (app->chain.tab + 1) % 4);
        continue;
      }
      if (ev.as.key.key == TIMUI_KEY_ENTER) {
        if (ctl->kind == SAMPLE_CHAIN_CTL_BUTTON &&
            ctl->field == SAMPLE_CHAIN_ACT_CLOSE)
          break; /* unclaimed: workbench Enter -> dialog submit closes */
        (void)timui_frame_event_claim(frame, events[i].token);
        sample_chain_activate_control_(app, focus);
        continue;
      }
      if (kcp == ' ' && ctl->kind != SAMPLE_CHAIN_CTL_TEXT) {
        (void)timui_frame_event_claim(frame, events[i].token);
        sample_chain_activate_control_(app, focus);
        continue;
      }
      if (ev.as.key.key == TIMUI_KEY_TAB) {
        int next = focus + (shift ? nctl - 1 : 1);
        (void)timui_frame_event_claim(frame, events[i].token);
        app->chain.focus = next % nctl;
        timui_request_redraw(app->ui);
        continue;
      }
      if (ev.as.key.key == TIMUI_KEY_DOWN || ev.as.key.key == TIMUI_KEY_UP) {
        int dir = ev.as.key.key == TIMUI_KEY_DOWN ? 1 : -1;
        (void)timui_frame_event_claim(frame, events[i].token);
        if (ctl->kind == SAMPLE_CHAIN_CTL_WALLETS &&
            app->chain.wallet_count > 0) {
          int sel = app->chain.wallet_sel + dir;
          if (sel < 0)
            sel = 0;
          if (sel >= app->chain.wallet_count)
            sel = app->chain.wallet_count - 1;
          app->chain.wallet_sel = sel;
        } else {
          int next = focus + dir;
          if (next < 0)
            next = nctl - 1;
          app->chain.focus = next % nctl;
        }
        timui_request_redraw(app->ui);
        continue;
      }
      if (ev.as.key.key == TIMUI_KEY_LEFT || ev.as.key.key == TIMUI_KEY_RIGHT) {
        int dir = ev.as.key.key == TIMUI_KEY_RIGHT ? 1 : -1;
        if (ctl->kind == SAMPLE_CHAIN_CTL_NET ||
            ctl->kind == SAMPLE_CHAIN_CTL_TRANSPORT ||
            ctl->kind == SAMPLE_CHAIN_CTL_MODE) {
          (void)timui_frame_event_claim(frame, events[i].token);
          sample_chain_cycle_control_(app, ctl, dir);
          timui_request_redraw(app->ui);
          continue;
        }
        if (ctl->kind == SAMPLE_CHAIN_CTL_BUTTON) {
          (void)timui_frame_event_claim(frame, events[i].token);
          app->chain.focus = (focus + dir + nctl) % nctl;
          timui_request_redraw(app->ui);
          continue;
        }
        if (ctl->kind == SAMPLE_CHAIN_CTL_WALLETS &&
            app->chain.wallet_count > 0) {
          int sel = app->chain.wallet_sel + dir;
          (void)timui_frame_event_claim(frame, events[i].token);
          if (sel < 0)
            sel = 0;
          if (sel >= app->chain.wallet_count)
            sel = app->chain.wallet_count - 1;
          app->chain.wallet_sel = sel;
          timui_request_redraw(app->ui);
          continue;
        }
        if (ctl->kind == SAMPLE_CHAIN_CTL_CHECK) {
          (void)timui_frame_event_claim(frame, events[i].token);
          if (ctl->field == SAMPLE_CHAIN_CTL_REQ_SIGNER)
            app->chain.req_signer = dir > 0;
          else
            app->chain.use_ref = dir > 0;
          timui_request_redraw(app->ui);
          continue;
        }
        /* text fields: fall through for cursor movement */
      }
    }
    if (ev.kind == TIMUI_EVENT_TEXT && ev.as.text.codepoint == ' ' &&
        ctl->kind != SAMPLE_CHAIN_CTL_TEXT) {
      (void)timui_frame_event_claim(frame, events[i].token);
      sample_chain_activate_control_(app, focus);
      continue;
    }
    if (ctl->kind == SAMPLE_CHAIN_CTL_TEXT) {
      char *buf;
      size_t len, cursor, cap;
      if (sample_chain_field_ptrs_(app, ctl->field, &buf, &len, &cursor,
                                   &cap)) {
        bool edited = sample_buf_try_key_or_text_(app, buf, &len, &cursor, cap,
                                                  frame, &events[i], false);
        if (edited) {
          if (ctl->field == SAMPLE_CHAIN_CTL_RAW) {
            app->chain.raw_len = len;
            app->chain.raw_cursor = cursor;
          } else {
            app->chain.f_len[ctl->field] = len;
            app->chain.f_cursor[ctl->field] = cursor;
          }
        }
        (void)edited;
      }
    }
  }
}
static void sample_chain_line_(TimuiCellBuffer *buffer, int x, int y,
                               const char *text, int max_cols,
                               TimuiStyle style) {
  if (max_cols <= 0 || !text || !text[0])
    return;
  sample_draw_text_clipped_(buffer, x, y, text, strlen(text), (size_t)max_cols,
                            style);
}
static void sample_paint_chain_config_(SampleApp *app, TimuiCellBuffer *buffer,
                                       const TimuiBorlandWindowState *mw) {
  static const char *const kTabs[4] = {"1 Wallet", "2 Deploy", "3 Interact",
                                       "4 Raw Tx"};
  static const char kHint[] =
      "Tab field · Enter/Space act · Alt+1-4 tabs · Esc close";
  int count = 0, i, t;
  const SampleChainControl *ctls;
  int lx, vx, vw, strip_y;
  TimuiStyle base = SAMPLE_CARD_BASE_STYLE;
  TimuiStyle bold = SAMPLE_CARD_BOLD_STYLE;
  if (!app->chain.dialog_visible || mw->rect.h < 11 || mw->rect.w < 36)
    return;
  ctls = sample_chain_controls_(app, &count);
  lx = mw->rect.x + 3;
  vx = mw->rect.x + 15;
  vw = mw->rect.w - 17;
  if (vw < 8)
    vw = 8;
  strip_y = mw->rect.y + mw->rect.h - 3;
  (void)sample_card_fill_interior_(buffer, mw);
  /* Tab bar */
  for (t = 0; t < 4; ++t) {
    TimuiRect tr = sample_chain_tab_rect_(&mw->rect, t);
    TimuiStyle st = (t == app->chain.tab)
                        ? (TimuiStyle){0xffff55u, 0x0000aau, TIMUI_ATTR_BOLD}
                        : (TimuiStyle){0x000000u, 0x00aaaau, 0};
    char label[24];
    int n = snprintf(label, sizeof label, " %s ", kTabs[t]);
    timui_draw_fill(buffer, tr, st);
    if (n > 0)
      sample_draw_text_clipped_(buffer, tr.x, tr.y, label, (size_t)n,
                                (size_t)tr.w, st);
  }
  /* Deploy readout */
  if (app->chain.tab == SAMPLE_CHAIN_TAB_DEPLOY) {
    char line[256];
    int ry = mw->rect.y + 3, n;
    n = snprintf(line, sizeof line, "Contract : %s (%s) · %lu B Flat",
                 app->chain.contract_file[0] ? app->chain.contract_file : "—",
                 app->chain.contract_lang[0] ? app->chain.contract_lang : "—",
                 app->chain.flat_bytes);
    if (n > 0)
      sample_chain_line_(buffer, lx, ry, line, mw->rect.w - 6, base);
    n = snprintf(line, sizeof line, "Script   : %s",
                 app->chain.script_hash[0] ? app->chain.script_hash
                                           : "(compile / .plutus derives it)");
    if (n > 0)
      sample_chain_line_(buffer, lx, ry + 1, line, mw->rect.w - 6, base);
    n = snprintf(line, sizeof line, "Address  : %s",
                 app->chain.script_addr[0] ? app->chain.script_addr : "—");
    if (n > 0)
      sample_chain_line_(buffer, lx, ry + 2, line, mw->rect.w - 6,
                         (TimuiStyle){0x0000aau, 0xaaaaaau, TIMUI_ATTR_BOLD});
  }
  /* Controls */
  for (i = 0; i < count; ++i) {
    const SampleChainControl *c = &ctls[i];
    TimuiRect r = sample_chain_control_rect_(app, &mw->rect, i);
    bool active = (app->chain.focus == i);
    bool disabled = sample_chain_ctl_disabled_(app, c);
    if (r.y >= strip_y)
      continue;
    if (c->kind == SAMPLE_CHAIN_CTL_BUTTON) {
      TimuiStyle st;
      char label[64];
      int n = snprintf(label, sizeof label, "[ %s ]", c->label);
      int ea = sample_chain_effective_action_(app, c->field);
      bool primary =
          ea == SAMPLE_CHAIN_ACT_DEPLOY_LOCK ||
          ea == SAMPLE_CHAIN_ACT_DEPLOY_REF || ea == SAMPLE_CHAIN_ACT_SPEND ||
          ea == SAMPLE_CHAIN_ACT_SUBMIT_RAW || ea == SAMPLE_CHAIN_ACT_CONNECT;
      if (active)
        st = (TimuiStyle){0x000000u, 0xffff55u, TIMUI_ATTR_BOLD};
      else if (primary)
        st = (TimuiStyle){0x000000u, 0x00aa00u, TIMUI_ATTR_BOLD};
      else
        st = (TimuiStyle){0x000000u, 0x00aaaau, TIMUI_ATTR_BOLD};
      timui_draw_fill(buffer, r, st);
      if (n > 0)
        sample_draw_text_clipped_(buffer, r.x, r.y, label, (size_t)n,
                                  (size_t)r.w, st);
      continue;
    }
    if (r.y + r.h > strip_y && c->kind != SAMPLE_CHAIN_CTL_TEXT)
      r.h = strip_y - r.y > 0 ? strip_y - r.y : 1;
    sample_draw_hotkey_label_(buffer, lx, r.y, c->label, bold);
    if (c->kind == SAMPLE_CHAIN_CTL_WALLETS) {
      if (app->chain.wallet_count == 0) {
        sample_chain_line_(
            buffer, lx, r.y,
            "(no CIP-30 wallet detected - install Eternl/Lace/Nami/Vespr)",
            mw->rect.w - 6,
            (TimuiStyle){0xaa0000u, 0xaaaaaau, TIMUI_ATTR_BOLD});
      } else {
        int wi;
        for (wi = 0; wi < app->chain.wallet_count && wi < 4; ++wi) {
          char line[160];
          bool sel = wi == app->chain.wallet_sel && active;
          bool conn = app->chain.wallet_connected && app->chain.wallet_id[0] &&
                      !strcmp(app->chain.wallet_id, app->chain.w_id[wi]);
          TimuiStyle st =
              sel ? (TimuiStyle){0x000000u, 0x00ffffu, TIMUI_ATTR_BOLD} : base;
          int n = snprintf(line, sizeof line, "[%s] %s (%s%s%s)",
                           sel ? ">" : (conn ? "*" : " "),
                           (const char *)app->chain.w_name[wi],
                           (const char *)app->chain.w_id[wi],
                           app->chain.w_ver[wi][0] ? " " : "",
                           (const char *)app->chain.w_ver[wi]);
          timui_draw_fill(buffer, (TimuiRect){lx, r.y + wi, mw->rect.w - 6, 1},
                          st);
          if (n > 0)
            sample_chain_line_(buffer, lx, r.y + wi, line, mw->rect.w - 6, st);
        }
      }
      {
        char line[256];
        int shown =
            app->chain.wallet_count == 0
                ? 1
                : (app->chain.wallet_count > 4 ? 4 : app->chain.wallet_count);
        int ry = r.y + shown;
        int n;
        if (app->chain.wallet_connected) {
          n = snprintf(line, sizeof line, "%s (%s) net=%s %s",
                       app->chain.wallet_name[0] ? app->chain.wallet_name : "?",
                       app->chain.wallet_id[0] ? app->chain.wallet_id : "?",
                       app->chain.wallet_network_id[0]
                           ? app->chain.wallet_network_id
                           : "?",
                       app->chain.network);
          if (n > 0)
            sample_chain_line_(
                buffer, lx, ry, line, mw->rect.w - 6,
                (TimuiStyle){0x00aa00u, 0xaaaaaau, TIMUI_ATTR_BOLD});
          n = snprintf(
              line, sizeof line, "addr %s · %s ADA · %s UTxO · coll %s",
              app->chain.wallet_addr[0] ? app->chain.wallet_addr : "—",
              app->chain.wallet_balance[0] ? app->chain.wallet_balance : "?",
              app->chain.wallet_utxos[0] ? app->chain.wallet_utxos : "?",
              app->chain.collateral[0] ? app->chain.collateral : "?");
          if (n > 0)
            sample_chain_line_(buffer, lx, ry + 1, line, mw->rect.w - 6, base);
        } else {
          sample_chain_line_(
              buffer, lx, ry, "No wallet connected", mw->rect.w - 6,
              (TimuiStyle){0xaa0000u, 0xaaaaaau, TIMUI_ATTR_BOLD});
          sample_chain_line_(buffer, lx, ry + 1,
                             "choose a wallet above, then [ Connect ]",
                             mw->rect.w - 6, base);
        }
      }
      continue;
    }
    if (c->kind == SAMPLE_CHAIN_CTL_NET) {
      TimuiStyle st = active
                          ? (TimuiStyle){0xffffffu, 0x00aaaau, TIMUI_ATTR_BOLD}
                          : (TimuiStyle){0xffffffu, 0x0000aau, 0};
      char val[48];
      int n = snprintf(val, sizeof val, "< %s >",
                       app->chain.network[0] ? app->chain.network : "preprod");
      timui_draw_fill(buffer, (TimuiRect){vx, r.y, vw, 1}, st);
      if (n > 0)
        sample_draw_text_clipped_(buffer, vx, r.y, val, (size_t)n, (size_t)vw,
                                  st);
      continue;
    }
    if (c->kind == SAMPLE_CHAIN_CTL_TRANSPORT) {
      TimuiStyle st = active
                          ? (TimuiStyle){0xffffffu, 0x00aaaau, TIMUI_ATTR_BOLD}
                          : (TimuiStyle){0xffffffu, 0x0000aau, 0};
      char val[48];
      int n = snprintf(val, sizeof val, "< %s >",
                       app->chain.transport == 1 ? "kalxas" : "wallet");
      timui_draw_fill(buffer, (TimuiRect){vx, r.y, vw, 1}, st);
      if (n > 0)
        sample_draw_text_clipped_(buffer, vx, r.y, val, (size_t)n, (size_t)vw,
                                  st);
      continue;
    }
    if (c->kind == SAMPLE_CHAIN_CTL_MODE) {
      const char *txt = app->chain.deploy_mode == 1
                            ? "( ) Publish CIP-33 Ref Script"
                            : "(\xE2\x80\xA2) Lock ADA + Inline Datum";
      TimuiStyle st = active
                          ? (TimuiStyle){0xffffffu, 0x00aaaau, TIMUI_ATTR_BOLD}
                          : (TimuiStyle){0xffffffu, 0x0000aau, 0};
      timui_draw_fill(buffer, (TimuiRect){vx, r.y, vw, 1}, st);
      sample_draw_text_clipped_(buffer, vx, r.y, txt, strlen(txt), (size_t)vw,
                                st);
      continue;
    }
    if (c->kind == SAMPLE_CHAIN_CTL_CHECK) {
      bool on = c->field == SAMPLE_CHAIN_CTL_REQ_SIGNER ? app->chain.req_signer
                                                        : app->chain.use_ref;
      TimuiStyle st =
          active ? (TimuiStyle){0x000000u, 0x00ffffu, TIMUI_ATTR_BOLD} : base;
      char val[64];
      int n = snprintf(val, sizeof val, "[%s] %s", on ? "X" : " ", c->label);
      if (n > 0)
        sample_chain_line_(buffer, vx, r.y, val, vw, st);
      continue;
    }
    /* TEXT */
    {
      char *buf;
      size_t len, cursor, cap;
      TimuiStyle st = disabled ? (TimuiStyle){0x666666u, 0x0000aau, 0}
                      : active
                          ? (TimuiStyle){0xffffffu, 0x00aaaau, TIMUI_ATTR_BOLD}
                          : (TimuiStyle){0xffffffu, 0x0000aau, 0};
      if (!sample_chain_field_ptrs_(app, c->field, &buf, &len, &cursor, &cap))
        continue;
      timui_draw_fill(buffer, (TimuiRect){vx, r.y, vw, 1}, st);
      {
        TimuiStyle cur_st = st;
        cur_st.attrs ^= TIMUI_ATTR_REVERSE;
        sample_draw_scrolled_input_(buffer, vx, r.y, vw, buf, len, cursor, st,
                                    active && !disabled, cur_st);
      }
#ifndef TURBO_C_NO_HOST
      if (c->field == SAMPLE_CHAIN_F_SKEY) {
        char line[256];
        int n;
        if (app->chain.wallet_connected && app->chain.skey_path[0])
          n = snprintf(line, sizeof line, "key: %s (validated, never shown)",
                       app->chain.key_type[0] ? app->chain.key_type : "?");
        else
          n = snprintf(line, sizeof line,
                       "key: not validated (.skey path only)");
        if (n > 0 && r.y + 1 < strip_y)
          sample_chain_line_(buffer, lx, r.y + 1, line, mw->rect.w - 6, base);
      }
#endif
      if (app->chain.tab == SAMPLE_CHAIN_TAB_INTERACT &&
          c->field == SAMPLE_CHAIN_F_SLOTS) {
        char line[256];
        int n;
        TimuiStyle st2 = base;
        if (app->chain.cek_valid) {
          unsigned long long bcpu =
              (app->chain.cek_cpu * 125ull + 99ull) / 100ull;
          unsigned long long bmem =
              (app->chain.cek_mem * 125ull + 99ull) / 100ull;
          bool accept =
              app->chain.cek_verdict[0] && (app->chain.cek_verdict[0] == 'a' ||
                                            app->chain.cek_verdict[0] == 'A');
          n = snprintf(line, sizeof line,
                       "CEK Test : %s · cpu=%llu mem=%llu (budget 1.25x "
                       "cpu=%llu mem=%llu)",
                       app->chain.cek_verdict[0] ? app->chain.cek_verdict : "?",
                       app->chain.cek_cpu, app->chain.cek_mem, bcpu, bmem);
          st2 = accept ? (TimuiStyle){0x000000u, 0x00aa00u, TIMUI_ATTR_BOLD}
                       : (TimuiStyle){0xffffffu, 0xaa0000u, TIMUI_ATTR_BOLD};
        } else {
          n = snprintf(line, sizeof line,
                       "CEK Test : not tested yet - [ Test Local CEK ] first");
        }
        if (n > 0 && r.y + 1 < strip_y) {
          timui_draw_fill(buffer, (TimuiRect){lx, r.y + 1, mw->rect.w - 6, 1},
                          st2);
          sample_chain_line_(buffer, lx, r.y + 1, line, mw->rect.w - 6, st2);
        }
      }
    }
  }
  /* Bottom status strip (2 rows above the bottom border) */
  if (mw->rect.h >= 14) {
    TimuiStyle st = app->chain.status_error
                        ? (TimuiStyle){0xffffffu, 0xaa0000u, TIMUI_ATTR_BOLD}
                        : (TimuiStyle){0x00ffffu, 0x0000aau, 0};
    const char *msg = app->chain.status_msg[0] ? app->chain.status_msg : "";
    if (app->chain.mainnet_armed) {
      st = (TimuiStyle){0xffff55u, 0xaa0000u, TIMUI_ATTR_BOLD};
      msg = "MAINNET REAL ADA! Press Enter / click again to confirm.";
    }
    timui_draw_fill(buffer, (TimuiRect){lx, strip_y, mw->rect.w - 6, 1}, st);
    sample_chain_line_(buffer, lx, strip_y, msg, mw->rect.w - 6, st);
    {
      TimuiStyle hst = {0xaaaaaau, 0x0000aau, 0};
      timui_draw_fill(buffer, (TimuiRect){lx, strip_y + 1, mw->rect.w - 6, 1},
                      hst);
      sample_chain_line_(buffer, lx, strip_y + 1,
                         app->chain.busy ? "Working ..." : kHint,
                         mw->rect.w - 6, hst);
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
  const char *def[3] = {SAMPLE_ED_DEFAULT_ENDPOINT, SAMPLE_ED_DEFAULT_KEY_ENV,
                        SAMPLE_ED_DEFAULT_MODEL};
  size_t i;
  for (i = 0; i < 3; ++i)
    app->ed.cfg_cursor[i] = app->ed.cfg_len[i] =
        sample_copy_str_(app->ed.cfg_buf[i], sizeof app->ed.cfg_buf[i],
                         src[i][0] ? src[i] : def[i]);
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
  char *const dst[3] = {app->ed.endpoint, app->ed.key_env, app->ed.model};
  const size_t cap[3] = {sizeof app->ed.endpoint, sizeof app->ed.key_env,
                         sizeof app->ed.model};
  for (size_t i = 0; i < 3; ++i)
    if (app->ed.cfg_buf[i][0])
      (void)sample_copy_str_(dst[i], cap[i], app->ed.cfg_buf[i]);
  (void)sample_copy_str_(app->ed.provider, sizeof app->ed.provider,
                         sample_ed_provider_for_endpoint_(app->ed.endpoint));
  if (app->run_supported)
    sample_ed_config_save_(app);
  sample_log_message_(app, "Ed configured");
  sample_close_modal_(app);
  return 1;
}

#endif
