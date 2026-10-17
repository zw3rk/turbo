/* App-owned file, lifecycle and compiler effects after accepted model update.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#ifndef TIMUI_BORLAND_SAMPLE_EFFECTS_H
#define TIMUI_BORLAND_SAMPLE_EFFECTS_H
static void sample_remove_view_(SampleModel *model, uint64_t view) {
  size_t i;
  for (i = 0; i < model->value.view_count; ++i)
    if (model->views[i].state.view_id == view) {
      memmove(model->views + i, model->views + i + 1u,
              (model->value.view_count - i - 1u) * sizeof *model->views);
      --model->value.view_count;
      break;
    }
  for (i = 0; i < model->value.workspace.window_count; ++i)
    if (model->windows[i].view_id == view) {
      memmove(model->windows + i, model->windows + i + 1u,
              (model->value.workspace.window_count - i - 1u) *
                  sizeof *model->windows);
      --model->value.workspace.window_count;
      break;
    }
}
static void sample_remove_document_(SampleModel *model, uint64_t id) {
  size_t i;
  for (i = 0; i < model->value.document_count; ++i)
    if (model->documents[i].id == id) {
      memmove(model->documents + i, model->documents + i + 1u,
              (model->value.document_count - i - 1u) *
                  sizeof *model->documents);
      --model->value.document_count;
      break;
    }
}
static int sample_remove_modal_(SampleApp *app, SampleModel *model) {
  size_t i;
  for (i = model->value.view_count; i > 0; --i)
    if (model->views[i - 1u].state.document_id == app->path_id)
      sample_remove_view_(model, model->views[i - 1u].state.view_id);
  sample_remove_document_(model, app->path_id);
  model->value.scope_count = 1;
  model->value.workspace.modal_scope = 0;
  sample_active_(model, app->restore_window);
  if (!model->value.workspace.active_window &&
      model->value.workspace.window_count)
    sample_active_(model,
                   model->windows[model->value.workspace.window_count - 1u].id);
  return 1;
}
static int sample_confirm_(SampleApp *app, SampleFile *file, int kind) {
  TimuiBorlandTextSnapshot source;
  if (!timui_borland_text_dirty(file->text))
    return 1;
  if (timui_borland_text_snapshot(file->text, &source) != TIMUI_BORLAND_OK)
    return 0;
  if (app->confirm_kind == kind && app->confirm_document == file->id &&
      app->confirm_generation == file->generation &&
      app->confirm_state == source.state_id &&
      app->confirm_save == file->save_serial) {
    app->confirm_kind = 0;
    return 1;
  }
  app->confirm_kind = kind;
  app->confirm_document = file->id;
  app->confirm_generation = file->generation;
  app->confirm_state = source.state_id;
  app->confirm_save = file->save_serial;
  sample_message_(
      app, "Unsaved changes: F2 saves; repeat this command to discard", false);
  return 0;
}
static int sample_confirm_quit_(SampleApp *app) {
  SampleConfirmation current[SAMPLE_FILES];
  size_t i;
  bool dirty = false, same = app->quit_count == app->file_count;
  for (i = 0; i < app->file_count; ++i) {
    TimuiBorlandTextSnapshot source;
    SampleFile *file = &app->files[i];
    if (timui_borland_text_snapshot(file->text, &source) != TIMUI_BORLAND_OK)
      return 0;
    current[i] = (SampleConfirmation){
        file->id, file->generation, source.state_id, file->save_serial,
        timui_borland_text_dirty(file->text) != 0};
    dirty = dirty || current[i].dirty;
    if (same) {
      const SampleConfirmation *old = &app->quit_confirmation[i];
      same = old->id == current[i].id &&
             old->generation == current[i].generation &&
             old->state_id == current[i].state_id &&
             old->save_serial == current[i].save_serial &&
             old->dirty == current[i].dirty;
    }
  }
  if (!dirty || same) {
    app->quit_count = 0;
    return 1;
  }
  memcpy(app->quit_confirmation, current, app->file_count * sizeof *current);
  app->quit_count = app->file_count;
  sample_message_(app, "Unsaved changes: F2 saves; repeat Quit to discard all",
                  false);
  return 0;
}
static int sample_dialog_(SampleApp *app, SampleModel *model,
                          const TimuiBorlandWorkbenchAction *action,
                          TimuiBorlandSpan title, bool replace,
                          TimuiBorlandSpan initial, bool read_only) {
  TimuiBorlandTextOptions options;
  TimuiRect rect = app->run_supported ? app->desktop : sample_window_area_(app);
  TimuiBorlandTextBuffer *path = NULL;
  uint64_t id = sample_id_(app);
  size_t reused = app->modal && replace ? 1u : 0u;
  if ((app->modal && !replace) ||
      model->value.view_count >= SAMPLE_VIEWS + 2u + reused ||
      model->value.workspace.window_count >= SAMPLE_VIEWS + 2u + reused ||
      model->value.document_count >= SAMPLE_FILES + 2u + reused || !id ||
      app->dialog_generation == UINT64_MAX)
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  options = sample_text_options_(id, 1);
  options.max_bytes = TURBO_C_PATH_BYTES;
  options.max_lines = read_only ? 64 : 16;
  options.max_history_bytes = 512u * 1024u;
  if (timui_borland_text_create(&app->context, &options, initial, &path) !=
      TIMUI_BORLAND_OK)
    return 0;
  bool card = action->request.command_id == SAMPLE_SAVE_AS ||
              action->request.command_id == SAMPLE_OPEN ||
              action->request.command_id == SAMPLE_ABOUT ||
              action->request.command_id == SAMPLE_ASK_ED ||
              action->request.command_id == SAMPLE_CONFIGURE_ED ||
              action->request.command_id == SAMPLE_OUTLINE ||
              action->request.kind == TIMUI_BORLAND_WORKBENCH_SEARCH || replace;
  int target_w = action->request.command_id == SAMPLE_ABOUT          ? 56
                 : action->request.command_id == SAMPLE_CONFIGURE_ED ? 66
                 : action->request.command_id == SAMPLE_OUTLINE      ? 64
                 : read_only                                         ? 72
                                                                     : 60;
  int target_h = action->request.command_id == SAMPLE_ABOUT          ? 11
                 : action->request.command_id == SAMPLE_CONFIGURE_ED ? 12
                 : action->request.command_id == SAMPLE_OUTLINE      ? 14
                 : read_only                                         ? 18
                 : card                                              ? 7
                                                                     : 5;
  if (rect.w <= target_w && rect.w > 8) {
    rect.x += 2;
    rect.w -= 4;
  }
  if (rect.w > target_w) {
    rect.x += (rect.w - target_w) / 2;
    rect.w = target_w;
  }
  if (rect.h > target_h) {
    rect.y += (rect.h - target_h) / 2;
    rect.h = target_h;
  }
  if (replace)
    sample_remove_modal_(app, model);
  model->documents[model->value.document_count++] =
      (TimuiBorlandWorkbenchDocument){id, 1, path};
  if (!replace)
    app->restore_window = model->value.workspace.active_window;
  if (!sample_add_view_(app, model, path, title, 2, rect)) {
    (void)timui_borland_text_destroy(&path);
    return 0;
  }
  model->views[model->value.view_count - 1u].options.gutter = false;
  /* Save As and Open are Light Gray cards with OK and Cancel buttons: a close
   * box and a title, no zoom, resize or scrollbars. Search and Help keep the
   * blue window. Selected per command, not per scope. */
  if (card)
    model->views[model->value.view_count - 1u].frame_flags =
        TIMUI_BORLAND_FRAME_CLOSE | TIMUI_BORLAND_FRAME_CARD;
  if (action->request.command_id == SAMPLE_SAVE_AS) {
    model->views[model->value.view_count - 1u].state.anchor = 0;
    model->views[model->value.view_count - 1u].state.cursor = initial.len;
  }
  if (read_only) {
    model->views[model->value.view_count - 1u].options.read_only = true;
    model->views[model->value.view_count - 1u].options.writable = false;
  }
  /* Query and replacement are phases of one live modal scope. Only a newly
   * opened dialog creates a new scope lifetime; its document/view may change.
   */
  if (!replace)
    ++app->dialog_generation;
  model->scopes[1] = (TimuiBorlandScope){
      2,    app->dialog_generation, 1, model->value.workspace.focus, 0, true,
      false};
  model->value.scope_count = 2;
  model->value.workspace.modal_scope = 2;
  if (sample_ack_(app, model, action, true) != TIMUI_BORLAND_OK) {
    (void)timui_borland_text_destroy(&path);
    return 0;
  }
  if (replace)
    (void)timui_borland_text_destroy(&app->path_document);
  app->path_document = path;
  app->path_id = id;
  app->modal = true;
  return 1;
}
/* Compiler and modal views use reserved slots, outside the source budget. */
static size_t sample_source_views_(SampleApp *app, const SampleModel *model) {
  size_t count = 0, i;
  for (i = 0; i < model->value.view_count; ++i)
    if (sample_file_(app, model->views[i].state.document_id,
                     model->views[i].state.document_generation))
      ++count;
  return count;
}
static int sample_open_dialog_(SampleApp *app, SampleModel *model,
                               const TimuiBorlandWorkbenchAction *action) {
  if (app->file_count >= SAMPLE_FILES)
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  return sample_dialog_(app, model, action,
                        SAMPLE_SPAN("Open file: Enter accepts / Esc cancels"),
                        false, (TimuiBorlandSpan){NULL, 0}, false);
}
static int sample_accept_path_(SampleApp *app, SampleModel *model,
                               const TimuiBorlandWorkbenchAction *action) {
  TimuiBorlandTextSnapshot path;
  SampleFile candidate, *existing = NULL;
  size_t i;
  if (!app->modal || !app->path_document ||
      sample_source_views_(app, model) >= SAMPLE_VIEWS ||
      timui_borland_text_snapshot(app->path_document, &path) !=
          TIMUI_BORLAND_OK ||
      !path.length || path.length > TURBO_C_PATH_BYTES)
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  for (i = 0; i < path.length; ++i)
    if ((unsigned char)path.bytes.ptr[i] < 0x20u ||
        (unsigned char)path.bytes.ptr[i] == 0x7fu)
      return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  memset(&candidate, 0, sizeof candidate);
  memcpy(candidate.path, path.bytes.ptr, path.length);
  candidate.path[path.length] = 0;
  for (i = 0; i < app->file_count; ++i)
    if (!strcmp(app->files[i].path, candidate.path))
      existing = &app->files[i];
  if (existing)
    candidate = *existing;
  else {
    candidate.id = sample_id_(app);
    candidate.generation = 1;
    if (!candidate.id ||
        !sample_load_(app, candidate.path, candidate.id, 1, &candidate.text))
      return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
    sample_title_(candidate.path, candidate.title, sizeof candidate.title);
  }
  sample_remove_modal_(app, model);
  if (!existing)
    model->documents[model->value.document_count++] =
        (TimuiBorlandWorkbenchDocument){candidate.id, 1, candidate.text};
  if (!sample_add_view_(
          app, model, candidate.text,
          (TimuiBorlandSpan){candidate.title, strlen(candidate.title)}, 1,
          sample_canvas_(app)) ||
      sample_ack_(app, model, action, true) != TIMUI_BORLAND_OK) {
    if (!existing)
      (void)timui_borland_text_destroy(&candidate.text);
    return 0;
  }
  if (!existing)
    app->files[app->file_count++] = candidate;
  (void)timui_borland_text_destroy(&app->path_document);
  app->modal = false;
  app->path_id = 0;
  sample_message_(app, "Opened file", false);
  return sample_refresh_files_(app);
}
/* Owned sidebar requests reach filesystem policy only after model acceptance.
 * Reuse an opened buffer; creating another view preserves its bytes/history. */
