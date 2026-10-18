/* Shared public-only sample wiring. File and compiler policy is application
 * code, not part of timui_borland.h. --demo is an explicit editing/saving mode.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#ifndef TIMUI_BORLAND_SAMPLE_H
#define TIMUI_BORLAND_SAMPLE_H
#include "borland_sample_file.h"
#include "borland_sample_policy.h"
#include "turbo_c_run_adapter.h"
#include <poll.h>

#define SAMPLE_FILES 8u
#define SAMPLE_VIEWS 16u
enum {
  SAMPLE_OPEN = 1000,
  SAMPLE_REOPEN,
  SAMPLE_QUIT,
  SAMPLE_COMPILE,
  SAMPLE_RUN,
  SAMPLE_CANCEL,
  SAMPLE_OPEN_ACCEPT,
  SAMPLE_MODAL_CANCEL,
  SAMPLE_HELP,
  SAMPLE_SAVE_AS,
  SAMPLE_STACK,
  SAMPLE_DOCK_LEFT,
  SAMPLE_DOCK_RIGHT,
  SAMPLE_DOCK_BOTTOM,
  SAMPLE_ABOUT,
  SAMPLE_ASK_ED,
  SAMPLE_CONFIGURE_ED,
  SAMPLE_COMPLETE,
  SAMPLE_GOTO_DEF,
  SAMPLE_HOVER,
  SAMPLE_OUTLINE,
  SAMPLE_DBG_BREAKPOINT,
  SAMPLE_DBG_STEP_OVER,
  SAMPLE_DBG_STEP_INTO,
  SAMPLE_DBG_RUN_CURSOR
};
typedef struct {
  uint64_t id, generation, save_serial;
  TimuiBorlandTextBuffer *text;
  char path[TURBO_C_PATH_BYTES + 1u], title[256];
} SampleFile;
typedef struct {
  TimuiBorlandWorkbenchEditorModel value;
  TimuiBorlandWindowState windows[SAMPLE_VIEWS + 2u];
  TimuiBorlandWorkbenchEditorView views[SAMPLE_VIEWS + 2u];
  TimuiBorlandWorkbenchDocument documents[SAMPLE_FILES + 2u];
  TimuiBorlandScope scopes[2];
} SampleModel;
typedef struct {
  uint64_t id, generation, revision, state_id, save_serial, request;
  bool valid;
} SampleCompileTag;
typedef struct {
  uint64_t id, generation, state_id, save_serial;
  bool dirty;
} SampleConfirmation;
typedef struct {
  TimuiBorlandWorkbenchOwnedAction *request;
  TimuiBorlandSearchOperation operation;
  char query[TURBO_C_PATH_BYTES + 1u];
  size_t query_len;
  bool replacement, ack_pending;
  TimuiBorlandWorkbench *ack_owner;
  uint64_t workbench_id, workbench_generation, barrier_id, event_id;
} SampleSearch;
typedef struct {
  TimuiBorlandOwnedTextSnapshot *snapshot;
  TimuiBorlandWorkbenchActionDraft origin;
  uint64_t barrier_id, event_id, request_id;
  bool ack_pending, model_acked, save_completed;
  char path[TURBO_C_PATH_BYTES + 1u], title[256];
} SampleSaveAs;
typedef struct {
  int open, edit, undo, redo, save, reopen, close, shared, tiny;
  unsigned stage;
  bool sent;
  uint64_t started;
  TimuiBorlandOwnedTextSnapshot *baseline;
} SampleDemo;
typedef enum {
  SAMPLE_RUN_IDLE,
  SAMPLE_RUN_BUILDING,
  SAMPLE_RUN_READY,
  SAMPLE_RUN_CLOSING,
  SAMPLE_RUN_RUNNING,
  SAMPLE_RUN_USER_SCREEN
} SampleRunPhase;
#ifndef SAMPLE_INTELLIGENCE_TYPES_DEFINED
#define SAMPLE_INTELLIGENCE_TYPES_DEFINED
typedef enum {
  SAMPLE_SYM_FUNCTION = 0,
  SAMPLE_SYM_STRUCT,
  SAMPLE_SYM_ENUM,
  SAMPLE_SYM_TYPEDEF,
  SAMPLE_SYM_MACRO,
  SAMPLE_SYM_HEADER
} SampleSymbolKind;
typedef struct {
  char name[64];
  char signature[128];
  size_t line;
  size_t byte_offset;
  SampleSymbolKind kind;
} SampleSymbol;
typedef struct {
  const char *name;
  const char *signature;
} SampleStdDoc;
typedef struct SampleLanguageProfile {
  const char *name;
  const char *lsp_language_id;
  const char *lsp_server_bin;
  const char *compiler_env;
  const char *compiler_bin;
  const char *cflags_env;
  const char *debugger_bin;
  const char *const *extensions;
  bool (*is_ident_start)(char c);
  bool (*is_ident_char)(char c);
  TimuiBorlandResult (*tokenize)(const TimuiBorlandContext *ctx,
                                 const TimuiBorlandTextSnapshot *snap,
                                 TimuiBorlandScratch *scratch,
                                 const TimuiBorlandDecoration **out_spans,
                                 size_t *out_count);
  size_t (*parse_outline)(const TimuiBorlandTextSnapshot *snap,
                          SampleSymbol *out, size_t cap);
  const SampleStdDoc *builtin_docs;
  size_t builtin_doc_count;
  const char *const *keywords;
  size_t keyword_count;
} SampleLanguageProfile;
typedef struct SampleWorkbenchProfile {
  const char *prog_name;
  const char *title;
  const char *about_title;
  const char *about_headline;
  const char *default_filename;
  const SampleLanguageProfile *const *languages;
  size_t language_count;
  const SampleLanguageProfile *default_language;
  bool has_toolchain;
} SampleWorkbenchProfile;
#endif
typedef struct {
  bool used, input_focused, config_visible;
  int config_field;
  char input[1024];
  size_t input_len;
  TurboCJob job;
  char query[256];
  char text[TURBO_C_OUTPUT_BYTES + 1u];
  size_t len;
  char cfg_buf[3][256];
  size_t cfg_len[3];
  char provider[32], endpoint[256], model[128], key_env[64];
} SampleEdState;
typedef struct {
  bool visible;
  char items[16][64], details[16][64];
  size_t count, selected, word_start;
} SampleCompleteState;
typedef struct {
  bool visible;
  size_t selected, count;
  SampleSymbol symbols[32];
} SampleOutlineState;
typedef struct {
  size_t breakpoints[16], breakpoint_count, active_line;
  int steps;
  TurboCJob job;
} SampleDebugState;
typedef struct {
  TimuiBorlandContext context;
  TimuiBorlandStyleContext style;
  TimuiBorlandWorkbenchEditorConfig editor_config;
  TimuiBorlandWorkbench *workbench;
  TimuiBorlandWorkbenchProposal *proposal;
  TimuiBorlandPasteReceipt paste_receipt;
  TimuiBorlandScratch scratch;
  SampleFile files[SAMPLE_FILES];
  size_t file_count;
  uint64_t next_id, dialog_generation, restore_window;
  TimuiBorlandTextBuffer *path_document;
  uint64_t path_id;
  uint64_t workbench_id, workbench_generation;
  SampleSearch search;
  SampleSaveAs save_as;
  bool modal, help_visible, about_visible, turbo, done, failed;
  bool retry;
  BorlandSampleArgs args;
  Timui *ui;
  int input_pipe[2];
  int terminal_w, terminal_h, terminal_px_w, terminal_px_h;
  size_t rendered;
  TimuiRect desktop;
  /* Dock intent (the user's wish, kept across resizes and the Run handoff)
   * and the layout that this frame's reducer call gave. See
   * borland_sample_dock.h. */
  bool dock_left, dock_right, dock_bottom;
  TimuiBorlandDockLayout dock_layout;
  TurboCJob job;
  SampleCompileTag compile_tag;
  char tool_text[2u * TURBO_C_OUTPUT_BYTES + 1u];
  char tool_title[128];
  TimuiBorlandTextBuffer *tool_document;
  uint64_t tool_id, tool_restore_window;
  size_t tool_len;
  bool tool_visible, tool_truncated;
  int compile_exit;
  TurboCJobOutcome compile_outcome;
  bool compile_finished;
  bool run_supported, tty_session;
  SampleRunPhase run_phase;
  TurboCRun run;
  char run_directory[64], run_executable[80];
  uint64_t confirm_document, confirm_generation, confirm_state, confirm_save;
  int confirm_kind;
  SampleConfirmation quit_confirmation[SAMPLE_FILES];
  size_t quit_count;
  char status[256], error[256];
  uint64_t status_set_ms;
  char messages_text[4096];
  size_t messages_len;
  const SampleWorkbenchProfile *profile;
  const SampleLanguageProfile *lang_override;
  SampleEdState ed;
  SampleCompleteState complete;
  SampleOutlineState outline;
  SampleDebugState dbg;
  TurboCJob lsp_job;
  SampleDemo demo;
} SampleApp;

static void sample_log_message_(SampleApp *app, const char *msg) {
  if (!app || !msg || !msg[0])
    return;
  size_t mlen = strlen(msg);
  if (mlen + 2 > sizeof(app->messages_text))
    mlen = sizeof(app->messages_text) - 2;
  while (app->messages_len + mlen + 1 >= sizeof(app->messages_text)) {
    char *nl = memchr(app->messages_text, '\n', app->messages_len);
    if (nl) {
      size_t drop = (size_t)(nl - app->messages_text) + 1u;
      memmove(app->messages_text, app->messages_text + drop,
              app->messages_len - drop);
      app->messages_len -= drop;
      app->messages_text[app->messages_len] = '\0';
    } else {
      app->messages_len = 0;
      app->messages_text[0] = '\0';
      break;
    }
  }
  memcpy(app->messages_text + app->messages_len, msg, mlen);
  app->messages_len += mlen;
  app->messages_text[app->messages_len++] = '\n';
  app->messages_text[app->messages_len] = '\0';
}

