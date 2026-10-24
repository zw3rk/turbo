/* Harness regression: do not route an input tail or later edits after Quit.
 * Issue: docs/handoff/2026-10-03-turbo-testing-native.md, terminal state guard.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
static void stopped_app_rejects_edits_(void) {
  UiNativeOptions options = UI_NATIVE_OPTIONS_INIT;
  UiNativeRunner *runner = ui_native_create(&options, "abc", 3);
  UiNativeObservation *before, *after;
  UiNativeStatus status;
  UiNativeAction resize = {1, UI_NATIVE_RESIZE, NULL, 0, 16, 100, 30};
  assert(runner);
  status = keys_(runner, "\033xTAIL");
  assert(status == UI_NATIVE_COMPLETED || status == UI_NATIVE_PENDING);
  before = ui_native_observe(runner);
  assert(before && before->done && !before->failed);
  bytes_(before, "abc");
  assert(keys_(runner, "X") == UI_NATIVE_UNSUPPORTED);
  assert(ui_native_apply(runner, &resize) == UI_NATIVE_UNSUPPORTED);
  after = ui_native_observe(runner);
  assert(after && after->done && !after->failed);
  bytes_(after, "abc");
  assert(after->accepted_actions == before->accepted_actions &&
         after->accepted_input_bytes == before->accepted_input_bytes &&
         after->model_epoch == before->model_epoch &&
         after->documents[0].state_id == before->documents[0].state_id &&
         after->columns == before->columns && after->rows == before->rows);
  ui_native_observation_destroy(&before);
  ui_native_observation_destroy(&after);
  close_(&runner);
  options.max_output_bytes = 16384;
  runner = ui_native_create(&options, "abc", 3);
  assert(runner);
  resize.columns = 400;
  resize.rows = 200;
  assert(ui_native_apply(runner, &resize) == UI_NATIVE_COMPLETED);
  assert(keys_(runner, "\033[15~") == UI_NATIVE_ERROR);
  before = ui_native_observe(runner);
  assert(before && !before->done && before->failed);
  bytes_(before, "abc");
  assert(keys_(runner, "X") == UI_NATIVE_ERROR);
  after = ui_native_observe(runner);
  assert(after && !after->done && after->failed &&
         after->accepted_actions == before->accepted_actions &&
         after->accepted_input_bytes == before->accepted_input_bytes &&
         after->documents[0].state_id == before->documents[0].state_id);
  bytes_(after, "abc");
  ui_native_observation_destroy(&before);
  ui_native_observation_destroy(&after);
  close_(&runner);
}
