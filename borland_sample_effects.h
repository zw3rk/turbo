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
/* --- Chain menu + unified 4-tab dialog actions ---------------------------
 * Web (TURBO_C_NO_HOST): buttons start tool-host jobs (chain-* verbs with
 * structured params); JS executes the CIP-30 / browser-worker / Conway
 * builders and returns key=value results that sample_job_poll_ applies to
 * app->chain. There is NO HTML dialog. Native: the same dialog state
 * drives .skey validation and bounded cardano-cli/curl argv execution
 * (never a shell). Key material is never copied, stored, or logged. */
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
static void sample_chain_note_(SampleApp *app, const char *msg, bool failed) {
  sample_msg_and_log_(app, msg, failed);
  sample_chain_set_status_(app, msg, failed);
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
  char msg[640];
  int rc, n;
  struct stat st;
  if (!sample_chain_expand_path_(tx_path_in, tx_path, sizeof tx_path) ||
      !sample_chain_expand_path_(app->chain.skey_path, skey_path,
                                 sizeof skey_path)) {
    sample_chain_note_(app, "Chain: path too long", true);
    return;
  }
  if (stat(tx_path, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size <= 0 ||
      st.st_size > 512 * 1024) {
    sample_chain_note_(app,
                       "Chain: unsigned tx file not found/readable (expected "
                       ".raw/.cbor/TextEnvelope tx JSON)",
                       true);
    return;
  }
  if (!sample_chain_validate_submit_url_(network_in, url_in, resolved_url,
                                         sizeof resolved_url)) {
    sample_chain_note_(app,
                       "Chain: submit URL rejected (expected "
                       "https://<net>.kalxas.rest/api/v0/tx/submit)",
                       true);
    return;
  }
  (void)sample_copy_str_(app->chain.network, sizeof app->chain.network,
                         sample_chain_network_(network_in)->name);
  (void)sample_copy_str_(app->chain.submit_url, sizeof app->chain.submit_url,
                         resolved_url);
  n = snprintf(signed_path, sizeof signed_path, "%s.signed.json", tx_path);
  if (n <= 0 || (size_t)n >= sizeof signed_path) {
    sample_chain_note_(app, "Chain: signed tx path too long", true);
    return;
  }
  if (!sample_chain_build_sign_argv_(tx_path, skey_path, signed_path,
                                     app->chain.network, magic, sizeof magic,
                                     argv, 16)) {
    sample_chain_note_(app, "Chain: could not build signing command", true);
    return;
  }
  sample_chain_note_(app, "Chain: signing with cardano-cli (.skey)...", false);
  rc = sample_chain_run_argv_(argv, 30000u, capture, sizeof capture);
  if (rc != 0) {
    sample_chain_first_line_(capture, first, sizeof first);
    (void)unlink(signed_path);
    if (rc == 127)
      sample_chain_note_(app,
                         "Chain: cardano-cli not found in PATH — install it "
                         "to sign with a .skey natively",
                         true);
    else {
      n = snprintf(msg, sizeof msg, "Chain: signing failed (exit %d)%s%s", rc,
                   first[0] ? ": " : "", first);
      if (n > 0 && (size_t)n < sizeof msg)
        sample_chain_note_(app, msg, true);
    }
    return;
  }
  if (!sample_chain_extract_cbor_hex_(signed_path, hex_buf, sizeof hex_buf) ||
      !sample_chain_hex_write_file_(hex_buf, cbor_path, sizeof cbor_path)) {
    (void)unlink(signed_path);
    sample_chain_note_(
        app, "Chain: signed tx did not carry CBOR hex; not submitted", true);
    return;
  }
  memset(hex_buf, 0, sizeof hex_buf);
  if (!sample_chain_build_curl_argv_(cbor_path, resolved_url, argv, 16)) {
    (void)unlink(cbor_path);
    (void)unlink(signed_path);
    sample_chain_note_(app, "Chain: could not build submit command", true);
    return;
  }
  rc = sample_chain_run_argv_(argv, 30000u, capture, sizeof capture);
  (void)unlink(cbor_path);
  (void)unlink(signed_path);
  if (rc == 0 && sample_chain_find_txid_(capture, txid, sizeof txid)) {
    n = snprintf(msg, sizeof msg,
                 "Chain: submitted on %s via kalxas.rest (tx %s)",
                 app->chain.network, txid);
    if (n > 0 && (size_t)n < sizeof msg) {
      sample_chain_note_(app, msg, false);
      (void)sample_copy_str_(app->chain.deployed_tx,
                             sizeof app->chain.deployed_tx, txid);
    }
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
    sample_chain_note_(app, msg, true);
}
/* Write a PlutusData JSON datum/redeemer file from a dialog spec
 * (unit / integer / bytes:<hex> / raw JSON object). Bounded; the file is
 * a /tmp mkstemp the caller unlinks. Returns 1 on success. */
static int sample_chain_write_datum_(const char *spec, char *path_out,
                                     size_t cap) {
  char tmpl[] = "/tmp/turbo-chain-datum-XXXXXX";
  char content[600];
  const char *s = spec ? spec : "";
  int fd, n;
  size_t len, i;
  while (*s == ' ' || *s == '\t')
    ++s;
  len = strlen(s);
  while (len && (s[len - 1u] == ' ' || s[len - 1u] == '\t' ||
                 s[len - 1u] == '\r' || s[len - 1u] == '\n'))
    --len;
  for (i = 0; i < len; ++i)
    if ((unsigned char)s[i] < 0x20u || (unsigned char)s[i] == 0x7fu)
      return 0;
  if (!len || (len == 4u && !memcmp(s, "unit", 4u))) {
    n = snprintf(content, sizeof content, "{\"constructor\":0,\"fields\":[]}");
  } else if (s[0] == '{') {
    if (len >= sizeof content)
      return 0;
    memcpy(content, s, len);
    content[len] = '\0';
    n = (int)len;
  } else if (len > 6u && !memcmp(s, "bytes:", 6u)) {
    size_t hlen = len - 6u;
    if ((hlen & 1u) || !sample_chain_is_hex_(s + 6, hlen) ||
        hlen + 24u >= sizeof content)
      return 0;
    n = snprintf(content, sizeof content, "{\"bytes\":\"");
    if (n > 0) {
      memcpy(content + n, s + 6, hlen);
      n += (int)hlen;
      n += snprintf(content + n, sizeof content - (size_t)n, "\"}");
    }
  } else {
    size_t j = (s[0] == '-') ? 1u : 0u;
    int ok = j < len;
    for (; j < len; ++j)
      if (s[j] < '0' || s[j] > '9')
        ok = 0;
    if (!ok || len + 16u >= sizeof content)
      return 0;
    n = snprintf(content, sizeof content, "{\"int\":");
    if (n > 0) {
      memcpy(content + n, s, len);
      n += (int)len;
      n += snprintf(content + n, sizeof content - (size_t)n, "}");
    }
  }
  if (n <= 0 || (size_t)n >= sizeof content)
    return 0;
  fd = mkstemp(tmpl);
  if (fd < 0 || !sample_chain_copy_(path_out, cap, tmpl)) {
    if (fd >= 0) {
      close(fd);
      unlink(tmpl);
    }
    return 0;
  }
  if (write(fd, content, (size_t)n) != n) {
    close(fd);
    unlink(tmpl);
    return 0;
  }
  return close(fd) == 0;
}
static int sample_chain_validate_skey_state_(SampleApp *app) {
  char type[64];
  char expanded[SAMPLE_CHAIN_PATH_BYTES];
  if (!app->chain.skey_path[0] ||
      !sample_chain_expand_path_(app->chain.skey_path, expanded,
                                 sizeof expanded) ||
      !sample_chain_validate_skey_file_(expanded, type, sizeof type, NULL))
    return 0;
  (void)sample_copy_str_(app->chain.key_type, sizeof app->chain.key_type, type);
  return 1;
}
/* Build argv from a parsed compiler command: tokens, verb inserted after
 * the first token (the start_verb compile shape), then file [+ -o out].
 * Pointers borrow `cmd` (kept alive by the caller during the sync run). */
static int sample_chain_cli_argv_(TurboCCommand *cmd, const char *verb,
                                  const char *file, const char *out,
                                  char **argv, int cap) {
  int i = 0;
  size_t j;
  if (!cmd || !cmd->argc || !verb || !file || !argv || cap < 8)
    return 0;
  argv[i++] = (char *)turbo_c_command_arg(cmd, 0);
  argv[i++] = (char *)verb;
  for (j = 1; j < cmd->argc; ++j) {
    if (i + 2 >= cap)
      return 0;
    argv[i++] = (char *)turbo_c_command_arg(cmd, j);
  }
  argv[i++] = (char *)file;
  if (out) {
    argv[i++] = (char *)"-o";
    argv[i++] = (char *)out;
  }
  argv[i] = NULL;
  return i;
}
static void sample_chain_native_compile_(SampleApp *app) {
  const char *file =
      app->file_count && app->files[0].path[0] ? app->files[0].path : NULL;
  const SampleLanguageProfile *lang;
  TurboCCommand cmd;
  char out_path[SAMPLE_CHAIN_PATH_BYTES];
  static char capture[16384];
  char first[160];
  char msg[512];
  char *argv[TURBO_C_ARGC_MAX + 5u];
  int argc, rc, n;
  unsigned long flat = 0;
  unsigned long long cpu = 0, mem = 0;
  if (!file) {
    sample_chain_note_(app, "Chain: no active contract file to compile", true);
    return;
  }
  lang = sample_app_language_(app, file);
  if (!lang ||
      turbo_c_command_parse(sample_lang_compiler_(lang), NULL, &cmd) !=
          TURBO_C_OK ||
      !cmd.argc) {
    sample_chain_note_(app, "Chain: compiler unavailable for this buffer",
                       true);
    return;
  }
  if (!sample_compile_output_path_(lang, file, out_path, sizeof out_path)) {
    n = snprintf(out_path, sizeof out_path, "%s.uplc", file);
    if (n <= 0 || (size_t)n >= sizeof out_path) {
      sample_chain_note_(app, "Chain: compile output path too long", true);
      return;
    }
  }
  argc = sample_chain_cli_argv_(
      &cmd, lang->compile_verb ? lang->compile_verb : "compile", file, out_path,
      argv, (int)(sizeof argv / sizeof argv[0]));
  if (!argc) {
    sample_chain_note_(app, "Chain: could not build compile command", true);
    return;
  }
  sample_chain_note_(app, "Chain: compiling active buffer...", false);
  rc = sample_chain_run_argv_(argv, 60000u, capture, sizeof capture - 1u);
  if (rc != 0) {
    sample_chain_first_line_(capture, first, sizeof first);
    if (rc == 127)
      sample_chain_note_(app,
                         "Chain: compiler not found in PATH — install the "
                         "CABOL CLI to compile natively",
                         true);
    else {
      n = snprintf(msg, sizeof msg, "Chain: compile failed (exit %d)%s%s", rc,
                   first[0] ? ": " : "", first);
      if (n > 0 && (size_t)n < sizeof msg)
        sample_chain_note_(app, msg, true);
    }
    return;
  }
  if (sample_chain_cli_argv_(&cmd, "cost", file, NULL, argv,
                             (int)(sizeof argv / sizeof argv[0])) &&
      sample_chain_run_argv_(argv, 60000u, capture, sizeof capture - 1u) == 0 &&
      sample_metrics_parse_(capture, strlen(capture), &flat, &cpu, &mem) &&
      flat)
    app->chain.flat_bytes = flat;
  {
    const char *base = strrchr(file, '/');
    const char *lid = lang->lsp_language_id ? lang->lsp_language_id
                      : lang->name          ? lang->name
                                            : "";
    (void)sample_copy_str_(app->chain.contract_file,
                           sizeof app->chain.contract_file,
                           base ? base + 1 : file);
    (void)sample_copy_str_(app->chain.contract_lang,
                           sizeof app->chain.contract_lang, lid);
  }
  n = snprintf(msg, sizeof msg,
               "Chain: compiled %s%s%s — script hash derives from the "
               ".plutus at deploy (web dialog shows it live)",
               app->chain.contract_file, app->chain.flat_bytes ? " (" : "",
               app->chain.flat_bytes ? "" : "");
  if (app->chain.flat_bytes) {
    char m2[512];
    int n2 = snprintf(m2, sizeof m2,
                      "Chain: compiled %s (%lu B flat) — "
                      "script hash derives from .plutus",
                      app->chain.contract_file, app->chain.flat_bytes);
    if (n2 > 0 && (size_t)n2 < sizeof m2)
      sample_chain_note_(app, m2, false);
  } else if (n > 0 && (size_t)n < sizeof msg)
    sample_chain_note_(app, msg, false);
}
static void sample_chain_native_cek_(SampleApp *app) {
  const char *file =
      app->file_count && app->files[0].path[0] ? app->files[0].path : NULL;
  const SampleLanguageProfile *lang;
  TurboCCommand cmd;
  static char capture[16384];
  char *argv[TURBO_C_ARGC_MAX + 8u];
  char first[160];
  char msg[512];
  unsigned long flat = 0;
  unsigned long long cpu = 0, mem = 0;
  int argc, rc, n;
  if (!file) {
    sample_chain_note_(app, "Chain: no active contract file to evaluate", true);
    return;
  }
  lang = sample_app_language_(app, file);
  if (!lang ||
      turbo_c_command_parse(sample_lang_compiler_(lang), NULL, &cmd) !=
          TURBO_C_OK ||
      !cmd.argc) {
    sample_chain_note_(app, "Chain: compiler unavailable for CEK test", true);
    return;
  }
  argc = sample_chain_cli_argv_(&cmd, "eval", file, NULL, argv,
                                (int)(sizeof argv / sizeof argv[0]));
  if (argc)
    argv[argc++] = (char *)"--datum";
  if (argc)
    argv[argc++] = app->chain.f_buf[SAMPLE_CHAIN_F_SPEND_DATUM];
  if (argc)
    argv[argc++] = (char *)"--redeemer";
  if (argc) {
    argv[argc++] = app->chain.f_buf[SAMPLE_CHAIN_F_REDEEMER];
    argv[argc] = NULL;
  }
  sample_chain_note_(app, "Chain: evaluating locally (CEK)...", false);
  rc = argc ? sample_chain_run_argv_(argv, 60000u, capture, sizeof capture - 1u)
            : -1;
  if ((rc != 0 ||
       !sample_metrics_parse_(capture, strlen(capture), &flat, &cpu, &mem)) &&
      sample_chain_cli_argv_(&cmd, "cost", file, NULL, argv,
                             (int)(sizeof argv / sizeof argv[0])) &&
      sample_chain_run_argv_(argv, 60000u, capture, sizeof capture - 1u) == 0 &&
      sample_metrics_parse_(capture, strlen(capture), &flat, &cpu, &mem))
    rc = 0;
  if (sample_metrics_parse_(capture, strlen(capture), &flat, &cpu, &mem)) {
    app->chain.cek_cpu = cpu;
    app->chain.cek_mem = mem;
    app->chain.cek_valid = true;
    (void)sample_copy_str_(app->chain.cek_verdict,
                           sizeof app->chain.cek_verdict,
                           rc == 0 ? "accept" : "reject");
    n = snprintf(msg, sizeof msg, "CEK %s · cpu=%llu mem=%llu (native eval)",
                 rc == 0 ? "ACCEPT" : "REJECT", cpu, mem);
    if (n > 0 && (size_t)n < sizeof msg)
      sample_chain_note_(app, msg, rc != 0);
    return;
  }
  sample_chain_first_line_(capture, first, sizeof first);
  n = snprintf(msg, sizeof msg, "Chain: CEK eval failed%s%s",
               first[0] ? ": " : "", first);
  if (n > 0 && (size_t)n < sizeof msg)
    sample_chain_note_(app, msg, true);
}
static void sample_chain_native_export_(SampleApp *app) {
  const char *file =
      app->file_count && app->files[0].path[0] ? app->files[0].path : NULL;
  const SampleLanguageProfile *lang;
  TurboCCommand cmd;
  static char capture[32768];
  char out_path[SAMPLE_CHAIN_PATH_BYTES];
  char first[160];
  char msg[640];
  char *argv[TURBO_C_ARGC_MAX + 6u];
  const char *base;
  size_t stem;
  int argc, n;
  if (!file) {
    sample_chain_note_(app, "Chain: no active contract file to export", true);
    return;
  }
  lang = sample_app_language_(app, file);
  if (!lang ||
      turbo_c_command_parse(sample_lang_compiler_(lang), NULL, &cmd) !=
          TURBO_C_OK ||
      !cmd.argc) {
    sample_chain_note_(app, "Chain: compiler unavailable for .plutus export",
                       true);
    return;
  }
  base = strrchr(file, '/');
  base = base ? base + 1 : file;
  stem = strlen(base);
  while (stem && base[stem - 1u] != '.')
    --stem;
  if (stem)
    --stem;
  n = snprintf(out_path, sizeof out_path, "%.*s.plutus", (int)stem, base);
  if (n <= 0 || (size_t)n >= sizeof out_path) {
    sample_chain_note_(app, "Chain: .plutus path too long", true);
    return;
  }
  /* Preferred: `<cli> blueprint FILE -o out.plutus` (writes CIP-57 JSON).
   * Fallback: blueprint to stdout, or compile --blueprint. */
  argc = sample_chain_cli_argv_(&cmd, "blueprint", file, out_path, argv,
                                (int)(sizeof argv / sizeof argv[0]));
  if (argc &&
      sample_chain_run_argv_(argv, 60000u, capture, sizeof capture - 1u) == 0) {
    FILE *fp = fopen(out_path, "rb");
    if (fp) {
      char probe[4096];
      size_t got = fread(probe, 1u, sizeof probe - 1u, fp);
      probe[got] = '\0';
      fclose(fp);
      if (strstr(probe, "cborHex")) {
        n = snprintf(msg, sizeof msg, "Chain: exported %s (blueprint)",
                     out_path);
        if (n > 0 && (size_t)n < sizeof msg)
          sample_chain_note_(app, msg, false);
        sample_chain_set_field_(app, SAMPLE_CHAIN_F_DEPLOY_PLUTUS, out_path);
        return;
      }
      (void)unlink(out_path);
    }
  }
  if (sample_chain_cli_argv_(&cmd, "blueprint", file, NULL, argv,
                             (int)(sizeof argv / sizeof argv[0])) &&
      sample_chain_run_argv_(argv, 60000u, capture, sizeof capture - 1u) == 0 &&
      strstr(capture, "cborHex")) {
    FILE *fp = fopen(out_path, "wb");
    if (!fp) {
      sample_chain_note_(app, "Chain: cannot write .plutus file", true);
      return;
    }
    (void)fwrite(capture, 1u, strlen(capture), fp);
    (void)fclose(fp);
    n = snprintf(msg, sizeof msg, "Chain: exported %s (blueprint)", out_path);
    if (n > 0 && (size_t)n < sizeof msg)
      sample_chain_note_(app, msg, false);
    sample_chain_set_field_(app, SAMPLE_CHAIN_F_DEPLOY_PLUTUS, out_path);
    return;
  }
  sample_chain_first_line_(capture, first, sizeof first);
  n = snprintf(msg, sizeof msg,
               "Chain: CLI produced no .plutus (blueprint)%s%s",
               first[0] ? ": " : "", first);
  if (n > 0 && (size_t)n < sizeof msg)
    sample_chain_note_(app, msg, true);
}
static void sample_chain_native_connect_(SampleApp *app) {
  char expanded[SAMPLE_CHAIN_PATH_BYTES];
  char resolved[SAMPLE_CHAIN_URL_BYTES];
  char type[64];
  char msg[640];
  int world = 0, n;
  if (!sample_chain_expand_path_(app->chain.f_buf[SAMPLE_CHAIN_F_SKEY],
                                 expanded, sizeof expanded)) {
    sample_chain_note_(app, "Chain: .skey path too long", true);
    return;
  }
  if (!sample_chain_validate_submit_url_(
          app->chain.network, app->chain.f_buf[SAMPLE_CHAIN_F_SUBMIT_URL],
          resolved, sizeof resolved)) {
    sample_chain_note_(app,
                       "Chain: submit URL rejected (expected "
                       "https://<net>.kalxas.rest/api/v0/tx/submit or empty)",
                       true);
    return;
  }
  if (!sample_chain_validate_skey_file_(expanded, type, sizeof type, &world)) {
    sample_chain_note_(app,
                       "Chain: .skey not found or not a valid Cardano "
                       "signing-key TextEnvelope (key never shown)",
                       true);
    return;
  }
  (void)sample_copy_str_(app->chain.skey_path, sizeof app->chain.skey_path,
                         expanded);
  (void)sample_copy_str_(app->chain.submit_url, sizeof app->chain.submit_url,
                         resolved);
  (void)sample_copy_str_(app->chain.key_type, sizeof app->chain.key_type, type);
  app->chain.wallet_connected = true;
  (void)sample_copy_str_(app->chain.wallet_name, sizeof app->chain.wallet_name,
                         "Native .skey");
  (void)sample_copy_str_(app->chain.wallet_id, sizeof app->chain.wallet_id,
                         "skey");
  app->chain.mainnet_armed = false;
  app->chain.armed_tx[0] = '\0';
  if (app->run_supported)
    sample_ed_config_save_(app);
  n = snprintf(msg, sizeof msg, "Chain: wallet %s (%s) on %s%s", expanded, type,
               app->chain.network,
               world ? " — WARNING: key file is group/world-readable, use "
                       "chmod 600"
                     : "");
  if (n > 0 && (size_t)n < sizeof msg)
    sample_chain_note_(app, msg, false);
}
static void sample_chain_native_deploy_(SampleApp *app) {
  char plutus_path[SAMPLE_CHAIN_PATH_BYTES];
  char out_path[SAMPLE_CHAIN_PATH_BYTES + 32u];
  char datum_path[SAMPLE_CHAIN_PATH_BYTES];
  char txout[SAMPLE_CHAIN_PATH_BYTES];
  char magic[32];
  char capture[4096];
  char first[160];
  char *argv[24];
  char msg[640];
  int rc, n, i = 0;
  struct stat st;
  unsigned long long lovelace = 2000000ull;
  const SampleChainNetwork *net = sample_chain_network_(app->chain.network);
  if (!sample_chain_validate_skey_state_(app)) {
    sample_chain_note_(app,
                       "Chain: no valid .skey configured — Wallet tab sends "
                       "natively",
                       true);
    return;
  }
  if (!sample_chain_expand_path_(app->chain.f_buf[SAMPLE_CHAIN_F_DEPLOY_PLUTUS],
                                 plutus_path, sizeof plutus_path) ||
      stat(plutus_path, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size <= 0 ||
      st.st_size > 1024 * 1024) {
    sample_chain_note_(app,
                       "Chain: .plutus script file not found/readable "
                       "(Export .plutus or Recompile first)",
                       true);
    return;
  }
  if (!sample_chain_arg_token_ok_(
          app->chain.f_buf[SAMPLE_CHAIN_F_DEPLOY_CHANGE])) {
    sample_chain_note_(app,
                       "Chain: change address rejected (expected a bech32 "
                       "address with no spaces or shell metacharacters)",
                       true);
    return;
  }
  if (!net) {
    sample_chain_note_(app, "Chain: unknown network", true);
    return;
  }
  datum_path[0] = '\0';
  if (app->chain.deploy_mode == 0) {
    if (!sample_chain_ada_to_lovelace_(app->chain.f_buf[SAMPLE_CHAIN_F_AMOUNT],
                                       &lovelace) ||
        !lovelace ||
        !sample_chain_write_datum_(
            app->chain.f_buf[SAMPLE_CHAIN_F_DEPLOY_DATUM], datum_path,
            sizeof datum_path)) {
      sample_chain_note_(app,
                         "Chain: Amount/Datum rejected for Lock deploy "
                         "(expected ADA amount and unit/integer/JSON datum)",
                         true);
      return;
    }
    n = snprintf(txout, sizeof txout, "%s+%llu",
                 app->chain.f_buf[SAMPLE_CHAIN_F_DEPLOY_CHANGE], lovelace);
    if (n <= 0 || (size_t)n >= sizeof txout ||
        !sample_chain_arg_token_ok_(txout)) {
      (void)unlink(datum_path);
      sample_chain_note_(app, "Chain: lock output rejected", true);
      return;
    }
    argv[i++] = (char *)"cardano-cli";
    argv[i++] = (char *)"conway";
    argv[i++] = (char *)"transaction";
    argv[i++] = (char *)"build";
    argv[i++] = (char *)"--tx-out";
    argv[i++] = txout;
    argv[i++] = (char *)"--tx-out-datum-file";
    argv[i++] = datum_path;
    argv[i++] = (char *)"--change-address";
    argv[i++] = app->chain.f_buf[SAMPLE_CHAIN_F_DEPLOY_CHANGE];
  } else {
    argv[i++] = (char *)"cardano-cli";
    argv[i++] = (char *)"conway";
    argv[i++] = (char *)"transaction";
    argv[i++] = (char *)"build";
    argv[i++] = (char *)"--tx-out-reference-script-file";
    argv[i++] = plutus_path;
    argv[i++] = (char *)"--tx-out";
    argv[i++] = app->chain.f_buf[SAMPLE_CHAIN_F_DEPLOY_CHANGE];
    argv[i++] = (char *)"--change-address";
    argv[i++] = app->chain.f_buf[SAMPLE_CHAIN_F_DEPLOY_CHANGE];
  }
  n = snprintf(magic, sizeof magic, "%lu", net->network_magic);
  if (n <= 0 || (size_t)n >= sizeof magic || i + 6 >= 24 ||
      (size_t)snprintf(out_path, sizeof out_path, "%s.deploy.raw.json",
                       plutus_path) >= sizeof out_path ||
      !sample_chain_arg_token_ok_(out_path)) {
    if (datum_path[0])
      (void)unlink(datum_path);
    sample_chain_note_(app, "Chain: deploy output path rejected", true);
    return;
  }
  argv[i++] = (char *)"--out-file";
  argv[i++] = out_path;
  if (net->network_id == 1) {
    argv[i++] = (char *)"--mainnet";
  } else {
    argv[i++] = (char *)"--testnet-magic";
    argv[i++] = magic;
  }
  argv[i] = NULL;
  sample_chain_note_(app,
                     "Chain: building deploy transaction with "
                     "cardano-cli...",
                     false);
  rc = sample_chain_run_argv_(argv, 60000u, capture, sizeof capture);
  if (rc != 0) {
    sample_chain_first_line_(capture, first, sizeof first);
    if (datum_path[0])
      (void)unlink(datum_path);
    n = snprintf(msg, sizeof msg, "Chain: deploy build failed (exit %d)%s%s",
                 rc, first[0] ? ": " : "", first);
    if (n > 0 && (size_t)n < sizeof msg)
      sample_chain_note_(app, msg, true);
    return;
  }
  if (datum_path[0])
    (void)unlink(datum_path);
  sample_chain_native_submit_(app, out_path, app->chain.network,
                              app->chain.f_buf[SAMPLE_CHAIN_F_SUBMIT_URL]);
  (void)unlink(out_path);
  if (app->run_supported)
    sample_ed_config_save_(app);
}
static void sample_chain_native_spend_(SampleApp *app) {
  char plutus_path[SAMPLE_CHAIN_PATH_BYTES];
  char datum_path[SAMPLE_CHAIN_PATH_BYTES],
      redeemer_path[SAMPLE_CHAIN_PATH_BYTES];
  char out_path[SAMPLE_CHAIN_PATH_BYTES + 32u];
  char magic[32];
  char capture[4096];
  char first[160];
  char *argv[24];
  char msg[640];
  const char *dest = app->chain.f_buf[SAMPLE_CHAIN_F_RECIPIENT];
  struct stat st;
  int rc, n;
  if (!sample_chain_validate_skey_state_(app)) {
    sample_chain_note_(app,
                       "Chain: no valid .skey configured — Wallet tab sends "
                       "natively",
                       true);
    return;
  }
  if (!sample_chain_expand_path_(app->chain.f_buf[SAMPLE_CHAIN_F_DEPLOY_PLUTUS],
                                 plutus_path, sizeof plutus_path) ||
      stat(plutus_path, &st) != 0 || !S_ISREG(st.st_mode)) {
    sample_chain_note_(
        app, "Chain: .plutus file not found (Export .plutus first)", true);
    return;
  }
  if (!dest[0])
    dest = app->chain.f_buf[SAMPLE_CHAIN_F_DEPLOY_CHANGE];
  if (!sample_chain_arg_token_ok_(app->chain.f_buf[SAMPLE_CHAIN_F_UTXO]) ||
      !sample_chain_arg_token_ok_(dest) ||
      !sample_chain_write_datum_(app->chain.f_buf[SAMPLE_CHAIN_F_SPEND_DATUM],
                                 datum_path, sizeof datum_path) ||
      !sample_chain_write_datum_(app->chain.f_buf[SAMPLE_CHAIN_F_REDEEMER],
                                 redeemer_path, sizeof redeemer_path)) {
    sample_chain_note_(app,
                       "Chain: UTxO/destination/datum/redeemer rejected "
                       "(expected txHash#index, bech32, unit/integer/JSON)",
                       true);
    return;
  }
  n = snprintf(out_path, sizeof out_path, "%s.spend.raw.json", datum_path);
  if (n <= 0 || (size_t)n >= sizeof out_path ||
      !sample_chain_build_spend_argv_(app->chain.f_buf[SAMPLE_CHAIN_F_UTXO],
                                      plutus_path, redeemer_path, datum_path,
                                      dest, out_path, app->chain.network, magic,
                                      sizeof magic, argv, 24)) {
    sample_chain_note_(app, "Chain: could not build spend command", true);
    (void)unlink(datum_path);
    (void)unlink(redeemer_path);
    return;
  }
  sample_chain_note_(app,
                     "Chain: building spend transaction with "
                     "cardano-cli...",
                     false);
  rc = sample_chain_run_argv_(argv, 60000u, capture, sizeof capture);
  (void)unlink(datum_path);
  (void)unlink(redeemer_path);
  if (rc != 0) {
    sample_chain_first_line_(capture, first, sizeof first);
    n = snprintf(msg, sizeof msg, "Chain: spend build failed (exit %d)%s%s", rc,
                 first[0] ? ": " : "", first);
    if (n > 0 && (size_t)n < sizeof msg)
      sample_chain_note_(app, msg, true);
    (void)unlink(out_path);
    return;
  }
  sample_chain_native_submit_(app, out_path, app->chain.network,
                              app->chain.f_buf[SAMPLE_CHAIN_F_SUBMIT_URL]);
  (void)unlink(out_path);
}
static void sample_chain_status_native_(SampleApp *app) {
  char msg[640];
  int n;
  if (!app->chain.skey_path[0]) {
    sample_chain_note_(app,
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
      sample_chain_note_(app, msg, false);
  }
}
#endif
#ifdef TURBO_C_NO_HOST
/* Start a chain-* tool-host job with structured dialog params. Returns 1
 * when the job is in flight (result applies via sample_job_poll_). */
static int sample_chain_web_start_(SampleApp *app, const char *verb, int act) {
  char params[3072];
  char lovelace[32];
  size_t used = 0;
  const char *file =
      app->file_count && app->files[0].path[0] ? app->files[0].path : "chain";
  unsigned long long love = 0;
  TurboCJobOptions options = {
      (!strcmp(verb, "chain-compile") || !strcmp(verb, "chain-test-cek"))
          ? 120000u
      : (!strcmp(verb, "chain-status") || !strcmp(verb, "chain-disconnect") ||
         !strcmp(verb, "chain-discover") ||
         !strcmp(verb, "chain-export-plutus"))
          ? 60000u
          : 300000u,
      80, TURBO_C_OUTPUT_BYTES};
  TurboCResult r;
  params[0] = '\0';
  if (app->job.state != TURBO_C_JOB_IDLE) {
    sample_chain_set_status_(app, "Chain: another job is running...", false);
    return 0;
  }
  (void)sample_chain_params_add_(params, sizeof params, &used, "network",
                                 app->chain.network);
  (void)sample_chain_params_add_(params, sizeof params, &used, "transport",
                                 app->chain.transport == 1 ? "kalxas"
                                                           : "wallet");
  if (!strcmp(verb, "chain-connect") && app->chain.wallet_count > 0 &&
      app->chain.wallet_sel >= 0 &&
      app->chain.wallet_sel < app->chain.wallet_count)
    (void)sample_chain_params_add_(params, sizeof params, &used, "wallet_id",
                                   app->chain.w_id[app->chain.wallet_sel]);
  if (!strcmp(verb, "chain-deploy-lock")) {
    if (sample_chain_ada_to_lovelace_(app->chain.f_buf[SAMPLE_CHAIN_F_AMOUNT],
                                      &love)) {
      (void)snprintf(lovelace, sizeof lovelace, "%llu", love);
      (void)sample_chain_params_add_(params, sizeof params, &used, "lovelace",
                                     lovelace);
    }
    (void)sample_chain_params_add_(
        params, sizeof params, &used, "datum",
        app->chain.f_buf[SAMPLE_CHAIN_F_DEPLOY_DATUM]);
    (void)sample_chain_params_add_(params, sizeof params, &used, "inline_datum",
                                   app->chain.deploy_mode == 0 ? "1" : "0");
  }
  if (!strcmp(verb, "chain-test-cek")) {
    (void)sample_chain_params_add_(
        params, sizeof params, &used, "datum",
        app->chain.f_buf[SAMPLE_CHAIN_F_SPEND_DATUM]);
    (void)sample_chain_params_add_(params, sizeof params, &used, "redeemer",
                                   app->chain.f_buf[SAMPLE_CHAIN_F_REDEEMER]);
  }
  if (!strcmp(verb, "chain-spend")) {
    (void)sample_chain_params_add_(params, sizeof params, &used, "utxo",
                                   app->chain.f_buf[SAMPLE_CHAIN_F_UTXO]);
    (void)sample_chain_params_add_(params, sizeof params, &used, "lovelace",
                                   app->chain.f_buf[SAMPLE_CHAIN_F_LOVELACE]);
    (void)sample_chain_params_add_(
        params, sizeof params, &used, "datum",
        app->chain.f_buf[SAMPLE_CHAIN_F_SPEND_DATUM]);
    (void)sample_chain_params_add_(params, sizeof params, &used, "redeemer",
                                   app->chain.f_buf[SAMPLE_CHAIN_F_REDEEMER]);
    (void)sample_chain_params_add_(params, sizeof params, &used, "use_ref",
                                   app->chain.use_ref ? "1" : "0");
    (void)sample_chain_params_add_(params, sizeof params, &used, "ref_utxo",
                                   app->chain.f_buf[SAMPLE_CHAIN_F_REF_UTXO]);
    (void)sample_chain_params_add_(params, sizeof params, &used, "destination",
                                   app->chain.f_buf[SAMPLE_CHAIN_F_RECIPIENT]);
    (void)sample_chain_params_add_(params, sizeof params, &used, "req_signer",
                                   app->chain.req_signer ? "1" : "0");
    (void)sample_chain_params_add_(params, sizeof params, &used, "slots",
                                   app->chain.f_buf[SAMPLE_CHAIN_F_SLOTS]);
  }
  if (!strcmp(verb, "chain-submit"))
    (void)sample_chain_params_add_(params, sizeof params, &used, "tx_cbor",
                                   app->chain.raw_tx);
#if defined(TURBO_C_WEB_TOOL_HOST)
  r = turbo_c_job_start_chain_(&app->job, verb, file, params, options,
                               timui_now_ms());
#else
  r = turbo_c_job_start_verb_(&app->job, "turbo-chain", NULL, verb, file, NULL,
                              options, timui_now_ms());
#endif
  if (r != TURBO_C_OK) {
    sample_chain_set_status_(app, "Chain: wallet tool host unavailable", true);
    return 0;
  }
  app->chain_job_kind = act;
  app->chain.busy = true;
  app->tool_len = 0;
  app->tool_text[0] = 0;
  app->tool_truncated = false;
  app->compile_finished = false;
  app->job_was_run = false;
  app->metrics_pending = false;
  sample_chain_set_status_(app, "Chain: working (browser wallet/engine)...",
                           false);
  return 1;
}
#endif
/* Mainnet double-confirm: first trigger arms + warns inside the dialog,
 * second identical trigger proceeds. Returns 1 when blocked. */
static int sample_chain_mainnet_blocked_(SampleApp *app, int act) {
  char gid[320];
  const char *extra = "";
  int n;
  switch (act) {
  case SAMPLE_CHAIN_ACT_DEPLOY_LOCK:
    extra = app->chain.f_buf[SAMPLE_CHAIN_F_DEPLOY_DATUM];
    break;
  case SAMPLE_CHAIN_ACT_SPEND:
    extra = app->chain.f_buf[SAMPLE_CHAIN_F_UTXO];
    break;
  case SAMPLE_CHAIN_ACT_SUBMIT_RAW:
    extra = app->chain.raw_tx;
    break;
  default:
    extra = app->chain.f_buf[SAMPLE_CHAIN_F_AMOUNT];
    break;
  }
  n = snprintf(gid, sizeof gid, "%d:%.48s:%.120s", act, app->chain.network,
               extra);
  if (n <= 0 || (size_t)n >= sizeof gid)
    return 1;
  if (sample_chain_mainnet_gate_(
          &app->chain.mainnet_armed, app->chain.armed_tx,
          sizeof app->chain.armed_tx, app->chain.armed_network,
          sizeof app->chain.armed_network, gid, app->chain.network))
    return 0;
  sample_chain_set_status_(
      app, "MAINNET REAL ADA! Press Enter / click again to confirm.", true);
  sample_log_message_(
      app, "MAINNET — REAL ADA: repeat the Chain action to confirm signing");
  return 1;
}
static int sample_chain_button_(SampleApp *app, int act) {
  if (!app || act == SAMPLE_CHAIN_ACT_NONE || act == SAMPLE_CHAIN_ACT_CLOSE)
    return 0;
  if ((act == SAMPLE_CHAIN_ACT_DEPLOY_LOCK ||
       act == SAMPLE_CHAIN_ACT_DEPLOY_REF || act == SAMPLE_CHAIN_ACT_SPEND ||
       act == SAMPLE_CHAIN_ACT_SUBMIT_RAW) &&
      sample_chain_mainnet_blocked_(app, act == SAMPLE_CHAIN_ACT_DEPLOY_REF
                                             ? SAMPLE_CHAIN_ACT_DEPLOY_LOCK
                                             : act))
    return 1;
#ifdef TURBO_C_NO_HOST
  switch (act) {
  case SAMPLE_CHAIN_ACT_CONNECT:
    return sample_chain_web_start_(app, "chain-connect", act);
  case SAMPLE_CHAIN_ACT_REFRESH:
    return sample_chain_web_start_(app, "chain-discover", act);
  case SAMPLE_CHAIN_ACT_DISCONNECT:
    return sample_chain_web_start_(app, "chain-disconnect", act);
  case SAMPLE_CHAIN_ACT_RECOMPILE:
    return sample_chain_web_start_(app, "chain-compile", act);
  case SAMPLE_CHAIN_ACT_DEPLOY_LOCK:
    return sample_chain_web_start_(app, "chain-deploy-lock", act);
  case SAMPLE_CHAIN_ACT_DEPLOY_REF:
    return sample_chain_web_start_(app, "chain-deploy-ref", act);
  case SAMPLE_CHAIN_ACT_EXPORT:
    return sample_chain_web_start_(app, "chain-export-plutus", act);
  case SAMPLE_CHAIN_ACT_TEST_CEK:
    return sample_chain_web_start_(app, "chain-test-cek", act);
  case SAMPLE_CHAIN_ACT_SPEND:
    return sample_chain_web_start_(app, "chain-spend", act);
  case SAMPLE_CHAIN_ACT_SUBMIT_RAW:
    return sample_chain_web_start_(app, "chain-submit", act);
  case SAMPLE_CHAIN_ACT_LOAD_FILE:
    return sample_chain_web_start_(app, "chain-load-file", act);
  default:
    return 0;
  }
#else
  switch (act) {
  case SAMPLE_CHAIN_ACT_CONNECT:
    sample_chain_native_connect_(app);
    return 1;
  case SAMPLE_CHAIN_ACT_REFRESH:
    if (sample_chain_validate_skey_state_(app))
      sample_chain_status_native_(app);
    else
      sample_chain_note_(app,
                         "Chain: .skey not validated — check the Wallet "
                         "path (key never shown)",
                         true);
    return 1;
  case SAMPLE_CHAIN_ACT_DISCONNECT: {
    bool had = app->chain.skey_path[0] != '\0' || app->chain.wallet_connected;
    app->chain.skey_path[0] = '\0';
    app->chain.key_type[0] = '\0';
    app->chain.wallet_connected = false;
    app->chain.wallet_name[0] = '\0';
    app->chain.wallet_id[0] = '\0';
    app->chain.mainnet_armed = false;
    app->chain.armed_tx[0] = '\0';
    if (had && app->run_supported)
      sample_ed_config_save_(app);
    sample_chain_note_(app,
                       had ? "Chain: wallet disconnected (.skey path "
                             "cleared)"
                           : "Chain: no wallet connected",
                       false);
    return 1;
  }
  case SAMPLE_CHAIN_ACT_RECOMPILE:
    sample_chain_native_compile_(app);
    return 1;
  case SAMPLE_CHAIN_ACT_DEPLOY_LOCK:
  case SAMPLE_CHAIN_ACT_DEPLOY_REF:
    sample_chain_native_deploy_(app);
    return 1;
  case SAMPLE_CHAIN_ACT_EXPORT:
    sample_chain_native_export_(app);
    return 1;
  case SAMPLE_CHAIN_ACT_TEST_CEK:
    sample_chain_native_cek_(app);
    return 1;
  case SAMPLE_CHAIN_ACT_SPEND:
    sample_chain_native_spend_(app);
    return 1;
  case SAMPLE_CHAIN_ACT_SUBMIT_RAW: {
    char path[SAMPLE_CHAIN_PATH_BYTES];
    struct stat st;
    const char *tx = app->chain.raw_tx;
    if (stat(tx, &st) != 0 || !S_ISREG(st.st_mode)) {
      if (sample_chain_is_hex_(tx, strlen(tx)) &&
          sample_chain_hex_write_file_(tx, path, sizeof path)) {
        sample_chain_native_submit_(
            app, path, app->chain.network,
            app->chain.f_buf[SAMPLE_CHAIN_F_SUBMIT_URL]);
        (void)unlink(path);
        return 1;
      }
      sample_chain_note_(app,
                         "Chain: tx file not found (expected a "
                         ".raw/.cbor/.json path or CBOR hex)",
                         true);
      return 1;
    }
    sample_chain_native_submit_(app, tx, app->chain.network,
                                app->chain.f_buf[SAMPLE_CHAIN_F_SUBMIT_URL]);
    return 1;
  }
  case SAMPLE_CHAIN_ACT_LOAD_FILE:
    sample_chain_note_(app,
                       "Chain: native Raw Tx takes a file path (type or "
                       "paste it above)",
                       false);
    return 1;
  default:
    return 0;
  }
#endif
}
static void sample_chain_tab_enter_(SampleApp *app) {
  if (!app)
    return;
#ifdef TURBO_C_NO_HOST
  if (app->chain.tab == SAMPLE_CHAIN_TAB_WALLET) {
    if (app->job.state == TURBO_C_JOB_IDLE && app->chain.wallet_count == 0)
      (void)sample_chain_web_start_(app, "chain-discover",
                                    SAMPLE_CHAIN_ACT_REFRESH);
  } else if (app->chain.tab == SAMPLE_CHAIN_TAB_DEPLOY ||
             app->chain.tab == SAMPLE_CHAIN_TAB_INTERACT) {
    if (app->job.state == TURBO_C_JOB_IDLE && !app->chain.script_hash[0])
      (void)sample_chain_web_start_(app, "chain-compile",
                                    SAMPLE_CHAIN_ACT_RECOMPILE);
  }
#endif
}
static void sample_chain_dialog_defaults_(SampleApp *app) {
  const SampleLanguageProfile *lang;
  if (!app)
    return;
  if (!sample_chain_network_(app->chain.network[0] ? app->chain.network : ""))
    (void)sample_copy_str_(app->chain.network, sizeof app->chain.network,
                           "preprod");
  if (!app->chain.f_buf[SAMPLE_CHAIN_F_SKEY][0])
    sample_chain_set_field_(app, SAMPLE_CHAIN_F_SKEY,
                            app->chain.skey_path[0]
                                ? app->chain.skey_path
                                : "~/.config/turbo/wallet.skey");
  if (!app->chain.f_buf[SAMPLE_CHAIN_F_SUBMIT_URL][0])
    sample_chain_set_field_(app, SAMPLE_CHAIN_F_SUBMIT_URL,
                            app->chain.submit_url);
  if (!app->chain.f_buf[SAMPLE_CHAIN_F_AMOUNT][0])
    sample_chain_set_field_(app, SAMPLE_CHAIN_F_AMOUNT, "2.0");
  if (!app->chain.f_buf[SAMPLE_CHAIN_F_DEPLOY_DATUM][0])
    sample_chain_set_field_(app, SAMPLE_CHAIN_F_DEPLOY_DATUM, "unit");
  if (!app->chain.f_buf[SAMPLE_CHAIN_F_DEPLOY_PLUTUS][0])
    sample_chain_set_field_(app, SAMPLE_CHAIN_F_DEPLOY_PLUTUS,
                            "contract.plutus");
  if (!app->chain.f_buf[SAMPLE_CHAIN_F_LOVELACE][0])
    sample_chain_set_field_(app, SAMPLE_CHAIN_F_LOVELACE, "2000000");
  if (!app->chain.f_buf[SAMPLE_CHAIN_F_SPEND_DATUM][0])
    sample_chain_set_field_(app, SAMPLE_CHAIN_F_SPEND_DATUM,
                            app->chain.f_buf[SAMPLE_CHAIN_F_DEPLOY_DATUM]);
  if (!app->chain.f_buf[SAMPLE_CHAIN_F_REDEEMER][0])
    sample_chain_set_field_(app, SAMPLE_CHAIN_F_REDEEMER, "unit");
  if (!app->chain.contract_file[0] && app->file_count &&
      app->files[0].path[0]) {
    const char *base = strrchr(app->files[0].path, '/');
    (void)sample_copy_str_(app->chain.contract_file,
                           sizeof app->chain.contract_file,
                           base ? base + 1 : app->files[0].path);
  }
  if (!app->chain.contract_lang[0] && app->file_count &&
      app->files[0].path[0] &&
      (lang = sample_app_language_(app, app->files[0].path)) != NULL)
    (void)sample_copy_str_(
        app->chain.contract_lang, sizeof app->chain.contract_lang,
        lang->lsp_language_id ? lang->lsp_language_id : lang->name);
  if (!app->chain.status_msg[0])
    sample_chain_set_status_(
        app,
#ifdef TURBO_C_NO_HOST
        "Chain: pick a CIP-30 wallet, then Connect (native grid dialog)",
#else
        "Chain: Wallet tab .skey sends natively; Esc closes",
#endif
        false);
}
static int sample_chain_tab_kind_(int tab) {
  return tab == SAMPLE_CHAIN_TAB_DEPLOY     ? SAMPLE_CHAIN_DIALOG_DEPLOY
         : tab == SAMPLE_CHAIN_TAB_INTERACT ? SAMPLE_CHAIN_DIALOG_INTERACT
         : tab == SAMPLE_CHAIN_TAB_RAW      ? SAMPLE_CHAIN_DIALOG_SUBMIT
                                            : SAMPLE_CHAIN_DIALOG_CONNECT;
}
static int sample_chain_open_dialog_(SampleApp *app, SampleModel *model,
                                     const TimuiBorlandWorkbenchAction *action,
                                     int tab) {
  sample_chain_dialog_defaults_(app);
  app->chain.tab = tab;
  app->chain.dialog_kind = sample_chain_tab_kind_(tab);
  app->chain.focus = 0;
  if (!sample_dialog_(app, model, action, SAMPLE_SPAN("Chain"), false,
                      (TimuiBorlandSpan){"", 0}, false))
    return 0;
  app->chain.dialog_visible = true;
  sample_chain_tab_enter_(app);
  if (app->ui)
    timui_request_redraw(app->ui);
  return 1;
}
static int
sample_chain_dialog_submit_(SampleApp *app, SampleModel *model,
                            const TimuiBorlandWorkbenchAction *action) {
  /* Reached only when Enter falls through the chain handle (Close button
   * focused): close the native dialog and return focus to the editor. */
  if (!app->modal || !app->path_document)
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  sample_remove_modal_(app, model);
  if (sample_ack_(app, model, action, true) != TIMUI_BORLAND_OK)
    return 0;
  sample_close_modal_(app);
  if (app->ui)
    timui_request_redraw(app->ui);
  return 1;
}
static int sample_chain_command_(SampleApp *app, SampleModel *model,
                                 const TimuiBorlandWorkbenchAction *action) {
  uint64_t cmd = action->request.command_id;
  if (cmd == SAMPLE_CHAIN_CONNECT)
    return sample_chain_open_dialog_(app, model, action,
                                     SAMPLE_CHAIN_TAB_WALLET);
  if (cmd == SAMPLE_CHAIN_DEPLOY)
    return sample_chain_open_dialog_(app, model, action,
                                     SAMPLE_CHAIN_TAB_DEPLOY);
  if (cmd == SAMPLE_CHAIN_INTERACT)
    return sample_chain_open_dialog_(app, model, action,
                                     SAMPLE_CHAIN_TAB_INTERACT);
  if (cmd == SAMPLE_CHAIN_SUBMIT)
    return sample_chain_open_dialog_(app, model, action, SAMPLE_CHAIN_TAB_RAW);
  if (cmd == SAMPLE_CHAIN_STATUS) {
#ifdef TURBO_C_NO_HOST
    (void)sample_chain_web_start_(app, "chain-status",
                                  SAMPLE_CHAIN_ACT_REFRESH);
#else
    sample_chain_status_native_(app);
#endif
    return sample_ack_(app, model, action, true) == TIMUI_BORLAND_OK;
  }
  if (cmd == SAMPLE_CHAIN_DISCONNECT) {
    (void)sample_chain_button_(app, SAMPLE_CHAIN_ACT_DISCONNECT);
    return sample_ack_(app, model, action, true) == TIMUI_BORLAND_OK;
  }
  return sample_ack_(app, model, action, true) == TIMUI_BORLAND_OK;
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
