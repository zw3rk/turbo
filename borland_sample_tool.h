/* App-owned compiler document/window. Only public stock text and Workbench
 * APIs are used; closing this read-only view does not cancel the compiler.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#ifndef TIMUI_BORLAND_SAMPLE_TOOL_H
#define TIMUI_BORLAND_SAMPLE_TOOL_H

static int sample_tool_title_(SampleApp *app, char *title, size_t capacity) {
  char exit_status[32] = "";
  const char *state =
      !app->compile_finished && app->job.state == TURBO_C_JOB_STOPPING
          ? "stopping"
      : !app->compile_finished                        ? "running"
      : app->compile_outcome == TURBO_C_JOB_CANCELLED ? "cancelled"
      : app->compile_outcome == TURBO_C_JOB_TIMED_OUT ? "timeout"
      : app->compile_outcome == TURBO_C_JOB_IO_FAILED ? "I/O failure"
                                                      : "finished";
  int length;
  if (app->compile_finished && app->compile_outcome != TURBO_C_JOB_IO_FAILED)
    (void)snprintf(exit_status, sizeof exit_status, " (exit %d)",
                   app->compile_exit);
  length = snprintf(title, capacity, "compiler: %s%s%s%s", state,
                    sample_compile_stale_(app) ? " / stale" : "",
                    app->tool_truncated ? " / truncated" : "", exit_status);
  return length >= 0 && (size_t)length < capacity;
}

static int sample_tool_buffer_(SampleApp *app, uint64_t *id,
                               TimuiBorlandTextBuffer **out) {
  TimuiBorlandTextOptions options;
  *id = sample_id_(app);
  if (!*id)
    return 0;
  options = TIMUI_BORLAND_TEXT_OPTIONS_INIT(*id, 1);
  options.max_bytes = sizeof app->tool_text - 1u;
  options.max_lines = sizeof app->tool_text;
  options.max_history_bytes = options.max_history_units = 0;
  return timui_borland_text_create(
             &app->context, &options,
             (TimuiBorlandSpan){app->tool_text, app->tool_len},
             out) == TIMUI_BORLAND_OK;
}

/* No model swap while a published proposal, paste, gesture or external
 * barrier owns the current model. The next safe application frame retries. */
static int sample_tool_deferred_(SampleApp *app) {
  TimuiBorlandWorkbenchModel model;
  if (app->proposal || app->paste_receipt.paste_id || app->search.request ||
      app->search.ack_pending || app->save_as.ack_pending)
    return 1;
  if (timui_borland_workbench_snapshot(app->workbench, &model) !=
      TIMUI_BORLAND_OK)
    return -1;
  return model.workspace.modal_scope || model.workspace.popup_scope ||
         model.paste.active || model.paste.draining ||
         model.workspace.barrier.status == TIMUI_BORLAND_BARRIER_UNRESOLVED ||
         (model.workspace.capture.kind != TIMUI_BORLAND_GESTURE_NONE &&
          model.workspace.capture.kind != TIMUI_BORLAND_GESTURE_CANCELLED);
}

static int sample_tool_sync_(SampleApp *app) {
  SampleModel model;
  TimuiBorlandTextSnapshot old_source, new_source;
  TimuiBorlandTextBuffer *candidate = NULL, *old;
  TimuiBorlandEditorState state;
  char title[sizeof app->tool_title];
  uint64_t id = app->tool_id;
  size_t view, document, title_len;
  bool changed;
  int deferred;
  if (!app->tool_visible)
    return 1;
  deferred = sample_tool_deferred_(app);
  if (deferred)
    return deferred > 0;
  if (!app->tool_document || !sample_model_(app, &model) ||
      !sample_tool_title_(app, title, sizeof title) ||
      timui_borland_text_snapshot(app->tool_document, &old_source) !=
          TIMUI_BORLAND_OK)
    return 0;
  for (view = 0; view < model.value.view_count; ++view)
    if (model.views[view].state.document_id == app->tool_id)
      break;
  for (document = 0; document < model.value.document_count; ++document)
    if (model.documents[document].id == app->tool_id)
      break;
  if (view == model.value.view_count || document == model.value.document_count)
    return 0;
  changed = old_source.length != app->tool_len ||
            memcmp(old_source.bytes.ptr, app->tool_text, app->tool_len) != 0;
  title_len = strlen(title);
  if (!changed && model.views[view].title.len == title_len &&
      memcmp(model.views[view].title.ptr, title, title_len) == 0)
    return 1;
  if (model.views[view].epoch == UINT64_MAX)
    return 0;
  if (changed) {
    if (!sample_tool_buffer_(app, &id, &candidate) ||
        timui_borland_text_snapshot(candidate, &new_source) != TIMUI_BORLAND_OK)
      goto refused;
    state = model.views[view].state;
    state.document_id = id;
    state.document_generation = new_source.generation;
    state.revision = new_source.revision;
    state.preferred_valid = false;
    if (timui_borland_editor_reveal(&app->context, &new_source, &state,
                                    &model.views[view].options,
                                    &state) != TIMUI_BORLAND_OK)
      goto refused;
    model.views[view].state = state;
    model.documents[document] =
        (TimuiBorlandWorkbenchDocument){id, 1, candidate};
  }
  ++model.views[view].epoch;
  model.views[view].title = (TimuiBorlandSpan){title, title_len};
  /* replace copies title/state before invalidating current model borrows.
   * A refused replacement preserves the old model and its buffer owner. */
  if (timui_borland_workbench_editor_replace(app->workbench, &model.value) !=
      TIMUI_BORLAND_OK)
    goto refused;
  memcpy(app->tool_title, title, title_len + 1u);
  if (changed) {
    old = app->tool_document;
    app->tool_document = candidate;
    app->tool_id = id;
    candidate = NULL;
    if (timui_borland_text_destroy(&old) != TIMUI_BORLAND_OK)
      return 0;
  }
  timui_request_redraw(app->ui);
  return 1;
refused:
  (void)timui_borland_text_destroy(&candidate);
  return 0;
}

