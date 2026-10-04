/* The interactive one-window default must not remove the scripted demo's
 * explicit shared-view workload. Startup construction uses controlled args;
 * the fixture's public frame setup uses a coherent virtual clock, no sleeps.
 * Issue: docs/handoff/2026-10-04-turbo-desktop-followup.md.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#define main demo_views_save_as_controls_main_
#include "test_sample_save_as.c"
#undef main

static void demo_startup_(bool turbo, bool read_only, bool demo) {
  SaveAsFixture fixture;
  SampleApp *app;
  SampleModel model;
  TimuiRect second;
  open_(&fixture, turbo, read_only);
  app = fixture.app;
  assert(sample_model_(app, &model) && model.value.view_count == 1);
  /* Retain only transport/context/style from the fixture. Reconstruct the
   * production startup with explicit mode args and no outstanding input. */
  timui_borland_workbench_destroy(&app->workbench);
  assert(timui_borland_text_destroy(&app->files[0].text) == TIMUI_BORLAND_OK);
  app->file_count = 0;
  app->args.demo = demo;
  app->args.frames = demo ? 0 : 2;
  assert(sample_create_(app, app->desktop));
  assert(sample_model_(app, &model));
  assert(app->file_count == 1 && model.value.document_count == 1 &&
         model.value.view_count == (demo ? 2u : 1u) &&
         model.value.workspace.window_count == (demo ? 2u : 1u));
  assert(model.views[0].options.read_only == read_only);
  if (demo) {
    second = app->desktop;
    second.x += 3;
    second.y += 2;
    second.w -= 3;
    second.h -= 2;
    assert(model.views[0].state.document_id ==
               model.views[1].state.document_id &&
           model.views[0].state.view_id != model.views[1].state.view_id &&
           model.windows[1].rect.x == second.x &&
           model.windows[1].rect.y == second.y &&
           model.windows[1].rect.w == second.w &&
           model.windows[1].rect.h == second.h);
  }
  text_bytes_(app->files[0].text, "alpha");
  close_(&fixture);
}

int main(void) {
  demo_startup_(false, false, true);
  demo_startup_(true, false, true);
  demo_startup_(false, true, true);
  demo_startup_(true, false, false);
  puts("sample explicit demo views PASS");
  return 0;
}
