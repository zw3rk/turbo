/* Turbo C style sample, using literal argv from $CC (default cc) and $CFLAGS.
 * Compile saves the owned event-time snapshot, then runs the selected compiler
 * asynchronously. It does not run the produced program. --demo PATH performs
 * real edits/saves; normal launch is interactive. See --help for controls.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#define TIMUI_IMPLEMENTATION
#include "timui.h"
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
int main(int argc, char **argv) {
  return borland_sample_run_profile(argc, argv, &sample_profile_turbo_c_);
}
#endif
