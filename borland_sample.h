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
  bool ed_prompt_visible, ed_used;
  bool ed_input_focused;
  char ed_input[1024];
  size_t ed_input_len;
  int ed_caret_x, ed_caret_y;
  TurboCJob ed_job;
  char ed_query[256];
  char ed_text[TURBO_C_OUTPUT_BYTES + 1u];
  size_t ed_len;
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
  bool ed_config_visible;
  int ed_config_field, ed_cfg_caret_x, ed_cfg_caret_y;
  char ed_cfg_buf[3][256];
  size_t ed_cfg_len[3];
  char ed_provider[32];
  char ed_endpoint[256];
  char ed_model[128];
  char ed_key_env[64];
  /* LSP / Auto-complete / Outline / Debugger (DAP) state */
  bool complete_visible;
  char complete_items[16][64];
  char complete_details[16][64];
  size_t complete_count, complete_selected, complete_prefix_len,
      complete_word_start;
  bool outline_visible;
  size_t outline_selected, outline_count;
  char outline_names[32][64];
  char outline_sigs[32][128];
  size_t outline_lines[32];
  size_t outline_offsets[32];
  size_t dbg_breakpoints[16];
  size_t dbg_breakpoint_count;
  size_t dbg_active_line;
  int dbg_steps;
  TurboCJob lsp_job;
  TurboCJob dbg_job;
  SampleDemo demo;
} SampleApp;

