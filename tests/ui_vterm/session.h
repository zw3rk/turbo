/* Independent libvterm session predicates for UI test harnesses.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#ifndef TIMUI_TEST_UI_VTERM_SESSION_H
#define TIMUI_TEST_UI_VTERM_SESSION_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct UiVtermSession UiVtermSession;
#define UI_VTERM_DEFAULT_COLOR UINT32_MAX
enum {
  UI_VTERM_BOLD = 1u << 0,
  UI_VTERM_ITALIC = 1u << 1,
  UI_VTERM_UNDERLINE = 1u << 2,
  UI_VTERM_REVERSE = 1u << 3,
  UI_VTERM_STRIKE = 1u << 4
};
typedef struct {
  uint32_t codepoint;
  int width;
  uint32_t foreground, background; /* RGB or UI_VTERM_DEFAULT_COLOR. */
  unsigned attributes;
} UiVtermCell;

/* Dimensions are capped at 200 rows/400 columns. Byte budget is cumulative;
 * invalid/over-budget feeds and invalid resizes preserve accepted state.
 * Empty feeds are valid. Partial control sequences stay pending in libvterm.
 * Calls must follow capture chronology, including resize between byte chunks.
 */
UiVtermSession *ui_vterm_create(int rows, int columns, size_t byte_budget);
void ui_vterm_destroy(UiVtermSession **session);
bool ui_vterm_feed(UiVtermSession *session, const void *bytes, size_t length);
bool ui_vterm_resize(UiVtermSession *session, int rows, int columns);
bool ui_vterm_size(const UiVtermSession *session, int *rows, int *columns);
/* Read caller-owned values. Invalid/unsupported queries leave outputs intact.
 * Cell queries have the same single-codepoint limits as cell predicates. */
bool ui_vterm_read_cell(UiVtermSession *session, int row, int column,
                        UiVtermCell *out, char *diagnostic, size_t capacity);
bool ui_vterm_read_cursor(UiVtermSession *session, int *row, int *column);

/* Zero-based cells/cursor. Comparisons normalize blank codepoint 0 to space,
 * and indexed colours through libvterm. Defaults remain distinct from RGB.
 * All five represented attribute bits compare exactly; underline is boolean.
 * No faint/font/pixel or Kitty graphics oracle. A trailing wide-cell marker
 * or combining sequence fails a single-codepoint predicate; do not skip it.
 * B07 will add independent width/cluster vectors. This adapter does not infer
 * correctness for untested Unicode shaping or unsupported terminal features.
 * On mismatch/invalid query, diagnostic is NUL-terminated when capacity > 0.
 */
bool ui_vterm_expect_cell(UiVtermSession *session, int row, int column,
                          const UiVtermCell *expected, char *diagnostic,
                          size_t capacity);
bool ui_vterm_expect_cursor(UiVtermSession *session, int row, int column,
                            char *diagnostic, size_t capacity);
#endif
