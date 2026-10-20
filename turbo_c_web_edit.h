/* Browser-native editing transactions over the private session input ABI.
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
  WEB_EDIT_CONFIG2
};

typedef struct {
  int kind;
  size_t view, document;
  char *buffer;
  size_t *length, *cursor, capacity;
  TimuiBorlandTextSnapshot source;
  BorlandWbEditorView *editor;
  const TimuiBorlandWindowState *window;
} TurboCWebEditOwner;

static uint32_t web_edit_u32_(const unsigned char *p) {
  return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 |
         (uint32_t)p[3] << 24;
}

static bool web_edit_text_(TimuiBorlandSpan text) {
  size_t at = 0;
  if (!borland_text_valid_bytes_(text))
    return false;
  while (at < text.len) {
    uint32_t cp;
    int n = timui_utf8_decode(text.ptr + at, text.len - at, &cp);
    if (n <= 0 || (cp < 0x20u && cp != '\t' && cp != '\n') ||
        (cp >= 0x7fu && cp <= 0x9fu))
      return false;
    at += (size_t)n;
  }
  return true;
}

/* Mirror the actual sample's input priority. Never use its active-editor
 * fallback: that can name a background source while a prompt owns input. */
static bool web_edit_owner_(SampleApp *app, TurboCWebEditOwner *out) {
  TimuiBorlandWorkbench *wb = app->workbench;
  const TimuiBorlandWorkbenchModel *model = &wb->model.value;
  memset(out, 0, sizeof *out);
  if (wb->frontend.menu.open || wb->frontend.menu_tree.open ||
      model->sidebar.focused || app->complete.visible)
    return false;
  if (app->modal && app->ed.config_visible) {
    int field = app->ed.config_field;
    if (field < 0 || field > 2)
      return false;
    out->kind = WEB_EDIT_CONFIG0 + field;
    out->buffer = app->ed.cfg_buf[field];
    out->length = &app->ed.cfg_len[field];
    out->cursor = &app->ed.cfg_cursor[field];
    out->capacity = sizeof app->ed.cfg_buf[field];
  } else if (!app->modal && app->console.visible) {
    out->kind = WEB_EDIT_CONSOLE;
    out->buffer = app->console.input;
    out->length = &app->console.input_len;
    out->cursor = &app->console.input_cursor;
    out->capacity = sizeof app->console.input;
  } else if (!app->modal && app->dock_right && app->ed.input_focused) {
    out->kind = WEB_EDIT_ED;
    out->buffer = app->ed.input;
    out->length = &app->ed.input_len;
    out->cursor = &app->ed.input_cursor;
    out->capacity = sizeof app->ed.input;
  } else {
    out->view = borland_wb_view_index_(model, model->workspace.focus,
                                       model->workspace.focus_generation);
    out->editor = borland_wb_editor_view_(model, out->view);
    if (!out->editor || !out->editor->value.options.writable ||
        out->editor->value.options.read_only)
      return false;
    for (size_t i = 0; i < model->workspace.window_count; ++i) {
      const TimuiBorlandWindowState *window = &model->workspace.windows[i];
      if (window->id == model->workspace.active_window &&
          window->view_id == model->workspace.focus &&
          window->view_generation == model->workspace.focus_generation)
        out->window = window;
    }
    if (!out->window)
      return false;
    if (app->modal) {
      if (!app->path_document ||
          out->window->scope_id != model->workspace.modal_scope ||
          out->editor->value.state.document_id != app->path_id)
        return false;
    } else if (!sample_file_(app, out->editor->value.state.document_id,
                             out->editor->value.state.document_generation))
      return false;
    out->document =
        borland_wb_document_(model, out->editor->value.state.document_id,
                             out->editor->value.state.document_generation);
    if (out->document == SIZE_MAX ||
        timui_borland_text_snapshot(model->documents[out->document].buffer,
                                    &out->source) != TIMUI_BORLAND_OK)
      return false;
    out->kind = WEB_EDIT_DOCUMENT;
  }
  return !out->buffer ||
         (*out->cursor <= *out->length && *out->length < out->capacity);
}

static bool web_edit_same_owner_(const TurboCWebEditRun *run, SampleApp *app,
                                 const TurboCWebEditOwner *owner) {
  TimuiBorlandWorkbench *wb = app->workbench;
  const TimuiBorlandWorkspaceState *workspace = &wb->model.value.workspace;
  if (run->kind != owner->kind || run->workbench != wb->options.id ||
      run->generation != wb->options.generation ||
      run->context_epoch != wb->model.value.context_epoch ||
      run->focus != workspace->focus ||
      run->focus_generation != workspace->focus_generation ||
      run->window != workspace->active_window ||
      run->modal != workspace->modal_scope ||
      run->popup != workspace->popup_scope)
    return false;
  if (owner->buffer)
    return run->buffer_length == *owner->length &&
           run->buffer_cursor == *owner->cursor &&
           memcmp(run->buffer, owner->buffer, *owner->length) == 0;
  const TimuiBorlandEditorState *state = &owner->editor->value.state;
  return run->window_generation == owner->window->generation &&
         run->view.view_id == state->view_id &&
         run->view.generation == state->generation &&
         run->view.document_id == state->document_id &&
         run->view.document_generation == state->document_generation &&
         run->view.revision == state->revision &&
         run->view.cursor == state->cursor &&
         run->view.anchor == state->anchor &&
         run->view.overwrite == state->overwrite &&
         run->start <= owner->source.bytes.len &&
         run->length <= owner->source.bytes.len - run->start &&
         (!run->length || memcmp(owner->source.bytes.ptr + run->start,
                                 run->value, run->length) == 0);
}

