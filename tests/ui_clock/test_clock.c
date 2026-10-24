/* First C08 acceptance slice through the production SampleApp runner.
 * Design: docs/research/turbo-c-testing/REVIEW.md, C07 clock seam.
 * This does not qualify repeat, Search debt or scripted held-paste timing.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#include "clock_contract.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint64_t clock_(const UiNativeRunner *runner) {
  uint64_t now = UINT64_MAX;
  assert(ui_native_clock_get(runner, &now));
  return now;
}
static UiNativeStatus input_(UiNativeRunner *runner, const char *bytes,
                             uint64_t now) {
  UiNativeAction action = {1, UI_NATIVE_INPUT, bytes, strlen(bytes), 32, 0, 0};
  return ui_native_apply_at(runner, &action, now);
}
static UiNativeStatus drain_(UiNativeRunner *runner, uint64_t now) {
  UiNativeAction action = {1, UI_NATIVE_DRAIN, NULL, 0, 32, 0, 0};
  return ui_native_apply_at(runner, &action, now);
}
static UiNativeObservation *observe_(UiNativeRunner *runner) {
  UiNativeObservation *observation = ui_native_observe(runner);
  assert(observation && observation->version == 1 && !observation->failed);
  assert(!observation->run_supported && !observation->menu_state_available &&
         !observation->intended_frame_available &&
         !observation->frontend_refusal_available);
  return observation;
}
static void bytes_(const UiNativeObservation *observation,
                   const char *expected) {
  assert(observation->document_count >= 1);
  assert(observation->documents[0].length == strlen(expected));
  assert(!memcmp(observation->documents[0].bytes, expected, strlen(expected)));
}
static void close_(UiNativeRunner **runner) {
  UiNativeCleanup cleanup = ui_native_destroy(runner);
  assert(!*runner && ui_native_cleanup_ok(&cleanup));
  assert(!cleanup.allocator_blocks && !cleanup.allocator_bytes &&
         !cleanup.open_fds && cleanup.app_clean && cleanup.fixture_removed);
}
static void same_debt_(const UiNativeDebt *left, const UiNativeDebt *right) {
#define SAME(field) assert(left->field == right->field)
  SAME(unwritten_input);
  SAME(retained_output);
  SAME(pipe_readable);
  SAME(input_queued);
  SAME(maintenance);
  SAME(physical_output);
  SAME(redraw);
  SAME(paste_active);
  SAME(paste_draining);
  SAME(proposal);
  SAME(paste_receipt);
  SAME(retry);
  SAME(search_request);
  SAME(search_ack);
  SAME(barrier);
  SAME(capture);
  SAME(wakeup);
  SAME(maintenance_delay_ms);
  SAME(wakeup_deadline_ms);
#undef SAME
}
static void same_rect_(UiNativeRect left, UiNativeRect right) {
  assert(left.x == right.x && left.y == right.y && left.width == right.width &&
         left.height == right.height);
}
/* Backward rejection must preserve copied identities within this runner.
 * Do not use this helper to equate IDs from independent fresh runners.
 */
