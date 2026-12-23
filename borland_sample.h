/* Top-level application orchestrator wiring modular policies, language
 * profiles, docks, intelligence, menus, and effects over timui_borland.h.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#ifndef TIMUI_BORLAND_SAMPLE_H
#define TIMUI_BORLAND_SAMPLE_H
#include "borland_sample_file.h"
#include "borland_sample_policy.h"
#include "borland_sample_handoff.h"
#include "borland_sample_chain.h"
#include "sample_uplc_map.h"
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
  SAMPLE_DBG_RUN_CURSOR,
  SAMPLE_CONSOLE = 24,
  SAMPLE_QUICK_FIX = 25,
  SAMPLE_CHECK_CHECKED = 26,
  SAMPLE_CHECK_UNCHECKED = 27,
  SAMPLE_CHECK_TOGGLE = 28,
  SAMPLE_EXPORT_BUNDLE = 29,
  SAMPLE_HANDOFF_IMPORT = 30,
  SAMPLE_THEME_COBALT = 31,
  SAMPLE_THEME_AMBER = 32,
  SAMPLE_THEME_EMERALD = 33,
  SAMPLE_CRT_TOGGLE = 34,
  SAMPLE_UPLC_INSPECTOR = 35,
  SAMPLE_CHAIN_CONNECT = 36,
  SAMPLE_CHAIN_SUBMIT = 37,
  SAMPLE_CHAIN_STATUS = 38,
  SAMPLE_CHAIN_DISCONNECT = 39,
  SAMPLE_CHAIN_DEPLOY = 40,
  SAMPLE_CHAIN_INTERACT = 41
};
/* Colour-scheme ids persisted as theme=cobalt|amber|emerald in ed.conf. */
enum {
  SAMPLE_THEME_COBALT_ID = 0,
  SAMPLE_THEME_AMBER_ID = 1,
  SAMPLE_THEME_EMERALD_ID = 2
};
/* Right-dock content: the Ed assistant, or the UPLC Inspector split pane. */
enum { SAMPLE_RIGHT_ED = 0, SAMPLE_RIGHT_UPLC = 1 };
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
  const char *const *aliases;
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
  const char *irc_channel;
  /* Tool-verb dispatch. NULL compile_verb keeps the legacy C path
   * (`<cc> [flags] FILE -o FILE.out`); the CABOL family sets "compile"
   * with compile_out_ext ".uplc". run_verb NULL means Ctrl-F9 shows a
   * "no eval route" status instead of a terminal handoff. */
  const char *compile_verb;
  const char *compile_out_ext;
  const char *run_verb;
  const char *check_verb;
  /* LSP readiness: lsp_server_bin may be NULL when lsp_server_env names
   * an env var that, when set, activates the server; unset stays local.
   * The CABOL family (v0.4.0) shares the unified `cabol-lsp` bin with
   * per-language env overrides and a CABOL_LSP shared fallback (see
   * sample_lang_lsp_bin_). */
  const char *lsp_server_env;
  /* DAP adapter slots: the CABOL family shares `cabol-dap` with
   * per-language env overrides and a CABOL_DAP shared fallback (see
   * sample_lang_dap_adapter_). debugger_bin stays NULL for the family
   * so the legacy C `lldb` path is untouched. */
  const char *dap_adapter_env;
  const char *dap_adapter_bin;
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
typedef enum {
  SAMPLE_ED_ROLE_USER = 0,
  SAMPLE_ED_ROLE_ASSISTANT = 1
} SampleEdRole;

typedef struct {
  SampleEdRole role;
  char text[16384];
  size_t len;
} SampleEdTurn;

enum { SAMPLE_ED_TURNS_CAP = 16 };

typedef struct {
  bool used, input_focused, config_visible;
  int config_field;
  char input[1024];
  size_t input_len;
  size_t input_cursor;
  size_t cfg_cursor[3];
  bool paste_active;
  TurboCJob job;
  char text[TURBO_C_OUTPUT_BYTES + 1u];
  size_t len;
  char cfg_buf[3][256];
  size_t cfg_len[3];
  char provider[32], endpoint[256], model[128], key_env[64];
  SampleEdTurn turns[SAMPLE_ED_TURNS_CAP];
  size_t turn_count;
  int scroll_y, max_scroll_y;
  bool show_borders, scroll_to_latest;
  bool sel_active, sel_dragging;
  int sel_start_x, sel_start_y, sel_end_x, sel_end_y;
  int chat_row_top, chat_row_count;
  int chat_row_x[128];
  char chat_rows[128][256];
  char copied[4096];
  size_t copied_len;
} SampleEdState;

typedef struct {
  char sender[24];
  char text[512];
} SampleIrcLine;

typedef struct {
  bool visible;
  bool seeded;
  bool query_active;
  char nick[24];
  char channel[24];
  char input[512];
  size_t input_len;
  size_t input_cursor;
  SampleIrcLine lines[32];
  size_t line_count;
} SampleConsoleState;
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
/* Compiled UPLC text plus its `.uplc.map` line table (u2s[generated] =
 * 0-based source line or -1), loaded after a successful family Make. */
typedef struct {
  char *text;
  size_t len;
  int *u2s;
  int lines;
  bool stale;
  int scroll;
  int sync_source; /* 0-based source line of last caret sync, or -1 */
  int sync_row;    /* first UPLC row mapped to sync_source, or -1 */
  uint64_t doc_id, generation, revision;
  char source_path[TURBO_C_PATH_BYTES + 1u];
} SampleUplcView;
/* Chain wallet state. Native stores ONLY the .skey path + network +
 * submit URL (never key material); web mirrors the CIP-30 session. The
 * unified 4-tab Turbo Vision dialog (Wallet/Deploy/Interact/Raw Tx) is
 * rendered natively in both builds; web actions go through the tool-host
 * bridge (chain-* verbs with structured params) and results land here. */
enum {
  SAMPLE_CHAIN_DIALOG_CONNECT = 0,
  SAMPLE_CHAIN_DIALOG_SUBMIT = 1,
  SAMPLE_CHAIN_DIALOG_DEPLOY = 2,
  SAMPLE_CHAIN_DIALOG_INTERACT = 3
};
enum {
  SAMPLE_CHAIN_TAB_WALLET = 0,
  SAMPLE_CHAIN_TAB_DEPLOY = 1,
  SAMPLE_CHAIN_TAB_INTERACT = 2,
  SAMPLE_CHAIN_TAB_RAW = 3
};
enum {
  SAMPLE_CHAIN_ACT_NONE = 0,
  SAMPLE_CHAIN_ACT_CONNECT,
  SAMPLE_CHAIN_ACT_REFRESH,
  SAMPLE_CHAIN_ACT_DISCONNECT,
  SAMPLE_CHAIN_ACT_RECOMPILE,
  SAMPLE_CHAIN_ACT_DEPLOY_LOCK,
  SAMPLE_CHAIN_ACT_DEPLOY_REF,
  SAMPLE_CHAIN_ACT_EXPORT,
  SAMPLE_CHAIN_ACT_TEST_CEK,
  SAMPLE_CHAIN_ACT_SPEND,
  SAMPLE_CHAIN_ACT_SUBMIT_RAW,
  SAMPLE_CHAIN_ACT_LOAD_FILE,
  SAMPLE_CHAIN_ACT_CLOSE
};
enum {
  SAMPLE_CHAIN_F_SKEY = 0,
  SAMPLE_CHAIN_F_SUBMIT_URL,
  SAMPLE_CHAIN_F_AMOUNT,
  SAMPLE_CHAIN_F_DEPLOY_DATUM,
  SAMPLE_CHAIN_F_DEPLOY_CHANGE,
  SAMPLE_CHAIN_F_DEPLOY_PLUTUS,
  SAMPLE_CHAIN_F_UTXO,
  SAMPLE_CHAIN_F_LOVELACE,
  SAMPLE_CHAIN_F_SPEND_DATUM,
  SAMPLE_CHAIN_F_REDEEMER,
  SAMPLE_CHAIN_F_RECIPIENT,
  SAMPLE_CHAIN_F_REF_UTXO,
  SAMPLE_CHAIN_F_SLOTS,
  SAMPLE_CHAIN_F_COUNT
};
#define SAMPLE_CHAIN_F_BYTES 512u
typedef struct {
  bool dialog_visible;
  int dialog_kind; /* legacy mapping of tab (kept in sync) */
  int tab;
  int focus; /* index into the active tab's focusable controls */
  char f_buf[SAMPLE_CHAIN_F_COUNT][SAMPLE_CHAIN_F_BYTES];
  size_t f_len[SAMPLE_CHAIN_F_COUNT], f_cursor[SAMPLE_CHAIN_F_COUNT];
  char skey_path[SAMPLE_CHAIN_PATH_BYTES];
  char network[SAMPLE_CHAIN_NETWORK_BYTES];
  char submit_url[SAMPLE_CHAIN_URL_BYTES];
  char key_type[64];
  int transport; /* web: 0 = CIP-30 wallet submit, 1 = kalxas REST */
  int wallet_count, wallet_sel;
  bool wallet_connected;
  char w_id[SAMPLE_CHAIN_WALLETS_MAX][32];
  char w_name[SAMPLE_CHAIN_WALLETS_MAX][64];
  char w_ver[SAMPLE_CHAIN_WALLETS_MAX][32];
  char wallet_name[64], wallet_id[32], wallet_addr[160];
  char wallet_balance[32], wallet_utxos[32], wallet_network_id[16];
  char collateral[16];
  int deploy_mode; /* 0 = Lock ADA + inline datum, 1 = CIP-33 ref script */
  char script_hash[65], script_addr[160];
  unsigned long flat_bytes;
  char contract_file[128], contract_lang[16];
  bool req_signer, use_ref;
  char cek_verdict[16];
  unsigned long long cek_cpu, cek_mem;
  bool cek_valid;
  char cek_trace[192];
  char raw_tx[2048];
  size_t raw_len, raw_cursor;
  char deployed_tx[65], deployed_utxo[160], deployed_lovelace[32],
      deployed_ref[160];
  char status_msg[256];
  bool status_error, busy;
  bool mainnet_armed;
  char armed_tx[SAMPLE_CHAIN_PATH_BYTES + 64u];
  char armed_network[SAMPLE_CHAIN_NETWORK_BYTES];
} SampleChainState;
typedef struct SampleApp {
  TimuiBorlandContext context;
  bool context_initialized;
  TimuiBorlandStyleContext style;
  TimuiBorlandWorkbenchEditorConfig editor_config;
  TimuiBorlandWorkbench *workbench;
  TimuiBorlandWorkbenchProposal *proposal;
  TimuiBorlandPasteReceipt paste_receipt;
  TimuiBorlandScratch scratch;
  bool scratch_initialized;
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
  /* Dock intent (kept across resizes and Run handoff) and current layout. */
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
  SampleConfirmation confirm;
  int confirm_kind;
  SampleConfirmation quit_confirmation[SAMPLE_FILES];
  size_t quit_count;
  char status[256], error[256];
  uint64_t status_set_ms;
  char messages_text[4096];
  size_t messages_len;
  const SampleWorkbenchProfile *profile;
  const SampleLanguageProfile *lang_override;
  int check_mode; /* SAMPLE_CHECK_CHECKED or SAMPLE_CHECK_UNCHECKED. */
  struct {
    bool valid, estimate;
    unsigned long flat_bytes;
    unsigned long long cpu, mem;
  } metrics;
  bool metrics_pending; /* The running app->job job is `<cli> cost`. */
  int theme_id;         /* SAMPLE_THEME_*_ID colour scheme. */
  bool crt;             /* CRT scanlines preference (web overlay). */
  TimuiTheme theme;     /* Active scheme slots (snapshot desk colour). */
  int right_pane;       /* SAMPLE_RIGHT_ED or SAMPLE_RIGHT_UPLC. */
  SampleUplcView uplc_view;
  bool job_was_run;
  char cost_path[TURBO_C_PATH_BYTES + 1u];
  SampleEdState ed;
  SampleChainState chain;
  int chain_job_kind; /* Web tool-host Chain command in flight, else 0. */
  SampleConsoleState console;
  SampleCompleteState complete;
  SampleOutlineState outline;
  SampleDebugState dbg;
  TurboCJob lsp_job;
  SampleCompileTag lsp_fix; /* Quick Fix request target document. */
  char lsp_diag_text[4096];
  size_t lsp_diag_len;
  uint64_t lsp_diag_rev, lsp_diag_pending_rev, lsp_diag_due_ms;
  bool lsp_diag_mode;
  /* WASM -> native handoff: startup import state + opt-in bridge queue. */
  SampleHandoff handoff_start;
  int handoff_started;
  int handoff_confirm;
  SampleBridge bridge;
  int bridge_open;
  SampleDemo demo;
  int (*pre_end_capture)(struct SampleApp *, TimuiFrame *, void *);
  void *pre_end_capture_userdata;
  bool frame_paint_ok, frame_snapshot_ok;
  TimuiResult frame_end_result;
} SampleApp;
static int sample_chain_button_(SampleApp *app, int action);
static void sample_chain_tab_enter_(SampleApp *app);
static void sample_chain_set_field_(SampleApp *app, int field,
                                    const char *value);

