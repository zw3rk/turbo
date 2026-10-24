/* C01-C05 characterization through the production SampleApp seam.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#include "runner.h"
#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static UiNativeStatus input_(UiNativeRunner *runner, const void *bytes,
                             size_t length, size_t frames) {
  UiNativeAction action = {1, UI_NATIVE_INPUT, bytes, length, frames, 0, 0};
  return ui_native_apply(runner, &action);
}
static UiNativeStatus keys_(UiNativeRunner *runner, const char *bytes) {
  return input_(runner, bytes, strlen(bytes), 32);
}
static UiNativeObservation *observe_(UiNativeRunner *runner) {
  UiNativeObservation *observation = ui_native_observe(runner);
  assert(observation && observation->version == 1);
  assert(!observation->failed && !observation->run_supported);
  assert(!observation->menu_state_available &&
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
static bool span_has_(const unsigned char *bytes, size_t length,
                      const char *needle) {
  size_t count = strlen(needle);
  for (size_t i = 0; count <= length && i <= length - count; ++i)
    if (!memcmp(bytes + i, needle, count))
      return true;
  return false;
}
static void close_(UiNativeRunner **runner) {
  UiNativeCleanup cleanup = ui_native_destroy(runner);
  assert(!*runner && ui_native_cleanup_ok(&cleanup));
  assert(!cleanup.allocator_blocks && !cleanup.allocator_bytes &&
         !cleanup.open_fds && cleanup.fixture_removed);
}

static void bytes_and_copies_(void) {
  UiNativeOptions options = UI_NATIVE_OPTIONS_INIT;
  UiNativeRunner *runner = ui_native_create(&options, "alpha\n", 6);
  UiNativeObservation *before, *after;
  const unsigned char input[] = {'A', 0, 'B'};
  assert(runner);
  before = observe_(runner);
  bytes_(before, "alpha\n");
  assert(before->view_count == 2 && !before->documents[0].can_undo);
  assert(input_(runner, input, sizeof input, 32) == UI_NATIVE_COMPLETED);
  after = observe_(runner);
  bytes_(after, "ABalpha\n");
  assert(span_has_(after->output, after->output_length, "ABalpha"));
  assert(!after->debt.redraw && !after->frontend_refusal_available);
  assert(after->documents[0].can_undo && after->documents[0].dirty);
  assert(after->documents[0].revision > before->documents[0].revision);
  assert(after->views[0].revision == after->documents[0].revision &&
         after->views[1].revision == after->documents[0].revision);
  assert(keys_(runner, "\001\033[2;5~") == UI_NATIVE_COMPLETED);
  ui_native_observation_destroy(&after);
  after = observe_(runner);
  assert(after->clipboard_length == 8 &&
         !memcmp(after->clipboard, "ABalpha\n", 8));
  close_(&runner);
  bytes_(before,
         "alpha\n"); /* Exported borrows must not survive by accident. */
  bytes_(after, "ABalpha\n");
  assert(!memcmp(after->clipboard, "ABalpha\n", 8));
  ui_native_observation_destroy(&before);
  ui_native_observation_destroy(&after);
}

