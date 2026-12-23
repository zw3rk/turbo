/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
 * Native samples demonstrate File/Edit/Search/Compile/Window/Help menus. */
#define TIMUI_IMPLEMENTATION
#include "timui.h"
#define TIMUI_BORLAND_IMPLEMENTATION
#include "timui_borland.h"
#include "../../borland_sample.h"
#include "../sample_native_fixture.h"
static void native_(bool turbo) {
  char path[] = "/tmp/timui-menu-XXXXXX";
  int file = mkstemp(path), sink = open("/dev/null", O_WRONLY);
  SampleApp *app;
  TimuiBorlandTextSnapshot source;
  size_t i;
  const char *labels[] = {"File",  "Edit",    "Search", "Compile",
                          "Chain", "Options", "Window", "Help"};
  assert(file >= 0 && sink >= 0 && write(file, "alpha", 5) == 5 &&
         close(file) == 0);
  app = sample_native_open_(path, sink, NULL);
  app->turbo = turbo;
  assert(timui_ui_resize(app->ui, 80, 25) == TIMUI_OK &&
         sample_native_step_(app));
  assert(app->editor_config.menu_count == 11 &&
         app->editor_config.menu_root_id == 1);
  assert(app->editor_config.menus[0].entry_count == 8);
  for (i = 0; i < 8; ++i) {
    TimuiBorlandSpan label = app->editor_config.menus[0].entries[i].label;
    assert(label.len == strlen(labels[i]) &&
           !memcmp(label.ptr, labels[i], label.len));
  }
  /* F10 -> File -> Open uses the existing F3 application request/modal. */
  assert(sample_native_keys_(app, "\033[21~\r\r") && app->modal);
  assert(timui_borland_text_snapshot(app->path_document, &source) ==
             TIMUI_BORLAND_OK &&
         source.length == 0);
  assert(sample_native_keys_(app, "\033[27u") && !app->modal);
  if (!turbo) {
    /* Make is visible but disabled in the editor. Its recognized activation
     * stays local and cannot append text, create a job or close a document. */
    assert(sample_native_keys_(app, "\033[21~\033[Acm"));
    assert(app->job.state == TURBO_C_JOB_IDLE && !app->modal && !app->failed &&
           app->file_count == 1);
    assert(timui_borland_text_snapshot(app->files[0].text, &source) ==
               TIMUI_BORLAND_OK &&
           source.length == 5 && !memcmp(source.bytes.ptr, "alpha", 5));
    assert(sample_native_keys_(app, "\033[27ueu\033[27u\033[27u"));
    assert(timui_borland_text_snapshot(app->files[0].text, &source) ==
               TIMUI_BORLAND_OK &&
           source.length == 5 && !memcmp(source.bytes.ptr, "alpha", 5));
  }
  /* Direct F3 still opens the same path prompt. */
  assert(sample_native_keys_(app, "\033OR") && app->modal);
  assert(sample_native_keys_(app, "\033[27u") && !app->modal);
  sample_cleanup_(app);
  assert(!app->failed);
  free(app);
  assert(close(sink) == 0 && unlink(path) == 0);
}
int main(void) {
  (void)borland_sample_run;
  native_(false);
  native_(true);
  puts("native nested menus: command requests, local Escape and disabled Make "
       "PASS");
  return 0;
}