static void unchanged_(const UiNativeObservation *left,
                       const UiNativeObservation *right) {
#define SAME(field) assert(left->field == right->field)
  SAME(version);
  SAME(status);
  SAME(document_count);
  SAME(view_count);
  SAME(window_count);
  SAME(model_epoch);
  SAME(workspace_epoch);
  SAME(active_window);
  SAME(focus);
  SAME(capture_kind);
  SAME(barrier_status);
  SAME(columns);
  SAME(rows);
  SAME(modal);
  SAME(help);
  SAME(done);
  SAME(failed);
  SAME(accepted_actions);
  SAME(accepted_input_bytes);
  SAME(frames);
  SAME(clipboard_length);
  SAME(output_length);
  assert(!strcmp(left->status_text, right->status_text));
  assert(!strcmp(left->refusal_text, right->refusal_text));
  if (left->clipboard_length)
    assert(!memcmp(left->clipboard, right->clipboard, left->clipboard_length));
  if (left->output_length)
    assert(!memcmp(left->output, right->output, left->output_length));
  same_debt_(&left->debt, &right->debt);
#undef SAME
  for (size_t i = 0; i < left->document_count; ++i) {
    const UiNativeDocument *a = &left->documents[i], *b = &right->documents[i];
    assert(a->id == b->id && a->generation == b->generation &&
           a->revision == b->revision && a->state_id == b->state_id &&
           a->length == b->length && a->history_bytes == b->history_bytes &&
           a->can_undo == b->can_undo && a->can_redo == b->can_redo &&
           a->dirty == b->dirty);
    if (a->length)
      assert(!memcmp(a->bytes, b->bytes, a->length));
  }
  for (size_t i = 0; i < left->view_count; ++i) {
    const UiNativeView *a = &left->views[i], *b = &right->views[i];
    assert(a->id == b->id && a->generation == b->generation &&
           a->document_id == b->document_id &&
           a->document_generation == b->document_generation &&
           a->revision == b->revision && a->cursor == b->cursor &&
           a->anchor == b->anchor && a->scroll_x == b->scroll_x &&
           a->scroll_y == b->scroll_y && a->overwrite == b->overwrite);
  }
  for (size_t i = 0; i < left->window_count; ++i) {
    const UiNativeWindow *a = &left->windows[i], *b = &right->windows[i];
    assert(a->id == b->id && a->generation == b->generation &&
           a->view_id == b->view_id &&
           a->view_generation == b->view_generation &&
           a->scope_id == b->scope_id && a->focus == b->focus &&
           a->maximized == b->maximized);
    same_rect_(a->rect, b->rect);
    same_rect_(a->restore_rect, b->restore_rect);
  }
}
/* Compare semantic results, not global IDs or terminal output chronology. */
static void same_semantics_(const UiNativeObservation *left,
                            const UiNativeObservation *right) {
  assert(left->status == right->status && left->modal == right->modal &&
         left->help == right->help &&
         left->capture_kind == right->capture_kind &&
         left->document_count == right->document_count &&
         left->view_count == right->view_count &&
         left->window_count == right->window_count &&
         left->accepted_actions == right->accepted_actions &&
         left->accepted_input_bytes == right->accepted_input_bytes);
  same_debt_(&left->debt, &right->debt);
  for (size_t i = 0; i < left->document_count; ++i) {
    const UiNativeDocument *a = &left->documents[i], *b = &right->documents[i];
    assert(a->length == b->length && a->revision == b->revision &&
           a->dirty == b->dirty && a->can_undo == b->can_undo &&
           a->can_redo == b->can_redo);
    if (a->length)
      assert(!memcmp(a->bytes, b->bytes, a->length));
  }
  for (size_t i = 0; i < left->view_count; ++i) {
    const UiNativeView *a = &left->views[i], *b = &right->views[i];
    assert(a->cursor == b->cursor && a->anchor == b->anchor &&
           a->scroll_x == b->scroll_x && a->scroll_y == b->scroll_y &&
           a->overwrite == b->overwrite);
  }
}

static void constructor_and_getter_(void) {
  UiNativeOptions options = UI_NATIVE_OPTIONS_INIT;
  UiNativeRunner *runner = ui_native_create_clocked(&options, "abc", 3, 0);
  UiNativeObservation *observation;
  uint64_t untouched = 123;
  assert(runner && clock_(runner) == 0);
  observation = observe_(runner);
  bytes_(observation, "abc");
  assert(!observation->accepted_actions && !observation->accepted_input_bytes);
  assert(!ui_native_clock_get(runner, NULL));
  assert(!ui_native_clock_get(NULL, &untouched) && untouched == 123);
  ui_native_observation_destroy(&observation);
  close_(&runner);
  runner = ui_native_create(&options, "abc", 3);
  assert(runner && !ui_native_clock_get(runner, &untouched) &&
         untouched == 123);
  assert(ui_native_apply(
             runner, &(UiNativeAction){1, UI_NATIVE_INPUT, "X", 1, 32, 0, 0}) ==
         UI_NATIVE_COMPLETED);
  observation = observe_(runner);
  bytes_(observation, "Xabc");
  ui_native_observation_destroy(&observation);
  close_(&runner);
  assert(!ui_native_create_clocked(NULL, "abc", 3, 0));
  options.version = 2;
  assert(!ui_native_create_clocked(&options, "abc", 3, 0));
}