static void protocol_and_budgets_(void) {
  UiNativeOptions options = UI_NATIVE_OPTIONS_INIT;
  UiNativeRunner *runner;
  UiNativeObservation *before, *after;
  UiNativeAction invalid = {2, UI_NATIVE_INPUT, "Z", 1, 1, 0, 0};
  options.max_actions = 2;
  options.max_action_bytes = 4;
  options.max_input_bytes = 4;
  runner = ui_native_create(&options, "abc", 3);
  assert(runner);
  before = observe_(runner);
  assert(ui_native_apply(runner, &invalid) == UI_NATIVE_INVALID);
  invalid.version = 1;
  invalid.kind = (UiNativeActionKind)99;
  assert(ui_native_apply(runner, &invalid) == UI_NATIVE_INVALID);
  invalid.kind = UI_NATIVE_INPUT;
  invalid.bytes = NULL;
  assert(ui_native_apply(runner, &invalid) == UI_NATIVE_INVALID);
  assert(input_(runner, "12345", 5, 1) == UI_NATIVE_EXHAUSTED);
  invalid = (UiNativeAction){1, UI_NATIVE_RESIZE, NULL, 0, 1, 0, 24};
  assert(ui_native_apply(runner, &invalid) == UI_NATIVE_INVALID);
  invalid.kind = UI_NATIVE_RUN;
  invalid.columns = invalid.rows = 0;
  assert(ui_native_apply(runner, &invalid) == UI_NATIVE_UNSUPPORTED);
  after = observe_(runner);
  bytes_(after, "abc");
  assert(after->model_epoch == before->model_epoch &&
         after->documents[0].state_id == before->documents[0].state_id &&
         after->accepted_actions == before->accepted_actions);
  assert(input_(runner, "12", 2, 32) == UI_NATIVE_COMPLETED);
  assert(input_(runner, "34", 2, 32) == UI_NATIVE_COMPLETED);
  assert(input_(runner, "5", 1, 1) == UI_NATIVE_EXHAUSTED);
  ui_native_observation_destroy(&before);
  ui_native_observation_destroy(&after);
  after = observe_(runner);
  bytes_(after, "1234abc");
  assert(after->accepted_actions == 2 && after->accepted_input_bytes == 4);
  ui_native_observation_destroy(&after);
  close_(&runner);
  options = UI_NATIVE_OPTIONS_INIT;
  options.version = 2;
  assert(!ui_native_create(&options, "abc", 3));
  options = UI_NATIVE_OPTIONS_INIT;
  options.columns = 401;
  assert(!ui_native_create(&options, "abc", 3));
  options = UI_NATIVE_OPTIONS_INIT;
  assert(!ui_native_create(&options, NULL, 1));
  assert(!ui_native_create(&options, "abc", options.max_primary_bytes + 1u));
}

static void completion_repaint_(void) {
  UiNativeOptions options = UI_NATIVE_OPTIONS_INIT;
  UiNativeRunner *runner = ui_native_create(&options, "abc", 3);
  UiNativeObservation *observation;
  assert(runner && keys_(runner, "Z") == UI_NATIVE_COMPLETED);
  observation = observe_(runner);
  bytes_(observation, "Zabc");
  assert(!observation->debt.redraw);
  assert(span_has_(observation->output, observation->output_length, "Zabc"));
  ui_native_observation_destroy(&observation);
  close_(&runner);
}

static void output_and_snapshot_budgets_(void) {
  UiNativeOptions options = UI_NATIVE_OPTIONS_INIT;
  UiNativeRunner *runner;
  UiNativeObservation *observation;
  UiNativeStatus status = UI_NATIVE_COMPLETED;
  options.max_output_bytes = 16384;
  runner = ui_native_create(&options, "abc", 3);
  assert(runner);
  for (size_t attempt = 0; attempt < 32 && status != UI_NATIVE_EXHAUSTED;
       ++attempt) {
    UiNativeAction resize = {1,
                             UI_NATIVE_RESIZE,
                             NULL,
                             0,
                             16,
                             attempt % 2 ? 80 : 100,
                             attempt % 2 ? 24 : 30};
    status = ui_native_apply(runner, &resize);
    assert(status == UI_NATIVE_COMPLETED || status == UI_NATIVE_PENDING ||
           status == UI_NATIVE_EXHAUSTED);
  }
  assert(status == UI_NATIVE_EXHAUSTED);
  observation = observe_(runner);
  bytes_(observation, "abc");
  assert(observation->output_length == options.max_output_bytes &&
         observation->debt.physical_output);
  ui_native_observation_destroy(&observation);
  close_(&runner);
  options = UI_NATIVE_OPTIONS_INIT;
  options.max_snapshot_bytes = 1;
  runner = ui_native_create(&options, "abc", 3);
  assert(runner && !ui_native_observe(runner));
  close_(&runner);
}

static void key_profile_and_read_only_(void) {
  UiNativeOptions options = UI_NATIVE_OPTIONS_INIT;
  UiNativeRunner *runner;
  UiNativeObservation *observation;
  options.emacs = true;
  runner = ui_native_create(&options, "abc", 3);
  assert(runner && keys_(runner, "\005X\001Y") == UI_NATIVE_COMPLETED);
  observation = observe_(runner);
  bytes_(observation, "YabcX");
  assert(observation->documents[0].dirty);
  ui_native_observation_destroy(&observation);
  close_(&runner);
  options = UI_NATIVE_OPTIONS_INIT;
  options.read_only = true;
  runner = ui_native_create(&options, "abc", 3);
  assert(runner && keys_(runner, "X") == UI_NATIVE_COMPLETED);
  observation = observe_(runner);
  bytes_(observation, "abc");
  assert(!observation->documents[0].dirty &&
         !observation->documents[0].can_undo &&
         !observation->frontend_refusal_available);
  ui_native_observation_destroy(&observation);
  close_(&runner);
}

