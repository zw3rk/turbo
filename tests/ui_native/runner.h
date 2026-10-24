/* Bounded SampleApp test seam; legacy calls retain real UI clocks.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#ifndef TIMUI_TEST_UI_NATIVE_RUNNER_H
#define TIMUI_TEST_UI_NATIVE_RUNNER_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct UiNativeRunner UiNativeRunner;
typedef enum {
  UI_NATIVE_COMPLETED,
  UI_NATIVE_REFUSED,
  UI_NATIVE_PENDING,
  UI_NATIVE_EXHAUSTED,
  UI_NATIVE_INVALID,
  UI_NATIVE_UNSUPPORTED,
  UI_NATIVE_ERROR
} UiNativeStatus;
typedef struct {
  uint32_t version;
  size_t max_actions, max_input_bytes, max_action_bytes, max_primary_bytes;
  size_t max_snapshot_bytes, max_output_bytes, max_frames, max_live_bytes;
  int columns, rows;
  bool emacs, read_only;
} UiNativeOptions;
#define UI_NATIVE_OPTIONS_INIT                                                 \
  ((UiNativeOptions){1, 128, 65536, 16384, 65536, 4u * 1024u * 1024u,          \
                     1024u * 1024u, 512, 32u * 1024u * 1024u, 80, 24, false,   \
                     false})
typedef enum {
  UI_NATIVE_INPUT,
  UI_NATIVE_DRAIN,
  UI_NATIVE_RESIZE,
  UI_NATIVE_RUN
} UiNativeActionKind;
typedef struct {
  uint32_t version;
  UiNativeActionKind kind;
  const void *bytes;
  size_t length, frames;
  int columns, rows;
} UiNativeAction;
typedef struct {
  uint64_t id, generation, revision, state_id;
  unsigned char *bytes;
  size_t length, history_bytes;
  bool can_undo, can_redo, dirty;
} UiNativeDocument;
typedef struct {
  uint64_t id, generation, document_id, document_generation, revision;
  size_t cursor, anchor, scroll_x, scroll_y;
  bool overwrite;
} UiNativeView;
typedef struct {
  int x, y, width, height;
} UiNativeRect;
typedef struct {
  uint64_t id, generation, view_id, view_generation, scope_id, focus;
  UiNativeRect rect, restore_rect;
  bool maximized;
} UiNativeWindow;
typedef struct {
  size_t unwritten_input, retained_output;
  bool pipe_readable, input_queued, maintenance, physical_output, redraw;
  bool paste_active, paste_draining, proposal, paste_receipt, retry;
  bool search_request, search_ack, barrier, capture, wakeup;
  uint64_t maintenance_delay_ms, wakeup_deadline_ms;
} UiNativeDebt;
typedef struct {
  uint32_t version;
  UiNativeStatus status;
  UiNativeDocument documents[9];
  size_t document_count;
  UiNativeView views[17];
  UiNativeWindow windows[17];
  size_t view_count, window_count;
  uint64_t model_epoch, workspace_epoch, active_window, focus;
  int capture_kind, barrier_status, columns, rows;
  bool modal, help, done, failed, run_supported;
  bool menu_state_available, intended_frame_available,
      frontend_refusal_available;
  unsigned char *clipboard, *output;
  size_t clipboard_length, output_length;
  size_t accepted_actions, accepted_input_bytes, frames;
  UiNativeDebt debt;
  char status_text[256], refusal_text[256];
} UiNativeObservation;
typedef struct {
  size_t allocator_blocks, allocator_bytes, open_fds;
  bool app_clean, fixture_removed;
} UiNativeCleanup;

/* Fresh owned fixture, nonblocking input/output pipes, production routing.
 * Compile/Run/Open-accept/Reopen are disabled by the public enabled callback;
 * Save can touch only the owned primary fixture. TIMUI_TRACE must be unset.
 * Primary content is bounded by a public startup buffer/model configuration.
 * Stock modal buffers retain their 4096-byte sample cap;
 * resident/snapshot/input budgets also apply. The resident cap covers core and
 * companion allocations.
 */
UiNativeRunner *ui_native_create(const UiNativeOptions *options,
                                 const void *initial, size_t length);
/* Optional caller-owned directory, at most 1024 prefix bytes. The directory
 * must already exist and remains caller-owned. Only the created fixture is
 * removed by destroy; the original create API retains its /tmp default. */
UiNativeRunner *ui_native_create_in_directory(const UiNativeOptions *options,
                                              const void *initial,
                                              size_t length,
                                              const char *directory);
/* Opt-in private UI clock, initialized before the first frame. Zero is valid.
 * Its owner stays alive through TimUI release; output/open/close/cleanup use
 * real monotonic time. Existing options/actions and wire v1 are unchanged. */
UiNativeRunner *ui_native_create_clocked(const UiNativeOptions *options,
                                         const void *initial, size_t length,
                                         uint64_t initial_now_ms);
/* False for legacy real-clock runners or invalid arguments; leaves the output
 * untouched on failure. No clock value is reserved as a sentinel. */
bool ui_native_clock_get(const UiNativeRunner *runner, uint64_t *now_ms);
/* Input spans have explicit lengths, including NUL. Unwritten accepted bytes
 * are copied/owned until drained. Invalid, unsupported and over-budget
 * preflight requests are rejected before writing input or changing model state.
 * Runtime output exhaustion can stop an already accepted action; its accepted
 * action/input counters and outstanding debts distinguish this case.
 * Completion means routing/debt completion, not acceptance of an intended edit.
 * Private frontend semantic refusal is unavailable; app refusal is copied.
 * Completion is not byte silence or a sleep. Capture,
 * open paste/search and maintenance remain explicit pending observations.
 * Legacy runners keep real parser/SampleApp clocks. Opted-in clocked runners
 * keep their current logical time throughout this action's bounded drain.
 * Quit keeps done=true and any unread input debt; later actions are
 * unsupported. Frame refusal keeps the stock failed=true/done=false flags;
 * later actions return ERROR. Neither terminal state routes more edits. Destroy
 * owns cleanup.
 */
UiNativeStatus ui_native_apply(UiNativeRunner *runner,
                               const UiNativeAction *action);
/* Clocked runners only. Equal time is valid; backward time returns INVALID
 * before status, input, resize, clock or counters change. Other preflight
 * refusals do not advance time. Accepted frames share this one logical value.
 * OS read boundaries and process chronology remain outside this clock. */
UiNativeStatus ui_native_apply_at(UiNativeRunner *runner,
                                  const UiNativeAction *action,
                                  uint64_t now_ms);
/* Deep copies survive future actions and runner destruction. Private frontend
 * menu depth/selection and intended frame cells are explicitly unavailable.
 * Output is captured bytes, not terminal acknowledgement; pipe/backlog debt is
 * independent. The output budget caps captured bytes and retained transfers;
 * a kernel pipe may retain additional bytes at exhaustion, exposed as debt.
 */
UiNativeObservation *ui_native_observe(UiNativeRunner *runner);
void ui_native_observation_destroy(UiNativeObservation **observation);
UiNativeCleanup ui_native_destroy(UiNativeRunner **runner);
bool ui_native_cleanup_ok(const UiNativeCleanup *cleanup);
#endif
