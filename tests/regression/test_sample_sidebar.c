/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
 * Native sample providers must own real opened-file paths. */
#define TIMUI_IMPLEMENTATION
#include "timui.h"
#define TIMUI_BORLAND_IMPLEMENTATION
#include "timui_borland.h"
#include "../../borland_sample.h"
#include "../sample_native_fixture.h"
static void sample_sidebar_case_(bool turbo) {
  char directory[] = "/tmp/timui-sidebar-XXXXXX";
  char first[TURBO_C_PATH_BYTES + 1], second[TURBO_C_PATH_BYTES + 1];
  char keys[TURBO_C_PATH_BYTES + 8];
  SampleApp *app;
  SampleModel model;
  TimuiBorlandTextSnapshot source;
  int fd, sink = open("/dev/null", O_WRONLY);
  assert(sink >= 0 && mkdtemp(directory));
  assert(snprintf(first, sizeof first, "%s/first.c", directory) > 0);
  assert(snprintf(second, sizeof second, "%s/two file;$.c", directory) > 0);
  fd = open(first, O_CREAT | O_WRONLY | O_EXCL, 0600);
  assert(fd >= 0 && write(fd, "first", 5) == 5 && close(fd) == 0);
  fd = open(second, O_CREAT | O_WRONLY | O_EXCL, 0600);
  assert(fd >= 0 && write(fd, "second", 6) == 6 && close(fd) == 0);
  app = sample_native_open_(first, sink, NULL);
  app->turbo = turbo;
  assert(timui_ui_resize(app->ui, 80, 25) == TIMUI_OK &&
         sample_native_step_(app));
  assert(sample_native_keys_(app, "\017"));
  assert(sample_model_(app, &model) && model.value.sidebar.focused &&
         model.value.sidebar.selected_id == app->files[0].id);
  assert(sample_native_keys_(app, "\033"));
  assert(sample_native_keys_(app, "\033OR")); /* Existing F3 path modal. */
  assert(app->modal);
  assert(snprintf(keys, sizeof keys, "%s\r", second) > 0);
  assert(sample_native_keys_(app, keys));
  assert(!app->modal && app->file_count == 2 && sample_model_(app, &model));
  assert(model.value.view_count == 3 && model.value.document_count == 2);
  /* Updated provider points to exact app-owned path. Existing buffer is shared,
   * preserving source bytes/history. Open barrier releases tail after ACK. */
  assert(sample_native_keys_(app, "\017\033[F\rZ"));
  assert(!app->modal && !app->failed && sample_model_(app, &model));
  assert(model.value.view_count == 4 && model.value.document_count == 2 &&
         model.value.sidebar.selected_id == app->files[1].id &&
         !model.value.sidebar.focused &&
         model.value.workspace.barrier.status ==
             TIMUI_BORLAND_BARRIER_ACCEPTED);
  assert(timui_borland_text_snapshot(app->files[1].text, &source) ==
         TIMUI_BORLAND_OK);
  assert(source.length == 7 && !memcmp(source.bytes.ptr, "Zsecond", 7));
  assert(!strcmp(app->files[1].path, second));
  /* A smaller root gives <80x22 content and no sidebar keyboard owner. */
  assert(timui_ui_resize(app->ui, 80, 24) == TIMUI_OK &&
         sample_native_step_(app));
  assert(sample_native_keys_(app, "\017Y"));
  assert(sample_model_(app, &model) && !model.value.sidebar.focused);
  assert(timui_borland_text_snapshot(app->files[1].text, &source) ==
         TIMUI_BORLAND_OK);
  assert(source.length == 8 && !memcmp(source.bytes.ptr, "ZYsecond", 8));
  /* Rendering/navigation only: disk remains the original literal file. */
  fd = open(second, O_RDONLY);
  {
    char bytes[8] = {0};
    assert(fd >= 0 && read(fd, bytes, sizeof bytes) == 6 &&
           !memcmp(bytes, "second", 6));
  }
  assert(close(fd) == 0);
  sample_cleanup_(app);
  assert(!app->failed);
  free(app);
  assert(close(sink) == 0 && unlink(first) == 0 && unlink(second) == 0 &&
         rmdir(directory) == 0);
}
int main(void) {
  (void)borland_sample_run;
  sample_sidebar_case_(false);
  sample_sidebar_case_(true);
  puts("native samples sidebar: actual provider / literal path / shared Open / "
       "hidden PASS");
  return 0;
}
