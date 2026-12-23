/* Browser-native editing transactions over the supported Borland edit seam.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#ifndef TURBO_C_WEB_EDIT_IMPL_H
#define TURBO_C_WEB_EDIT_IMPL_H

enum {
  WEB_EDIT_DOCUMENT = 1,
  WEB_EDIT_ED,
  WEB_EDIT_CONSOLE,
  WEB_EDIT_CONFIG0,
  WEB_EDIT_CONFIG1,
  WEB_EDIT_CONFIG2,
  /* Unified Chain dialog fields: WEB_EDIT_CHAIN0 + SAMPLE_CHAIN_F_*, and
   * WEB_EDIT_CHAIN0 + SAMPLE_CHAIN_F_COUNT for the raw-tx buffer. */
  WEB_EDIT_CHAIN0 = 7
};

/* One resolved TCEDIT target. Raw-buffer targets (console, Ed input and the
 * Ed config fields) stay app-owned: the packet mutates the sample's own
 * storage under its own run record. The focused document target carries no
 * borrowed state here: its identity comes from
 * timui_borland_workbench_edit_status and the whole text transaction runs
 * inside timui_borland_workbench_edit. */
typedef struct {
  int kind;
  char *buffer;
  size_t *length, *cursor, capacity;
} TurboCWebEditOwner;

static uint32_t web_edit_u32_(const unsigned char *p) {
  return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 |
         (uint32_t)p[3] << 24;
}

/* Canonical printable UTF-8 for the app-owned raw buffers — the same policy
 * the supported edit seam enforces for document packets: public decode plus
 * re-encode (rejects malformed and replacement-decoded bytes), no NUL, no C0
 * except tab and newline, no C1. */
static bool web_edit_text_(TimuiBorlandSpan text) {
  size_t at = 0;
  if (!text.ptr && text.len)
    return false;
  while (at < text.len) {
    uint32_t cp;
    char canonical[4];
    int n = timui_utf8_decode(text.ptr + at, text.len - at, &cp);
    int encoded;
    if (n <= 0 || !cp)
      return false;
    encoded = timui_utf8_encode(cp, canonical);
    if (encoded != n || memcmp(canonical, text.ptr + at, (size_t)n))
      return false;
    if ((cp < 0x20u && cp != '\t' && cp != '\n') ||
        (cp >= 0x7fu && cp <= 0x9fu))
      return false;
    at += (size_t)n;
  }
  return true;
}

/* Mirror the actual sample's input priority. Never use its active-editor
 * fallback: that can name a background source while a prompt owns input.
 * Pure app-owned state, so the target family is known before the ownership
 * and debt gates run. */
static bool web_edit_target_kind_(SampleApp *app, int *out_kind) {
  if (app->modal && app->chain.dialog_visible) {
    int count = 0, focus;
    const SampleChainControl *ctls = sample_chain_controls_(app, &count);
    const SampleChainControl *ctl;
    if (!count)
      return false;
    focus = app->chain.focus;
    if (focus < 0 || focus >= count)
      focus = 0;
    ctl = &ctls[focus];
    if (ctl->kind != SAMPLE_CHAIN_CTL_TEXT)
      return false;
    *out_kind = WEB_EDIT_CHAIN0 + (ctl->field == SAMPLE_CHAIN_CTL_RAW
                                       ? SAMPLE_CHAIN_F_COUNT
                                       : ctl->field);
    return *out_kind >= WEB_EDIT_CHAIN0 &&
           *out_kind < WEB_EDIT_CHAIN0 + SAMPLE_CHAIN_F_COUNT + 1;
  }
  if (app->modal && app->ed.config_visible) {
    int field = app->ed.config_field;
    if (field < 0 || field > 2)
      return false;
    *out_kind = WEB_EDIT_CONFIG0 + field;
  } else if (!app->modal && app->console.visible) {
    *out_kind = WEB_EDIT_CONSOLE;
  } else if (!app->modal && app->dock_right && app->ed.input_focused) {
    *out_kind = WEB_EDIT_ED;
  } else {
    *out_kind = WEB_EDIT_DOCUMENT;
  }
  return true;
}

/* Resolve the resolved target's app side. Menu and menu-tree ownership come
 * from the edit seam's status report; sidebar focus stays on the public
 * typed snapshot; completion is app state. The document branch consumes the
 * seam's identity report instead of workbench internals. */
