/* The native Turbo C sample opts in to macOS Option glyph hotkeys: the
 * facade defaults to literal Unicode text, while this native terminal keeps
 * routing Option glyphs as the menu and Ask Ed accelerators.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#define TIMUI_IMPLEMENTATION
#include "timui.h"
#define TIMUI_BORLAND_LEGACY_OPTION_TEXT
#define TIMUI_BORLAND_IMPLEMENTATION
#include "timui_borland.h"
#define TURBO_C_NO_HOST
#include "../../examples/borland_sample.h"
#include "sample_native_fixture.h"

int main(void) {
  char path[] = "/tmp/timui-native-option-XXXXXX";
  int fd = mkstemp(path), sink = open("/dev/null", O_WRONLY);
  SampleApp *app;
  TimuiBorlandTextSnapshot source;
  TimuiInputStatus input;
  (void)borland_sample_run;
  assert(fd >= 0 && sink >= 0);
  assert(write(fd, "source", 6) == 6 && close(fd) == 0);
  app = sample_native_open_(path, sink, NULL);
  app->run_supported = true;
  assert(sample_native_step_(app));
  assert(!app->dock_right);
  /* A terminal may send the macOS Option+A glyph without a modifier report.
   * The opted-in native sample still routes it as Ask Ed, rather than
   * literal text. */
  assert(sample_native_keys_(app, "\xc3\xa5"));
  assert(sample_native_step_(app));
  assert(app->dock_right && app->ed.used && app->ed.input_focused);
  assert(timui_borland_text_snapshot(app->files[0].text, &source) ==
         TIMUI_BORLAND_OK);
  assert(source.length == 6 && memcmp(source.bytes.ptr, "source", 6) == 0);
  assert(timui_input_status(app->ui, &input) == TIMUI_OK);
  assert(!input.queued && !input.maintenance_pending && !app->retry);
  sample_cleanup_(app);
  assert(!app->failed);
  free(app);
  assert(close(sink) == 0 && unlink(path) == 0);
  return 0;
}