/* This process-wide flag is the only mutable static state: POSIX signal
 * delivery cannot carry the confined main-owned application pointer. All
 * restoration, child cancellation and reaping stay in normal control flow. */
static volatile sig_atomic_t sample_stop;
static void sample_signal_(int signo) {
  (void)signo;
  sample_stop = 1;
}
static int sample_signals_(struct sigaction previous[5], size_t *installed) {
  const int signals[5] = {SIGINT, SIGTERM, SIGHUP, SIGQUIT, SIGPIPE};
  struct sigaction action;
  size_t i;
  memset(&action, 0, sizeof action);
  sigemptyset(&action.sa_mask);
  *installed = 0;
  for (i = 0; i < 5; ++i) {
    if (sigaction(signals[i], NULL, &previous[i]) < 0)
      return 0;
    action.sa_handler =
        signals[i] == SIGPIPE || previous[i].sa_handler == SIG_IGN
            ? SIG_IGN
            : sample_signal_;
    if (sigaction(signals[i], &action, NULL) < 0)
      return 0;
    ++*installed;
  }
  return 1;
}
static void sample_signals_restore_(const struct sigaction previous[5],
                                    size_t installed) {
  const int signals[5] = {SIGINT, SIGTERM, SIGHUP, SIGQUIT, SIGPIPE};
  while (installed) {
    --installed;
    (void)sigaction(signals[installed], &previous[installed], NULL);
  }
}
static uint64_t sample_id_(SampleApp *app) {
  if (app->next_id == UINT64_MAX)
    return 0;
  return ++app->next_id;
}
static SampleFile *sample_file_(SampleApp *app, uint64_t id,
                                uint64_t generation) {
  size_t i;
  for (i = 0; i < app->file_count; ++i)
    if (app->files[i].id == id && app->files[i].generation == generation)
      return &app->files[i];
  return NULL;
}
static TimuiBorlandWorkbenchEditorView *
sample_editor_view_for_win_(SampleApp *app, SampleModel *model,
                            TimuiBorlandWindowState *win,
                            SampleFile **out_file) {
  size_t j;
  if (!win || win->scope_id != 1u)
    return NULL;
  for (j = 0; j < model->value.view_count; ++j) {
    if (model->views[j].state.view_id == win->view_id) {
      SampleFile *f = sample_file_(app, model->views[j].state.document_id,
                                   model->views[j].state.document_generation);
      if (f) {
        if (out_file)
          *out_file = f;
        return &model->views[j];
      }
    }
  }
  return NULL;
}
static TimuiBorlandWorkbenchEditorView *
sample_active_editor_view_(SampleApp *app, SampleModel *model,
                           SampleFile **out_file,
                           TimuiBorlandWindowState **out_win) {
  size_t i;
  uint64_t target_win;
  TimuiBorlandWorkbenchEditorView *view;
  if (out_file)
    *out_file = NULL;
  if (out_win)
    *out_win = NULL;
  if (!model || !model->value.workspace.window_count)
    return NULL;
  target_win = app->restore_window ? app->restore_window
                                   : model->value.workspace.active_window;
  for (i = 0; i < model->value.workspace.window_count; ++i) {
    if (model->windows[i].id == target_win) {
      view =
          sample_editor_view_for_win_(app, model, &model->windows[i], out_file);
      if (view) {
        if (out_win)
          *out_win = &model->windows[i];
        return view;
      }
    }
  }
  for (i = model->value.workspace.window_count; i > 0; --i) {
    view = sample_editor_view_for_win_(app, model, &model->windows[i - 1u],
                                       out_file);
    if (view) {
      if (out_win)
        *out_win = &model->windows[i - 1u];
      return view;
    }
  }
  return NULL;
}
static SampleFile *sample_file_by_path_(SampleApp *app, const char *path) {
  size_t i;
  if (!app || !path)
    return NULL;
  for (i = 0; i < app->file_count; ++i)
    if (!strcmp(app->files[i].path, path))
      return &app->files[i];
  return NULL;
}

static TimuiBorlandWorkbenchEditorView *
sample_view_by_document_(SampleModel *model, uint64_t doc_id) {
  size_t i;
  if (!model || !doc_id)
    return NULL;
  for (i = 0; i < model->value.view_count; ++i)
    if (model->views[i].state.document_id == doc_id)
      return &model->views[i];
  return NULL;
}

static TimuiBorlandWindowState *sample_window_by_view_(SampleModel *model,
                                                       uint64_t view_id) {
  size_t i;
  if (!model || !view_id)
    return NULL;
  for (i = 0; i < model->value.workspace.window_count; ++i)
    if (model->windows[i].view_id == view_id)
      return &model->windows[i];
  return NULL;
}
static void sample_reset_modal_flags_(SampleApp *app) {
  app->modal = app->help_visible = app->about_visible = app->ed.config_visible =
      app->outline.visible = app->complete.visible = false;
  app->path_id = 0;
}
static void sample_message_(SampleApp *app, const char *message, bool failed) {
  size_t n = strlen(message);
  if (n >= sizeof app->status)
    n = sizeof app->status - 1u;
  memcpy(app->status, message, n);
  app->status[n] = 0;
  app->status_set_ms = timui_now_ms();
  if (failed) {
    memcpy(app->error, app->status, n + 1u);
    if (app->args.demo)
      app->failed = app->done = true;
  }
  if (app->ui)
    timui_request_redraw(app->ui);
}
static int sample_model_(SampleApp *app, SampleModel *out) {
  TimuiBorlandWorkbenchEditorModel value;
  timui_borland_scratch_reset(&app->scratch);
  if (timui_borland_workbench_editor_snapshot(app->workbench, &app->scratch,
                                              &value) != TIMUI_BORLAND_OK ||
      value.view_count > SAMPLE_VIEWS + 2u ||
      value.workspace.window_count > SAMPLE_VIEWS + 2u ||
      value.document_count > SAMPLE_FILES + 2u || value.scope_count > 2u)
    return 0;
  memset(out, 0, sizeof *out);
  out->value = value;
  if (value.view_count)
    memcpy(out->views, value.views, value.view_count * sizeof *out->views);
  if (value.workspace.window_count)
    memcpy(out->windows, value.workspace.windows,
           value.workspace.window_count * sizeof *out->windows);
  if (value.document_count)
    memcpy(out->documents, value.documents,
           value.document_count * sizeof *out->documents);
  if (value.scope_count)
    memcpy(out->scopes, value.scopes, value.scope_count * sizeof *out->scopes);
  out->value.views = out->views;
  out->value.documents = out->documents;
  out->value.scopes = out->scopes;
  out->value.workspace.windows = out->windows;
  return 1;
}
static void sample_active_(SampleModel *model, uint64_t window) {
  size_t i;
  model->value.workspace.active_window = 0;
  model->value.workspace.focus = model->value.workspace.focus_generation = 0;
  for (i = 0; i < model->value.workspace.window_count; ++i)
    if (model->windows[i].id == window) {
      model->value.workspace.active_window = window;
      model->value.workspace.focus = model->windows[i].focus;
      model->value.workspace.focus_generation =
          model->windows[i].focus_generation;
      break;
    }
}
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
static void sample_remove_document_and_views_(SampleModel *model,
                                              uint64_t doc_id,
                                              uint64_t restore_win) {
  size_t i;
  for (i = model->value.view_count; i > 0; --i)
    if (model->views[i - 1u].state.document_id == doc_id)
      sample_remove_view_(model, model->views[i - 1u].state.view_id);
  sample_remove_document_(model, doc_id);
  if (restore_win)
    sample_active_(model, restore_win);
  if (!model->value.workspace.active_window &&
      model->value.workspace.window_count)
    sample_active_(model,
                   model->windows[model->value.workspace.window_count - 1u].id);
}
static TimuiBorlandResult sample_ack_(SampleApp *app, SampleModel *model,
                                      const TimuiBorlandWorkbenchAction *action,
                                      bool accepted) {
  uint64_t epoch = model->value.workspace.epoch;
  if (accepted && epoch == UINT64_MAX)
    return TIMUI_BORLAND_LIMIT;
  model->value.workspace.epoch = accepted ? epoch + 1u : epoch;
  return timui_borland_workbench_editor_barrier_ack(
      app->workbench, model->value.workspace.barrier.id,
      action->request.event_id, accepted, model->value.workspace.epoch,
      &model->value);
}
static TimuiBorlandTextOptions sample_text_options_(uint64_t id,
                                                    uint64_t generation) {
  TimuiBorlandTextOptions options =
      TIMUI_BORLAND_TEXT_OPTIONS_INIT(id, generation);
  options.max_bytes = BORLAND_SAMPLE_FILE_BYTES;
  options.max_lines = 100001;
  options.max_history_bytes = 32u * 1024u * 1024u;
  options.max_history_units = 512;
  return options;
}
static int sample_load_(SampleApp *app, const char *path, uint64_t id,
                        uint64_t generation, TimuiBorlandTextBuffer **out) {
  BorlandSampleBytes bytes = BORLAND_SAMPLE_BYTES_INIT;
  TimuiBorlandTextOptions options = sample_text_options_(id, generation);
  TimuiBorlandResult result;
  TurboCResult loaded = borland_sample_read_file(path, 1, &bytes);
  if (loaded != TURBO_C_OK) {
    sample_message_(
        app, "Open failed: unsupported file, byte limit or I/O error", true);
    return 0;
  }
  result = timui_borland_text_create(
      &app->context, &options, (TimuiBorlandSpan){bytes.ptr, bytes.len}, out);
  borland_sample_bytes_free(&bytes);
  if (result != TIMUI_BORLAND_OK) {
    sample_message_(app, "Open failed: invalid source text or allocation limit",
                    true);
    return 0;
  }
  return 1;
}
static void sample_title_(const char *path, char *title, size_t capacity) {
  const char *last = strrchr(path, '/');
  size_t i, n;
  last = last ? last + 1 : path;
  n = borland_sample_printable(last, strlen(last), title, capacity);
  for (i = 0; i < n; ++i)
    if (title[i] == '\n')
      title[i] = ' ';
}
static int sample_add_view_(SampleApp *app, SampleModel *model,
                            TimuiBorlandTextBuffer *text,
                            TimuiBorlandSpan title, uint64_t scope,
                            TimuiRect rect) {
  size_t count = model->value.view_count;
  uint64_t view_id = sample_id_(app), window_id = sample_id_(app);
  TimuiBorlandTextSnapshot source;
  TimuiBorlandWorkbenchEditorView view;
  TimuiBorlandWindowState window;
  if (count >= SAMPLE_VIEWS + 2u ||
      model->value.workspace.window_count >= SAMPLE_VIEWS + 2u || !view_id ||
      !window_id ||
      timui_borland_text_snapshot(text, &source) != TIMUI_BORLAND_OK)
    return 0;
  memset(&view, 0, sizeof view);
  if (timui_borland_editor_state_init(&app->context, &source, view_id, 1,
                                      &view.state) != TIMUI_BORLAND_OK)
    return 0;
  view.options = TIMUI_BORLAND_EDITOR_OPTIONS_INIT;
  view.options.read_only = app->args.read_only && scope == 1;
  view.options.writable = !view.options.read_only;
  view.title = title;
  view.frame_flags = TIMUI_BORLAND_FRAME_CLOSE | TIMUI_BORLAND_FRAME_ZOOM |
                     TIMUI_BORLAND_FRAME_RESIZE | TIMUI_BORLAND_FRAME_HSCROLL |
                     TIMUI_BORLAND_FRAME_VSCROLL;
  view.epoch = 1;
  memset(&window, 0, sizeof window);
  window.id = window_id;
  window.generation = 1;
  window.view_id = view_id;
  window.view_generation = 1;
  window.scope_id = scope;
  window.rect = window.restore_rect = rect;
  window.focus = view_id;
  window.focus_generation = 1;
  model->views[count] = view;
  model->value.view_count++;
  model->windows[model->value.workspace.window_count++] = window;
  sample_active_(model, window_id);
  return 1;
}
static int sample_tool_title_(SampleApp *app, char *title, size_t capacity);
#include "borland_sample_dock.h"
#include "borland_sample_intelligence.h"

