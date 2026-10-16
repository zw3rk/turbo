/* Regression for the 2026-10-04 report: the compiler panel has no close
 * control, and Alt-F3 closes the source instead. Use production input/frame
 * steps with one explicit UI clock. The real CC=true child proves launch and
 * ownership only; its elapsed readiness is not a semantic acceptance clock.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE
#define _DEFAULT_SOURCE
#include <stdint.h>
struct Timui;
static uint64_t compiler_input_now_(const struct Timui *ui);
#define TIMUI_INPUT_NOW_MS_(ui) compiler_input_now_(ui)
#define TIMUI_IMPLEMENTATION
#include "timui.h"
#undef TIMUI_INPUT_NOW_MS_
#define TIMUI_BORLAND_IMPLEMENTATION
#include "timui_borland.h"
#include "../../../examples/borland_sample.h"
#include "../sample_shared_view_fixture.h"
#include <assert.h>

typedef struct {
  SampleApp *app;
  uint64_t now_ms;
  int sink;
  char path[64];
  char *old_cc;
} CompilerFixture;

typedef struct {
  TimuiBorlandTextSnapshot source;
  TimuiBorlandEditorState views[2];
  uint64_t windows[2], active, save_serial;
  bool undo, redo;
} CompilerSource;

static uint64_t compiler_input_now_(const Timui *ui) {
  const CompilerFixture *fixture = timui_userdata(ui);
  return fixture ? fixture->now_ms : timui_now_ms();
}

static void compiler_step_(CompilerFixture *fixture) {
  TimuiFrame *frame = NULL;
  assert(timui_begin_nonblocking_result(fixture->app->ui, &frame) == TIMUI_OK);
  assert(frame && sample_frame_at_(fixture->app, frame, fixture->now_ms));
  assert(timui_output_progress(fixture->app->ui, timui_now_ms() + 1000, NULL) ==
         TIMUI_OK);
}

/* Every input action has at most 32 production frames. Advance only this UI
 * clock to an exposed input/frontend deadline; I/O keeps real deadlines. */
static void compiler_drain_(CompilerFixture *fixture) {
  SampleApp *app = fixture->app;
  for (size_t round = 0; round < 32; ++round) {
    TimuiInputStatus input;
    TimuiOutputStatus output;
    TimuiBorlandWorkbenchWakeup wakeup;
    TimuiBorlandWorkbenchModel model;
    struct pollfd pipe_ready = {app->input_pipe[0], POLLIN, 0};
    compiler_step_(fixture);
    assert(timui_input_status(app->ui, &input) == TIMUI_OK);
    assert(timui_output_status(app->ui, &output) == TIMUI_OK);
    assert(timui_borland_workbench_snapshot(app->workbench, &model) ==
           TIMUI_BORLAND_OK);
    assert(timui_borland_workbench_wakeup(app->workbench, &wakeup) ==
           TIMUI_BORLAND_OK);
    assert(!app->failed && !app->error[0]);
    if (poll(&pipe_ready, 1, 0) == 0 && !input.queued &&
        !input.maintenance_pending && !output.pending_bytes &&
        !output.physical_debt && !output.redraw_pending &&
        !timui_redraw_pending(app->ui) && !app->proposal &&
        !app->paste_receipt.paste_id && !app->retry && !app->search.request &&
        !app->search.ack_pending && !model.paste.active &&
        !model.paste.draining &&
        model.workspace.barrier.status != TIMUI_BORLAND_BARRIER_UNRESOLVED &&
        model.workspace.capture.kind == TIMUI_BORLAND_GESTURE_NONE &&
        !wakeup.pending)
      return;
    if (!input.queued && input.maintenance_pending)
      fixture->now_ms += input.maintenance_delay_ms + 1u;
    if (wakeup.pending && wakeup.deadline_ms >= fixture->now_ms)
      fixture->now_ms = wakeup.deadline_ms + 1u;
  }
  assert(!"compiler fixture exceeded its production frame budget");
}

static void compiler_keys_(CompilerFixture *fixture, const char *keys) {
  size_t length = strlen(keys);
  assert(write(fixture->app->input_pipe[1], keys, length) == (ssize_t)length);
  ++fixture->now_ms;
  compiler_drain_(fixture);
}

