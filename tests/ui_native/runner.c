/* Bounded public pipe/configuration adapter for the real SampleApp.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE
#define _DEFAULT_SOURCE
#include "runner.h"
struct Timui;
static uint64_t native_input_now_(const struct Timui *ui);
#define TIMUI_INPUT_NOW_MS_(ui) native_input_now_(ui)
#define TIMUI_IMPLEMENTATION
#include "timui.h"
#undef TIMUI_INPUT_NOW_MS_
#define TIMUI_BORLAND_IMPLEMENTATION
#include "timui_borland.h"
#include "../../borland_sample.h"
#include "../sample_shared_view_fixture.h"

typedef union {
  max_align_t alignment;
  size_t size;
} NativeAllocation;
typedef struct {
  size_t bytes, blocks, maximum;
} NativeAllocator;
struct UiNativeRunner {
  UiNativeOptions options;
  SampleApp *app;
  NativeAllocator allocator;
  int output_pipe[2];
  char path[1024 + sizeof "/timui-ui-native-XXXXXX"];
  unsigned char *input, *output;
  size_t input_length, input_offset, output_length;
  size_t actions, input_bytes, frames;
  UiNativeStatus status;
  uint64_t now_ms;
  bool output_exhausted, fixture_owned, clocked;
};

static uint64_t native_input_now_(const Timui *ui) {
  const UiNativeRunner *runner = timui_userdata(ui);
  return runner && runner->clocked ? runner->now_ms : timui_now_ms();
}
static void *native_alloc_(void *context, size_t size) {
  NativeAllocator *ledger = context;
  NativeAllocation *allocation;
  size_t charge;
  if (size > SIZE_MAX - sizeof *allocation)
    return NULL;
  charge = size + sizeof *allocation;
  if (charge > ledger->maximum - ledger->bytes)
    return NULL;
  allocation = malloc(charge);
  if (!allocation)
    return NULL;
  allocation->size = charge;
  ledger->bytes += charge;
  ++ledger->blocks;
  return allocation + 1;
}
static void native_free_(void *context, void *pointer, size_t size) {
  NativeAllocator *ledger = context;
  NativeAllocation *allocation;
  (void)size;
  if (!pointer)
    return;
  allocation = (NativeAllocation *)pointer - 1;
  ledger->bytes -= allocation->size;
  --ledger->blocks;
  free(allocation);
}
static void *native_realloc_(void *context, void *pointer, size_t old_size,
                             size_t new_size) {
  NativeAllocator *ledger = context;
  NativeAllocation *allocation, *changed;
  size_t charge, old_charge;
  (void)old_size;
  if (!pointer)
    return native_alloc_(context, new_size);
  if (!new_size) {
    native_free_(context, pointer, old_size);
    return NULL;
  }
  if (new_size > SIZE_MAX - sizeof *allocation)
    return NULL;
  allocation = (NativeAllocation *)pointer - 1;
  old_charge = allocation->size;
  charge = new_size + sizeof *allocation;
  if (charge > ledger->maximum - (ledger->bytes - old_charge))
    return NULL;
  changed = realloc(allocation, charge);
  if (!changed)
    return NULL;
  changed->size = charge;
  ledger->bytes = ledger->bytes - old_charge + charge;
  return changed + 1;
}
static bool native_nonblocking_(int fd) {
  int flags = fcntl(fd, F_GETFL);
  return flags >= 0 && fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
}
static bool native_readable_(int fd) {
  struct pollfd pending = {fd, POLLIN, 0};
  return fd >= 0 && poll(&pending, 1, 0) > 0 && (pending.revents & POLLIN) != 0;
}
/* A bounded capture does not promise a bounded total kernel write count. At
 * exhaustion, unread pipe bytes and library-retained bytes remain debts. */