static int sample_open_list_(SampleApp *app, SampleModel *model,
                             const TimuiBorlandWorkbenchAction *action) {
  SampleFile candidate, *existing = NULL;
  TimuiBorlandSpan path = action->request.bytes;
  size_t i;
  if (app->modal || !path.ptr || !path.len || path.len > TURBO_C_PATH_BYTES ||
      memchr(path.ptr, 0, path.len) ||
      sample_source_views_(app, model) >= SAMPLE_VIEWS)
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  memset(&candidate, 0, sizeof candidate);
  memcpy(candidate.path, path.ptr, path.len);
  candidate.path[path.len] = 0;
  if (!turbo_c_path_valid_(candidate.path))
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  for (i = 0; i < app->file_count; ++i)
    if (!strcmp(app->files[i].path, candidate.path))
      existing = &app->files[i];
  if (existing)
    candidate = *existing;
  else {
    if (app->file_count >= SAMPLE_FILES)
      return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
    candidate.id = sample_id_(app);
    candidate.generation = 1;
    if (!candidate.id ||
        !sample_load_(app, candidate.path, candidate.id, 1, &candidate.text))
      return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
    sample_title_(candidate.path, candidate.title, sizeof candidate.title);
    model->documents[model->value.document_count++] =
        (TimuiBorlandWorkbenchDocument){candidate.id, 1, candidate.text};
  }
  model->value.sidebar.focused = false;
  if (!sample_add_view_(
          app, model, candidate.text,
          (TimuiBorlandSpan){candidate.title, strlen(candidate.title)}, 1,
          sample_canvas_(app)) ||
      sample_ack_(app, model, action, true) != TIMUI_BORLAND_OK) {
    if (!existing)
      (void)timui_borland_text_destroy(&candidate.text);
    return 0;
  }
  if (!existing)
    app->files[app->file_count++] = candidate;
  sample_message_(app, "Opened sidebar file", false);
  return sample_refresh_files_(app);
}
static int sample_reopen_(SampleApp *app, SampleModel *model,
                          const TimuiBorlandWorkbenchAction *action) {
  SampleFile *file = sample_file_(app, action->request.document_id,
                                  action->request.document_generation);
  TimuiBorlandTextBuffer *replacement = NULL, *old;
  TimuiBorlandTextSnapshot source;
  size_t i;
  if (!file || !sample_confirm_(app, file, SAMPLE_REOPEN))
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  if (file->generation == UINT64_MAX ||
      !sample_load_(app, file->path, file->id, file->generation + 1u,
                    &replacement))
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  if (timui_borland_text_snapshot(replacement, &source) != TIMUI_BORLAND_OK)
    goto failed;
  for (i = 0; i < model->value.document_count; ++i)
    if (model->documents[i].id == file->id) {
      model->documents[i].generation = source.generation;
      model->documents[i].buffer = replacement;
    }
  for (i = 0; i < model->value.view_count; ++i)
    if (model->views[i].state.document_id == file->id) {
      TimuiBorlandEditorState state = model->views[i].state;
      if (state.generation == UINT64_MAX ||
          model->views[i].epoch == UINT64_MAX ||
          timui_borland_editor_state_init(
              &app->context, &source, state.view_id, state.generation + 1u,
              &model->views[i].state) != TIMUI_BORLAND_OK)
        goto failed;
      ++model->views[i].epoch;
    }
  for (i = 0; i < model->value.workspace.window_count; ++i) {
    size_t j;
    for (j = 0; j < model->value.view_count; ++j)
      if (model->windows[i].view_id == model->views[j].state.view_id) {
        model->windows[i].view_generation = model->views[j].state.generation;
        model->windows[i].focus_generation = model->views[j].state.generation;
      }
  }
  sample_active_(model, model->value.workspace.active_window);
  if (sample_ack_(app, model, action, true) != TIMUI_BORLAND_OK)
    goto failed;
  old = file->text;
  file->text = replacement;
  file->generation = source.generation;
  file->save_serial = 0;
  (void)timui_borland_text_destroy(&old);
  ++app->demo.reopen;
  sample_message_(app, "Reopened saved bytes", false);
  return 1;
failed:
  (void)timui_borland_text_destroy(&replacement);
  return 0;
}
static int sample_close_(SampleApp *app, SampleModel *model,
                         const TimuiBorlandWorkbenchAction *action) {
  SampleFile *file = sample_file_(app, action->request.document_id,
                                  action->request.document_generation);
  size_t i, references = 0, before = model->value.view_count;
  bool found = false;
  if (app->modal && action->request.document_id == app->path_id) {
    sample_remove_modal_(app, model);
    if (sample_ack_(app, model, action, true) != TIMUI_BORLAND_OK)
      return 0;
    (void)timui_borland_text_destroy(&app->path_document);
    app->modal = false;
    app->help_visible = false;
    app->about_visible = false;
    app->ed_prompt_visible = false;
    app->ed_config_visible = false;
    app->outline_visible = false;
    app->complete_visible = false;
    app->path_id = 0;
    timui_borland_text_snapshot_release(&app->save_as.snapshot);
    memset(&app->save_as, 0, sizeof app->save_as);
    if (!app->error[0])
      app->status[0] = 0;
    return 1;
  }
  if (!file)
    return 0;
  for (i = 0; i < model->value.view_count; ++i)
    if (model->views[i].state.document_id == file->id) {
      ++references;
      if (model->views[i].state.view_id == action->request.view_id &&
          model->views[i].state.generation == action->request.view_generation)
        found = true;
    }
  if (!found)
    return 0;
  if (references == 1u &&
      !sample_confirm_(app, file, TIMUI_BORLAND_COMMAND_CLOSE))
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  sample_remove_view_(model, action->request.view_id);
  if (model->value.view_count + 1u != before)
    return 0;
  if (references == 1u)
    sample_remove_document_(model, file->id);
  sample_active_(
      model, model->value.workspace.window_count
                 ? model->windows[model->value.workspace.window_count - 1u].id
                 : 0);
  if (sample_ack_(app, model, action, true) != TIMUI_BORLAND_OK)
    return 0;
  if (references == 1u) {
    i = (size_t)(file - app->files);
    (void)timui_borland_text_destroy(&file->text);
    memmove(app->files + i, app->files + i + 1u,
            (app->file_count - i - 1u) * sizeof *app->files);
    --app->file_count;
  }
  ++app->demo.close;
  if (!model->value.workspace.window_count)
    app->done = true;
  return sample_refresh_files_(app);
}
static int sample_compile_stale_(SampleApp *app) {
  SampleFile *file;
  TimuiBorlandTextSnapshot source;
  if (!app->compile_tag.valid)
    return 0;
  file = sample_file_(app, app->compile_tag.id, app->compile_tag.generation);
  return !file ||
         timui_borland_text_snapshot(file->text, &source) != TIMUI_BORLAND_OK ||
         source.state_id != app->compile_tag.state_id ||
         source.revision != app->compile_tag.revision ||
         file->save_serial != app->compile_tag.save_serial;
}
static void sample_run_artifact_remove_(SampleApp *app) {
  if (app->run_executable[0])
    (void)unlink(app->run_executable);
  if (app->run_directory[0])
    turbo_c_remove_tree_(app->run_directory, 0u);
  app->run_executable[0] = app->run_directory[0] = 0;
}
static int sample_run_artifact_(SampleApp *app) {
  int length;
  sample_run_artifact_remove_(app);
  memcpy(app->run_directory, "/tmp/timui-run-XXXXXX",
         sizeof "/tmp/timui-run-XXXXXX");
  if (!mkdtemp(app->run_directory)) {
    app->run_directory[0] = 0;
    return 0;
  }
  length = snprintf(app->run_executable, sizeof app->run_executable,
                    "%s/program", app->run_directory);
  if (length < 0 || (size_t)length >= sizeof app->run_executable) {
    sample_run_artifact_remove_(app);
    return 0;
  }
  return 1;
}
#include "borland_sample_tool.h"
static int sample_save_(SampleApp *app,
                        const TimuiBorlandWorkbenchAction *action) {
  SampleFile *file = sample_file_(app, action->request.document_id,
                                  action->request.document_generation);
  TimuiBorlandTextSnapshot source;
  TurboCSaveSnapshot snapshot;
  TurboCSaveReceipt receipt;
  TurboCResult result;
  if (!file || !action->save_snapshot ||
      timui_borland_text_owned_snapshot(action->save_snapshot, &source) !=
          TIMUI_BORLAND_OK ||
      timui_borland_text_save_begin(file->text, action->save_snapshot,
                                    action->request.request_id) !=
          TIMUI_BORLAND_OK)
    return 0;
  snapshot = (TurboCSaveSnapshot){
      source.bytes.ptr,  source.length,   source.document_id,
      source.generation, source.revision, action->request.request_id};
  memset(&receipt, 0, sizeof receipt);
  result = turbo_c_save_snapshot(file->path, &snapshot, &receipt);
  if (timui_borland_text_save_complete(
          file->text, action->save_snapshot, action->request.request_id,
          result == TURBO_C_OK) != TIMUI_BORLAND_OK)
    return 0;
  if (result != TURBO_C_OK) {
    char message[128];
    (void)snprintf(message, sizeof message,
                   "Save failed (dirty=%d): path or I/O refusal",
                   timui_borland_text_dirty(file->text));
    sample_message_(app, message, true);
    return 1;
  }
  if (receipt.document_id != source.document_id ||
      receipt.generation != source.generation ||
      receipt.revision != source.revision ||
      receipt.request_id != action->request.request_id ||
      file->save_serial == UINT64_MAX)
    return 0;
  ++file->save_serial;
  ++app->demo.save;
  sample_message_(app, "Saved exact requested snapshot", false);
  if (action->request.command_id == SAMPLE_COMPILE ||
      action->request.command_id == SAMPLE_RUN) {
    char output[TURBO_C_PATH_BYTES + 32u];
    bool run = action->request.command_id == SAMPLE_RUN;
    const char *executable = output;
    int n = snprintf(output, sizeof output, "%s.out", file->path);
    TurboCJobOptions options = {app->args.compile_timeout_ms, 80,
                                TURBO_C_OUTPUT_BYTES};
    if (run) {
      if (!sample_run_artifact_(app)) {
        sample_message_(app, "Run refused: cannot create build directory",
                        true);
        return 1;
      }
      executable = app->run_executable;
    }
    if (n < 0 || (size_t)n >= sizeof output ||
        turbo_c_job_start(&app->job, NULL, getenv("CFLAGS"), file->path,
                          executable, options, timui_now_ms()) != TURBO_C_OK) {
      if (run)
        sample_run_artifact_remove_(app);
      sample_message_(
          app, "Compile refused: invalid CC/CFLAGS or spawn failure", true);
      return 1;
    }
    /* Ordinary saved-file semantics, not a hermetic build. Later app-observed
     * edit/save/owner reuse marks results stale; external file/header changes
     * can also affect the selected compiler. The original filename stays argv.
     */
    app->compile_tag = (SampleCompileTag){file->id,
                                          file->generation,
                                          source.revision,
                                          source.state_id,
                                          file->save_serial,
                                          action->request.request_id,
                                          true};
    app->tool_len = 0;
    app->tool_text[0] = 0;
    app->tool_truncated = false;
    app->compile_finished = false;
    if (run)
      app->run_phase = SAMPLE_RUN_BUILDING;
    return sample_tool_open_(app);
  }
  if (action->request.command_id == SAMPLE_DBG_STEP_OVER ||
      action->request.command_id == SAMPLE_DBG_STEP_INTO ||
      action->request.command_id == SAMPLE_DBG_RUN_CURSOR) {
    SampleModel model;
    size_t stop_line = 0;
    bool step_into = (action->request.command_id == SAMPLE_DBG_STEP_INTO);
    TurboCJobOptions options = {app->args.compile_timeout_ms, 80,
                                TURBO_C_OUTPUT_BYTES};
    if (sample_model_(app, &model)) {
      size_t i;
      for (i = 0; i < model.value.view_count; ++i) {
        if (model.views[i].state.document_id == file->id) {
          TimuiBorlandEditorPosition pos;
          if (timui_borland_editor_position(
                  &app->context, &source, &model.views[i].state,
                  &model.views[i].options, &pos) == TIMUI_BORLAND_OK)
            stop_line = pos.physical_row + 1u;
          break;
        }
      }
    }
    if (action->request.command_id == SAMPLE_DBG_RUN_CURSOR) {
      app->dbg_steps = 0;
    } else {
      if (app->dbg_breakpoint_count > 0)
        stop_line = app->dbg_breakpoints[0];
      ++app->dbg_steps;
    }
    if (app->dbg_job.state != TURBO_C_JOB_IDLE)
      (void)turbo_c_job_cancel(&app->dbg_job, timui_now_ms());
    if (app->dbg_job.state == TURBO_C_JOB_DONE)
      (void)turbo_c_job_release(&app->dbg_job);
    if (turbo_c_debug_step_start(&app->dbg_job, file->path, stop_line,
                                 app->dbg_steps, step_into, options,
                                 timui_now_ms()) == TURBO_C_OK) {
      app->dbg_active_line = stop_line > 0 ? stop_line + app->dbg_steps : 1u;
      if (app->run_supported || app->tty_session)
        app->dock_bottom = true;
      sample_message_(app,
                      action->request.command_id == SAMPLE_DBG_RUN_CURSOR
                          ? "Debugger: running to cursor (LLDB)..."
                      : step_into ? "Debugger: tracing into (LLDB)..."
                                  : "Debugger: stepping over (LLDB)...",
                      false);
    } else {
      sample_message_(app, "Debugger: failed to spawn LLDB / compiler", true);
    }
    return 1;
  }
  return 1;
}
#include "borland_sample_save_as.h"
#include "borland_sample_help.h"
#include "borland_sample_search.h"
#include "borland_sample_intelligence.h"