static void compiler_open_(CompilerFixture *fixture) {
  TimuiConfig config = TIMUI_CONFIG_INIT;
  TimuiOutputOptions output = TIMUI_OUTPUT_OPTIONS_INIT;
  TimuiTheme theme = timui_borland_theme();
  TimuiBorlandAppearance appearance = timui_borland_appearance(true);
  const char *cc = getenv("CC");
  int source;
  memset(fixture, 0, sizeof *fixture);
  fixture->now_ms = 1000;
  if (cc) {
    fixture->old_cc = strdup(cc);
    assert(fixture->old_cc);
  }
  assert(setenv("CC", "true", 1) == 0);
  memcpy(fixture->path, "/tmp/timui-compiler-window-XXXXXX",
         sizeof "/tmp/timui-compiler-window-XXXXXX");
  source = mkstemp(fixture->path);
  assert(source >= 0 && write(source, "original\n", 9) == 9);
  assert(close(source) == 0);
  fixture->sink = open("/dev/null", O_WRONLY);
  assert(fixture->sink >= 0);
  fixture->app = calloc(1, sizeof *fixture->app);
  assert(fixture->app);
  fixture->app->args.path = fixture->path;
  fixture->app->args.ascii = true;
  fixture->app->args.compile_timeout_ms = 1000;
  fixture->app->turbo = true;
  fixture->app->job = TURBO_C_JOB_INIT;
  fixture->app->input_pipe[0] = fixture->app->input_pipe[1] = -1;
  assert(pipe(fixture->app->input_pipe) == 0);
  assert(timui_borland_context_init(&fixture->app->context, NULL) ==
         TIMUI_BORLAND_OK);
  assert(timui_borland_scratch_init(&fixture->app->scratch,
                                    &fixture->app->context,
                                    128u * 1024u) == TIMUI_BORLAND_OK);
  config.flags = 0;
  config.input_fd = fixture->app->input_pipe[0];
  config.output_fd = fixture->sink;
  config.userdata = fixture;
  output.mode = TIMUI_OUTPUT_RETAINED;
  output.max_pending_bytes = 1024u * 1024u;
  assert(timui_open_bounded(&config, &output, timui_now_ms() + 1000,
                            &fixture->app->ui) == TIMUI_OK);
  assert(timui_routed_input_configure(fixture->app->ui, true) == TIMUI_OK);
  assert(timui_borland_style_install(&fixture->app->context, fixture->app->ui,
                                     &fixture->app->style, &theme, &appearance,
                                     NULL, 1, NULL) == TIMUI_BORLAND_OK);
  assert(timui_ui_resize(fixture->app->ui, 100, 30) == TIMUI_OK);
  compiler_drain_(fixture);
  assert(sample_fixture_shared_view_(fixture->app));
  compiler_drain_(fixture);
}

static void compiler_finish_job_(CompilerFixture *fixture) {
  uint64_t deadline = timui_now_ms() + 3000;
  while (fixture->app->job.state != TURBO_C_JOB_IDLE &&
         timui_now_ms() < deadline)
    assert(sample_job_poll_(fixture->app));
  assert(fixture->app->job.state == TURBO_C_JOB_IDLE);
}

static void compiler_close_(CompilerFixture *fixture) {
  compiler_finish_job_(fixture);
  /* The job is already reaped, so cleanup has no sleeping child loop. */
  sample_cleanup_(fixture->app);
  assert(!fixture->app->ui && !fixture->app->failed);
  free(fixture->app);
  assert(close(fixture->sink) == 0 && unlink(fixture->path) == 0);
  if (fixture->old_cc) {
    assert(setenv("CC", fixture->old_cc, 1) == 0);
    free(fixture->old_cc);
  } else
    assert(unsetenv("CC") == 0);
}

