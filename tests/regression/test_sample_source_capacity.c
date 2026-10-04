/* Source-view limits reserve independent compiler and modal slots.
 * Issue: docs/handoff/2026-10-04-turbo-menu-save-as.md.
 * Drive real Open/Search input with the Save As fixture's coherent UI clock.
 * Observed RED: F3 at 16 sources plus a tool dismissed its filename prompt
 * and admitted a seventeenth source. The final-slot positive already passed
 * after the separate modal-capacity fix; no assertion was adjusted.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#define main source_capacity_save_as_controls_main_
#include "test_sample_save_as.c"
#undef main

static size_t source_count_(SampleApp *app, SampleModel *model) {
  size_t count = 0;
  for (size_t i = 0; i < model->value.view_count; ++i)
    if (model->views[i].state.document_id != app->path_id &&
        model->views[i].state.document_id != app->tool_id)
      ++count;
  return count;
}

static void capacity_open_(SaveAsFixture *fixture, size_t sources) {
  SampleApp *app;
  SampleModel model;
  uint64_t active;
  open_(fixture, true, false);
  app = fixture->app;
  assert(sources >= 2 && sources <= SAMPLE_VIEWS);
  assert(sample_model_(app, &model));
  active = model.value.workspace.active_window;
  while (model.value.view_count < sources)
    assert(sample_add_view_(
        app, &model, app->files[0].text,
        (TimuiBorlandSpan){app->files[0].title, strlen(app->files[0].title)}, 1,
        app->desktop));
  sample_active_(&model, active);
  ++model.value.workspace.epoch;
  assert(timui_borland_workbench_editor_replace(app->workbench, &model.value) ==
         TIMUI_BORLAND_OK);
  app->compile_finished = true;
  app->compile_outcome = TURBO_C_JOB_EXITED;
  memcpy(app->tool_text, "output\n", sizeof "output\n");
  app->tool_len = sizeof "output\n" - 1u;
  assert(sample_tool_open_(app));
  keys_(fixture, "");
  assert(sample_model_(app, &model));
  assert(model.value.view_count == sources + 1u &&
         model.value.document_count == 2 &&
         source_count_(app, &model) == sources);
  assert(model.value.workspace.active_window == active && app->tool_visible);
  text_bytes_(app->files[0].text, "alpha");
  text_bytes_(app->tool_document, "output\n");
}

static void open_last_source_(void) {
  SaveAsFixture fixture;
  SampleModel model;
  capacity_open_(&fixture, SAMPLE_VIEWS - 1u);
  disk_write_(fixture.target, "second");
  keys_(&fixture, "\033OR"); /* F3 opens the genuine app path prompt. */
  assert(fixture.app->modal && fixture.app->path_document);
  keys_(&fixture, fixture.target);
  keys_(&fixture, "\r");
  assert(!fixture.app->modal && fixture.app->file_count == 2);
  assert(sample_model_(fixture.app, &model));
  assert(source_count_(fixture.app, &model) == SAMPLE_VIEWS &&
         model.value.view_count == SAMPLE_VIEWS + 1u &&
         model.value.document_count == 3);
  text_bytes_(fixture.app->files[1].text, "second");
  text_bytes_(fixture.app->tool_document, "output\n");
  close_(&fixture);
}

static void refuse_extra_source_(bool sidebar) {
  SaveAsFixture fixture;
  SaveAsBefore before;
  SampleModel model;
  capacity_open_(&fixture, SAMPLE_VIEWS);
  before = before_(&fixture);
  if (sidebar) {
    keys_(&fixture, "\017"); /* Opened Files routes an owned Open request. */
    assert(sample_model_(fixture.app, &model) && model.value.sidebar.focused);
    keys_(&fixture, "\r");
    assert(!fixture.app->modal);
  } else {
    keys_(&fixture, "\033OR");
    assert(fixture.app->modal && fixture.app->path_document);
    keys_(&fixture, fixture.original);
    keys_(&fixture, "\r");
    assert(fixture.app
               ->modal); /* Refusal retains the prompt and original model. */
  }
  assert(sample_model_(fixture.app, &model));
  assert(source_count_(fixture.app, &model) == SAMPLE_VIEWS &&
         fixture.app->file_count == 1 && fixture.app->tool_visible &&
         model.value.view_count == SAMPLE_VIEWS + (sidebar ? 1u : 2u) &&
         model.value.document_count == (sidebar ? 2u : 3u));
  unchanged_(&fixture, &before);
  disk_bytes_(fixture.original, "alpha");
  text_bytes_(fixture.app->tool_document, "output\n");
  keys_(&fixture, "\033");
  close_(&fixture);
}

static void replace_full_modal_(void) {
  SaveAsFixture fixture;
  SaveAsBefore before;
  SampleModel model;
  uint64_t first_prompt;
  capacity_open_(&fixture, SAMPLE_VIEWS);
  before = before_(&fixture);
  keys_(&fixture, "\022"); /* Ctrl-R pins the real Replace request. */
  assert(fixture.app->modal && fixture.app->search.request &&
         !fixture.app->search.replacement);
  first_prompt = fixture.app->path_id;
  assert(sample_model_(fixture.app, &model));
  assert(source_count_(fixture.app, &model) == SAMPLE_VIEWS &&
         model.value.view_count == SAMPLE_VIEWS + 2u &&
         model.value.document_count == 3);
  keys_(&fixture, "alpha\r");
  assert(fixture.app->modal && fixture.app->search.request &&
         fixture.app->search.replacement &&
         fixture.app->path_id != first_prompt);
  text_bytes_(fixture.app->path_document, "");
  assert(sample_model_(fixture.app, &model));
  assert(source_count_(fixture.app, &model) == SAMPLE_VIEWS &&
         model.value.view_count == SAMPLE_VIEWS + 2u &&
         model.value.document_count == 3);
  unchanged_(&fixture, &before);
  keys_(&fixture, "omega\r");
  assert(!fixture.app->modal && !fixture.app->search.request &&
         !fixture.app->search.ack_pending);
  text_bytes_(fixture.app->files[0].text, "omega");
  assert(sample_model_(fixture.app, &model));
  assert(source_count_(fixture.app, &model) == SAMPLE_VIEWS &&
         model.value.view_count == SAMPLE_VIEWS + 1u);
  keys_(&fixture, "\033[23~"); /* All 16 shared views retain one Undo. */
  text_bytes_(fixture.app->files[0].text, "alpha");
  assert(!timui_borland_text_dirty(fixture.app->files[0].text));
  disk_bytes_(fixture.original, "alpha");
  text_bytes_(fixture.app->tool_document, "output\n");
  close_(&fixture);
}

int main(int argc, char **argv) {
  const char *which = argc == 2 ? argv[1] : "all";
  assert(argc <= 2);
  if (!strcmp(which, "last") || !strcmp(which, "all"))
    open_last_source_();
  if (!strcmp(which, "sidebar") || !strcmp(which, "all"))
    refuse_extra_source_(true);
  if (!strcmp(which, "prompt") || !strcmp(which, "all"))
    refuse_extra_source_(false);
  if (!strcmp(which, "replace") || !strcmp(which, "all"))
    replace_full_modal_();
  assert(!strcmp(which, "all") || !strcmp(which, "last") ||
         !strcmp(which, "sidebar") || !strcmp(which, "prompt") ||
         !strcmp(which, "replace"));
  puts("source capacity: final slot / overflow refusal / modal replacement "
       "PASS");
  return 0;
}
