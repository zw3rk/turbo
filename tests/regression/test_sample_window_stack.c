/* Regression for the 2026-10-04 report: Cascade has no route back to the
 * sample's original overlapping stack. Parser, routing and production frame
 * steps share the reusable fixture's explicit clock; no sleeps.
 * Issue: docs/handoff/2026-10-04-turbo-desktop-followup.md.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#define main stack_save_as_controls_main_
#include "test_sample_save_as.c"
#undef main

typedef struct {
  SampleModel model;
  SaveAsBefore source;
} StackBefore;

static bool rect_equal_(TimuiRect a, TimuiRect b) {
  return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

static uint64_t stack_command_(SampleApp *app) {
  uint64_t id = 0;
  const TimuiBorlandMenuDefinition *window = NULL;
  size_t i, j;
  for (i = 0; i < app->editor_config.command_count; ++i) {
    const TimuiBorlandCommand *command =
        &app->editor_config.commands[i].descriptor;
    if (command->label.len == sizeof "Stack" - 1 &&
        !memcmp(command->label.ptr, "Stack", sizeof "Stack" - 1))
      id = command->id;
  }
  assert(id && "Window must expose a Stack command");
  for (i = 0; i < app->editor_config.menu_count; ++i) {
    const TimuiBorlandMenuDefinition *root = &app->editor_config.menus[i];
    if (root->id != app->editor_config.menu_root_id)
      continue;
    for (j = 0; j < root->entry_count; ++j)
      if (root->entries[j].label.len == sizeof "Window" - 1 &&
          !memcmp(root->entries[j].label.ptr, "Window", sizeof "Window" - 1))
        for (size_t k = 0; k < app->editor_config.menu_count; ++k)
          if (app->editor_config.menus[k].id == root->entries[j].submenu_id)
            window = &app->editor_config.menus[k];
  }
  assert(window);
  for (i = 0; i < window->entry_count; ++i)
    if (window->entries[i].command_id == id)
      return id;
  assert(!"Stack must be reachable from Window");
  return 0;
}

static StackBefore stack_before_(SaveAsFixture *fixture) {
  StackBefore before;
  assert(sample_model_(fixture->app, &before.model));
  /* The snapshot arrays are copied here, and retained descriptors refer to
   * immutable file titles. These tests do not replace those descriptors. */
  before.source = before_(fixture);
  return before;
}

static void source_preserved_(SaveAsFixture *fixture,
                              const StackBefore *before) {
  SampleModel model;
  assert(sample_model_(fixture->app, &model));
  assert(model.value.document_count == before->model.value.document_count &&
         model.value.view_count == before->model.value.view_count &&
         model.value.workspace.window_count ==
             before->model.value.workspace.window_count &&
         model.value.workspace.active_window ==
             before->model.value.workspace.active_window &&
         model.value.workspace.focus == before->model.value.workspace.focus &&
         model.value.workspace.focus_generation ==
             before->model.value.workspace.focus_generation);
  for (size_t i = 0; i < model.value.view_count; ++i)
    assert(!memcmp(&model.views[i].state, &before->model.views[i].state,
                   sizeof model.views[i].state));
  for (size_t i = 0; i < model.value.workspace.window_count; ++i)
    assert(model.windows[i].id == before->model.windows[i].id &&
           model.windows[i].generation == before->model.windows[i].generation);
  unchanged_(fixture, &before->source);
}

static TimuiRect stacked_rect_(TimuiRect desktop, size_t ordinal) {
  TimuiRect rect = desktop;
  if (desktop.w > 8 && desktop.h > 5) {
    int dx = (int)ordinal * 3, dy = (int)ordinal * 2;
    if (dx > desktop.w - 8)
      dx = desktop.w - 8;
    if (dy > desktop.h - 5)
      dy = desktop.h - 5;
    rect.x += dx;
    rect.y += dy;
    rect.w -= dx;
    rect.h -= dy;
  }
  return rect;
}

/* Multiple views are explicit test setup, independent of startup defaults.
 * Open of an already-open exact path uses the production shared document. */
static void stack_open_(SaveAsFixture *fixture, bool turbo, bool read_only) {
  SampleModel model;
  open_(fixture, turbo, read_only);
  assert(sample_model_(fixture->app, &model));
  if (model.value.view_count == 1) {
    keys_(fixture, "\033OR");
    keys_(fixture, fixture->original);
    keys_(fixture, "\r");
    assert(sample_model_(fixture->app, &model));
  }
  assert(!fixture->app->modal && fixture->app->file_count == 1 &&
         model.value.view_count == 2 && model.value.document_count == 1);
}

