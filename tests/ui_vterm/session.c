/* Keep libvterm state across output chunks and explicit resize events.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#include "session.h"
#include <stdio.h>
#include <stdlib.h>
#include <vterm.h>

struct UiVtermSession {
  VTerm *terminal;
  VTermScreen *screen;
  size_t remaining_bytes;
};

static bool dimensions_(int rows, int columns) {
  return rows > 0 && rows <= 200 && columns > 0 && columns <= 400;
}

static bool fail_(char *diagnostic, size_t capacity, const char *message) {
  if (diagnostic && capacity) {
    int count = snprintf(diagnostic, capacity, "%s", message);
    if (count < 0)
      diagnostic[0] = '\0';
    else if ((size_t)count >= capacity)
      diagnostic[capacity - 1u] = '\0';
  }
  return false;
}

static bool equal_(uint32_t actual, uint32_t expected, const char *field,
                   char *diagnostic, size_t capacity) {
  if (actual == expected)
    return true;
  if (diagnostic && capacity) {
    int count =
        snprintf(diagnostic, capacity, "%s: expected 0x%lx, actual 0x%lx",
                 field, (unsigned long)expected, (unsigned long)actual);
    if (count < 0)
      diagnostic[0] = '\0';
    else if ((size_t)count >= capacity)
      diagnostic[capacity - 1u] = '\0';
  }
  return false;
}

UiVtermSession *ui_vterm_create(int rows, int columns, size_t byte_budget) {
  UiVtermSession *session;
  if (!dimensions_(rows, columns) || !byte_budget)
    return NULL;
  session = (UiVtermSession *)calloc(1, sizeof *session);
  if (!session)
    return NULL;
  session->terminal = vterm_new(rows, columns);
  if (!session->terminal) {
    free(session);
    return NULL;
  }
  vterm_set_utf8(session->terminal, 1);
  session->screen = vterm_obtain_screen(session->terminal);
  if (!session->screen) {
    ui_vterm_destroy(&session);
    return NULL;
  }
  vterm_screen_enable_altscreen(session->screen, 1);
  vterm_screen_reset(session->screen, 1);
  session->remaining_bytes = byte_budget;
  return session;
}
void ui_vterm_destroy(UiVtermSession **session) {
  if (!session || !*session)
    return;
  vterm_free((*session)->terminal);
  free(*session);
  *session = NULL;
}
bool ui_vterm_feed(UiVtermSession *session, const void *bytes, size_t length) {
  if (!session || (!bytes && length) || length > session->remaining_bytes)
    return false;
  if (!length)
    return true;
  if (vterm_input_write(session->terminal, (const char *)bytes, length) !=
      length)
    return false;
  session->remaining_bytes -= length;
  vterm_screen_flush_damage(session->screen);
  return true;
}
bool ui_vterm_resize(UiVtermSession *session, int rows, int columns) {
  if (!session || !dimensions_(rows, columns))
    return false;
  vterm_set_size(session->terminal, rows, columns);
  vterm_screen_flush_damage(session->screen);
  return true;
}
bool ui_vterm_size(const UiVtermSession *session, int *rows, int *columns) {
  if (!session || !rows || !columns)
    return false;
  vterm_get_size(session->terminal, rows, columns);
  return true;
}

static uint32_t colour_(UiVtermSession *session, VTermColor colour,
                        bool foreground) {
  if (foreground ? VTERM_COLOR_IS_DEFAULT_FG(&colour)
                 : VTERM_COLOR_IS_DEFAULT_BG(&colour))
    return UI_VTERM_DEFAULT_COLOR;
  vterm_screen_convert_color_to_rgb(session->screen, &colour);
  return ((uint32_t)colour.rgb.red << 16) | ((uint32_t)colour.rgb.green << 8) |
         colour.rgb.blue;
}

bool ui_vterm_read_cell(UiVtermSession *session, int row, int column,
                        UiVtermCell *out, char *diagnostic, size_t capacity) {
  VTermScreenCell actual = {0};
  unsigned attributes;
  int rows, columns;
  if (diagnostic && capacity)
    diagnostic[0] = '\0';
  if (!out || !ui_vterm_size(session, &rows, &columns) || row < 0 ||
      column < 0 || row >= rows || column >= columns)
    return fail_(diagnostic, capacity, "invalid cell query");
  if (!vterm_screen_get_cell(session->screen, (VTermPos){row, column}, &actual))
    return fail_(diagnostic, capacity, "cell unavailable");
  if (actual.chars[1] || actual.chars[0] == UINT32_MAX)
    return fail_(diagnostic, capacity, "unsupported multi-codepoint/wide tail");
  attributes = (actual.attrs.bold ? UI_VTERM_BOLD : 0u) |
               (actual.attrs.italic ? UI_VTERM_ITALIC : 0u) |
               (actual.attrs.underline ? UI_VTERM_UNDERLINE : 0u) |
               (actual.attrs.reverse ? UI_VTERM_REVERSE : 0u) |
               (actual.attrs.strike ? UI_VTERM_STRIKE : 0u);
  *out = (UiVtermCell){actual.chars[0] ? actual.chars[0] : ' ', actual.width,
                       colour_(session, actual.fg, true),
                       colour_(session, actual.bg, false), attributes};
  return true;
}
bool ui_vterm_expect_cell(UiVtermSession *session, int row, int column,
                          const UiVtermCell *expected, char *diagnostic,
                          size_t capacity) {
  UiVtermCell actual;
  if (!expected)
    return fail_(diagnostic, capacity, "invalid cell query");
  if (!ui_vterm_read_cell(session, row, column, &actual, diagnostic, capacity))
    return false;
  return equal_(actual.codepoint, expected->codepoint, "codepoint", diagnostic,
                capacity) &&
         equal_((uint32_t)actual.width, (uint32_t)expected->width, "width",
                diagnostic, capacity) &&
         equal_(actual.foreground, expected->foreground, "foreground",
                diagnostic, capacity) &&
         equal_(actual.background, expected->background, "background",
                diagnostic, capacity) &&
         equal_(actual.attributes, expected->attributes, "attributes",
                diagnostic, capacity);
}
bool ui_vterm_read_cursor(UiVtermSession *session, int *row, int *column) {
  VTermPos cursor;
  if (!session || !row || !column)
    return false;
  vterm_state_get_cursorpos(vterm_obtain_state(session->terminal), &cursor);
  *row = cursor.row;
  *column = cursor.col;
  return true;
}
bool ui_vterm_expect_cursor(UiVtermSession *session, int row, int column,
                            char *diagnostic, size_t capacity) {
  VTermPos cursor;
  int rows, columns;
  if (diagnostic && capacity)
    diagnostic[0] = '\0';
  if (!ui_vterm_size(session, &rows, &columns) || row < 0 || column < 0 ||
      row >= rows || column >= columns)
    return fail_(diagnostic, capacity, "invalid cursor query");
  vterm_state_get_cursorpos(vterm_obtain_state(session->terminal), &cursor);
  return equal_((uint32_t)cursor.row, (uint32_t)row, "cursor row", diagnostic,
                capacity) &&
         equal_((uint32_t)cursor.col, (uint32_t)column, "cursor column",
                diagnostic, capacity);
}
