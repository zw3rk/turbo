/* Rejected application barriers keep their current geometry epoch.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#define TIMUI_IMPLEMENTATION
#include "timui.h"
#define TIMUI_BORLAND_IMPLEMENTATION
#include "timui_borland.h"
#include "../../../examples/borland_sample.h"
#include "../sample_native_fixture.h"

static void sample_barrier_case_(bool dirty, bool empty_path) {
  char path[] = "/tmp/timui-sample-barrier-XXXXXX";
  int file = mkstemp(path), sink = open("/dev/null", O_WRONLY);
  SampleApp *app;
  TimuiBorlandTextSnapshot source;
  assert(file >= 0 && sink >= 0);
  assert(write(file, "alpha", 5) == 5 && close(file) == 0);
  app = sample_native_open_(path, sink, NULL);
  if (empty_path) {
    assert(sample_native_keys_(app, "\033OR"));
    assert(app->modal && app->path_document);
    assert(sample_native_keys_(app, "\r"));
    assert(app->modal && !app->done && !app->failed);
    assert(timui_borland_text_snapshot(app->files[0].text, &source) ==
           TIMUI_BORLAND_OK);
    assert(source.length == 5 && !memcmp(source.bytes.ptr, "alpha", 5));
    assert(
        sample_native_keys_(app, "\033[13;3~")); /* Alt-F3 closes the modal. */
    assert(!app->modal);
    assert(sample_native_keys_(app, "\033x") && app->done);
  } else if (dirty) {
    assert(sample_native_keys_(app, "A\033x"));
    assert(!app->done && !app->failed &&
           strstr(app->status, "Unsaved changes"));
    assert(timui_borland_text_snapshot(app->files[0].text, &source) ==
           TIMUI_BORLAND_OK);
    assert(source.length == 6 && !memcmp(source.bytes.ptr, "Aalpha", 6));
    /* A new edit must invalidate the prior confirmation, then a fresh retry
     * can discard. Every refusal keeps both document bytes and routing alive.
     */
    assert(sample_native_keys_(app, "B\033x"));
    assert(!app->done && !app->failed &&
           strstr(app->status, "Unsaved changes"));
    assert(timui_borland_text_snapshot(app->files[0].text, &source) ==
           TIMUI_BORLAND_OK);
    assert(source.length == 7 && !memcmp(source.bytes.ptr, "ABalpha", 7));
    assert(sample_native_keys_(app, "\033x") && app->done);
  } else {
    assert(sample_native_keys_(app, "\033x") && app->done && !app->failed);
    assert(!timui_borland_text_dirty(app->files[0].text));
  }
  sample_cleanup_(app);
  assert(!app->failed);
  free(app);
  assert(close(sink) == 0);
  file = open(path, O_RDONLY);
  {
    char saved[6] = {0};
    assert(file >= 0 && read(file, saved, sizeof saved) == 5);
    assert(!memcmp(saved, "alpha", 5));
  }
  assert(close(file) == 0 && unlink(path) == 0);
}

int main(void) {
  (void)borland_sample_run;
  sample_barrier_case_(false, false);
  sample_barrier_case_(true, false);
  sample_barrier_case_(false, true);
  puts("sample barriers: accepted Quit / dirty refusal + fresh retry / empty "
       "Open refusal PASS");
  return 0;
}