static bool native_output_(UiNativeRunner *runner, bool discard) {
  unsigned char ignored[4096];
  for (size_t round = 0; round < 32; ++round) {
    size_t available =
        discard ? sizeof ignored
                : runner->options.max_output_bytes - runner->output_length;
    unsigned char *target =
        discard ? ignored : runner->output + runner->output_length;
    ssize_t count;
    if (!available) {
      runner->output_exhausted = native_readable_(runner->output_pipe[0]);
      return !runner->output_exhausted;
    }
    count = read(runner->output_pipe[0], target, available);
    if (count > 0) {
      if (!discard)
        runner->output_length += (size_t)count;
      continue;
    }
    if (count < 0 && errno == EINTR)
      continue;
    return count == 0 ||
           (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK));
  }
  return true;
}
static bool native_output_progress_(UiNativeRunner *runner, bool discard) {
  TimuiResult result;
  if (!native_output_(runner, discard))
    return false;
  result = timui_output_progress(runner->app->ui, timui_now_ms(), NULL);
  return (result == TIMUI_OK || result == TIMUI_ERR_WOULD_BLOCK) &&
         native_output_(runner, discard);
}
static bool native_enabled_(void *context,
                            const TimuiBorlandWorkbenchEnabledContext *input) {
  SampleApp *app = context;
  if (input->command_id == SAMPLE_COMPILE || input->command_id == SAMPLE_RUN ||
      input->command_id == SAMPLE_REOPEN ||
      (input->command_id == SAMPLE_OPEN_ACCEPT && !app->search.request))
    return false;
  return sample_enabled_(context, input);
}
static bool native_primary_(UiNativeRunner *runner, const void *bytes,
                            size_t length) {
  SampleApp *app = runner->app;
  SampleModel model;
  TimuiBorlandTextBuffer *limited = NULL, *old;
  TimuiBorlandTextSnapshot source;
  TimuiBorlandTextOptions options = TIMUI_BORLAND_TEXT_OPTIONS_INIT(
      app->files[0].id, app->files[0].generation);
  if (!sample_fixture_shared_view_(app))
    return false;
  options.max_bytes = runner->options.max_primary_bytes;
  options.max_lines = options.max_bytes + 1u;
  options.max_history_bytes = 1024u * 1024u;
  options.max_history_units = 128;
  if (timui_borland_text_create(&app->context, &options,
                                (TimuiBorlandSpan){bytes, length},
                                &limited) != TIMUI_BORLAND_OK ||
      timui_borland_text_snapshot(limited, &source) != TIMUI_BORLAND_OK ||
      !sample_model_(app, &model))
    goto refused;
  model.documents[0].buffer = limited;
  for (size_t i = 0; i < model.value.view_count; ++i)
    if (timui_borland_editor_state_init(
            &app->context, &source, model.views[i].state.view_id,
            model.views[i].state.generation,
            &model.views[i].state) != TIMUI_BORLAND_OK)
      goto refused;
  if (timui_borland_workbench_editor_replace(app->workbench, &model.value) !=
      TIMUI_BORLAND_OK)
    goto refused;
  old = app->files[0].text;
  app->files[0].text = limited;
  return timui_borland_text_destroy(&old) == TIMUI_BORLAND_OK;
refused:
  (void)timui_borland_text_destroy(&limited);
  return false;
}
static bool native_options_(const UiNativeOptions *options, const void *initial,
                            size_t length) {
  const char *trace = getenv("TIMUI_TRACE");
  return options && options->version == 1 && (!length || initial) &&
         length <= options->max_primary_bytes && options->columns >= 12 &&
         options->columns <= 400 && options->rows >= 8 &&
         options->rows <= 200 && options->max_actions &&
         options->max_actions <= 4096 && options->max_input_bytes &&
         options->max_input_bytes <= 4u * 1024u * 1024u &&
         options->max_action_bytes &&
         options->max_action_bytes <= options->max_input_bytes &&
         options->max_primary_bytes <= 65536 && options->max_snapshot_bytes &&
         options->max_snapshot_bytes <= 16u * 1024u * 1024u &&
         options->max_output_bytes >= 16384 &&
         options->max_output_bytes <= 16u * 1024u * 1024u &&
         options->max_frames && options->max_frames <= 4096 &&
         options->max_live_bytes >= 1024u * 1024u &&
         options->max_live_bytes <= 128u * 1024u * 1024u &&
         (!trace || !trace[0]);
}
static bool native_frame_(UiNativeRunner *runner) {
  TimuiFrame *frame = NULL;
  TimuiResult result;
  if (!native_output_progress_(runner, false))
    return false;
  result = timui_begin_nonblocking_result(runner->app->ui, &frame);
  if (result == TIMUI_ERR_WOULD_BLOCK)
    return true;
  if (result != TIMUI_OK || !frame)
    return false;
  ++runner->frames;
  if (!(runner->clocked ? sample_frame_at_(runner->app, frame, runner->now_ms)
                        : sample_frame_(runner->app, frame))) {
    runner->app->failed = true;
    return false;
  }
  return native_output_progress_(runner, false);
}
static UiNativeRunner *native_create_(const UiNativeOptions *options,
                                      const void *initial, size_t length,
                                      const char *directory, bool clocked,
                                      uint64_t initial_now_ms) {
  UiNativeRunner *runner;
  SampleApp *app;
  TimuiAllocator allocator;
  TimuiConfig config = TIMUI_CONFIG_INIT;
  TimuiOutputOptions output = TIMUI_OUTPUT_OPTIONS_INIT;
  TimuiTheme theme = timui_borland_theme();
  TimuiBorlandAppearance appearance = timui_borland_appearance(true);
  int fixture = -1;
  int path_length;
  size_t offset = 0;
  (void)borland_sample_run; /* Included sample entry point is never invoked. */
  if (!native_options_(options, initial, length) || !directory ||
      !directory[0] || strnlen(directory, 1025) > 1024)
    return NULL;
  runner = calloc(1, sizeof *runner);
  if (!runner)
    return NULL;
  runner->options = *options;
  runner->clocked = clocked;
  runner->now_ms = initial_now_ms;
  runner->output_pipe[0] = runner->output_pipe[1] = -1;
  runner->allocator.maximum = options->max_live_bytes;
  runner->input = malloc(options->max_action_bytes);
  runner->output = malloc(options->max_output_bytes);
  app = runner->app = calloc(1, sizeof *app);
  if (app) {
    app->input_pipe[0] = app->input_pipe[1] = -1;
    app->job = TURBO_C_JOB_INIT;
    app->run = TURBO_C_RUN_INIT;
  }
  if (!app || !runner->input || !runner->output)
    goto failure;
  app->turbo = true;
  app->args.path = runner->path;
  app->args.emacs_keys = options->emacs;
  app->args.read_only = options->read_only;
  path_length = snprintf(runner->path, sizeof runner->path,
                         "%s/timui-ui-native-XXXXXX", directory);
  if (path_length < 0 || (size_t)path_length >= sizeof runner->path)
    goto failure;
  fixture = mkstemp(runner->path);
  if (fixture < 0)
    goto failure;
  runner->fixture_owned = true;
  while (offset < length) {
    ssize_t written = write(fixture, (const unsigned char *)initial + offset,
                            length - offset);
    if (written <= 0)
      goto failure;
    offset += (size_t)written;
  }
  if (close(fixture) < 0)
    goto failure;
  fixture = -1;
  if (pipe(app->input_pipe) < 0 || pipe(runner->output_pipe) < 0 ||
      !native_nonblocking_(app->input_pipe[0]) ||
      !native_nonblocking_(app->input_pipe[1]) ||
      !native_nonblocking_(runner->output_pipe[0]) ||
      !native_nonblocking_(runner->output_pipe[1]))
    goto failure;
  allocator = (TimuiAllocator){&runner->allocator, native_alloc_,
                               native_realloc_, native_free_};
  if (timui_borland_context_init(&app->context, &allocator) !=
          TIMUI_BORLAND_OK ||
      timui_borland_scratch_init(&app->scratch, &app->context, 128u * 1024u) !=
          TIMUI_BORLAND_OK)
    goto failure;
  config.flags = 0;
  config.input_fd = app->input_pipe[0];
  config.output_fd = runner->output_pipe[1];
  config.allocator = allocator;
  config.userdata = runner;
  output.mode = TIMUI_OUTPUT_RETAINED;
  output.max_pending_bytes = options->max_output_bytes;
  if (timui_open_bounded(&config, &output, timui_now_ms(), &app->ui) !=
          TIMUI_OK ||
      timui_routed_input_configure(app->ui, true) != TIMUI_OK ||
      timui_ui_resize(app->ui, options->columns, options->rows) != TIMUI_OK ||
      timui_borland_style_install(&app->context, app->ui, &app->style, &theme,
                                  &appearance, NULL, 1,
                                  NULL) != TIMUI_BORLAND_OK ||
      !native_frame_(runner) || !native_primary_(runner, initial, length))
    goto failure;
  app->editor_config.enabled = native_enabled_;
  app->editor_config.enabled_context = app;
  if (timui_borland_workbench_editor_configure(
          app->workbench, &app->editor_config) != TIMUI_BORLAND_OK)
    goto failure;
  runner->status = UI_NATIVE_COMPLETED;
  return runner;
failure:
  if (fixture >= 0)
    (void)close(fixture);
  (void)ui_native_destroy(&runner);
  return NULL;
}
UiNativeRunner *ui_native_create(const UiNativeOptions *options,
                                 const void *initial, size_t length) {
  return ui_native_create_in_directory(options, initial, length, "/tmp");
}
UiNativeRunner *ui_native_create_in_directory(const UiNativeOptions *options,
                                              const void *initial,
                                              size_t length,
                                              const char *directory) {
  return native_create_(options, initial, length, directory, false, 0);
}
UiNativeRunner *ui_native_create_clocked(const UiNativeOptions *options,
                                         const void *initial, size_t length,
                                         uint64_t initial_now_ms) {
  return native_create_(options, initial, length, "/tmp", true, initial_now_ms);
}
bool ui_native_clock_get(const UiNativeRunner *runner, uint64_t *now_ms) {
  if (!runner || !runner->clocked || !now_ms)
    return false;
  *now_ms = runner->now_ms;
  return true;
}