static int sample_tool_open_(SampleApp *app) {
  SampleModel model;
  TimuiBorlandTextBuffer *candidate = NULL;
  char title[sizeof app->tool_title];
  uint64_t id, active;
  TimuiRect bounds = sample_window_area_(app);
  size_t view;
  if (app->tool_visible) {
    if (sample_model_(app, &model)) {
      size_t tool_view = SIZE_MAX, tool_win = SIZE_MAX, w;
      uint64_t active = model.value.workspace.active_window;
      for (view = 0; view < model.value.view_count; ++view) {
        if (model.views[view].state.view_id == model.value.workspace.focus &&
            model.views[view].state.document_id != app->tool_id) {
          app->tool_restore_window = model.value.workspace.active_window;
        }
        if (model.views[view].state.document_id == app->tool_id)
          tool_view = view;
      }
      if (app->run_supported && tool_view != SIZE_MAX &&
          model.value.workspace.window_count > 1u) {
        uint64_t tool_view_id = model.views[tool_view].state.view_id;
        for (w = 0; w < model.value.workspace.window_count; ++w) {
          if (model.windows[w].view_id == tool_view_id) {
            tool_win = w;
            break;
          }
        }
        if (tool_win != SIZE_MAX &&
            tool_win < model.value.workspace.window_count - 1u) {
          TimuiBorlandWindowState tw = model.windows[tool_win];
          for (w = tool_win; w < model.value.workspace.window_count - 1u; ++w)
            model.windows[w] = model.windows[w + 1u];
          model.windows[model.value.workspace.window_count - 1u] = tw;
          sample_active_(&model, active);
          ++model.value.workspace.epoch;
          (void)timui_borland_workbench_editor_replace(app->workbench,
                                                       &model.value);
        }
      }
    }
    return sample_tool_sync_(app);
  }
  if (app->tool_document || !sample_model_(app, &model) ||
      model.value.document_count >= SAMPLE_FILES + 2u ||
      model.value.workspace.epoch == UINT64_MAX ||
      !sample_tool_title_(app, title, sizeof title) ||
      !sample_tool_buffer_(app, &id, &candidate))
    return 0;
  active = model.value.workspace.active_window;
  if (bounds.h > 8) {
    bounds.y += bounds.h - 8;
    bounds.h = 8;
  }
  model.documents[model.value.document_count++] =
      (TimuiBorlandWorkbenchDocument){id, 1, candidate};
  view = model.value.view_count;
  if (!sample_add_view_(app, &model, candidate,
                        (TimuiBorlandSpan){title, strlen(title)}, 1, bounds))
    goto refused;
  model.views[view].options.read_only = true;
  model.views[view].options.writable = false;
  model.views[view].options.gutter = false;
  /* Keep Compile/Run and editing routed to the selected source. The compiler
   * is visible and can be focused with its normal title/content/F6 controls. */
  sample_active_(&model, active);
  ++model.value.workspace.epoch;
  if (timui_borland_workbench_editor_replace(app->workbench, &model.value) !=
      TIMUI_BORLAND_OK)
    goto refused;
  memcpy(app->tool_title, title, strlen(title) + 1u);
  app->tool_document = candidate;
  app->tool_id = id;
  app->tool_restore_window = active;
  app->tool_visible = true;
  timui_request_redraw(app->ui);
  return 1;
refused:
  (void)timui_borland_text_destroy(&candidate);
  return 0;
}

static int sample_tool_close_(SampleApp *app, SampleModel *model,
                              const TimuiBorlandWorkbenchAction *action) {
  if (!app->tool_visible || !app->tool_document ||
      action->request.document_id != app->tool_id ||
      action->request.document_generation != 1)
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  for (size_t i = model->value.view_count; i > 0; --i)
    if (model->views[i - 1u].state.document_id == app->tool_id)
      sample_remove_view_(model, model->views[i - 1u].state.view_id);
  sample_remove_document_(model, app->tool_id);
  sample_active_(model, app->tool_restore_window);
  if (!model->value.workspace.active_window &&
      model->value.workspace.window_count)
    sample_active_(model,
                   model->windows[model->value.workspace.window_count - 1u].id);
  if (sample_ack_(app, model, action, true) != TIMUI_BORLAND_OK)
    return 0;
  /* Job PID/pipe/state and captured output remain owned by the application. */
  app->tool_visible = false;
  app->tool_id = app->tool_restore_window = 0;
  app->tool_title[0] = 0;
  if (!app->error[0])
    app->status[0] = 0;
  if (timui_borland_text_destroy(&app->tool_document) != TIMUI_BORLAND_OK)
    return 0;
  if (!model->value.workspace.window_count)
    app->done = true;
  return 1;
}

#endif
