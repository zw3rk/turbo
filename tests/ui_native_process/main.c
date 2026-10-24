/* Bounded one-shot wire adapter; actual SampleApp/parser clocks remain real.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#define _POSIX_C_SOURCE 200809L
#include "../ui_native/runner.h"
#include "timui.h"
#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
  MAX_ACTIONS = 64,
  MAX_SOURCE = 4096,
  MAX_PAYLOAD = 4096,
  MAX_INPUT = 65536,
  MAX_WIRE = 20 + MAX_SOURCE + 20 * MAX_ACTIONS + MAX_INPUT,
  MAX_LINE = 32768,
  MAX_RESPONSE = 2 * 1024 * 1024
};
typedef struct {
  const unsigned char *bytes;
  size_t length, offset;
} Reader;
typedef struct {
  char bytes[MAX_LINE];
  size_t length;
  bool valid;
} Writer;
typedef struct {
  const unsigned char *initial;
  size_t initial_length, count;
  bool emacs, read_only;
  UiNativeAction actions[MAX_ACTIONS];
} Request;

/* Private wire v1: little-endian scalars, not native C structure layout.
 * Header: TUNP, u32 version/flags/count/initial_length, initial bytes.
 * Each record: u32 kind/length/frames/columns/rows, explicit payload bytes.
 * All records are validated before initialization. No timed-replay claim.
 * See docs/handoff/2026-10-03-turbo-testing-native-process.md. */