static bool
sample_enabled_(void *userdata,
                const TimuiBorlandWorkbenchEnabledContext *context) {
  const SampleApp *app = (const SampleApp *)userdata;
  const SampleWorkbenchProfile *prof = sample_app_profile_(app);
  uint64_t command = context->command_id;
  if (command == SAMPLE_HELP)
    return !app->modal || app->help_visible;
  if (command == SAMPLE_ABOUT)
    return !app->modal || app->about_visible;
  if (command == SAMPLE_OPEN_ACCEPT)
    return app->modal && !app->help_visible;
  if (command == SAMPLE_MODAL_CANCEL)
    return app->modal;
  if (app->modal &&
      (command == SAMPLE_ABOUT || command == SAMPLE_ASK_ED ||
       command == SAMPLE_CONFIGURE_ED || command == SAMPLE_COMPLETE ||
       command == SAMPLE_GOTO_DEF || command == SAMPLE_HOVER ||
       command == SAMPLE_OUTLINE || command == SAMPLE_DBG_BREAKPOINT ||
       command == SAMPLE_DBG_STEP_OVER || command == SAMPLE_DBG_STEP_INTO ||
       command == SAMPLE_DBG_RUN_CURSOR || command == SAMPLE_OPEN ||
       command == SAMPLE_SAVE_AS || command == SAMPLE_REOPEN ||
       command == SAMPLE_QUIT || command == SAMPLE_COMPILE ||
       command == SAMPLE_RUN || command == TIMUI_BORLAND_COMMAND_SAVE ||
       command == TIMUI_BORLAND_COMMAND_FIND ||
       command == TIMUI_BORLAND_COMMAND_REPLACE ||
       command == TIMUI_BORLAND_COMMAND_TILE ||
       command == TIMUI_BORLAND_COMMAND_CASCADE || command == SAMPLE_STACK ||
       sample_dock_command_(command) ||
       command == TIMUI_BORLAND_COMMAND_NEXT_WINDOW ||
       command == TIMUI_BORLAND_COMMAND_PREVIOUS_WINDOW))
    return false;
  if (command == SAMPLE_CANCEL)
    return app->job.state == TURBO_C_JOB_RUNNING ||
           app->job.state == TURBO_C_JOB_STOPPING;
  if (command == TIMUI_BORLAND_COMMAND_SAVE || command == SAMPLE_SAVE_AS)
    return context->writable;
  if (command == SAMPLE_COMPILE || command == SAMPLE_RUN)
    return prof->has_toolchain && app->job.state == TURBO_C_JOB_IDLE &&
           app->run_phase == SAMPLE_RUN_IDLE && context->writable &&
           (command != SAMPLE_RUN || app->run_supported);
  if (command == SAMPLE_DBG_STEP_OVER || command == SAMPLE_DBG_STEP_INTO ||
      command == SAMPLE_DBG_RUN_CURSOR)
    return prof->has_toolchain && app->dbg.job.state == TURBO_C_JOB_IDLE &&
           app->run_phase == SAMPLE_RUN_IDLE && context->writable;
  return true;
}
#define SAMPLE_SPAN(s) ((TimuiBorlandSpan){(s), sizeof(s) - 1u})
static TimuiBorlandFileList
sample_files_(SampleApp *app, TimuiBorlandFileEntry entries[SAMPLE_FILES]) {
  size_t i;
  for (i = 0; i < app->file_count; ++i) {
    SampleFile *file = &app->files[i];
    entries[i] = (TimuiBorlandFileEntry){file->id,
                                         {file->title, strlen(file->title)},
                                         {file->path, strlen(file->path)},
                                         false};
  }
  return (TimuiBorlandFileList){entries, app->file_count,
                                SAMPLE_SPAN("Workspace")};
}
static int sample_refresh_files_(SampleApp *app) {
  TimuiBorlandFileEntry entries[SAMPLE_FILES];
  TimuiBorlandWorkbenchEditorConfig config = app->editor_config;
  config.files = sample_files_(app, entries);
  return timui_borland_workbench_editor_configure(app->workbench, &config) ==
         TIMUI_BORLAND_OK;
}

#include "borland_sample_menus.h"
/* `bounds` is the desktop. The first windows start in it, or, when `docked`,
 * in the canvas that the docks leave. The frame wants the canvas; code that
 * builds the app by hand keeps the plain form below. */