static size_t fd_count_(void) {
  size_t count = 0;
  for (int fd = 0; fd < 256; ++fd)
    if (fcntl(fd, F_GETFD) >= 0)
      ++count;
  return count;
}
static void failed_initialization_(void) {
  UiNativeOptions options = UI_NATIVE_OPTIONS_INIT;
  const unsigned char nul[] = {'a', 0};
  const unsigned char malformed[] = {0xff, 0xfe};
  size_t baseline = fd_count_();
  UiNativeRunner *runner;
  assert(!ui_native_create(&options, nul, sizeof nul));
  assert(fd_count_() == baseline);
  assert(!ui_native_create(&options, malformed, sizeof malformed));
  assert(fd_count_() == baseline);
  options.max_live_bytes = 1024u * 1024u;
  runner = ui_native_create(&options, "abc", 3);
  if (runner)
    close_(&runner);
  assert(fd_count_() == baseline);
}

static void pending_span_is_owned_(void) {
  UiNativeOptions options = UI_NATIVE_OPTIONS_INIT;
  const size_t length = 70002;
  unsigned char *payload = calloc(length, 1);
  UiNativeRunner *runner;
  UiNativeObservation *observation;
  UiNativeAction drain = {1, UI_NATIVE_DRAIN, NULL, 0, 384, 0, 0};
  options.max_action_bytes = options.max_input_bytes = 131072;
  assert(payload);
  payload[0] = 'X';
  payload[length - 1u] = 'Y';
  runner = ui_native_create(&options, "abc", 3);
  assert(runner && input_(runner, payload, length, 1) == UI_NATIVE_PENDING);
  observation = observe_(runner);
  assert(observation->debt.unwritten_input || observation->debt.pipe_readable ||
         observation->debt.input_queued);
  printf("native pending span: unwritten=%zu pipe=%d queued=%d\n",
         observation->debt.unwritten_input, observation->debt.pipe_readable,
         observation->debt.input_queued);
  if (observation->debt.unwritten_input) {
    assert(input_(runner, "Z", 1, 1) == UI_NATIVE_PENDING);
    {
      UiNativeObservation *rejected = observe_(runner);
      assert(rejected->accepted_actions == observation->accepted_actions &&
             rejected->accepted_input_bytes ==
                 observation->accepted_input_bytes);
      ui_native_observation_destroy(&rejected);
    }
  }
  ui_native_observation_destroy(&observation);
  memset(payload, 'Q', length);
  free(payload);
  {
    UiNativeStatus status = ui_native_apply(runner, &drain);
    UiNativeObservation *diagnostic = ui_native_observe(runner);
    assert(diagnostic);
    fprintf(stderr,
            "native owned-span drain: status=%d frames=%zu unwrite=%zu "
            "pipe=%d queued=%d maintenance=%d redraw=%d text=%zu\n",
            status, diagnostic->frames, diagnostic->debt.unwritten_input,
            diagnostic->debt.pipe_readable, diagnostic->debt.input_queued,
            diagnostic->debt.maintenance, diagnostic->debt.redraw,
            diagnostic->documents[0].length);
    ui_native_observation_destroy(&diagnostic);
    assert(status == UI_NATIVE_COMPLETED);
  }
  observation = observe_(runner);
  bytes_(observation, "XYabc");
  assert(!observation->debt.unwritten_input &&
         !observation->debt.pipe_readable && !observation->debt.input_queued &&
         observation->accepted_input_bytes == length);
  ui_native_observation_destroy(&observation);
  close_(&runner);
}

#include "regression/stopped_app.inc"

static void primary_refusal_and_frame_budget_(void) {
  UiNativeOptions options = UI_NATIVE_OPTIONS_INIT;
  UiNativeRunner *runner;
  UiNativeObservation *observation;
  options.max_primary_bytes = 3;
  runner = ui_native_create(&options, "abc", 3);
  assert(runner);
  assert(keys_(runner, "X") == UI_NATIVE_COMPLETED);
  observation = observe_(runner);
  bytes_(observation, "abc");
  assert(!observation->documents[0].can_undo);
  assert(!observation->frontend_refusal_available);
  ui_native_observation_destroy(&observation);
  close_(&runner);
  options = UI_NATIVE_OPTIONS_INIT;
  options.max_frames = 1;
  runner = ui_native_create(&options, "abc", 3);
  assert(runner);
  assert(input_(runner, "X", 1, 1) == UI_NATIVE_EXHAUSTED);
  observation = observe_(runner);
  bytes_(observation, "abc");
  assert(!observation->accepted_actions);
  ui_native_observation_destroy(&observation);
  close_(&runner);
}