static TimuiBorlandWorkbenchEditorView *
sample_active_editor_view_(SampleApp *app, SampleModel *model,
                           SampleFile **out_file,
                           TimuiBorlandWindowState **out_win) {
  size_t i, j;
  uint64_t target_win;
  if (out_file)
    *out_file = NULL;
  if (out_win)
    *out_win = NULL;
  if (!model || !model->value.workspace.window_count)
    return NULL;
  target_win = app->restore_window ? app->restore_window
                                   : model->value.workspace.active_window;
  for (i = 0; i < model->value.workspace.window_count; ++i) {
    if (model->windows[i].id == target_win &&
        model->windows[i].scope_id == 1u) {
      uint64_t view_id = model->windows[i].view_id;
      for (j = 0; j < model->value.view_count; ++j) {
        if (model->views[j].state.view_id == view_id) {
          SampleFile *f =
              sample_file_(app, model->views[j].state.document_id,
                           model->views[j].state.document_generation);
          if (f) {
            if (out_file)
              *out_file = f;
            if (out_win)
              *out_win = &model->windows[i];
            return &model->views[j];
          }
        }
      }
    }
  }
  for (i = model->value.workspace.window_count; i > 0; --i) {
    if (model->windows[i - 1u].scope_id == 1u) {
      uint64_t view_id = model->windows[i - 1u].view_id;
      for (j = 0; j < model->value.view_count; ++j) {
        if (model->views[j].state.view_id == view_id) {
          SampleFile *f =
              sample_file_(app, model->views[j].state.document_id,
                           model->views[j].state.document_generation);
          if (f) {
            if (out_file)
              *out_file = f;
            if (out_win)
              *out_win = &model->windows[i - 1u];
            return &model->views[j];
          }
        }
      }
    }
  }
  return NULL;
}