static int sample_create_in_(SampleApp *app, TimuiRect bounds, bool docked) {
  SampleModel model;
  TimuiRect area = bounds;
  TimuiBorlandWorkbenchOptions options =
      TIMUI_BORLAND_WORKBENCH_OPTIONS_INIT(1, 1);
  TimuiBorlandWorkbenchEditorConfig config;
  TimuiBorlandFileEntry entries[SAMPLE_FILES];
  if (!app->ed.provider[0]) {
    const char *p = getenv("TIMUI_ED_PROVIDER");
    (void)snprintf(app->ed.provider, sizeof app->ed.provider, "%s",
                   p && p[0] ? p : "opencode-go");
    const char *ep = getenv("TIMUI_ED_ENDPOINT");
    (void)snprintf(
        app->ed.endpoint, sizeof app->ed.endpoint, "%s",
        ep && ep[0] ? ep : "https://opencode.ai/zen/go/v1/chat/completions");
    const char *m = getenv("TIMUI_ED_MODEL");
    (void)snprintf(app->ed.model, sizeof app->ed.model, "%s",
                   m && m[0] ? m : "opencode/deepseek-v4.1-flash-free");
    const char *k = getenv("TIMUI_ED_KEY_ENV");
    (void)snprintf(app->ed.key_env, sizeof app->ed.key_env, "%s",
                   k && k[0] ? k : "OPENCODE_API_KEY");
    if (app->run_supported)
      sample_ed_config_load_(app);
  }
#define SAMPLE_APP_CMD_(id, lbl, desc, key, acc)                               \
  {{(id), SAMPLE_SPAN(lbl), (desc), (key), (acc)},                             \
   TIMUI_BORLAND_SEMANTIC_APPLICATION,                                         \
   TIMUI_BORLAND_EDITOR_NONE,                                                  \
   true}
#define SAMPLE_SAVE_CMD_(id, lbl, desc, key, acc)                              \
  {                                                                            \
    {(id), SAMPLE_SPAN(lbl), (desc), (key), (acc)},                            \
        TIMUI_BORLAND_SEMANTIC_SAVE, TIMUI_BORLAND_EDITOR_NONE, false          \
  }
  static const TimuiBorlandWorkbenchCommand commands[] = {
      SAMPLE_APP_CMD_(SAMPLE_OPEN, "Open file",
                      SAMPLE_SPAN("Open a path in a new window"),
                      SAMPLE_SPAN("F3"), 'O'),
      SAMPLE_APP_CMD_(SAMPLE_REOPEN, "Reopen file",
                      SAMPLE_SPAN("Reload the current saved path"),
                      ((TimuiBorlandSpan){NULL, 0}), 'R'),
      SAMPLE_APP_CMD_(SAMPLE_QUIT, "Quit", SAMPLE_SPAN("Close the application"),
                      SAMPLE_SPAN("Alt-X"), 'X'),
      SAMPLE_SAVE_CMD_(SAMPLE_COMPILE, "Make",
                       SAMPLE_SPAN("Save then compile and link with CC"),
                       SAMPLE_SPAN("F9"), 'M'),
      SAMPLE_SAVE_CMD_(SAMPLE_RUN, "Run",
                       SAMPLE_SPAN("Save, build and run with terminal input"),
                       SAMPLE_SPAN("Ctrl-F9"), 'R'),
      {{SAMPLE_CANCEL,
        SAMPLE_SPAN("Cancel compiler"),
        SAMPLE_SPAN("Cancel and reap the compiler group"),
        {NULL, 0},
        'C'},
       TIMUI_BORLAND_SEMANTIC_APPLICATION,
       TIMUI_BORLAND_EDITOR_NONE,
       false},
      SAMPLE_APP_CMD_(SAMPLE_OPEN_ACCEPT, "Accept path",
                      SAMPLE_SPAN("Open the entered path"),
                      SAMPLE_SPAN("Enter"), 'A'),
      SAMPLE_APP_CMD_(SAMPLE_MODAL_CANCEL, "Cancel path",
                      SAMPLE_SPAN("Dismiss the path dialog"),
                      SAMPLE_SPAN("Esc"), 'D'),
      SAMPLE_APP_CMD_(SAMPLE_HELP, "Help",
                      SAMPLE_SPAN("Show sample commands and available keys"),
                      SAMPLE_SPAN("F1"), 'H'),
      SAMPLE_APP_CMD_(SAMPLE_SAVE_AS, "Save As...",
                      SAMPLE_SPAN("Save the current buffer under another path"),
                      ((TimuiBorlandSpan){NULL, 0}), 'A'),
      SAMPLE_APP_CMD_(SAMPLE_STACK, "Stack",
                      SAMPLE_SPAN("Overlap all windows in a stack"),
                      ((TimuiBorlandSpan){NULL, 0}), 'S'),
      SAMPLE_APP_CMD_(SAMPLE_DOCK_LEFT, "Workspace",
                      SAMPLE_SPAN("Show or hide the Workspace dock"),
                      SAMPLE_SPAN("Alt-0"), 'W'),
      SAMPLE_APP_CMD_(SAMPLE_DOCK_RIGHT, "Ed",
                      SAMPLE_SPAN("Show or hide the Ed dock"),
                      SAMPLE_SPAN("Alt-E"), 'E'),
      SAMPLE_APP_CMD_(SAMPLE_DOCK_BOTTOM, "Messages",
                      SAMPLE_SPAN("Show or hide the Message dock"),
                      SAMPLE_SPAN("Alt-M"), 'M'),
      SAMPLE_APP_CMD_(SAMPLE_ABOUT, "About...",
                      SAMPLE_SPAN("Show version and copyright information"),
                      ((TimuiBorlandSpan){NULL, 0}), 'A'),
      SAMPLE_APP_CMD_(SAMPLE_ASK_ED, "Ask Ed...",
                      SAMPLE_SPAN("Ask OpenCode Ed (deepseek-v4.1-flash-free)"),
                      SAMPLE_SPAN("Alt-A"), 'K'),
      SAMPLE_APP_CMD_(
          SAMPLE_CONFIGURE_ED, "Configure Ed...",
          SAMPLE_SPAN("Configure Ed AI provider, endpoint, and model"),
          ((TimuiBorlandSpan){NULL, 0}), 'C'),
      SAMPLE_APP_CMD_(SAMPLE_COMPLETE, "Complete Symbol",
                      SAMPLE_SPAN("Show LSP / symbol auto-completion popup"),
                      SAMPLE_SPAN("Ctrl-Space"), 'L'),
      SAMPLE_APP_CMD_(SAMPLE_GOTO_DEF, "Go to Definition",
                      SAMPLE_SPAN("Jump to symbol definition via AST / LSP"),
                      SAMPLE_SPAN("Alt-G"), 'G'),
      SAMPLE_APP_CMD_(SAMPLE_HOVER, "Hover Info",
                      SAMPLE_SPAN("Show type and signature info at cursor"),
                      SAMPLE_SPAN("Alt-I"), 'I'),
      SAMPLE_APP_CMD_(SAMPLE_OUTLINE, "Symbol Outline...",
                      SAMPLE_SPAN("Browse AST functions, structs, and macros"),
                      SAMPLE_SPAN("Alt-O"), 'O'),
      SAMPLE_APP_CMD_(SAMPLE_DBG_BREAKPOINT, "Toggle Breakpoint",
                      SAMPLE_SPAN("Toggle debugger breakpoint on current line"),
                      SAMPLE_SPAN("Ctrl-F8"), 'B'),
      SAMPLE_SAVE_CMD_(SAMPLE_DBG_STEP_OVER, "Step Over",
                       SAMPLE_SPAN("Save, build and step over in debugger"),
                       SAMPLE_SPAN("F8"), 'S'),
      SAMPLE_SAVE_CMD_(SAMPLE_DBG_STEP_INTO, "Trace Into",
                       SAMPLE_SPAN("Save, build and trace into in debugger"),
                       SAMPLE_SPAN("F7"), 'T'),
      SAMPLE_SAVE_CMD_(SAMPLE_DBG_RUN_CURSOR, "Go to Cursor",
                       SAMPLE_SPAN("Save, build and run to cursor in debugger"),
                       SAMPLE_SPAN("F4"), 'U')};
#undef SAMPLE_APP_CMD_
#undef SAMPLE_SAVE_CMD_
  static const TimuiBorlandBinding bindings[] = {
      {SAMPLE_HELP, 0, TIMUI_KEY_F1, 0, 0, false},
      {SAMPLE_OPEN, 0, TIMUI_KEY_F3, 0, 0, false},
      {SAMPLE_QUIT, 0, TIMUI_KEY_UNKNOWN, 'x', TIMUI_MOD_ALT, false},
      {SAMPLE_DOCK_LEFT, 0, TIMUI_KEY_UNKNOWN, '0', TIMUI_MOD_ALT, false},
      {SAMPLE_DOCK_RIGHT, 0, TIMUI_KEY_UNKNOWN, 'e', TIMUI_MOD_ALT, false},
      {SAMPLE_ASK_ED, 0, TIMUI_KEY_UNKNOWN, 'a', TIMUI_MOD_ALT, false},
      /* Alt-M, not Alt-F3 or F6: those already close a window and cycle
       * windows. */
      {SAMPLE_DOCK_BOTTOM, 0, TIMUI_KEY_UNKNOWN, 'm', TIMUI_MOD_ALT, false},
      {TIMUI_BORLAND_COMMAND_NEXT_WINDOW, 0, TIMUI_KEY_UNKNOWN, 'n',
       TIMUI_MOD_ALT, false},
      {SAMPLE_COMPILE, 0, TIMUI_KEY_F9, 0, 0, false},
      {SAMPLE_COMPILE, 0, TIMUI_KEY_F9, 0, TIMUI_MOD_ALT, false},
      {SAMPLE_RUN, 0, TIMUI_KEY_F9, 0, TIMUI_MOD_CTRL, false},
      {SAMPLE_OPEN_ACCEPT, 2, TIMUI_KEY_ENTER, 0, 0, false},
      {SAMPLE_MODAL_CANCEL, 2, TIMUI_KEY_ESCAPE, 0, 0, false},
      {TIMUI_BORLAND_COMMAND_UNDO, 0, TIMUI_KEY_F11, 0, 0, false},
      {TIMUI_BORLAND_COMMAND_REDO, 0, TIMUI_KEY_F12, 0, 0, false},
      {SAMPLE_OUTLINE, 0, TIMUI_KEY_UNKNOWN, 'o', TIMUI_MOD_ALT, false},
      {SAMPLE_GOTO_DEF, 0, TIMUI_KEY_UNKNOWN, 'g', TIMUI_MOD_ALT, false},
      {SAMPLE_HOVER, 0, TIMUI_KEY_UNKNOWN, 'i', TIMUI_MOD_ALT, false},
      {SAMPLE_DBG_BREAKPOINT, 0, TIMUI_KEY_F8, 0, TIMUI_MOD_CTRL, false},
      {SAMPLE_DBG_STEP_OVER, 0, TIMUI_KEY_F8, 0, 0, false},
      {SAMPLE_DBG_STEP_INTO, 0, TIMUI_KEY_F7, 0, 0, false},
      {SAMPLE_DBG_RUN_CURSOR, 0, TIMUI_KEY_F4, 0, 0, false}};
  SampleFile *file = &app->files[0];
  app->ed.job = TURBO_C_JOB_INIT;
  app->lsp_job = TURBO_C_JOB_INIT;
  app->dbg.job = TURBO_C_JOB_INIT;
  app->dock_left =
      true; /* Left dock starts open; right and bottom docks start closed. */
  memset(&model, 0, sizeof model);
  model.value.views = model.views;
  model.value.documents = model.documents;
  model.value.scopes = model.scopes;
  model.value.workspace.windows = model.windows;
  model.value.workspace.epoch = 1;
  model.scopes[0] = (TimuiBorlandScope){1, 1, 0, 0, 0, false, false};
  model.value.scope_count = 1;
  file->id = sample_id_(app);
  file->generation = 1;
  memcpy(file->path, app->args.path, strlen(app->args.path) + 1u);
  sample_title_(file->path, file->title, sizeof file->title);
  if (!sample_load_(app, file->path, file->id, file->generation, &file->text))
    return 0;
  app->file_count = 1;
  if (docked) {
    (void)sample_dock_frame_(app); /* the Left Dock shows for this file */
    area = sample_canvas_(app);
  }
  model.documents[0] = (TimuiBorlandWorkbenchDocument){file->id, 1, file->text};
  model.value.document_count = 1;
  if (!sample_add_view_(app, &model, file->text,
                        (TimuiBorlandSpan){file->title, strlen(file->title)}, 1,
                        area))
    return 0;
  /* The scripted demo explicitly exercises a shared document in two views.
   * Interactive and --frames startup retain the single-window default. */
  if (app->args.demo) {
    TimuiRect second = area;
    if (area.w > 8 && area.h > 5) {
      second.x += 3;
      second.y += 2;
      second.w -= 3;
      second.h -= 2;
    }
    if (!sample_add_view_(app, &model, file->text,
                          (TimuiBorlandSpan){file->title, strlen(file->title)},
                          1, second))
      return 0;
  }
  model.scopes[0].initial_focus = model.value.workspace.focus;
  options.bounds = bounds;
  options.max_model_bytes = 4u * 1024u * 1024u;
  options.max_proposal_bytes = 16u * 1024u * 1024u;
  options.max_pending_bytes = 2u * 1024u * 1024u;
  options.max_effect_bytes = 16u * 1024u * 1024u;
  memset(&config, 0, sizeof config);
  config.style = app->style;
  config.keymap = app->args.emacs_keys ? TIMUI_BORLAND_KEYMAP_EMACS
                                       : TIMUI_BORLAND_KEYMAP_BORLAND;
  config.commands = commands;
  config.command_count = sizeof commands / sizeof commands[0];
  config.bindings = bindings;
  config.binding_count = (sizeof bindings / sizeof bindings[0]) -
                         ((app->tty_session || app->run_supported) ? 0u : 4u);
  config.enabled = sample_enabled_;
  config.enabled_context = app;
  config.checked = sample_checked_;
  config.checked_context = app;
  config.max_scratch_bytes = 16u * 1024u * 1024u;
  config.drag_delay_ms = 80;
  config.repeat_delay_ms = 40;
  /* The facade owns a local clipboard. Terminal bracketed paste still works. */
  config.external_clipboard = false;
  config.files = sample_files_(app, entries);
  sample_menu_config_(app, &config);
  app->editor_config = config;
  app->editor_config.files = (TimuiBorlandFileList){NULL, 0, {NULL, 0}};
  if (timui_borland_workbench_editor_create(
          &app->context, &options, &model.value, &config, &app->workbench) !=
      TIMUI_BORLAND_OK)
    return 0;
  app->workbench_id = options.id;
  app->workbench_generation = options.generation;
  return 1;
}

