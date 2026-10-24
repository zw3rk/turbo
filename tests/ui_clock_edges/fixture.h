/* Copied observations for the additive private clock acceptance lane.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#ifndef TIMUI_TEST_UI_CLOCK_EDGES_FIXTURE_H
#define TIMUI_TEST_UI_CLOCK_EDGES_FIXTURE_H
#include "../ui_native/runner.h"
#include <assert.h>
#include <string.h>

static inline UiNativeStatus edge_input_(UiNativeRunner *runner,
                                         const char *bytes, size_t frames,
                                         uint64_t now) {
  UiNativeAction action = {1, UI_NATIVE_INPUT, bytes, strlen(bytes), frames, 0,
                           0};
  return ui_native_apply_at(runner, &action, now);
}
static inline UiNativeStatus edge_keys_(UiNativeRunner *runner,
                                        const char *bytes, uint64_t now) {
  return edge_input_(runner, bytes, 32, now);
}
static inline UiNativeStatus edge_drain_(UiNativeRunner *runner, uint64_t now) {
  UiNativeAction action = {1, UI_NATIVE_DRAIN, NULL, 0, 32, 0, 0};
  return ui_native_apply_at(runner, &action, now);
}
static inline UiNativeObservation *edge_observe_(UiNativeRunner *runner) {
  UiNativeObservation *value = ui_native_observe(runner);
  assert(value && value->version == 1 && !value->failed && !value->done);
  assert(!value->run_supported && !value->menu_state_available &&
         !value->intended_frame_available &&
         !value->frontend_refusal_available);
  return value;
}
static inline void edge_bytes_(const UiNativeObservation *value,
                               const char *expected) {
  assert(value->document_count &&
         value->documents[0].length == strlen(expected));
  assert(!memcmp(value->documents[0].bytes, expected, strlen(expected)));
}
static inline const UiNativeView *
edge_active_(const UiNativeObservation *value) {
  for (size_t i = 0; i < value->window_count; ++i)
    if (value->windows[i].id == value->active_window)
      for (size_t j = 0; j < value->view_count; ++j)
        if (value->views[j].id == value->windows[i].view_id &&
            value->views[j].generation == value->windows[i].view_generation)
          return &value->views[j];
  assert(!"copied active window/view absent");
  return NULL;
}
static inline void edge_same_primary_(const UiNativeObservation *before,
                                      const UiNativeObservation *after) {
  const UiNativeDocument *a = &before->documents[0], *b = &after->documents[0];
  assert(a->id == b->id && a->generation == b->generation &&
         a->revision == b->revision && a->state_id == b->state_id &&
         a->length == b->length && a->history_bytes == b->history_bytes &&
         a->can_undo == b->can_undo && a->can_redo == b->can_redo &&
         a->dirty == b->dirty);
  assert(!memcmp(a->bytes, b->bytes, a->length));
}
static inline void edge_time_(const UiNativeRunner *runner, uint64_t expected) {
  uint64_t now = UINT64_MAX;
  assert(ui_native_clock_get(runner, &now) && now == expected);
}
static inline void edge_close_(UiNativeRunner **runner) {
  UiNativeCleanup cleanup = ui_native_destroy(runner);
  assert(!*runner && ui_native_cleanup_ok(&cleanup));
}
#endif
