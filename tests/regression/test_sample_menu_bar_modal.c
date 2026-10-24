/* Regression: modal ownership must block F10, not just menu-bar clicks.
 * User report 2026-10-04; scoped follow-up independent source review.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#define main menu_bar_previous_main_
#include "test_sample_menu_bar.c"
#undef main
int main(void) {
  MenuFixture f;
  TimuiBorlandTextSnapshot path;
  open_(&f);
  step_(&f);
  keys_(&f, "\033OR");
  assert(f.app->modal);
  keys_(&f, "\033[21~s");
  assert(timui_borland_text_snapshot(f.app->path_document, &path) ==
         TIMUI_BORLAND_OK);
  assert(path.length == 1 && path.bytes.ptr[0] == 's');
  assert(!row_has_(&f, 2, "Find"));
  keys_(&f, "\033[27u");
  assert(!f.app->modal);
  unchanged_(&f);
  close_(&f);
  puts("modal owns input across F10: PASS");
  return 0;
}