static void sample_ed_start_query_(SampleApp *app, const SampleModel *model,
                                   const char *raw_query, size_t raw_len) {
  char prompt[4096];
  char outline_buf[768];
  size_t outline_at = 0;
  const SampleFile *active_file = app->file_count > 0 ? &app->files[0] : NULL;
  TimuiBorlandTextSnapshot doc_snap;
  size_t doc_bytes = 0;
  const char *doc_ptr = "";
  size_t i;

  if (!raw_query || !raw_len)
    return;

  (void)borland_sample_printable(raw_query, raw_len, app->ed_query,
                                 sizeof app->ed_query);

  if (model) {
    uint64_t target_win = app->restore_window
                              ? app->restore_window
                              : model->value.workspace.active_window;
    for (i = 0; i < model->value.workspace.window_count; ++i) {
      if (model->windows[i].id == target_win) {
        uint64_t view_id = model->windows[i].view_id;
        size_t j;
        for (j = 0; j < model->value.view_count; ++j) {
          if (model->views[j].state.view_id == view_id) {
            SampleFile *f =
                sample_file_(app, model->views[j].state.document_id,
                             model->views[j].state.document_generation);
            if (f)
              active_file = f;
            break;
          }
        }
        break;
      }
    }
  }

  outline_buf[0] = '\0';
  if (active_file && active_file->text &&
      timui_borland_text_snapshot(active_file->text, &doc_snap) ==
          TIMUI_BORLAND_OK) {
    SampleSymbol syms[24];
    const SampleLanguageProfile *lang = sample_language_for_path_(
        active_file ? active_file->path : NULL, app->turbo);
    size_t scount = (lang && lang->parse_outline)
                        ? lang->parse_outline(&doc_snap, syms, 24)
                        : 0;
    doc_ptr = doc_snap.bytes.ptr;
    doc_bytes = doc_snap.length > 1800u ? 1800u : doc_snap.length;
    for (i = 0; i < scount && outline_at + 80 < sizeof(outline_buf); ++i) {
      int n =
          snprintf(outline_buf + outline_at, sizeof(outline_buf) - outline_at,
                   "  L%zu [%s] %s\n", syms[i].line + 1u,
                   sample_symbol_kind_tag_(syms[i].kind), syms[i].signature);
      if (n > 0 && outline_at + (size_t)n < sizeof(outline_buf))
        outline_at += (size_t)n;
    }
  }

  if (app->tool_len > 0 || app->messages_len > 0) {
    (void)snprintf(prompt, sizeof prompt,
                   "File: %s\nAST Outline:\n%s```\n%.*s\n```\nDiagnostics / "
                   "Debugger:\n%.*s\n%.*s\nQuestion: %s\n",
                   active_file ? active_file->path : "unnamed",
                   outline_buf[0] ? outline_buf : "  (none)\n", (int)doc_bytes,
                   doc_ptr, (int)(app->tool_len > 600u ? 600u : app->tool_len),
                   app->tool_text,
                   (int)(app->messages_len > 400u ? 400u : app->messages_len),
                   app->messages_text, app->ed_query);
  } else {
    (void)snprintf(prompt, sizeof prompt,
                   "File: %s\nAST Outline:\n%s```\n%.*s\n```\nQuestion: %s\n",
                   active_file ? active_file->path : "unnamed",
                   outline_buf[0] ? outline_buf : "  (none)\n", (int)doc_bytes,
                   doc_ptr, app->ed_query);
  }

  if (app->ed_job.state == TURBO_C_JOB_RUNNING ||
      app->ed_job.state == TURBO_C_JOB_STOPPING) {
    (void)turbo_c_job_cancel(&app->ed_job, timui_now_ms());
  }
  if (app->ed_job.state == TURBO_C_JOB_DONE) {
    (void)turbo_c_job_release(&app->ed_job);
  }

  app->ed_used = true;
  app->ed_len = 0;
  app->ed_text[0] = 0;

  if (app->ed_job.state == TURBO_C_JOB_IDLE) {
    TurboCJobOptions opt = {60000, 100, TURBO_C_OUTPUT_BYTES};
    TurboCResult res = turbo_c_ed_http_start(
        &app->ed_job, app->ed_provider, app->ed_endpoint, app->ed_model,
        app->ed_key_env, prompt, opt, timui_now_ms());
    if (res != TURBO_C_OK) {
      static const char err_msg[] =
          "Failed to start Ed query. Check configuration or opencode.";
      memcpy(app->ed_text, err_msg, sizeof(err_msg));
      app->ed_len = sizeof(err_msg) - 1u;
      sample_log_message_(app, "Ed: failed to start query");
      if (app->run_supported)
        app->dock_bottom = true;
    }
  }
}