static void sample_log_message_(SampleApp *app, const char *msg) {
  if (!app || !msg || !msg[0])
    return;
  size_t mlen = strlen(msg);
  if (mlen + 2 > sizeof(app->messages_text))
    mlen = sizeof(app->messages_text) - 2;
  if (app->messages_len >= mlen + 1u &&
      app->messages_text[app->messages_len - 1u] == '\n' &&
      (app->messages_len == mlen + 1u ||
       app->messages_text[app->messages_len - mlen - 2u] == '\n') &&
      memcmp(app->messages_text + app->messages_len - mlen - 1u, msg, mlen) ==
          0)
    return;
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
static const int sample_signals_list_[5] = {SIGINT, SIGTERM, SIGHUP, SIGQUIT,
                                            SIGPIPE};
static int sample_signals_(struct sigaction previous[5], size_t *installed) {
  struct sigaction action;
  size_t i;
  memset(&action, 0, sizeof action);
  sigemptyset(&action.sa_mask);
  *installed = 0;
  for (i = 0; i < 5; ++i) {
    if (sigaction(sample_signals_list_[i], NULL, &previous[i]) < 0)
      return 0;
    action.sa_handler =
        sample_signals_list_[i] == SIGPIPE || previous[i].sa_handler == SIG_IGN
            ? SIG_IGN
            : sample_signal_;
    if (sigaction(sample_signals_list_[i], &action, NULL) < 0)
      return 0;
    ++*installed;
  }
  return 1;
}
static void sample_signals_restore_(const struct sigaction previous[5],
                                    size_t installed) {
  while (installed) {
    --installed;
    (void)sigaction(sample_signals_list_[installed], &previous[installed],
                    NULL);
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
static TimuiBorlandWorkbenchEditorView *sample_view_by_id_(SampleModel *model,
                                                           uint64_t view_id) {
  size_t i;
  if (!model || !view_id)
    return NULL;
  for (i = 0; i < model->value.view_count; ++i)
    if (model->views[i].state.view_id == view_id)
      return &model->views[i];
  return NULL;
}
static TimuiBorlandWorkbenchEditorView *
sample_editor_view_for_win_(SampleApp *app, SampleModel *model,
                            TimuiBorlandWindowState *win,
                            SampleFile **out_file) {
  TimuiBorlandWorkbenchEditorView *v;
  SampleFile *f;
  if (!win || win->scope_id != 1u)
    return NULL;
  v = sample_view_by_id_(model, win->view_id);
  if (!v)
    return NULL;
  f = sample_file_(app, v->state.document_id, v->state.document_generation);
  if (f) {
    if (out_file)
      *out_file = f;
    return v;
  }
  return NULL;
}
static TimuiBorlandWindowState *sample_window_by_id_(SampleModel *model,
                                                     uint64_t win_id) {
  size_t i;
  if (!model || !win_id)
    return NULL;
  for (i = 0; i < model->value.workspace.window_count; ++i)
    if (model->windows[i].id == win_id)
      return &model->windows[i];
  return NULL;
}
static inline bool sample_rect_eq_(TimuiRect a, TimuiRect b) {
  return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}
static inline bool sample_rect_contains_(TimuiRect r, int x, int y) {
  return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

static inline size_t sample_copy_span_(char *dst, size_t cap, const char *src,
                                       size_t len) {
  if (!dst || !cap)
    return 0;
  size_t n = (src && len) ? (len < cap - 1u ? len : cap - 1u) : 0u;
  if (n)
    memcpy(dst, src, n);
  dst[n] = '\0';
  return n;
}

static inline size_t sample_copy_str_(char *dst, size_t cap, const char *src) {
  return sample_copy_span_(dst, cap, src, src ? strlen(src) : 0u);
}
static void sample_chain_set_field_(SampleApp *app, int field,
                                    const char *value) {
  if (!app || field < 0 || field >= SAMPLE_CHAIN_F_COUNT)
    return;
  app->chain.f_cursor[field] = app->chain.f_len[field] = sample_copy_str_(
      app->chain.f_buf[field], sizeof app->chain.f_buf[field], value);
}
static void sample_chain_set_status_(SampleApp *app, const char *msg,
                                     bool failed) {
  if (!app)
    return;
  (void)sample_copy_str_(app->chain.status_msg, sizeof app->chain.status_msg,
                         msg);
  app->chain.status_error = failed;
  if (app->ui)
    timui_request_redraw(app->ui);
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
  TimuiBorlandWindowState *w = sample_window_by_id_(model, target_win);
  if (w) {
    view = sample_editor_view_for_win_(app, model, w, out_file);
    if (view) {
      if (out_win)
        *out_win = w;
      return view;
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
      app->outline.visible = app->complete.visible = app->chain.dialog_visible =
          false;
  app->path_id = 0;
}

static inline void sample_close_modal_(SampleApp *app) {
  (void)timui_borland_text_destroy(&app->path_document);
  sample_reset_modal_flags_(app);
}

static inline bool sample_path_printable_(const char *s, size_t len) {
  size_t i;
  for (i = 0; i < len; ++i)
    if ((unsigned char)s[i] < 0x20u || (unsigned char)s[i] == 0x7fu)
      return false;
  return true;
}
static bool sample_status_is_transient_(const char *s) {
  return s && s[0] && strncmp(s, "Unsaved changes", 15) != 0;
}
static void sample_expire_status_(SampleApp *app, uint64_t now_ms) {
  if (app->run_supported && !app->modal && !app->error[0] &&
      sample_status_is_transient_(app->status) && app->status_set_ms > 0 &&
      now_ms > app->status_set_ms + 5000u) {
    app->status[0] = 0;
    timui_request_redraw(app->ui);
  }
}
static void sample_message_(SampleApp *app, const char *message, bool failed) {
  size_t n = sample_copy_str_(app->status, sizeof app->status, message);
  app->status_set_ms = timui_now_ms();
  if (app->run_supported && !app->modal &&
      sample_status_is_transient_(app->status))
    sample_log_message_(app, app->status);
  if (failed) {
    memcpy(app->error, app->status, n + 1u);
    if (app->args.demo)
      app->failed = app->done = true;
  }
  if (app->ui)
    timui_request_redraw(app->ui);
}
static inline void sample_msg_and_log_(SampleApp *app, const char *msg,
                                       bool failed) {
  sample_message_(app, msg, failed);
  sample_log_message_(app, msg);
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
  TimuiBorlandWindowState *w = sample_window_by_id_(model, window);
  model->value.workspace.active_window = w ? window : 0;
  model->value.workspace.focus = w ? w->focus : 0;
  model->value.workspace.focus_generation = w ? w->focus_generation : 0;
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
#define SAMPLE_SPAN(s) ((TimuiBorlandSpan){(s), sizeof(s) - 1u})
static inline void sample_draw_glyph_(TimuiCellBuffer *cells, int x, int y,
                                      TimuiBorlandGlyph g, TimuiStyle style) {
  timui_draw_text(cells, x, y, (TimuiStr){g.bytes, g.len}, style);
}

static void sample_draw_box_(TimuiCellBuffer *cells, TimuiRect box,
                             const TimuiBorlandBorderGlyphs *bglyphs,
                             TimuiStyle border_style,
                             const TimuiStyle *fill_style, TimuiStr title) {
  int x, y;
  if (!cells || !bglyphs || box.w < 2 || box.h < 2)
    return;
  if (fill_style && box.w > 2 && box.h > 2)
    timui_draw_fill(cells,
                    (TimuiRect){box.x + 1, box.y + 1, box.w - 2, box.h - 2},
                    *fill_style);
  sample_draw_glyph_(cells, box.x, box.y, bglyphs->top_left, border_style);
  sample_draw_glyph_(cells, box.x + box.w - 1, box.y, bglyphs->top_right,
                     border_style);
  sample_draw_glyph_(cells, box.x, box.y + box.h - 1, bglyphs->bottom_left,
                     border_style);
  sample_draw_glyph_(cells, box.x + box.w - 1, box.y + box.h - 1,
                     bglyphs->bottom_right, border_style);
  for (x = box.x + 1; x < box.x + box.w - 1; ++x) {
    sample_draw_glyph_(cells, x, box.y, bglyphs->horizontal, border_style);
    sample_draw_glyph_(cells, x, box.y + box.h - 1, bglyphs->horizontal,
                       border_style);
  }
  for (y = box.y + 1; y < box.y + box.h - 1; ++y) {
    sample_draw_glyph_(cells, box.x, y, bglyphs->vertical, border_style);
    sample_draw_glyph_(cells, box.x + box.w - 1, y, bglyphs->vertical,
                       border_style);
  }
  if (title.ptr && title.len > 0 && box.w > (int)title.len + 2)
    timui_draw_text(cells, box.x + 2, box.y, title, border_style);
}

#define SAMPLE_CARD_BASE_STYLE ((TimuiStyle){0x000000u, 0xaaaaaau, 0})
#define SAMPLE_CARD_BOLD_STYLE                                                 \
  ((TimuiStyle){0x000000u, 0xaaaaaau, TIMUI_ATTR_BOLD})
#define SAMPLE_CARD_HOTKEY_STYLE                                               \
  ((TimuiStyle){0xffff55u, 0xaaaaaau, TIMUI_ATTR_BOLD})
#define SAMPLE_CARD_SELECT_STYLE                                               \
  ((TimuiStyle){0x000000u, 0x00aaaau, TIMUI_ATTR_BOLD})

static size_t sample_dock_utf8_prefix_(const char *s, size_t len,
                                       size_t max_bytes) {
  size_t i = 0;
  while (i < len) {
    uint32_t cp;
    int adv = timui_utf8_decode(s + i, len - i, &cp);
    if (adv <= 0 || i + (size_t)adv > max_bytes)
      break;
    i += (size_t)adv;
  }
  return i;
}

static inline void sample_draw_text_clipped_(TimuiCellBuffer *cells, int x,
                                             int y, const char *str, size_t len,
                                             size_t max_cols,
                                             TimuiStyle style) {
  size_t clip = sample_dock_utf8_prefix_(str, len, max_cols);
  if (clip > 0)
    timui_draw_text(cells, x, y, (TimuiStr){str, clip}, style);
}

static inline void sample_draw_hotkey_label_(TimuiCellBuffer *buffer, int x,
                                             int y, const char *label,
                                             TimuiStyle style) {
  timui_draw_text(buffer, x, y, (TimuiStr){label, strlen(label)}, style);
  timui_draw_text(buffer, x, y, (TimuiStr){label, 1u},
                  SAMPLE_CARD_HOTKEY_STYLE);
}

static inline TimuiRect
sample_card_fill_interior_(TimuiCellBuffer *buffer,
                           const TimuiBorlandWindowState *mw) {
  TimuiRect r = {mw->rect.x + 2, mw->rect.y + 2, mw->rect.w - 4,
                 mw->rect.h - 6};
  timui_draw_fill(buffer, r, SAMPLE_CARD_BASE_STYLE);
  return r;
}

static inline bool sample_modal_dismiss_key_(const TimuiEvent *ev) {
  return ev->as.key.key == TIMUI_KEY_ENTER ||
         ev->as.key.key == TIMUI_KEY_ESCAPE ||
         (ev->as.key.key == TIMUI_KEY_F3 && (ev->as.key.mods & TIMUI_MOD_ALT));
}

static inline char sample_macos_option_key_(uint32_t cp) {
  static const struct {
    uint16_t cp;
    char ch;
  } kMap[] = {{0x0060u, '`'}, {0x00E5u, 'a'}, {0x00C5u, 'a'}, {0x2248u, 'x'},
              {0x00BAu, '0'}, {0x00A1u, '1'}, {0x00B5u, 'm'}, {0x0192u, 'f'},
              {0x2211u, 'w'}, {0x00B4u, 'e'}, {0x00DFu, 's'}, {0x00E7u, 'c'},
              {0x00C7u, 'c'}, {0x02D9u, 'h'}, {0x02DCu, 'n'}, {0x222Bu, 'b'},
              {0x2202u, 'd'}, {0x00AEu, 'r'}, {0x2020u, 't'}, {0x221Au, 'v'},
              {0x00F8u, 'o'}, {0x00D8u, 'o'}, {0x00A9u, 'g'}, {0x02C6u, 'i'},
              {0x00ACu, 'l'}, {0x2265u, '.'}};
  for (size_t i = 0; i < sizeof(kMap) / sizeof(kMap[0]); ++i)
    if (kMap[i].cp == cp)
      return kMap[i].ch;
  return 0;
}

static inline char sample_event_alt_char_(const TimuiEvent *ev,
                                          bool *out_has_alt) {
  if (out_has_alt)
    *out_has_alt = false;
  if (!ev ||
      (ev->kind == TIMUI_EVENT_KEY && ev->as.key.action == TIMUI_KEY_RELEASE))
    return 0;
  uint32_t cp = ev->kind == TIMUI_EVENT_KEY    ? ev->as.key.codepoint
                : ev->kind == TIMUI_EVENT_TEXT ? ev->as.text.codepoint
                                               : 0;
  char opt = sample_macos_option_key_(cp);
  bool has_alt = opt != 0 || (ev->kind == TIMUI_EVENT_KEY &&
                              (ev->as.key.mods & TIMUI_MOD_ALT) != 0);
  if (out_has_alt)
    *out_has_alt = has_alt;
  if (opt)
    return opt;
  if (has_alt &&
      ((cp >= 'a' && cp <= 'z') || (cp >= 'A' && cp <= 'Z') || cp == '`'))
    return (char)(cp == '`' ? '`' : (cp | 0x20u));
  return 0;
}

static inline size_t sample_line_span_(const char *s, size_t len, size_t pos,
                                       size_t *out_line_len) {
  size_t end = pos, l;
  while (end < len && s[end] != '\n')
    ++end;
  l = end - pos;
  if (l > 0 && s[pos + l - 1] == '\r')
    --l;
  if (out_line_len)
    *out_line_len = l;
  return end < len ? end + 1u : len;
}

static inline void sample_first_line_(const char *src, size_t len, char *dst,
                                      size_t cap) {
  size_t flen = 0;
  (void)sample_line_span_(src, len, 0, &flen);
  (void)sample_copy_span_(dst, cap, src, flen);
}

static TimuiRect sample_window_area_(const SampleApp *app);
static int sample_tool_title_(SampleApp *app, char *title, size_t capacity);
static int sample_remove_modal_(SampleApp *app, SampleModel *model) {
  sample_remove_document_and_views_(model, app->path_id, app->restore_window);
  model->value.scope_count = 1;
  model->value.workspace.modal_scope = 0;
  return 1;
}
static TimuiBorlandResult sample_barrier_ack_(SampleApp *app,
                                              SampleModel *model,
                                              uint64_t barrier_id,
                                              uint64_t event_id) {
  if (model->value.workspace.barrier.status !=
          TIMUI_BORLAND_BARRIER_UNRESOLVED ||
      model->value.workspace.barrier.id != barrier_id ||
      model->value.workspace.barrier.event_id != event_id ||
      model->value.workspace.epoch == UINT64_MAX)
    return TIMUI_BORLAND_LIMIT;
  sample_remove_modal_(app, model);
  ++model->value.workspace.epoch;
  return timui_borland_workbench_editor_barrier_ack(
      app->workbench, barrier_id, event_id, true, model->value.workspace.epoch,
      &model->value);
}
static int sample_dialog_(SampleApp *app, SampleModel *model,
                          const TimuiBorlandWorkbenchAction *action,
                          TimuiBorlandSpan title, bool replace,
                          TimuiBorlandSpan initial, bool read_only) {
  TimuiBorlandTextOptions options;
  TimuiRect rect = app->run_supported ? app->desktop : sample_window_area_(app);
  TimuiBorlandTextBuffer *path = NULL;
  uint64_t id = sample_id_(app), cmd = action->request.command_id;
  size_t reused = app->modal && replace ? 1u : 0u;
  bool card;
  int target_w, target_h;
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
  card = cmd == SAMPLE_SAVE_AS || cmd == SAMPLE_OPEN || cmd == SAMPLE_ABOUT ||
         cmd == SAMPLE_CONFIGURE_ED || cmd == SAMPLE_CHAIN_CONNECT ||
         cmd == SAMPLE_CHAIN_DEPLOY || cmd == SAMPLE_CHAIN_INTERACT ||
         cmd == SAMPLE_CHAIN_SUBMIT || cmd == SAMPLE_OUTLINE ||
         action->request.kind == TIMUI_BORLAND_WORKBENCH_SEARCH || replace;
  target_w = cmd == SAMPLE_ABOUT          ? 56
             : cmd == SAMPLE_CONFIGURE_ED ? 66
             : cmd == SAMPLE_CHAIN_CONNECT || cmd == SAMPLE_CHAIN_SUBMIT ||
                     cmd == SAMPLE_CHAIN_DEPLOY || cmd == SAMPLE_CHAIN_INTERACT
                 ? 74
             : cmd == SAMPLE_OUTLINE ? 64
             : read_only             ? 72
                                     : 60;
  target_h = cmd == SAMPLE_ABOUT          ? 11
             : cmd == SAMPLE_CONFIGURE_ED ? 12
             : cmd == SAMPLE_CHAIN_CONNECT || cmd == SAMPLE_CHAIN_SUBMIT ||
                     cmd == SAMPLE_CHAIN_DEPLOY || cmd == SAMPLE_CHAIN_INTERACT
                 ? 20
             : cmd == SAMPLE_OUTLINE ? 14
             : read_only             ? 18
             : card                  ? 7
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
  /* Modal dialogs use Light Gray cards (close box and title, no zoom, resize
   * or scrollbars); interactive Help uses cyan window styling. */
  if (card)
    model->views[model->value.view_count - 1u].frame_flags =
        TIMUI_BORLAND_FRAME_CLOSE | TIMUI_BORLAND_FRAME_CARD;
  if (cmd == SAMPLE_SAVE_AS) {
    model->views[model->value.view_count - 1u].state.anchor = 0;
    model->views[model->value.view_count - 1u].state.cursor = initial.len;
  }
  if (read_only) {
    model->views[model->value.view_count - 1u].options.read_only = true;
    model->views[model->value.view_count - 1u].options.writable = false;
  }
  /* Query and replacement share one modal scope; only a new dialog bumps it. */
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
/* Defined below the dock include; forward-declared for dock helpers. */
static int sample_refresh_files_(SampleApp *app);
static inline bool sample_is_family_lang_(const SampleLanguageProfile *lang);

#include "borland_sample_intelligence.h"
#include "borland_sample_dock.h"

static inline bool sample_is_family_lang_(const SampleLanguageProfile *lang) {
  return lang && lang->compile_out_ext &&
         !strcmp(lang->compile_out_ext, ".uplc");
}

static inline bool sample_check_family_(const SampleApp *app) {
  const SampleLanguageProfile *lang = sample_app_language_(
      app, app && app->file_count ? app->files[0].path : NULL);
  if (sample_is_family_lang_(lang))
    return true;
  return sample_is_family_lang_(sample_app_language_(app, NULL));
}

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
  if (command == SAMPLE_CONSOLE)
    return !app->modal;
  if (command == SAMPLE_OPEN_ACCEPT)
    return app->modal && !app->help_visible;
  if (command == SAMPLE_MODAL_CANCEL)
    return app->modal;
  if (command == SAMPLE_CANCEL)
    return app->job.state == TURBO_C_JOB_RUNNING ||
           app->job.state == TURBO_C_JOB_STOPPING ||
           app->job.state == TURBO_C_JOB_PENDING_HOST;
  if (command == SAMPLE_EXPORT_BUNDLE)
    return !app->modal && app->job.state == TURBO_C_JOB_IDLE;
  if (command == SAMPLE_HANDOFF_IMPORT)
    return !app->modal;
  if (command == SAMPLE_CHECK_CHECKED || command == SAMPLE_CHECK_UNCHECKED ||
      command == SAMPLE_CHECK_TOGGLE)
    return !app->modal && sample_check_family_(app);
  if (command == SAMPLE_CRT_TOGGLE) {
#ifdef __EMSCRIPTEN__
    return !app->modal;
#else
    /* CRT scanlines are a web CSS overlay; native stores the preference
     * only, so the menu item stays greyed out in a TTY build. */
    return false;
#endif
  }
  if (command == SAMPLE_THEME_COBALT || command == SAMPLE_THEME_AMBER ||
      command == SAMPLE_THEME_EMERALD || command == SAMPLE_UPLC_INSPECTOR)
    return !app->modal;
  if (command == SAMPLE_CHAIN_CONNECT || command == SAMPLE_CHAIN_SUBMIT ||
      command == SAMPLE_CHAIN_DEPLOY || command == SAMPLE_CHAIN_INTERACT ||
      command == SAMPLE_CHAIN_STATUS || command == SAMPLE_CHAIN_DISCONNECT)
    return !app->modal && app->job.state == TURBO_C_JOB_IDLE;
  if (app->modal &&
      (command >= SAMPLE_OPEN || command == TIMUI_BORLAND_COMMAND_SAVE ||
       command == TIMUI_BORLAND_COMMAND_FIND ||
       command == TIMUI_BORLAND_COMMAND_REPLACE ||
       command == TIMUI_BORLAND_COMMAND_TILE ||
       command == TIMUI_BORLAND_COMMAND_CASCADE ||
       command == TIMUI_BORLAND_COMMAND_NEXT_WINDOW ||
       command == TIMUI_BORLAND_COMMAND_PREVIOUS_WINDOW))
    return false;
  if (command == TIMUI_BORLAND_COMMAND_SAVE || command == SAMPLE_SAVE_AS ||
      command == SAMPLE_QUICK_FIX)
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
/* `bounds` is the desktop; when `docked`, windows start in the dock canvas. */
static int sample_create_in_(SampleApp *app, TimuiRect bounds, bool docked) {
  SampleModel model;
  TimuiRect area = bounds;
  TimuiBorlandWorkbenchOptions options =
      TIMUI_BORLAND_WORKBENCH_OPTIONS_INIT(1, 1);
  TimuiBorlandWorkbenchEditorConfig config;
  TimuiBorlandFileEntry entries[SAMPLE_FILES];
  sample_ed_init_(app);
  SampleFile *file = &app->files[0];
  app->ed.job = app->lsp_job = app->dbg.job = TURBO_C_JOB_INIT;
  app->lsp_fix.valid = false;
  app->dock_left = true;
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
  (void)sample_copy_str_(file->path, sizeof file->path, app->args.path);
  sample_title_(file->path, file->title, sizeof file->title);
  if (!sample_load_(app, file->path, file->id, file->generation, &file->text))
    return 0;
  app->file_count = 1;
  if (docked) {
    (void)sample_dock_frame_(app);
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
  if (app->handoff_started) {
    const SampleHandoff *hs = &app->handoff_start;
    TimuiBorlandTextSnapshot snap;
    size_t bi;
    app->dbg.breakpoint_count =
        hs->breakpoint_count < 16u ? hs->breakpoint_count : 16u;
    for (bi = 0; bi < app->dbg.breakpoint_count; ++bi)
      app->dbg.breakpoints[bi] = hs->breakpoints[bi];
    if (timui_borland_text_snapshot(file->text, &snap) == TIMUI_BORLAND_OK) {
      uint32_t want_line =
          hs->has_cursor && hs->cursor_line ? hs->cursor_line : 1u;
      uint32_t want_col =
          hs->has_cursor && hs->cursor_col ? hs->cursor_col : 1u;
      size_t off = 0, vi;
      uint32_t line = 1;
      while (off < snap.length && line < want_line) {
        if (snap.bytes.ptr[off] == '\n')
          ++line;
        ++off;
      }
      {
        uint32_t col = 1;
        while (off < snap.length && col < want_col &&
               snap.bytes.ptr[off] != '\n') {
          ++off;
          ++col;
        }
      }
      for (vi = 0; vi < model.value.view_count; ++vi) {
        if (model.views[vi].state.document_id == file->id)
          model.views[vi].state.cursor = off;
      }
    }
    {
      int n = snprintf(app->status, sizeof app->status,
                       "Imported %s from turbo.cabol.dev (bundle %.10s)",
                       file->path, hs->id);
      if (n > 0 && (size_t)n < sizeof app->status)
        app->status_set_ms = timui_now_ms();
    }
  }
  options.bounds = bounds;
  options.max_model_bytes = 4u * 1024u * 1024u;
  options.max_proposal_bytes = 16u * 1024u * 1024u;
  options.max_pending_bytes = 2u * 1024u * 1024u;
  options.max_effect_bytes = 16u * 1024u * 1024u;
  memset(&config, 0, sizeof config);
  config.style = app->style;
  config.keymap = app->args.emacs_keys ? TIMUI_BORLAND_KEYMAP_EMACS
                                       : TIMUI_BORLAND_KEYMAP_BORLAND;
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

/* Check mode (TURBO_UI_ADAPTATIONS §3): family languages (.uplc output)
 * only. Unchecked appends exactly one --unchecked=<nine classes> token
 * after the language flags tokens; Checked leaves argv unchanged. */
static const char sample_unchecked_token_[] =
    "--unchecked=ledger-context,fault-guards,purpose,payload-shape,"
    "purpose-tag,scriptinfo-payload,txinfo-arity,txoutref-walk,field-kinds";

/* Returns cflags unchanged, or eff holding cflags + the unchecked token.
 * Returns NULL only when the combined flags do not fit eff (bounds-checked
 * snprintf; callers refuse with "Flags too long"). No shell is involved:
 * turbo_c_job_start_verb_ tokenises the result. */
static inline const char *
sample_effective_flags_(const SampleApp *app, const SampleLanguageProfile *lang,
                        const char *cflags, char *eff, size_t cap) {
  int n;
  if (!eff || !cap)
    return NULL;
  if (!app || app->check_mode != SAMPLE_CHECK_UNCHECKED ||
      !sample_is_family_lang_(lang))
    return cflags ? cflags : "";
  n = snprintf(eff, cap, "%s%s%s", cflags ? cflags : "",
               cflags && cflags[0] ? " " : "", sample_unchecked_token_);
  if (n < 0 || (size_t)n >= cap)
    return NULL;
  return eff;
}

/* Family Make (compile verb only) additionally passes --source-map so the
 * `<cli> compile` writes `<output>.map` for the UPLC Inspector (§10). Run
 * and cost keep sample_effective_flags_ unchanged. Returns NULL when the
 * combined flags do not fit eff. */
static inline const char *
sample_compile_flags_(const SampleApp *app, const SampleLanguageProfile *lang,
                      const char *cflags, char *eff, size_t cap) {
  const char *base;
  int n;
  if (!eff || !cap)
    return NULL;
  base = sample_effective_flags_(app, lang, cflags, eff, cap);
  if (!base || !sample_is_family_lang_(lang))
    return base;
  if (base == eff) {
    size_t used = strlen(eff);
    n = snprintf(eff + used, cap - used, " --source-map");
    if (n < 0 || (size_t)n >= cap - used)
      return NULL;
    return eff;
  }
  n = snprintf(eff, cap, "%s%s--source-map", cflags ? cflags : "",
               cflags && cflags[0] ? " " : "");
  if (n < 0 || (size_t)n >= cap)
    return NULL;
  return eff;
}

/* Parse `<cli> cost` stdout: flat_bytes=, cpu=, mem= via strtoull. Pure
 * parser (no app state): returns 1 only when all three values were found. */
static inline int sample_metrics_parse_(const char *text, size_t len,
                                        unsigned long *flat,
                                        unsigned long long *cpu,
                                        unsigned long long *mem) {
  static const char *const kKeys[3] = {"flat_bytes=", "cpu=", "mem="};
  unsigned long long values[3] = {0, 0, 0};
  char buf[TURBO_C_OUTPUT_BYTES + 1u];
  size_t n = len < TURBO_C_OUTPUT_BYTES ? len : TURBO_C_OUTPUT_BYTES;
  size_t i;
  if (!text || !flat || !cpu || !mem)
    return 0;
  memcpy(buf, text, n);
  buf[n] = '\0';
  for (i = 0; i < 3u; ++i) {
    const char *hit = strstr(buf, kKeys[i]);
    char *end = NULL;
    unsigned long long v;
    if (!hit)
      return 0;
    hit += strlen(kKeys[i]);
    if (!*hit)
      return 0;
    v = strtoull(hit, &end, 10);
    if (end == hit)
      return 0;
    values[i] = v;
  }
  *flat = (unsigned long)values[0];
  *cpu = values[1];
  *mem = values[2];
  return 1;
}

/* Effects and demo helpers use the public facade/model above; no editor input
 * math or per-event edit batches are assembled by the application. */
#include "borland_sample_effects.h"
#include "borland_sample_demo.h"

/* After a family Make exits 0, queue `<cli> cost [flags] FILE` into the
 * just-released compile job slot. Verb-without-output shape places FILE
 * before flags (`<cli> cost FILE [flags]`), matching the run verbs. */
static void sample_metrics_queue_(SampleApp *app) {
  const SampleLanguageProfile *lang;
  const char *effective;
  char eff[TURBO_C_PATH_BYTES];
  TurboCJobOptions options = {app->args.compile_timeout_ms, 80,
                              TURBO_C_OUTPUT_BYTES};
  if (!app->cost_path[0])
    return;
  lang = sample_app_language_(app, app->cost_path);
  if (!sample_is_family_lang_(lang))
    return;
  effective = sample_effective_flags_(app, lang, sample_lang_cflags_(lang), eff,
                                      sizeof eff);
  if (!effective) {
    sample_log_message_(app, "cost: flags too long");
    return;
  }
  if (turbo_c_job_start_verb_(&app->job, sample_lang_compiler_(lang), effective,
                              "cost", app->cost_path, NULL, options,
                              timui_now_ms()) == TURBO_C_OK) {
    app->metrics_pending = true;
    app->tool_len = 0;
    app->tool_text[0] = 0;
    app->tool_truncated = false;
  } else {
    sample_log_message_(app, "cost: could not start metrics job");
  }
}

static int sample_job_poll_(SampleApp *app) {
  size_t old = app->tool_len;
#ifndef TURBO_C_NO_HOST
  if (app->bridge_open && sample_bridge_poll_(&app->bridge) &&
      app->bridge.has_pending) {
    char msg[192];
    int n = snprintf(msg, sizeof msg,
                     "Open %s from turbo.cabol.dev? File > Import Handoff "
                     "twice confirms",
                     app->bridge.pending.file);
    app->handoff_confirm = 0;
    if (n > 0 && (size_t)n < sizeof msg)
      sample_message_(app, msg, false);
  }
#endif
  sample_ed_poll_(app);
  sample_lsp_poll_(app);
  sample_dbg_poll_(app);
  sample_uplc_poll_(app);
  sample_expire_status_(app, timui_now_ms());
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
    bool was_cost = app->metrics_pending;
    bool was_chain = app->chain_job_kind != 0;
    if (was_chain) {
      /* Tool-host Chain result: structured key=value lines update the
       * native dialog state (app->chain); the status line also lands in
       * Turbo's Messages dock. Legacy plain-text first line still works. */
      SampleChainResult res;
      char line[256];
      size_t li = 0;
      bool failed =
          app->job.outcome != TURBO_C_JOB_EXITED || app->job.exit_code;
      sample_chain_result_init_(&res);
      (void)sample_chain_parse_result_(app->tool_text, app->tool_len, &res);
      if (res.wallet_count > 0) {
        size_t wi;
        app->chain.wallet_count = res.wallet_count;
        for (wi = 0; wi < (size_t)res.wallet_count; ++wi) {
          (void)sample_copy_str_(app->chain.w_id[wi],
                                 sizeof app->chain.w_id[wi], res.w_id[wi]);
          (void)sample_copy_str_(app->chain.w_name[wi],
                                 sizeof app->chain.w_name[wi], res.w_name[wi]);
          (void)sample_copy_str_(app->chain.w_ver[wi],
                                 sizeof app->chain.w_ver[wi], res.w_ver[wi]);
        }
        if (app->chain.wallet_sel >= app->chain.wallet_count)
          app->chain.wallet_sel = 0;
      }
      if (res.connected >= 0)
        app->chain.wallet_connected = res.connected != 0;
      if (res.wallet_name[0])
        (void)sample_copy_str_(app->chain.wallet_name,
                               sizeof app->chain.wallet_name, res.wallet_name);
      if (res.wallet_id[0])
        (void)sample_copy_str_(app->chain.wallet_id,
                               sizeof app->chain.wallet_id, res.wallet_id);
      if (res.wallet_addr[0])
        (void)sample_copy_str_(app->chain.wallet_addr,
                               sizeof app->chain.wallet_addr, res.wallet_addr);
      if (res.wallet_balance[0])
        (void)sample_copy_str_(app->chain.wallet_balance,
                               sizeof app->chain.wallet_balance,
                               res.wallet_balance);
      if (res.wallet_utxos[0])
        (void)sample_copy_str_(app->chain.wallet_utxos,
                               sizeof app->chain.wallet_utxos,
                               res.wallet_utxos);
      if (res.network_id[0])
        (void)sample_copy_str_(app->chain.wallet_network_id,
                               sizeof app->chain.wallet_network_id,
                               res.network_id);
      if (res.collateral[0])
        (void)sample_copy_str_(app->chain.collateral,
                               sizeof app->chain.collateral, res.collateral);
      if (res.script_hash[0])
        (void)sample_copy_str_(app->chain.script_hash,
                               sizeof app->chain.script_hash, res.script_hash);
      if (res.script_addr[0])
        (void)sample_copy_str_(app->chain.script_addr,
                               sizeof app->chain.script_addr, res.script_addr);
      if (res.has_flat)
        app->chain.flat_bytes = res.flat_bytes;
      if (res.contract_file[0])
        (void)sample_copy_str_(app->chain.contract_file,
                               sizeof app->chain.contract_file,
                               res.contract_file);
      if (res.contract_lang[0])
        (void)sample_copy_str_(app->chain.contract_lang,
                               sizeof app->chain.contract_lang,
                               res.contract_lang);
      if (res.tx_hash[0])
        (void)sample_copy_str_(app->chain.deployed_tx,
                               sizeof app->chain.deployed_tx, res.tx_hash);
      if (res.utxo[0]) {
        (void)sample_copy_str_(app->chain.deployed_utxo,
                               sizeof app->chain.deployed_utxo, res.utxo);
        sample_chain_set_field_(app, SAMPLE_CHAIN_F_UTXO, res.utxo);
      }
      if (res.lovelace[0]) {
        (void)sample_copy_str_(app->chain.deployed_lovelace,
                               sizeof app->chain.deployed_lovelace,
                               res.lovelace);
        sample_chain_set_field_(app, SAMPLE_CHAIN_F_LOVELACE, res.lovelace);
      }
      if (res.ref_utxo[0]) {
        (void)sample_copy_str_(app->chain.deployed_ref,
                               sizeof app->chain.deployed_ref, res.ref_utxo);
        sample_chain_set_field_(app, SAMPLE_CHAIN_F_REF_UTXO, res.ref_utxo);
      }
      if (res.has_cek) {
        app->chain.cek_cpu = res.cek_cpu;
        app->chain.cek_mem = res.cek_mem;
        app->chain.cek_valid = true;
        if (res.cek_verdict[0])
          (void)sample_copy_str_(app->chain.cek_verdict,
                                 sizeof app->chain.cek_verdict,
                                 res.cek_verdict);
        if (res.cek_trace[0])
          (void)sample_copy_str_(app->chain.cek_trace,
                                 sizeof app->chain.cek_trace, res.cek_trace);
      }
      if (res.raw_tx[0]) {
        (void)sample_copy_str_(app->chain.raw_tx, sizeof app->chain.raw_tx,
                               res.raw_tx);
        app->chain.raw_len = strlen(app->chain.raw_tx);
        app->chain.raw_cursor = app->chain.raw_len;
      }
      app->chain.busy = false;
      app->chain_job_kind = 0;
      failed = failed || res.error != 0;
      if (res.has_status && res.status[0]) {
        sample_chain_set_status_(app, res.status, failed);
        sample_msg_and_log_(app, res.status, failed);
      } else {
        while (app->tool_text[li] && app->tool_text[li] != '\n' &&
               li + 1u < sizeof line) {
          line[li] = app->tool_text[li];
          ++li;
        }
        line[li] = '\0';
        if (line[0]) {
          sample_chain_set_status_(app, line, failed);
          sample_msg_and_log_(app, line, failed);
        }
      }
      timui_request_redraw(app->ui);
    }
    if (was_cost) {
      unsigned long flat = 0;
      unsigned long long cpu = 0, mem = 0;
      int exit_code = app->job.term_signal ? 128 + app->job.term_signal
                                           : app->job.exit_code;
      if (app->job.outcome == TURBO_C_JOB_EXITED && !exit_code &&
          sample_metrics_parse_(app->tool_text, app->tool_len, &flat, &cpu,
                                &mem)) {
#ifdef TURBO_C_WEB_TOOL_HOST
        int keep_estimate = app->metrics.valid && app->metrics.estimate;
#endif
        app->metrics.flat_bytes = flat;
        app->metrics.cpu = cpu;
        app->metrics.mem = mem;
        app->metrics.valid = true;
        app->chain.flat_bytes = flat;
        app->metrics.estimate = false;
#ifdef TURBO_C_WEB_TOOL_HOST
        app->metrics.estimate = keep_estimate;
#endif
      } else {
        sample_log_message_(app, "cost: metrics unavailable");
      }
      app->metrics_pending = false;
    } else {
      app->compile_finished = true;
      app->compile_outcome = app->job.outcome;
      app->compile_exit = app->job.term_signal ? 128 + app->job.term_signal
                                               : app->job.exit_code;
      if (app->run_phase == SAMPLE_RUN_BUILDING) {
        if (app->compile_outcome == TURBO_C_JOB_EXITED && !app->compile_exit)
          app->run_phase = SAMPLE_RUN_READY;
        else {
          char message[128];
          const char *msg =
              app->compile_outcome == TURBO_C_JOB_CANCELLED
                  ? "Run build cancelled"
              : app->compile_outcome == TURBO_C_JOB_TIMED_OUT
                  ? "Run build timed out"
              : app->compile_outcome == TURBO_C_JOB_IO_FAILED
                  ? "Run build I/O failure"
                  : (snprintf(message, sizeof message, "Run build failed: %d",
                              app->compile_exit),
                     message);
          sample_msg_and_log_(app, msg,
                              app->compile_outcome != TURBO_C_JOB_CANCELLED);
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
    }
    if (turbo_c_job_release(&app->job) != TURBO_C_OK)
      return 0;
    timui_request_redraw(app->ui);
    if (!was_cost && !was_chain && !app->job_was_run &&
        app->compile_outcome == TURBO_C_JOB_EXITED && !app->compile_exit) {
      const SampleLanguageProfile *lang =
          sample_app_language_(app, app->cost_path);
      if (sample_is_family_lang_(lang))
        sample_uplc_view_load_(app, app->cost_path);
      sample_metrics_queue_(app);
    }
  }
  return sample_tool_sync_(app);
}
static int sample_command_help_(SampleApp *app, TimuiFrame *frame,
                                TimuiRect rect, TimuiStyle style) {
  uint64_t ids[8];
  size_t count = 0;
  bool has_toolchain = sample_app_profile_(app)->has_toolchain;
  ids[count++] = SAMPLE_HELP;
  if (!app->args.read_only)
    ids[count++] = TIMUI_BORLAND_COMMAND_SAVE;
  ids[count++] = SAMPLE_OPEN;
  ids[count++] = TIMUI_BORLAND_COMMAND_CLOSE;
  ids[count++] = TIMUI_BORLAND_COMMAND_NEXT_WINDOW;
  if (!app->args.read_only)
    ids[count++] = has_toolchain ? SAMPLE_COMPILE : TIMUI_BORLAND_COMMAND_ZOOM;
  ids[count++] = TIMUI_BORLAND_COMMAND_MENU;
  ids[count++] = SAMPLE_QUIT;
  TimuiTextSpan spans[32];
  TimuiTextBlockOptions options = {TIMUI_TEXT_WRAP_NONE, TIMUI_TEXT_ALIGN_START,
                                   1};
  int at = 0;
  size_t i;
#define SAMPLE_PUSH_SPAN(p, l)                                                 \
  (spans[at++] =                                                               \
       (TimuiTextSpan){{(p), (l)}, style, NULL, TIMUI_TEXT_SPAN_STYLE})
  if (app->args.read_only)
    SAMPLE_PUSH_SPAN("Read-only: ", 11);
  for (i = 0; i < count; ++i) {
    TimuiBorlandCommand command;
    if (timui_borland_workbench_editor_command(app->workbench, ids[i],
                                               &command) != TIMUI_BORLAND_OK)
      return 0;
    if (command.shortcut.len) {
      SAMPLE_PUSH_SPAN(command.shortcut.ptr, command.shortcut.len);
      SAMPLE_PUSH_SPAN(" ", 1);
    }
    SAMPLE_PUSH_SPAN(command.label.ptr, command.label.len);
    SAMPLE_PUSH_SPAN(" ", 1);
  }
#undef SAMPLE_PUSH_SPAN
  (void)timui_text_block(frame, rect, spans, at, options);
  return 1;
}
/* Right-slot status text for family languages (§2):
 * `Flat <N> B | CPU <M> | Mem <K> | [Checked]`, with `—` while metrics are
 * invalid and a `~` value prefix for estimates. Returns display-cell
 * length (0 when not a family language) and the check segment offset. */
static size_t sample_status_right_text_(const SampleApp *app, char *buf,
                                        size_t cap, size_t *check_off,
                                        size_t *check_len) {
  const char *check_text = app && app->check_mode == SAMPLE_CHECK_UNCHECKED
                               ? "[--unchecked]"
                               : "[Checked]";
  const char *tilde = "";
  size_t cells = 0, i;
  int n;
  if (!app || !buf || !cap || !sample_check_family_(app))
    return 0;
  if (app->metrics.valid) {
    tilde = app->metrics.estimate ? "~" : "";
    n = snprintf(buf, cap,
                 "Flat %s%lu B \342\224\202 CPU %s%llu \342\224\202 Mem "
                 "%s%llu \342\224\202 %s",
                 tilde, app->metrics.flat_bytes, tilde, app->metrics.cpu, tilde,
                 app->metrics.mem, check_text);
  } else {
    n = snprintf(buf, cap,
                 "Flat \342\200\224 \342\224\202 CPU \342\200\224 \342\224\202 "
                 "Mem \342\200\224 \342\224\202 %s",
                 check_text);
  }
  if (n < 0 || (size_t)n >= cap)
    return 0;
  for (i = 0; i < (size_t)n; ++i)
    if (((unsigned char)buf[i] & 0xc0u) != 0x80u)
      ++cells;
  if (check_off)
    *check_off = cells - strlen(check_text);
  if (check_len)
    *check_len = strlen(check_text);
  return cells;
}

static void sample_status_click_handle_(SampleApp *app, TimuiFrame *frame) {
  const TimuiRoutedEvent *events = NULL;
  size_t count = 0, i, right_len, check_off = 0, check_len = 0;
  char right[160];
  TimuiRect root;
  int status_y, check_x;
  if (!app || app->modal || !sample_check_family_(app))
    return;
  if (timui_frame_events(frame, &events, &count) != TIMUI_OK || !events ||
      !count)
    return;
  right_len = sample_status_right_text_(app, right, sizeof right, &check_off,
                                        &check_len);
  if (!right_len)
    return;
  root = timui_root(frame);
  if (root.w < 1 || root.h < 1)
    return;
  status_y = root.y + root.h - (app->run_supported || root.h < 4 ? 1 : 2);
  check_x = root.x + root.w - (int)right_len + (int)check_off;
  for (i = 0; i < count; ++i) {
    TimuiEvent ev;
    if (events[i].claimed)
      continue;
    ev = events[i].event;
    if (ev.kind == TIMUI_EVENT_MOUSE && ev.as.mouse.pressed &&
        !ev.as.mouse.motion && ev.as.mouse.button == 0 &&
        ev.as.mouse.y == status_y && ev.as.mouse.x >= check_x &&
        ev.as.mouse.x < check_x + (int)check_len) {
      (void)timui_frame_event_claim(frame, events[i].token);
      sample_check_set_(app, app->check_mode == SAMPLE_CHECK_UNCHECKED
                                 ? SAMPLE_CHECK_CHECKED
                                 : SAMPLE_CHECK_UNCHECKED);
      return;
    }
  }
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
    const TimuiBorlandWindowState *w =
        &model.windows[model.value.workspace.window_count - 1u];
    SampleFile *f = NULL;
    if (w->scope_id == 1 && w->id == model.value.workspace.active_window &&
        sample_active_editor_view_(app, &model, &f, NULL) && f && f->text &&
        timui_borland_text_dirty(f->text)) {
      int bx = w->rect.x + 2, by = w->rect.y + w->rect.h - 1;
      TimuiCell *existing =
          (by > 0 && by < buffer->h - 1 && bx > 0 &&
           bx + 2 < w->rect.x + w->rect.w && bx + 2 < buffer->w)
              ? timui_cells_get(buffer, bx, by)
              : NULL;
      if (existing &&
          (existing->codepoint == 0x2550u || existing->codepoint == '-'))
        timui_draw_text(
            buffer, bx, by,
            (TimuiStr){app->args.ascii ? "*" : "\342\230\274",
                       app->args.ascii ? 1u : 3u},
            (TimuiStyle){existing->fg, existing->bg, existing->attrs});
    }
    if (app->dock_left && app->dock_layout.left.pane.w > 4) {
      TimuiRect lp = app->dock_layout.left.pane;
      TimuiCell *hc = timui_cells_get(buffer, lp.x + 1, lp.y);
      if (hc && hc->codepoint == 'W') {
        if (lp.w >= 14) {
          int bx = lp.x + lp.w - (app->args.ascii ? 5 : 4);
          int bw = app->args.ascii ? 4 : 3, k;
          bool clear = true;
          for (k = lp.x + 10; clear && k < bx + bw; ++k) {
            TimuiCell *tc = timui_cells_get(buffer, k, lp.y);
            clear = tc && tc->codepoint == ' ' && tc->bg == hc->bg;
          }
          if (clear)
            sample_draw_dock_btn_(buffer, bx, lp.y, true, app->args.ascii,
                                  (TimuiStyle){hc->fg, hc->bg, hc->attrs});
        }
        for (i = 0; i < app->file_count && (int)i + 1 < lp.h; ++i) {
          int tx = lp.x + lp.w - 2, ty = lp.y + 1 + (int)i, rx;
          if (!app->files[i].text ||
              !timui_borland_text_dirty(app->files[i].text) ||
              tx <= lp.x + 1 + (int)strlen(app->files[i].title))
            continue;
          TimuiCell *c0 = timui_cells_get(buffer, lp.x, ty);
          TimuiCell *c = timui_cells_get(buffer, tx, ty);
          bool row_ok = c0 && c0->codepoint == ' ' && c &&
                        c->codepoint == ' ' && c->bg == c0->bg;
          for (rx = lp.x + 1; row_ok && rx <= tx; ++rx) {
            TimuiCell *rc = timui_cells_get(buffer, rx, ty);
            row_ok = rc && rc->bg == c0->bg && rc->codepoint < 0x2500u &&
                     rc->codepoint != '|' && rc->codepoint != '+';
          }
          if (row_ok)
            timui_draw_text(buffer, tx, ty, (TimuiStr){"*", 1},
                            (TimuiStyle){0xffff55u, c->bg, TIMUI_ATTR_BOLD});
        }
      }
    }
  }
  /* Modal card interior painting (Search, Help, About, Ed Config, Outline). */
  if (app->modal && model.value.workspace.window_count > 0 &&
      model.value.view_count > 0) {
    const TimuiBorlandWindowState *mw =
        &model.windows[model.value.workspace.window_count - 1u];
    const TimuiBorlandWorkbenchEditorView *mv =
        &model.views[model.value.view_count - 1u];
    sample_paint_search_modal_(app, buffer, mw, mv);
    sample_paint_help_and_about_(app, buffer, mw);
    sample_paint_ed_config_(app, buffer, mw);
    sample_paint_chain_config_(app, buffer, mw);
    sample_paint_outline_modal_(app, buffer, mw);
  }
  sample_paint_intelligence_overlay_(app, &model, buffer);
  sample_paint_console_(app, buffer);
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
    char diag_buf[512];
    bool diag_err = false;
    /* Family right slot (§2): left text clips to w - len - 1 so the two
     * never overlap. Empty for C profiles (footers byte-identical). */
    char right_text[160];
    size_t right_len = sample_status_right_text_(app, right_text,
                                                 sizeof right_text, NULL, NULL);
    TimuiRect left_rect = status;
    if (right_len && status.w > (int)right_len + 1)
      left_rect.w = status.w - (int)right_len - 1;
    if (!app->status[0] &&
        sample_cursor_line_diag_(app, diag_buf, sizeof diag_buf, &diag_err)) {
      if (strstr(diag_buf, "(fix available)") != NULL) {
        size_t dl = strlen(diag_buf);
        if (dl + 19u < sizeof diag_buf)
          memcpy(diag_buf + dl, " [Alt-. Quick Fix]", 19u);
      }
      size_t starts[4], lens[4];
      size_t max_w = left_rect.w > 2 ? (size_t)(left_rect.w - 1) : 1u;
      size_t nlines = sample_ed_wrap_lines_(diag_buf, strlen(diag_buf), max_w,
                                            starts, lens, 4);
      if (nlines == 0)
        nlines = 1;
      if ((int)nlines > status.y - root.y + 1)
        nlines = (size_t)(status.y - root.y + 1);
      TimuiRect drect = TIMUI_RECT(status.x, status.y - (int)nlines + 1,
                                   left_rect.w, (int)nlines);
      timui_draw_fill(buffer, drect, status_style.style);
      timui_push_clip(frame, drect);
      for (size_t r = 0; r < nlines; ++r)
        if (lens[r] > 0)
          timui_draw_text(buffer, drect.x + 1, drect.y + (int)r,
                          (TimuiStr){diag_buf + starts[r], lens[r]},
                          status_style.style);
      timui_pop_clip(frame);
    } else {
      timui_draw_fill(buffer, status, status_style.style);
      timui_push_clip(frame, status);
      timui_push_clip(frame, left_rect);
      if (app->status[0])
        timui_draw_text(buffer, status.x, status.y,
                        (TimuiStr){app->status, strlen(app->status)},
                        status_style.style);
      else
        help_ok =
            sample_command_help_(app, frame, left_rect, status_style.style);
      timui_pop_clip(frame);
      timui_pop_clip(frame);
    }
    if (right_len && status.w > (int)right_len) {
      int rx = status.x + status.w - (int)right_len;
      size_t text_len = strlen(right_text);
      if (app->check_mode == SAMPLE_CHECK_UNCHECKED) {
        size_t check_len = strlen("[--unchecked]");
        timui_draw_text(buffer, rx, status.y,
                        (TimuiStr){right_text, text_len - check_len},
                        status_style.style);
        timui_draw_text(
            buffer, rx + (int)(right_len - check_len), status.y,
            (TimuiStr){right_text + text_len - check_len, check_len},
            (TimuiStyle){0xffffffu, 0xaa0000u, status_style.style.attrs});
      } else {
        timui_draw_text(buffer, rx, status.y, (TimuiStr){right_text, text_len},
                        status_style.style);
      }
    }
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
  app->frame_paint_ok = false;
  app->frame_snapshot_ok = true;
  app->frame_end_result = TIMUI_ERR_INVALID_ARGUMENT;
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
        sample_console_handle_(app, frame);
        sample_status_click_handle_(app, frame);
        sample_ed_input_handle_(app, frame);
        sample_complete_handle_(app, frame);
      } else if (app->about_visible || app->outline.visible)
        sample_card_modal_handle_(
            app, frame, app->outline.visible ? app->outline.count : 0u,
            app->outline.visible ? &app->outline.selected : NULL);
      else if (app->chain.dialog_visible)
        sample_chain_config_handle_(app, frame);
      else if (app->ed.config_visible)
        sample_ed_config_handle_(app, frame);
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
    if ((app->console.visible && !app->modal) ||
        (app->ed.input_focused && app->dock_right && !app->modal) ||
        (app->modal && (app->ed.config_visible || app->chain.dialog_visible ||
                        app->outline.visible)))
      (void)timui_frame_cursor(frame, 0u, 0u, 0, 0, false);
  }
  app->frame_paint_ok = ok != 0;
  if (ok && app->pre_end_capture &&
      !app->pre_end_capture(app, frame, app->pre_end_capture_userdata)) {
    app->frame_snapshot_ok = false;
    ok = 0;
  }
  ended = timui_end_result(frame);
  app->frame_end_result = ended;
  if (ended != TIMUI_OK && ended != TIMUI_ERR_WOULD_BLOCK)
    ok = 0;
  timui_borland_workbench_proposal_release(&proposal);
  sample_expire_status_(app, now_ms);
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
static inline void sample_clamp_wait_ms_(int *ms, uint64_t now,
                                         uint64_t deadline) {
  if (deadline <= now)
    *ms = 0;
  else if (deadline - now < (uint64_t)*ms)
    *ms = (int)(deadline - now);
}
static void sample_wait_(SampleApp *app) {
  struct pollfd fds[5];
  int count = 0, milliseconds = 16;
  uint64_t now = timui_now_ms();
  TimuiInputStatus input;
  TimuiBorlandWorkbenchWakeup wakeup;
  TurboCJob *const jobs[4] = {&app->job, &app->ed.job, &app->lsp_job,
                              &app->dbg.job};
  if (app->retry || app->paste_receipt.paste_id) {
    (void)poll(NULL, 0, 16);
    return;
  }
  if (timui_input_status(app->ui, &input) == TIMUI_OK && input.queued)
    milliseconds = 0;
  if (app->workbench &&
      timui_borland_workbench_wakeup(app->workbench, &wakeup) ==
          TIMUI_BORLAND_OK &&
      wakeup.pending)
    sample_clamp_wait_ms_(&milliseconds, now, wakeup.deadline_ms);
  for (size_t j = 0; j < 4u; ++j) {
    if (jobs[j]->state != TURBO_C_JOB_IDLE) {
      sample_clamp_wait_ms_(&milliseconds, now, turbo_c_job_deadline(jobs[j]));
      if (jobs[j]->pipe_fd >= 0)
        fds[count++] = (struct pollfd){jobs[j]->pipe_fd, POLLIN, 0};
    }
  }
  fds[count++] = (struct pollfd){
      app->input_pipe[0] >= 0 ? app->input_pipe[0] : STDIN_FILENO, POLLIN, 0};
  (void)poll(fds, (nfds_t)count, milliseconds);
}
static void sample_cleanup_(SampleApp *app) {
  size_t i;
#ifndef TURBO_C_NO_HOST
  static const char *const cancel_msgs[4] = {
      "Cancelling compiler; waiting for process-group reap",
      "Cancelling Ed; waiting for process-group reap",
      "Cancelling LSP; waiting for process-group reap",
      "Cancelling debugger; waiting for process-group reap"};
  TurboCJob *const jobs[4] = {&app->job, &app->ed.job, &app->lsp_job,
                              &app->dbg.job};
  size_t j;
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
#endif
#ifndef TURBO_C_NO_HOST
  if (app->bridge_open)
    sample_bridge_close_(&app->bridge);
  app->bridge_open = 0;
#endif
  sample_run_cleanup_(app);
#ifndef TURBO_C_NO_HOST
  if (app->run_supported)
    (void)write(STDOUT_FILENO, "\x1b[?1039l\x1b[?1036l", 16);
#endif
  if (app->ui) {
    TimuiOutputStatus status;
    TimuiResult closed = timui_close_result(app->ui, timui_now_ms() + 1000);
    if (closed != TIMUI_OK || timui_close_release(&app->ui) != TIMUI_OK) {
      (void)timui_close_abandon(&app->ui, timui_now_ms(), &status);
      app->failed = true;
      (void)sample_copy_str_(app->error, sizeof app->error,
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
  sample_uplc_view_clear_(app);
  timui_borland_text_snapshot_release(&app->demo.baseline);
#ifdef TURBO_C_NO_HOST
  /* No child or host descriptor can exist in this build. Cleanup is bounded
   * even if a caller corrupted private job bookkeeping. */
  app->job = TURBO_C_JOB_INIT;
  app->ed.job = TURBO_C_JOB_INIT;
  app->lsp_job = TURBO_C_JOB_INIT;
  app->dbg.job = TURBO_C_JOB_INIT;
  app->run = TURBO_C_RUN_INIT;
#endif
  if (app->scratch_initialized || app->scratch.data)
    timui_borland_scratch_free(&app->scratch);
#ifndef TURBO_C_NO_HOST
  if (app->input_pipe[0] >= 0)
    (void)close(app->input_pipe[0]);
  if (app->input_pipe[1] >= 0)
    (void)close(app->input_pipe[1]);
#endif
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
  const SampleLanguageProfile *lang_override = NULL;
  const SampleWorkbenchProfile *active_prof;
  char handoff_path_buf[96], handoff_lang_buf[32];
  SampleHandoff handoff_meta;
  int have_handoff = 0;
  memset(&handoff_meta, 0, sizeof handoff_meta);
  if (!profile)
    profile = &sample_profile_editor_;
  if (borland_sample_parse_args(argc, (const char *const *)argv,
                                profile->default_filename,
                                &args) != TURBO_C_OK) {
    fprintf(stderr, "Invalid arguments; use --help\n");
    return 1;
  }
  if (args.import_path && !strncmp(args.import_path, "https://", 8)) {
    char id10[16], cmd[TURBO_C_PATH_BYTES];
    if (sample_handoff_is_bundle_url_(args.import_path, id10, sizeof id10) &&
        sample_handoff_https_command_(args.import_path, cmd, sizeof cmd)) {
      printf("%s\n", cmd);
      return 2;
    }
    fprintf(stderr, "turbo: unsupported bundle URL; use "
                    "https://turbo.cabol.dev/b/<id10>\n");
    return 2;
  }
  if (args.open_url) {
    SampleOpenUrl url;
    char *source = NULL;
    size_t slen = 0;
    int resolved = 0;
    if (!sample_handoff_parse_open_url_(args.open_url, &url)) {
      fprintf(stderr, "turbo: invalid turbo://open URL\n");
      return 2;
    }
#ifndef TURBO_C_NO_HOST
    if (args.bridge) {
      static SampleBridge temp_bridge;
      if (sample_bridge_open_(&temp_bridge, SAMPLE_BRIDGE_PORT)) {
        (void)sample_bridge_poll_(&temp_bridge);
        if (temp_bridge.has_pending &&
            !strncmp(temp_bridge.pending.id, url.bundle, strlen(url.bundle))) {
          source = (char *)malloc(SAMPLE_HANDOFF_MAX_SOURCE + 1u);
          if (source &&
              sample_bridge_take_pending_(&temp_bridge, &handoff_meta, source,
                                          SAMPLE_HANDOFF_MAX_SOURCE + 1u,
                                          &slen) &&
              sample_handoff_write_source_(&handoff_meta, source, slen, 0,
                                           handoff_path_buf,
                                           sizeof handoff_path_buf))
            resolved = 1;
        }
        sample_bridge_close_(&temp_bridge);
      }
    }
#endif
    if (!resolved) {
      char found[TURBO_C_PATH_BYTES + 1u];
      if (!sample_handoff_find_download_(NULL, &url, found, sizeof found)) {
        fprintf(stderr,
                "turbo: no bundle %s found; start turbo --bridge and send "
                "it, or download it to ~/Downloads\n",
                url.bundle);
        free(source);
        return 2;
      }
      if (!sample_handoff_confirm_(url.file, stdin, stdout)) {
        printf("turbo: open-url cancelled\n");
        free(source);
        return 2;
      }
      free(source);
      source = (char *)malloc(SAMPLE_HANDOFF_MAX_SOURCE + 1u);
      if (!source || !sample_handoff_import_file_(
                         found, 0, &handoff_meta, handoff_path_buf,
                         sizeof handoff_path_buf, source,
                         SAMPLE_HANDOFF_MAX_SOURCE + 1u, &slen)) {
        fprintf(stderr, "turbo: import failed: %s\n", found);
        free(source);
        return 1;
      }
      resolved = 1;
    }
    free(source);
    if (url.has_cursor) {
      handoff_meta.cursor_line = url.line;
      handoff_meta.cursor_col = url.col;
      handoff_meta.has_cursor = 1;
    }
    if (url.breakpoint_count) {
      size_t bi, n = url.breakpoint_count < 16u ? url.breakpoint_count : 16u;
      for (bi = 0; bi < n; ++bi)
        handoff_meta.breakpoints[bi] = url.breakpoints[bi];
      handoff_meta.breakpoint_count = n;
    }
    if (url.has_mode) {
      handoff_meta.check_mode = url.mode;
      handoff_meta.has_check_mode = 1;
    }
    if (!handoff_meta.id[0])
      (void)sample_handoff_copy_str_(handoff_meta.id, sizeof handoff_meta.id,
                                     url.bundle);
    (void)sample_handoff_copy_str_(handoff_lang_buf, sizeof handoff_lang_buf,
                                   url.lang);
    have_handoff = 1;
    (void)resolved;
  } else if (args.import_path) {
    char *source = (char *)malloc(SAMPLE_HANDOFF_MAX_SOURCE + 1u);
    size_t slen = 0;
    if (!source || !sample_handoff_import_file_(
                       args.import_path, args.force, &handoff_meta,
                       handoff_path_buf, sizeof handoff_path_buf, source,
                       SAMPLE_HANDOFF_MAX_SOURCE + 1u, &slen)) {
      fprintf(stderr, "turbo: import failed: %s\n", args.import_path);
      free(source);
      return 1;
    }
    free(source);
    have_handoff = 1;
  }
  if (have_handoff) {
    args.path = handoff_path_buf;
    if (!args.lang && handoff_meta.lang[0] &&
        sample_handoff_copy_str_(handoff_lang_buf, sizeof handoff_lang_buf,
                                 handoff_meta.lang))
      args.lang = handoff_lang_buf;
    if (handoff_meta.has_check_mode) {
      args.check_mode = handoff_meta.check_mode;
      args.check_mode_set = 1;
    }
  }
  lang_name = args.lang ? args.lang : getenv("TIMUI_LANG");
  if (lang_name && lang_name[0])
    lang_override = sample_language_by_name_(lang_name);
  active_prof = sample_workbench_profile_for_lang_(profile, lang_override);
  if (args.path == profile->default_filename)
    args.path = active_prof->default_filename;
  if (args.help) {
    const SampleLanguageProfile *dl = active_prof->default_language
                                          ? active_prof->default_language
                                          : &sample_language_c11_;
    printf("%s [PATH] [--ascii] [--read-only] [--frames N]\n"
           "  --keys borland|emacs selects editing keys (default borland).\n"
           "  --lang c|haskell|scheme|prolog|cabol|pascard|adabasic|cardalog|"
           "karda|uplc|cardaql|spada|forthano|lamada|linada|adatalk|objuplc "
           "selects language syntax and tools.\n"
           "  --demo PATH edits, undoes, saves, reopens and closes the "
           "selected file.\n"
           "  --frames N captures bounded interactive frames without scripted "
           "edits.\n"
           "  --read-only disables file edits, Save and Compile; app dialogs "
           "remain editable.\n"
           "  --compile-timeout-ms N  --cancel-compile (Turbo demo only)\n"
           "  --checked|--unchecked selects CABOL-family check mode.\n"
           "  --import=SRC imports a .turbo.zip/-bundle.zip/.turbo.json "
           "bundle into the cwd (--force overwrites).\n"
           "  --open-url URL handles turbo://open?... intent.\n"
           "  --bridge serves the loopback handoff bridge on "
           "127.0.0.1:47101.\n"
           "  Turbo: %s (default %s) and %s are literal argv, without "
           "shell evaluation.\n"
           "  Ed: TIMUI_ED_MODEL (default opencode/deepseek-v4.1-flash-free), "
           "Alt-A "
           "Ask Ed...\n",
           active_prof->prog_name, dl->compiler_env, dl->compiler_bin,
           dl->cflags_env);
    return 0;
  }
  app = (SampleApp *)calloc(1, sizeof *app);
  if (!app)
    return 1;
  app->args = args;
  app->lang_override = lang_override;
  app->profile = active_prof;
  app->check_mode =
      args.check_mode ? SAMPLE_CHECK_UNCHECKED : SAMPLE_CHECK_CHECKED;
  if (!args.check_mode_set)
    sample_check_mode_load_(app);
  if (have_handoff) {
    app->handoff_start = handoff_meta;
    app->handoff_started = 1;
  }
#ifndef TURBO_C_NO_HOST
  if (args.bridge) {
    if (sample_bridge_open_(&app->bridge, SAMPLE_BRIDGE_PORT))
      app->bridge_open = 1;
    else
      fprintf(stderr, "turbo: --bridge could not bind 127.0.0.1:%d\n",
              SAMPLE_BRIDGE_PORT);
  }
#endif
  app->turbo = app->profile->has_toolchain;
  app->job = TURBO_C_JOB_INIT;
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
   * stays open, so no EOF or shell input can masquerade as keys. */
  if ((args.demo || (args.frames && !isatty(STDIN_FILENO))) &&
      (pipe(app->input_pipe) < 0 ||
       fcntl(app->input_pipe[0], F_SETFD, FD_CLOEXEC) < 0 ||
       fcntl(app->input_pipe[1], F_SETFD, FD_CLOEXEC) < 0)) {
    app->failed = true;
    goto finish;
  }
  config.title = app->profile->title;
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
  if (timui_borland_context_init(&app->context, NULL) != TIMUI_BORLAND_OK) {
    app->failed = true;
    goto finish;
  }
  app->context_initialized = true;
  if (timui_borland_scratch_init(&app->scratch, &app->context, 128u * 1024u) !=
      TIMUI_BORLAND_OK) {
    app->failed = true;
    goto finish;
  }
  app->scratch_initialized = true;
  if (!sample_ui_open_(app, &config, &output)) {
    app->failed = true;
    goto finish;
  }
  while (!app->done && !sample_stop) {
    TimuiFrame *frame = NULL;
    TimuiOutputStatus status;
    TimuiResult progress, begun, resized;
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
    if (app->profile->has_toolchain && app->compile_finished) {
      if (app->compile_outcome != TURBO_C_JOB_EXITED)
        printf("compile=%s\n",
               app->compile_outcome == TURBO_C_JOB_CANCELLED   ? "cancelled"
               : app->compile_outcome == TURBO_C_JOB_TIMED_OUT ? "timeout"
                                                               : "io-failure");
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
