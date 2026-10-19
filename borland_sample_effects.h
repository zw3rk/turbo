/* Central action router and effect handler for file I/O, compilation,
 * debugging, dialogs, and docks after accepted workbench model updates.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#ifndef TIMUI_BORLAND_SAMPLE_EFFECTS_H
#define TIMUI_BORLAND_SAMPLE_EFFECTS_H

static int sample_close_(SampleApp *app, SampleModel *model,
                         const TimuiBorlandWorkbenchAction *action);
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
#include "borland_sample_tool.h"
#include "borland_sample_save_as.h"
#include "borland_sample_help.h"
#include "borland_sample_search.h"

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
static int sample_open_path_(SampleApp *app, SampleModel *model,
                             const TimuiBorlandWorkbenchAction *action,
                             TimuiBorlandSpan path, bool from_modal) {
  SampleFile candidate, *existing = NULL;
  if (from_modal) {
    if (!app->modal || !app->path_document)
      return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  } else {
    if (app->modal)
      return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  }
  if (!path.ptr || !path.len || path.len > TURBO_C_PATH_BYTES ||
      sample_source_views_(app, model) >= SAMPLE_VIEWS)
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  if (from_modal) {
    if (!sample_path_printable_(path.ptr, path.len))
      return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  } else {
    if (memchr(path.ptr, 0, path.len))
      return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  }
  memset(&candidate, 0, sizeof candidate);
  memcpy(candidate.path, path.ptr, path.len);
  candidate.path[path.len] = 0;
  if (!from_modal && !turbo_c_path_valid_(candidate.path))
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  existing = sample_file_by_path_(app, candidate.path);
  if (existing)
    candidate = *existing;
  else {
    if (!from_modal && app->file_count >= SAMPLE_FILES)
      return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
    candidate.id = sample_id_(app);
    candidate.generation = 1;
    if (!candidate.id ||
        !sample_load_(app, candidate.path, candidate.id, 1, &candidate.text))
      return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
    sample_title_(candidate.path, candidate.title, sizeof candidate.title);
  }
  if (from_modal)
    sample_remove_modal_(app, model);
  if (!existing)
    model->documents[model->value.document_count++] =
        (TimuiBorlandWorkbenchDocument){candidate.id, 1, candidate.text};
  if (!from_modal)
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
  if (from_modal)
    sample_close_modal_(app);
  sample_message_(app, from_modal ? "Opened file" : "Opened sidebar file",
                  false);
  return sample_refresh_files_(app);
}

static int sample_accept_path_(SampleApp *app, SampleModel *model,
                               const TimuiBorlandWorkbenchAction *action) {
  TimuiBorlandTextSnapshot path;
  if (!app->modal || !app->path_document ||
      timui_borland_text_snapshot(app->path_document, &path) !=
          TIMUI_BORLAND_OK ||
      !path.length)
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  return sample_open_path_(app, model, action,
                           (TimuiBorlandSpan){path.bytes.ptr, path.length},
                           true);
}

/* Owned sidebar requests reach filesystem policy only after model acceptance.
 * Reuse an opened buffer; creating another view preserves its bytes/history. */
static int sample_open_list_(SampleApp *app, SampleModel *model,
                             const TimuiBorlandWorkbenchAction *action) {
  return sample_open_path_(app, model, action, action->request.bytes, false);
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
      TimuiBorlandWindowState *win;
      if (state.generation == UINT64_MAX ||
          model->views[i].epoch == UINT64_MAX ||
          timui_borland_editor_state_init(
              &app->context, &source, state.view_id, state.generation + 1u,
              &model->views[i].state) != TIMUI_BORLAND_OK)
        goto failed;
      ++model->views[i].epoch;
      win = sample_window_by_view_(model, state.view_id);
      if (win) {
        win->view_generation = model->views[i].state.generation;
        win->focus_generation = model->views[i].state.generation;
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
    sample_close_modal_(app);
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
    int n = 0;
    TurboCJobOptions options = {app->args.compile_timeout_ms, 80,
                                TURBO_C_OUTPUT_BYTES};
    if (run) {
      if (!sample_run_artifact_(app)) {
        sample_message_(app, "Run refused: cannot create build directory",
                        true);
        return 1;
      }
      executable = app->run_executable;
    } else {
      n = snprintf(output, sizeof output, "%s.out", file->path);
    }
    const SampleLanguageProfile *lang = sample_app_language_(app, file->path);
    const char *cc = sample_lang_compiler_(lang);
    const char *cflags = sample_lang_cflags_(lang);
    if (n < 0 || (size_t)n >= sizeof output ||
        turbo_c_job_start(&app->job, cc, cflags, file->path, executable,
                          options, timui_now_ms()) != TURBO_C_OK) {
      if (run)
        sample_run_artifact_remove_(app);
      sample_message_(
          app, "Compile refused: invalid compiler/flags or spawn failure",
          true);
      return 1;
    }
    /* Ordinary saved-file semantics, not a hermetic build. Later app-observed
     * edit/save/owner reuse marks results stale; external file/header changes
     * can also affect the compiler. The original filename stays argv. */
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
    if (app->run_supported) {
      SampleModel model;
      TimuiBorlandDockSpec old_spec = sample_dock_spec_(app, app->desktop);
      app->dock_bottom = true;
      if (sample_model_(app, &model)) {
        sample_dock_refit_(app, &model, old_spec);
        (void)timui_borland_workbench_editor_replace(app->workbench,
                                                     &model.value);
      }
      if (app->ui)
        timui_full_redraw(app->ui);
      return 1;
    }
    return sample_tool_open_(app);
  }
  if (action->request.command_id == SAMPLE_DBG_STEP_OVER ||
      action->request.command_id == SAMPLE_DBG_STEP_INTO ||
      action->request.command_id == SAMPLE_DBG_RUN_CURSOR)
    return sample_dbg_step_start_(app, file, &source,
                                  action->request.command_id);
  return 1;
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
      else if (action.request.command_id == SAMPLE_CONSOLE)
        ok = sample_console_toggle_(app, &model, &action);
      else if (action.request.command_id == SAMPLE_COMPLETE)
        ok = sample_complete_open_(app, &model, &action);
      else if (action.request.command_id == SAMPLE_GOTO_DEF)
        ok = sample_goto_def_(app, &model, &action);
      else if (action.request.command_id == SAMPLE_HOVER)
        ok = sample_hover_(app, &model, &action);
      else if (action.request.command_id == SAMPLE_QUICK_FIX)
        ok = sample_quick_fix_(app, &model, &action);
      else if (action.request.command_id == SAMPLE_OUTLINE)
        ok = sample_outline_open_(app, &model, &action);
      else if (action.request.command_id == SAMPLE_DBG_BREAKPOINT)
        ok = sample_dbg_breakpoint_toggle_(app, &model, &action);
      else if (action.request.command_id == SAMPLE_OPEN_ACCEPT) {
        if (app->about_visible)
          ok = sample_close_(app, &model, &action);
        else if (app->outline.visible)
          ok = sample_outline_submit_(app, &model, &action);
        else if (app->search.request)
          ok = sample_search_submit_(app, &model, &action, true);
        else if (app->save_as.snapshot)
          ok = sample_save_as_submit_(app, &model, &action);
        else if (app->ed.config_visible)
          ok = sample_configure_ed_submit_(app, &model, &action);
        else
          ok = sample_accept_path_(app, &model, &action);
      } else if (action.request.command_id == SAMPLE_REOPEN)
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
