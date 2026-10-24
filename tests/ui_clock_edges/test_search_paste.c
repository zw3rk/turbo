/* Clocked Search request/cancel debt and actual one-Undo/Redo paste.
 * Source vectors: docs/handoff/2026-10-03-turbo-testing-clock-edges.md.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#include "fixture.h"
#include <stdio.h>

static void clear_search_(const UiNativeObservation *value) {
  assert(!value->modal && !value->debt.search_request &&
         !value->debt.search_ack && !value->debt.barrier &&
         !value->debt.input_queued && !value->debt.maintenance &&
         !value->debt.redraw);
}
static void find_request_and_completion_(void) {
  UiNativeOptions options = UI_NATIVE_OPTIONS_INIT;
  UiNativeRunner *runner =
      ui_native_create_clocked(&options, "alpha beta alpha", 16, 1000);
  UiNativeObservation *initial, *pending, *after;
  const UiNativeView *view;
  assert(runner);
  initial = edge_observe_(runner);
  assert(edge_keys_(runner, "\006", 1000) == UI_NATIVE_PENDING);
  for (size_t round = 0; round < 2; ++round) {
    assert(edge_drain_(runner, 1000) == UI_NATIVE_PENDING);
    pending = edge_observe_(runner);
    edge_same_primary_(initial, pending);
    assert(pending->modal && pending->debt.search_request &&
           !pending->debt.search_ack);
    ui_native_observation_destroy(&pending);
  }
  assert(edge_input_(runner, "beta\rX", 1, 1000) == UI_NATIVE_PENDING);
  pending = edge_observe_(runner);
  edge_same_primary_(initial, pending);
  view = edge_active_(pending);
  assert((view->cursor == 6 && view->anchor == 10) ||
         (view->cursor == 10 && view->anchor == 6));
  assert(!pending->debt.search_request && !pending->debt.search_ack &&
         !pending->debt.barrier &&
         (pending->debt.input_queued || pending->debt.redraw));
  ui_native_observation_destroy(&pending);
  assert(edge_drain_(runner, 1000) == UI_NATIVE_COMPLETED);
  after = edge_observe_(runner);
  edge_bytes_(after, "alpha X alpha");
  clear_search_(after);
  edge_time_(runner, 1000);
  ui_native_observation_destroy(&after);
  assert(edge_drain_(runner, 1000) == UI_NATIVE_COMPLETED);
  after = edge_observe_(runner);
  edge_bytes_(after, "alpha X alpha");
  clear_search_(after);
  ui_native_observation_destroy(&initial);
  edge_close_(&runner);
  ui_native_observation_destroy(&after);
}
static void cancellation_(uint64_t offset, bool immediate) {
  UiNativeOptions options = UI_NATIVE_OPTIONS_INIT;
  UiNativeRunner *runner =
      ui_native_create_clocked(&options, "alpha beta alpha", 16, 1000);
  UiNativeObservation *initial, *after;
  assert(runner);
  initial = edge_observe_(runner);
  assert(edge_keys_(runner, "\022", 1000) == UI_NATIVE_PENDING);
  assert(edge_keys_(runner, "alpha\romega", 1000) == UI_NATIVE_PENDING);
  assert(edge_keys_(runner, immediate ? "\033[27u" : "\033", 1000) ==
         (immediate ? UI_NATIVE_COMPLETED : UI_NATIVE_PENDING));
  if (!immediate)
    assert(edge_drain_(runner, 1000 + offset) ==
           (offset < 50 ? UI_NATIVE_PENDING : UI_NATIVE_COMPLETED));
  after = edge_observe_(runner);
  edge_same_primary_(initial, after);
  if (!immediate && offset < 50) {
    assert(after->modal && after->debt.search_request &&
           !after->debt.search_ack && after->debt.maintenance &&
           after->debt.maintenance_delay_ms == 1);
  } else
    clear_search_(after);
  edge_time_(runner, immediate ? 1000 : 1000 + offset);
  ui_native_observation_destroy(&initial);
  ui_native_observation_destroy(&after);
  edge_close_(&runner);
}
static void paste_one_undo_redo_(bool emacs) {
  UiNativeOptions options = UI_NATIVE_OPTIONS_INIT;
  UiNativeRunner *runner;
  UiNativeObservation *initial, *pending, *pasted, *undone, *redone;
  options.emacs = emacs;
  runner = ui_native_create_clocked(&options, "abc", 3, 200);
  assert(runner);
  initial = edge_observe_(runner);
  assert(edge_keys_(runner, "\033[200~", 200) == UI_NATIVE_PENDING);
  assert(edge_keys_(runner, "one\n", 200) == UI_NATIVE_PENDING);
  assert(edge_keys_(runner, "two", 200) == UI_NATIVE_PENDING);
  assert(edge_drain_(runner, 200) == UI_NATIVE_PENDING);
  pending = edge_observe_(runner);
  edge_same_primary_(initial, pending);
  assert(pending->debt.paste_active && pending->debt.maintenance);
  ui_native_observation_destroy(&pending);
  assert(edge_keys_(runner, "\033[201~", 201) == UI_NATIVE_COMPLETED);
  pasted = edge_observe_(runner);
  edge_bytes_(pasted, "one\ntwoabc");
  assert(pasted->documents[0].revision == initial->documents[0].revision + 1 &&
         pasted->documents[0].state_id != initial->documents[0].state_id &&
         pasted->documents[0].can_undo && !pasted->documents[0].can_redo &&
         pasted->documents[0].dirty && edge_active_(pasted)->cursor == 7 &&
         edge_active_(pasted)->anchor == 7 && !pasted->debt.paste_active);
  assert(edge_keys_(runner, "\033[23~", 201) == UI_NATIVE_COMPLETED);
  undone = edge_observe_(runner);
  edge_bytes_(undone, "abc");
  assert(undone->documents[0].state_id == initial->documents[0].state_id &&
         !undone->documents[0].can_undo && undone->documents[0].can_redo &&
         !undone->documents[0].dirty);
  assert(edge_keys_(runner, "\033[23~", 201) == UI_NATIVE_COMPLETED);
  pending = edge_observe_(runner);
  edge_same_primary_(undone, pending);
  ui_native_observation_destroy(&pending);
  assert(edge_keys_(runner, "\033[24~", 201) == UI_NATIVE_COMPLETED);
  redone = edge_observe_(runner);
  edge_bytes_(redone, "one\ntwoabc");
  assert(redone->documents[0].state_id == pasted->documents[0].state_id &&
         redone->documents[0].can_undo && !redone->documents[0].can_redo &&
         redone->documents[0].dirty);
  edge_time_(runner, 201);
  edge_close_(&runner);
  edge_bytes_(initial, "abc");
  edge_bytes_(pasted, "one\ntwoabc");
  edge_bytes_(undone, "abc");
  edge_bytes_(redone, "one\ntwoabc");
  ui_native_observation_destroy(&initial);
  ui_native_observation_destroy(&pasted);
  ui_native_observation_destroy(&undone);
  ui_native_observation_destroy(&redone);
}
int main(void) {
  find_request_and_completion_();
  cancellation_(49, false);
  cancellation_(50, false);
  cancellation_(51, false);
  cancellation_(0, true);
  paste_one_undo_redo_(false);
  paste_one_undo_redo_(true);
  puts(
      "clock Search/paste: frozen request / cancellation / one Undo+Redo PASS");
  return 0;
}
