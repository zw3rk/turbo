/* Compiler output-owner regressions, 2026-10-04. Controlled captured bytes
 * and completion metadata enter the production application tool helpers.
 * UI input/frame steps share the existing fixture's explicit clock. No child
 * readiness or elapsed time is an acceptance predicate in these cases.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#define main compiler_sync_save_as_controls_main_
#include "test_sample_save_as.c"
#undef main

typedef struct {
  uint64_t epoch, id;
  TimuiBorlandTextBuffer *buffer;
  size_t live;
  char title[128];
} CompilerAccepted;

static void sync_drain_(SaveAsFixture *fixture) {
  SampleApp *app = fixture->app;
  for (size_t round = 0; round < 32; ++round) {
    TimuiInputStatus input;
    TimuiOutputStatus output;
    TimuiBorlandWorkbenchModel model;
    TimuiBorlandWorkbenchWakeup wakeup;
    struct pollfd readable = {app->input_pipe[0], POLLIN, 0};
    step_(fixture);
    assert(timui_input_status(app->ui, &input) == TIMUI_OK);
    assert(timui_output_status(app->ui, &output) == TIMUI_OK);
    assert(timui_borland_workbench_snapshot(app->workbench, &model) ==
           TIMUI_BORLAND_OK);
    assert(timui_borland_workbench_wakeup(app->workbench, &wakeup) ==
           TIMUI_BORLAND_OK);
    assert(!app->failed && !app->error[0]);
    if (poll(&readable, 1, 0) == 0 && !input.queued &&
        !input.maintenance_pending && !output.pending_bytes &&
        !output.physical_debt && !output.redraw_pending &&
        !timui_redraw_pending(app->ui) && !app->proposal &&
        !app->paste_receipt.paste_id && !app->retry && !app->search.request &&
        !app->search.ack_pending && !app->save_as.ack_pending &&
        !model.paste.active && !model.paste.draining && !wakeup.pending &&
        (model.workspace.barrier.status != TIMUI_BORLAND_BARRIER_UNRESOLVED ||
         app->modal) &&
        (model.workspace.capture.kind == TIMUI_BORLAND_GESTURE_NONE ||
         model.workspace.capture.kind == TIMUI_BORLAND_GESTURE_CANCELLED))
      return;
    if (!input.queued && input.maintenance_pending)
      fixture->now_ms += input.maintenance_delay_ms + 1u;
    if (wakeup.pending && wakeup.deadline_ms >= fixture->now_ms)
      fixture->now_ms = wakeup.deadline_ms + 1u;
  }
  assert(!"compiler output fixture exceeded its production frame budget");
}

static void sync_keys_(SaveAsFixture *fixture, const char *keys) {
  size_t length = strlen(keys);
  assert(write(fixture->app->input_pipe[1], keys, length) == (ssize_t)length);
  ++fixture->now_ms;
  sync_drain_(fixture);
}

static void sync_bytes_(SampleApp *app, const char *bytes) {
  size_t length = strlen(bytes);
  assert(length < sizeof app->tool_text);
  memcpy(app->tool_text, bytes, length + 1u);
  app->tool_len = length;
}

static void sync_open_(SaveAsFixture *fixture, bool maximum_sources) {
  SampleApp *app;
  SampleModel model;
  TimuiBorlandTextSnapshot source;
  uint64_t active;
  open_(fixture, true, false);
  assert(sample_fixture_shared_view_(fixture->app));
  app = fixture->app;
  assert(sample_model_(app, &model));
  if (maximum_sources) {
    while (model.value.view_count < SAMPLE_VIEWS)
      assert(sample_add_view_(
          app, &model, app->files[0].text,
          (TimuiBorlandSpan){app->files[0].title, strlen(app->files[0].title)},
          1, app->desktop));
    ++model.value.workspace.epoch;
    assert(timui_borland_workbench_editor_replace(
               app->workbench, &model.value) == TIMUI_BORLAND_OK);
  }
  active = model.value.workspace.active_window;
  assert(timui_borland_text_snapshot(app->files[0].text, &source) ==
         TIMUI_BORLAND_OK);
  app->compile_tag = (SampleCompileTag){source.document_id,
                                        source.generation,
                                        source.revision,
                                        source.state_id,
                                        app->files[0].save_serial,
                                        1,
                                        true};
  app->compile_finished = true;
  app->compile_outcome = TURBO_C_JOB_EXITED;
  app->compile_exit = 0;
  sync_bytes_(app, "first\n");
  assert(sample_tool_open_(app));
  sync_drain_(fixture);
  assert(sample_model_(app, &model));
  assert(model.value.workspace.active_window == active &&
         model.value.view_count == (maximum_sources ? SAMPLE_VIEWS : 2u) + 1u);
  text_bytes_(app->tool_document, "first\n");
}

static CompilerAccepted sync_accepted_(SaveAsFixture *fixture) {
  CompilerAccepted accepted;
  SampleModel model;
  size_t view;
  assert(sample_model_(fixture->app, &model));
  accepted.epoch = model.value.epoch;
  accepted.id = fixture->app->tool_id;
  accepted.buffer = fixture->app->tool_document;
  accepted.live = fixture->fault.live;
  for (view = 0; view < model.value.view_count; ++view)
    if (model.views[view].state.document_id == accepted.id)
      break;
  assert(view < model.value.view_count &&
         model.views[view].title.len < sizeof accepted.title);
  memcpy(accepted.title, model.views[view].title.ptr,
         model.views[view].title.len);
  accepted.title[model.views[view].title.len] = 0;
  assert(!strcmp(accepted.title, fixture->app->tool_title));
  return accepted;
}

static void sync_preserved_(SaveAsFixture *fixture,
                            const CompilerAccepted *accepted) {
  CompilerAccepted after = sync_accepted_(fixture);
  assert(after.epoch == accepted->epoch && after.id == accepted->id &&
         after.buffer == accepted->buffer && after.live == accepted->live &&
         !strcmp(after.title, accepted->title));
  text_bytes_(after.buffer, "first\n");
}

static void sync_output_(void) {
  SaveAsFixture fixture;
  SaveAsBefore source;
  CompilerAccepted accepted, after;
  sync_open_(&fixture, false);
  source = before_(&fixture);
  accepted = sync_accepted_(&fixture);
  assert(strstr(accepted.title, "finished (exit 0)"));
  assert(sample_tool_sync_(fixture.app));
  sync_preserved_(&fixture, &accepted); /* identical bytes/title is a no-op */
  sync_bytes_(fixture.app, "first\nsecond\n");
  fixture.fault.refuse_next = true;
  assert(!sample_tool_sync_(fixture.app));
  assert(!fixture.fault.refuse_next && fixture.fault.refused == 1);
  sync_preserved_(&fixture, &accepted); /* refused replacement keeps owner */
  unchanged_(&fixture, &source);
  assert(sample_tool_sync_(fixture.app));
  sync_drain_(&fixture);
  after = sync_accepted_(&fixture);
  assert(after.id != accepted.id && after.epoch > accepted.epoch);
  text_bytes_(after.buffer, "first\nsecond\n");
  unchanged_(&fixture, &source);
  accepted = after;
  fixture.app->compile_exit = 7;
  fixture.fault.refuse_next = true;
  assert(!sample_tool_sync_(fixture.app));
  after = sync_accepted_(&fixture);
  assert(after.id == accepted.id && after.buffer == accepted.buffer &&
         after.epoch == accepted.epoch && after.live == accepted.live &&
         !strcmp(after.title, accepted.title));
  assert(sample_tool_sync_(fixture.app));
  sync_drain_(&fixture);
  after = sync_accepted_(&fixture);
  assert(after.id == accepted.id && after.buffer == accepted.buffer &&
         after.epoch > accepted.epoch && strstr(after.title, "(exit 7)"));
  sync_keys_(&fixture, "X");
  after = sync_accepted_(&fixture);
  assert(after.id == accepted.id && strstr(after.title, " / stale"));
  source = before_(&fixture);
  fixture.app->compile_tag.valid = false;
  assert(sample_tool_sync_(fixture.app));
  sync_drain_(&fixture);
  after = sync_accepted_(&fixture);
  assert(after.id == accepted.id && !strstr(after.title, " / stale"));
  unchanged_(&fixture, &source);
  close_(&fixture); /* allocator ledger must return to zero */
}