/* The plain form, for tests that build the app by hand. Inline, so that a
 * program that does not call it gets no unused-function warning. */
static inline int sample_create_(SampleApp *app, TimuiRect bounds) {
  return sample_create_in_(app, bounds, false);
}

/* Effects and demo helpers use the public facade/model above; no editor input
 * math or per-event edit batches are assembled by the application. */
#include "borland_sample_effects.h"
#include "borland_sample_demo.h"

static int sample_job_poll_(SampleApp *app) {
  size_t old = app->tool_len;
  (void)sample_ed_poll_(app);
  (void)sample_lsp_poll_(app);
  (void)sample_dbg_poll_(app);
  if (app->job.state == TURBO_C_JOB_IDLE)
    return 1;
  TurboCResult poll_res = turbo_c_job_poll(&app->job, timui_now_ms());
  if (poll_res == TURBO_C_IO_ERROR)
    sample_log_message_(app, "Job poll: I/O failure");
  app->tool_len =
      borland_sample_printable(app->job.output, app->job.output_len,
                               app->tool_text, sizeof app->tool_text);
  app->tool_truncated = app->job.truncated != 0;
  if (old != app->tool_len)
    timui_request_redraw(app->ui);
  if (app->job.state == TURBO_C_JOB_DONE) {
    app->compile_finished = true;
    app->compile_outcome = app->job.outcome;
    app->compile_exit =
        app->job.term_signal ? 128 + app->job.term_signal : app->job.exit_code;
    if (app->run_phase == SAMPLE_RUN_BUILDING) {
      if (app->compile_outcome == TURBO_C_JOB_EXITED && !app->compile_exit)
        app->run_phase = SAMPLE_RUN_READY;
      else {
        if (app->compile_outcome == TURBO_C_JOB_CANCELLED) {
          sample_message_(app, "Run build cancelled", false);
          sample_log_message_(app, "Run build cancelled");
        } else if (app->compile_outcome == TURBO_C_JOB_TIMED_OUT) {
          sample_message_(app, "Run build timed out", true);
          sample_log_message_(app, "Run build timed out");
        } else if (app->compile_outcome == TURBO_C_JOB_IO_FAILED) {
          sample_message_(app, "Run build I/O failure", true);
          sample_log_message_(app, "Run build I/O failure");
        } else {
          char message[128];
          (void)snprintf(message, sizeof message, "Run build failed: %d",
                         app->compile_exit);
          sample_message_(app, message, true);
          sample_log_message_(app, message);
        }
        if (app->run_supported)
          app->dock_bottom = true;
        sample_run_artifact_remove_(app);
        app->run_phase = SAMPLE_RUN_IDLE;
      }
    } else if (!app->error[0] &&
               (!app->status[0] ||
                !strcmp(app->status, "Saved exact requested snapshot"))) {
      char title[sizeof app->tool_title];
      if (sample_tool_title_(app, title, sizeof title))
        sample_message_(app, title, false);
    }
    if (turbo_c_job_release(&app->job) != TURBO_C_OK)
      return 0;
    timui_request_redraw(app->ui);
  }
  return sample_tool_sync_(app);
}
static int sample_command_help_(SampleApp *app, TimuiFrame *frame,
                                TimuiRect rect, TimuiStyle style) {
  static const uint64_t editor[] = {SAMPLE_HELP,
                                    TIMUI_BORLAND_COMMAND_SAVE,
                                    SAMPLE_OPEN,
                                    TIMUI_BORLAND_COMMAND_CLOSE,
                                    TIMUI_BORLAND_COMMAND_NEXT_WINDOW,
                                    TIMUI_BORLAND_COMMAND_ZOOM,
                                    TIMUI_BORLAND_COMMAND_MENU,
                                    SAMPLE_QUIT};
  static const uint64_t turbo[] = {SAMPLE_HELP,
                                   TIMUI_BORLAND_COMMAND_SAVE,
                                   SAMPLE_OPEN,
                                   TIMUI_BORLAND_COMMAND_CLOSE,
                                   TIMUI_BORLAND_COMMAND_NEXT_WINDOW,
                                   SAMPLE_COMPILE,
                                   TIMUI_BORLAND_COMMAND_MENU,
                                   SAMPLE_QUIT};
  static const uint64_t readonly[] = {SAMPLE_HELP,
                                      SAMPLE_OPEN,
                                      TIMUI_BORLAND_COMMAND_CLOSE,
                                      TIMUI_BORLAND_COMMAND_NEXT_WINDOW,
                                      TIMUI_BORLAND_COMMAND_MENU,
                                      SAMPLE_QUIT};
  bool has_toolchain = sample_app_profile_(app)->has_toolchain;
  const uint64_t *ids = app->args.read_only ? readonly
                        : has_toolchain     ? turbo
                                            : editor;
  size_t count = app->args.read_only ? sizeof readonly / sizeof readonly[0]
                 : has_toolchain     ? sizeof turbo / sizeof turbo[0]
                                     : sizeof editor / sizeof editor[0];
  TimuiTextSpan spans[32];
  TimuiTextBlockOptions options = {TIMUI_TEXT_WRAP_NONE, TIMUI_TEXT_ALIGN_START,
                                   1};
  int at = 0;
  size_t i;
  if (app->args.read_only)
    spans[at++] = (TimuiTextSpan){
        {"Read-only: ", 11}, style, NULL, TIMUI_TEXT_SPAN_STYLE};
  for (i = 0; i < count; ++i) {
    TimuiBorlandCommand command;
    if (timui_borland_workbench_editor_command(app->workbench, ids[i],
                                               &command) != TIMUI_BORLAND_OK)
      return 0;
    if (command.shortcut.len) {
      spans[at++] =
          (TimuiTextSpan){{command.shortcut.ptr, command.shortcut.len},
                          style,
                          NULL,
                          TIMUI_TEXT_SPAN_STYLE};
      spans[at++] =
          (TimuiTextSpan){{" ", 1}, style, NULL, TIMUI_TEXT_SPAN_STYLE};
    }
    spans[at++] = (TimuiTextSpan){{command.label.ptr, command.label.len},
                                  style,
                                  NULL,
                                  TIMUI_TEXT_SPAN_STYLE};
    spans[at++] = (TimuiTextSpan){{" ", 1}, style, NULL, TIMUI_TEXT_SPAN_STYLE};
  }
  (void)timui_text_block(frame, rect, spans, at, options);
  return 1;
}
static void sample_paint_chrome_extras_(SampleApp *app,
                                        TimuiCellBuffer *buffer) {
  SampleModel model;
  size_t i;
  if (!app->workbench || !sample_model_(app, &model))
    return;
  /* Modified indicator on active dirty editor window and Workspace sidebar. */
  if (app->run_supported && !app->modal &&
      model.value.workspace.window_count > 0) {
    const char *mod_glyph = app->args.ascii ? "*" : "\342\230\274";
    size_t mod_len = app->args.ascii ? 1u : 3u;
    const TimuiBorlandWindowState *w =
        &model.windows[model.value.workspace.window_count - 1u];
    if (w->scope_id == 1 && w->id == model.value.workspace.active_window) {
      SampleFile *f = NULL;
      if (sample_active_editor_view_(app, &model, &f, NULL) && f && f->text &&
          timui_borland_text_dirty(f->text)) {
        int by = w->rect.y + w->rect.h - 1;
        int bx = w->rect.x + 2;
        if (by > 0 && by < buffer->h - 1 && bx > 0 &&
            bx + 2 < w->rect.x + w->rect.w && bx + 2 < buffer->w) {
          TimuiCell *existing = timui_cells_get(buffer, bx, by);
          if (existing &&
              (existing->codepoint == 0x2550u || existing->codepoint == '-')) {
            TimuiStyle ms = {existing->fg, existing->bg, existing->attrs};
            timui_draw_text(buffer, bx, by, (TimuiStr){mod_glyph, mod_len}, ms);
          }
        }
      }
    }
    if (app->dock_left && app->dock_layout.left.pane.w > 4) {
      TimuiRect lp = app->dock_layout.left.pane;
      for (i = 0; i < app->file_count && (int)i + 1 < lp.h; ++i) {
        if (app->files[i].text &&
            timui_borland_text_dirty(app->files[i].text)) {
          int tx = lp.x + lp.w - 2;
          int ty = lp.y + 1 + (int)i;
          if (tx > lp.x + 1 + (int)strlen(app->files[i].title)) {
            TimuiCell *c = timui_cells_get(buffer, tx, ty);
            if (c && c->codepoint == ' ') {
              TimuiStyle s = {0xffff55u, c->bg, TIMUI_ATTR_BOLD};
              timui_draw_text(buffer, tx, ty, (TimuiStr){"*", 1}, s);
            }
          }
        }
      }
    }
  }
  /* Field prompt labels on 60x7 Search (Find / Replace) dialog cards. */
  if (app->modal && model.value.workspace.window_count > 0 &&
      model.value.view_count > 0) {
    const TimuiBorlandWindowState *mw =
        &model.windows[model.value.workspace.window_count - 1u];
    const TimuiBorlandWorkbenchEditorView *mv =
        &model.views[model.value.view_count - 1u];
    if (((*mv).frame_flags & TIMUI_BORLAND_FRAME_CARD) &&
        !mv->options.read_only && mw->rect.h == 7 && mw->rect.w >= 24 &&
        app->search.request) {
      TimuiStyle lbl_style = {0x000000u, 0xaaaaaau, 0};
      TimuiStyle key_style = {0xffff55u, 0xaaaaaau, TIMUI_ATTR_BOLD};
      const char *label =
          app->search.replacement ? "New text:" : "Text to find:";
      if (label) {
        int lx = mw->rect.x + 3;
        int ly = mw->rect.y + 1;
        size_t llen = strlen(label);
        timui_draw_text(buffer, lx, ly, (TimuiStr){label, llen}, lbl_style);
        timui_draw_text(buffer, lx, ly, (TimuiStr){label, 1}, key_style);
        if (app->search.request && app->search.replacement &&
            app->search.query_len > 0 && mw->rect.w > 30) {
          char find_info[64];
          int fn = snprintf(
              find_info, sizeof find_info, "(Find: %.*s)",
              (int)(app->search.query_len > 20 ? 20 : app->search.query_len),
              app->search.query);
          if (fn > 0) {
            size_t flen = (size_t)fn;
            int fx = mw->rect.x + mw->rect.w - 3 - (int)flen;
            if (fx > lx + (int)llen + 2)
              timui_draw_text(buffer, fx, ly, (TimuiStr){find_info, flen},
                              lbl_style);
          }
        }
      }
    }
    sample_paint_help_and_about_(app, buffer, mw);
    sample_paint_ed_config_(app, buffer, mw);
    sample_paint_outline_modal_(app, buffer, mw);
  }
  sample_paint_intelligence_overlay_(app, &model, buffer);
}
static int sample_paint_(SampleApp *app, TimuiFrame *frame, TimuiRect root) {
  TimuiCellBuffer *buffer = timui_frame_buffer(frame);
  TimuiResolvedStyle status_style;
  if (timui_borland_part_style(&app->context, &app->style,
                               TIMUI_BORLAND_PART_STATUS, 0, NULL, NULL, NULL,
                               &status_style) != TIMUI_BORLAND_OK)
    return 0;
  sample_paint_chrome_extras_(app, buffer);
  if (root.h > 0) {
    /* Keep the facade's last-row position/dirty/refusal status visible.
     * Tiny terminals collapse to one application row. */
    TimuiRect status = TIMUI_RECT(
        root.x, root.y + root.h - (app->run_supported || root.h < 4 ? 1 : 2),
        root.w, 1);
    int help_ok = 1;
    timui_draw_fill(buffer, status, status_style.style);
    timui_push_clip(frame, status);
    if (app->status[0])
      timui_draw_text(buffer, status.x, status.y,
                      (TimuiStr){app->status, strlen(app->status)},
                      status_style.style);
    else
      help_ok = sample_command_help_(app, frame, status, status_style.style);
    timui_pop_clip(frame);
    if (!help_ok)
      return 0;
  }
  return 1;
}
/* A published terminal is consumed even when its model update is refused.
 * Hold its identified receipt until settlement succeeds; never replay it. */