static bool web_edit_owner_(SampleApp *app,
                            const TimuiBorlandEditStatus *status,
                            const TimuiBorlandWorkbenchModel *model,
                            TurboCWebEditOwner *out) {
  int kind;
  memset(out, 0, sizeof *out);
  if (!web_edit_target_kind_(app, &kind))
    return false;
  out->kind = kind;
  if (status->menu_open || model->sidebar.focused || app->complete.visible)
    return false;
  if (kind == WEB_EDIT_CONFIG0 || kind == WEB_EDIT_CONFIG1 ||
      kind == WEB_EDIT_CONFIG2) {
    int field = kind - WEB_EDIT_CONFIG0;
    out->buffer = app->ed.cfg_buf[field];
    out->length = &app->ed.cfg_len[field];
    out->cursor = &app->ed.cfg_cursor[field];
    out->capacity = sizeof app->ed.cfg_buf[field];
  } else if (kind >= WEB_EDIT_CHAIN0 &&
             kind < WEB_EDIT_CHAIN0 + SAMPLE_CHAIN_F_COUNT + 1) {
    int field = kind - WEB_EDIT_CHAIN0;
    if (field == SAMPLE_CHAIN_F_COUNT) {
      out->buffer = app->chain.raw_tx;
      out->length = &app->chain.raw_len;
      out->cursor = &app->chain.raw_cursor;
      out->capacity = sizeof app->chain.raw_tx;
    } else {
      out->buffer = app->chain.f_buf[field];
      out->length = &app->chain.f_len[field];
      out->cursor = &app->chain.f_cursor[field];
      out->capacity = sizeof app->chain.f_buf[field];
    }
  } else if (kind == WEB_EDIT_CONSOLE) {
    out->buffer = app->console.input;
    out->length = &app->console.input_len;
    out->cursor = &app->console.input_cursor;
    out->capacity = sizeof app->console.input;
  } else if (kind == WEB_EDIT_ED) {
    out->buffer = app->ed.input;
    out->length = &app->ed.input_len;
    out->cursor = &app->ed.input_cursor;
    out->capacity = sizeof app->ed.input;
  } else {
    /* window.id is zero when no window shows the focused view. */
    if (!status->owner.writable || !status->window.id)
      return false;
    if (app->modal) {
      if (!app->path_document ||
          status->window.scope_id != status->owner.modal_scope ||
          status->owner.view.document_id != app->path_id)
        return false;
    } else if (!sample_file_(app, status->owner.view.document_id,
                             status->owner.view.document_generation))
      return false;
  }
  return !out->buffer ||
         (*out->cursor <= *out->length && *out->length < out->capacity);
}

/* Recorded document run against the live ownership report. The seam
 * revalidates identity and the exact preimage region itself; this mirror of
 * the old recorded-owner comparison only keeps refusal precedence stable. */
static bool web_edit_doc_same_owner_(const TimuiBorlandEditRun *run,
                                     const TimuiBorlandEditStatus *status) {
  const TimuiBorlandEditOwner *a = &run->owner;
  const TimuiBorlandEditOwner *b = &status->owner;
  return a->workbench_id == b->workbench_id && a->generation == b->generation &&
         a->context_epoch == b->context_epoch && a->focus == b->focus &&
         a->focus_generation == b->focus_generation &&
         a->active_window == b->active_window &&
         a->modal_scope == b->modal_scope && a->popup_scope == b->popup_scope &&
         a->window_generation == b->window_generation &&
         a->view.view_id == b->view.view_id &&
         a->view.generation == b->view.generation &&
         a->view.document_id == b->view.document_id &&
         a->view.document_generation == b->view.document_generation &&
         a->view.revision == b->view.revision &&
         a->view.cursor == b->view.cursor && a->view.anchor == b->view.anchor &&
         a->view.overwrite == b->view.overwrite;
}