static int sample_ask_ed_open_(SampleApp *app, SampleModel *model,
                               const TimuiBorlandWorkbenchAction *action) {
  TimuiBorlandDockSpec old_spec = sample_dock_spec_(app, app->desktop),
                       new_spec;
  TimuiBorlandDockLayout old_layout, new_layout;
  bool old_ok =
      timui_borland_dock_layout(&old_spec, &old_layout) == TIMUI_BORLAND_OK;
  if (!app->dock_right) {
    app->dock_right = true;
    new_spec = sample_dock_spec_(app, app->desktop);
    if (old_ok &&
        timui_borland_dock_layout(&new_spec, &new_layout) == TIMUI_BORLAND_OK &&
        (old_layout.center.x != new_layout.center.x ||
         old_layout.center.y != new_layout.center.y ||
         old_layout.center.w != new_layout.center.w ||
         old_layout.center.h != new_layout.center.h)) {
      size_t k;
      for (k = 0; k < model->value.workspace.window_count; ++k) {
        TimuiBorlandWindowState *w = &model->windows[k];
        if (w->scope_id == 1 && w->rect.x == old_layout.center.x &&
            w->rect.y == old_layout.center.y &&
            w->rect.w == old_layout.center.w &&
            w->rect.h == old_layout.center.h) {
          w->rect = w->restore_rect = new_layout.center;
        }
      }
    }
  }
  app->ed_used = true;
  app->ed_input_focused = true;
  model->value.sidebar.focused = false;
  return sample_ack_(app, model, action, true) == TIMUI_BORLAND_OK;
}

static int sample_ask_ed_submit_(SampleApp *app, SampleModel *model,
                                 const TimuiBorlandWorkbenchAction *action) {
  TimuiBorlandTextSnapshot path;
  if (!app->modal || !app->path_document ||
      timui_borland_text_snapshot(app->path_document, &path) !=
          TIMUI_BORLAND_OK ||
      !path.length)
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  sample_remove_modal_(app, model);
  if (sample_ack_(app, model, action, true) != TIMUI_BORLAND_OK)
    return 0;
  sample_ed_start_query_(app, model, path.bytes.ptr, path.length);
  (void)timui_borland_text_destroy(&app->path_document);
  app->modal = false;
  app->ed_prompt_visible = false;
  app->path_id = 0;
  return 1;
}

static int
sample_configure_ed_open_(SampleApp *app, SampleModel *model,
                          const TimuiBorlandWorkbenchAction *action) {
  (void)snprintf(app->ed_cfg_buf[0], sizeof app->ed_cfg_buf[0], "%s",
                 app->ed_endpoint[0]
                     ? app->ed_endpoint
                     : "https://opencode.ai/zen/go/v1/chat/completions");
  (void)snprintf(app->ed_cfg_buf[1], sizeof app->ed_cfg_buf[1], "%s",
                 app->ed_key_env[0] ? app->ed_key_env : "OPENCODE_API_KEY");
  (void)snprintf(app->ed_cfg_buf[2], sizeof app->ed_cfg_buf[2], "%s",
                 app->ed_model[0] ? app->ed_model
                                  : "opencode/deepseek-v4.1-flash-free");
  app->ed_cfg_len[0] = strlen(app->ed_cfg_buf[0]);
  app->ed_cfg_len[1] = strlen(app->ed_cfg_buf[1]);
  app->ed_cfg_len[2] = strlen(app->ed_cfg_buf[2]);
  app->ed_config_field = 0;
  if (!sample_dialog_(app, model, action, SAMPLE_SPAN("Configure Ed"), false,
                      (TimuiBorlandSpan){"", 0}, false))
    return 0;
  app->ed_config_visible = true;
  return 1;
}