static int sample_settle_(SampleApp *app) {
  TimuiBorlandResult result;
  if (!app->paste_receipt.paste_id)
    return 1;
  result = timui_borland_workbench_editor_paste_settle(app->workbench,
                                                       &app->paste_receipt);
  if (result == TIMUI_BORLAND_OUT_OF_MEMORY) {
    sample_message_(app, "Paste settlement allocation refused; retry pending",
                    false);
    return 0;
  }
  if (result != TIMUI_BORLAND_OK && result != TIMUI_BORLAND_STALE) {
    sample_message_(app, "Paste settlement identity/limit refused", true);
    app->failed = app->done = true;
    return 0;
  }
  memset(&app->paste_receipt, 0, sizeof app->paste_receipt);
  return 1;
}
static int sample_outcome_(SampleApp *app,
                           const TimuiBorlandWorkbenchOutcome *outcome,
                           TimuiBorlandWorkbenchOutbox *box) {
  if (!outcome->accepted) {
    char message[192];
    (void)snprintf(message, sizeof message,
                   "Operation refused: %s (input consumed once)",
                   timui_borland_error_string(outcome->result));
    sample_message_(app, message, true);
    if (outcome->paste_terminal.paste_id && !outcome->paste_settled) {
      if (app->paste_receipt.paste_id)
        return 0;
      app->paste_receipt = outcome->paste_terminal;
      (void)sample_settle_(app);
    }
    return 1;
  }
  return outcome->result == TIMUI_BORLAND_OK && sample_effects_(app, box);
}
static uint64_t sample_revisions_(const SampleApp *app) {
  uint64_t sum = 0;
  size_t i;
  for (i = 0; i < app->file_count; ++i) {
    TimuiBorlandTextSnapshot snap;
    if (app->files[i].text &&
        timui_borland_text_snapshot(app->files[i].text, &snap) ==
            TIMUI_BORLAND_OK)
      sum ^= snap.revision + (uint64_t)i * 0x9e3779b97f4a7c15ull;
  }
  return sum;
}

static bool sample_status_is_transient_(const char *s) {
  return s && s[0] &&
         (s[0] == '[' || !strncmp(s, "Saved", 5) ||
          !strncmp(s, "compiler:", 9) || !strncmp(s, "Run ", 4) ||
          !strncmp(s, "Find", 4) || !strncmp(s, "Cancelled Search", 16) ||
          !strncmp(s, "Replace All", 11) || !strncmp(s, "Opened", 6) ||
          !strncmp(s, "Reopened", 8) || !strncmp(s, "Defined at", 10) ||
          !strncmp(s, "Jumped to", 9) || !strncmp(s, "Breakpoint", 10) ||
          !strncmp(s, "Debugger:", 9));
}

/* Controlled frame wiring. The facade owns ordered routing, editor hit math,
 * mutations, shared-view rebase, paste and clipboard state.
 * Private explicit UI time for the native clock seam; I/O keeps real time. */