static void sync_ack_pending_(void) {
  SaveAsFixture fixture;
  CompilerAccepted accepted;
  sync_open_(&fixture, false);
  accepted = sync_accepted_(&fixture);
  sync_bytes_(fixture.app, "first\nsecond\n");
  /* A retained app ACK must pin the model even after its modal barrier is
   * settled. Inject only that owner guard; no synthetic ACK is dispatched. */
  fixture.app->save_as.ack_pending = true;
  assert(sample_tool_sync_(fixture.app));
  sync_preserved_(&fixture, &accepted);
  fixture.app->save_as.ack_pending = false;
  assert(sample_tool_sync_(fixture.app));
  sync_drain_(&fixture);
  text_bytes_(fixture.app->tool_document, "first\nsecond\n");
  close_(&fixture);
}

static void sync_cancelled_capture_(void) {
  SaveAsFixture fixture;
  CompilerAccepted accepted;
  SampleModel model;
  TimuiRect shrunk;
  char mouse[64];
  size_t window;
  int length, x, y;
  sync_open_(&fixture, false);
  assert(sample_model_(fixture.app, &model));
  for (window = 0; window < model.value.workspace.window_count; ++window)
    if (model.windows[window].view_id == model.views[2].state.view_id)
      break;
  assert(window < model.value.workspace.window_count);
  x = model.windows[window].rect.x + model.windows[window].rect.w / 2;
  y = model.windows[window].rect.y;
  length = snprintf(mouse, sizeof mouse, "\033[<0;%d;%dM", x + 1, y + 1);
  assert(length > 0 && (size_t)length < sizeof mouse);
  assert(write(fixture.app->input_pipe[1], mouse, (size_t)length) == length);
  step_(&fixture); /* real held title press, not a fabricated capture */
  assert(sample_model_(fixture.app, &model));
  assert(model.value.workspace.capture.kind == TIMUI_BORLAND_GESTURE_MOVE);
  shrunk = fixture.app->desktop;
  --shrunk.h;
  assert(timui_borland_workbench_editor_resize(fixture.app->workbench,
                                               shrunk) == TIMUI_BORLAND_OK);
  assert(sample_model_(fixture.app, &model));
  assert(model.value.workspace.capture.kind == TIMUI_BORLAND_GESTURE_CANCELLED);
  accepted = sync_accepted_(&fixture);
  sync_bytes_(fixture.app, "first\nsecond\n");
  assert(sample_tool_sync_(fixture.app));
  assert(fixture.app->tool_id != accepted.id);
  text_bytes_(fixture.app->tool_document, "first\nsecond\n");
  length = snprintf(mouse, sizeof mouse, "\033[<0;%d;%dm", x + 1, y + 1);
  assert(length > 0 && (size_t)length < sizeof mouse);
  sync_keys_(&fixture, mouse);
  close_(&fixture);
}