static bool native_debt_(UiNativeRunner *runner, UiNativeDebt *debt) {
  TimuiInputStatus input;
  TimuiOutputStatus output;
  TimuiBorlandWorkbenchModel model;
  TimuiBorlandWorkbenchWakeup wakeup;
  SampleApp *app = runner->app;
  memset(debt, 0, sizeof *debt);
  if (timui_input_status(app->ui, &input) != TIMUI_OK ||
      timui_output_status(app->ui, &output) != TIMUI_OK ||
      timui_borland_workbench_snapshot(app->workbench, &model) !=
          TIMUI_BORLAND_OK ||
      timui_borland_workbench_wakeup(app->workbench, &wakeup) !=
          TIMUI_BORLAND_OK)
    return false;
  debt->unwritten_input = runner->input_length - runner->input_offset;
  debt->retained_output = output.pending_bytes;
  debt->pipe_readable = native_readable_(app->input_pipe[0]);
  debt->input_queued = input.queued;
  debt->maintenance = input.maintenance_pending;
  debt->maintenance_delay_ms = input.maintenance_delay_ms;
  debt->physical_output =
      output.physical_debt || native_readable_(runner->output_pipe[0]);
  debt->redraw = output.redraw_pending || timui_redraw_pending(app->ui);
  debt->paste_active = model.paste.active;
  debt->paste_draining = model.paste.draining;
  debt->proposal = app->proposal != NULL;
  debt->paste_receipt = app->paste_receipt.paste_id != 0;
  debt->retry = app->retry;
  debt->search_request = app->search.request != NULL;
  debt->search_ack = app->search.ack_pending;
  debt->barrier =
      model.workspace.barrier.status == TIMUI_BORLAND_BARRIER_UNRESOLVED;
  debt->capture = model.workspace.capture.kind != TIMUI_BORLAND_GESTURE_NONE;
  debt->wakeup = wakeup.pending;
  debt->wakeup_deadline_ms = wakeup.deadline_ms;
  return true;
}
static bool native_settled_(const UiNativeDebt *debt) {
  return !debt->unwritten_input && !debt->retained_output &&
         !debt->pipe_readable && !debt->input_queued && !debt->maintenance &&
         !debt->physical_output && !debt->redraw && !debt->paste_active &&
         !debt->paste_draining && !debt->proposal && !debt->paste_receipt &&
         !debt->retry && !debt->search_request && !debt->search_ack &&
         !debt->barrier && !debt->capture && !debt->wakeup;
}
static UiNativeStatus native_apply_(UiNativeRunner *runner,
                                    const UiNativeAction *action,
                                    bool explicit_time, uint64_t now_ms) {
  UiNativeDebt debt;
  if (!runner || !action || action->version != 1 ||
      action->kind < UI_NATIVE_INPUT || action->kind > UI_NATIVE_RUN ||
      (action->length && !action->bytes) || !action->frames ||
      (action->kind != UI_NATIVE_INPUT && action->length))
    return UI_NATIVE_INVALID;
  if (explicit_time && (!runner->clocked || now_ms < runner->now_ms))
    return UI_NATIVE_INVALID;
  if (action->kind == UI_NATIVE_RUN)
    return runner->status = UI_NATIVE_UNSUPPORTED;
  if (action->kind == UI_NATIVE_RESIZE &&
      (action->columns < 12 || action->columns > 400 || action->rows < 8 ||
       action->rows > 200))
    return runner->status = UI_NATIVE_INVALID;
  if (runner->app->failed)
    return runner->status = UI_NATIVE_ERROR;
  if (runner->app->done)
    return runner->status = UI_NATIVE_UNSUPPORTED;
  if (runner->actions >= runner->options.max_actions ||
      action->length > runner->options.max_action_bytes ||
      action->length > runner->options.max_input_bytes - runner->input_bytes ||
      action->frames > runner->options.max_frames - runner->frames ||
      runner->output_exhausted)
    return runner->status = UI_NATIVE_EXHAUSTED;
  if (runner->input_offset != runner->input_length &&
      action->kind != UI_NATIVE_DRAIN)
    return runner->status = UI_NATIVE_PENDING;
  if (action->kind == UI_NATIVE_RESIZE) {
    if (timui_ui_resize(runner->app->ui, action->columns, action->rows) !=
        TIMUI_OK)
      return runner->status = UI_NATIVE_REFUSED;
    runner->options.columns = action->columns;
    runner->options.rows = action->rows;
  }
  if (explicit_time)
    runner->now_ms = now_ms;
  if (action->kind == UI_NATIVE_INPUT) {
    if (action->length)
      memcpy(runner->input, action->bytes, action->length);
    runner->input_length = action->length;
    runner->input_offset = 0;
    runner->input_bytes += action->length;
  }
  ++runner->actions;
  runner->app->error[0] = 0;
  for (size_t round = 0; round < action->frames; ++round) {
    if (runner->input_offset < runner->input_length) {
      ssize_t written = write(runner->app->input_pipe[1],
                              runner->input + runner->input_offset,
                              runner->input_length - runner->input_offset);
      if (written > 0)
        runner->input_offset += (size_t)written;
      else if (written < 0 && errno != EINTR && errno != EAGAIN &&
               errno != EWOULDBLOCK)
        return runner->status = UI_NATIVE_ERROR;
    }
    if (!native_frame_(runner))
      return runner->status = runner->output_exhausted ? UI_NATIVE_EXHAUSTED
                                                       : UI_NATIVE_ERROR;
    if (runner->app->error[0])
      return runner->status = UI_NATIVE_REFUSED;
    if (!native_debt_(runner, &debt))
      return runner->status = UI_NATIVE_ERROR;
    if (native_settled_(&debt))
      return runner->status = UI_NATIVE_COMPLETED;
    if (runner->app->done)
      break;
    /* Input/time can advance in a later action. Do not expire maintenance by
     * sleeps or spin held gestures/Search once only logical debt remains. */
    if (!debt.unwritten_input && !debt.pipe_readable && !debt.input_queued &&
        !debt.retained_output && !debt.physical_output && !debt.redraw &&
        !debt.proposal && !debt.paste_receipt && !debt.search_ack &&
        !debt.retry)
      break;
  }
  return runner->status = UI_NATIVE_PENDING;
}
UiNativeStatus ui_native_apply(UiNativeRunner *runner,
                               const UiNativeAction *action) {
  return native_apply_(runner, action, false, 0);
}
UiNativeStatus ui_native_apply_at(UiNativeRunner *runner,
                                  const UiNativeAction *action,
                                  uint64_t now_ms) {
  return native_apply_(runner, action, true, now_ms);
}

