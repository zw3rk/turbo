/* Application Save As owns an exact command-time snapshot. Filesystem writes
 * precede a retained model ACK; an allocation retry never repeats the write.
 * See docs/handoff/2026-10-04-turbo-menu-save-as.md.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#ifndef TIMUI_BORLAND_SAMPLE_SAVE_AS_H
#define TIMUI_BORLAND_SAMPLE_SAVE_AS_H

static bool
sample_save_as_origin_(SampleModel *model,
                       const TimuiBorlandWorkbenchActionDraft *origin) {
  size_t i, j;
  for (i = 0; i < model->value.view_count; ++i) {
    const TimuiBorlandWorkbenchEditorView *view = &model->views[i];
    if (view->state.view_id != origin->view_id ||
        view->state.generation != origin->view_generation ||
        view->state.document_id != origin->document_id ||
        view->state.document_generation != origin->document_generation)
      continue;
    if (!view->options.writable || view->options.read_only)
      return false;
    for (j = 0; j < model->value.workspace.window_count; ++j) {
      const TimuiBorlandWindowState *window = &model->windows[j];
      if (window->id == origin->window_id &&
          window->generation == origin->window_generation &&
          window->view_id == origin->view_id &&
          window->view_generation == origin->view_generation)
        return true;
    }
  }
  return false;
}
static int sample_save_as_open_(SampleApp *app, SampleModel *model,
                                const TimuiBorlandWorkbenchAction *action) {
  SampleFile *file = sample_file_(app, action->request.document_id,
                                  action->request.document_generation);
  TimuiBorlandTextSnapshot source;
  TimuiBorlandOwnedTextSnapshot *owned = NULL;
  int ok;
  if (app->modal || !file || !sample_save_as_origin_(model, &action->request) ||
      timui_borland_text_snapshot(file->text, &source) != TIMUI_BORLAND_OK)
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  if (timui_borland_text_snapshot_own(&app->context, &source, &owned) !=
      TIMUI_BORLAND_OK)
    return 0;
  ok = sample_dialog_(
      app, model, action, SAMPLE_SPAN("Save As: Enter saves / Esc cancels"),
      false, (TimuiBorlandSpan){file->path, strlen(file->path)}, false);
  if (!ok || !app->modal) {
    timui_borland_text_snapshot_release(&owned);
    return ok;
  }
  memset(&app->save_as, 0, sizeof app->save_as);
  app->save_as.snapshot = owned;
  app->save_as.origin = action->request;
  return 1;
}

static int sample_save_as_ack_(SampleApp *app) {
  SampleSaveAs *save = &app->save_as;
  SampleFile *file;
  SampleModel model;
  TimuiBorlandResult result;
  size_t i;
  if (!save->ack_pending)
    return 1;
  file = sample_file_(app, save->origin.document_id,
                      save->origin.document_generation);
  if (!file || !save->snapshot ||
      save->origin.workbench_id != app->workbench_id ||
      save->origin.workbench_generation != app->workbench_generation)
    goto failed;
  if (!save->model_acked) {
    if (!sample_model_(app, &model))
      goto retry;
    if (model.value.workspace.barrier.status !=
            TIMUI_BORLAND_BARRIER_UNRESOLVED ||
        model.value.workspace.barrier.id != save->barrier_id ||
        model.value.workspace.barrier.event_id != save->event_id ||
        model.value.workspace.epoch == UINT64_MAX)
      goto failed;
    sample_remove_modal_(app, &model);
    for (i = 0; i < model.value.view_count; ++i)
      if (model.views[i].state.document_id == file->id &&
          model.views[i].state.document_generation == file->generation)
        model.views[i].title =
            (TimuiBorlandSpan){save->title, strlen(save->title)};
    ++model.value.workspace.epoch;
    result = timui_borland_workbench_editor_barrier_ack(
        app->workbench, save->barrier_id, save->event_id, true,
        model.value.workspace.epoch, &model.value);
    if (result == TIMUI_BORLAND_OUT_OF_MEMORY || result == TIMUI_BORLAND_BUSY)
      goto retry;
    if (result != TIMUI_BORLAND_OK)
      goto failed;
    save->model_acked = true;
  }
  if (!save->save_completed) {
    if (timui_borland_text_save_complete(file->text, save->snapshot,
                                         save->request_id,
                                         true) != TIMUI_BORLAND_OK ||
        file->save_serial == UINT64_MAX)
      goto failed;
    memcpy(file->path, save->path, strlen(save->path) + 1u);
    memcpy(file->title, save->title, strlen(save->title) + 1u);
    ++file->save_serial;
    ++app->demo.save;
    save->save_completed = true;
  }
  if (!sample_refresh_files_(app))
    goto retry;
  (void)timui_borland_text_destroy(&app->path_document);
  app->path_id = 0;
  app->modal = false;
  timui_borland_text_snapshot_release(&save->snapshot);
  memset(save, 0, sizeof *save);
  sample_message_(app, "Saved As exact requested snapshot", false);
  return 1;
retry:
  sample_message_(app,
                  save->save_completed
                      ? "Save As saved; file list refresh retry pending"
                      : "Save As wrote bytes; acknowledgement retry pending",
                  false);
  app->retry = true;
  return 0;
failed:
  sample_message_(app, "Save As write completed; model settlement refused",
                  true);
  app->failed = app->done = true;
  return 0;
}

static int sample_save_as_submit_(SampleApp *app, SampleModel *model,
                                  const TimuiBorlandWorkbenchAction *action) {
  SampleSaveAs *save = &app->save_as;
  SampleFile *file = sample_file_(app, save->origin.document_id,
                                  save->origin.document_generation);
  TimuiBorlandTextSnapshot prompt, source, pinned;
  TurboCSaveSnapshot snapshot;
  TurboCSaveReceipt receipt;
  TurboCResult result;
  char path[TURBO_C_PATH_BYTES + 1u];
  size_t i;
  const char *message = "Save As refused: stale or read-only source";
  if (!app->modal || !app->path_document || !save->snapshot || !file ||
      !sample_save_as_origin_(model, &save->origin) ||
      timui_borland_text_snapshot(file->text, &source) != TIMUI_BORLAND_OK ||
      timui_borland_text_owned_snapshot(save->snapshot, &pinned) !=
          TIMUI_BORLAND_OK ||
      source.revision != pinned.revision || source.state_id != pinned.state_id)
    goto refused;
  message = "Save As refused: enter a nonempty single-line path";
  if (timui_borland_text_snapshot(app->path_document, &prompt) !=
          TIMUI_BORLAND_OK ||
      !prompt.length || prompt.length > TURBO_C_PATH_BYTES)
    goto refused;
  for (i = 0; i < prompt.length; ++i)
    if ((unsigned char)prompt.bytes.ptr[i] < 32u ||
        (unsigned char)prompt.bytes.ptr[i] == 127u)
      goto refused;
  memcpy(path, prompt.bytes.ptr, prompt.length);
  path[prompt.length] = 0;
  message = "Save As refused: path belongs to another opened buffer";
  for (i = 0; i < app->file_count; ++i)
    if (&app->files[i] != file && !strcmp(app->files[i].path, path))
      goto refused;
  message = "Save As refused: save identity or serial limit";
  if (file->save_serial == UINT64_MAX ||
      timui_borland_text_save_begin(file->text, save->snapshot,
                                    action->request.request_id) !=
          TIMUI_BORLAND_OK)
    goto refused;
  snapshot = (TurboCSaveSnapshot){
      pinned.bytes.ptr,  pinned.length,   pinned.document_id,
      pinned.generation, pinned.revision, action->request.request_id};
  memset(&receipt, 0, sizeof receipt);
  result = turbo_c_save_snapshot(path, &snapshot, &receipt);
  if (result != TURBO_C_OK) {
    if (timui_borland_text_save_complete(file->text, save->snapshot,
                                         action->request.request_id,
                                         false) != TIMUI_BORLAND_OK)
      return 0;
    message = "Save As failed: path or I/O refusal; original path retained";
    goto refused;
  }
  if (receipt.document_id != pinned.document_id ||
      receipt.generation != pinned.generation ||
      receipt.revision != pinned.revision ||
      receipt.request_id != action->request.request_id)
    return 0;
  memcpy(save->path, path, prompt.length + 1u);
  sample_title_(path, save->title, sizeof save->title);
  save->request_id = action->request.request_id;
  save->barrier_id = model->value.workspace.barrier.id;
  save->event_id = action->request.event_id;
  save->ack_pending = true;
  (void)sample_save_as_ack_(app);
  return !app->failed;
refused:
  sample_message_(app, message, false);
  return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
}
#endif