static bool u32_(Reader *reader, uint32_t *value) {
  const unsigned char *bytes;
  if (reader->length - reader->offset < 4)
    return false;
  bytes = reader->bytes + reader->offset;
  *value = (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 |
           (uint32_t)bytes[2] << 16 | (uint32_t)bytes[3] << 24;
  reader->offset += 4;
  return true;
}
static bool span_(Reader *reader, size_t length, const unsigned char **bytes) {
  if (length > reader->length - reader->offset)
    return false;
  *bytes = reader->bytes + reader->offset;
  reader->offset += length;
  return true;
}
static bool request_(const unsigned char *bytes, size_t length,
                     Request *request) {
  Reader reader = {bytes, length, 4};
  uint32_t version, flags, count, source_length;
  size_t input = 0;
  if (length < 20 || memcmp(bytes, "TUNP", 4) || !u32_(&reader, &version) ||
      version != 1 || !u32_(&reader, &flags) || flags > 3 ||
      !u32_(&reader, &count) || count > MAX_ACTIONS ||
      !u32_(&reader, &source_length) || source_length > MAX_SOURCE ||
      !span_(&reader, source_length, &request->initial))
    return false;
  for (size_t i = 0; i < source_length; ++i)
    if (request->initial[i] != 10 &&
        (request->initial[i] < 32 || request->initial[i] > 126))
      return false;
  request->initial_length = source_length;
  request->count = count;
  request->emacs = (flags & 1u) != 0;
  request->read_only = (flags & 2u) != 0;
  for (size_t i = 0; i < count; ++i) {
    uint32_t kind, payload, frames, columns, rows;
    const unsigned char *value;
    if (!u32_(&reader, &kind) || kind > 3 || !u32_(&reader, &payload) ||
        payload > MAX_PAYLOAD || !u32_(&reader, &frames) || !frames ||
        frames > 32 || !u32_(&reader, &columns) || !u32_(&reader, &rows) ||
        (kind != UI_NATIVE_INPUT && payload) ||
        (kind != UI_NATIVE_RESIZE && (columns || rows)) ||
        (kind == UI_NATIVE_RESIZE &&
         (columns < 12 || columns > 400 || rows < 8 || rows > 200)) ||
        payload > MAX_INPUT - input || !span_(&reader, payload, &value))
      return false;
    input += payload;
    request->actions[i] = (UiNativeAction){1,        (UiNativeActionKind)kind,
                                           value,    payload,
                                           frames,   (int)columns,
                                           (int)rows};
  }
  return reader.offset == reader.length;
}
static void append_(Writer *writer, const char *format, ...) {
  va_list arguments;
  int count;
  if (!writer->valid)
    return;
  va_start(arguments, format);
  count = vsnprintf(writer->bytes + writer->length,
                    sizeof writer->bytes - writer->length, format, arguments);
  va_end(arguments);
  if (count < 0 || (size_t)count >= sizeof writer->bytes - writer->length)
    writer->valid = false;
  else
    writer->length += (size_t)count;
}
static void hex_(Writer *writer, const void *value, size_t length) {
  const unsigned char *bytes = value;
  const char digits[] = "0123456789abcdef";
  append_(writer, "\"");
  if (!writer->valid ||
      length > (sizeof writer->bytes - writer->length - 1) / 2) {
    writer->valid = false;
    return;
  }
  for (size_t i = 0; i < length; ++i) {
    writer->bytes[writer->length++] = digits[bytes[i] >> 4];
    writer->bytes[writer->length++] = digits[bytes[i] & 15];
  }
  append_(writer, "\"");
}
static const char *boolean_(bool value) { return value ? "true" : "false"; }
static bool send_(Writer *writer, size_t *sent, size_t reserve) {
  append_(writer, "\n");
  if (!writer->valid || writer->length > MAX_RESPONSE - reserve - *sent)
    return false;
  if (fwrite(writer->bytes, 1, writer->length, stdout) != writer->length ||
      fflush(stdout))
    return false;
  *sent += writer->length;
  return true;
}
static bool observation_(UiNativeRunner *runner, size_t step,
                         UiNativeStatus status, size_t *sent) {
  UiNativeObservation *value = ui_native_observe(runner);
  Writer writer = {{0}, 0, true};
  const UiNativeDocument *primary;
  const UiNativeWindow *active = NULL;
  const UiNativeDebt *debt;
  bool okay;
  if (!value || !value->document_count || value->document_count > 9 ||
      value->view_count > 17 || value->window_count > 17 ||
      value->documents[0].length > MAX_SOURCE ||
      value->clipboard_length > MAX_SOURCE) {
    ui_native_observation_destroy(&value);
    return false;
  }
  primary = &value->documents[0];
  debt = &value->debt;
  append_(&writer,
          "{\"type\":\"observation\",\"version\":1,"
          "\"source_version\":\"%s\",\"step\":%zu,\"status\":%d,"
          "\"document_count\":%zu,\"primary\":{\"hex\":",
          TIMUI_VERSION_STRING, step, status, value->document_count);
  hex_(&writer, primary->bytes, primary->length);
  append_(&writer,
          ",\"id\":%" PRIu64 ",\"generation\":%" PRIu64 ",\"revision\":%" PRIu64
          ",\"state_id\":%" PRIu64
          ",\"history_bytes\":%zu,\"dirty\":%s,\"can_undo\":%s,"
          "\"can_redo\":%s},\"views\":[",
          primary->id, primary->generation, primary->revision,
          primary->state_id, primary->history_bytes, boolean_(primary->dirty),
          boolean_(primary->can_undo), boolean_(primary->can_redo));
  for (size_t i = 0; i < value->view_count; ++i) {
    const UiNativeView *view = &value->views[i];
    append_(&writer,
            "%s{\"id\":%" PRIu64 ",\"generation\":%" PRIu64
            ",\"document_id\":%" PRIu64 ",\"document_generation\":%" PRIu64
            ",\"revision\":%" PRIu64
            ",\"cursor\":%zu,\"anchor\":%zu,\"scroll_x\":%zu,"
            "\"scroll_y\":%zu,\"overwrite\":%s}",
            i ? "," : "", view->id, view->generation, view->document_id,
            view->document_generation, view->revision, view->cursor,
            view->anchor, view->scroll_x, view->scroll_y,
            boolean_(view->overwrite));
  }
  for (size_t i = 0; i < value->window_count; ++i)
    if (value->windows[i].id == value->active_window)
      for (size_t j = 0; j < value->view_count; ++j)
        if (value->views[j].id == value->windows[i].view_id &&
            value->views[j].generation == value->windows[i].view_generation)
          active = &value->windows[i];
  append_(&writer, "],\"active_view\":");
  if (active)
    append_(&writer, "{\"id\":%" PRIu64 ",\"generation\":%" PRIu64 "}",
            active->view_id, active->view_generation);
  else
    append_(&writer, "null");
  append_(&writer,
          ",\"active_window\":%" PRIu64 ",\"focus\":%" PRIu64
          ",\"columns\":%d,\"rows\":%d,\"capture\":%d,\"barrier\":%d,"
          "\"modal\":%s,\"help\":%s,\"done\":%s,\"failed\":%s,"
          "\"run_supported\":%s,\"menu_available\":%s,"
          "\"intended_available\":%s,\"frontend_refusal_available\":%s,"
          "\"clipboard_hex\":",
          value->active_window, value->focus, value->columns, value->rows,
          value->capture_kind, value->barrier_status, boolean_(value->modal),
          boolean_(value->help), boolean_(value->done), boolean_(value->failed),
          boolean_(value->run_supported), boolean_(value->menu_state_available),
          boolean_(value->intended_frame_available),
          boolean_(value->frontend_refusal_available));
  hex_(&writer, value->clipboard, value->clipboard_length);
  append_(&writer,
          ",\"accepted_actions\":%zu,\"accepted_input\":%zu,"
          "\"frames\":%zu,\"debt\":{\"unwritten_input\":%zu,"
          "\"retained_output\":%zu,\"maintenance_delay_ms\":%" PRIu64
          ",\"wakeup_deadline_ms\":%" PRIu64,
          value->accepted_actions, value->accepted_input_bytes, value->frames,
          debt->unwritten_input, debt->retained_output,
          debt->maintenance_delay_ms, debt->wakeup_deadline_ms);
#define DEBT_FLAG(name)                                                        \
  append_(&writer, ",\"" #name "\":%s", boolean_(debt->name))
  DEBT_FLAG(pipe_readable);
  DEBT_FLAG(input_queued);
  DEBT_FLAG(maintenance);
  DEBT_FLAG(physical_output);
  DEBT_FLAG(redraw);
  DEBT_FLAG(paste_active);
  DEBT_FLAG(paste_draining);
  DEBT_FLAG(proposal);
  DEBT_FLAG(paste_receipt);
  DEBT_FLAG(retry);
  DEBT_FLAG(search_request);
  DEBT_FLAG(search_ack);
  DEBT_FLAG(barrier);
  DEBT_FLAG(capture);
  DEBT_FLAG(wakeup);
#undef DEBT_FLAG
  append_(&writer, "},\"status_hex\":");
  hex_(&writer, value->status_text, strnlen(value->status_text, 256));
  append_(&writer, ",\"refusal_hex\":");
  hex_(&writer, value->refusal_text, strnlen(value->refusal_text, 256));
  append_(&writer, "}");
  okay = send_(&writer, sent, 512);
  ui_native_observation_destroy(&value);
  return okay;
}
static bool cleanup_(const UiNativeCleanup *cleanup, size_t *sent) {
  Writer writer = {{0}, 0, true};
  append_(&writer,
          "{\"type\":\"cleanup\",\"version\":1,"
          "\"allocator_blocks\":%zu,\"allocator_bytes\":%zu,"
          "\"open_fds\":%zu,\"app_clean\":%s,\"fixture_removed\":%s,"
          "\"ok\":%s}",
          cleanup->allocator_blocks, cleanup->allocator_bytes,
          cleanup->open_fds, boolean_(cleanup->app_clean),
          boolean_(cleanup->fixture_removed),
          boolean_(ui_native_cleanup_ok(cleanup)));
  return send_(&writer, sent, 0);
}
int main(int argc, char **argv) {
  unsigned char *wire = NULL;
  Request request = {0};
  UiNativeOptions options = UI_NATIVE_OPTIONS_INIT;
  UiNativeRunner *runner = NULL;
  UiNativeCleanup cleanup;
  size_t length, sent = 0;
  int exit_code = 0;
  if (argc != 2 || !(wire = malloc(MAX_WIRE + 1)))
    return 2;
  length = fread(wire, 1, MAX_WIRE + 1, stdin);
  if (ferror(stdin) || length > MAX_WIRE || !request_(wire, length, &request)) {
    puts("{\"type\":\"error\",\"version\":1,\"code\":\"protocol\"}");
    free(wire);
    return 2;
  }
  options.max_actions = MAX_ACTIONS;
  options.max_input_bytes = MAX_INPUT;
  options.max_action_bytes = MAX_PAYLOAD;
  options.max_primary_bytes = MAX_SOURCE;
  options.max_frames = 2049;
  options.max_live_bytes = 32u * 1024u * 1024u;
  options.max_output_bytes = 256u * 1024u;
  options.max_snapshot_bytes = 512u * 1024u;
  options.emacs = request.emacs;
  options.read_only = request.read_only;
  runner = ui_native_create_in_directory(&options, request.initial,
                                         request.initial_length, argv[1]);
  if (!runner) {
    puts("{\"type\":\"error\",\"version\":1,\"code\":\"initialization\"}");
    free(wire);
    return 3;
  }
  if (!observation_(runner, 0, UI_NATIVE_COMPLETED, &sent))
    exit_code = 3;
  for (size_t i = 0; !exit_code && i < request.count; ++i) {
    UiNativeStatus status = ui_native_apply(runner, &request.actions[i]);
    if (!observation_(runner, i + 1, status, &sent))
      exit_code = 3;
  }
  cleanup = ui_native_destroy(&runner);
  if (!cleanup_(&cleanup, &sent) || !ui_native_cleanup_ok(&cleanup))
    exit_code = 3;
  free(wire);
  return exit_code;
}