static void focus_close_resize_and_modal_(void) {
  UiNativeOptions options = UI_NATIVE_OPTIONS_INIT;
  UiNativeRunner *runner = ui_native_create(&options, "alpha", 5);
  UiNativeObservation *before, *after;
  UiNativeAction resize = {1, UI_NATIVE_RESIZE, NULL, 0, 16, 100, 30};
  assert(runner);
  before = observe_(runner);
  assert(keys_(runner, "\033[17~") == UI_NATIVE_COMPLETED);
  after = observe_(runner);
  assert(after->focus != before->focus && after->window_count == 2);
  assert(keys_(runner, "\033[13;3~") == UI_NATIVE_COMPLETED);
  ui_native_observation_destroy(&after);
  after = observe_(runner);
  assert(after->window_count == 1 && after->view_count == 1);
  assert(ui_native_apply(runner, &resize) == UI_NATIVE_COMPLETED);
  ui_native_observation_destroy(&after);
  after = observe_(runner);
  assert(after->columns == 100 && after->rows == 30);
  assert(after->window_count == 1 && after->windows[0].rect.width > 0 &&
         after->windows[0].rect.height > 0 &&
         after->windows[0].view_id == after->views[0].id);
  assert(keys_(runner, "\033OP") == UI_NATIVE_COMPLETED);
  ui_native_observation_destroy(&after);
  after = observe_(runner);
  assert(after->modal && after->help);
  assert(keys_(runner, "\033[27u") == UI_NATIVE_COMPLETED);
  assert(keys_(runner, "\033[21~\r\033[27u\033[27u") == UI_NATIVE_COMPLETED);
  assert(keys_(runner, "Z") == UI_NATIVE_COMPLETED);
  ui_native_observation_destroy(&after);
  after = observe_(runner);
  bytes_(after, "Zalpha");
  assert(!after->modal && !after->debt.input_queued &&
         !after->debt.physical_output);
  ui_native_observation_destroy(&before);
  ui_native_observation_destroy(&after);
  close_(&runner);
}

static void paste_search_and_pending_(void) {
  UiNativeOptions options = UI_NATIVE_OPTIONS_INIT;
  UiNativeRunner *runner = ui_native_create(&options, "alpha beta alpha", 16);
  UiNativeObservation *observation;
  unsigned char paste[5012];
  assert(runner);
  assert(keys_(runner, "\033[200~") == UI_NATIVE_PENDING);
  observation = observe_(runner);
  assert(observation->debt.paste_active && observation->debt.maintenance);
  bytes_(observation, "alpha beta alpha");
  ui_native_observation_destroy(&observation);
  assert(keys_(runner, "P\033[201~") == UI_NATIVE_COMPLETED);
  memcpy(paste, "\033[200~", 6);
  memset(paste + 6, 'q', 5000);
  memcpy(paste + 5006, "\033[201~", 6);
  assert(input_(runner, paste, sizeof paste, 1) == UI_NATIVE_PENDING);
  observation = observe_(runner);
  assert(observation->debt.input_queued || observation->debt.pipe_readable ||
         observation->debt.unwritten_input || observation->debt.paste_active);
  ui_native_observation_destroy(&observation);
  {
    UiNativeAction drain = {1, UI_NATIVE_DRAIN, NULL, 0, 128, 0, 0};
    assert(ui_native_apply(runner, &drain) == UI_NATIVE_COMPLETED);
  }
  observation = observe_(runner);
  assert(observation->documents[0].length == 5017);
  assert(!observation->debt.paste_active && !observation->debt.paste_receipt &&
         !observation->debt.proposal);
  ui_native_observation_destroy(&observation);
  close_(&runner);
  runner = ui_native_create(&options, "alpha beta alpha", 16);
  assert(runner);
  assert(keys_(runner, "\006") == UI_NATIVE_PENDING);
  observation = observe_(runner);
  assert(observation->modal && observation->debt.search_request);
  ui_native_observation_destroy(&observation);
  assert(keys_(runner, "beta\rX") == UI_NATIVE_COMPLETED);
  observation = observe_(runner);
  bytes_(observation, "alpha X alpha");
  assert(!observation->modal && !observation->debt.search_request &&
         !observation->debt.search_ack);
  ui_native_observation_destroy(&observation);
  close_(&runner);
}