static CompilerSource compiler_source_(SampleApp *app) {
  CompilerSource source;
  SampleModel model;
  memset(&source, 0, sizeof source);
  assert(sample_model_(app, &model));
  assert(model.value.view_count >= 2 && app->file_count == 1);
  assert(timui_borland_text_snapshot(app->files[0].text, &source.source) ==
         TIMUI_BORLAND_OK);
  source.active = model.value.workspace.active_window;
  source.save_serial = app->files[0].save_serial;
  source.undo = timui_borland_text_can_undo(app->files[0].text);
  source.redo = timui_borland_text_can_redo(app->files[0].text);
  for (size_t i = 0; i < 2; ++i) {
    source.views[i] = model.views[i].state;
    source.windows[i] = model.windows[i].id;
  }
  return source;
}

static void compiler_preserved_(SampleApp *app, const CompilerSource *before,
                                bool closed) {
  SampleModel model;
  TimuiBorlandTextSnapshot source;
  assert(sample_model_(app, &model));
  assert(timui_borland_text_snapshot(app->files[0].text, &source) ==
         TIMUI_BORLAND_OK);
  assert(app->file_count == 1 && !app->done && !app->modal);
  assert(source.document_id == before->source.document_id &&
         source.generation == before->source.generation &&
         source.revision == before->source.revision &&
         source.state_id == before->source.state_id &&
         app->files[0].save_serial == before->save_serial &&
         timui_borland_text_can_undo(app->files[0].text) == before->undo &&
         timui_borland_text_can_redo(app->files[0].text) == before->redo &&
         !timui_borland_text_dirty(app->files[0].text));
  for (size_t i = 0; i < 2; ++i) {
    const TimuiBorlandEditorState *old = &before->views[i];
    size_t j;
    for (j = 0; j < model.value.view_count; ++j)
      if (model.views[j].state.view_id == old->view_id)
        break;
    assert(j < model.value.view_count);
    assert(model.views[j].state.cursor == old->cursor &&
           model.views[j].state.anchor == old->anchor &&
           model.views[j].state.scroll_x == old->scroll_x &&
           model.views[j].state.scroll_y == old->scroll_y);
  }
  if (closed)
    assert(model.value.view_count == 2 && model.value.document_count == 1 &&
           model.value.workspace.window_count == 2 &&
           model.value.workspace.active_window == before->active &&
           !app->tool_visible);
}

static void compiler_mouse_close_(CompilerFixture *fixture,
                                  const TimuiBorlandWindowState *window) {
  TimuiFrame *frame = NULL;
  TimuiBorlandWorkbenchEditorInput input = {0};
  TimuiCellBuffer *cells;
  char keys[96];
  int x = -1, length;
  input.now_ms = fixture->now_ms;
  assert(timui_begin_nonblocking_result(fixture->app->ui, &frame) == TIMUI_OK);
  assert(timui_borland_workbench_draw(fixture->app->workbench, frame, &input) ==
         TIMUI_BORLAND_OK);
  cells = timui_frame_buffer(frame);
  for (int column = 1; column + 1 < cells->w; ++column)
    if (timui_cells_get(cells, column - 1, window->rect.y)->codepoint == '[' &&
        timui_cells_get(cells, column, window->rect.y)->codepoint == 'x' &&
        timui_cells_get(cells, column + 1, window->rect.y)->codepoint == ']') {
      assert(x == -1);
      x = column;
    }
  assert(x >= 0);
  assert(timui_end_result(frame) == TIMUI_OK);
  assert(timui_output_progress(fixture->app->ui, timui_now_ms() + 1000, NULL) ==
         TIMUI_OK);
  length = snprintf(keys, sizeof keys, "\033[<0;%d;%dM\033[<0;%d;%dm", x + 1,
                    window->rect.y + 1, x + 1, window->rect.y + 1);
  assert(length > 0 && (size_t)length < sizeof keys);
  compiler_keys_(fixture, keys);
}