static void independent_clocks_(void) {
  UiNativeOptions options = UI_NATIVE_OPTIONS_INIT;
  UiNativeRunner *left = ui_native_create_clocked(&options, "abc", 3, 1000);
  UiNativeRunner *right = ui_native_create_clocked(&options, "abc", 3, 9000);
  UiNativeObservation *a, *b;
  UiNativeAction frozen = {1, UI_NATIVE_DRAIN, NULL, 0, 32, 0, 0};
  assert(left && right);
  assert(input_(left, "\033OP", 1000) == UI_NATIVE_COMPLETED);
  assert(input_(right, "\033OP", 9000) == UI_NATIVE_COMPLETED);
  assert(input_(left, "\033", 1000) == UI_NATIVE_PENDING);
  assert(input_(right, "\033", 9000) == UI_NATIVE_PENDING);
  assert(drain_(left, 1049) == UI_NATIVE_PENDING);
  a = observe_(left);
  b = observe_(right);
  assert(a->modal && a->help && a->debt.maintenance_delay_ms == 1);
  assert(b->modal && b->help && b->debt.maintenance_delay_ms == 50);
  assert(clock_(left) == 1049 && clock_(right) == 9000);
  ui_native_observation_destroy(&a);
  ui_native_observation_destroy(&b);
  assert(drain_(left, 1050) == UI_NATIVE_COMPLETED);
  assert(ui_native_apply(right, &frozen) == UI_NATIVE_PENDING);
  b = observe_(right);
  assert(b->modal && b->help && b->debt.maintenance &&
         b->debt.maintenance_delay_ms == 50 && clock_(right) == 9000);
  close_(&left);
  assert(drain_(right, 9050) == UI_NATIVE_COMPLETED);
  ui_native_observation_destroy(&b);
  b = observe_(right);
  assert(!b->modal && !b->help && !b->debt.maintenance);
  bytes_(b, "abc");
  close_(&right);
  bytes_(b, "abc");
  ui_native_observation_destroy(&b);
}

static UiNativeObservation *replay_(uint64_t origin) {
  UiNativeOptions options = UI_NATIVE_OPTIONS_INIT;
  UiNativeRunner *runner = ui_native_create_clocked(&options, "abc", 3, origin);
  UiNativeObservation *observation;
  assert(runner && clock_(runner) == origin);
  assert(input_(runner, "\033[200~X\033[201~", origin + 10) ==
         UI_NATIVE_COMPLETED);
  assert(input_(runner, "\033OP", origin + 20) == UI_NATIVE_COMPLETED);
  assert(input_(runner, "\033", origin + 30) == UI_NATIVE_PENDING);
  assert(drain_(runner, origin + 79) == UI_NATIVE_PENDING);
  observation = observe_(runner);
  assert(observation->modal && observation->help &&
         observation->debt.maintenance_delay_ms == 1);
  ui_native_observation_destroy(&observation);
  assert(drain_(runner, origin + 80) == UI_NATIVE_COMPLETED);
  assert(clock_(runner) == origin + 80);
  observation = observe_(runner);
  bytes_(observation, "Xabc");
  assert(!observation->modal && !observation->help &&
         !observation->debt.maintenance && observation->documents[0].can_undo);
  close_(&runner);
  return observation;
}
static void equal_replays_and_fresh_earlier_origin_(void) {
  UiNativeObservation *first = replay_(7000), *equal = replay_(7000);
  UiNativeObservation *earlier = replay_(0);
  same_semantics_(first, equal);
  same_semantics_(first, earlier);
  ui_native_observation_destroy(&first);
  ui_native_observation_destroy(&equal);
  ui_native_observation_destroy(&earlier);
}

static void escape_edges_(void) {
  const uint64_t offsets[] = {49, 50, 51};
  for (size_t i = 0; i < sizeof offsets / sizeof offsets[0]; ++i) {
    UiNativeOptions options = UI_NATIVE_OPTIONS_INIT;
    UiNativeRunner *runner = ui_native_create_clocked(&options, "abc", 3, 100);
    UiNativeObservation *initial, *after;
    assert(runner);
    initial = observe_(runner);
    assert(input_(runner, "\033OP", 100) == UI_NATIVE_COMPLETED);
    assert(input_(runner, "\033", 110) == UI_NATIVE_PENDING);
    assert(drain_(runner, 110 + offsets[i]) ==
           (offsets[i] < 50 ? UI_NATIVE_PENDING : UI_NATIVE_COMPLETED));
    after = observe_(runner);
    bytes_(after, "abc");
    assert(after->modal == (offsets[i] < 50) &&
           after->help == (offsets[i] < 50));
    assert(after->debt.maintenance == (offsets[i] < 50));
    assert(after->debt.maintenance_delay_ms == (offsets[i] < 50 ? 1 : 0));
    assert(after->documents[0].revision == initial->documents[0].revision &&
           after->documents[0].state_id == initial->documents[0].state_id &&
           !after->documents[0].can_undo && !after->documents[0].dirty);
    assert(clock_(runner) == 110 + offsets[i]);
    ui_native_observation_destroy(&initial);
    ui_native_observation_destroy(&after);
    close_(&runner);
  }
}