static int
sample_configure_ed_submit_(SampleApp *app, SampleModel *model,
                            const TimuiBorlandWorkbenchAction *action) {
  if (!app->modal || !app->path_document)
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  sample_remove_modal_(app, model);
  if (sample_ack_(app, model, action, true) != TIMUI_BORLAND_OK)
    return 0;
  if (app->ed_cfg_buf[0][0])
    (void)snprintf(app->ed_endpoint, sizeof app->ed_endpoint, "%s",
                   app->ed_cfg_buf[0]);
  if (app->ed_cfg_buf[1][0])
    (void)snprintf(app->ed_key_env, sizeof app->ed_key_env, "%s",
                   app->ed_cfg_buf[1]);
  if (app->ed_cfg_buf[2][0])
    (void)snprintf(app->ed_model, sizeof app->ed_model, "%s",
                   app->ed_cfg_buf[2]);
  if (!strncmp(app->ed_endpoint, "cli", 3) ||
      !strcmp(app->ed_endpoint, "opencode"))
    (void)snprintf(app->ed_provider, sizeof app->ed_provider, "%s", "opencode");
  else if (strstr(app->ed_endpoint, "opencode.ai") != NULL)
    (void)snprintf(app->ed_provider, sizeof app->ed_provider, "%s",
                   "opencode-go");
  else if (strstr(app->ed_endpoint, "/v1/messages") != NULL &&
           strstr(app->ed_endpoint, "/chat/completions") == NULL)
    (void)snprintf(app->ed_provider, sizeof app->ed_provider, "%s",
                   "anthropic");
  else
    (void)snprintf(app->ed_provider, sizeof app->ed_provider, "%s", "openai");
  if (app->run_supported)
    sample_ed_config_save_(app);
  sample_log_message_(app, "Ed configured");
  (void)timui_borland_text_destroy(&app->path_document);
  app->modal = false;
  app->ed_config_visible = false;
  app->path_id = 0;
  return 1;
}

static int sample_complete_open_(SampleApp *app, SampleModel *model,
                                 const TimuiBorlandWorkbenchAction *action) {
  SampleFile *file = NULL;
  TimuiBorlandWorkbenchEditorView *view =
      sample_active_editor_view_(app, model, &file, NULL);
  TimuiBorlandTextSnapshot snap;
  char prefix[64];
  size_t prefix_len, wstart = 0, wend = 0;
  if (!view || !file || !file->text ||
      timui_borland_text_snapshot(file->text, &snap) != TIMUI_BORLAND_OK)
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  const SampleLanguageProfile *lang =
      sample_language_for_path_(file->path, app->turbo);
  prefix_len =
      sample_intel_word_at_lang_(lang, &snap, view->state.cursor, true, prefix,
                                 sizeof prefix, &wstart, &wend);
  app->complete_count = sample_complete_collect_lang_(
      app, lang, &snap, prefix, prefix_len, app->complete_items,
      app->complete_details, 16);
  app->complete_prefix_len = prefix_len;
  app->complete_word_start = wstart;
  app->complete_selected = 0;
  app->complete_visible = app->complete_count > 0;
  if (!app->complete_visible)
    sample_message_(app, "Complete: no matching symbols", false);
  return sample_ack_(app, model, action, true) == TIMUI_BORLAND_OK;
}

static int sample_goto_def_(SampleApp *app, SampleModel *model,
                            const TimuiBorlandWorkbenchAction *action) {
  SampleFile *file = NULL;
  TimuiBorlandWorkbenchEditorView *view =
      sample_active_editor_view_(app, model, &file, NULL);
  TimuiBorlandTextSnapshot snap;
  char word[64];
  size_t wlen, i;
  SampleSymbol syms[64];
  size_t scount;
  if (!view || !file || !file->text ||
      timui_borland_text_snapshot(file->text, &snap) != TIMUI_BORLAND_OK)
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  const SampleLanguageProfile *lang =
      sample_language_for_path_(file->path, app->turbo);
  wlen = sample_intel_word_at_lang_(lang, &snap, view->state.cursor, false,
                                    word, sizeof word, NULL, NULL);
  if (!wlen) {
    sample_message_(app, "Go to Definition: no identifier under cursor", false);
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  }
  scount =
      (lang && lang->parse_outline) ? lang->parse_outline(&snap, syms, 64) : 0;
  for (i = 0; i < scount; ++i) {
    if (!strcmp(syms[i].name, word)) {
      TimuiBorlandEditorState cand = view->state;
      char msg[160];
      cand.cursor = cand.anchor = syms[i].byte_offset;
      if (timui_borland_editor_reveal(&app->context, &snap, &cand,
                                      &view->options,
                                      &view->state) == TIMUI_BORLAND_OK &&
          view->epoch < UINT64_MAX)
        ++view->epoch;
      (void)snprintf(msg, sizeof msg, "Defined at %s:%zu — %s", file->title,
                     syms[i].line + 1u, syms[i].signature);
      sample_message_(app, msg, false);
      sample_log_message_(app, msg);
      return sample_ack_(app, model, action, true) == TIMUI_BORLAND_OK;
    }
  }
  /* Also query LSP in background for cross-file / header definitions */
  {
    size_t line0 = 0, utf16_col0 = 0;
    char msg[128];
    bool started = false;
    if (lang && lang->lsp_server_bin && lang->lsp_language_id &&
        sample_lsp_utf16_pos_(&snap, view->state.cursor, &line0, &utf16_col0)) {
      TurboCJobOptions opt = {5000, 80, TURBO_C_OUTPUT_BYTES};
      if (app->lsp_job.state == TURBO_C_JOB_DONE)
        (void)turbo_c_job_release(&app->lsp_job);
      if (app->lsp_job.state == TURBO_C_JOB_IDLE &&
          turbo_c_lsp_query_start_lang(
              &app->lsp_job, lang->lsp_server_bin, lang->lsp_language_id, "def",
              file->path, line0, utf16_col0, opt, timui_now_ms()) == TURBO_C_OK)
        started = true;
    }
    if (started)
      (void)snprintf(msg, sizeof msg,
                     "Go to Definition: querying %s for '%s'...",
                     lang->lsp_server_bin, word);
    else
      (void)snprintf(msg, sizeof msg,
                     "Go to Definition: '%s' not found in buffer", word);
    sample_message_(app, msg, false);
  }
  return sample_ack_(app, model, action, true) == TIMUI_BORLAND_OK;
}