static void compiler_managed_close_(bool mouse) {
  CompilerFixture fixture;
  CompilerSource source;
  SampleModel model;
  TimuiBorlandWindowState tool_window;
  TimuiBorlandTextSnapshot tool_before, tool_after;
  TimuiBorlandTextBuffer *tool = NULL;
  TimuiRect desktop;
  uint64_t source_window;
  pid_t pid;
  int pipe_fd;
  compiler_open_(&fixture);
  assert(sample_model_(fixture.app, &model));
  source_window = model.value.workspace.active_window;
  desktop = fixture.app->desktop;
  compiler_keys_(&fixture, "Q\033[20~"); /* edit, then production F9 Save */
  assert(fixture.app->job.state == TURBO_C_JOB_RUNNING);
  pid = fixture.app->job.pid;
  pipe_fd = fixture.app->job.pipe_fd;
  assert(pid > 0 && pipe_fd >= 0 && fixture.app->tool_visible);
  assert(sample_model_(fixture.app, &model));
  assert(model.value.view_count == 3 && model.value.document_count == 2 &&
         model.value.workspace.window_count == 3);
  assert(model.value.workspace.active_window == source_window);
  assert(fixture.app->desktop.h == desktop.h);
  tool_window = model.windows[2];
  assert(model.views[2].options.read_only && !model.views[2].options.writable &&
         (model.views[2].frame_flags & TIMUI_BORLAND_FRAME_CLOSE));
  for (size_t i = 0; i < model.value.document_count; ++i)
    if (model.documents[i].id == model.views[2].state.document_id)
      tool = model.documents[i].buffer;
  assert(tool && tool != fixture.app->files[0].text);
  source = compiler_source_(fixture.app);
  assert(source.undo && source.save_serial == 1);
  assert(timui_borland_text_snapshot(tool, &tool_before) == TIMUI_BORLAND_OK);
  compiler_keys_(&fixture, "\033[17~"); /* F6 focuses compiler */
  assert(sample_model_(fixture.app, &model));
  assert(model.value.workspace.active_window == tool_window.id);
  compiler_keys_(&fixture, "ignored\177\033[24~");
  assert(timui_borland_text_snapshot(tool, &tool_after) == TIMUI_BORLAND_OK);
  assert(tool_after.revision == tool_before.revision &&
         tool_after.state_id == tool_before.state_id &&
         tool_after.length == tool_before.length);
  compiler_preserved_(fixture.app, &source, false);
  if (mouse)
    compiler_mouse_close_(&fixture, &tool_window);
  else
    compiler_keys_(&fixture, "\033[13;3~"); /* Alt-F3 */
  compiler_preserved_(fixture.app, &source, true);
  assert(fixture.app->desktop.h == desktop.h);
  assert(fixture.app->job.pid == pid && fixture.app->job.pipe_fd == pipe_fd &&
         fixture.app->job.state == TURBO_C_JOB_RUNNING &&
         !fixture.app->job.kill_sent);
  compiler_finish_job_(&fixture);
  compiler_drain_(&fixture);
  compiler_preserved_(fixture.app, &source, true);
  compiler_keys_(&fixture, "\033[23~"); /* F11 still undoes source edit */
  assert(timui_borland_text_snapshot(fixture.app->files[0].text,
                                     &source.source) == TIMUI_BORLAND_OK);
  assert(source.source.length == 9 &&
         memcmp(source.source.bytes.ptr, "original\n", 9) == 0);
  compiler_close_(&fixture);
}

int main(void) {
  CompilerFixture control;
  SampleModel model;
  uint64_t first_window;
  (void)borland_sample_run;
  compiler_open_(&control);
  compiler_keys_(&control, "\033[13;3~");
  assert(sample_model_(control.app, &model));
  assert(model.value.workspace.window_count == 1 &&
         control.app->file_count == 1);
  compiler_close_(&control);
  compiler_managed_close_(false);
  compiler_managed_close_(true);
  compiler_open_(&control);
  assert(sample_model_(control.app, &model));
  first_window = model.windows[0].id;
  compiler_keys_(&control, "\033[20~");
  compiler_finish_job_(&control);
  compiler_drain_(&control);
  compiler_keys_(&control, "\033[17~\033[17~");
  assert(sample_model_(control.app, &model));
  assert(model.value.workspace.active_window == first_window);
  compiler_keys_(&control, "\033[20~");
  compiler_finish_job_(&control);
  compiler_drain_(&control);
  compiler_keys_(&control, "\033[17~\033[17~\033[13;3~");
  assert(sample_model_(control.app, &model));
  assert(!control.app->tool_visible &&
         model.value.workspace.active_window == first_window);
  compiler_close_(&control);
  puts("compiler managed-window close regression passed");
  return 0;
}
