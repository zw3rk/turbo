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
static inline bool sample_write_snapshot_(const char *path,
                                          const TimuiBorlandTextSnapshot *src,
                                          uint64_t req_id, bool *valid_out) {
  TurboCSaveSnapshot snap = {src->bytes.ptr,  src->length,   src->document_id,
                             src->generation, src->revision, req_id};
  TurboCSaveReceipt receipt = {0};
  bool ok = turbo_c_save_snapshot(path, &snap, &receipt) == TURBO_C_OK;
  *valid_out = ok && receipt.document_id == src->document_id &&
               receipt.generation == src->generation &&
               receipt.revision == src->revision &&
               receipt.request_id == req_id;
  return ok;
}
#include "borland_sample_tool.h"
#include "borland_sample_save_as.h"
#include "borland_sample_help.h"
#include "borland_sample_search.h"

static inline bool sample_confirm_eq_(const SampleConfirmation *a,
                                      const SampleConfirmation *b) {
  return a->id == b->id && a->generation == b->generation &&
         a->state_id == b->state_id && a->save_serial == b->save_serial &&
         a->dirty == b->dirty;
}

static int sample_confirm_(SampleApp *app, SampleFile *file, int kind) {
  TimuiBorlandTextSnapshot source;
  if (!timui_borland_text_dirty(file->text))
    return 1;
  if (timui_borland_text_snapshot(file->text, &source) != TIMUI_BORLAND_OK)
    return 0;
  SampleConfirmation cur = {file->id, file->generation, source.state_id,
                            file->save_serial, true};
  if (app->confirm_kind == kind && sample_confirm_eq_(&app->confirm, &cur)) {
    app->confirm_kind = 0;
    return 1;
  }
  app->confirm_kind = kind;
  app->confirm = cur;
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
    if (same)
      same = sample_confirm_eq_(&app->quit_confirmation[i], &current[i]);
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
  if ((from_modal ? (!app->modal || !app->path_document) : app->modal) ||
      !path.ptr || !path.len || path.len > TURBO_C_PATH_BYTES ||
      sample_source_views_(app, model) >= SAMPLE_VIEWS ||
      (from_modal ? !sample_path_printable_(path.ptr, path.len)
                  : memchr(path.ptr, 0, path.len) != NULL))
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  memset(&candidate, 0, sizeof candidate);
  sample_copy_span_(candidate.path, sizeof candidate.path, path.ptr, path.len);
  existing = sample_file_by_path_(app, candidate.path);
  if (!from_modal && (!turbo_c_path_valid_(candidate.path) ||
                      (!existing && app->file_count >= SAMPLE_FILES)))
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  if (existing) {
    candidate = *existing;
  } else {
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
  if (app->search.request)
    return sample_search_submit_(app, model, action, false);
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
  bool valid = false, wrote;
  if (!file || !action->save_snapshot ||
      timui_borland_text_owned_snapshot(action->save_snapshot, &source) !=
          TIMUI_BORLAND_OK ||
      timui_borland_text_save_begin(file->text, action->save_snapshot,
                                    action->request.request_id) !=
          TIMUI_BORLAND_OK)
    return 0;
  wrote = sample_write_snapshot_(file->path, &source,
                                 action->request.request_id, &valid);
  if (timui_borland_text_save_complete(file->text, action->save_snapshot,
                                       action->request.request_id,
                                       wrote) != TIMUI_BORLAND_OK)
    return 0;
  if (!wrote) {
    char message[128];
    (void)snprintf(message, sizeof message,
                   "Save failed (dirty=%d): path or I/O refusal",
                   timui_borland_text_dirty(file->text));
    sample_message_(app, message, true);
    return 1;
  }
  if (!valid || file->save_serial == UINT64_MAX)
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
    TurboCResult launch = TURBO_C_INVALID_ARGUMENT;
    TurboCJobOptions options = {app->args.compile_timeout_ms, 80,
                                TURBO_C_OUTPUT_BYTES};
    const SampleLanguageProfile *lang = sample_app_language_(app, file->path);
    const char *cc = sample_lang_compiler_(lang);
    const char *cflags = sample_lang_cflags_(lang);
    char eff_flags[TURBO_C_PATH_BYTES];
    bool family = lang && lang->compile_verb != NULL;
    {
      const char *effective = sample_effective_flags_(
          app, lang, cflags, eff_flags, sizeof eff_flags);
      if (!effective) {
        sample_message_(app, "Flags too long", true);
        return 1;
      }
      cflags = effective;
    }
    if (family && run && !lang->run_verb) {
      char message[128];
      sample_run_unavailable_message_(lang, message, sizeof message);
      sample_message_(app, message, false);
      return 1;
    }
    if (run && !family) {
      if (!sample_run_artifact_(app)) {
        sample_message_(app, "Run refused: cannot create build directory",
                        true);
        return 1;
      }
      executable = app->run_executable;
    }
    if (family && run) {
      /* Output is textual CLI output in the tool window, never an
       * executable handoff: no -o operand and no X_OK artifact check.
       * Run verbs take FILE before flags (`<cli> run FILE [flags]` for
       * all five CABOL-family languages); see turbo_c_job_start_verb_. */
      launch =
          turbo_c_job_start_verb_(&app->job, cc, cflags, lang->run_verb,
                                  file->path, NULL, options, timui_now_ms());
    } else if (family) {
      const char *compile_flags = sample_compile_flags_(
          app, lang, sample_lang_cflags_(lang), eff_flags, sizeof eff_flags);
      if (!compile_flags) {
        sample_message_(app, "Flags too long", true);
        return 1;
      }
      if (sample_compile_output_path_(lang, file->path, output, sizeof output))
        launch = turbo_c_job_start_verb_(&app->job, cc, compile_flags,
                                         lang->compile_verb, file->path, output,
                                         options, timui_now_ms());
    } else {
      if (!run)
        n = snprintf(output, sizeof output, "%s.out", file->path);
      if (n >= 0 && (size_t)n < sizeof output)
        launch = turbo_c_job_start(&app->job, cc, cflags, file->path,
                                   executable, options, timui_now_ms());
    }
    if (launch != TURBO_C_OK) {
      if (run)
        sample_run_artifact_remove_(app);
      sample_message_(
          app,
          launch == TURBO_C_UNSUPPORTED
              ? "This preview has no toolchain."
              : "Compile refused: invalid compiler/flags or spawn failure",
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
    app->job_was_run = run;
    app->metrics_pending = false;
    (void)sample_copy_str_(app->cost_path, sizeof app->cost_path, file->path);
    if (run && !family)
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
static int sample_export_bundle_(SampleApp *app, SampleModel *model,
                                 const TimuiBorlandWorkbenchAction *action) {
  SampleFile *file = sample_file_(app, action->request.document_id,
                                  action->request.document_generation);
  if (!file && app->file_count)
    file = &app->files[0];
  if (!file)
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
#ifdef TURBO_C_NO_HOST
  {
    const SampleLanguageProfile *lang = sample_app_language_(app, file->path);
    TurboCJobOptions options = {app->args.compile_timeout_ms, 80,
                                TURBO_C_OUTPUT_BYTES};
    TurboCResult launch = turbo_c_job_start_verb_(
        &app->job, sample_lang_compiler_(lang), NULL, "export", file->path,
        NULL, options, timui_now_ms());
    if (launch == TURBO_C_OK) {
      app->tool_len = 0;
      app->tool_text[0] = 0;
      app->tool_truncated = false;
      app->compile_finished = false;
      app->job_was_run = false;
      app->metrics_pending = false;
      sample_message_(app, "Exporting artifact bundle...", false);
    } else {
      sample_message_(app, "Bundle export refused: tool host unavailable",
                      true);
    }
  }
#else
  (void)file;
  sample_message_(app, "Bundle export runs in the web preview (Bundle .zip)",
                  false);
#endif
  return sample_ack_(app, model, action, true) == TIMUI_BORLAND_OK;
}
static int
sample_handoff_import_cmd_(SampleApp *app, SampleModel *model,
                           const TimuiBorlandWorkbenchAction *action) {
#ifndef TURBO_C_NO_HOST
  if (!app->bridge.has_pending) {
    sample_message_(app,
                    "Import Handoff: no queued bridge bundle (turbo "
                    "--bridge, then POST /v1/open)",
                    false);
    return sample_ack_(app, model, action, true) == TIMUI_BORLAND_OK;
  }
  if (!app->handoff_confirm) {
    char msg[192];
    int n = snprintf(msg, sizeof msg,
                     "Open %s from turbo.cabol.dev? Repeat to confirm",
                     app->bridge.pending.file);
    app->handoff_confirm = 1;
    if (n > 0 && (size_t)n < sizeof msg)
      sample_message_(app, msg, false);
    return sample_ack_(app, model, action, true) == TIMUI_BORLAND_OK;
  }
  {
    SampleHandoff meta = app->bridge.pending;
    char out_name[96], msg[256];
    size_t bi;
    int n;
    app->handoff_confirm = 0;
    if (!sample_handoff_write_source_(&meta, app->bridge.pending_source,
                                      app->bridge.pending_len, 0, out_name,
                                      sizeof out_name)) {
      sample_message_(app, "Import Handoff: could not write imported file",
                      true);
      return sample_ack_(app, model, action, true) == TIMUI_BORLAND_OK;
    }
    app->bridge.has_pending = 0;
    app->bridge.pending_len = 0;
    memset(&app->bridge.pending, 0, sizeof app->bridge.pending);
    app->dbg.breakpoint_count =
        meta.breakpoint_count < 16u ? meta.breakpoint_count : 16u;
    for (bi = 0; bi < app->dbg.breakpoint_count; ++bi)
      app->dbg.breakpoints[bi] = meta.breakpoints[bi];
    if (meta.has_check_mode)
      sample_check_set_(app, meta.check_mode ? SAMPLE_CHECK_UNCHECKED
                                             : SAMPLE_CHECK_CHECKED);
    n = snprintf(msg, sizeof msg,
                 "Imported %s from turbo.cabol.dev (bundle %.10s)", out_name,
                 meta.id);
    if (n > 0 && (size_t)n < sizeof msg)
      sample_message_(app, msg, false);
    return sample_ack_(app, model, action, true) == TIMUI_BORLAND_OK;
  }
#else
  (void)app;
  sample_message_(app, "Import Handoff is a native (--bridge) command", false);
  return sample_ack_(app, model, action, true) == TIMUI_BORLAND_OK;
#endif
}
/* --- Chain menu: wallet connect / submit / status / disconnect ----------
 * Web (TURBO_C_NO_HOST): each command parks a tool-host job
 * (verb chain-*) that terminal.js resolves against the CIP-30 wallet
 * modal; the result text returns through _turbo_c_tool_result into the
 * Messages dock (see sample_job_poll_). Native: Borland dialogs below;
 * key material is never copied, stored, or logged — only the .skey PATH,
 * network, and submit URL persist in ed.conf. */
#ifndef TURBO_C_NO_HOST
static void sample_chain_first_line_(const char *text, char *dst, size_t cap) {
  size_t n = 0;
  if (!text || !dst || !cap)
    return;
  while (text[n] && text[n] != '\n' && text[n] != '\r' && n + 1u < cap) {
    unsigned char c = (unsigned char)text[n];
    dst[n] = (c >= 0x20u && c != 0x7fu) ? (char)c : ' ';
    ++n;
  }
  dst[n] = '\0';
}
#endif
#ifdef TURBO_C_NO_HOST
static int sample_chain_web_start_(SampleApp *app, uint64_t cmd) {
  const char *verb = cmd == SAMPLE_CHAIN_CONNECT  ? "chain-connect"
                     : cmd == SAMPLE_CHAIN_DEPLOY ? "chain-deploy"
                     : cmd == SAMPLE_CHAIN_INTERACT ? "chain-interact"
                     : cmd == SAMPLE_CHAIN_SUBMIT ? "chain-submit"
                     : cmd == SAMPLE_CHAIN_STATUS ? "chain-status"
                                                  : "chain-disconnect";
  const char *waiting =
      cmd == SAMPLE_CHAIN_CONNECT
          ? "Chain: choose a CIP-30 wallet in the browser dialog..."
      : cmd == SAMPLE_CHAIN_SUBMIT
          ? "Chain: sign/submit in the browser dialog..."
          : "Chain: asking the browser wallet...";
  TurboCJobOptions options = {
      (cmd == SAMPLE_CHAIN_CONNECT || cmd == SAMPLE_CHAIN_SUBMIT ||
       cmd == SAMPLE_CHAIN_DEPLOY || cmd == SAMPLE_CHAIN_INTERACT) ? 300000u
                                                                  : 60000u,
      80, TURBO_C_OUTPUT_BYTES};
  const char *file =
      app->file_count && app->files[0].path[0] ? app->files[0].path : "chain";
  if (turbo_c_job_start_verb_(&app->job, "turbo-chain", NULL, verb, file, NULL,
                              options, timui_now_ms()) == TURBO_C_OK) {
    app->chain_job_kind = (int)cmd;
    app->tool_len = 0;
    app->tool_text[0] = 0;
    app->tool_truncated = false;
    app->compile_finished = false;
    app->job_was_run = false;
    app->metrics_pending = false;
    sample_message_(app, waiting, false);
  } else {
    sample_message_(app, "Chain: wallet tool host unavailable", true);
  }
  return 1;
}
#endif
#ifdef TURBO_C_NO_HOST
static int
sample_chain_dialog_submit_(SampleApp *app, SampleModel *model,
                            const TimuiBorlandWorkbenchAction *action) {
  (void)app;
  return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
}
#endif
#ifndef TURBO_C_NO_HOST
static int sample_chain_open_dialog_(SampleApp *app, SampleModel *model,
                                     const TimuiBorlandWorkbenchAction *action,
                                     int kind) {
  const char *src[3];
  size_t i;
  if ((kind == SAMPLE_CHAIN_DIALOG_SUBMIT ||
       kind == SAMPLE_CHAIN_DIALOG_INTERACT ||
       kind == SAMPLE_CHAIN_DIALOG_DEPLOY) &&
      !app->chain.skey_path[0]) {
    char msg[256];
    int n = snprintf(msg, sizeof msg,
                     "Chain: no .skey configured — use Chain > Connect "
                     "Wallet... first (or TURBO_WALLET_SKEY)");
    if (n > 0 && (size_t)n < sizeof msg)
      sample_message_(app, msg, false);
    return sample_ack_(app, model, action, true) == TIMUI_BORLAND_OK;
  }
  src[0] = (kind == SAMPLE_CHAIN_DIALOG_SUBMIT ||
            kind == SAMPLE_CHAIN_DIALOG_INTERACT)
               ? ""
               : kind == SAMPLE_CHAIN_DIALOG_DEPLOY
                     ? "contract.plutus"
                     : (app->chain.skey_path[0] ? app->chain.skey_path
                                                : "~/.config/turbo/wallet.skey");
  src[1] = app->chain.network[0] ? app->chain.network : "preprod";
  src[2] = kind == SAMPLE_CHAIN_DIALOG_DEPLOY ? "" : app->chain.submit_url;
  for (i = 0; i < 3; ++i)
    app->chain.cfg_cursor[i] = app->chain.cfg_len[i] = sample_copy_str_(
        app->chain.cfg_buf[i], sizeof app->chain.cfg_buf[i], src[i]);
  app->chain.cfg_field = 0;
  app->chain.dialog_kind = kind;
  if (!sample_dialog_(app, model, action,
                      SAMPLE_SPAN(kind == SAMPLE_CHAIN_DIALOG_DEPLOY
                                      ? "Deploy Contract"
                                  : kind == SAMPLE_CHAIN_DIALOG_INTERACT
                                      ? "Interact / Test"
                                  : kind == SAMPLE_CHAIN_DIALOG_SUBMIT
                                      ? "Submit Transaction"
                                      : "Connect Wallet (.skey)"),
                      false, (TimuiBorlandSpan){"", 0}, false))
    return 0;
  app->chain.dialog_visible = true;
  return 1;
}
static void sample_chain_native_submit_(SampleApp *app, const char *tx_path_in,
                                        const char *network_in,
                                        const char *url_in) {
  char tx_path[SAMPLE_CHAIN_PATH_BYTES], skey_path[SAMPLE_CHAIN_PATH_BYTES];
  char signed_path[SAMPLE_CHAIN_PATH_BYTES + 32u];
  char resolved_url[SAMPLE_CHAIN_URL_BYTES];
  char magic[32];
  char *argv[16];
  static char hex_buf[512u * 1024u];
  char cbor_path[SAMPLE_CHAIN_PATH_BYTES + 32u];
  char capture[4096];
  char first[160];
  char txid[65];
  char msg[512];
  int rc, n;
  struct stat st;
  if (!sample_chain_expand_path_(tx_path_in, tx_path, sizeof tx_path) ||
      !sample_chain_expand_path_(app->chain.skey_path, skey_path,
                                 sizeof skey_path)) {
    sample_message_(app, "Chain: path too long", true);
    return;
  }
  if (stat(tx_path, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size <= 0 ||
      st.st_size > 512 * 1024) {
    sample_message_(app,
                    "Chain: unsigned tx file not found/readable (expected "
                    ".raw/.cbor/TextEnvelope tx JSON)",
                    true);
    return;
  }
  if (!sample_chain_validate_submit_url_(network_in, url_in, resolved_url,
                                         sizeof resolved_url)) {
    sample_message_(app,
                    "Chain: submit URL rejected (expected "
                    "https://<net>.kalxas.rest/api/v0/tx/submit)",
                    true);
    return;
  }
  (void)sample_copy_str_(app->chain.network, sizeof app->chain.network,
                         sample_chain_network_(network_in)->name);
  (void)sample_copy_str_(app->chain.submit_url, sizeof app->chain.submit_url,
                         resolved_url);
  if (strcmp(app->chain.network, "mainnet") == 0) {
    if (!app->chain.mainnet_armed ||
        strcmp(app->chain.armed_tx, tx_path) != 0 ||
        strcmp(app->chain.armed_network, app->chain.network) != 0) {
      app->chain.mainnet_armed = true;
      (void)sample_copy_str_(app->chain.armed_tx, sizeof app->chain.armed_tx,
                             tx_path);
      (void)sample_copy_str_(app->chain.armed_network,
                             sizeof app->chain.armed_network,
                             app->chain.network);
      sample_message_(app,
                      "MAINNET — REAL ADA: repeat Chain > Submit "
                      "Transaction... with the same tx to confirm",
                      true);
      return;
    }
  }
  app->chain.mainnet_armed = false;
  n = snprintf(signed_path, sizeof signed_path, "%s.signed.json", tx_path);
  if (n <= 0 || (size_t)n >= sizeof signed_path) {
    sample_message_(app, "Chain: signed tx path too long", true);
    return;
  }
  if (!sample_chain_build_sign_argv_(tx_path, skey_path, signed_path,
                                     app->chain.network, magic, sizeof magic,
                                     argv, 16)) {
    sample_message_(app, "Chain: could not build signing command", true);
    return;
  }
  sample_message_(app, "Chain: signing with cardano-cli (.skey)...", false);
  rc = sample_chain_run_argv_(argv, 30000u, capture, sizeof capture);
  if (rc != 0) {
    sample_chain_first_line_(capture, first, sizeof first);
    (void)unlink(signed_path);
    if (rc == 127)
      sample_message_(app,
                      "Chain: cardano-cli not found in PATH — install it "
                      "to sign with a .skey natively",
                      true);
    else {
      n = snprintf(msg, sizeof msg, "Chain: signing failed (exit %d)%s%s", rc,
                   first[0] ? ": " : "", first);
      if (n > 0 && (size_t)n < sizeof msg)
        sample_message_(app, msg, true);
    }
    return;
  }
  if (!sample_chain_extract_cbor_hex_(signed_path, hex_buf, sizeof hex_buf) ||
      !sample_chain_hex_write_file_(hex_buf, cbor_path, sizeof cbor_path)) {
    (void)unlink(signed_path);
    sample_message_(
        app, "Chain: signed tx did not carry CBOR hex; not submitted", true);
    return;
  }
  memset(hex_buf, 0, sizeof hex_buf);
  if (!sample_chain_build_curl_argv_(cbor_path, resolved_url, argv, 16)) {
    (void)unlink(cbor_path);
    (void)unlink(signed_path);
    sample_message_(app, "Chain: could not build submit command", true);
    return;
  }
  rc = sample_chain_run_argv_(argv, 30000u, capture, sizeof capture);
  (void)unlink(cbor_path);
  (void)unlink(signed_path);
  if (rc == 0 && sample_chain_find_txid_(capture, txid, sizeof txid)) {
    n = snprintf(msg, sizeof msg,
                 "Chain: submitted on %s via kalxas.rest (tx %s)",
                 app->chain.network, txid);
    if (n > 0 && (size_t)n < sizeof msg)
      sample_message_(app, msg, false);
    return;
  }
  sample_chain_first_line_(capture, first, sizeof first);
  if (rc == 0) {
    n = snprintf(msg, sizeof msg,
                 "Chain: endpoint returned no txId; submission not "
                 "confirmed%s%s",
                 first[0] ? ": " : "", first);
  } else {
    n = snprintf(msg, sizeof msg, "Chain: submit failed (curl exit %d)%s%s", rc,
                 first[0] ? ": " : "", first);
  }
  if (n > 0 && (size_t)n < sizeof msg)
    sample_message_(app, msg, true);
}
static int
sample_chain_dialog_submit_(SampleApp *app, SampleModel *model,
                            const TimuiBorlandWorkbenchAction *action) {
  char fields[3][SAMPLE_CHAIN_PATH_BYTES];
  size_t i;
  if (!app->modal || !app->path_document)
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  for (i = 0; i < 3; ++i)
    (void)sample_copy_str_(fields[i], sizeof fields[i], app->chain.cfg_buf[i]);
  sample_remove_modal_(app, model);
  if (sample_ack_(app, model, action, true) != TIMUI_BORLAND_OK)
    return 0;
  sample_close_modal_(app);
  if (!sample_chain_network_(fields[1])) {
    char msg[256];
    int n = snprintf(msg, sizeof msg,
                     "Chain: unknown network '%s' (expected preprod, "
                     "preview, musashi or mainnet)",
                     fields[1]);
    if (n > 0 && (size_t)n < sizeof msg)
      sample_message_(app, msg, true);
    return 1;
  }
  if (app->chain.dialog_kind == SAMPLE_CHAIN_DIALOG_CONNECT) {
    char expanded[SAMPLE_CHAIN_PATH_BYTES];
    char resolved[SAMPLE_CHAIN_URL_BYTES];
    char type[64];
    char msg[640];
    int world = 0, n;
    if (!sample_chain_expand_path_(fields[0], expanded, sizeof expanded)) {
      sample_message_(app, "Chain: .skey path too long", true);
      return 1;
    }
    if (!sample_chain_validate_submit_url_(fields[1], fields[2], resolved,
                                           sizeof resolved)) {
      sample_message_(app,
                      "Chain: submit URL rejected (expected "
                      "https://<net>.kalxas.rest/api/v0/tx/submit or empty)",
                      true);
      return 1;
    }
    if (!sample_chain_validate_skey_file_(expanded, type, sizeof type,
                                          &world)) {
      sample_message_(app,
                      "Chain: .skey not found or not a valid Cardano "
                      "signing-key TextEnvelope (key never shown)",
                      true);
      return 1;
    }
    (void)sample_copy_str_(app->chain.skey_path, sizeof app->chain.skey_path,
                           expanded);
    (void)sample_copy_str_(app->chain.network, sizeof app->chain.network,
                           sample_chain_network_(fields[1])->name);
    (void)sample_copy_str_(app->chain.submit_url, sizeof app->chain.submit_url,
                           resolved);
    (void)sample_copy_str_(app->chain.key_type, sizeof app->chain.key_type,
                           type);
    app->chain.mainnet_armed = false;
    if (app->run_supported)
      sample_ed_config_save_(app);
    n = snprintf(msg, sizeof msg, "Chain: wallet %s (%s) on %s%s", expanded,
                 type, app->chain.network,
                 world ? " — WARNING: key file is group/world-readable, "
                         "use chmod 600"
                       : "");
    if (n > 0 && (size_t)n < sizeof msg)
      sample_message_(app, msg, false);
    return 1;
  }
  if (app->chain.dialog_kind == SAMPLE_CHAIN_DIALOG_DEPLOY) {
    char plutus_path[SAMPLE_CHAIN_PATH_BYTES];
    char out_path[SAMPLE_CHAIN_PATH_BYTES + 32u];
    char magic[32];
    char capture[4096];
    char first[160];
    char *argv[20];
    char msg[640];
    int rc, n;
    struct stat st;
    if (!app->chain.skey_path[0]) {
      sample_message_(app,
                      "Chain: no .skey configured — Chain > Connect "
                      "Wallet... first",
                      true);
      return 1;
    }
    {
      char type[64];
      if (!sample_chain_validate_skey_file_(app->chain.skey_path, type,
                                            sizeof type, NULL)) {
        sample_message_(app,
                        "Chain: configured .skey no longer validates — "
                        "Chain > Connect Wallet... again",
                        true);
        return 1;
      }
      (void)sample_copy_str_(app->chain.key_type, sizeof app->chain.key_type,
                             type);
    }
    if (!sample_chain_expand_path_(fields[0], plutus_path,
                                   sizeof plutus_path) ||
        stat(plutus_path, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size <= 0 ||
        st.st_size > 1024 * 1024) {
      sample_message_(app,
                      "Chain: .plutus script file not found/readable "
                      "(compile the contract and point Deploy at its .plutus)",
                      true);
      return 1;
    }
    if (!sample_chain_arg_token_ok_(fields[2])) {
      sample_message_(app,
                      "Chain: change address rejected (expected a bech32 "
                      "address with no spaces or shell metacharacters)",
                      true);
      return 1;
    }
    n = snprintf(out_path, sizeof out_path, "%s.deploy.raw.json", plutus_path);
    if (n <= 0 || (size_t)n >= sizeof out_path ||
        !sample_chain_build_deploy_argv_(plutus_path, fields[2], out_path,
                                         fields[1], magic, sizeof magic, argv,
                                         20)) {
      sample_message_(app, "Chain: could not build deploy command", true);
      return 1;
    }
    (void)sample_copy_str_(app->chain.network, sizeof app->chain.network,
                           sample_chain_network_(fields[1])->name);
    sample_message_(app, "Chain: building deploy transaction with cardano-cli...", false);
    rc = sample_chain_run_argv_(argv, 60000u, capture, sizeof capture);
    if (rc != 0) {
      sample_chain_first_line_(capture, first, sizeof first);
      n = snprintf(msg, sizeof msg,
                   "Chain: deploy build failed (exit %d)%s%s — the web "
                   "Chain dialog builds and balances the full Conway tx",
                   rc, first[0] ? ": " : "", first);
      if (n > 0 && (size_t)n < sizeof msg)
        sample_message_(app, msg, true);
      if (app->run_supported)
        sample_ed_config_save_(app);
      return 1;
    }
    sample_chain_native_submit_(app, out_path, fields[1], "");
    if (app->run_supported)
      sample_ed_config_save_(app);
    return 1;
  }
  if (!app->chain.skey_path[0]) {
    sample_message_(app,
                    "Chain: no .skey configured — Chain > Connect "
                    "Wallet... first",
                    true);
    return 1;
  }
  {
    char type[64];
    if (!sample_chain_validate_skey_file_(app->chain.skey_path, type,
                                          sizeof type, NULL)) {
      sample_message_(app,
                      "Chain: configured .skey no longer validates — "
                      "Chain > Connect Wallet... again",
                      true);
      return 1;
    }
    (void)sample_copy_str_(app->chain.key_type, sizeof app->chain.key_type,
                           type);
  }
  sample_chain_native_submit_(app, fields[0], fields[1], fields[2]);
  if (app->run_supported)
    sample_ed_config_save_(app);
  return 1;
}
static void sample_chain_status_native_(SampleApp *app) {
  char msg[640];
  int n;
  if (!app->chain.skey_path[0]) {
    sample_message_(app,
                    "Chain: no wallet connected (native .skey not set; "
                    "TURBO_WALLET_SKEY or Chain > Connect Wallet...)",
                    false);
    return;
  }
  {
    char type[64];
    const char *state = sample_chain_validate_skey_file_(
                            app->chain.skey_path, type, sizeof type, NULL)
                            ? type
                            : "not validated (missing/invalid .skey)";
    if (sample_chain_validate_skey_file_(app->chain.skey_path, type,
                                         sizeof type, NULL))
      (void)sample_copy_str_(app->chain.key_type, sizeof app->chain.key_type,
                             type);
    n = snprintf(msg, sizeof msg, "Chain: wallet %s (%s) network=%s submit=%s",
                 app->chain.skey_path, state, app->chain.network,
                 app->chain.submit_url[0] ? app->chain.submit_url
                                          : "(default)");
    if (n > 0 && (size_t)n < sizeof msg)
      sample_msg_and_log_(app, msg, false);
  }
}
#endif
static int sample_chain_command_(SampleApp *app, SampleModel *model,
                                 const TimuiBorlandWorkbenchAction *action) {
  uint64_t cmd = action->request.command_id;
#ifdef TURBO_C_NO_HOST
  (void)model;
  sample_chain_web_start_(app, cmd);
  return sample_ack_(app, model, action, true) == TIMUI_BORLAND_OK;
#else
  if (cmd == SAMPLE_CHAIN_CONNECT)
    return sample_chain_open_dialog_(app, model, action,
                                     SAMPLE_CHAIN_DIALOG_CONNECT);
  if (cmd == SAMPLE_CHAIN_SUBMIT)
    return sample_chain_open_dialog_(app, model, action,
                                     SAMPLE_CHAIN_DIALOG_SUBMIT);
  if (cmd == SAMPLE_CHAIN_DEPLOY)
    return sample_chain_open_dialog_(app, model, action,
                                     SAMPLE_CHAIN_DIALOG_DEPLOY);
  if (cmd == SAMPLE_CHAIN_INTERACT)
    return sample_chain_open_dialog_(app, model, action,
                                     SAMPLE_CHAIN_DIALOG_INTERACT);
  if (cmd == SAMPLE_CHAIN_STATUS)
    sample_chain_status_native_(app);
  else if (cmd == SAMPLE_CHAIN_DISCONNECT) {
    bool had = app->chain.skey_path[0] != '\0';
    app->chain.skey_path[0] = '\0';
    app->chain.key_type[0] = '\0';
    app->chain.mainnet_armed = false;
    app->chain.armed_tx[0] = '\0';
    if (had && app->run_supported)
      sample_ed_config_save_(app);
    sample_message_(app,
                    had ? "Chain: wallet disconnected (.skey path cleared)"
                        : "Chain: no wallet connected",
                    false);
  }
  return sample_ack_(app, model, action, true) == TIMUI_BORLAND_OK;
#endif
}
static int sample_check_command_(SampleApp *app, SampleModel *model,
                                 const TimuiBorlandWorkbenchAction *action) {
  uint64_t cmd = action->request.command_id;
  if (!sample_check_family_(app))
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  if (cmd == SAMPLE_CHECK_CHECKED)
    sample_check_set_(app, SAMPLE_CHECK_CHECKED);
  else if (cmd == SAMPLE_CHECK_UNCHECKED)
    sample_check_set_(app, SAMPLE_CHECK_UNCHECKED);
  else
    sample_check_set_(app, app->check_mode == SAMPLE_CHECK_UNCHECKED
                               ? SAMPLE_CHECK_CHECKED
                               : SAMPLE_CHECK_UNCHECKED);
  return sample_ack_(app, model, action, true) == TIMUI_BORLAND_OK;
}
static int sample_theme_command_(SampleApp *app, SampleModel *model,
                                 const TimuiBorlandWorkbenchAction *action) {
  uint64_t cmd = action->request.command_id;
  if (cmd == SAMPLE_THEME_COBALT)
    sample_theme_set_(app, SAMPLE_THEME_COBALT_ID);
  else if (cmd == SAMPLE_THEME_AMBER)
    sample_theme_set_(app, SAMPLE_THEME_AMBER_ID);
  else if (cmd == SAMPLE_THEME_EMERALD)
    sample_theme_set_(app, SAMPLE_THEME_EMERALD_ID);
  else if (cmd == SAMPLE_CRT_TOGGLE)
    sample_crt_toggle_(app);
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
      ok = sample_model_(app, &model) &&
           sample_open_path_(app, &model, &action, action.request.bytes, false);
    else if (action.request.kind == TIMUI_BORLAND_WORKBENCH_SEARCH)
      ok = sample_model_(app, &model) &&
           sample_search_open_(app, &model, &action, &owned);
    else if (action.request.kind == TIMUI_BORLAND_WORKBENCH_CLOSE) {
      ok = sample_model_(app, &model) &&
           (app->tool_document && action.request.document_id == app->tool_id
                ? sample_tool_close_(app, &model, &action)
                : sample_close_(app, &model, &action));
    } else if (action.request.kind == TIMUI_BORLAND_WORKBENCH_COMMAND) {
      uint64_t cmd = action.request.command_id;
      if (cmd == SAMPLE_CANCEL)
        ok = turbo_c_job_cancel(&app->job, timui_now_ms()) == TURBO_C_OK;
      else if (!sample_model_(app, &model))
        ok = 0;
      else if (sample_dock_command_(cmd))
        ok = sample_dock_toggle_(app, &model, &action);
      else if (cmd == SAMPLE_CHECK_CHECKED || cmd == SAMPLE_CHECK_UNCHECKED ||
               cmd == SAMPLE_CHECK_TOGGLE)
        ok = sample_check_command_(app, &model, &action);
      else if (cmd == SAMPLE_OPEN_ACCEPT) {
        if (app->about_visible)
          ok = sample_close_(app, &model, &action);
        else if (app->outline.visible)
          ok = sample_outline_submit_(app, &model, &action);
        else if (app->search.request)
          ok = sample_search_submit_(app, &model, &action, true);
        else if (app->save_as.snapshot)
          ok = sample_save_as_submit_(app, &model, &action);
        else if (app->chain.dialog_visible)
          ok = sample_chain_dialog_submit_(app, &model, &action);
        else if (app->ed.config_visible)
          ok = sample_configure_ed_submit_(app, &model, &action);
        else
          ok = sample_accept_path_(app, &model, &action);
      } else if (cmd == SAMPLE_QUIT) {
        bool confirmed = sample_confirm_quit_(app) != 0;
        ok = sample_ack_(app, &model, &action, confirmed) == TIMUI_BORLAND_OK;
        if (ok && confirmed)
          app->done = true;
      } else {
        static const struct {
          uint64_t id;
          int (*fn)(SampleApp *, SampleModel *,
                    const TimuiBorlandWorkbenchAction *);
        } kCmds[] = {{SAMPLE_MODAL_CANCEL, sample_close_},
                     {SAMPLE_OPEN, sample_open_dialog_},
                     {SAMPLE_SAVE_AS, sample_save_as_open_},
                     {SAMPLE_STACK, sample_stack_},
                     {SAMPLE_HELP, sample_help_},
                     {SAMPLE_ABOUT, sample_about_},
                     {SAMPLE_ASK_ED, sample_ask_ed_open_},
                     {SAMPLE_CONFIGURE_ED, sample_configure_ed_open_},
                     {SAMPLE_CONSOLE, sample_console_toggle_},
                     {SAMPLE_COMPLETE, sample_complete_open_},
                     {SAMPLE_GOTO_DEF, sample_goto_def_},
                     {SAMPLE_HOVER, sample_hover_},
                     {SAMPLE_QUICK_FIX, sample_quick_fix_},
                     {SAMPLE_OUTLINE, sample_outline_open_},
                     {SAMPLE_DBG_BREAKPOINT, sample_dbg_breakpoint_toggle_},
                     {SAMPLE_REOPEN, sample_reopen_},
                     {SAMPLE_EXPORT_BUNDLE, sample_export_bundle_},
                     {SAMPLE_THEME_COBALT, sample_theme_command_},
                     {SAMPLE_THEME_AMBER, sample_theme_command_},
                     {SAMPLE_THEME_EMERALD, sample_theme_command_},
                     {SAMPLE_CRT_TOGGLE, sample_theme_command_},
                     {SAMPLE_CHAIN_CONNECT, sample_chain_command_},
                     {SAMPLE_CHAIN_SUBMIT, sample_chain_command_},
                     {SAMPLE_CHAIN_DEPLOY, sample_chain_command_},
                     {SAMPLE_CHAIN_INTERACT, sample_chain_command_},
                     {SAMPLE_CHAIN_STATUS, sample_chain_command_},
                     {SAMPLE_CHAIN_DISCONNECT, sample_chain_command_},
                     {SAMPLE_HANDOFF_IMPORT, sample_handoff_import_cmd_}};
        for (size_t i = 0; i < sizeof(kCmds) / sizeof(kCmds[0]); ++i)
          if (kCmds[i].id == cmd) {
            ok = kCmds[i].fn(app, &model, &action);
            break;
          }
      }
    }
    timui_borland_workbench_action_release(&owned);
    if (!ok)
      return 0;
  }
  return 1;
}
#endif