static int sample_hover_(SampleApp *app, SampleModel *model,
                         const TimuiBorlandWorkbenchAction *action) {
  SampleFile *file = NULL;
  TimuiBorlandWorkbenchEditorView *view =
      sample_active_editor_view_(app, model, &file, NULL);
  TimuiBorlandTextSnapshot snap;
  char word[64];
  size_t wlen, i;
  SampleSymbol syms[64];
  size_t scount;
  bool found_local = false;
  if (!view || !file || !file->text ||
      timui_borland_text_snapshot(file->text, &snap) != TIMUI_BORLAND_OK)
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  const SampleLanguageProfile *lang =
      sample_language_for_path_(file->path, app->turbo);
  wlen = sample_intel_word_at_lang_(lang, &snap, view->state.cursor, false,
                                    word, sizeof word, NULL, NULL);
  if (!wlen) {
    sample_message_(app, "Hover: no symbol under cursor", false);
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  }
  scount =
      (lang && lang->parse_outline) ? lang->parse_outline(&snap, syms, 64) : 0;
  for (i = 0; i < scount; ++i) {
    if (!strcmp(syms[i].name, word)) {
      char msg[192];
      (void)snprintf(msg, sizeof msg, "[%s] %s (line %zu)",
                     sample_symbol_kind_tag_(syms[i].kind), syms[i].signature,
                     syms[i].line + 1u);
      sample_message_(app, msg, false);
      sample_log_message_(app, msg);
      found_local = true;
      break;
    }
  }
  if (!found_local && lang && lang->builtin_docs) {
    for (i = 0; i < lang->builtin_doc_count; ++i) {
      if (!strcmp(lang->builtin_docs[i].name, word)) {
        sample_message_(app, lang->builtin_docs[i].signature, false);
        sample_log_message_(app, lang->builtin_docs[i].signature);
        found_local = true;
        break;
      }
    }
  }
  /* Query LSP in background when not resolved locally */
  if (!found_local) {
    size_t line0 = 0, utf16_col0 = 0;
    char msg[128];
    bool started = false;
    if (lang && lang->lsp_server_bin && lang->lsp_language_id &&
        sample_lsp_utf16_pos_(&snap, view->state.cursor, &line0, &utf16_col0)) {
      TurboCJobOptions opt = {5000, 80, TURBO_C_OUTPUT_BYTES};
      if (app->lsp_job.state == TURBO_C_JOB_DONE)
        (void)turbo_c_job_release(&app->lsp_job);
      if (app->lsp_job.state == TURBO_C_JOB_IDLE &&
          turbo_c_lsp_query_start_lang(&app->lsp_job, lang->lsp_server_bin,
                                       lang->lsp_language_id, "hover",
                                       file->path, line0, utf16_col0, opt,
                                       timui_now_ms()) == TURBO_C_OK)
        started = true;
    }
    if (started)
      (void)snprintf(msg, sizeof msg, "Hover: querying %s for '%s'...",
                     lang->lsp_server_bin, word);
    else
      (void)snprintf(msg, sizeof msg, "Hover: no local doc for '%s'", word);
    sample_message_(app, msg, false);
  }
  return sample_ack_(app, model, action, true) == TIMUI_BORLAND_OK;
}

static int sample_outline_open_(SampleApp *app, SampleModel *model,
                                const TimuiBorlandWorkbenchAction *action) {
  SampleFile *file = NULL;
  TimuiBorlandWorkbenchEditorView *view =
      sample_active_editor_view_(app, model, &file, NULL);
  TimuiBorlandTextSnapshot snap;
  SampleSymbol syms[32];
  size_t i, scount, at = 0;
  char body[TURBO_C_PATH_BYTES + 1u];
  if (!view || !file || !file->text ||
      timui_borland_text_snapshot(file->text, &snap) != TIMUI_BORLAND_OK)
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  const SampleLanguageProfile *lang =
      sample_language_for_path_(file->path, app->turbo);
  scount =
      (lang && lang->parse_outline) ? lang->parse_outline(&snap, syms, 32) : 0;
  app->outline_count = scount;
  app->outline_selected = 0;
  body[0] = '\0';
  if (scount == 0) {
    (void)snprintf(body, sizeof body, "  (No top-level symbols found)\n");
    at = strlen(body);
  } else {
    for (i = 0; i < scount; ++i) {
      int n;
      (void)snprintf(app->outline_names[i], sizeof app->outline_names[i], "%s",
                     syms[i].name);
      (void)snprintf(app->outline_sigs[i], sizeof app->outline_sigs[i],
                     "[%s] %s", sample_symbol_kind_tag_(syms[i].kind),
                     syms[i].signature);
      app->outline_lines[i] = syms[i].line;
      app->outline_offsets[i] = syms[i].byte_offset;
      n = snprintf(body + at, sizeof body - at, " L%-4zu %-7s %s\n",
                   syms[i].line + 1u, sample_symbol_kind_tag_(syms[i].kind),
                   syms[i].name);
      if (n > 0 && at + (size_t)n < sizeof body)
        at += (size_t)n;
    }
  }
  if (!sample_dialog_(app, model, action,
                      SAMPLE_SPAN("Symbol Outline (AST): Up/Down/Enter"), false,
                      (TimuiBorlandSpan){body, at}, false))
    return 0;
  app->outline_visible = true;
  return 1;
}

static int sample_outline_submit_(SampleApp *app, SampleModel *model,
                                  const TimuiBorlandWorkbenchAction *action) {
  size_t sel = app->outline_selected;
  size_t target_offset = 0, target_line = 0;
  char sym_name[64];
  bool valid = (app->outline_count > 0 && sel < app->outline_count);
  sym_name[0] = '\0';
  if (valid) {
    target_offset = app->outline_offsets[sel];
    target_line = app->outline_lines[sel];
    (void)snprintf(sym_name, sizeof sym_name, "%s", app->outline_names[sel]);
  }
  sample_remove_modal_(app, model);
  if (valid) {
    SampleFile *file = NULL;
    TimuiBorlandWorkbenchEditorView *view =
        sample_active_editor_view_(app, model, &file, NULL);
    TimuiBorlandTextSnapshot snap;
    if (view && file && file->text &&
        timui_borland_text_snapshot(file->text, &snap) == TIMUI_BORLAND_OK) {
      TimuiBorlandEditorState cand = view->state;
      cand.cursor = cand.anchor = target_offset;
      if (timui_borland_editor_reveal(&app->context, &snap, &cand,
                                      &view->options,
                                      &view->state) == TIMUI_BORLAND_OK &&
          view->epoch < UINT64_MAX)
        ++view->epoch;
    }
  }
  if (sample_ack_(app, model, action, true) != TIMUI_BORLAND_OK)
    return 0;
  (void)timui_borland_text_destroy(&app->path_document);
  app->modal = false;
  app->outline_visible = false;
  app->path_id = 0;
  if (valid) {
    char msg[128];
    (void)snprintf(msg, sizeof msg, "Jumped to %s (line %zu)", sym_name,
                   target_line + 1u);
    sample_message_(app, msg, false);
  }
  return 1;
}

