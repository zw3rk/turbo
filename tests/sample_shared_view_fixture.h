/* Explicit multi-view setup for tests of shared document ownership.
 * Normal sample startup opens one editor; these fixtures require two.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#ifndef TIMUI_BORLAND_SAMPLE_SHARED_VIEW_FIXTURE_H
#define TIMUI_BORLAND_SAMPLE_SHARED_VIEW_FIXTURE_H
static bool sample_fixture_shared_view_(SampleApp *app) {
  SampleModel model;
  TimuiRect rect = app->desktop;
  if (!sample_model_(app, &model))
    return false;
  if (model.value.view_count == 2)
    return true;
  if (model.value.view_count != 1 || !app->file_count ||
      model.value.workspace.epoch == UINT64_MAX)
    return false;
  if (rect.w > 8 && rect.h > 5) {
    rect.x += 3;
    rect.y += 2;
    rect.w -= 3;
    rect.h -= 2;
  }
  if (!sample_add_view_(
          app, &model, app->files[0].text,
          (TimuiBorlandSpan){app->files[0].title, strlen(app->files[0].title)},
          1, rect))
    return false;
  ++model.value.workspace.epoch;
  return timui_borland_workbench_editor_replace(app->workbench, &model.value) ==
         TIMUI_BORLAND_OK;
}
#endif
