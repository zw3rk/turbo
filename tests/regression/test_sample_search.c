/* Real sample modal input and owned Search completion/acknowledgement controls.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#define TIMUI_IMPLEMENTATION
#include "timui.h"
#define TIMUI_BORLAND_IMPLEMENTATION
#include "timui_borland.h"
#include "../../../examples/borland_sample.h"
#include "../sample_native_fixture.h"

typedef struct {
  SampleApp *app;
  size_t live, refused;
  bool refuse_after_replace;
} SearchAllocator;
static bool search_refuse_(SearchAllocator *state) {
  TimuiBorlandTextSnapshot source;
  if (!state->refuse_after_replace || !state->app ||
      timui_borland_text_snapshot(state->app->files[0].text, &source) !=
          TIMUI_BORLAND_OK ||
      source.length != 16 || memcmp(source.bytes.ptr, "omega beta omega", 16))
    return false;
  state->refuse_after_replace = false;
  ++state->refused;
  return true; /* First allocation AFTER the atomic Search commit only. */
}
static void *search_alloc_(void *context, size_t size) {
  SearchAllocator *state = context;
  void *ptr;
  if (search_refuse_(state))
    return NULL;
  ptr = malloc(size);
  if (ptr)
    ++state->live;
  return ptr;
}
static void *search_realloc_(void *context, void *ptr, size_t old,
                             size_t size) {
  SearchAllocator *state = context;
  bool absent = ptr == NULL;
  void *result;
  (void)old;
  if (search_refuse_(state))
    return NULL;
  result = realloc(ptr, size);
  if (result && absent)
    ++state->live;
  return result;
}
static void search_free_(void *context, void *ptr, size_t size) {
  SearchAllocator *state = context;
  (void)size;
  if (ptr) {
    assert(state->live);
    --state->live;
    free(ptr);
  }
}
static void search_bytes_(SampleApp *app, const char *expected) {
  TimuiBorlandTextSnapshot source;
  assert(timui_borland_text_snapshot(app->files[0].text, &source) ==
         TIMUI_BORLAND_OK);
  assert(source.length == strlen(expected));
  assert(!memcmp(source.bytes.ptr, expected, source.length));
}
static void search_case_(unsigned which) {
  char path[] = "/tmp/timui-sample-search-XXXXXX";
  int fd = mkstemp(path), sink = open("/dev/null", O_WRONLY);
  SearchAllocator allocation = {0};
  TimuiAllocator allocator = {&allocation, search_alloc_, search_realloc_,
                              search_free_};
  SampleApp *app;
  SampleModel model;
  assert(fd >= 0 && sink >= 0);
  assert(write(fd, "alpha beta alpha", 16) == 16 && close(fd) == 0);
  app = sample_native_open_(path, sink, &allocator);
  allocation.app = app;
  assert(sample_native_keys_(app, which == 0 || which == 3 ? "\006" : "\022"));
  assert(app->modal && app->path_document && !app->failed);
  if (which == 0) {
    assert(sample_native_keys_(app, "beta\rX"));
    assert(!app->modal);
    search_bytes_(app, "alpha X alpha");
  } else if (which == 1 || which == 4) {
    assert(sample_native_keys_(app, "alpha\romega"));
    assert(app->modal);
    search_bytes_(app, "alpha beta alpha");
    if (which == 4) {
      TimuiInputStatus input;
      allocation.refuse_after_replace = true;
      assert(write(app->input_pipe[1], "\rX", 2) == 2);
      assert(sample_native_step_(app));
      assert(allocation.refused == 1 && app->modal && !app->failed);
      search_bytes_(app, "omega beta omega");
      assert(timui_input_status(app->ui, &input) == TIMUI_OK && input.queued);
      /* The consumed request is not replayed. A later frame only retries its
       * unresolved acknowledgement, then routes the retained X exactly once. */
      assert(sample_native_keys_(app, ""));
      assert(!app->modal && !app->failed);
      {
        TimuiBorlandTextSnapshot source;
        size_t i, xs = 0;
        assert(timui_borland_text_snapshot(app->files[0].text, &source) ==
                   TIMUI_BORLAND_OK &&
               source.length == 17);
        for (i = 0; i < source.length; ++i)
          xs += source.bytes.ptr[i] == 'X';
        assert(xs == 1);
      }
      assert(sample_native_keys_(app, "\033[23~"));
      search_bytes_(app, "omega beta omega");
    } else {
      assert(sample_native_keys_(app, "\r"));
      assert(!app->modal);
      search_bytes_(app, "omega beta omega");
    }
    assert(sample_model_(app, &model));
    assert(model.value.view_count == 2);
    assert(model.views[0].state.revision == model.views[1].state.revision);
    assert(sample_native_keys_(app, "\033[23~"));
    search_bytes_(app, "alpha beta alpha"); /* One undo, all replacements. */
  } else if (which == 2) {
    assert(sample_native_keys_(app, "alpha\rignored"));
    assert(app->modal);
    assert(sample_native_keys_(app, "\033"));
    assert(!app->modal && strstr(app->status, "Cancelled"));
    search_bytes_(app, "alpha beta alpha");
    assert(!timui_borland_text_can_undo(app->files[0].text));
  } else {
    TimuiBorlandTextSnapshot source;
    size_t i, j;
    assert(sample_model_(app, &model));
    assert(timui_borland_text_snapshot(app->files[0].text, &source) ==
           TIMUI_BORLAND_OK);
    /* Replace the request's origin view lifetime through the typed public
     * model API; a later modal submit must consume/refuse the stale request. */
    for (i = 0; i < model.value.view_count; ++i)
      if (model.views[i].state.document_id == app->files[0].id) {
        TimuiBorlandEditorState *view = &model.views[i].state;
        assert(timui_borland_editor_state_init(
                   &app->context, &source, view->view_id, view->generation + 1u,
                   view) == TIMUI_BORLAND_OK);
        ++model.views[i].epoch;
        for (j = 0; j < model.value.workspace.window_count; ++j)
          if (model.windows[j].view_id == view->view_id) {
            model.windows[j].view_generation = view->generation;
            model.windows[j].focus_generation = view->generation;
          }
      }
    ++model.value.workspace.epoch;
    assert(timui_borland_workbench_editor_replace(
               app->workbench, &model.value) == TIMUI_BORLAND_OK);
    assert(sample_native_keys_(app, "beta\r"));
    assert(!app->modal && !app->failed && strstr(app->status, "stale"));
    search_bytes_(app, "alpha beta alpha");
  }
  assert(sample_native_keys_(app, "\033x"));
  if (!app->done)
    assert(sample_native_keys_(app, "\033x"));
  assert(app->done && !app->failed);
  sample_cleanup_(app);
  assert(!app->failed && allocation.live == 0);
  free(app);
  assert(close(sink) == 0);
  fd = open(path, O_RDONLY);
  {
    char bytes[17] = {0};
    assert(fd >= 0 && read(fd, bytes, sizeof bytes) == 16);
    assert(!memcmp(bytes, "alpha beta alpha", 16));
  }
  assert(close(fd) == 0 && unlink(path) == 0);
}
int main(int argc, char **argv) {
  unsigned which;
  (void)borland_sample_run;
  if (argc == 2) {
    which = (unsigned)strtoul(argv[1], NULL, 10);
    assert(which < 5);
    search_case_(which);
  } else
    for (which = 0; which < 5; ++which)
      search_case_(which);
  puts("sample Search: Find / Replace All + single Undo / cancel / stale / "
       "consumed-completion ACK retry PASS");
  return 0;
}