static int turbo_c_web_edit_(TurboCWebSession *session,
                             const unsigned char *packet, size_t length) {
  static const unsigned char magic[8] = {0, 'T', 'C', 'E', 'D', 'I', 'T', 1};
  SampleApp *app = session->app;
  TimuiBorlandEditStatus status;
  TimuiBorlandWorkbenchModel model = {0};
  TimuiInputStatus input = {0};
  TurboCWebEditOwner owner;
  TurboCWebEditRun *run = &session->edit;
  TimuiBorlandEditRun *doc_run = &session->doc_edit;
  TimuiBorlandSpan old, next;
  uint32_t id, sequence, kind, old_len, new_len;
  bool fresh, accepted = false;
  int target;
  size_t start;
  TimuiFrame *frame = NULL;
  if (length < 32u || memcmp(packet, magic, sizeof magic) || !app ||
      !app->workbench || !app->ui || app->done || app->failed)
    return -1;
  id = web_edit_u32_(packet + 8);
  sequence = web_edit_u32_(packet + 12);
  kind = web_edit_u32_(packet + 16);
  old_len = web_edit_u32_(packet + 20);
  new_len = web_edit_u32_(packet + 24);
  if (!id || !sequence || (kind != 1u && kind != 2u) ||
      web_edit_u32_(packet + 28) || old_len > 65536u || new_len > 65536u ||
      length != 32u + (size_t)old_len + new_len)
    return -1;
  old = (TimuiBorlandSpan){(const char *)packet + 32, old_len};
  next = (TimuiBorlandSpan){old.ptr + old.len, new_len};
  if (!web_edit_text_(old) || !web_edit_text_(next) ||
      (kind == 1u &&
       (next.len < old.len || memcmp(next.ptr, old.ptr, old.len))))
    return -1;
  /* Chain dialog: printable keys arrive here as native-edit packets, not
   * parser events. A Space insert while a non-text control (cycle,
   * checkbox, button, wallet list) has focus activates that control —
   * the same semantics as Space/Enter in the native build. Text-field
   * focus keeps the normal raw-buffer transaction below. */
  if (app->modal && app->chain.dialog_visible) {
    int count = 0, focus;
    const SampleChainControl *ctls = sample_chain_controls_(app, &count);
    if (!count)
      return -1;
    focus = app->chain.focus;
    if (focus < 0 || focus >= count)
      focus = 0;
    if (ctls[focus].kind != SAMPLE_CHAIN_CTL_TEXT) {
      if (kind == 1u && next.len == old.len + 1u && next.ptr[old.len] == ' ') {
        sample_chain_activate_control_(app, focus);
        timui_request_redraw(app->ui);
        return (int)length;
      }
      return -1;
    }
  }
  if (!web_edit_target_kind_(app, &target) ||
      timui_borland_workbench_edit_status(app->workbench, &status) !=
          TIMUI_BORLAND_OK)
    return -1;
  fresh = sequence == 1u && old.len == 0u && kind == 1u &&
          id > (target == WEB_EDIT_DOCUMENT ? doc_run->run_id : run->id);
  if (!fresh) {
    if (target == WEB_EDIT_DOCUMENT) {
      if (!doc_run->active || id != doc_run->run_id ||
          doc_run->sequence == UINT64_MAX ||
          sequence != doc_run->sequence + 1u || old.len != doc_run->length)
        return -1;
    } else if (!run->active || id != run->id || run->sequence == UINT32_MAX ||
               sequence != run->sequence + 1u || old.len != run->length ||
               memcmp(old.ptr, run->value, old.len))
      return -1;
  }
  /* These owners can need a later release, cancel, or answer. Retrying at
   * the byte FIFO head would block that resolving input. A barrier can itself
   * hold queued parser events, so check it before transient input debt. */
  if (status.capture_active || status.barrier_unresolved)
    return -1;
  if (session->ring_used || timui_input_status(app->ui, &input) != TIMUI_OK ||
      input.queued || input.maintenance_pending || app->proposal ||
      app->retry || app->paste_receipt.paste_id || app->search.ack_pending ||
      app->save_as.ack_pending)
    return 0;
  /* A complete paste already in C drains through the transient checks above.
   * An idle unfinished paste needs later terminator/cancel bytes instead. */
  if (app->ed.paste_active || status.paste_busy)
    return -1;
  if (timui_borland_workbench_snapshot(app->workbench, &model) !=
          TIMUI_BORLAND_OK ||
      !web_edit_owner_(app, &status, &model, &owner) || owner.kind != target)
    return -1;
  if (!fresh &&
      (target == WEB_EDIT_DOCUMENT
           ? !web_edit_doc_same_owner_(doc_run, &status)
           : run->kind != owner.kind || run->buffer_length != *owner.length ||
                 run->buffer_cursor != *owner.cursor ||
                 memcmp(run->buffer, owner.buffer, *owner.length) != 0))
    return -1;
  if (target != WEB_EDIT_DOCUMENT) {
    /* The run region stays pinned at its fresh-start offset; only the caret
     * advances. Record it before the mutation moves the caret. */
    start = fresh ? *owner.cursor : run->start;
    if (old.len == next.len && !memcmp(old.ptr, next.ptr, old.len)) {
      accepted = true;
    } else {
      size_t at = kind == 1u ? *owner.cursor : start;
      size_t removed = kind == 1u ? 0u : old.len;
      TimuiBorlandSpan insert =
          kind == 1u
              ? (TimuiBorlandSpan){next.ptr + old.len, next.len - old.len}
              : next;
      /* Sample single-line buffers normalize tabs/newlines. Refuse those here
       * rather than acknowledge a postimage different from the native proxy. */
      if (memchr(insert.ptr, '\n', insert.len) ||
          memchr(insert.ptr, '\t', insert.len) || at > *owner.length ||
          removed > *owner.length - at ||
          insert.len > owner.capacity - 1u - (*owner.length - removed))
        return -1;
      memmove(owner.buffer + at + insert.len, owner.buffer + at + removed,
              *owner.length - at - removed);
      memcpy(owner.buffer + at, insert.ptr, insert.len);
      *owner.length = *owner.length - removed + insert.len;
      *owner.cursor = at + insert.len;
      owner.buffer[*owner.length] = '\0';
      if (owner.kind == WEB_EDIT_ED)
        app->ed.used = true;
      accepted = true;
    }
  } else {
    /* Document targets delegate the whole stock transaction — validation,
     * identity, preimage, capture/barrier and paste gates, the atomic
     * mutation with history and its refusal cleanup — to the supported
     * edit seam. The seam needs a begun routed frame of this session; an
     * end that already reports its outcome here publishes no JS snapshot. */
    TimuiBorlandEditRequest request;
    TimuiBorlandResult result;
    const TimuiRoutedEvent *events;
    size_t count;
    TimuiResult begin = timui_begin_nonblocking_result(app->ui, &frame);
    if (begin == TIMUI_ERR_WOULD_BLOCK)
      return 0;
    if (begin != TIMUI_OK || !frame)
      return -1;
    if (timui_frame_events(frame, &events, &count) != TIMUI_OK || count) {
      (void)sample_frame_at_(app, frame, timui_now_ms());
      return 0;
    }
    memset(&request, 0, sizeof request);
    request.kind =
        kind == 1u ? TIMUI_BORLAND_EDIT_INSERT : TIMUI_BORLAND_EDIT_REPLACE;
    request.run_id = id;
    request.sequence = sequence;
    request.view_id = status.owner.focus;
    request.view_generation = status.owner.focus_generation;
    request.expected = old;
    request.postimage = next;
    result =
        timui_borland_workbench_edit(app->workbench, frame, &request, doc_run);
    accepted = result == TIMUI_BORLAND_OK;
    (void)timui_end_result(frame);
    start = 0;
  }
  if (!accepted)
    return -1;
  if (target == WEB_EDIT_DOCUMENT) {
    /* The seam refreshed the run record from the committed postimage, or
     * deactivated it when a future owner policy makes the postimage
     * ineligible; the committed edit is never refused. */
    timui_request_redraw(app->ui);
    return (int)length;
  }
  /* The post-commit owner lookup reuses the fetched report. Layout/paint
   * cannot interleave with this synchronous input operation, and raw-buffer
   * edits never touch the workbench. */
  if (!web_edit_owner_(app, &status, &model, &owner)) {
    /* The edit already committed. Never report refusal or retain an unsafe
     * borrow if a future owner policy makes the postimage ineligible. */
    run->active = false;
    timui_request_redraw(app->ui);
    return (int)length;
  }
  run->active = true;
  run->id = id;
  run->sequence = sequence;
  run->kind = owner.kind;
  run->start = start;
  run->length = next.len;
  memcpy(run->value, next.ptr, next.len);
  run->buffer_length = *owner.length;
  run->buffer_cursor = *owner.cursor;
  memcpy(run->buffer, owner.buffer, *owner.length);
  timui_request_redraw(app->ui);
  return (int)length;
}
#endif
