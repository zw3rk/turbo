/* Regression for the 2026-10-04 startup report: opening one path displayed
 * two editor windows. Additional views must be an explicit File/Open action.
 * Uses production parser/frame steps and the fixture's coherent virtual clock.
 * Issue: docs/handoff/2026-10-04-turbo-desktop-followup.md.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#define main single_window_save_as_controls_main_
#include "test_sample_save_as.c"
#undef main

static void single_model_(SaveAsFixture *fixture, SampleModel *model) {
  assert(sample_model_(fixture->app, model));
  assert(fixture->app->file_count == 1 && model->value.document_count == 1 &&
         model->value.view_count == 1 &&
         model->value.workspace.window_count == 1 &&
         model->value.workspace.active_window == model->windows[0].id &&
         model->value.workspace.focus == model->views[0].state.view_id &&
         model->windows[0].rect.x == fixture->app->dock_layout.center.x &&
         model->windows[0].rect.y == fixture->app->dock_layout.center.y &&
         model->windows[0].rect.w == fixture->app->dock_layout.center.w &&
         model->windows[0].rect.h == fixture->app->dock_layout.center.h);
}

static void single_startup_(bool turbo, bool read_only) {
  SaveAsFixture fixture;
  SampleModel model;
  open_(&fixture, turbo, read_only);
  single_model_(&fixture, &model);
  assert(model.views[0].options.read_only == read_only);
  text_bytes_(fixture.app->files[0].text, "alpha");
  keys_(&fixture, "\033[13;3~"); /* Alt-F3 closes the only source and exits. */
  assert(fixture.app->done && fixture.app->file_count == 0 &&
         sample_model_(fixture.app, &model));
  assert(model.value.view_count == 0 && model.value.document_count == 0 &&
         model.value.workspace.window_count == 0);
  disk_bytes_(fixture.original, "alpha");
  close_(&fixture);
}

static void single_shared_view_(void) {
  SaveAsFixture fixture;
  SampleModel model;
  TimuiBorlandTextSnapshot source;
  uint64_t first_view;
  open_(&fixture, true, false);
  single_model_(&fixture, &model);
  first_view = model.views[0].state.view_id;
  keys_(&fixture, "X\033OR");
  assert(fixture.app->modal);
  keys_(&fixture, fixture.original);
  keys_(&fixture, "\r");
  assert(!fixture.app->modal && sample_model_(fixture.app, &model));
  assert(fixture.app->file_count == 1 && model.value.document_count == 1 &&
         model.value.view_count == 2 &&
         model.value.workspace.window_count == 2 &&
         model.views[0].state.view_id == first_view &&
         model.views[1].state.view_id != first_view &&
         model.views[0].state.document_id == model.views[1].state.document_id &&
         model.documents[0].buffer == fixture.app->files[0].text);
  text_bytes_(fixture.app->files[0].text, "Xalpha");
  assert(timui_borland_text_can_undo(fixture.app->files[0].text));
  keys_(&fixture, "\033[23~"); /* Undo retained history from the new view. */
  text_bytes_(fixture.app->files[0].text, "alpha");
  assert(timui_borland_text_snapshot(fixture.app->files[0].text, &source) ==
         TIMUI_BORLAND_OK);
  assert(sample_model_(fixture.app, &model));
  assert(model.views[0].state.revision == source.revision &&
         model.views[1].state.revision == source.revision);
  keys_(&fixture, "\033[13;3~");
  assert(!fixture.app->done);
  single_model_(&fixture, &model);
  assert(model.views[0].state.view_id == first_view);
  close_(&fixture);
}

static void single_bad_open_(void) {
  SaveAsFixture fixture;
  SampleModel model;
  char missing[128];
  open_(&fixture, true, false);
  single_model_(&fixture, &model);
  assert(snprintf(missing, sizeof missing, "%s", fixture.directory) > 0);
  keys_(&fixture, "\033OR");
  keys_(&fixture, missing);
  keys_(&fixture, "\r");
  assert(fixture.app->modal && !fixture.app->done &&
         sample_model_(fixture.app, &model));
  assert(fixture.app->file_count == 1 &&
         sample_source_views_(fixture.app, &model) == 1);
  text_bytes_(fixture.app->files[0].text, "alpha");
  keys_(&fixture, "\033[27u");
  assert(!fixture.app->modal);
  single_model_(&fixture, &model);
  close_(&fixture);
}

int main(void) {
  single_startup_(false, false);
  single_startup_(true, false);
  single_startup_(false, true);
  single_shared_view_();
  single_bad_open_();
  puts("sample one-window startup PASS");
  return 0;
}