static void sync_modal_(bool maximum_sources) {
  SaveAsFixture fixture;
  CompilerAccepted accepted;
  SampleModel model;
  size_t sources = maximum_sources ? SAMPLE_VIEWS : 2u;
  sync_open_(&fixture, maximum_sources);
  accepted = sync_accepted_(&fixture);
  sync_keys_(&fixture, "\033OP"); /* F1 uses the real Help modal */
  assert(fixture.app->modal && fixture.app->help_visible);
  assert(sample_model_(fixture.app, &model));
  assert(model.value.view_count == sources + 2u &&
         model.value.document_count == 3);
  sync_bytes_(fixture.app, "first\nsecond\n");
  assert(sample_tool_sync_(fixture.app));
  /* Help's unresolved barrier owns the model until real Escape input. */
  assert(fixture.app->tool_id == accepted.id);
  text_bytes_(fixture.app->tool_document, "first\n");
  sync_keys_(&fixture, "\033");
  assert(!fixture.app->modal && !fixture.app->help_visible);
  text_bytes_(fixture.app->tool_document, "first\nsecond\n");
  menu_(&fixture); /* real File/Save As command, no direct dialog helper */
  sync_drain_(&fixture);
  assert(fixture.app->modal && fixture.app->save_as.snapshot);
  assert(sample_model_(fixture.app, &model));
  assert(model.value.view_count == sources + 2u &&
         model.value.document_count == 3);
  sync_keys_(&fixture, "\033");
  assert(!fixture.app->modal && !fixture.app->save_as.snapshot);
  close_(&fixture);
}

int main(int argc, char **argv) {
  const char *which = argc == 2 ? argv[1] : "all";
  assert(argc <= 2);
  if (!strcmp(which, "output") || !strcmp(which, "all"))
    sync_output_();
  if (!strcmp(which, "ack") || !strcmp(which, "all"))
    sync_ack_pending_();
  if (!strcmp(which, "cancel") || !strcmp(which, "all"))
    sync_cancelled_capture_();
  if (!strcmp(which, "modal") || !strcmp(which, "all")) {
    sync_modal_(false);
    sync_modal_(true);
  }
  assert(!strcmp(which, "output") || !strcmp(which, "ack") ||
         !strcmp(which, "cancel") || !strcmp(which, "modal") ||
         !strcmp(which, "all"));
  puts("compiler output-owner regression passed");
  return 0;
}