static void reset_trace_(void) {
  UiNativeOptions options = UI_NATIVE_OPTIONS_INIT;
  UiNativeRunner *runner = ui_native_create(&options, "abc", 3);
  UiNativeObservation *observation;
  assert(runner);
  observation = observe_(runner);
  assert(!observation->clipboard_length && !observation->capture_kind &&
         !observation->documents[0].can_undo &&
         !observation->documents[0].can_redo);
  ui_native_observation_destroy(&observation);
  assert(keys_(runner, "X\001\033[2;5~") == UI_NATIVE_COMPLETED);
  observation = observe_(runner);
  bytes_(observation, "Xabc");
  assert(observation->clipboard_length == 4);
  ui_native_observation_destroy(&observation);
  close_(&runner);
}

static void held_capture_and_effect_fence_(void) {
  UiNativeOptions options = UI_NATIVE_OPTIONS_INIT;
  UiNativeRunner *runner = ui_native_create(&options, "abc", 3);
  UiNativeObservation *observation;
  UiNativeAction drain = {1, UI_NATIVE_DRAIN, NULL, 0, 8, 0, 0};
  assert(runner);
  /* The initial front window's title is row 4, columns 4 through 80. */
  assert(keys_(runner, "\033[<0;15;4M") == UI_NATIVE_PENDING);
  observation = observe_(runner);
  assert(observation->capture_kind && observation->debt.capture);
  bytes_(observation, "abc");
  ui_native_observation_destroy(&observation);
  assert(ui_native_apply(runner, &drain) == UI_NATIVE_PENDING);
  assert(keys_(runner, "\033[<0;15;4m") == UI_NATIVE_COMPLETED);
  assert(keys_(runner, "\033[20~\033[20;5~") == UI_NATIVE_COMPLETED);
  observation = observe_(runner);
  assert(!observation->debt.capture && !observation->capture_kind &&
         observation->document_count == 1 && !observation->done);
  bytes_(observation, "abc");
  ui_native_observation_destroy(&observation);
  assert(keys_(runner, "\033OR") == UI_NATIVE_COMPLETED);
  observation = observe_(runner);
  assert(observation->modal && !observation->help);
  ui_native_observation_destroy(&observation);
  assert(keys_(runner, "/definitely-not-a-native-fixture\r") ==
         UI_NATIVE_COMPLETED);
  observation = observe_(runner);
  assert(observation->modal && observation->document_count == 2);
  bytes_(observation, "abc");
  ui_native_observation_destroy(&observation);
  assert(keys_(runner, "\033[27uZ") == UI_NATIVE_COMPLETED);
  observation = observe_(runner);
  bytes_(observation, "Zabc");
  assert(!observation->modal && observation->document_count == 1);
  ui_native_observation_destroy(&observation);
  close_(&runner);
}

static void process_reset_and_negative_controls_(void) {
  for (int example = 0; example < 2; ++example) {
    pid_t child = fork();
    int status = 0;
    assert(child >= 0);
    if (!child) {
      reset_trace_();
      _exit(0);
    }
    assert(waitpid(child, &status, 0) == child);
    assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);
  }
  {
    UiNativeCleanup bad = {1, 1, 0, true, true};
    assert(!ui_native_cleanup_ok(&bad));
    bad = (UiNativeCleanup){0, 0, 1, true, true};
    assert(!ui_native_cleanup_ok(&bad));
    bad = (UiNativeCleanup){0, 0, 0, false, true};
    assert(!ui_native_cleanup_ok(&bad));
    bad = (UiNativeCleanup){0, 0, 0, true, false};
    assert(!ui_native_cleanup_ok(&bad));
  }
}

int main(void) {
  bytes_and_copies_();
  completion_repaint_();
  output_and_snapshot_budgets_();
  key_profile_and_read_only_();
  failed_initialization_();
  pending_span_is_owned_();
  stopped_app_rejects_edits_();
  protocol_and_budgets_();
  primary_refusal_and_frame_budget_();
  focus_close_resize_and_modal_();
  paste_search_and_pending_();
  held_capture_and_effect_fence_();
  process_reset_and_negative_controls_();
  puts("ui native: explicit input / copied observations / debt / reset PASS");
  return 0;
}