static void stack_layout_(SaveAsFixture *fixture) {
  SampleModel model;
  assert(sample_model_(fixture->app, &model));
  assert(model.value.workspace.barrier.status ==
         TIMUI_BORLAND_BARRIER_ACCEPTED);
  for (size_t i = 0; i < model.value.workspace.window_count; ++i) {
    TimuiRect expected = stacked_rect_(fixture->app->dock_layout.center, i);
    assert(rect_equal_(model.windows[i].rect, expected) &&
           rect_equal_(model.windows[i].restore_rect, expected) &&
           !model.windows[i].maximized);
  }
}

static void roundtrip_(void) {
  SaveAsFixture fixture;
  StackBefore before;
  SampleModel model;
  stack_open_(&fixture, true, false);
  (void)stack_command_(fixture.app);
  keys_(&fixture, "\033[21~\033[C\033[C\033[C\033[C\033[C\033[Bs");
  keys_(&fixture, "X");
  before = stack_before_(&fixture);
  keys_(&fixture, "\033[15;2~"); /* Shift-F5: Cascade. */
  assert(sample_model_(fixture.app, &model));
  assert(!rect_equal_(model.windows[1].rect, before.model.windows[1].rect));
  keys_(&fixture, "\033[21~\033[C\033[C\033[C\033[C\033[C\033[Bs");
  stack_layout_(&fixture);
  source_preserved_(&fixture, &before);
  keys_(&fixture, "\033[21~\033[C\033[C\033[C\033[C\033[C\033[Bs");
  stack_layout_(&fixture);
  source_preserved_(&fixture, &before);
  keys_(&fixture, "\033[15;5~"); /* Ctrl-F5: Tile remains side by side. */
  assert(sample_model_(fixture.app, &model));
  assert(model.windows[0].rect.w < fixture.app->desktop.w &&
         model.windows[1].rect.x > fixture.app->desktop.x);
  keys_(&fixture, "\033[21~\033[C\033[C\033[C\033[C\033[C\033[Bs");
  stack_layout_(&fixture);
  source_preserved_(&fixture, &before);
  keys_(&fixture, "\033[15~"); /* Stack clears a prior maximized state. */
  assert(sample_model_(fixture.app, &model));
  assert(model.windows[1].maximized);
  keys_(&fixture, "\033[21~\033[C\033[C\033[C\033[C\033[C\033[Bs");
  stack_layout_(&fixture);
  source_preserved_(&fixture, &before);
  close_(&fixture);
}

static void geometry_(void) {
  SaveAsFixture fixture;
  stack_open_(&fixture, false, true);
  (void)stack_command_(fixture.app);
  assert(timui_ui_resize(fixture.app->ui, 36, 15) == TIMUI_OK);
  step_(&fixture);
  keys_(&fixture, "\033[21~\033[C\033[C\033[C\033[C\033[C\033[Bs");
  stack_layout_(&fixture);
  assert(timui_ui_resize(fixture.app->ui, 7, 5) == TIMUI_OK);
  step_(&fixture);
  keys_(&fixture, "\033[21~\033[C\033[C\033[C\033[C\033[C\033[Bs");
  stack_layout_(&fixture);
  text_bytes_(fixture.app->files[0].text, "alpha");
  close_(&fixture);
}

static void compiler_(void) {
  SaveAsFixture fixture;
  StackBefore before;
  stack_open_(&fixture, true, false);
  (void)stack_command_(fixture.app);
  memcpy(fixture.app->tool_text, "compiler output\n",
         sizeof "compiler output\n");
  fixture.app->tool_len = sizeof "compiler output\n" - 1;
  assert(sample_tool_open_(fixture.app));
  step_(&fixture);
  before = stack_before_(&fixture);
  assert(before.model.value.workspace.window_count == 3);
  keys_(&fixture, "\033[15;2~\033[21~\033[C\033[C\033[C\033[C\033[Bs");
  stack_layout_(&fixture);
  source_preserved_(&fixture, &before);
  text_bytes_(fixture.app->tool_document, "compiler output\n");
  assert(fixture.app->tool_visible &&
         fixture.app->job.state == TURBO_C_JOB_IDLE);
  close_(&fixture);
}