static int sample_frame_at_(SampleApp *app, TimuiFrame *frame,
                            uint64_t now_ms) {
  TimuiRect root = timui_root(frame);
  TimuiBorlandWorkbenchEditorInput input;
  TimuiBorlandWorkbenchProposal *proposal = app->proposal, *slot[1] = {NULL};
  TimuiBorlandWorkbenchQueue queue =
      TIMUI_BORLAND_WORKBENCH_QUEUE_INIT(slot, 1);
  TimuiBorlandWorkbenchOutbox *box = NULL;
  TimuiBorlandResult result;
  TimuiBorlandDockSpec docks;
  TimuiResult ended;
  int ok = 1;
  app->proposal = NULL;
  app->retry = false;
  app->desktop = root;
  if (app->desktop.h >= 4) {
    ++app->desktop.y; /* Stock menu above windows; status row(s) below. */
    app->desktop.h -= app->run_supported ? 2 : 3;
  } else if (app->desktop.h > 0)
    --app->desktop.h;
  if (!app->workbench && !sample_create_in_(app, app->desktop, true))
    ok = 0;
  memset(&docks, 0, sizeof docks);
  if (ok)
    docks = sample_dock_frame_(app);
  if (ok && !proposal && !sample_tool_sync_(app))
    ok = 0;
  if (ok && timui_borland_workbench_editor_layout(app->workbench, &docks) !=
                TIMUI_BORLAND_OK)
    ok = 0;
  memset(&input, 0, sizeof input);
  input.now_ms = now_ms;
  if (ok) {
    if (!sample_search_ack_(app) || !sample_save_as_ack_(app) ||
        !sample_settle_(app))
      app->retry = true;
    else if (!proposal) {
      if (!app->modal) {
        sample_ed_input_handle_(app, frame);
        sample_complete_handle_(app, frame);
      } else if (app->about_visible) {
        sample_card_modal_handle_(app, frame, 0, NULL);
      } else if (app->ed.config_visible) {
        sample_ed_config_handle_(app, frame);
      } else if (app->outline.visible) {
        sample_card_modal_handle_(app, frame, app->outline.count,
                                  &app->outline.selected);
      }
      result = timui_borland_workbench_reduce(app->workbench, frame, &input,
                                              &proposal);
      if (result != TIMUI_BORLAND_BUSY && result != TIMUI_BORLAND_OK) {
        char message[160];
        (void)snprintf(message, sizeof message,
                       "Input reduction refused: %s; accepted model preserved",
                       timui_borland_error_string(result));
        sample_message_(app, message, true);
        app->retry = true;
      }
    }
    if (proposal && !app->retry) {
      result = timui_borland_workbench_publish(frame, &proposal, &queue);
      if (result != TIMUI_BORLAND_OK) {
        sample_message_(app, "Publication refused; input remains unclaimed",
                        true);
        if (result == TIMUI_BORLAND_OUT_OF_MEMORY ||
            result == TIMUI_BORLAND_BUSY) {
          app->proposal = proposal;
          proposal = NULL;
          app->retry = true;
        }
      }
    }
    if (ok && !sample_dock_paint_(app, frame))
      ok = 0;
    if (ok)
      sample_syntax_(app, &input);
    if (ok && (timui_borland_workbench_draw(app->workbench, frame, &input) !=
                   TIMUI_BORLAND_OK ||
               !sample_paint_(app, frame, root)))
      ok = 0;
    if ((app->ed.input_focused && app->dock_right && !app->modal) ||
        (app->modal && (app->ed.config_visible || app->outline.visible)))
      (void)timui_frame_cursor(frame, 0u, 0u, 0, 0, false);
  }
  ended = timui_end_result(frame);
  if (ended != TIMUI_OK && ended != TIMUI_ERR_WOULD_BLOCK)
    ok = 0;
  timui_borland_workbench_proposal_release(&proposal);
  if (app->run_supported && !app->modal && !app->error[0] &&
      sample_status_is_transient_(app->status) && app->status_set_ms > 0 &&
      now_ms > app->status_set_ms + 3000u) {
    app->status[0] = 0;
    timui_request_redraw(app->ui);
  }
  if (timui_borland_workbench_queue_pop(&queue, &proposal) ==
      TIMUI_BORLAND_OK) {
    uint64_t rev_before = sample_revisions_(app);
    bool was_modal = app->modal;
    char status_before[sizeof app->status];
    bool had_transient_status = sample_status_is_transient_(app->status);
    memcpy(status_before, app->status, sizeof status_before);
    TimuiBorlandWorkbenchOutcome outcome =
        timui_borland_workbench_update(app->workbench, &proposal, &box);
    if (!sample_outcome_(app, &outcome, box))
      ok = 0;
    if (outcome.accepted && !was_modal && !app->modal && !app->error[0] &&
        had_transient_status && strcmp(app->status, status_before) == 0 &&
        sample_revisions_(app) != rev_before)
      app->status[0] = 0;
    timui_borland_workbench_outbox_release(&box);
    timui_request_redraw(app->ui);
  }
  timui_borland_workbench_proposal_release(&proposal);
  ++app->rendered;
  return ok;
}
static int sample_frame_(SampleApp *app, TimuiFrame *frame) {
  return sample_frame_at_(app, frame, timui_now_ms());
}
/* Query the configured output terminal between frames. Scripted demos own
 * their geometry; non-tty and transient zero-size reports keep the accepted
 * size. Cache only a successful atomic resize, including the first query. */
