/* Turbo C style sample workbench. Compile (F9) saves and builds asynchronously;
 * Run (Ctrl-F9) builds and runs the program on the foreground terminal.
 * Use --lang to select a language profile; --demo PATH performs scripted edits.
 * See --help for controls.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#define TIMUI_IMPLEMENTATION
#include "timui.h"
/* Native sample: keep the macOS Option glyph hotkeys (Option+F File,
 * Option+W Window, Option+X quit, ...) that the legacy remap provides. */
#define TIMUI_BORLAND_LEGACY_OPTION_TEXT
#define TIMUI_BORLAND_IMPLEMENTATION
#include "timui_borland.h"
#if defined(TIMUI_BORLAND_NO_EDITOR) || defined(_WIN32)
#include <stdio.h>
int main(void) {
  fputs("turbo_c requires the optional editor and POSIX compiler adapter\n",
        stderr);
  return 1;
}
#else
#include "borland_sample.h"
/* Branded-edition dispatch lives in sample_workbench_profile_for_argv0_
 * (borland_sample_languages.h) so regression tests can pin it directly. */
int main(int argc, char **argv) {
  return borland_sample_run_profile(
      argc, argv,
      sample_workbench_profile_for_argv0_(argc > 0 ? argv[0] : NULL));
}
#endif
