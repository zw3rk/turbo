/* Optional Borland editor sample. Normal launch is interactive; --demo PATH
 * deliberately edits and saves that file through the same public workbench.
 * Use --frames N for finite capture without injecting edits or saving.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#define TIMUI_IMPLEMENTATION
#include "timui.h"
/* Native sample: keep the macOS Option glyph hotkeys that the legacy remap
 * provides, matching the Turbo C sample. */
#define TIMUI_BORLAND_LEGACY_OPTION_TEXT
#define TIMUI_BORLAND_IMPLEMENTATION
#include "timui_borland.h"
#if defined(TIMUI_BORLAND_NO_EDITOR) || defined(_WIN32)
#include <stdio.h>
int main(void) {
  fputs(
      "borland_editor requires the optional editor and POSIX sample adapters\n",
      stderr);
  return 1;
}
#else
#include "borland_sample.h"
int main(int argc, char **argv) {
  return borland_sample_run_profile(argc, argv, &sample_profile_editor_);
}
#endif