static void modal_(void) {
  SaveAsFixture fixture;
  SampleModel model, after;
  TimuiBorlandWorkbenchEnabledContext context;
  stack_open_(&fixture, true, false);
  memset(&context, 0, sizeof context);
  context.command_id = stack_command_(fixture.app);
  keys_(&fixture, "\033OR"); /* Open owns input and all layout commands. */
  assert(fixture.app->modal && sample_model_(fixture.app, &model));
  assert(!sample_enabled_(fixture.app, &context));
  keys_(&fixture, "\033[21~");
  assert(fixture.app->modal && sample_model_(fixture.app, &after));
  assert(after.value.workspace.modal_scope ==
         model.value.workspace.modal_scope);
  for (size_t i = 0; i < model.value.workspace.window_count; ++i)
    assert(rect_equal_(model.windows[i].rect, after.windows[i].rect));
  keys_(&fixture, "\033[27u");
  assert(!fixture.app->modal);
  close_(&fixture);
}

/* Isolate the application effect after a real routed command is accepted,
 * so allocator refusal targets model acknowledgment, not input reduction. */
static TimuiBorlandWorkbenchOutbox *stack_outbox_(SaveAsFixture *fixture) {
  SampleApp *app = fixture->app;
  TimuiBorlandWorkbenchEditorConfig config = app->editor_config;
  TimuiBorlandBinding binding = {
      stack_command_(app), 0, TIMUI_KEY_F8, 0, 0, false};
  TimuiBorlandWorkbenchEditorInput input = {0};
  TimuiBorlandWorkbenchProposal *proposal = NULL, *slot[1] = {NULL};
  TimuiBorlandWorkbenchQueue queue =
      TIMUI_BORLAND_WORKBENCH_QUEUE_INIT(slot, 1);
  TimuiBorlandWorkbenchOutbox *box = NULL;
  TimuiBorlandWorkbenchOutcome outcome;
  TimuiFrame *frame = NULL;
  config.bindings = &binding;
  config.binding_count = 1;
  assert(timui_borland_workbench_editor_configure(app->workbench, &config) ==
         TIMUI_BORLAND_OK);
  assert(write(app->input_pipe[1], "\033[19~", 5) == 5);
  input.now_ms = fixture->now_ms;
  assert(timui_begin_nonblocking_result(app->ui, &frame) == TIMUI_OK);
  assert(timui_borland_workbench_reduce(app->workbench, frame, &input,
                                        &proposal) == TIMUI_BORLAND_OK);
  assert(timui_borland_workbench_publish(frame, &proposal, &queue) ==
         TIMUI_BORLAND_OK);
  assert(timui_borland_workbench_draw(app->workbench, frame, &input) ==
         TIMUI_BORLAND_OK);
  assert(timui_end_result(frame) == TIMUI_OK);
  assert(timui_borland_workbench_queue_pop(&queue, &proposal) ==
         TIMUI_BORLAND_OK);
  outcome = timui_borland_workbench_update(app->workbench, &proposal, &box);
  assert(outcome.result == TIMUI_BORLAND_OK && box);
  return box;
}

static void stack_refusal_(void) {
  SaveAsFixture fixture;
  StackBefore before;
  SampleModel after;
  TimuiBorlandWorkbenchOutbox *box;
  stack_open_(&fixture, true, false);
  (void)stack_command_(fixture.app);
  keys_(&fixture, "\033[15;2~");
  box = stack_outbox_(&fixture);
  before = stack_before_(&fixture);
  fixture.fault.refuse_next = true;
  assert(!sample_effects_(fixture.app, box));
  assert(fixture.fault.refused == 1);
  timui_borland_workbench_outbox_release(&box);
  assert(sample_model_(fixture.app, &after));
  assert(after.value.epoch == before.model.value.epoch &&
         after.value.workspace.epoch == before.model.value.workspace.epoch &&
         after.value.workspace.barrier.status ==
             TIMUI_BORLAND_BARRIER_UNRESOLVED);
  for (size_t i = 0; i < after.value.workspace.window_count; ++i)
    assert(rect_equal_(after.windows[i].rect, before.model.windows[i].rect) &&
           rect_equal_(after.windows[i].restore_rect,
                       before.model.windows[i].restore_rect));
  source_preserved_(&fixture, &before);
  close_(&fixture);
}

int main(int argc, char **argv) {
  assert(argc == 2);
  if (!strcmp(argv[1], "roundtrip") || !strcmp(argv[1], "all"))
    roundtrip_();
  if (!strcmp(argv[1], "geometry") || !strcmp(argv[1], "all"))
    geometry_();
  if (!strcmp(argv[1], "compiler") || !strcmp(argv[1], "all"))
    compiler_();
  if (!strcmp(argv[1], "modal") || !strcmp(argv[1], "all"))
    modal_();
  if (!strcmp(argv[1], "refusal") || !strcmp(argv[1], "all"))
    stack_refusal_();
  puts("sample Window/Stack PASS");
  return 0;
}
