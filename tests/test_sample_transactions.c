/* Public sample transaction controls. Refuse only AFTER publication, so the
 * fixture demands real consumed-terminal settlement rather than input replay.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#define TIMUI_IMPLEMENTATION
#include "timui.h"
#define TIMUI_BORLAND_IMPLEMENTATION
#include "timui_borland.h"
#include "../../examples/borland_sample.h"
#include <assert.h>

typedef struct {
  int deny;
  size_t live;
} SampleTestAllocator;
static void *sample_test_alloc_(void *context, size_t size) {
  SampleTestAllocator *state = (SampleTestAllocator *)context;
  void *ptr;
  if (state->deny)
    return NULL;
  ptr = malloc(size);
  if (ptr)
    ++state->live;
  return ptr;
}
static void *sample_test_realloc_(void *context, void *ptr, size_t old_size,
                                  size_t size) {
  SampleTestAllocator *state = (SampleTestAllocator *)context;
  void *out;
  int was_null = ptr == NULL;
  (void)old_size;
  if (state->deny)
    return NULL;
  out = realloc(ptr, size);
  if (out && was_null)
    ++state->live;
  return out;
}
static void sample_test_free_(void *context, void *ptr, size_t size) {
  SampleTestAllocator *state = (SampleTestAllocator *)context;
  (void)size;
  if (ptr) {
    assert(state->live);
    --state->live;
    free(ptr);
  }
}
static void sample_transaction_case_(bool refusal) {
  SampleTestAllocator state = {0, 0};
  TimuiAllocator allocator = {&state, sample_test_alloc_, sample_test_realloc_,
                              sample_test_free_};
  SampleApp *app = (SampleApp *)calloc(1, sizeof *app);
  char path[] = "/tmp/timui-sample-terminal-XXXXXX";
  int file = mkstemp(path), sink = open("/dev/null", O_WRONLY);
  TimuiConfig config = TIMUI_CONFIG_INIT;
  TimuiOutputOptions output = TIMUI_OUTPUT_OPTIONS_INIT;
  TimuiBorlandWorkbenchEditorInput input = {0};
  TimuiBorlandWorkbenchProposal *proposal = NULL, *slots[1] = {NULL};
  TimuiBorlandWorkbenchQueue queue =
      TIMUI_BORLAND_WORKBENCH_QUEUE_INIT(slots, 1);
  TimuiBorlandWorkbenchOutbox *box = NULL;
  TimuiBorlandWorkbenchOutcome outcome;
  TimuiBorlandTextSnapshot source;
  TimuiTheme theme = timui_borland_theme();
  TimuiBorlandAppearance appearance = timui_borland_appearance(true);
  TimuiFrame *frame = NULL;
  const char paste[] = "\033[200~B", terminal[] = "\033[201~";
  assert(app && file >= 0 && sink >= 0);
  assert(write(file, "alpha", 5) == 5 && close(file) == 0);
  app->args.path = path;
  app->job = TURBO_C_JOB_INIT;
  app->input_pipe[0] = app->input_pipe[1] = -1;
  assert(pipe(app->input_pipe) == 0);
  assert(timui_borland_context_init(&app->context, &allocator) ==
         TIMUI_BORLAND_OK);
  assert(timui_borland_scratch_init(&app->scratch, &app->context,
                                    128u * 1024u) == TIMUI_BORLAND_OK);
  config.flags = 0;
  config.input_fd = app->input_pipe[0];
  config.output_fd = sink;
  output.mode = TIMUI_OUTPUT_RETAINED;
  output.max_pending_bytes = 1024u * 1024u;
  assert(timui_open_bounded(&config, &output, timui_now_ms() + 1000,
                            &app->ui) == TIMUI_OK);
  assert(timui_routed_input_configure(app->ui, true) == TIMUI_OK);
  assert(timui_borland_style_install(&app->context, app->ui, &app->style,
                                     &theme, &appearance, NULL, 1,
                                     NULL) == TIMUI_BORLAND_OK);
  assert(timui_begin_nonblocking_result(app->ui, &frame) == TIMUI_OK);
  assert(sample_frame_(app, frame));
  assert(timui_output_progress(app->ui, timui_now_ms() + 1000, NULL) ==
         TIMUI_OK);
  assert(write(app->input_pipe[1], paste, sizeof paste - 1u) ==
         (ssize_t)(sizeof paste - 1u));
  assert(timui_begin_nonblocking_result(app->ui, &frame) == TIMUI_OK);
  assert(sample_frame_(app, frame));
  assert(timui_output_progress(app->ui, timui_now_ms() + 1000, NULL) ==
         TIMUI_OK);
  assert(timui_borland_text_snapshot(app->files[0].text, &source) ==
         TIMUI_BORLAND_OK);
  assert(source.length == 5 && !memcmp(source.bytes.ptr, "alpha", 5));
  assert(write(app->input_pipe[1], terminal, sizeof terminal - 1u) ==
         (ssize_t)(sizeof terminal - 1u));
  assert(timui_begin_nonblocking_result(app->ui, &frame) == TIMUI_OK);
  input.now_ms = timui_now_ms();
  assert(timui_borland_workbench_reduce(app->workbench, frame, &input,
                                        &proposal) == TIMUI_BORLAND_OK);
  assert(proposal);
  assert(timui_borland_workbench_publish(frame, &proposal, &queue) ==
         TIMUI_BORLAND_OK);
  assert(timui_end_result(frame) == TIMUI_OK);
  assert(timui_borland_workbench_queue_pop(&queue, &proposal) ==
         TIMUI_BORLAND_OK);
  state.deny = refusal;
  outcome = timui_borland_workbench_update(app->workbench, &proposal, &box);
  assert(!proposal);
  if (refusal) {
    TimuiBorlandPasteReceipt receipt = outcome.paste_terminal;
    assert(!outcome.accepted && outcome.result == TIMUI_BORLAND_OUT_OF_MEMORY);
    assert(receipt.paste_id && receipt.nonce);
    assert(sample_outcome_(app, &outcome, box));
    assert(!app->failed && !app->done);
    assert(app->paste_receipt.nonce == receipt.nonce);
    assert(!sample_settle_(app)); /* Allocation refusal keeps explicit retry. */
    assert(app->paste_receipt.nonce == receipt.nonce);
    assert(timui_borland_text_snapshot(app->files[0].text, &source) ==
           TIMUI_BORLAND_OK);
    assert(source.length == 5 && !memcmp(source.bytes.ptr, "alpha", 5));
    state.deny = 0;
    assert(sample_settle_(app));
    assert(!app->paste_receipt.paste_id);
    assert(timui_borland_workbench_editor_paste_settle(
               app->workbench, &receipt) == TIMUI_BORLAND_STALE);
  } else {
    assert(outcome.accepted && outcome.result == TIMUI_BORLAND_OK);
    assert(sample_outcome_(app, &outcome, box));
    assert(!app->paste_receipt.paste_id && sample_settle_(app));
    assert(timui_borland_text_snapshot(app->files[0].text, &source) ==
           TIMUI_BORLAND_OK);
    assert(source.length == 6 && !memcmp(source.bytes.ptr, "Balpha", 6));
  }
  timui_borland_workbench_outbox_release(&box);
  assert(write(app->input_pipe[1], "X", 1) == 1);
  assert(timui_begin_nonblocking_result(app->ui, &frame) == TIMUI_OK);
  assert(sample_frame_(app, frame));
  assert(timui_borland_text_snapshot(app->files[0].text, &source) ==
         TIMUI_BORLAND_OK);
  assert(source.length == (refusal ? 6u : 7u));
  assert(
      !memcmp(source.bytes.ptr, refusal ? "Xalpha" : "BXalpha", source.length));
  sample_cleanup_(app);
  assert(!state.live);
  free(app);
  assert(close(sink) == 0 && unlink(path) == 0);
}
int main(void) {
  (void)borland_sample_run;
  sample_transaction_case_(false);
  sample_transaction_case_(true);
  puts("sample transactions: accepted paste / consumed-OOM receipt retry / no "
       "replay PASS");
  return 0;
}
