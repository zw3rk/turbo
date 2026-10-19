/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
 * Dock intent, toggles and chrome of the sample. The intent flags
 * live in SampleApp and are passed to the workbench every frame; the layout
 * itself is the pure reducer timui_borland_dock_layout. The Left Dock keeps
 * the Workspace file list, the Right Dock hosts the Ed AI assistant, and the
 * Bottom Dock displays Messages. Also owns Ed AI interactive queries, the
 * Configure Ed modal, and the Messages log ring. */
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

static size_t sample_ed_wrap_lines_(const char *text, size_t len,
                                    size_t max_cols, size_t *starts,
                                    size_t *lens, size_t max_lines) {
  size_t count = 0, pos = 0;
  if (!max_cols)
    max_cols = 1;
  while (pos < len && count < max_lines) {
    size_t chunk_len = 0;
    size_t next_line = sample_line_span_(text, len, pos, &chunk_len);
    if (chunk_len <= max_cols) {
      if (starts)
        starts[count] = pos;
      if (lens)
        lens[count] = chunk_len;
      ++count;
      pos = next_line;
    } else {
      size_t line_end = pos + chunk_len;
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
  size_t copy_len;
  if (!app || !text || len == 0)
    return;
  if (app->ed.turn_count >= SAMPLE_ED_TURNS_CAP) {
    memmove(&app->ed.turns[0], &app->ed.turns[1],
            (SAMPLE_ED_TURNS_CAP - 1u) * sizeof(SampleEdTurn));
    app->ed.turn_count = SAMPLE_ED_TURNS_CAP - 1u;
  }
  turn = &app->ed.turns[app->ed.turn_count++];
  turn->role = role;
  copy_len = len < sizeof(turn->text) - 1u ? len : sizeof(turn->text) - 1u;
  memcpy(turn->text, text, copy_len);
  turn->text[copy_len] = '\0';
  turn->len = copy_len;
}

/* Measures visible columns after stripping inline Markdown (**bold**, `code`,
 * *italic*) and leading heading/bullet prefixes. */
static size_t sample_md_cols_(const char *s, size_t len, bool ascii) {
  size_t off = 0, cols = 0;
  if (!s || !len)
    return 0;
  if (len >= 3 && s[0] == '`' && s[1] == '`' && s[2] == '`')
    return 10;
  while (off < len && s[off] == '#')
    ++off;
  if (off > 0 && off < len && s[off] == ' ')
    ++off;
  else
    off = 0;
  if (off + 2 <= len && (s[off] == '-' || s[off] == '*') && s[off + 1] == ' ') {
    cols += 2;
    off += 2;
    (void)ascii;
  }
  while (off < len) {
    if (off + 1 < len && s[off] == '*' && s[off + 1] == '*') {
      off += 2;
      continue;
    }
    if (s[off] == '`') {
      off += 1;
      continue;
    }
    if (s[off] == '*' && off + 1 < len && s[off + 1] != ' ') {
      off += 1;
      continue;
    }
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
  bool in_code_block;
  bool bold;
  bool italic;
  bool code;
} SampleMdState;

/* Draws a single line with light Markdown formatting (**bold**, *italic*,
 * `code`, # headings, - bullets, and ``` fences) clipped to max_cols,
 * highlighting selected columns [sel_c0, sel_c1] and recording plain text. */
static void sample_draw_md_line_(TimuiCellBuffer *cells, int x, int y,
                                 const char *s, size_t len, size_t max_cols,
                                 bool ascii, bool line_start, SampleMdState *md,
                                 TimuiStyle base_st, int sel_c0, int sel_c1,
                                 char *out_plain, size_t out_cap) {
  size_t off = 0, used = 0, p_len = 0;
  bool heading = false;
  if (out_plain && out_cap > 0)
    out_plain[0] = '\0';
  if (!s || max_cols == 0)
    return;
  if (line_start) {
    md->bold = false;
    md->italic = false;
    md->code = false;
  }
  if (line_start && len >= 3 && s[0] == '`' && s[1] == '`' && s[2] == '`') {
    TimuiStyle fst = {0x00aaaau, base_st.bg, 0};
    const char *rule_str =
        ascii ? "--- code ---"
              : "\342\224\200\342\224\200 code \342\224\200\342\224\200";
    md->in_code_block = !md->in_code_block;
    sample_draw_text_clipped_(cells, x, y, rule_str, strlen(rule_str), max_cols,
                              fst);
    return;
  }
  if (!md->in_code_block && line_start) {
    while (off < len && s[off] == '#')
      ++off;
    if (off > 0 && off < len && s[off] == ' ') {
      heading = true;
      ++off;
    } else {
      off = 0;
    }
    if (!heading && off + 2 <= len && (s[off] == '-' || s[off] == '*') &&
        s[off + 1] == ' ') {
      TimuiStyle bst = {0x00aaaau, base_st.bg, TIMUI_ATTR_BOLD};
      const char *bul = ascii ? "* " : "\342\200\242 ";
      size_t blen = ascii ? 2u : 4u;
      if (max_cols >= 2) {
        if (0 >= sel_c0 && 0 <= sel_c1) {
          bst.fg = 0x000000u;
          bst.bg = 0x55ffffu;
        }
        timui_draw_text(cells, x, y, (TimuiStr){bul, blen}, bst);
        if (out_plain && p_len + 2 < out_cap) {
          out_plain[p_len++] = '*';
          out_plain[p_len++] = ' ';
          out_plain[p_len] = '\0';
        }
        used += 2;
        off += 2;
      }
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
        off += 1;
        continue;
      }
      if (s[off] == '*' &&
          (md->italic || (off + 1 < len && s[off + 1] != ' '))) {
        md->italic = !md->italic;
        off += 1;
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
    TimuiStyle st = base_st;
    if (md->in_code_block || md->code) {
      st.fg = 0xffff55u;
      st.attrs |= TIMUI_ATTR_BOLD;
    } else if (heading) {
      st.fg = 0x55ffffu;
      st.attrs |= TIMUI_ATTR_BOLD;
    } else if (md->bold) {
      st.fg = 0xffffffu;
      st.attrs |= TIMUI_ATTR_BOLD;
    } else if (md->italic) {
      st.fg = 0x55ffffu;
      st.attrs |= TIMUI_ATTR_ITALIC;
    }
    if ((int)used >= sel_c0 && (int)used <= sel_c1) {
      st.fg = 0x000000u;
      st.bg = 0x55ffffu;
    }
    timui_draw_text(cells, x + (int)used, y, (TimuiStr){s + off, n - off}, st);
    if (out_plain && p_len + (n - off) < out_cap) {
      memcpy(out_plain + p_len, s + off, n - off);
      p_len += (n - off);
      out_plain[p_len] = '\0';
    }
    used += (size_t)gw;
    off = n;
  }
}

/* Draws a single row `ry` of a rounded Unicode box `r` if `ry` is within
 * `[clip_top, clip_bot)`. Uses `╭ ╮ ╰ ╯ ─ │` (`. - ' |` in --ascii). */
static void sample_draw_rounded_box_row_(TimuiCellBuffer *cells, TimuiRect r,
                                         int ry, int clip_top, int clip_bot,
                                         bool ascii, TimuiStyle bdr_st,
                                         TimuiStyle fill_st) {
  int ix;
  if (ry < clip_top || ry >= clip_bot || r.w < 2 || r.h < 2)
    return;
  if (ry == r.y) {
    const char *tl = ascii ? "." : "\342\225\255";
    const char *tr = ascii ? "." : "\342\225\256";
    const char *hz = ascii ? "-" : "\342\224\200";
    size_t clen = ascii ? 1u : 3u;
    timui_draw_text(cells, r.x, ry, (TimuiStr){tl, clen}, bdr_st);
    for (ix = r.x + 1; ix < r.x + r.w - 1; ++ix)
      timui_draw_text(cells, ix, ry, (TimuiStr){hz, clen}, bdr_st);
    timui_draw_text(cells, r.x + r.w - 1, ry, (TimuiStr){tr, clen}, bdr_st);
  } else if (ry == r.y + r.h - 1) {
    const char *bl = ascii ? "'" : "\342\225\260";
    const char *br = ascii ? "'" : "\342\225\257";
    const char *hz = ascii ? "-" : "\342\224\200";
    size_t clen = ascii ? 1u : 3u;
    timui_draw_text(cells, r.x, ry, (TimuiStr){bl, clen}, bdr_st);
    for (ix = r.x + 1; ix < r.x + r.w - 1; ++ix)
      timui_draw_text(cells, ix, ry, (TimuiStr){hz, clen}, bdr_st);
    timui_draw_text(cells, r.x + r.w - 1, ry, (TimuiStr){br, clen}, bdr_st);
  } else {
    const char *vt = ascii ? "|" : "\342\224\202";
    size_t vlen = ascii ? 1u : 3u;
    timui_draw_fill(cells, (TimuiRect){r.x + 1, ry, r.w - 2, 1}, fill_st);
    timui_draw_text(cells, r.x, ry, (TimuiStr){vt, vlen}, bdr_st);
    timui_draw_text(cells, r.x + r.w - 1, ry, (TimuiStr){vt, vlen}, bdr_st);
  }
}

static TimuiRect sample_ed_input_rect_(const SampleApp *app, TimuiRect pane,
                                       size_t *starts, size_t *lens,
                                       size_t max_lines, size_t *out_lines,
                                       size_t *out_text_rows) {
  size_t limit, nlines, max_rows, text_rows, cols, k;
  size_t local_starts[64], local_lens[64];
  int box_w, box_h, box_x, box_y;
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
  if (limit < 4)
    limit = 4;
  nlines = sample_ed_wrap_lines_(app->ed.input, app->ed.input_len, limit,
                                 starts, lens, max_lines);
  if (nlines == 0) {
    nlines = 1;
    starts[0] = 0;
    lens[0] = 0;
  }
  if (app->ed.input_focused && lens[nlines - 1] >= limit &&
      nlines < max_lines) {
    starts[nlines] = app->ed.input_len;
    lens[nlines] = 0;
    ++nlines;
  }
  if (out_lines)
    *out_lines = nlines;
  cols = limit < 12 ? limit : 12;
  for (k = 0; k < nlines; ++k) {
    size_t lw = sample_utf8_cols_(app->ed.input + starts[k], lens[k]) + 1u;
    if (lw > cols)
      cols = lw;
  }
  if (cols > limit)
    cols = limit;
  max_rows = (size_t)((pane.h - 3) / 2);
  if (max_rows < 1)
    max_rows = 1;
  if (max_rows > 6)
    max_rows = 6;
  text_rows = nlines > max_rows ? max_rows : nlines;
  if (out_text_rows)
    *out_text_rows = text_rows;
  box_w = (int)cols + 4;
  if (box_w < pane.w)
    box_w = pane.w;
  box_h = (int)text_rows + 2;
  box_x = pane.x + pane.w - box_w;
  if (box_x < pane.x)
    box_x = pane.x;
  box_y = pane.y + pane.h - box_h;
  return (TimuiRect){box_x, box_y, box_w, box_h};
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
    size_t clip = sample_dock_utf8_prefix_(text + start_pos, line_len,
                                           (size_t)(pane.w - 1));
    if (clip > 0)
      timui_draw_text(cells, pane.x + 1, *row_y,
                      (TimuiStr){text + start_pos, clip}, style);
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
    if ((app->ed.used || app->ed.input_focused || app->run_supported ||
         app->tty_session) &&
        pane.h > 1 && pane.w > 2) {
      size_t input_rows = 1;
      size_t in_starts[64], in_lens[64];
      size_t in_lines = 0;
      TimuiRect box = sample_ed_input_rect_(app, pane, in_starts, in_lens, 64,
                                            &in_lines, &input_rows);
      int chat_top = pane.y + 1;
      int chat_bot = box.h > 0 ? box.y : (pane.y + pane.h);
      if (pane.w > 6) {
        char status_buf[160];
        const char *status_str;
        size_t max_status =
            pane.w > 11 ? (size_t)(pane.w - 8) : (size_t)(pane.w - 3);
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
                                  max_status, title.style);
      }
      if (pane.w >= 10) {
        if (app->args.ascii) {
          timui_draw_text(cells, pane.x + pane.w - 5, pane.y,
                          (TimuiStr){"[->]", 4}, title.style);
        } else {
          TimuiStyle ast = {0x00aaaau, title.style.bg, TIMUI_ATTR_BOLD};
          timui_draw_text(cells, pane.x + pane.w - 4, pane.y,
                          (TimuiStr){"[\342\206\222]", 5}, title.style);
          timui_draw_text(cells, pane.x + pane.w - 3, pane.y,
                          (TimuiStr){"\342\206\222", 3}, ast);
        }
      }
      SampleEdDisplayTurn disp_turns[32];
      size_t disp_count = 0;
      size_t t;
      if (app->ed.turn_count > 0) {
        for (t = 0; t < app->ed.turn_count && disp_count < 32; ++t) {
          disp_turns[disp_count].role = app->ed.turns[t].role;
          disp_turns[disp_count].text = app->ed.turns[t].text;
          disp_turns[disp_count].len = app->ed.turns[t].len;
          disp_count++;
        }
      } else {
        if (app->ed.query[0]) {
          disp_turns[disp_count].role = SAMPLE_ED_ROLE_USER;
          disp_turns[disp_count].text = app->ed.query;
          disp_turns[disp_count].len = strlen(app->ed.query);
          disp_count++;
        }
        if (app->ed.len > 0 && app->ed.job.state != TURBO_C_JOB_RUNNING) {
          disp_turns[disp_count].role = SAMPLE_ED_ROLE_ASSISTANT;
          disp_turns[disp_count].text = app->ed.text;
          disp_turns[disp_count].len = app->ed.len;
          disp_count++;
        }
      }
      if (app->ed.job.state == TURBO_C_JOB_RUNNING && disp_count < 32) {
        const char *ptext = app->ed.len > 0 ? app->ed.text : "Thinking...";
        disp_turns[disp_count].role = SAMPLE_ED_ROLE_ASSISTANT;
        disp_turns[disp_count].text = ptext;
        disp_turns[disp_count].len = strlen(ptext);
        disp_count++;
      }
      if (pane.w >= 10 && chat_bot > chat_top && disp_count > 0) {
        int av_cols = app->args.ascii ? 2 : 3;
        bool bordered = app->ed.show_borders;
        int max_in_w = pane.w - av_cols - (bordered ? 6 : 2);
        int chat_h = chat_bot - chat_top;
        int turn_y[32], turn_h[32];
        int total_rows = 0;
        int latest_user_y = 0;
        int sx0 = app->ed.sel_start_x, sy0 = app->ed.sel_start_y;
        int sx1 = app->ed.sel_end_x, sy1 = app->ed.sel_end_y;
        size_t i;
        if (sy0 > sy1 || (sy0 == sy1 && sx0 > sx1)) {
          int tx_tmp = sx0, ty_tmp = sy0;
          sx0 = sx1;
          sy0 = sy1;
          sx1 = tx_tmp;
          sy1 = ty_tmp;
        }
        app->ed.chat_row_top = chat_top;
        app->ed.chat_row_count = chat_h > 128 ? 128 : (chat_h > 0 ? chat_h : 0);
        for (int r = 0; r < app->ed.chat_row_count; ++r) {
          app->ed.chat_rows[r][0] = '\0';
          app->ed.chat_row_x[r] = pane.x + 1 + av_cols;
        }
        if (max_in_w < 4)
          max_in_w = 4;
        for (i = 0; i < disp_count; ++i) {
          size_t starts[256], lens[256];
          size_t nlines =
              sample_ed_wrap_lines_(disp_turns[i].text, disp_turns[i].len,
                                    (size_t)max_in_w, starts, lens, 256);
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
        if (app->ed.scroll_y > app->ed.max_scroll_y)
          app->ed.scroll_y = app->ed.max_scroll_y;
        if (app->ed.scroll_y < 0)
          app->ed.scroll_y = 0;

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
            starts[0] = 0;
            lens[0] = 0;
            nlines = 1;
          }
          size_t max_lw = 2;
          size_t k;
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

          if (bordered) {
            int bw = (int)max_lw + 4;
            int bx = is_user ? (pane.x + pane.w - 1 - av_cols - bw)
                             : (pane.x + 1 + av_cols);
            if (bx < pane.x + 1)
              bx = pane.x + 1;
            int tx = bx + 2;
            TimuiRect brect = {bx, v_by, bw, bh};
            sample_draw_rounded_box_row_(cells, brect, v_by, chat_top, chat_bot,
                                         app->args.ascii, bdr_st, txt_st);
            for (k = 0; k < nlines; ++k) {
              int ry = v_by + 1 + (int)k;
              bool line_start =
                  (k == 0 || (starts[k] > 0 && t_ptr[starts[k] - 1] == '\n'));
              sample_draw_rounded_box_row_(cells, brect, ry, chat_top, chat_bot,
                                           app->args.ascii, bdr_st, txt_st);
              if (ry >= chat_top && ry < chat_bot && lens[k] > 0) {
                int r_idx = ry - chat_top;
                int c0 = -1, c1 = -2;
                if (app->ed.sel_active && ry >= sy0 && ry <= sy1) {
                  int rx0 = (ry == sy0) ? sx0 : tx;
                  int rx1 = (ry == sy1) ? sx1 : (tx + (int)max_lw);
                  c0 = rx0 - tx;
                  c1 = rx1 - tx;
                }
                if (r_idx >= 0 && r_idx < 128)
                  app->ed.chat_row_x[r_idx] = tx;
                sample_draw_md_line_(
                    cells, tx, ry, t_ptr + starts[k], lens[k], max_lw,
                    app->args.ascii, line_start, &md, txt_st, c0, c1,
                    (r_idx >= 0 && r_idx < 128) ? app->ed.chat_rows[r_idx]
                                                : NULL,
                    256);
              }
            }
            sample_draw_rounded_box_row_(cells, brect, v_by + bh - 1, chat_top,
                                         chat_bot, app->args.ascii, bdr_st,
                                         txt_st);
            int av_y = v_by + 1;
            if (av_y >= chat_top && av_y < chat_bot) {
              int av_x = is_user ? (bx + bw + 1) : (pane.x + 1);
              timui_draw_text(cells, av_x, av_y, (TimuiStr){av, av_len},
                              bdr_st);
            }
          } else {
            int tx = pane.x + 1 + av_cols;
            for (k = 0; k < nlines; ++k) {
              int ry = v_by + (int)k;
              bool line_start =
                  (k == 0 || (starts[k] > 0 && t_ptr[starts[k] - 1] == '\n'));
              if (ry >= chat_top && ry < chat_bot && lens[k] > 0) {
                int r_idx = ry - chat_top;
                int c0 = -1, c1 = -2;
                if (app->ed.sel_active && ry >= sy0 && ry <= sy1) {
                  int rx0 = (ry == sy0) ? sx0 : tx;
                  int rx1 = (ry == sy1) ? sx1 : (tx + max_in_w);
                  c0 = rx0 - tx;
                  c1 = rx1 - tx;
                }
                if (r_idx >= 0 && r_idx < 128)
                  app->ed.chat_row_x[r_idx] = tx;
                sample_draw_md_line_(
                    cells, tx, ry, t_ptr + starts[k], lens[k], (size_t)max_in_w,
                    app->args.ascii, line_start, &md, txt_st, c0, c1,
                    (r_idx >= 0 && r_idx < 128) ? app->ed.chat_rows[r_idx]
                                                : NULL,
                    256);
              }
            }
            if (v_by >= chat_top && v_by < chat_bot) {
              timui_draw_text(cells, pane.x + 1, v_by, (TimuiStr){av, av_len},
                              bdr_st);
            }
          }
        }
        if (app->ed.max_scroll_y > 0 && chat_h >= 2) {
          int sb_x = pane.x + pane.w - 1;
          int thumb_off =
              (app->ed.scroll_y * (chat_h - 1)) / app->ed.max_scroll_y;
          int sy;
          for (sy = 0; sy < chat_h; ++sy) {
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
        TimuiRect rbox = box;
        size_t inner_w = rbox.w > 4 ? (size_t)(rbox.w - 4) : 1u;
        TimuiStyle bdr_st =
            app->ed.input_focused
                ? (TimuiStyle){0x55ffffu, surface.style.bg, TIMUI_ATTR_BOLD}
                : (TimuiStyle){0x00aaaau, surface.style.bg, 0};
        TimuiStyle txt_st = app->ed.input_focused
                                ? (TimuiStyle){0xffffffu, surface.style.bg, 0}
                                : surface.style;
        size_t skip_in = in_lines > input_rows ? in_lines - input_rows : 0;
        int ry;
        for (ry = rbox.y; ry < rbox.y + rbox.h; ++ry) {
          sample_draw_rounded_box_row_(cells, rbox, ry, pane.y + 1,
                                       pane.y + pane.h, app->args.ascii, bdr_st,
                                       txt_st);
        }
        for (size_t r = 0; r < input_rows; ++r) {
          int ty = rbox.y + 1 + (int)r;
          if (app->ed.input_len == 0 && r == 0) {
            static const char ph[] = "Ask Ed...";
            int ph_off = app->ed.input_focused ? 1 : 0;
            if (inner_w > (size_t)ph_off)
              sample_draw_text_clipped_(cells, rbox.x + 2 + ph_off, ty, ph,
                                        sizeof(ph) - 1u,
                                        inner_w - (size_t)ph_off, bdr_st);
          } else {
            size_t idx = skip_in + r;
            if (idx < in_lines && in_lens[idx] > 0)
              sample_draw_text_clipped_(cells, rbox.x + 2, ty,
                                        app->ed.input + in_starts[idx],
                                        in_lens[idx], inner_w, txt_st);
          }
        }
        if (app->ed.input_focused) {
          size_t cur = app->ed.input_cursor;
          if (cur > app->ed.input_len)
            cur = app->ed.input_len;
          size_t cur_line = 0;
          while (cur_line + 1 < in_lines && in_starts[cur_line + 1] <= cur)
            cur_line++;
          int col = (int)sample_utf8_cols_(app->ed.input + in_starts[cur_line],
                                           cur - in_starts[cur_line]);
          int r_idx = (int)cur_line - (int)skip_in;
          if (r_idx >= 0 && r_idx < (int)input_rows) {
            int caret_x = rbox.x + 2 + col;
            int caret_y = rbox.y + 1 + r_idx;
            if (caret_x < rbox.x + 2)
              caret_x = rbox.x + 2;
            if (caret_x > rbox.x + 1 + (int)inner_w)
              caret_x = rbox.x + 1 + (int)inner_w;
            TimuiStyle caret_style = {0x000000u, 0x55ffffu, TIMUI_ATTR_BOLD};
            if (cur < app->ed.input_len) {
              size_t next =
                  timui_grapheme_next(app->ed.input, app->ed.input_len, cur);
              timui_draw_text(cells, caret_x, caret_y,
                              (TimuiStr){app->ed.input + cur, next - cur},
                              caret_style);
            } else {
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
  fprintf(fp, "provider=%s\nendpoint=%s\nmodel=%s\nkey_env=%s\nborders=%d\n",
          app->ed.provider, app->ed.endpoint, app->ed.model, app->ed.key_env,
          app->ed.show_borders ? 1 : 0);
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
    else if (!strncmp(buf, "borders=", 8))
      app->ed.show_borders = (buf[8] == '1' || buf[8] == 't' || buf[8] == 'y');
  }
  fclose(fp);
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
  (void)snprintf(
      app->ed.endpoint, sizeof app->ed.endpoint, "%s",
      ep && ep[0] ? ep : "https://opencode.ai/zen/go/v1/chat/completions");
  (void)snprintf(
      app->ed.provider, sizeof app->ed.provider, "%s",
      p && p[0] ? p : sample_ed_provider_for_endpoint_(app->ed.endpoint));
  (void)snprintf(app->ed.model, sizeof app->ed.model, "%s",
                 m && m[0] ? m : "opencode/deepseek-v4.1-flash-free");
  (void)snprintf(app->ed.key_env, sizeof app->ed.key_env, "%s",
                 k && k[0] ? k : "OPENCODE_API_KEY");
  if (app->run_supported)
    sample_ed_config_load_(app);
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
  (void)snprintf(line->sender, sizeof(line->sender), "%s", sender);
  (void)snprintf(line->text, sizeof(line->text), "%s", text);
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
    const char *err = NULL;
    char exit_msg[64];
    if (app->ed.job.outcome == TURBO_C_JOB_TIMED_OUT)
      err = "Ed: request timed out";
    else if (app->ed.job.outcome == TURBO_C_JOB_CANCELLED)
      err = "Ed: request cancelled";
    else if (app->ed.job.outcome == TURBO_C_JOB_IO_FAILED)
      err = "Ed: I/O failure";
    else if (app->ed.job.outcome == TURBO_C_JOB_EXITED &&
             app->ed.job.exit_code != 0) {
      (void)snprintf(exit_msg, sizeof exit_msg, "Ed: exited with code %d",
                     app->ed.job.exit_code);
      err = exit_msg;
    }
    if (err) {
      sample_log_message_(app, err);
      if (app->ed.job.outcome != TURBO_C_JOB_CANCELLED) {
        if (!app->ed.text[0])
          app->ed.len =
              (size_t)snprintf(app->ed.text, sizeof app->ed.text, "%s", err);
        if (app->run_supported)
          app->dock_bottom = true;
      }
    }
    if (app->ed.len == 0) {
      static const char no_resp[] = "(No response received)";
      memcpy(app->ed.text, no_resp, sizeof(no_resp));
      app->ed.len = sizeof(no_resp) - 1u;
    }
    sample_ed_push_turn_(app, SAMPLE_ED_ROLE_ASSISTANT, app->ed.text,
                         app->ed.len);
    app->ed.scroll_to_latest = true;
    if (app->console.query_active) {
      char summary[256];
      size_t s_len = 0;
      while (s_len < app->ed.len && s_len + 1 < sizeof(summary) &&
             app->ed.text[s_len] != '\n' && app->ed.text[s_len] != '\r') {
        summary[s_len] = app->ed.text[s_len];
        s_len++;
      }
      summary[s_len] = '\0';
      app->console.query_active = false;
      sample_console_push_(app, "ed", summary[0] ? summary : "(Done)");
    }
    if (turbo_c_job_release(&app->ed.job) != TURBO_C_OK)
      return;
    timui_request_redraw(app->ui);
  }
}

static void sample_ed_start_query_(SampleApp *app, const SampleModel *model,
                                   const char *raw_query, size_t raw_len) {
  char prompt[8192];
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
    return;

  (void)borland_sample_printable(raw_query, raw_len, app->ed.query,
                                 sizeof app->ed.query);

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

  sample_ed_push_turn_(app, SAMPLE_ED_ROLE_USER, app->ed.query,
                       strlen(app->ed.query));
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
      size_t off = view->state.cursor;
      size_t anc = view->state.anchor;
      size_t p, lstart = 0;
      if (off > doc_snap.length)
        off = doc_snap.length;
      if (anc > doc_snap.length)
        anc = doc_snap.length;
      for (p = 0; p < off; ++p) {
        if (doc_snap.bytes.ptr[p] == '\n') {
          cur_line++;
          lstart = p + 1;
        }
      }
      cur_col = (off - lstart) + 1;
      if (off != anc && doc_snap.bytes.ptr) {
        size_t s0 = off < anc ? off : anc;
        size_t s1 = off < anc ? anc : off;
        size_t sl0 = 1, sl1 = 1;
        for (p = 0; p < s1 && p < doc_snap.length; ++p) {
          if (doc_snap.bytes.ptr[p] == '\n') {
            if (p < s0)
              sl0++;
            sl1++;
          }
        }
        size_t slen = s1 - s0;
        if (slen > 900u)
          slen = 900u;
        (void)snprintf(sel_buf, sizeof sel_buf,
                       "SelectedCode (L%zu-L%zu):\n```%s\n%.*s\n```\n", sl0,
                       sl1, fence, (int)slen, doc_snap.bytes.ptr + s0);
      }
    }
  }

  {
    char diag_buf[1400];
    const char *ide_name =
        (app->profile && app->profile->title) ? app->profile->title : "Turbo C";
    const char *cc_bin = sample_lang_compiler_(lang);
    (void)snprintf(
        diag_buf, sizeof diag_buf,
        "LSPDiagnostics:\n%.*s\nCompilerDiagnostics:\n%.*s\nMessagesLog:\n%.*"
        "s\n",
        (int)(app->lsp_diag_len > 450u ? 450u : app->lsp_diag_len),
        app->lsp_diag_len > 0 ? app->lsp_diag_text
                              : "(none — 0 live LSP warnings/errors)",
        (int)(app->tool_len > 450u ? 450u : app->tool_len),
        app->tool_len > 0 ? app->tool_text
                          : "(none — not compiled yet or 0 compiler warnings)",
        (int)(app->messages_len > 350u ? 350u : app->messages_len),
        app->messages_len > 0 ? app->messages_text : "(empty)");
    (void)snprintf(
        prompt, sizeof prompt,
        "System: You are Ed, a Socratic educational programming tutor inside "
        "the %s retro terminal IDE (built on timui.h).\n"
        "Keep replies very brief and concise (1-3 short sentences, suited for "
        "a narrow terminal side-pane). Explain concepts so the learner "
        "understands why rather than writing code for them.\n"
        "CRITICAL IDE FACTS (never contradict these):\n"
        "- DIAGNOSTICS & LSP: Background LSP diagnostics (`clangd`/`hls` with "
        "`%s -std=c11 -Wall -Wextra -pedantic` fallback) appear in "
        "LSPDiagnostics below, and Alt-F9 (Compile) / Ctrl-F9 (Run) populates "
        "CompilerDiagnostics. Matching lines light up (bold+underline) in the "
        "editor ONLY when LSPDiagnostics or CompilerDiagnostics below is "
        "non-empty. Never claim a warning is shown if both are `(none)`. In "
        "C99/C11 (ISO C11 5.1.2.2.3), reaching `}` of `int main(void) {}` "
        "implicitly returns 0 and is 100%% valid with zero warnings.\n"
        "- IDE KEYS: Alt-F9 Compile, Ctrl-F9 Run, F2 Save, F3 Open, F5 Zoom, "
        "F6 Next Window, F10 Menu, Alt-X Quit, Alt-G Go to Definition, "
        "Alt-I Symbol Info/Hover, Alt-O AST Outline, Ctrl-Space Auto-complete, "
        "F9 Toggle Breakpoint, F7 Step Debugger, Alt-0 Workspace ([<-]), "
        "Alt-1 Ed ([->]), Alt-A Ask Ed, Alt-M Messages, Alt-`/F12 IRC.\n"
        "IDE State: Open files=%zu | Active=%s (%s, %s) | Cursor=%zu:%zu | "
        "Docks: Workspace=%s Ed=%s Messages=%s | Breakpoints=%zu\n"
        "AST Outline:\n%s```%s\n%.*s\n```\n%s%s%s%sQuestion: %s\n",
        ide_name, cc_bin ? cc_bin : "cc", app->file_count,
        active_file ? active_file->path : "unnamed",
        lang ? lang->name : "Plain Text",
        (active_file && active_file->text &&
         timui_borland_text_dirty(active_file->text))
            ? "modified"
            : "saved",
        cur_line, cur_col, app->dock_left ? "open" : "closed",
        app->dock_right ? "open" : "closed",
        app->dock_bottom ? "open" : "closed", app->dbg.breakpoint_count,
        outline_buf[0] ? outline_buf : "  (none)\n", fence, (int)doc_bytes,
        doc_ptr, sel_buf, diag_buf, history_buf[0] ? "Recent Chat:\n" : "",
        history_buf, app->ed.query);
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
    if (c == '\n') {
      if (allow_newlines)
        temp[ins_len++] = '\n';
      else
        temp[ins_len++] = ' ';
    } else if (c == '\t') {
      temp[ins_len++] = ' ';
    } else if (c < 0x20 || c == 0x7f) {
      continue;
    } else {
      temp[ins_len++] = (char)c;
    }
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
                                 size_t cap, const TimuiEvent *ev) {
  TimuiKey key;
  uint32_t cp, mods;
  (void)cap;
  if (!buf || !len || !cursor || !ev || ev->kind != TIMUI_EVENT_KEY ||
      ev->as.key.action == TIMUI_KEY_RELEASE)
    return false;
  if (*cursor > *len)
    *cursor = *len;
  key = ev->as.key.key;
  cp = ev->as.key.codepoint;
  mods = ev->as.key.mods;
  if (cp >= 'A' && cp <= 'Z')
    cp = cp + 32u;

  if (key == TIMUI_KEY_LEFT || ((mods & TIMUI_MOD_CTRL) && cp == 'b')) {
    if (*cursor > 0) {
      *cursor = timui_grapheme_prev(buf, *len, *cursor);
      return true;
    }
  } else if (key == TIMUI_KEY_RIGHT || ((mods & TIMUI_MOD_CTRL) && cp == 'f')) {
    if (*cursor < *len) {
      *cursor = timui_grapheme_next(buf, *len, *cursor);
      return true;
    }
  } else if (key == TIMUI_KEY_HOME || ((mods & TIMUI_MOD_CTRL) && cp == 'a')) {
    if (*cursor != 0) {
      *cursor = 0;
      return true;
    }
  } else if (key == TIMUI_KEY_END || ((mods & TIMUI_MOD_CTRL) && cp == 'e')) {
    if (*cursor != *len) {
      *cursor = *len;
      return true;
    }
  } else if (key == TIMUI_KEY_BACKSPACE || cp == 0x08 || cp == 0x7f) {
    if (*cursor > 0) {
      size_t prev = timui_grapheme_prev(buf, *len, *cursor);
      size_t diff = *cursor - prev;
      memmove(buf + prev, buf + *cursor, *len - *cursor);
      *len -= diff;
      *cursor = prev;
      buf[*len] = '\0';
      return true;
    }
  } else if (key == TIMUI_KEY_DELETE ||
             ((mods & TIMUI_MOD_CTRL) && cp == 'd')) {
    if (*cursor < *len) {
      size_t next = timui_grapheme_next(buf, *len, *cursor);
      size_t diff = next - *cursor;
      memmove(buf + *cursor, buf + next, *len - next);
      *len -= diff;
      buf[*len] = '\0';
      return true;
    }
  } else if ((mods & TIMUI_MOD_CTRL) && cp == 'u') {
    if (*cursor > 0) {
      memmove(buf, buf + *cursor, *len - *cursor);
      *len -= *cursor;
      *cursor = 0;
      buf[*len] = '\0';
      return true;
    }
  } else if ((mods & TIMUI_MOD_CTRL) && cp == 'k') {
    if (*cursor < *len) {
      *len = *cursor;
      buf[*len] = '\0';
      return true;
    }
  }
  return false;
}

static bool sample_is_paste_key_(const TimuiEvent *ev) {
  if (!ev)
    return false;
  if (ev->kind == TIMUI_EVENT_KEY && ev->as.key.action != TIMUI_KEY_RELEASE) {
    uint32_t cp = ev->as.key.codepoint;
    uint32_t mods = ev->as.key.mods;
    char opt = sample_macos_option_key_(cp);
    if (cp >= 'A' && cp <= 'Z')
      cp += 32u;
    if (ev->as.key.key == TIMUI_KEY_INSERT && (mods & TIMUI_MOD_SHIFT))
      return true;
    if ((mods & (TIMUI_MOD_CTRL | TIMUI_MOD_SUPER | TIMUI_MOD_ALT)) &&
        (cp == 'v' || cp == 0x16u))
      return true;
    if ((mods & TIMUI_MOD_CTRL) && (cp == 'y' || cp == 0x19u))
      return true;
    if (opt == 'v')
      return true;
  } else if (ev->kind == TIMUI_EVENT_TEXT) {
    if (sample_macos_option_key_(ev->as.text.codepoint) == 'v')
      return true;
  }
  return false;
}

static bool sample_paste_from_clipboard_(SampleApp *app, char *buf, size_t *len,
                                         size_t *cursor, size_t cap,
                                         bool allow_newlines) {
  char clip[1024];
  size_t clen = 0;
  if (!app || !buf || !len || !cursor)
    return false;
  if ((app->tty_session && !getenv("TIMUI_NO_OS_CLIPBOARD")) ||
      getenv("TIMUI_CLIPBOARD_TEXT") != NULL) {
    clen = turbo_c_clipboard_paste(clip, sizeof(clip));
  }
  if (clen == 0 && app->ed.copied_len > 0) {
    clen = app->ed.copied_len < sizeof(clip) - 1u ? app->ed.copied_len
                                                  : sizeof(clip) - 1u;
    memcpy(clip, app->ed.copied, clen);
    clip[clen] = '\0';
  }
  if (clen == 0 && app->workbench) {
    TimuiBorlandWorkbenchModel raw;
    if (timui_borland_workbench_snapshot(app->workbench, &raw) ==
            TIMUI_BORLAND_OK &&
        raw.clipboard.ptr && raw.clipboard.len > 0) {
      clen = raw.clipboard.len < sizeof(clip) - 1u ? raw.clipboard.len
                                                   : sizeof(clip) - 1u;
      memcpy(clip, raw.clipboard.ptr, clen);
      clip[clen] = '\0';
    }
  }
  if (clen == 0)
    return false;
  return sample_buf_insert_bytes_(buf, len, cursor, cap, clip, clen,
                                  allow_newlines);
}

static bool sample_buf_handle_paste_(char *buf, size_t *len, size_t *cursor,
                                     size_t cap, bool allow_newlines,
                                     TimuiFrame *frame,
                                     const TimuiRoutedEvent *re,
                                     bool *paste_active) {
  if (!re)
    return false;
  if (re->kind == TIMUI_ROUTED_PASTE_BEGIN) {
    (void)timui_frame_event_claim(frame, re->token);
    if (paste_active)
      *paste_active = true;
    return true;
  }
  if (re->kind == TIMUI_ROUTED_PASTE_END ||
      re->kind == TIMUI_ROUTED_PASTE_ABORT) {
    (void)timui_frame_event_claim(frame, re->token);
    if (paste_active)
      *paste_active = false;
    return true;
  }
  if (re->event.kind == TIMUI_EVENT_PASTE) {
    (void)timui_frame_event_claim(frame, re->token);
    if (re->event.as.paste.ptr && re->event.as.paste.len > 0) {
      sample_buf_insert_bytes_(buf, len, cursor, cap, re->event.as.paste.ptr,
                               re->event.as.paste.len, allow_newlines);
    }
    return true;
  }
  return false;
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

/* Copies text into app->ed.copied, syncs to the OS clipboard when available,
 * and emits OSC 52 to the terminal clipboard in an interactive TTY session. */
static void sample_ed_copy_to_clipboard_(SampleApp *app, const char *src,
                                         size_t len) {
  static const char b64[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  size_t copy_len;
  if (!app || !src || len == 0)
    return;
  copy_len =
      len < sizeof(app->ed.copied) - 1u ? len : sizeof(app->ed.copied) - 1u;
  memcpy(app->ed.copied, src, copy_len);
  app->ed.copied[copy_len] = '\0';
  app->ed.copied_len = copy_len;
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
    (void)write(STDOUT_FILENO, osc, pos);
  }
  sample_message_(app, "Copied from Ed chat to clipboard", false);
}

static void sample_ed_copy_selection_(SampleApp *app) {
  char buf[4096];
  size_t len = 0;
  int sx0 = app->ed.sel_start_x, sy0 = app->ed.sel_start_y;
  int sx1 = app->ed.sel_end_x, sy1 = app->ed.sel_end_y;
  int ry;
  if (!app->ed.sel_active)
    return;
  if (sy0 > sy1 || (sy0 == sy1 && sx0 > sx1)) {
    int tx_tmp = sx0, ty_tmp = sy0;
    sx0 = sx1;
    sy0 = sy1;
    sx1 = tx_tmp;
    sy1 = ty_tmp;
  }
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
    if (app->dock_right && (app->ed.input_focused || app->ed.paste_active)) {
      if (sample_buf_handle_paste_(app->ed.input, &app->ed.input_len,
                                   &app->ed.input_cursor, sizeof(app->ed.input),
                                   false, frame, &events[i],
                                   &app->ed.paste_active)) {
        app->ed.used = true;
        app->ed.input_focused = true;
        timui_request_redraw(app->ui);
        continue;
      }
    }
    if (ev.kind == TIMUI_EVENT_MOUSE) {
      if (ev.as.mouse.wheel_y != 0 && app->dock_right && pane.w > 0 &&
          ev.as.mouse.x >= pane.x && ev.as.mouse.x < pane.x + pane.w &&
          ev.as.mouse.y >= pane.y && ev.as.mouse.y < pane.y + pane.h) {
        (void)timui_frame_event_claim(frame, events[i].token);
        app->ed.scroll_y -= ev.as.mouse.wheel_y * 2;
        if (app->ed.scroll_y > app->ed.max_scroll_y)
          app->ed.scroll_y = app->ed.max_scroll_y;
        if (app->ed.scroll_y < 0)
          app->ed.scroll_y = 0;
        timui_request_redraw(app->ui);
        continue;
      }
      if (app->ed.sel_dragging) {
        if (ev.as.mouse.motion && ev.as.mouse.button == 0) {
          (void)timui_frame_event_claim(frame, events[i].token);
          app->ed.sel_end_x = ev.as.mouse.x;
          app->ed.sel_end_y = ev.as.mouse.y;
          app->ed.sel_active = (app->ed.sel_start_x != app->ed.sel_end_x ||
                                app->ed.sel_start_y != app->ed.sel_end_y);
          timui_request_redraw(app->ui);
          continue;
        }
        if (ev.as.mouse.released ||
            (ev.as.mouse.motion && ev.as.mouse.button != 0)) {
          (void)timui_frame_event_claim(frame, events[i].token);
          if (ev.as.mouse.released) {
            app->ed.sel_end_x = ev.as.mouse.x;
            app->ed.sel_end_y = ev.as.mouse.y;
            app->ed.sel_active = (app->ed.sel_start_x != app->ed.sel_end_x ||
                                  app->ed.sel_start_y != app->ed.sel_end_y);
          }
          app->ed.sel_dragging = false;
          if (app->ed.sel_active)
            sample_ed_copy_selection_(app);
          timui_request_redraw(app->ui);
          continue;
        }
      }
      if (ev.as.mouse.pressed && !ev.as.mouse.motion) {
        TimuiRect lp = app->dock_layout.left.pane;
        int lbtn_w = app->args.ascii ? 4 : 3;
        int lbtn_x = lp.x + lp.w - lbtn_w - 1;
        int rbtn_w = app->args.ascii ? 4 : 3;
        int rbtn_x = pane.x + pane.w - rbtn_w - 1;
        if (ev.as.mouse.button == 0 && app->dock_left && lp.w >= 12 &&
            ev.as.mouse.y == lp.y && ev.as.mouse.x >= lbtn_x &&
            ev.as.mouse.x < lp.x + lp.w) {
          SampleModel model;
          (void)timui_frame_event_claim(frame, events[i].token);
          if (sample_model_(app, &model)) {
            TimuiBorlandDockSpec old_spec =
                sample_dock_spec_(app, app->desktop);
            app->dock_left = false;
            model.value.sidebar.focused = false;
            sample_dock_refit_(app, &model, old_spec);
            (void)timui_borland_workbench_editor_replace(app->workbench,
                                                         &model.value);
          } else {
            app->dock_left = false;
          }
          if (app->run_supported && app->ui)
            timui_full_redraw(app->ui);
          timui_request_redraw(app->ui);
          continue;
        }
        if (ev.as.mouse.button == 0 && app->dock_right && pane.w >= 10 &&
            ev.as.mouse.y == pane.y && ev.as.mouse.x >= rbtn_x &&
            ev.as.mouse.x < pane.x + pane.w) {
          SampleModel model;
          (void)timui_frame_event_claim(frame, events[i].token);
          app->ed.input_focused = false;
          if (sample_model_(app, &model)) {
            TimuiBorlandDockSpec old_spec =
                sample_dock_spec_(app, app->desktop);
            app->dock_right = false;
            sample_dock_refit_(app, &model, old_spec);
            (void)timui_borland_workbench_editor_replace(app->workbench,
                                                         &model.value);
          } else {
            app->dock_right = false;
          }
          if (app->run_supported && app->ui)
            timui_full_redraw(app->ui);
          timui_request_redraw(app->ui);
          continue;
        }
        if (app->dock_right &&
            (app->ed.used || app->ed.input_focused || app->run_supported ||
             app->tty_session) &&
            pane.w > 0 && ev.as.mouse.x >= pane.x &&
            ev.as.mouse.x < pane.x + pane.w && ev.as.mouse.y >= pane.y &&
            ev.as.mouse.y < pane.y + pane.h) {
          (void)timui_frame_event_claim(frame, events[i].token);
          app->ed.used = true;
          app->ed.input_focused = true;
          if (ev.as.mouse.button == 1) {
            (void)sample_paste_from_clipboard_(
                app, app->ed.input, &app->ed.input_len, &app->ed.input_cursor,
                sizeof(app->ed.input), false);
          } else if (ev.as.mouse.button == 0 && ev.as.mouse.y > pane.y &&
                     ev.as.mouse.y < chat_bot) {
            app->ed.sel_dragging = true;
            app->ed.sel_active = false;
            app->ed.sel_start_x = ev.as.mouse.x;
            app->ed.sel_start_y = ev.as.mouse.y;
            app->ed.sel_end_x = ev.as.mouse.x;
            app->ed.sel_end_y = ev.as.mouse.y;
          } else if (ev.as.mouse.button == 0) {
            app->ed.sel_active = false;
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
      bool is_alt_a = false;
      bool is_other_hotkey = false;

      if (sample_is_paste_key_(&ev)) {
        (void)timui_frame_event_claim(frame, events[i].token);
        if (sample_paste_from_clipboard_(app, app->ed.input, &app->ed.input_len,
                                         &app->ed.input_cursor,
                                         sizeof(app->ed.input), false))
          timui_request_redraw(app->ui);
        continue;
      }

      if (ev.kind == TIMUI_EVENT_KEY) {
        char opt = sample_macos_option_key_(ev.as.key.codepoint);
        if (ev.as.key.mods & TIMUI_MOD_ALT) {
          if (ev.as.key.codepoint == 'a' || ev.as.key.codepoint == 'A' ||
              opt == 'a')
            is_alt_a = true;
          else if (opt == 'c' || ev.as.key.codepoint == 'c' ||
                   ev.as.key.codepoint == 'C') {
            (void)timui_frame_event_claim(frame, events[i].token);
            if (app->ed.sel_active)
              sample_ed_copy_selection_(app);
            else if (app->ed.len > 0)
              sample_ed_copy_to_clipboard_(app, app->ed.text, app->ed.len);
            timui_request_redraw(app->ui);
            continue;
          } else
            is_other_hotkey = true;
        } else if (opt == 'a') {
          is_alt_a = true;
        } else if (opt == 'c') {
          (void)timui_frame_event_claim(frame, events[i].token);
          if (app->ed.sel_active)
            sample_ed_copy_selection_(app);
          else if (app->ed.len > 0)
            sample_ed_copy_to_clipboard_(app, app->ed.text, app->ed.len);
          timui_request_redraw(app->ui);
          continue;
        } else if ((ev.as.key.key >= TIMUI_KEY_F1 &&
                    ev.as.key.key <= TIMUI_KEY_F12) ||
                   opt != 0) {
          is_other_hotkey = true;
        }
      } else if (ev.kind == TIMUI_EVENT_TEXT) {
        char opt = sample_macos_option_key_(ev.as.text.codepoint);
        if (opt == 'a')
          is_alt_a = true;
        else if (opt == 'c') {
          (void)timui_frame_event_claim(frame, events[i].token);
          if (app->ed.sel_active)
            sample_ed_copy_selection_(app);
          else if (app->ed.len > 0)
            sample_ed_copy_to_clipboard_(app, app->ed.text, app->ed.len);
          timui_request_redraw(app->ui);
          continue;
        } else if (opt != 0)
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
          if (app->ed.sel_active)
            app->ed.sel_active = false;
          else
            app->ed.input_focused = false;
          timui_request_redraw(app->ui);
        } else if ((ev.as.key.mods & (TIMUI_MOD_CTRL | TIMUI_MOD_SUPER)) &&
                   (ev.as.key.codepoint == 'c' || ev.as.key.codepoint == 'C' ||
                    ev.as.key.codepoint == 0x03u) &&
                   (app->ed.sel_active || app->ed.input_len == 0)) {
          (void)timui_frame_event_claim(frame, events[i].token);
          if (app->ed.sel_active)
            sample_ed_copy_selection_(app);
          else if (app->ed.len > 0)
            sample_ed_copy_to_clipboard_(app, app->ed.text, app->ed.len);
          timui_request_redraw(app->ui);
        } else if ((ev.as.key.mods & TIMUI_MOD_CTRL) &&
                   (ev.as.key.codepoint == 'o' || ev.as.key.codepoint == 'O' ||
                    ev.as.key.codepoint == 0x0fu)) {
          (void)timui_frame_event_claim(frame, events[i].token);
          app->ed.show_borders = !app->ed.show_borders;
          timui_request_redraw(app->ui);
        } else if (ev.as.key.key == TIMUI_KEY_PAGE_UP ||
                   (ev.as.key.key == TIMUI_KEY_UP &&
                    (app->ed.input_len == 0 ||
                     (ev.as.key.mods & (TIMUI_MOD_SHIFT | TIMUI_MOD_CTRL))))) {
          int step = ev.as.key.key == TIMUI_KEY_PAGE_UP ? 4 : 2;
          (void)timui_frame_event_claim(frame, events[i].token);
          app->ed.scroll_y -= step;
          if (app->ed.scroll_y < 0)
            app->ed.scroll_y = 0;
          timui_request_redraw(app->ui);
        } else if (ev.as.key.key == TIMUI_KEY_PAGE_DOWN ||
                   (ev.as.key.key == TIMUI_KEY_DOWN &&
                    (app->ed.input_len == 0 ||
                     (ev.as.key.mods & (TIMUI_MOD_SHIFT | TIMUI_MOD_CTRL))))) {
          int step = ev.as.key.key == TIMUI_KEY_PAGE_DOWN ? 4 : 2;
          (void)timui_frame_event_claim(frame, events[i].token);
          app->ed.scroll_y += step;
          if (app->ed.scroll_y > app->ed.max_scroll_y)
            app->ed.scroll_y = app->ed.max_scroll_y;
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
            app->ed.input_cursor = 0;
            app->ed.input[0] = '\0';
            timui_request_redraw(app->ui);
          }
        } else if (sample_buf_edit_key_(app->ed.input, &app->ed.input_len,
                                        &app->ed.input_cursor,
                                        sizeof(app->ed.input), &ev)) {
          (void)timui_frame_event_claim(frame, events[i].token);
          timui_request_redraw(app->ui);
        }
      } else if (ev.kind == TIMUI_EVENT_TEXT) {
        if (sample_buf_insert_cp_(app->ed.input, &app->ed.input_len,
                                  &app->ed.input_cursor, sizeof(app->ed.input),
                                  ev.as.text.codepoint)) {
          (void)timui_frame_event_claim(frame, events[i].token);
          timui_request_redraw(app->ui);
        }
      }
    }
  }
}

static void sample_console_seed_(SampleApp *app) {
  if (app->console.seeded)
    return;
  app->console.seeded = true;
  (void)snprintf(app->console.nick, sizeof(app->console.nick), "anon");
  const char *chan = "#c11";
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
  if (lang && lang->name) {
    if (strstr(lang->name, "Haskell") ||
        (lang->lsp_language_id && strstr(lang->lsp_language_id, "haskell")))
      chan = "#haskell";
    else if (strstr(lang->name, "Scheme") ||
             (lang->lsp_language_id && strstr(lang->lsp_language_id, "scheme")))
      chan = "#scheme";
    else if (strstr(lang->name, "Prolog") ||
             (lang->lsp_language_id && strstr(lang->lsp_language_id, "prolog")))
      chan = "#prolog";
  }
  (void)snprintf(app->console.channel, sizeof(app->console.channel), "%s",
                 chan);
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

static void sample_console_handle_(SampleApp *app, TimuiFrame *frame) {
  const TimuiRoutedEvent *events = NULL;
  size_t count = 0, i;
  if (!app || timui_frame_events(frame, &events, &count) != TIMUI_OK ||
      !events || !count)
    return;
  TimuiCellBuffer *buffer = timui_frame_buffer(frame);
  int buf_w = buffer ? buffer->w : app->terminal_w;
  int buf_h = buffer ? buffer->h : app->terminal_h;
  int con_h = 12;
  if (con_h > buf_h - 3)
    con_h = buf_h - 3;
  if (con_h < 4)
    con_h = 4;
  TimuiRect con_rect = {0, 1, buf_w, con_h + 1};

  for (i = 0; i < count; ++i) {
    TimuiEvent ev;
    bool is_toggle = false;
    if (events[i].claimed)
      continue;
    ev = events[i].event;

    if (ev.kind == TIMUI_EVENT_KEY && ev.as.key.action != TIMUI_KEY_RELEASE) {
      char opt = sample_macos_option_key_(ev.as.key.codepoint);
      if (ev.as.key.key == TIMUI_KEY_F12 && !app->args.demo &&
          (app->run_supported || app->tty_session))
        is_toggle = true;
      else if ((ev.as.key.mods & TIMUI_MOD_ALT) && ev.as.key.codepoint == '`')
        is_toggle = true;
      else if (opt == '`')
        is_toggle = true;
    } else if (ev.kind == TIMUI_EVENT_TEXT) {
      char opt = sample_macos_option_key_(ev.as.text.codepoint);
      if (opt == '`')
        is_toggle = true;
    }

    if (is_toggle) {
      (void)timui_frame_event_claim(frame, events[i].token);
      sample_console_toggle_(app, NULL, NULL);
      continue;
    }

    if (!app->console.visible)
      continue;

    /* Claim click inside console */
    if (ev.kind == TIMUI_EVENT_MOUSE) {
      if (ev.as.mouse.x >= con_rect.x &&
          ev.as.mouse.x < con_rect.x + con_rect.w &&
          ev.as.mouse.y >= con_rect.y &&
          ev.as.mouse.y < con_rect.y + con_rect.h) {
        (void)timui_frame_event_claim(frame, events[i].token);
      }
      continue;
    }

    if (sample_buf_handle_paste_(app->console.input, &app->console.input_len,
                                 &app->console.input_cursor,
                                 sizeof(app->console.input), false, frame,
                                 &events[i], NULL)) {
      timui_request_redraw(app->ui);
      continue;
    }

    if (sample_is_paste_key_(&ev)) {
      (void)timui_frame_event_claim(frame, events[i].token);
      if (sample_paste_from_clipboard_(
              app, app->console.input, &app->console.input_len,
              &app->console.input_cursor, sizeof(app->console.input), false))
        timui_request_redraw(app->ui);
      continue;
    }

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
          while (*cmd == ' ')
            cmd++;
          if (strcmp(cmd, "/clear") == 0) {
            app->console.line_count = 0;
          } else if (strncmp(cmd, "/nick ", 6) == 0) {
            const char *arg = cmd + 6;
            while (*arg == ' ')
              arg++;
            if (*arg) {
              (void)snprintf(app->console.nick, sizeof(app->console.nick), "%s",
                             arg);
              char msg[128];
              (void)snprintf(msg, sizeof(msg), "You are now known as %s",
                             app->console.nick);
              sample_console_push_(app, "*", msg);
            }
          } else if (strncmp(cmd, "/join ", 6) == 0) {
            const char *arg = cmd + 6;
            while (*arg == ' ')
              arg++;
            if (*arg) {
              (void)snprintf(app->console.channel, sizeof(app->console.channel),
                             "%s", arg);
              char msg[128];
              (void)snprintf(msg, sizeof(msg), "Joined %s",
                             app->console.channel);
              sample_console_push_(app, "*", msg);
            }
          } else {
            sample_console_push_(app, app->console.nick, app->console.input);
            app->console.query_active = true;
            SampleModel model;
            const SampleModel *mp = sample_model_(app, &model) ? &model : NULL;
            sample_ed_start_query_(app, mp, app->console.input,
                                   app->console.input_len);
          }
          app->console.input[0] = '\0';
          app->console.input_len = 0;
          app->console.input_cursor = 0;
          timui_request_redraw(app->ui);
        }
        continue;
      }
      if (sample_buf_edit_key_(app->console.input, &app->console.input_len,
                               &app->console.input_cursor,
                               sizeof(app->console.input), &ev)) {
        (void)timui_frame_event_claim(frame, events[i].token);
        timui_request_redraw(app->ui);
        continue;
      }
      (void)timui_frame_event_claim(frame, events[i].token);
      continue;
    }

    if (ev.kind == TIMUI_EVENT_TEXT) {
      (void)timui_frame_event_claim(frame, events[i].token);
      sample_buf_insert_cp_(app->console.input, &app->console.input_len,
                            &app->console.input_cursor,
                            sizeof(app->console.input), ev.as.text.codepoint);
      timui_request_redraw(app->ui);
      continue;
    }
  }
}

static void sample_paint_console_(SampleApp *app, TimuiCellBuffer *buffer) {
  if (!app->console.visible || app->modal || !buffer || buffer->h < 5 ||
      buffer->w < 10)
    return;
  int con_h = 12;
  if (con_h > buffer->h - 3)
    con_h = buffer->h - 3;
  if (con_h < 4)
    con_h = 4;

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
    if (line->sender[0] == '*') {
      TimuiStyle topic_st = {0xffff55u, 0x000000u, 0};
      char buf[600];
      (void)snprintf(buf, sizeof(buf), "* %s", line->text);
      sample_draw_text_clipped_(buffer, 1, hy, buf, strlen(buf),
                                (size_t)(buffer->w - 2), topic_st);
    } else if (strcmp(line->sender, "ed") == 0) {
      TimuiStyle ed_st = {0x55ff55u, 0x000000u, TIMUI_ATTR_BOLD};
      TimuiStyle txt_st = {0x55ff55u, 0x000000u, 0};
      timui_draw_text(buffer, 1, hy, (TimuiStr){"<ed> ", 5}, ed_st);
      sample_draw_text_clipped_(buffer, 6, hy, line->text, strlen(line->text),
                                (size_t)(buffer->w - 7), txt_st);
    } else {
      TimuiStyle nick_st = {0x55ffffu, 0x000000u, TIMUI_ATTR_BOLD};
      TimuiStyle txt_st = {0xffffffu, 0x000000u, 0};
      char tag[32];
      (void)snprintf(tag, sizeof(tag), "<%s> ", line->sender);
      size_t tlen = strlen(tag);
      timui_draw_text(buffer, 1, hy, (TimuiStr){tag, tlen}, nick_st);
      if (buffer->w > 1 + (int)tlen) {
        sample_draw_text_clipped_(buffer, 1 + (int)tlen, hy, line->text,
                                  strlen(line->text),
                                  (size_t)(buffer->w - 2 - (int)tlen), txt_st);
      }
    }
  }

  char pbuf[128];
  (void)snprintf(pbuf, sizeof(pbuf), "[%s] %s > ",
                 app->console.nick[0] ? app->console.nick : "anon",
                 app->console.channel[0] ? app->console.channel : "#c11");
  size_t plen = strlen(pbuf);
  TimuiStyle pst = {0xffff55u, 0x000000u, TIMUI_ATTR_BOLD};
  timui_draw_text(buffer, 1, con_h, (TimuiStr){pbuf, plen}, pst);

  int in_x = 1 + (int)plen;
  int in_w = buffer->w - in_x - 1;
  if (in_w > 0) {
    size_t cur = app->console.input_cursor;
    if (cur > app->console.input_len)
      cur = app->console.input_len;
    size_t cur_col = sample_utf8_cols_(app->console.input, cur);
    size_t iskip = 0;
    if (cur_col >= (size_t)in_w)
      iskip = cur_col - (size_t)in_w + 1u;
    if (app->console.input_len > iskip) {
      sample_draw_text_clipped_(buffer, in_x, con_h, app->console.input + iskip,
                                app->console.input_len - iskip, (size_t)in_w,
                                bg_st);
    }
    int cx = in_x + (int)(cur_col - iskip);
    if (cx >= buffer->w - 1)
      cx = buffer->w - 2;
    TimuiStyle cur_st = bg_st;
    cur_st.attrs ^= TIMUI_ATTR_REVERSE;
    if (cur < app->console.input_len) {
      size_t next =
          timui_grapheme_next(app->console.input, app->console.input_len, cur);
      timui_draw_text(buffer, cx, con_h,
                      (TimuiStr){app->console.input + cur, next - cur}, cur_st);
    } else {
      timui_draw_text(buffer, cx, con_h, (TimuiStr){" ", 1}, cur_st);
    }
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
                 "[ %s | IRC/SimpleX Drop-Down Console (F12 / Alt-`) ]",
                 app->console.channel[0] ? app->console.channel : "#c11");
  size_t tlen = strlen(title_buf);
  if ((int)tlen + 4 <= buffer->w) {
    timui_draw_text(buffer, 3, bar_y, (TimuiStr){title_buf, tlen}, title_st);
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
    if (sample_buf_handle_paste_(app->ed.cfg_buf[fld], &app->ed.cfg_len[fld],
                                 &app->ed.cfg_cursor[fld],
                                 sizeof(app->ed.cfg_buf[fld]), false, frame,
                                 &events[i], &app->ed.paste_active)) {
      timui_request_redraw(app->ui);
      continue;
    }
    if (sample_is_paste_key_(&ev)) {
      (void)timui_frame_event_claim(frame, events[i].token);
      if (sample_paste_from_clipboard_(
              app, app->ed.cfg_buf[fld], &app->ed.cfg_len[fld],
              &app->ed.cfg_cursor[fld], sizeof(app->ed.cfg_buf[fld]), false))
        timui_request_redraw(app->ui);
      continue;
    }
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
    if (ev.kind == TIMUI_EVENT_KEY || ev.kind == TIMUI_EVENT_TEXT) {
      uint32_t cp = ev.kind == TIMUI_EVENT_KEY ? ev.as.key.codepoint
                                               : ev.as.text.codepoint;
      char opt = sample_macos_option_key_(cp);
      char alt_ch = opt ? opt
                        : ((ev.kind == TIMUI_EVENT_KEY &&
                            (ev.as.key.mods & TIMUI_MOD_ALT))
                               ? (char)(cp | 0x20u)
                               : 0);
      if (alt_ch == 'e' || alt_ch == 'a' || alt_ch == 'm') {
        app->ed.config_field = alt_ch == 'e' ? 0 : (alt_ch == 'a' ? 1 : 2);
        (void)timui_frame_event_claim(frame, events[i].token);
        timui_request_redraw(app->ui);
        continue;
      }
      if (opt != 0) {
        (void)timui_frame_event_claim(frame, events[i].token);
        continue;
      }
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
      } else if (sample_buf_edit_key_(app->ed.cfg_buf[fld],
                                      &app->ed.cfg_len[fld],
                                      &app->ed.cfg_cursor[fld],
                                      sizeof(app->ed.cfg_buf[fld]), &ev)) {
        (void)timui_frame_event_claim(frame, events[i].token);
        timui_request_redraw(app->ui);
        continue;
      }
    } else if (ev.kind == TIMUI_EVENT_TEXT) {
      (void)timui_frame_event_claim(frame, events[i].token);
      if (sample_buf_insert_cp_(app->ed.cfg_buf[fld], &app->ed.cfg_len[fld],
                                &app->ed.cfg_cursor[fld],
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
      const char *val = app->ed.cfg_buf[f_idx];
      size_t vlen = app->ed.cfg_len[f_idx];
      size_t cur = app->ed.cfg_cursor[f_idx];
      if (cur > vlen)
        cur = vlen;
      size_t cur_col = sample_utf8_cols_(val, cur);
      size_t skip = 0;
      if (cur_col >= (size_t)vw)
        skip = cur_col - (size_t)vw + 1u;
      timui_draw_text(buffer, lx, fy, (TimuiStr){labels[f_idx], 9},
                      SAMPLE_CARD_BOLD_STYLE);
      timui_draw_text(buffer, lx, fy, (TimuiStr){labels[f_idx], 1},
                      SAMPLE_CARD_HOTKEY_STYLE);
      timui_draw_fill(buffer, (TimuiRect){vx, fy, vw, 1}, val_st);
      if (vlen > skip)
        sample_draw_text_clipped_(buffer, vx, fy, val + skip, vlen - skip,
                                  (size_t)vw, val_st);
      if (active) {
        int cx = vx + (int)(cur_col - skip);
        if (cx >= vx + vw)
          cx = vx + vw - 1;
        TimuiStyle cur_st = val_st;
        cur_st.attrs ^= TIMUI_ATTR_REVERSE;
        if (cur < vlen) {
          size_t next = timui_grapheme_next(val, vlen, cur);
          timui_draw_text(buffer, cx, fy, (TimuiStr){val + cur, next - cur},
                          cur_st);
        } else {
          timui_draw_text(buffer, cx, fy, (TimuiStr){" ", 1}, cur_st);
        }
      }
    }
    if (mw->rect.w > 20) {
      size_t hlen = sizeof(hint) - 1u;
      if ((int)hlen > mw->rect.w - 6)
        hlen = (size_t)(mw->rect.w - 6);
      timui_draw_text(buffer, lx, mw->rect.y + 7, (TimuiStr){hint, hlen},
                      SAMPLE_CARD_BASE_STYLE);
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
    app->ed.cfg_cursor[i] = app->ed.cfg_len[i];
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
  (void)snprintf(app->ed.provider, sizeof app->ed.provider, "%s",
                 sample_ed_provider_for_endpoint_(app->ed.endpoint));
  if (app->run_supported)
    sample_ed_config_save_(app);
  sample_log_message_(app, "Ed configured");
  sample_close_modal_(app);
  return 1;
}

#endif