static void backward_input_and_resize_(void) {
  UiNativeOptions options = UI_NATIVE_OPTIONS_INIT;
  UiNativeRunner *runner = ui_native_create_clocked(&options, "abc", 3, 1000);
  UiNativeAction input = {1, UI_NATIVE_INPUT, "Z", 1, 32, 0, 0};
  UiNativeAction resize = {1, UI_NATIVE_RESIZE, NULL, 0, 32, 100, 30};
  UiNativeObservation *before, *after;
  assert(runner);
  assert(input_(runner, "\033OP", 1010) == UI_NATIVE_COMPLETED);
  assert(input_(runner, "\033", 1010) == UI_NATIVE_PENDING);
  before = observe_(runner);
  assert(before->modal && before->debt.maintenance_delay_ms == 50);
  assert(ui_native_apply_at(runner, &input, 1009) == UI_NATIVE_INVALID);
  after = observe_(runner);
  unchanged_(before, after);
  assert(clock_(runner) == 1010);
  ui_native_observation_destroy(&after);
  assert(ui_native_apply_at(runner, &resize, 1009) == UI_NATIVE_INVALID);
  after = observe_(runner);
  unchanged_(before, after);
  assert(clock_(runner) == 1010);
  ui_native_observation_destroy(&after);
  /* Equal-time continuation and resize are positive controls. Rejected Z
   * must never reach the pipe or appear after the help dialog closes. */
  assert(input_(runner, "[27u", 1010) == UI_NATIVE_COMPLETED);
  assert(ui_native_apply_at(runner, &resize, 1010) == UI_NATIVE_COMPLETED);
  after = observe_(runner);
  bytes_(after, "abc");
  assert(!after->modal && after->columns == 100 && after->rows == 30 &&
         after->accepted_actions == before->accepted_actions + 2 &&
         after->accepted_input_bytes == before->accepted_input_bytes + 4 &&
         clock_(runner) == 1010);
  ui_native_observation_destroy(&before);
  ui_native_observation_destroy(&after);
  close_(&runner);
}

static void frozen_maintenance_and_ordinary_paste_(void) {
  UiNativeOptions options = UI_NATIVE_OPTIONS_INIT;
  UiNativeRunner *runner = ui_native_create_clocked(&options, "abc", 3, 200);
  UiNativeAction frozen = {1, UI_NATIVE_DRAIN, NULL, 0, 32, 0, 0};
  UiNativeObservation *initial, *pending, *after;
  assert(runner);
  initial = observe_(runner);
  assert(input_(runner, "\033[200~", 200) == UI_NATIVE_PENDING);
  for (size_t round = 0; round < 3; ++round) {
    assert(ui_native_apply(runner, &frozen) == UI_NATIVE_PENDING);
    pending = observe_(runner);
    bytes_(pending, "abc");
    assert(clock_(runner) == 200 && pending->debt.paste_active &&
           pending->debt.maintenance &&
           pending->debt.maintenance_delay_ms == 1000);
    assert(pending->documents[0].revision == initial->documents[0].revision &&
           pending->documents[0].state_id == initial->documents[0].state_id &&
           !pending->documents[0].can_undo && !pending->documents[0].dirty);
    ui_native_observation_destroy(&pending);
  }
  assert(input_(runner, "P", 201) == UI_NATIVE_PENDING);
  pending = observe_(runner);
  bytes_(pending, "abc");
  assert(pending->debt.paste_active && pending->debt.maintenance &&
         pending->debt.maintenance_delay_ms == 1000 && clock_(runner) == 201);
  ui_native_observation_destroy(&pending);
  assert(input_(runner, "\033[201~", 202) == UI_NATIVE_COMPLETED);
  after = observe_(runner);
  bytes_(after, "Pabc");
  assert(clock_(runner) == 202 && !after->debt.paste_active &&
         !after->debt.paste_draining && !after->debt.maintenance &&
         !after->debt.proposal && !after->debt.paste_receipt &&
         after->documents[0].can_undo && after->documents[0].dirty &&
         after->documents[0].history_bytes > 0 &&
         after->documents[0].revision == initial->documents[0].revision + 1);
  ui_native_observation_destroy(&initial);
  close_(&runner);
  bytes_(after, "Pabc");
  ui_native_observation_destroy(&after);
}

int main(void) {
  constructor_and_getter_();
  independent_clocks_();
  equal_replays_and_fresh_earlier_origin_();
  escape_edges_();
  backward_input_and_resize_();
  frozen_maintenance_and_ordinary_paste_();
  puts("C08 first clock slice: six paired acceptance groups PASS");
  return 0;
}