static TimuiResult sample_resize_(SampleApp *app, int output_fd,
                                  const TimuiOutputStatus *output) {
  int w = 0, h = 0, px_w = 0, px_h = 0;
  TimuiResult result;
  if (app->args.demo ||
      timui_term_size_pixels(output_fd, &w, &h, &px_w, &px_h) != TIMUI_OK ||
      w <= 0 || h <= 0)
    return TIMUI_OK;
  if (w == app->terminal_w && h == app->terminal_h &&
      px_w == app->terminal_px_w && px_h == app->terminal_px_h)
    return TIMUI_OK;
  /* Finish owned output before changing its geometry. Keep new input queued
   * until the next frame can reduce it against the current terminal size. */
  if (output->lifecycle != TIMUI_OUTPUT_LIVE || output->physical_debt)
    return TIMUI_ERR_WOULD_BLOCK;
  result = timui_ui_resize_pixels(app->ui, w, h, px_w, px_h);
  if (result != TIMUI_OK)
    return result;
  app->terminal_w = w;
  app->terminal_h = h;
  app->terminal_px_w = px_w;
  app->terminal_px_h = px_h;
  timui_full_redraw(app->ui);
  return TIMUI_OK;
}
#include "borland_sample_run.h"
static void sample_wait_(SampleApp *app) {
  struct pollfd fds[5];
  int count = 0, milliseconds = 16;
  uint64_t now = timui_now_ms(), deadline;
  TimuiInputStatus input;
  TimuiBorlandWorkbenchWakeup wakeup;
  if (app->retry || app->paste_receipt.paste_id) {
    (void)poll(NULL, 0, 16);
    return;
  }
  if (timui_input_status(app->ui, &input) == TIMUI_OK && input.queued)
    milliseconds = 0;
  if (app->workbench &&
      timui_borland_workbench_wakeup(app->workbench, &wakeup) ==
          TIMUI_BORLAND_OK &&
      wakeup.pending) {
    deadline = wakeup.deadline_ms;
    if (deadline <= now)
      milliseconds = 0;
    else if (deadline - now < (uint64_t)milliseconds)
      milliseconds = (int)(deadline - now);
  }
  {
    TurboCJob *const jobs[4] = {&app->job, &app->ed.job, &app->lsp_job,
                                &app->dbg.job};
    size_t j;
    for (j = 0; j < 4u; ++j) {
      if (jobs[j]->state != TURBO_C_JOB_IDLE) {
        deadline = turbo_c_job_deadline(jobs[j]);
        if (deadline <= now)
          milliseconds = 0;
        else if (deadline - now < (uint64_t)milliseconds)
          milliseconds = (int)(deadline - now);
        if (jobs[j]->pipe_fd >= 0)
          fds[count++] = (struct pollfd){jobs[j]->pipe_fd, POLLIN, 0};
      }
    }
  }
  fds[count++] = (struct pollfd){
      app->input_pipe[0] >= 0 ? app->input_pipe[0] : STDIN_FILENO, POLLIN, 0};
  (void)poll(fds, (nfds_t)count, milliseconds);
}
static void sample_cleanup_(SampleApp *app) {
  static const char *const cancel_msgs[4] = {
      "Cancelling compiler; waiting for process-group reap",
      "Cancelling Ed; waiting for process-group reap",
      "Cancelling LSP; waiting for process-group reap",
      "Cancelling debugger; waiting for process-group reap"};
  TurboCJob *const jobs[4] = {&app->job, &app->ed.job, &app->lsp_job,
                              &app->dbg.job};
  size_t i, j;
  uint64_t stopping = timui_now_ms();
  bool warned = false;
  /* Kernel-stalled children can outlive a deadline. Keep the PID/owner and
   * future polling ticks until release succeeds; never abandon a live group. */
  for (j = 0; j < 4u; ++j) {
    if (jobs[j]->state != TURBO_C_JOB_IDLE) {
      (void)turbo_c_job_cancel(jobs[j], timui_now_ms());
      sample_message_(app, cancel_msgs[j], false);
      while (jobs[j]->state != TURBO_C_JOB_IDLE) {
        (void)sample_job_poll_(app);
        if (jobs[j]->state != TURBO_C_JOB_IDLE) {
          struct pollfd fd = {jobs[j]->pipe_fd, POLLIN, 0};
          if (!warned && timui_now_ms() - stopping >= 3000 && app->ui) {
            TimuiFrame *frame = NULL;
            warned = true;
            sample_message_(
                app,
                "Shutdown blocked: compiler not yet reapable after SIGKILL",
                false);
            (void)timui_output_progress(app->ui, timui_now_ms(), NULL);
            if (timui_begin_nonblocking_result(app->ui, &frame) == TIMUI_OK &&
                frame) {
              (void)sample_paint_(app, frame, timui_root(frame));
              (void)timui_end_result(frame);
              (void)timui_output_progress(app->ui, timui_now_ms(), NULL);
            }
          }
          (void)poll(&fd, 1, 16);
        }
      }
    }
  }
  sample_run_cleanup_(app);
  if (app->run_supported)
    (void)write(STDOUT_FILENO, "\x1b[?1039l\x1b[?1036l", 16);
  if (app->ui) {
    TimuiOutputStatus status;
    TimuiResult closed = timui_close_result(app->ui, timui_now_ms() + 1000);
    if (closed != TIMUI_OK || timui_close_release(&app->ui) != TIMUI_OK) {
      (void)timui_close_abandon(&app->ui, timui_now_ms(), &status);
      app->failed = true;
      (void)snprintf(app->error, sizeof app->error,
                     "Output close did not settle");
    }
  }
  timui_borland_workbench_proposal_release(&app->proposal);
  timui_borland_workbench_action_release(&app->search.request);
  timui_borland_text_snapshot_release(&app->save_as.snapshot);
  timui_borland_workbench_destroy(&app->workbench);
  (void)timui_borland_text_destroy(&app->tool_document);
  (void)timui_borland_text_destroy(&app->path_document);
  for (i = 0; i < app->file_count; ++i)
    (void)timui_borland_text_destroy(&app->files[i].text);
  timui_borland_text_snapshot_release(&app->demo.baseline);
  timui_borland_scratch_free(&app->scratch);
  if (app->input_pipe[0] >= 0)
    (void)close(app->input_pipe[0]);
  if (app->input_pipe[1] >= 0)
    (void)close(app->input_pipe[1]);
}
static int borland_sample_run_profile(int argc, char **argv,
                                      const SampleWorkbenchProfile *profile) {
  SampleApp *app;
  BorlandSampleArgs args;
  struct sigaction previous[5];
  size_t installed;
  TimuiConfig config = TIMUI_CONFIG_INIT;
  TimuiOutputOptions output = TIMUI_OUTPUT_OPTIONS_INIT;
  int result;
  const char *lang_name;
  if (!profile)
    profile = &sample_profile_editor_;
  if (borland_sample_parse_args(argc, (const char *const *)argv,
                                profile->default_filename,
                                &args) != TURBO_C_OK) {
    fprintf(stderr, "Invalid arguments; use --help\n");
    return 1;
  }
  if (args.help) {
    printf(
        "%s [PATH] [--ascii] [--read-only] [--frames N]\n"
        "  --keys borland|emacs selects editing keys (default borland).\n"
        "  --lang c|haskell|scheme|prolog selects language syntax and tools.\n"
        "  --demo PATH edits, undoes, saves, reopens and closes the "
        "selected file.\n"
        "  --frames N captures bounded interactive frames without scripted "
        "edits.\n"
        "  --read-only disables file edits, Save and Compile; app dialogs "
        "remain editable.\n"
        "  --compile-timeout-ms N  --cancel-compile (Turbo demo only)\n"
        "  Turbo: CC (default cc) and CFLAGS are literal argv, without "
        "shell evaluation.\n"
        "  Ed: TIMUI_ED_MODEL (default opencode/deepseek-v4.1-flash-free), "
        "Alt-A "
        "Ask Ed...\n",
        profile->prog_name);
    return 0;
  }
  app = (SampleApp *)calloc(1, sizeof *app);
  if (!app)
    return 1;
  app->args = args;
  lang_name = args.lang ? args.lang : getenv("TIMUI_LANG");
  if (lang_name && lang_name[0])
    app->lang_override = sample_language_by_name_(lang_name);
  app->profile =
      sample_workbench_profile_for_lang_(profile, app->lang_override);
  app->turbo = app->profile->has_toolchain;
  app->job = TURBO_C_JOB_INIT;
  app->ed.job = TURBO_C_JOB_INIT;
  app->lsp_job = TURBO_C_JOB_INIT;
  app->dbg.job = TURBO_C_JOB_INIT;
  app->run = TURBO_C_RUN_INIT;
  app->input_pipe[0] = app->input_pipe[1] = -1;
  app->demo.started = timui_now_ms();
  sample_stop = 0;
  if (!sample_signals_(previous, &installed)) {
    sample_signals_restore_(previous, installed);
    free(app);
    return 1;
  }
  /* Scripted demo and bounded non-tty capture own an input pipe. Its writer
   * remains open, so no EOF or inherited shell command can masquerade as keys.
   */
  if ((args.demo || (args.frames && !isatty(STDIN_FILENO))) &&
      (pipe(app->input_pipe) < 0 ||
       fcntl(app->input_pipe[0], F_SETFD, FD_CLOEXEC) < 0 ||
       fcntl(app->input_pipe[1], F_SETFD, FD_CLOEXEC) < 0)) {
    app->failed = true;
    goto finish;
  }
  config.title = profile->title;
  config.input_fd = app->input_pipe[0] >= 0 ? app->input_pipe[0] : STDIN_FILENO;
  app->tty_session = !args.demo && !args.frames && isatty(config.input_fd) &&
                     isatty(config.output_fd);
  app->run_supported =
      app->tty_session && tcgetpgrp(config.input_fd) == getpgrp();
  config.flags = TIMUI_FLAG_ALT_SCREEN | TIMUI_FLAG_MOUSE |
                 TIMUI_FLAG_MOUSE_DRAG | TIMUI_FLAG_BRACKETED_PASTE |
                 TIMUI_FLAG_HIDE_CURSOR |
                 (app->run_supported ? TIMUI_FLAG_KITTY_KEYBOARD : 0u);
  output.mode = TIMUI_OUTPUT_RETAINED;
  output.max_pending_bytes = 1024u * 1024u;
  if (timui_borland_context_init(&app->context, NULL) != TIMUI_BORLAND_OK ||
      timui_borland_scratch_init(&app->scratch, &app->context, 128u * 1024u) !=
          TIMUI_BORLAND_OK) {
    app->failed = true;
    goto finish;
  }
  if (!sample_ui_open_(app, &config, &output)) {
    app->failed = true;
    goto finish;
  }
  while (!app->done && !sample_stop) {
    TimuiFrame *frame = NULL;
    TimuiOutputStatus status;
    TimuiResult progress;
    TimuiResult begun, resized;
    if (app->run_phase == SAMPLE_RUN_CLOSING ||
        app->run_phase == SAMPLE_RUN_RUNNING ||
        app->run_phase == SAMPLE_RUN_USER_SCREEN) {
      if (!sample_run_step_(app, &config, &output)) {
        app->failed = true;
        break;
      }
      if (app->run_phase != SAMPLE_RUN_IDLE)
        (void)poll(NULL, 0, 16);
      continue;
    }
    progress = timui_output_progress(app->ui, timui_now_ms(), &status);
    if ((progress != TIMUI_OK && progress != TIMUI_ERR_WOULD_BLOCK) ||
        !sample_job_poll_(app)) {
      sample_message_(app, "Native output or compiler ownership failed", true);
      app->failed = true;
      break;
    }
    resized = sample_resize_(app, config.output_fd, &status);
    if (resized == TIMUI_ERR_WOULD_BLOCK ||
        resized == TIMUI_ERR_OUT_OF_MEMORY) {
      /* Queued input must not turn a deferred resize into a busy loop. */
      (void)poll(NULL, 0, 16);
      continue;
    }
    if (resized != TIMUI_OK) {
      sample_message_(app, "Native terminal resize failed", true);
      app->failed = true;
      break;
    }
    begun = timui_begin_nonblocking_result(app->ui, &frame);
    if (begun == TIMUI_ERR_EOF)
      break;
    if (begun != TIMUI_OK && begun != TIMUI_ERR_WOULD_BLOCK) {
      sample_message_(app, "Native input failed", true);
      app->failed = true;
      break;
    }
    if (frame && !sample_frame_(app, frame)) {
      sample_message_(app, "Frame or workbench transaction refused", true);
      app->failed = true;
      break;
    }
    if (app->run_phase == SAMPLE_RUN_READY && !sample_run_prepare_(app)) {
      app->failed = true;
      break;
    }
    if (app->workbench && !sample_demo_step_(app)) {
      sample_message_(app, "Demo failed: actual routed model/file predicate",
                      true);
      app->failed = true;
      break;
    }
    if (args.frames && app->rendered >= args.frames)
      break;
    if (!app->done)
      sample_wait_(app);
  }
finish:
  if (args.demo && !app->failed && app->demo.close != 2) {
    sample_message_(app, "Demo incomplete: requested workflow was interrupted",
                    true);
    app->failed = true;
  }
  sample_cleanup_(app);
  sample_signals_restore_(previous, installed);
  if (args.demo) {
    printf("open=%d edit=%d undo=%d redo=%d save=%d reopen=%d close=%d "
           "shared=%d tiny=%d\n",
           app->demo.open, app->demo.edit, app->demo.undo, app->demo.redo,
           app->demo.save, app->demo.reopen, app->demo.close, app->demo.shared,
           app->demo.tiny);
    if (profile->has_toolchain && app->compile_finished) {
      if (app->compile_outcome == TURBO_C_JOB_CANCELLED)
        printf("compile=cancelled\n");
      else if (app->compile_outcome == TURBO_C_JOB_TIMED_OUT)
        printf("compile=timeout\n");
      else if (app->compile_outcome == TURBO_C_JOB_IO_FAILED)
        printf("compile=io-failure\n");
      else
        printf("compile=%d\n", app->compile_exit);
      printf("tool_text_bytes=%zu truncated=%d\n", app->tool_len,
             app->tool_truncated ? 1 : 0);
      if (app->tool_len)
        (void)fwrite(app->tool_text, 1, app->tool_len, stdout);
    }
  }
  if (app->error[0])
    fprintf(stderr, "%s\n", app->error);
  result = app->failed ? 1 : 0;
  free(app);
  return result;
}

static inline int borland_sample_run(int argc, char **argv, bool turbo) {
  return borland_sample_run_profile(
      argc, argv, turbo ? &sample_profile_turbo_c_ : &sample_profile_editor_);
}
#endif