/* All changes use the stock prepare/rebase/pack/publish/update transaction.
 * The browser shim only supplies an INSERT command and an owned replacement
 * selection. Native reducers and their public API remain unchanged. */
static bool web_edit_document_(SampleApp *app, TimuiFrame *frame,
                               const TurboCWebEditOwner *owner, uint32_t kind,
                               bool fresh, size_t start, TimuiBorlandSpan old,
                               TimuiBorlandSpan next, uint64_t group,
                               size_t *accepted_start) {
  TimuiBorlandWorkbench *wb = app->workbench;
  BorlandWbConfiguration *config = wb->editor_config;
  BorlandWbModel provisional = {0};
  BorlandWbStorage storage;
  BorlandWbStage stage = {0};
  TimuiBorlandScratch scratch = {0};
  TimuiBorlandEditorCommand command = {0};
  TimuiBorlandEditorReduction reduction;
  TimuiBorlandWorkbenchChange change;
  TimuiBorlandWorkbenchBundleSpec bundle = {0};
  TimuiBorlandWorkbenchProposal *proposal = NULL, *slot[1] = {NULL};
  TimuiBorlandWorkbenchQueue queue =
      TIMUI_BORLAND_WORKBENCH_QUEUE_INIT(slot, 1);
  TimuiBorlandWorkbenchOutbox *box = NULL;
  TimuiBorlandResult result;
  bool refused = false, accepted = false;
  borland_wb_storage_init_(&storage, wb->context.allocator,
                           config->value.max_scratch_bytes);
  result = borland_wb_model_copy_(wb, &wb->model.value, &provisional);
  if (result != TIMUI_BORLAND_OK)
    goto done;
  BorlandWbEditorView *view =
      borland_wb_editor_view_(&provisional.value, owner->view);
  TimuiBorlandEditorState state = view->value.state;
  if (kind == 2u) {
    state.anchor = start;
    state.cursor = start + old.len;
    state.overwrite = false;
  }
  command.kind = TIMUI_BORLAND_EDITOR_INSERT;
  command.text =
      kind == 1u ? (TimuiBorlandSpan){next.ptr + old.len, next.len - old.len}
                 : next;
  command.group_id = group;
  stage.buffer = provisional.value.documents[owner->document].buffer;
  stage.base = stage.source = owner->source;
  result = timui_borland_scratch_init(&scratch, &wb->context,
                                      config->value.max_scratch_bytes);
  if (result != TIMUI_BORLAND_OK)
    goto done;
  result = timui_borland_editor_reduce(&wb->context, &stage.source, &state,
                                       &view->value.options, &command, &scratch,
                                       &reduction);
  if (result != TIMUI_BORLAND_OK || !reduction.edit_count)
    goto done;
  reduction.state.overwrite = owner->editor->value.state.overwrite;
  *accepted_start = fresh ? reduction.edits[0].start : start;
  result = borland_wb_stage_edit_(wb, &provisional.value, &storage, &stage,
                                  owner->view, &reduction, &refused);
  if (result != TIMUI_BORLAND_OK || refused)
    goto done;
  change = (TimuiBorlandWorkbenchChange){
      stage.base.document_id,        stage.base.generation, stage.base.revision,
      TIMUI_BORLAND_WORKBENCH_EDITS, stage.edits,           stage.count};
  bundle.proposal_id = wb->issued + 1u;
  bundle.after = &provisional.value;
  bundle.changes = &change;
  bundle.change_count = 1u;
  result = borland_wb_pack_(wb, &bundle, &proposal, true);
  if (result != TIMUI_BORLAND_OK)
    goto done;
  timui_borland_text_abort(&stage.preview);
  proposal->frontend.typing_group = 0;
  result = timui_borland_workbench_publish(frame, &proposal, &queue);
  if (result != TIMUI_BORLAND_OK)
    goto done;
  result = timui_borland_workbench_queue_pop(&queue, &proposal);
  if (result == TIMUI_BORLAND_OK) {
    TimuiBorlandWorkbenchOutcome outcome =
        timui_borland_workbench_update(wb, &proposal, &box);
    accepted = outcome.result == TIMUI_BORLAND_OK && outcome.accepted;
  }
  if (accepted && group > wb->next_group)
    wb->next_group = group;
done:
  timui_borland_workbench_outbox_release(&box);
  timui_borland_workbench_proposal_release(&proposal);
  timui_borland_text_abort(&stage.preview);
  timui_borland_scratch_free(&scratch);
  borland_wb_storage_free_(&provisional.storage);
  borland_wb_storage_free_(&storage);
  return accepted;
}