static unsigned char *native_copy_(const void *bytes, size_t length,
                                   size_t *available) {
  unsigned char *copy;
  size_t charge = length ? length : 1;
  if (charge > *available)
    return NULL;
  copy = malloc(charge);
  if (!copy)
    return NULL;
  if (length)
    memcpy(copy, bytes, length);
  *available -= charge;
  return copy;
}
UiNativeObservation *ui_native_observe(UiNativeRunner *runner) {
  UiNativeObservation *observation;
  SampleModel model;
  TimuiBorlandWorkbenchModel raw;
  size_t available;
  if (!runner || !runner->app || !runner->app->workbench ||
      !sample_model_(runner->app, &model) ||
      timui_borland_workbench_snapshot(runner->app->workbench, &raw) !=
          TIMUI_BORLAND_OK ||
      runner->options.max_snapshot_bytes < sizeof *observation)
    return NULL;
  observation = calloc(1, sizeof *observation);
  if (!observation)
    return NULL;
  available = runner->options.max_snapshot_bytes - sizeof *observation;
  observation->version = 1;
  observation->status = runner->status;
  observation->document_count = model.value.document_count;
  observation->view_count = model.value.view_count;
  observation->window_count = model.value.workspace.window_count;
  observation->model_epoch = model.value.epoch;
  observation->workspace_epoch = model.value.workspace.epoch;
  observation->active_window = model.value.workspace.active_window;
  observation->focus = model.value.workspace.focus;
  observation->capture_kind = model.value.workspace.capture.kind;
  observation->barrier_status = model.value.workspace.barrier.status;
  for (size_t i = 0; i < model.value.document_count; ++i) {
    TimuiBorlandTextSnapshot source;
    UiNativeDocument *document = &observation->documents[i];
    TimuiBorlandTextBuffer *buffer = model.documents[i].buffer;
    if (timui_borland_text_snapshot(buffer, &source) != TIMUI_BORLAND_OK)
      goto refused;
    document->bytes = native_copy_(source.bytes.ptr, source.length, &available);
    if (!document->bytes)
      goto refused;
    document->length = source.length;
    document->id = source.document_id;
    document->generation = source.generation;
    document->revision = source.revision;
    document->state_id = source.state_id;
    document->history_bytes = timui_borland_text_history_bytes(buffer);
    document->can_undo = timui_borland_text_can_undo(buffer);
    document->can_redo = timui_borland_text_can_redo(buffer);
    document->dirty = timui_borland_text_dirty(buffer);
  }
  for (size_t i = 0; i < model.value.view_count; ++i) {
    const TimuiBorlandEditorState *state = &model.views[i].state;
    observation->views[i] =
        (UiNativeView){state->view_id,     state->generation,
                       state->document_id, state->document_generation,
                       state->revision,    state->cursor,
                       state->anchor,      state->scroll_x,
                       state->scroll_y,    state->overwrite};
  }
  for (size_t i = 0; i < model.value.workspace.window_count; ++i) {
    const TimuiBorlandWindowState *window = &model.windows[i];
    observation->windows[i] = (UiNativeWindow){
        window->id,
        window->generation,
        window->view_id,
        window->view_generation,
        window->scope_id,
        window->focus,
        {window->rect.x, window->rect.y, window->rect.w, window->rect.h},
        {window->restore_rect.x, window->restore_rect.y, window->restore_rect.w,
         window->restore_rect.h},
        window->maximized};
  }
  observation->clipboard =
      native_copy_(raw.clipboard.ptr, raw.clipboard.len, &available);
  observation->output =
      native_copy_(runner->output, runner->output_length, &available);
  if (!observation->clipboard || !observation->output ||
      !native_debt_(runner, &observation->debt))
    goto refused;
  observation->clipboard_length = raw.clipboard.len;
  observation->output_length = runner->output_length;
  observation->columns = runner->options.columns;
  observation->rows = runner->options.rows;
  observation->modal = runner->app->modal;
  observation->help = runner->app->help_visible;
  observation->done = runner->app->done;
  observation->failed = runner->app->failed;
  observation->run_supported = runner->app->run_supported;
  observation->accepted_actions = runner->actions;
  observation->accepted_input_bytes = runner->input_bytes;
  observation->frames = runner->frames;
  memcpy(observation->status_text, runner->app->status,
         sizeof observation->status_text);
  memcpy(observation->refusal_text, runner->app->error,
         sizeof observation->refusal_text);
  return observation;
refused:
  ui_native_observation_destroy(&observation);
  return NULL;
}
void ui_native_observation_destroy(UiNativeObservation **observation) {
  if (!observation || !*observation)
    return;
  for (size_t i = 0; i < (*observation)->document_count; ++i)
    free((*observation)->documents[i].bytes);
  free((*observation)->clipboard);
  free((*observation)->output);
  free(*observation);
  *observation = NULL;
}
UiNativeCleanup ui_native_destroy(UiNativeRunner **owner) {
  UiNativeCleanup cleanup = {0, 0, 0, false, false};
  UiNativeRunner *runner;
  int input[2] = {-1, -1};
  bool output_settled = true;
  if (!owner || !*owner)
    return cleanup;
  runner = *owner;
  if (runner->app) {
    SampleApp *app = runner->app;
    input[0] = app->input_pipe[0];
    input[1] = app->input_pipe[1];
    if (app->ui) {
      for (size_t round = 0; round < 64 && app->ui; ++round) {
        TimuiResult result;
        (void)native_output_(runner, true);
        result = timui_close_result(app->ui, timui_now_ms());
        (void)native_output_(runner, true);
        if (result == TIMUI_OK && timui_close_release(&app->ui) == TIMUI_OK)
          break;
      }
      if (app->ui) {
        output_settled = false;
        (void)timui_close_abandon(&app->ui, timui_now_ms(), NULL);
      }
    }
    /* Public enabled/configuration fences keep both process owners idle. */
    cleanup.app_clean = app->job.state == TURBO_C_JOB_IDLE &&
                        app->run_phase == SAMPLE_RUN_IDLE &&
                        app->run.job.state == TURBO_C_JOB_IDLE;
    if (cleanup.app_clean)
      sample_cleanup_(app);
    cleanup.app_clean = cleanup.app_clean && output_settled;
    for (size_t i = 0; i < 2; ++i)
      if (input[i] >= 0 && fcntl(input[i], F_GETFD) >= 0)
        ++cleanup.open_fds;
    free(app);
  }
  for (size_t i = 0; i < 2; ++i)
    if (runner->output_pipe[i] >= 0 && close(runner->output_pipe[i]) < 0)
      ++cleanup.open_fds;
  cleanup.fixture_removed =
      !runner->fixture_owned || unlink(runner->path) == 0 || errno == ENOENT;
  cleanup.allocator_blocks = runner->allocator.blocks;
  cleanup.allocator_bytes = runner->allocator.bytes;
  free(runner->input);
  free(runner->output);
  free(runner);
  *owner = NULL;
  return cleanup;
}
bool ui_native_cleanup_ok(const UiNativeCleanup *cleanup) {
  return cleanup && !cleanup->allocator_blocks && !cleanup->allocator_bytes &&
         !cleanup->open_fds && cleanup->app_clean && cleanup->fixture_removed;
}