#include "borland_sample_intelligence.h"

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
static bool
sample_enabled_(void *userdata,
                const TimuiBorlandWorkbenchEnabledContext *context) {
  const SampleApp *app = (const SampleApp *)userdata;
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
    return app->turbo && app->job.state == TURBO_C_JOB_IDLE &&
           app->run_phase == SAMPLE_RUN_IDLE && context->writable &&
           (command != SAMPLE_RUN || app->run_supported);
  if (command == SAMPLE_DBG_STEP_OVER || command == SAMPLE_DBG_STEP_INTO ||
      command == SAMPLE_DBG_RUN_CURSOR)
    return app->turbo && app->dbg_job.state == TURBO_C_JOB_IDLE &&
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
static void sample_ed_config_save_(SampleApp *app) {
  const char *home = getenv("HOME");
  if (!home || !home[0])
    return;
  char dir[512], file[512];
  (void)snprintf(dir, sizeof dir, "%s/.config", home);
  (void)mkdir(dir, 0755);
  (void)snprintf(dir, sizeof dir, "%s/.config/timui", home);
  (void)mkdir(dir, 0755);
  (void)snprintf(file, sizeof file, "%s/.config/timui/ed.conf", home);
  FILE *fp = fopen(file, "w");
  if (!fp)
    return;
  fprintf(fp, "provider=%s\nendpoint=%s\nmodel=%s\nkey_env=%s\n",
          app->ed_provider, app->ed_endpoint, app->ed_model, app->ed_key_env);
  fclose(fp);
}

static void sample_ed_config_load_(SampleApp *app) {
  const char *home = getenv("HOME");
  if (!home || !home[0])
    return;
  char file[512];
  (void)snprintf(file, sizeof file, "%s/.config/timui/ed.conf", home);
  FILE *fp = fopen(file, "r");
  if (!fp)
    return;
  char buf[512];
  while (fgets(buf, sizeof buf, fp)) {
    char *nl = strchr(buf, '\n');
    if (nl)
      *nl = '\0';
    char *cr = strchr(buf, '\r');
    if (cr)
      *cr = '\0';
    if (!strncmp(buf, "provider=", 9))
      (void)snprintf(app->ed_provider, sizeof app->ed_provider, "%s", buf + 9);
    else if (!strncmp(buf, "endpoint=", 9))
      (void)snprintf(app->ed_endpoint, sizeof app->ed_endpoint, "%s", buf + 9);
    else if (!strncmp(buf, "model=", 6))
      (void)snprintf(app->ed_model, sizeof app->ed_model, "%s", buf + 6);
    else if (!strncmp(buf, "key_env=", 8))
      (void)snprintf(app->ed_key_env, sizeof app->ed_key_env, "%s", buf + 8);
  }
  fclose(fp);
  if (!strcmp(app->ed_provider, "opencode") &&
      !strcmp(app->ed_endpoint, "https://api.openai.com/v1/chat/completions")) {
    (void)snprintf(app->ed_provider, sizeof app->ed_provider, "%s",
                   "opencode-go");
    (void)snprintf(app->ed_endpoint, sizeof app->ed_endpoint, "%s",
                   "https://opencode.ai/zen/go/v1/chat/completions");
    if (!strcmp(app->ed_key_env, "OPENAI_API_KEY"))
      (void)snprintf(app->ed_key_env, sizeof app->ed_key_env, "%s",
                     "OPENCODE_API_KEY");
  }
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
  if (!app->ed_provider[0]) {
    const char *p = getenv("TIMUI_ED_PROVIDER");
    (void)snprintf(app->ed_provider, sizeof app->ed_provider, "%s",
                   p && p[0] ? p : "opencode-go");
    const char *ep = getenv("TIMUI_ED_ENDPOINT");
    (void)snprintf(
        app->ed_endpoint, sizeof app->ed_endpoint, "%s",
        ep && ep[0] ? ep : "https://opencode.ai/zen/go/v1/chat/completions");
    const char *m = getenv("TIMUI_ED_MODEL");
    (void)snprintf(app->ed_model, sizeof app->ed_model, "%s",
                   m && m[0] ? m : "opencode/deepseek-v4.1-flash-free");
    const char *k = getenv("TIMUI_ED_KEY_ENV");
    (void)snprintf(app->ed_key_env, sizeof app->ed_key_env, "%s",
                   k && k[0] ? k : "OPENCODE_API_KEY");
    if (app->run_supported)
      sample_ed_config_load_(app);
  }
  static const TimuiBorlandWorkbenchCommand commands[] = {
      {{SAMPLE_OPEN, SAMPLE_SPAN("Open file"),
        SAMPLE_SPAN("Open a path in a new window"), SAMPLE_SPAN("F3"), 'O'},
       TIMUI_BORLAND_SEMANTIC_APPLICATION,
       TIMUI_BORLAND_EDITOR_NONE,
       true},
      {{SAMPLE_REOPEN,
        SAMPLE_SPAN("Reopen file"),
        SAMPLE_SPAN("Reload the current saved path"),
        {NULL, 0},
        'R'},
       TIMUI_BORLAND_SEMANTIC_APPLICATION,
       TIMUI_BORLAND_EDITOR_NONE,
       true},
      {{SAMPLE_QUIT, SAMPLE_SPAN("Quit"), SAMPLE_SPAN("Close the application"),
        SAMPLE_SPAN("Alt-X"), 'X'},
       TIMUI_BORLAND_SEMANTIC_APPLICATION,
       TIMUI_BORLAND_EDITOR_NONE,
       true},
      {{SAMPLE_COMPILE, SAMPLE_SPAN("Make"),
        SAMPLE_SPAN("Save then compile and link with CC"), SAMPLE_SPAN("F9"),
        'M'},
       TIMUI_BORLAND_SEMANTIC_SAVE,
       TIMUI_BORLAND_EDITOR_NONE,
       false},
      {{SAMPLE_RUN, SAMPLE_SPAN("Run"),
        SAMPLE_SPAN("Save, build and run with terminal input"),
        SAMPLE_SPAN("Ctrl-F9"), 'R'},
       TIMUI_BORLAND_SEMANTIC_SAVE,
       TIMUI_BORLAND_EDITOR_NONE,
       false},
      {{SAMPLE_CANCEL,
        SAMPLE_SPAN("Cancel compiler"),
        SAMPLE_SPAN("Cancel and reap the compiler group"),
        {NULL, 0},
        'C'},
       TIMUI_BORLAND_SEMANTIC_APPLICATION,
       TIMUI_BORLAND_EDITOR_NONE,
       false},
      {{SAMPLE_OPEN_ACCEPT, SAMPLE_SPAN("Accept path"),
        SAMPLE_SPAN("Open the entered path"), SAMPLE_SPAN("Enter"), 'A'},
       TIMUI_BORLAND_SEMANTIC_APPLICATION,
       TIMUI_BORLAND_EDITOR_NONE,
       true},
      {{SAMPLE_MODAL_CANCEL, SAMPLE_SPAN("Cancel path"),
        SAMPLE_SPAN("Dismiss the path dialog"), SAMPLE_SPAN("Esc"), 'D'},
       TIMUI_BORLAND_SEMANTIC_APPLICATION,
       TIMUI_BORLAND_EDITOR_NONE,
       true},
      {{SAMPLE_HELP, SAMPLE_SPAN("Help"),
        SAMPLE_SPAN("Show sample commands and available keys"),
        SAMPLE_SPAN("F1"), 'H'},
       TIMUI_BORLAND_SEMANTIC_APPLICATION,
       TIMUI_BORLAND_EDITOR_NONE,
       true},
      {{SAMPLE_SAVE_AS,
        SAMPLE_SPAN("Save As..."),
        SAMPLE_SPAN("Save the current buffer under another path"),
        {NULL, 0},
        'A'},
       TIMUI_BORLAND_SEMANTIC_APPLICATION,
       TIMUI_BORLAND_EDITOR_NONE,
       true},
      {{SAMPLE_STACK,
        SAMPLE_SPAN("Stack"),
        SAMPLE_SPAN("Overlap all windows in a stack"),
        {NULL, 0},
        'S'},
       TIMUI_BORLAND_SEMANTIC_APPLICATION,
       TIMUI_BORLAND_EDITOR_NONE,
       true},
      {{SAMPLE_DOCK_LEFT, SAMPLE_SPAN("Workspace"),
        SAMPLE_SPAN("Show or hide the Workspace dock"), SAMPLE_SPAN("Alt-0"),
        'W'},
       TIMUI_BORLAND_SEMANTIC_APPLICATION,
       TIMUI_BORLAND_EDITOR_NONE,
       true},
      {{SAMPLE_DOCK_RIGHT, SAMPLE_SPAN("Ed"),
        SAMPLE_SPAN("Show or hide the Ed dock"), SAMPLE_SPAN("Alt-E"), 'E'},
       TIMUI_BORLAND_SEMANTIC_APPLICATION,
       TIMUI_BORLAND_EDITOR_NONE,
       true},
      {{SAMPLE_DOCK_BOTTOM, SAMPLE_SPAN("Messages"),
        SAMPLE_SPAN("Show or hide the Message dock"), SAMPLE_SPAN("Alt-M"),
        'M'},
       TIMUI_BORLAND_SEMANTIC_APPLICATION,
       TIMUI_BORLAND_EDITOR_NONE,
       true},
      {{SAMPLE_ABOUT,
        SAMPLE_SPAN("About..."),
        SAMPLE_SPAN("Show version and copyright information"),
        {NULL, 0},
        'A'},
       TIMUI_BORLAND_SEMANTIC_APPLICATION,
       TIMUI_BORLAND_EDITOR_NONE,
       true},
      {{SAMPLE_ASK_ED, SAMPLE_SPAN("Ask Ed..."),
        SAMPLE_SPAN("Ask OpenCode Ed (deepseek-v4.1-flash-free)"),
        SAMPLE_SPAN("Alt-A"), 'K'},
       TIMUI_BORLAND_SEMANTIC_APPLICATION,
       TIMUI_BORLAND_EDITOR_NONE,
       true},
      {{SAMPLE_CONFIGURE_ED,
        SAMPLE_SPAN("Configure Ed..."),
        SAMPLE_SPAN("Configure Ed AI provider, endpoint, and model"),
        {NULL, 0},
        'C'},
       TIMUI_BORLAND_SEMANTIC_APPLICATION,
       TIMUI_BORLAND_EDITOR_NONE,
       true},
      {{SAMPLE_COMPLETE, SAMPLE_SPAN("Complete Symbol"),
        SAMPLE_SPAN("Show LSP / symbol auto-completion popup"),
        SAMPLE_SPAN("Ctrl-Space"), 'L'},
       TIMUI_BORLAND_SEMANTIC_APPLICATION,
       TIMUI_BORLAND_EDITOR_NONE,
       true},
      {{SAMPLE_GOTO_DEF, SAMPLE_SPAN("Go to Definition"),
        SAMPLE_SPAN("Jump to symbol definition via AST / clangd"),
        SAMPLE_SPAN("Alt-G"), 'G'},
       TIMUI_BORLAND_SEMANTIC_APPLICATION,
       TIMUI_BORLAND_EDITOR_NONE,
       true},
      {{SAMPLE_HOVER, SAMPLE_SPAN("Hover Info"),
        SAMPLE_SPAN("Show type and signature info at cursor"),
        SAMPLE_SPAN("Alt-I"), 'I'},
       TIMUI_BORLAND_SEMANTIC_APPLICATION,
       TIMUI_BORLAND_EDITOR_NONE,
       true},
      {{SAMPLE_OUTLINE, SAMPLE_SPAN("Symbol Outline..."),
        SAMPLE_SPAN("Browse AST functions, structs, and macros"),
        SAMPLE_SPAN("Alt-O"), 'O'},
       TIMUI_BORLAND_SEMANTIC_APPLICATION,
       TIMUI_BORLAND_EDITOR_NONE,
       true},
      {{SAMPLE_DBG_BREAKPOINT, SAMPLE_SPAN("Toggle Breakpoint"),
        SAMPLE_SPAN("Toggle debugger breakpoint on current line"),
        SAMPLE_SPAN("Ctrl-F8"), 'B'},
       TIMUI_BORLAND_SEMANTIC_APPLICATION,
       TIMUI_BORLAND_EDITOR_NONE,
       true},
      {{SAMPLE_DBG_STEP_OVER, SAMPLE_SPAN("Step Over"),
        SAMPLE_SPAN("Save, build and step over in LLDB debugger"),
        SAMPLE_SPAN("F8"), 'S'},
       TIMUI_BORLAND_SEMANTIC_SAVE,
       TIMUI_BORLAND_EDITOR_NONE,
       false},
      {{SAMPLE_DBG_STEP_INTO, SAMPLE_SPAN("Trace Into"),
        SAMPLE_SPAN("Save, build and trace into in LLDB debugger"),
        SAMPLE_SPAN("F7"), 'T'},
       TIMUI_BORLAND_SEMANTIC_SAVE,
       TIMUI_BORLAND_EDITOR_NONE,
       false},
      {{SAMPLE_DBG_RUN_CURSOR, SAMPLE_SPAN("Go to Cursor"),
        SAMPLE_SPAN("Save, build and run to cursor in LLDB debugger"),
        SAMPLE_SPAN("F4"), 'U'},
       TIMUI_BORLAND_SEMANTIC_SAVE,
       TIMUI_BORLAND_EDITOR_NONE,
       false}};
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
      {SAMPLE_HOVER, 0, TIMUI_KEY_UNKNOWN, 'i', TIMUI_MOD_ALT, false}};
  static const TimuiBorlandBinding bindings_tty[] = {
      {SAMPLE_HELP, 0, TIMUI_KEY_F1, 0, 0, false},
      {SAMPLE_OPEN, 0, TIMUI_KEY_F3, 0, 0, false},
      {SAMPLE_QUIT, 0, TIMUI_KEY_UNKNOWN, 'x', TIMUI_MOD_ALT, false},
      {SAMPLE_DOCK_LEFT, 0, TIMUI_KEY_UNKNOWN, '0', TIMUI_MOD_ALT, false},
      {SAMPLE_DOCK_RIGHT, 0, TIMUI_KEY_UNKNOWN, 'e', TIMUI_MOD_ALT, false},
      {SAMPLE_ASK_ED, 0, TIMUI_KEY_UNKNOWN, 'a', TIMUI_MOD_ALT, false},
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
  app->ed_job = TURBO_C_JOB_INIT;
  app->lsp_job = TURBO_C_JOB_INIT;
  app->dbg_job = TURBO_C_JOB_INIT;
  app->dock_left = true; /* the 0.4 default; the other docks start closed */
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
  if (app->tty_session || app->run_supported) {
    config.bindings = bindings_tty;
    config.binding_count = sizeof bindings_tty / sizeof bindings_tty[0];
  } else {
    config.bindings = bindings;
    config.binding_count = sizeof bindings / sizeof bindings[0];
  }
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

static int sample_ed_poll_(SampleApp *app);
static int sample_lsp_poll_(SampleApp *app);
static int sample_dbg_poll_(SampleApp *app);

static int sample_job_poll_(SampleApp *app) {
  size_t old = app->tool_len;
  (void)sample_ed_poll_(app);
  (void)sample_lsp_poll_(app);
  (void)sample_dbg_poll_(app);
  if (app->job.state == TURBO_C_JOB_IDLE)
    return 1;
  (void)turbo_c_job_poll(&app->job, timui_now_ms());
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
static int sample_ed_poll_(SampleApp *app) {
  size_t old = app->ed_len;
  if (app->ed_job.state == TURBO_C_JOB_IDLE)
    return 1;
  (void)turbo_c_job_poll(&app->ed_job, timui_now_ms());
  if (app->ed_job.output_len > 0) {
    app->ed_len = sample_ed_clean_(app->ed_job.output, app->ed_job.output_len,
                                   app->ed_text, sizeof app->ed_text);
    if (old != app->ed_len)
      timui_request_redraw(app->ui);
  }
  if (app->ed_job.state == TURBO_C_JOB_DONE) {
    if (app->ed_job.outcome == TURBO_C_JOB_TIMED_OUT) {
      sample_log_message_(app, "Ed: request timed out");
      if (!app->ed_text[0]) {
        static const char msg[] = "Ed: request timed out";
        memcpy(app->ed_text, msg, sizeof(msg));
        app->ed_len = sizeof(msg) - 1u;
      }
      if (app->run_supported)
        app->dock_bottom = true;
    } else if (app->ed_job.outcome == TURBO_C_JOB_CANCELLED) {
      sample_log_message_(app, "Ed: request cancelled");
    } else if (app->ed_job.outcome == TURBO_C_JOB_IO_FAILED) {
      sample_log_message_(app, "Ed: I/O failure");
      if (!app->ed_text[0]) {
        static const char msg[] = "Ed: I/O failure";
        memcpy(app->ed_text, msg, sizeof(msg));
        app->ed_len = sizeof(msg) - 1u;
      }
      if (app->run_supported)
        app->dock_bottom = true;
    } else if (app->ed_job.outcome == TURBO_C_JOB_EXITED &&
               app->ed_job.exit_code != 0) {
      char msg[128];
      (void)snprintf(msg, sizeof msg, "Ed: exited with code %d",
                     app->ed_job.exit_code);
      sample_log_message_(app, msg);
      if (!app->ed_text[0]) {
        size_t mlen = strlen(msg);
        memcpy(app->ed_text, msg, mlen + 1u);
        app->ed_len = mlen;
      }
      if (app->run_supported)
        app->dock_bottom = true;
    }
    if (app->ed_len == 0) {
      static const char no_resp[] = "(No response received)";
      memcpy(app->ed_text, no_resp, sizeof(no_resp));
      app->ed_len = sizeof(no_resp) - 1u;
    }
    if (turbo_c_job_release(&app->ed_job) != TURBO_C_OK)
      return 0;
    timui_request_redraw(app->ui);
  }
  return 1;
}
static int sample_lsp_poll_(SampleApp *app) {
  if (app->lsp_job.state == TURBO_C_JOB_IDLE)
    return 1;
  (void)turbo_c_job_poll(&app->lsp_job, timui_now_ms());
  if (app->lsp_job.state == TURBO_C_JOB_DONE) {
    if (app->lsp_job.output_len > 0) {
      char clean[512];
      size_t clen = borland_sample_printable(
          app->lsp_job.output, app->lsp_job.output_len, clean, sizeof clean);
      while (clen > 0 && (clean[clen - 1] == '\n' || clean[clen - 1] == '\r' ||
                          clean[clen - 1] == ' '))
        clean[--clen] = '\0';
      if (clen > 0) {
        if (!strncmp(clean, "DEF:", 4)) {
          char msg[256];
          (void)snprintf(msg, sizeof msg, "clangd definition: %s", clean + 4);
          sample_message_(app, msg, false);
          sample_log_message_(app, msg);
        } else {
          char first_line[160];
          size_t fl = 0;
          while (fl < clen && fl + 1 < sizeof(first_line) && clean[fl] != '\n')
            ++fl;
          memcpy(first_line, clean, fl);
          first_line[fl] = '\0';
          if (first_line[0])
            sample_message_(app, first_line, false);
          sample_log_message_(app, clean);
        }
      }
    }
    if (turbo_c_job_release(&app->lsp_job) != TURBO_C_OK)
      return 0;
    timui_request_redraw(app->ui);
  }
  return 1;
}
static int sample_dbg_poll_(SampleApp *app) {
  if (app->dbg_job.state == TURBO_C_JOB_IDLE)
    return 1;
  (void)turbo_c_job_poll(&app->dbg_job, timui_now_ms());
  if (app->dbg_job.state == TURBO_C_JOB_DONE) {
    if (app->dbg_job.output_len > 0) {
      char clean[2048];
      size_t clen = borland_sample_printable(
          app->dbg_job.output, app->dbg_job.output_len, clean, sizeof clean);
      if (clen > 0) {
        sample_log_message_(app, clean);
        if (app->run_supported || app->tty_session)
          app->dock_bottom = true;
        sample_message_(app, "Debugger: step complete (see Messages)", false);
      }
    }
    if (turbo_c_job_release(&app->dbg_job) != TURBO_C_OK)
      return 0;
    timui_request_redraw(app->ui);
  }
  return 1;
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
  const uint64_t *ids = app->args.read_only ? readonly
                        : app->turbo        ? turbo
                                            : editor;
  size_t count = app->args.read_only ? sizeof readonly / sizeof readonly[0]
                 : app->turbo        ? sizeof turbo / sizeof turbo[0]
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
  /* 1. Modified indicator on active dirty editor window & Workspace sidebar. */
  if (app->run_supported && !app->modal &&
      model.value.workspace.window_count > 0) {
    const char *mod_glyph = app->args.ascii ? "*" : "\342\230\274";
    size_t mod_len = app->args.ascii ? 1u : 3u;
    const TimuiBorlandWindowState *w =
        &model.windows[model.value.workspace.window_count - 1u];
    if (w->scope_id == 1 && w->id == model.value.workspace.active_window) {
      size_t v;
      for (v = 0; v < model.value.view_count; ++v) {
        if (model.views[v].state.view_id == w->view_id) {
          SampleFile *f =
              sample_file_(app, model.views[v].state.document_id,
                           model.views[v].state.document_generation);
          if (f && f->text && timui_borland_text_dirty(f->text)) {
            int by = w->rect.y + w->rect.h - 1;
            int bx = w->rect.x + 2;
            if (by > 0 && by < buffer->h - 1 && bx > 0 &&
                bx + 2 < w->rect.x + w->rect.w && bx + 2 < buffer->w) {
              TimuiCell *existing = timui_cells_get(buffer, bx, by);
              if (existing && (existing->codepoint == 0x2550u ||
                               existing->codepoint == '-')) {
                TimuiStyle ms = {existing->fg, existing->bg, existing->attrs};
                timui_draw_text(buffer, bx, by, (TimuiStr){mod_glyph, mod_len},
                                ms);
              }
            }
          }
          break;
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
  /* 2. Field prompt labels on 60x7 Search (Find / Replace) dialog cards. */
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
    /* 3. Classic Borland Turbo Vision Cyan Help Window styling in interactive
     * mode. */
    if (app->help_visible && app->run_supported) {
      TimuiRect hr = mw->rect;
      int x, y;
      uint32_t cyan_bg = 0x00aaaau;
      for (y = hr.y; y < hr.y + hr.h && y < buffer->h; ++y) {
        if (y < 0)
          continue;
        for (x = hr.x; x < hr.x + hr.w && x < buffer->w; ++x) {
          TimuiCell *c = timui_cells_get(buffer, x, y);
          if (!c)
            continue;
          bool on_border = (x == hr.x || x == hr.x + hr.w - 1 || y == hr.y ||
                            y == hr.y + hr.h - 1);
          c->bg = cyan_bg;
          if (on_border) {
            c->fg = 0xffffffu;
          } else {
            int rel_x = x - (hr.x + 1);
            TimuiCell *line_start = timui_cells_get(buffer, hr.x + 3, y);
            bool is_header = line_start && line_start->codepoint == '-';
            if (is_header) {
              c->fg = 0xffffffu;
              c->attrs |= TIMUI_ATTR_BOLD;
            } else if ((rel_x >= 2 && rel_x < 14) ||
                       (rel_x >= 35 && rel_x < 47)) {
              c->fg = 0xffff55u;
              c->attrs |= TIMUI_ATTR_BOLD;
            } else {
              c->fg = 0x000000u;
            }
          }
        }
      }
      if (hr.w > 36 && hr.y + hr.h - 1 < buffer->h) {
        static const char hint[] = " Esc/F1 Close  PgUp/PgDn Scroll ";
        TimuiStyle hs = {0xffff55u, cyan_bg, TIMUI_ATTR_BOLD};
        timui_draw_text(buffer, hr.x + 3, hr.y + hr.h - 1,
                        (TimuiStr){hint, sizeof(hint) - 1u}, hs);
      }
    }
    /* 4. Static About card interior & clickable Apache-2.0 OSC 8 hyperlink. */
    if (app->about_visible && mw->rect.h >= 11 && mw->rect.w >= 40) {
      static const char turbo_hdr[] = "Turbo C IDE";
      static const char editor_hdr[] = "Text Editor";
      static const char ver_txt[] = "Version 0.4.0 (2026)";
      static const char cpy_txt[] = "Copyright (c) 2026 zw3rk pte. ltd.";
      static const char lic_uri[] =
          "https://www.apache.org/licenses/LICENSE-2.0";
      static const char lic_lbl[] = "License: ";
      static const char lic_txt[] = "APL2 (Apache License 2.0)";
      const char *hdr = app->turbo ? turbo_hdr : editor_hdr;
      size_t hdr_len =
          app->turbo ? sizeof(turbo_hdr) - 1u : sizeof(editor_hdr) - 1u;
      TimuiStyle hdr_st = {0x000000u, 0xaaaaaau, TIMUI_ATTR_BOLD};
      TimuiStyle lbl_st = {0x000000u, 0xaaaaaau, 0};
      TimuiStyle lnk_st = {0x0000aau, 0xaaaaaau, TIMUI_ATTR_UNDERLINE};
      int cx = mw->rect.x;
      int cw = mw->rect.w;
      int ly = mw->rect.y + 5;
      int lx = cx + (cw - (int)(sizeof(lic_lbl) + sizeof(lic_txt) - 2u)) / 2;
      uint32_t link_id = timui_hyperlink_set(buffer, lic_uri);
      timui_draw_fill(
          buffer, (TimuiRect){cx + 2, mw->rect.y + 2, cw - 4, mw->rect.h - 6},
          lbl_st);
      timui_draw_text(buffer, cx + (cw - (int)hdr_len) / 2, mw->rect.y + 2,
                      (TimuiStr){hdr, hdr_len}, hdr_st);
      timui_draw_text(buffer, cx + (cw - (int)(sizeof(ver_txt) - 1u)) / 2,
                      mw->rect.y + 3, (TimuiStr){ver_txt, sizeof(ver_txt) - 1u},
                      lbl_st);
      timui_draw_text(buffer, cx + (cw - (int)(sizeof(cpy_txt) - 1u)) / 2,
                      mw->rect.y + 4, (TimuiStr){cpy_txt, sizeof(cpy_txt) - 1u},
                      lbl_st);
      timui_draw_text(buffer, lx, ly, (TimuiStr){lic_lbl, sizeof(lic_lbl) - 1u},
                      lbl_st);
      if (link_id)
        timui_draw_text_linked(buffer, lx + (int)(sizeof(lic_lbl) - 1u), ly,
                               (TimuiStr){lic_txt, sizeof(lic_txt) - 1u},
                               lnk_st, link_id);
      else
        timui_draw_text(buffer, lx + (int)(sizeof(lic_lbl) - 1u), ly,
                        (TimuiStr){lic_txt, sizeof(lic_txt) - 1u}, lnk_st);
    }
    /* 5. Multi-field Configure Ed form card (only field values are editable).
     */
    if (app->ed_config_visible && mw->rect.h >= 11 && mw->rect.w >= 36) {
      static const char *const labels[3] = {
          "Endpoint:", "API Key :", "Model ID:"};
      static const char hint[] =
          "Tab/Up/Down: switch field   Enter: save   cli:<cmd> for CLI";
      TimuiStyle surface_st = {0x000000u, 0xaaaaaau, 0};
      TimuiStyle key_st = {0xffff55u, 0xaaaaaau, TIMUI_ATTR_BOLD};
      TimuiStyle hint_st = {0x000000u, 0xaaaaaau, 0};
      int f_idx;
      int lx = mw->rect.x + 3;
      int vx = mw->rect.x + 14;
      int vw = mw->rect.w - 17;
      if (vw < 8)
        vw = 8;
      timui_draw_fill(buffer,
                      (TimuiRect){mw->rect.x + 2, mw->rect.y + 2,
                                  mw->rect.w - 4, mw->rect.h - 6},
                      surface_st);
      for (f_idx = 0; f_idx < 3; ++f_idx) {
        int fy = mw->rect.y + 2 + f_idx * 2;
        bool active = (app->ed_config_field == f_idx);
        TimuiStyle val_st = {0xffffffu, active ? 0x00aaaau : 0x0000aau,
                             active ? TIMUI_ATTR_BOLD : 0};
        const char *val = app->ed_cfg_buf[f_idx];
        size_t vlen = app->ed_cfg_len[f_idx];
        size_t skip = 0;
        if (vlen >= (size_t)vw)
          skip = vlen - (size_t)vw + 1u;
        timui_draw_text(buffer, lx, fy, (TimuiStr){labels[f_idx], 9},
                        surface_st);
        timui_draw_text(buffer, lx, fy, (TimuiStr){labels[f_idx], 1}, key_st);
        timui_draw_fill(buffer, (TimuiRect){vx, fy, vw, 1}, val_st);
        if (vlen > skip)
          timui_draw_text(buffer, vx, fy, (TimuiStr){val + skip, vlen - skip},
                          val_st);
        if (active) {
          int cx = vx + (int)(vlen - skip);
          if (cx >= vx + vw)
            cx = vx + vw - 1;
          app->ed_cfg_caret_x = cx;
          app->ed_cfg_caret_y = fy;
          {
            TimuiCell *cc = timui_cells_get(buffer, cx, fy);
            if (cc) {
              cc->fg = 0x000000u;
              cc->bg = 0xffff55u;
            }
          }
        }
      }
      if (mw->rect.w > 20) {
        size_t hlen = sizeof(hint) - 1u;
        if ((int)hlen > mw->rect.w - 6)
          hlen = (size_t)(mw->rect.w - 6);
        timui_draw_text(buffer, lx, mw->rect.y + 7, (TimuiStr){hint, hlen},
                        hint_st);
      }
    }
    /* 6. Symbol Outline (AST) modal card selection highlight & signature info.
     */
    if (app->outline_visible && app->outline_count > 0 && mw->rect.h >= 10 &&
        mw->rect.w >= 36) {
      int sel_row = (int)app->outline_selected;
      int max_vis = mw->rect.h - 6;
      int scroll = 0;
      if (max_vis < 1)
        max_vis = 1;
      if (sel_row >= max_vis)
        scroll = sel_row - max_vis + 1;
      {
        int r;
        TimuiStyle row_st = {0x000000u, 0xaaaaaau, 0};
        TimuiStyle sel_st = {0x000000u, 0x00aaaau, TIMUI_ATTR_BOLD};
        timui_draw_fill(buffer,
                        (TimuiRect){mw->rect.x + 2, mw->rect.y + 2,
                                    mw->rect.w - 4, mw->rect.h - 6},
                        row_st);
        for (r = 0; r < max_vis && (size_t)(scroll + r) < app->outline_count;
             ++r) {
          size_t idx = (size_t)(scroll + r);
          bool is_sel = (idx == app->outline_selected);
          TimuiStyle st = is_sel ? sel_st : row_st;
          char line_buf[128];
          int ry = mw->rect.y + 2 + r;
          int rx = mw->rect.x + 3;
          int rw = mw->rect.w - 6;
          int ln = snprintf(line_buf, sizeof line_buf, "%s L%-4zu %s",
                            is_sel ? ">" : " ", app->outline_lines[idx] + 1u,
                            app->outline_sigs[idx]);
          timui_draw_fill(buffer, (TimuiRect){rx, ry, rw, 1}, st);
          if (ln > 0) {
            size_t llen = (size_t)ln;
            if ((int)llen > rw)
              llen = (size_t)rw;
            timui_draw_text(buffer, rx, ry, (TimuiStr){line_buf, llen}, st);
          }
        }
      }
    }
  }
  /* 7. Debugger Breakpoint (●) & Active Execution Line (▶) in Editor Gutter,
   *    plus Floating Auto-Complete Popup (Ctrl-Space). */
  if ((app->run_supported || app->tty_session) && !app->modal &&
      model.value.workspace.window_count > 0) {
    SampleFile *file = NULL;
    TimuiBorlandWindowState *win = NULL;
    TimuiBorlandWorkbenchEditorView *view =
        sample_active_editor_view_(app, &model, &file, &win);
    TimuiBorlandTextSnapshot snap;
    if (view && win && file && file->text &&
        timui_borland_text_snapshot(file->text, &snap) == TIMUI_BORLAND_OK) {
      if (app->dbg_breakpoint_count > 0 || app->dbg_active_line > 0) {
        int r, content_h = win->rect.h - 2;
        for (r = 0; r < content_h; ++r) {
          size_t phys_line = view->state.scroll_y + (size_t)r + 1u;
          int gy = win->rect.y + 1 + r;
          int gx = win->rect.x + 1;
          size_t b;
          if (gy <= win->rect.y || gy >= win->rect.y + win->rect.h - 1 ||
              gy >= buffer->h || gx + 2 >= buffer->w)
            continue;
          for (b = 0; b < app->dbg_breakpoint_count; ++b) {
            if (app->dbg_breakpoints[b] == phys_line) {
              TimuiCell *gc = timui_cells_get(buffer, gx, gy);
              TimuiStyle bp_st = {0xff5555u, gc ? gc->bg : 0x0000aau,
                                  TIMUI_ATTR_BOLD};
              timui_draw_text(buffer, gx, gy,
                              (TimuiStr){app->args.ascii ? "B" : "\342\227\217",
                                         app->args.ascii ? 1u : 3u},
                              bp_st);
              break;
            }
          }
          if (app->dbg_active_line == phys_line) {
            TimuiCell *gc = timui_cells_get(buffer, gx + 1, gy);
            TimuiStyle pc_st = {0xffff55u, gc ? gc->bg : 0x0000aau,
                                TIMUI_ATTR_BOLD};
            timui_draw_text(buffer, gx + 1, gy,
                            (TimuiStr){app->args.ascii ? ">" : "\342\226\266",
                                       app->args.ascii ? 1u : 3u},
                            pc_st);
          }
        }
      }
      if (app->complete_visible && app->complete_count > 0) {
        TimuiBorlandEditorPosition pos;
        if (timui_borland_editor_position(&app->context, &snap, &view->state,
                                          &view->options,
                                          &pos) == TIMUI_BORLAND_OK) {
          int cur_x = win->rect.x + 1 + 6 +
                      (int)(pos.cell_column > view->state.scroll_x
                                ? pos.cell_column - view->state.scroll_x
                                : 0);
          int cur_y = win->rect.y + 1 +
                      (int)(pos.physical_row > view->state.scroll_y
                                ? pos.physical_row - view->state.scroll_y
                                : 0);
          int vis_items =
              app->complete_count > 7u ? 7 : (int)app->complete_count;
          int pw = 34, ph = vis_items + 2;
          int px = cur_x;
          int py = cur_y + 1;
          int idx_scroll = 0;
          int r, x;
          TimuiStyle bdr_st = {0x000000u, 0xaaaaaau, 0};
          TimuiStyle row_st = {0x000000u, 0xaaaaaau, 0};
          TimuiStyle sel_st = {0x000000u, 0x00aaaau, TIMUI_ATTR_BOLD};
          TimuiStyle tag_st = {0x0000aau, 0xaaaaaau, 0};
          if (px + pw >= buffer->w - 1)
            px = buffer->w - pw - 2;
          if (px < 1)
            px = 1;
          if (py + ph >= buffer->h - 1)
            py = cur_y - ph;
          if (py < 1)
            py = 1;
          if ((int)app->complete_selected >= vis_items)
            idx_scroll = (int)app->complete_selected - vis_items + 1;
          timui_draw_fill(buffer, (TimuiRect){px, py, pw, ph}, row_st);
          for (x = 0; x < pw; ++x) {
            const char *hg = app->args.ascii ? "-" : "\342\224\200";
            size_t hl = app->args.ascii ? 1u : 3u;
            timui_draw_text(buffer, px + x, py, (TimuiStr){hg, hl}, bdr_st);
            timui_draw_text(buffer, px + x, py + ph - 1, (TimuiStr){hg, hl},
                            bdr_st);
          }
          timui_draw_text(buffer, px, py,
                          (TimuiStr){app->args.ascii ? "+" : "\342\224\214",
                                     app->args.ascii ? 1u : 3u},
                          bdr_st);
          timui_draw_text(buffer, px + pw - 1, py,
                          (TimuiStr){app->args.ascii ? "+" : "\342\224\220",
                                     app->args.ascii ? 1u : 3u},
                          bdr_st);
          timui_draw_text(buffer, px, py + ph - 1,
                          (TimuiStr){app->args.ascii ? "+" : "\342\224\224",
                                     app->args.ascii ? 1u : 3u},
                          bdr_st);
          timui_draw_text(buffer, px + pw - 1, py + ph - 1,
                          (TimuiStr){app->args.ascii ? "+" : "\342\224\230",
                                     app->args.ascii ? 1u : 3u},
                          bdr_st);
          timui_draw_text(buffer, px + 2, py, (TimuiStr){" Complete ", 10},
                          bdr_st);
          for (r = 0;
               r < vis_items && (size_t)(idx_scroll + r) < app->complete_count;
               ++r) {
            size_t cidx = (size_t)(idx_scroll + r);
            bool is_sel = (cidx == app->complete_selected);
            TimuiStyle st = is_sel ? sel_st : row_st;
            int ry = py + 1 + r;
            const char *vg = app->args.ascii ? "|" : "\342\224\202";
            size_t vl = app->args.ascii ? 1u : 3u;
            size_t ilen = strlen(app->complete_items[cidx]);
            size_t dlen = strlen(app->complete_details[cidx]);
            timui_draw_text(buffer, px, ry, (TimuiStr){vg, vl}, bdr_st);
            timui_draw_text(buffer, px + pw - 1, ry, (TimuiStr){vg, vl},
                            bdr_st);
            timui_draw_fill(buffer, (TimuiRect){px + 1, ry, pw - 2, 1}, st);
            if ((int)ilen > pw - 12)
              ilen = (size_t)(pw - 12);
            timui_draw_text(buffer, px + 2, ry,
                            (TimuiStr){app->complete_items[cidx], ilen}, st);
            if (dlen > 0 && (int)dlen < pw - 4)
              timui_draw_text(buffer, px + pw - 2 - (int)dlen, ry,
                              (TimuiStr){app->complete_details[cidx], dlen},
                              is_sel ? sel_st : tag_st);
          }
        }
      }
    }
  }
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
static bool sample_has_suffix_(const char *path, const char *suffix) {
  size_t plen = strlen(path), slen = strlen(suffix);
  return plen >= slen && !memcmp(path + plen - slen, suffix, slen);
}
static void sample_syntax_(SampleApp *app,
                           TimuiBorlandWorkbenchEditorInput *input) {
  const TimuiBorlandDecoration *spans[SAMPLE_FILES];
  const TimuiBorlandDecoration *diags[SAMPLE_FILES];
  size_t counts[SAMPLE_FILES], diag_counts[SAMPLE_FILES];
  size_t total = 0, files_with_spans = 0, total_diags = 0, i;
  input->decorations = NULL;
  input->decoration_count = 0;
  if (!app->scratch.data || !app->scratch.capacity)
    return;
  timui_borland_scratch_reset(&app->scratch);
  for (i = 0; i < app->file_count; ++i) {
    TimuiBorlandTextSnapshot snap;
    const char *path = app->files[i].path;
    TimuiBorlandResult r = TIMUI_BORLAND_OK;
    spans[i] = NULL;
    counts[i] = 0;
    diags[i] = NULL;
    diag_counts[i] = 0;
    if (!app->files[i].text ||
        timui_borland_text_snapshot(app->files[i].text, &snap) !=
            TIMUI_BORLAND_OK)
      continue;
    if (sample_has_suffix_(path, ".hs") || sample_has_suffix_(path, ".lhs"))
      r = timui_borland_syntax_haskell(&app->context, &snap, &app->scratch,
                                       &spans[i], &counts[i]);
    else if (app->turbo || sample_has_suffix_(path, ".c") ||
             sample_has_suffix_(path, ".h"))
      r = timui_borland_syntax_c(&app->context, &snap, &app->scratch, &spans[i],
                                 &counts[i]);
    if (r != TIMUI_BORLAND_OK) {
      spans[i] = NULL;
      counts[i] = 0;
    }
    if ((app->run_supported || app->tty_session) && app->tool_len > 0) {
      diag_counts[i] = sample_diagnostics_decorations_(
          app, &app->files[i], &snap, &app->scratch, &diags[i]);
      total_diags += diag_counts[i];
    }
    if (counts[i] > 0 && spans[i]) {
      if (total > SIZE_MAX - counts[i])
        return;
      total += counts[i];
      ++files_with_spans;
    }
  }
  total += total_diags;
  if (!total)
    return;
  if (files_with_spans == 1u && total_diags == 0u) {
    for (i = 0; i < app->file_count; ++i)
      if (counts[i] > 0 && spans[i]) {
        input->decorations = spans[i];
        input->decoration_count = counts[i];
        return;
      }
  }
  if (total <= SIZE_MAX / sizeof(TimuiBorlandDecoration)) {
    TimuiBorlandDecoration *combined =
        (TimuiBorlandDecoration *)timui_borland_scratch_alloc(
            &app->scratch, total * sizeof *combined, sizeof(uint64_t));
    if (combined) {
      size_t offset = 0;
      for (i = 0; i < app->file_count; ++i) {
        if (counts[i] > 0 && spans[i]) {
          memcpy(combined + offset, spans[i], counts[i] * sizeof *combined);
          offset += counts[i];
        }
        if (diag_counts[i] > 0 && diags[i]) {
          memcpy(combined + offset, diags[i],
                 diag_counts[i] * sizeof *combined);
          offset += diag_counts[i];
        }
      }
      input->decorations = combined;
      input->decoration_count = total;
    }
  }
}
static bool sample_ed_is_macos_option_hotkey_(uint32_t cp) {
  switch (cp) {
  case 0x2248u: /* ≈ (Alt-X) */
  case 0x00BAu: /* º (Alt-0) */
  case 0x00B5u: /* µ (Alt-M) */
  case 0x0192u: /* ƒ (Alt-F) */
  case 0x2211u: /* ∑ (Alt-W) */
  case 0x00B4u: /* ´ (Alt-E) */
  case 0x00DFu: /* ß (Alt-S) */
  case 0x00E7u: /* ç (Alt-C) */
  case 0x00C7u:
  case 0x02D9u: /* ˙ (Alt-H) */
  case 0x02DCu: /* ˜ (Alt-N) */
  case 0x222Bu: /* ∫ (Alt-B) */
  case 0x2202u: /* ∂ (Alt-D) */
  case 0x00AEu: /* ® (Alt-R) */
  case 0x2020u: /* † (Alt-T) */
  case 0x221Au: /* √ (Alt-V) */
    return true;
  default:
    return false;
  }
}

static void sample_ed_input_handle_(SampleApp *app, TimuiFrame *frame) {
  const TimuiRoutedEvent *events = NULL;
  size_t count = 0, i;
  TimuiRect pane, box;
  if (timui_frame_events(frame, &events, &count) != TIMUI_OK || !events ||
      !count)
    return;
  pane = app->dock_layout.right.pane;
  box = sample_ed_input_rect_(app, pane, NULL);
  for (i = 0; i < count; ++i) {
    TimuiEvent ev;
    if (events[i].claimed)
      continue;
    ev = events[i].event;
    if (ev.kind == TIMUI_EVENT_MOUSE) {
      if (ev.as.mouse.pressed && !ev.as.mouse.motion) {
        if (box.w > 0 && ev.as.mouse.x >= box.x &&
            ev.as.mouse.x < box.x + box.w && ev.as.mouse.y >= box.y &&
            ev.as.mouse.y < box.y + box.h) {
          (void)timui_frame_event_claim(frame, events[i].token);
          app->ed_used = true;
          app->ed_input_focused = true;
          timui_request_redraw(app->ui);
        } else if (app->ed_input_focused) {
          app->ed_input_focused = false;
          timui_request_redraw(app->ui);
        }
      }
    } else if (app->ed_input_focused && app->dock_right) {
      bool is_alt_a = false;
      bool is_other_hotkey = false;

      if (ev.kind == TIMUI_EVENT_KEY) {
        if (ev.as.key.mods & TIMUI_MOD_ALT) {
          if (ev.as.key.codepoint == 'a' || ev.as.key.codepoint == 'A' ||
              ev.as.key.codepoint == 0x00E5u || ev.as.key.codepoint == 0x00C5u)
            is_alt_a = true;
          else
            is_other_hotkey = true;
        } else if (ev.as.key.codepoint == 0x00E5u ||
                   ev.as.key.codepoint == 0x00C5u) {
          is_alt_a = true;
        } else if (ev.as.key.key >= TIMUI_KEY_F1 &&
                   ev.as.key.key <= TIMUI_KEY_F12) {
          is_other_hotkey = true;
        } else if (sample_ed_is_macos_option_hotkey_(ev.as.key.codepoint)) {
          is_other_hotkey = true;
        }
      } else if (ev.kind == TIMUI_EVENT_TEXT) {
        if (ev.as.text.codepoint == 0x00E5u || ev.as.text.codepoint == 0x00C5u)
          is_alt_a = true;
        else if (sample_ed_is_macos_option_hotkey_(ev.as.text.codepoint))
          is_other_hotkey = true;
      }

      if (is_alt_a) {
        (void)timui_frame_event_claim(frame, events[i].token);
        app->ed_input_focused = true;
        continue;
      }
      if (is_other_hotkey) {
        app->ed_input_focused = false;
        timui_request_redraw(app->ui);
        continue;
      }

      if (ev.kind == TIMUI_EVENT_KEY && ev.as.key.action != TIMUI_KEY_RELEASE) {
        if (ev.as.key.key == TIMUI_KEY_ESCAPE) {
          (void)timui_frame_event_claim(frame, events[i].token);
          app->ed_input_focused = false;
          timui_request_redraw(app->ui);
        } else if (ev.as.key.key == TIMUI_KEY_ENTER ||
                   ev.as.key.codepoint == '\r' || ev.as.key.codepoint == '\n') {
          (void)timui_frame_event_claim(frame, events[i].token);
          if (app->ed_input_len > 0) {
            SampleModel model;
            if (sample_model_(app, &model))
              sample_ed_start_query_(app, &model, app->ed_input,
                                     app->ed_input_len);
            app->ed_input_len = 0;
            app->ed_input[0] = '\0';
            timui_request_redraw(app->ui);
          }
        } else if (ev.as.key.key == TIMUI_KEY_BACKSPACE ||
                   ev.as.key.codepoint == 0x08 || ev.as.key.codepoint == 0x7f) {
          (void)timui_frame_event_claim(frame, events[i].token);
          if (app->ed_input_len > 0) {
            app->ed_input_len = timui_grapheme_prev(
                app->ed_input, app->ed_input_len, app->ed_input_len);
            app->ed_input[app->ed_input_len] = '\0';
            timui_request_redraw(app->ui);
          }
        }
      } else if (ev.kind == TIMUI_EVENT_TEXT) {
        char utf8[4];
        int n = timui_utf8_encode(ev.as.text.codepoint, utf8);
        if (n > 0 && ev.as.text.codepoint >= 0x20 &&
            ev.as.text.codepoint != 0x7f) {
          if (app->ed_input_len + (size_t)n < sizeof(app->ed_input)) {
            memcpy(app->ed_input + app->ed_input_len, utf8, (size_t)n);
            app->ed_input_len += (size_t)n;
            app->ed_input[app->ed_input_len] = '\0';
            (void)timui_frame_event_claim(frame, events[i].token);
            timui_request_redraw(app->ui);
          }
        }
      }
    }
  }
}
static void sample_ed_config_handle_(SampleApp *app, TimuiFrame *frame) {
  const TimuiRoutedEvent *events = NULL;
  size_t count = 0, i;
  SampleModel model;
  TimuiRect card_rect = {0, 0, 0, 0};
  if (!app->ed_config_visible ||
      timui_frame_events(frame, &events, &count) != TIMUI_OK || !events ||
      !count)
    return;
  if (app->workbench && sample_model_(app, &model) &&
      model.value.workspace.window_count > 0)
    card_rect = model.windows[model.value.workspace.window_count - 1u].rect;
  for (i = 0; i < count; ++i) {
    TimuiEvent ev;
    int fld = app->ed_config_field;
    if (fld < 0 || fld > 2)
      fld = 0;
    if (events[i].claimed)
      continue;
    ev = events[i].event;
    if (ev.kind == TIMUI_EVENT_MOUSE) {
      if (ev.as.mouse.pressed && !ev.as.mouse.motion && card_rect.w >= 36 &&
          card_rect.h >= 11) {
        int f_idx;
        int vx = card_rect.x + 3;
        int vw = card_rect.w - 6;
        for (f_idx = 0; f_idx < 3; ++f_idx) {
          int fy = card_rect.y + 2 + f_idx * 2;
          if (ev.as.mouse.y == fy && ev.as.mouse.x >= vx &&
              ev.as.mouse.x < vx + vw) {
            (void)timui_frame_event_claim(frame, events[i].token);
            app->ed_config_field = f_idx;
            timui_request_redraw(app->ui);
            break;
          }
        }
      }
    } else if (ev.kind == TIMUI_EVENT_KEY &&
               ev.as.key.action != TIMUI_KEY_RELEASE) {
      if (ev.as.key.key == TIMUI_KEY_ENTER ||
          ev.as.key.key == TIMUI_KEY_ESCAPE ||
          (ev.as.key.key == TIMUI_KEY_F3 && (ev.as.key.mods & TIMUI_MOD_ALT))) {
        continue;
      }
      if (ev.as.key.key == TIMUI_KEY_TAB || ev.as.key.codepoint == '\t') {
        (void)timui_frame_event_claim(frame, events[i].token);
        if (ev.as.key.mods & TIMUI_MOD_SHIFT)
          app->ed_config_field = (fld + 2) % 3;
        else
          app->ed_config_field = (fld + 1) % 3;
        timui_request_redraw(app->ui);
      } else if (ev.as.key.key == TIMUI_KEY_DOWN) {
        (void)timui_frame_event_claim(frame, events[i].token);
        app->ed_config_field = (fld + 1) % 3;
        timui_request_redraw(app->ui);
      } else if (ev.as.key.key == TIMUI_KEY_UP) {
        (void)timui_frame_event_claim(frame, events[i].token);
        app->ed_config_field = (fld + 2) % 3;
        timui_request_redraw(app->ui);
      } else if (ev.as.key.key == TIMUI_KEY_BACKSPACE ||
                 ev.as.key.codepoint == 0x08 || ev.as.key.codepoint == 0x7f) {
        (void)timui_frame_event_claim(frame, events[i].token);
        if (app->ed_cfg_len[fld] > 0) {
          app->ed_cfg_len[fld] = timui_grapheme_prev(
              app->ed_cfg_buf[fld], app->ed_cfg_len[fld], app->ed_cfg_len[fld]);
          app->ed_cfg_buf[fld][app->ed_cfg_len[fld]] = '\0';
          timui_request_redraw(app->ui);
        }
      } else if ((ev.as.key.mods & TIMUI_MOD_CTRL) &&
                 (ev.as.key.codepoint == 'u' || ev.as.key.codepoint == 'U')) {
        (void)timui_frame_event_claim(frame, events[i].token);
        app->ed_cfg_len[fld] = 0;
        app->ed_cfg_buf[fld][0] = '\0';
        timui_request_redraw(app->ui);
      } else if (ev.as.key.mods & TIMUI_MOD_ALT) {
        if (ev.as.key.codepoint == 'e' || ev.as.key.codepoint == 'E') {
          (void)timui_frame_event_claim(frame, events[i].token);
          app->ed_config_field = 0;
          timui_request_redraw(app->ui);
        } else if (ev.as.key.codepoint == 'a' || ev.as.key.codepoint == 'A') {
          (void)timui_frame_event_claim(frame, events[i].token);
          app->ed_config_field = 1;
          timui_request_redraw(app->ui);
        } else if (ev.as.key.codepoint == 'm' || ev.as.key.codepoint == 'M') {
          (void)timui_frame_event_claim(frame, events[i].token);
          app->ed_config_field = 2;
          timui_request_redraw(app->ui);
        }
      }
    } else if (ev.kind == TIMUI_EVENT_TEXT) {
      char utf8[4];
      int n = timui_utf8_encode(ev.as.text.codepoint, utf8);
      (void)timui_frame_event_claim(frame, events[i].token);
      if (n > 0 && ev.as.text.codepoint >= 0x20 &&
          ev.as.text.codepoint != 0x7f) {
        if (app->ed_cfg_len[fld] + (size_t)n < sizeof(app->ed_cfg_buf[fld])) {
          memcpy(app->ed_cfg_buf[fld] + app->ed_cfg_len[fld], utf8, (size_t)n);
          app->ed_cfg_len[fld] += (size_t)n;
          app->ed_cfg_buf[fld][app->ed_cfg_len[fld]] = '\0';
          timui_request_redraw(app->ui);
        }
      }
    }
  }
}
static void sample_about_handle_(SampleApp *app, TimuiFrame *frame) {
  const TimuiRoutedEvent *events = NULL;
  size_t count = 0, i;
  if (!app->about_visible ||
      timui_frame_events(frame, &events, &count) != TIMUI_OK || !events ||
      !count)
    return;
  for (i = 0; i < count; ++i) {
    TimuiEvent ev;
    if (events[i].claimed)
      continue;
    ev = events[i].event;
    if (ev.kind == TIMUI_EVENT_MOUSE) {
      if (ev.as.mouse.wheel_y != 0)
        (void)timui_frame_event_claim(frame, events[i].token);
    } else if (ev.kind == TIMUI_EVENT_TEXT) {
      (void)timui_frame_event_claim(frame, events[i].token);
    } else if (ev.kind == TIMUI_EVENT_KEY &&
               ev.as.key.action != TIMUI_KEY_RELEASE) {
      if (ev.as.key.key == TIMUI_KEY_ENTER ||
          ev.as.key.key == TIMUI_KEY_ESCAPE || ev.as.key.codepoint == '\r' ||
          ev.as.key.codepoint == '\n' ||
          (ev.as.key.key == TIMUI_KEY_F3 && (ev.as.key.mods & TIMUI_MOD_ALT)))
        continue;
      (void)timui_frame_event_claim(frame, events[i].token);
    }
  }
}
static void sample_outline_handle_(SampleApp *app, TimuiFrame *frame) {
  const TimuiRoutedEvent *events = NULL;
  size_t count = 0, i;
  if (!app->outline_visible ||
      timui_frame_events(frame, &events, &count) != TIMUI_OK || !events ||
      !count)
    return;
  for (i = 0; i < count; ++i) {
    TimuiEvent ev;
    if (events[i].claimed)
      continue;
    ev = events[i].event;
    if (ev.kind == TIMUI_EVENT_MOUSE) {
      if (ev.as.mouse.wheel_y != 0) {
        (void)timui_frame_event_claim(frame, events[i].token);
        if (app->outline_count > 0) {
          if (ev.as.mouse.wheel_y < 0)
            app->outline_selected =
                (app->outline_selected + 1u) % app->outline_count;
          else if (ev.as.mouse.wheel_y > 0)
            app->outline_selected = app->outline_selected > 0
                                        ? app->outline_selected - 1u
                                        : app->outline_count - 1u;
          timui_request_redraw(app->ui);
        }
      }
    } else if (ev.kind == TIMUI_EVENT_TEXT) {
      (void)timui_frame_event_claim(frame, events[i].token);
    } else if (ev.kind == TIMUI_EVENT_KEY &&
               ev.as.key.action != TIMUI_KEY_RELEASE) {
      if (ev.as.key.key == TIMUI_KEY_ENTER ||
          ev.as.key.key == TIMUI_KEY_ESCAPE || ev.as.key.codepoint == '\r' ||
          ev.as.key.codepoint == '\n' ||
          (ev.as.key.key == TIMUI_KEY_F3 && (ev.as.key.mods & TIMUI_MOD_ALT)))
        continue;
      (void)timui_frame_event_claim(frame, events[i].token);
      if (app->outline_count > 0) {
        if (ev.as.key.key == TIMUI_KEY_DOWN) {
          if (app->outline_selected + 1u < app->outline_count)
            ++app->outline_selected;
          else
            app->outline_selected = 0;
          timui_request_redraw(app->ui);
        } else if (ev.as.key.key == TIMUI_KEY_UP) {
          if (app->outline_selected > 0)
            --app->outline_selected;
          else
            app->outline_selected = app->outline_count - 1u;
          timui_request_redraw(app->ui);
        }
      }
    }
  }
}
static void sample_complete_handle_(SampleApp *app, TimuiFrame *frame) {
  const TimuiRoutedEvent *events = NULL;
  size_t count = 0, i;
  if (app->modal || app->ed_input_focused ||
      timui_frame_events(frame, &events, &count) != TIMUI_OK || !events ||
      !count)
    return;
  for (i = 0; i < count; ++i) {
    TimuiEvent ev;
    if (events[i].claimed)
      continue;
    ev = events[i].event;
    if (ev.kind == TIMUI_EVENT_KEY && ev.as.key.action != TIMUI_KEY_RELEASE &&
        ev.as.key.key == TIMUI_KEY_UNKNOWN &&
        (ev.as.key.mods & TIMUI_MOD_CTRL) &&
        (ev.as.key.codepoint == ' ' || ev.as.key.codepoint == '@')) {
      SampleModel model;
      SampleFile *file = NULL;
      TimuiBorlandWorkbenchEditorView *view = NULL;
      TimuiBorlandTextSnapshot snap;
      (void)timui_frame_event_claim(frame, events[i].token);
      if (sample_model_(app, &model))
        view = sample_active_editor_view_(app, &model, &file, NULL);
      if (view && file && file->text &&
          timui_borland_text_snapshot(file->text, &snap) == TIMUI_BORLAND_OK) {
        char prefix[64];
        size_t wstart = 0, wend = 0;
        size_t plen =
            sample_intel_word_at_(&snap, view->state.cursor, true, prefix,
                                  sizeof prefix, &wstart, &wend);
        app->complete_count = sample_complete_collect_(
            app, &snap, prefix, plen, app->complete_items,
            app->complete_details, 16);
        app->complete_prefix_len = plen;
        app->complete_word_start = wstart;
        app->complete_selected = 0;
        app->complete_visible = app->complete_count > 0;
        timui_request_redraw(app->ui);
      }
      continue;
    }
    if (!app->complete_visible)
      continue;
    if (ev.kind == TIMUI_EVENT_KEY && ev.as.key.action != TIMUI_KEY_RELEASE) {
      if (ev.as.key.key == TIMUI_KEY_DOWN) {
        (void)timui_frame_event_claim(frame, events[i].token);
        if (app->complete_selected + 1u < app->complete_count)
          ++app->complete_selected;
        else
          app->complete_selected = 0;
        timui_request_redraw(app->ui);
      } else if (ev.as.key.key == TIMUI_KEY_UP) {
        (void)timui_frame_event_claim(frame, events[i].token);
        if (app->complete_selected > 0)
          --app->complete_selected;
        else
          app->complete_selected = app->complete_count - 1u;
        timui_request_redraw(app->ui);
      } else if (ev.as.key.key == TIMUI_KEY_ESCAPE) {
        (void)timui_frame_event_claim(frame, events[i].token);
        app->complete_visible = false;
        timui_request_redraw(app->ui);
      } else if (ev.as.key.key == TIMUI_KEY_ENTER ||
                 ev.as.key.key == TIMUI_KEY_TAB ||
                 ev.as.key.codepoint == '\r' || ev.as.key.codepoint == '\n' ||
                 ev.as.key.codepoint == '\t') {
        SampleModel model;
        SampleFile *file = NULL;
        TimuiBorlandWorkbenchEditorView *view = NULL;
        (void)timui_frame_event_claim(frame, events[i].token);
        if (app->complete_selected < app->complete_count &&
            sample_model_(app, &model)) {
          view = sample_active_editor_view_(app, &model, &file, NULL);
          if (view && file && file->text && !view->options.read_only) {
            TimuiBorlandTextSnapshot snap, after;
            const char *chosen = app->complete_items[app->complete_selected];
            size_t clen = strlen(chosen);
            if (timui_borland_text_snapshot(file->text, &snap) ==
                    TIMUI_BORLAND_OK &&
                app->complete_word_start <= view->state.cursor &&
                view->state.cursor <= snap.length &&
                turbo_c_text_replace_span(
                    file->text, snap.revision, app->complete_word_start,
                    view->state.cursor, chosen, clen) == TIMUI_BORLAND_OK &&
                timui_borland_text_snapshot(file->text, &after) ==
                    TIMUI_BORLAND_OK) {
              TimuiBorlandEditorState cand = view->state;
              cand.cursor = cand.anchor = app->complete_word_start + clen;
              if (timui_borland_editor_reveal(&app->context, &after, &cand,
                                              &view->options, &view->state) ==
                      TIMUI_BORLAND_OK &&
                  view->epoch < UINT64_MAX &&
                  model.value.workspace.epoch < UINT64_MAX) {
                ++view->epoch;
                ++model.value.workspace.epoch;
                (void)timui_borland_workbench_editor_replace(app->workbench,
                                                             &model.value);
              }
            }
          }
        }
        app->complete_visible = false;
        timui_request_redraw(app->ui);
      } else {
        app->complete_visible = false;
        timui_request_redraw(app->ui);
      }
    } else if (ev.kind == TIMUI_EVENT_TEXT ||
               (ev.kind == TIMUI_EVENT_MOUSE && ev.as.mouse.pressed)) {
      app->complete_visible = false;
      timui_request_redraw(app->ui);
    }
  }
}

/* Controlled frame wiring. The facade owns ordered routing, editor hit math,
 * mutations, shared-view rebase, paste and clipboard state.
 * Private explicit UI time for the native clock seam; I/O keeps real time.
 * See docs/research/turbo-c-testing/REVIEW.md, C07/C08. */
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
        sample_about_handle_(app, frame);
      } else if (app->ed_config_visible) {
        sample_ed_config_handle_(app, frame);
      } else if (app->outline_visible) {
        sample_outline_handle_(app, frame);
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
    if ((app->ed_input_focused && app->dock_right && !app->modal) ||
        (app->modal && (app->ed_config_visible || app->outline_visible)))
      (void)timui_frame_cursor(frame, 0u, 0u, 0, 0, false);
  }
  ended = timui_end_result(frame);
  if (ended != TIMUI_OK && ended != TIMUI_ERR_WOULD_BLOCK)
    ok = 0;
  timui_borland_workbench_proposal_release(&proposal);
  if (app->run_supported && !app->modal && app->status[0] && !app->error[0] &&
      (strncmp(app->status, "Saved", 5) == 0 ||
       strncmp(app->status, "compiler:", 9) == 0 ||
       strncmp(app->status, "Run ", 4) == 0 ||
       strncmp(app->status, "Find", 4) == 0 ||
       strncmp(app->status, "Cancelled Search", 16) == 0 ||
       strncmp(app->status, "Replace All", 11) == 0 ||
       strncmp(app->status, "Opened", 6) == 0 ||
       strncmp(app->status, "Reopened", 8) == 0 ||
       strncmp(app->status, "Defined at", 10) == 0 ||
       strncmp(app->status, "Jumped to", 9) == 0 ||
       strncmp(app->status, "Breakpoint", 10) == 0 ||
       strncmp(app->status, "Debugger:", 9) == 0 || app->status[0] == '[') &&
      app->status_set_ms > 0 && now_ms > app->status_set_ms + 3000u) {
    app->status[0] = 0;
    timui_request_redraw(app->ui);
  }
  if (timui_borland_workbench_queue_pop(&queue, &proposal) ==
      TIMUI_BORLAND_OK) {
    uint64_t rev_before = sample_revisions_(app);
    bool was_modal = app->modal;
    char status_before[sizeof app->status];
    bool had_transient_status =
        (strncmp(app->status, "Saved", 5) == 0 ||
         strncmp(app->status, "compiler:", 9) == 0 ||
         strncmp(app->status, "Run ", 4) == 0 ||
         strncmp(app->status, "Find", 4) == 0 ||
         strncmp(app->status, "Cancelled Search", 16) == 0 ||
         strncmp(app->status, "Replace All", 11) == 0 ||
         strncmp(app->status, "Opened", 6) == 0 ||
         strncmp(app->status, "Reopened", 8) == 0 ||
         strncmp(app->status, "Defined at", 10) == 0 ||
         strncmp(app->status, "Jumped to", 9) == 0 ||
         strncmp(app->status, "Breakpoint", 10) == 0 ||
         strncmp(app->status, "Debugger:", 9) == 0 || app->status[0] == '[');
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
  if (app->job.state != TURBO_C_JOB_IDLE) {
    deadline = turbo_c_job_deadline(&app->job);
    if (deadline <= now)
      milliseconds = 0;
    else if (deadline - now < (uint64_t)milliseconds)
      milliseconds = (int)(deadline - now);
    if (app->job.pipe_fd >= 0)
      fds[count++] = (struct pollfd){app->job.pipe_fd, POLLIN, 0};
  }
  if (app->ed_job.state != TURBO_C_JOB_IDLE) {
    deadline = turbo_c_job_deadline(&app->ed_job);
    if (deadline <= now)
      milliseconds = 0;
    else if (deadline - now < (uint64_t)milliseconds)
      milliseconds = (int)(deadline - now);
    if (app->ed_job.pipe_fd >= 0)
      fds[count++] = (struct pollfd){app->ed_job.pipe_fd, POLLIN, 0};
  }
  if (app->lsp_job.state != TURBO_C_JOB_IDLE) {
    deadline = turbo_c_job_deadline(&app->lsp_job);
    if (deadline <= now)
      milliseconds = 0;
    else if (deadline - now < (uint64_t)milliseconds)
      milliseconds = (int)(deadline - now);
    if (app->lsp_job.pipe_fd >= 0)
      fds[count++] = (struct pollfd){app->lsp_job.pipe_fd, POLLIN, 0};
  }
  if (app->dbg_job.state != TURBO_C_JOB_IDLE) {
    deadline = turbo_c_job_deadline(&app->dbg_job);
    if (deadline <= now)
      milliseconds = 0;
    else if (deadline - now < (uint64_t)milliseconds)
      milliseconds = (int)(deadline - now);
    if (app->dbg_job.pipe_fd >= 0)
      fds[count++] = (struct pollfd){app->dbg_job.pipe_fd, POLLIN, 0};
  }
  fds[count++] = (struct pollfd){
      app->input_pipe[0] >= 0 ? app->input_pipe[0] : STDIN_FILENO, POLLIN, 0};
  (void)poll(fds, (nfds_t)count, milliseconds);
}
static void sample_cleanup_(SampleApp *app) {
  size_t i;
  uint64_t stopping = timui_now_ms();
  bool warned = false;
  /* Kernel-stalled children can outlive a deadline. Keep the PID/owner and
   * future polling ticks until release succeeds; never abandon a live group. */
  if (app->job.state != TURBO_C_JOB_IDLE) {
    (void)turbo_c_job_cancel(&app->job, timui_now_ms());
    sample_message_(app, "Cancelling compiler; waiting for process-group reap",
                    false);
    while (app->job.state != TURBO_C_JOB_IDLE) {
      (void)sample_job_poll_(app);
      if (app->job.state != TURBO_C_JOB_IDLE) {
        struct pollfd fd = {app->job.pipe_fd, POLLIN, 0};
        if (!warned && timui_now_ms() - stopping >= 3000 && app->ui) {
          TimuiFrame *frame = NULL;
          warned = true;
          sample_message_(
              app, "Shutdown blocked: compiler not yet reapable after SIGKILL",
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
  if (app->ed_job.state != TURBO_C_JOB_IDLE) {
    (void)turbo_c_job_cancel(&app->ed_job, timui_now_ms());
    sample_message_(app, "Cancelling Ed; waiting for process-group reap",
                    false);
    while (app->ed_job.state != TURBO_C_JOB_IDLE) {
      (void)sample_job_poll_(app);
      if (app->ed_job.state != TURBO_C_JOB_IDLE) {
        struct pollfd fd = {app->ed_job.pipe_fd, POLLIN, 0};
        (void)poll(&fd, 1, 16);
      }
    }
  }
  if (app->lsp_job.state != TURBO_C_JOB_IDLE) {
    (void)turbo_c_job_cancel(&app->lsp_job, timui_now_ms());
    while (app->lsp_job.state != TURBO_C_JOB_IDLE) {
      (void)sample_job_poll_(app);
      if (app->lsp_job.state != TURBO_C_JOB_IDLE) {
        struct pollfd fd = {app->lsp_job.pipe_fd, POLLIN, 0};
        (void)poll(&fd, 1, 16);
      }
    }
  }
  if (app->dbg_job.state != TURBO_C_JOB_IDLE) {
    (void)turbo_c_job_cancel(&app->dbg_job, timui_now_ms());
    while (app->dbg_job.state != TURBO_C_JOB_IDLE) {
      (void)sample_job_poll_(app);
      if (app->dbg_job.state != TURBO_C_JOB_IDLE) {
        struct pollfd fd = {app->dbg_job.pipe_fd, POLLIN, 0};
        (void)poll(&fd, 1, 16);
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
static int borland_sample_run(int argc, char **argv, bool turbo) {
  SampleApp *app;
  BorlandSampleArgs args;
  struct sigaction previous[5];
  size_t installed;
  TimuiConfig config = TIMUI_CONFIG_INIT;
  TimuiOutputOptions output = TIMUI_OUTPUT_OPTIONS_INIT;
  int result;
  if (borland_sample_parse_args(argc, (const char *const *)argv,
                                turbo ? "new.c" : "untitled.txt",
                                &args) != TURBO_C_OK) {
    fprintf(stderr, "Invalid arguments; use --help\n");
    return 1;
  }
  if (args.help) {
    printf("%s [PATH] [--ascii] [--read-only] [--frames N]\n"
           "  --keys borland|emacs selects editing keys (default borland).\n"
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
           turbo ? "turbo_c" : "borland_editor");
    return 0;
  }
  app = (SampleApp *)calloc(1, sizeof *app);
  if (!app)
    return 1;
  app->args = args;
  app->turbo = turbo;
  app->job = TURBO_C_JOB_INIT;
  app->ed_job = TURBO_C_JOB_INIT;
  app->lsp_job = TURBO_C_JOB_INIT;
  app->dbg_job = TURBO_C_JOB_INIT;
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
  config.title = turbo ? "Turbo C" : "Borland Editor";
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
    if (turbo && app->compile_finished) {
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
#endif