static int turbo_c_web_edit_(TurboCWebSession *session,
                             const unsigned char *packet, size_t length) {
  static const unsigned char magic[8] = {0, 'T', 'C', 'E', 'D', 'I', 'T', 1};
  SampleApp *app = session->app;
  TimuiBorlandWorkbench *wb;
  TimuiInputStatus input = {0};
  TurboCWebEditOwner owner;
  TurboCWebEditRun *run = &session->edit;
  TimuiBorlandSpan old, next;
  uint32_t id, sequence, kind, old_len, new_len;
  bool fresh, accepted = false;
  size_t start;
  uint64_t group;
  TimuiFrame *frame = NULL;
  if (length < 32u || memcmp(packet, magic, sizeof magic) || !app ||
      !(wb = app->workbench) || !app->ui || app->done || app->failed)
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
  fresh = sequence == 1u && id > run->id && old.len == 0u && kind == 1u;
  if (!fresh && (!run->active || id != run->id || run->sequence == UINT32_MAX ||
                 sequence != run->sequence + 1u || old.len != run->length ||
                 memcmp(old.ptr, run->value, old.len)))
    return -1;
  /* These owners can need a later release, cancel, or answer. Retrying at
   * the byte FIFO head would block that resolving input. A barrier can itself
   * hold queued parser events, so check it before transient input debt. */
  if (wb->model.value.workspace.capture.kind != TIMUI_BORLAND_GESTURE_NONE ||
      wb->model.value.workspace.barrier.status ==
          TIMUI_BORLAND_BARRIER_UNRESOLVED)
    return -1;
  if (session->ring_used || timui_input_status(app->ui, &input) != TIMUI_OK ||
      input.queued || input.maintenance_pending || app->proposal ||
      app->retry || app->paste_receipt.paste_id || app->search.ack_pending ||
      app->save_as.ack_pending)
    return 0;
  /* A complete paste already in C drains through the transient checks above.
   * An idle unfinished paste needs later terminator/cancel bytes instead. */
  if (app->ed.paste_active || wb->model.value.paste.active ||
      wb->model.value.paste.draining)
    return -1;
  if (!web_edit_owner_(app, &owner) ||
      (!fresh && !web_edit_same_owner_(run, app, &owner)))
    return -1;
  if (wb->issued == UINT64_MAX || (fresh && wb->next_group == UINT64_MAX))
    return -1;
  start = fresh ? (owner.buffer ? *owner.cursor
                                : (owner.editor->value.state.cursor <
                                           owner.editor->value.state.anchor
                                       ? owner.editor->value.state.cursor
                                       : owner.editor->value.state.anchor))
                : run->start;
  group = fresh ? wb->next_group + 1u : run->group;
  if (old.len == next.len && !memcmp(old.ptr, next.ptr, old.len)) {
    accepted = true;
  } else if (owner.buffer) {
    size_t at = kind == 1u ? *owner.cursor : start;
    size_t removed = kind == 1u ? 0u : old.len;
    TimuiBorlandSpan insert =
        kind == 1u ? (TimuiBorlandSpan){next.ptr + old.len, next.len - old.len}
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
  } else {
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
    accepted = web_edit_document_(app, frame, &owner, kind, fresh, start, old,
                                  next, group, &start);
    /* No JS snapshot is published by this transport operation. */
    (void)timui_end_result(frame);
  }
  if (!accepted)
    return -1;
  /* The post-commit owner lookup is allocation-free. Layout/paint cannot
   * interleave with this synchronous input operation. */
  if (!web_edit_owner_(app, &owner)) {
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
  run->workbench = wb->options.id;
  run->generation = wb->options.generation;
  run->context_epoch = wb->model.value.context_epoch;
  run->focus = wb->model.value.workspace.focus;
  run->focus_generation = wb->model.value.workspace.focus_generation;
  run->window = wb->model.value.workspace.active_window;
  run->modal = wb->model.value.workspace.modal_scope;
  run->popup = wb->model.value.workspace.popup_scope;
  run->group = group;
  run->start = start;
  run->length = next.len;
  memcpy(run->value, next.ptr, next.len);
  if (owner.buffer) {
    run->buffer_length = *owner.length;
    run->buffer_cursor = *owner.cursor;
    memcpy(run->buffer, owner.buffer, *owner.length);
  } else {
    run->view = owner.editor->value.state;
    run->window_generation = owner.window->generation;
  }
  timui_request_redraw(app->ui);
  return (int)length;
}
#endif