static int
sample_dbg_breakpoint_toggle_(SampleApp *app, SampleModel *model,
                              const TimuiBorlandWorkbenchAction *action) {
  SampleFile *file = NULL;
  TimuiBorlandWorkbenchEditorView *view =
      sample_active_editor_view_(app, model, &file, NULL);
  TimuiBorlandTextSnapshot snap;
  TimuiBorlandEditorPosition pos;
  size_t line_1based, i;
  char msg[128];
  if (!view || !file || !file->text ||
      timui_borland_text_snapshot(file->text, &snap) != TIMUI_BORLAND_OK ||
      timui_borland_editor_position(&app->context, &snap, &view->state,
                                    &view->options, &pos) != TIMUI_BORLAND_OK)
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  line_1based = pos.physical_row + 1u;
  for (i = 0; i < app->dbg_breakpoint_count; ++i) {
    if (app->dbg_breakpoints[i] == line_1based) {
      memmove(app->dbg_breakpoints + i, app->dbg_breakpoints + i + 1u,
              (app->dbg_breakpoint_count - i - 1u) *
                  sizeof(*app->dbg_breakpoints));
      --app->dbg_breakpoint_count;
      (void)snprintf(msg, sizeof msg, "Breakpoint cleared at %s:%zu",
                     file->title, line_1based);
      sample_message_(app, msg, false);
      sample_log_message_(app, msg);
      return sample_ack_(app, model, action, true) == TIMUI_BORLAND_OK;
    }
  }
  if (app->dbg_breakpoint_count < 16u) {
    app->dbg_breakpoints[app->dbg_breakpoint_count++] = line_1based;
    (void)snprintf(msg, sizeof msg, "Breakpoint set at %s:%zu", file->title,
                   line_1based);
    sample_message_(app, msg, false);
    sample_log_message_(app, msg);
  }
  return sample_ack_(app, model, action, true) == TIMUI_BORLAND_OK;
}
/* Stack is a sample layout policy. Rebuild from the current desktop instead
 * of retaining stale pre-Cascade coordinates across terminal resizes. Stable
 * workspace order keeps the front window and its source/view state intact. */
static int sample_stack_(SampleApp *app, SampleModel *model,
                         const TimuiBorlandWorkbenchAction *action) {
  size_t i;
  if (app->modal || model->value.workspace.modal_scope ||
      model->value.workspace.popup_scope)
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  for (i = 0; i < model->value.workspace.window_count; ++i) {
    TimuiRect rect = sample_canvas_(app);
    if (rect.w > 8 && rect.h > 5) {
      int dx = (int)i * 3, dy = (int)i * 2;
      if (dx > rect.w - 8)
        dx = rect.w - 8;
      if (dy > rect.h - 5)
        dy = rect.h - 5;
      rect.x += dx;
      rect.y += dy;
      rect.w -= dx;
      rect.h -= dy;
    }
    model->windows[i].rect = model->windows[i].restore_rect = rect;
    model->windows[i].maximized = false;
  }
  return sample_ack_(app, model, action, true) == TIMUI_BORLAND_OK;
}
static int sample_effects_(SampleApp *app, TimuiBorlandWorkbenchOutbox *box) {
  TimuiBorlandWorkbenchOwnedAction *owned = NULL;
  while (timui_borland_workbench_outbox_pop(box, &owned) == TIMUI_BORLAND_OK) {
    TimuiBorlandWorkbenchAction action;
    SampleModel model;
    int ok = 1;
    if (timui_borland_workbench_action_snapshot(owned, &action) !=
        TIMUI_BORLAND_OK)
      ok = 0;
    else if (action.request.kind == TIMUI_BORLAND_WORKBENCH_SAVE)
      ok = sample_save_(app, &action);
    else if (action.request.kind == TIMUI_BORLAND_WORKBENCH_OPEN)
      ok =
          sample_model_(app, &model) && sample_open_list_(app, &model, &action);
    else if (action.request.kind == TIMUI_BORLAND_WORKBENCH_SEARCH)
      ok = sample_model_(app, &model) &&
           sample_search_open_(app, &model, &action, &owned);
    else if (action.request.kind == TIMUI_BORLAND_WORKBENCH_CLOSE) {
      ok = sample_model_(app, &model) &&
           (app->tool_document && action.request.document_id == app->tool_id
                ? sample_tool_close_(app, &model, &action)
            : app->search.request
                ? sample_search_submit_(app, &model, &action, false)
                : sample_close_(app, &model, &action));
    } else if (action.request.kind == TIMUI_BORLAND_WORKBENCH_COMMAND) {
      if (action.request.command_id == SAMPLE_CANCEL)
        ok = turbo_c_job_cancel(&app->job, timui_now_ms()) == TURBO_C_OK;
      else if (!sample_model_(app, &model))
        ok = 0;
      else if (action.request.command_id == SAMPLE_OPEN)
        ok = sample_open_dialog_(app, &model, &action);
      else if (action.request.command_id == SAMPLE_SAVE_AS)
        ok = sample_save_as_open_(app, &model, &action);
      else if (action.request.command_id == SAMPLE_STACK)
        ok = sample_stack_(app, &model, &action);
      else if (sample_dock_command_(action.request.command_id))
        ok = sample_dock_toggle_(app, &model, &action);
      else if (action.request.command_id == SAMPLE_HELP)
        ok = sample_help_(app, &model, &action);
      else if (action.request.command_id == SAMPLE_ABOUT)
        ok = sample_about_(app, &model, &action);
      else if (action.request.command_id == SAMPLE_ASK_ED)
        ok = sample_ask_ed_open_(app, &model, &action);
      else if (action.request.command_id == SAMPLE_CONFIGURE_ED)
        ok = sample_configure_ed_open_(app, &model, &action);
      else if (action.request.command_id == SAMPLE_COMPLETE)
        ok = sample_complete_open_(app, &model, &action);
      else if (action.request.command_id == SAMPLE_GOTO_DEF)
        ok = sample_goto_def_(app, &model, &action);
      else if (action.request.command_id == SAMPLE_HOVER)
        ok = sample_hover_(app, &model, &action);
      else if (action.request.command_id == SAMPLE_OUTLINE)
        ok = sample_outline_open_(app, &model, &action);
      else if (action.request.command_id == SAMPLE_DBG_BREAKPOINT)
        ok = sample_dbg_breakpoint_toggle_(app, &model, &action);
      else if (action.request.command_id == SAMPLE_OPEN_ACCEPT)
        ok = app->about_visible ? sample_close_(app, &model, &action)
             : app->outline_visible
                 ? sample_outline_submit_(app, &model, &action)
             : app->search.request
                 ? sample_search_submit_(app, &model, &action, true)
             : app->save_as.snapshot
                 ? sample_save_as_submit_(app, &model, &action)
             : app->ed_prompt_visible
                 ? sample_ask_ed_submit_(app, &model, &action)
             : app->ed_config_visible
                 ? sample_configure_ed_submit_(app, &model, &action)
                 : sample_accept_path_(app, &model, &action);
      else if (action.request.command_id == SAMPLE_REOPEN)
        ok = sample_reopen_(app, &model, &action);
      else if (action.request.command_id == SAMPLE_MODAL_CANCEL)
        ok = app->search.request
                 ? sample_search_submit_(app, &model, &action, false)
                 : sample_close_(app, &model, &action);
      else if (action.request.command_id == SAMPLE_QUIT) {
        bool confirmed = sample_confirm_quit_(app) != 0;
        ok = sample_ack_(app, &model, &action, confirmed) == TIMUI_BORLAND_OK;
        if (ok && confirmed)
          app->done = true;
      }
    }
    timui_borland_workbench_action_release(&owned);
    if (!ok)
      return 0;
  }
  return 1;
}
#endif
