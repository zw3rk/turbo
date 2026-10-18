/* Application query prompts around the consuming public Search contract.
 * No input hit math, edit batches or document mutations are assembled here.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#ifndef TIMUI_BORLAND_SAMPLE_SEARCH_H
#define TIMUI_BORLAND_SAMPLE_SEARCH_H
static int sample_search_ack_(SampleApp *app) {
  SampleModel model;
  SampleSearch *search = &app->search;
  TimuiBorlandResult result;
  if (!search->ack_pending)
    return 1;
  if (search->request || search->ack_owner != app->workbench ||
      search->workbench_id != app->workbench_id ||
      search->workbench_generation != app->workbench_generation)
    goto stale;
  if (!sample_model_(app, &model))
    goto retry;
  result =
      sample_barrier_ack_(app, &model, search->barrier_id, search->event_id);
  if (result == TIMUI_BORLAND_OUT_OF_MEMORY || result == TIMUI_BORLAND_BUSY)
    goto retry;
  if (result != TIMUI_BORLAND_OK)
    goto stale;
  sample_close_modal_(app);
  memset(search, 0, sizeof *search);
  return 1;
retry:
  sample_message_(
      app, "Search completed; acknowledgement allocation retry pending", false);
  app->retry = true;
  return 0;
stale:
  sample_message_(app, "Search acknowledgement identity/limit refused", true);
  app->failed = app->done = true;
  return 0;
}
static int sample_search_open_(SampleApp *app, SampleModel *model,
                               const TimuiBorlandWorkbenchAction *action,
                               TimuiBorlandWorkbenchOwnedAction **owned) {
  if (app->search.request || app->search.ack_pending || app->modal)
    return 0;
  if (!sample_dialog_(
          app, model, action,
          action->request.search_operation == TIMUI_BORLAND_SEARCH_FIND
              ? (app->run_supported
                     ? SAMPLE_SPAN("Find")
                     : SAMPLE_SPAN("Find: Enter searches / Esc cancels"))
              : (app->run_supported
                     ? SAMPLE_SPAN("Replace")
                     : SAMPLE_SPAN(
                           "Replace query: Enter continues / Esc cancels")),
          false, (TimuiBorlandSpan){NULL, 0}, false))
    return 0;
  app->search.operation = action->request.search_operation;
  app->search.request = *owned;
  *owned = NULL; /* Survives outbox release until completion or cleanup. */
  return 1;
}
static int sample_search_submit_(SampleApp *app, SampleModel *model,
                                 const TimuiBorlandWorkbenchAction *action,
                                 bool accepted) {
  TimuiBorlandTextSnapshot prompt;
  TimuiBorlandSearchCompletion completion = {0};
  TimuiBorlandSearchOutcome outcome;
  SampleSearch *search = &app->search;
  char message[160];
  if (!app->modal || !app->path_document || !search->request ||
      timui_borland_text_snapshot(app->path_document, &prompt) !=
          TIMUI_BORLAND_OK ||
      prompt.length > TURBO_C_PATH_BYTES)
    return 0;
  if (accepted && !search->replacement && !prompt.length) {
    sample_message_(app, "Search query is empty; enter text or Esc to cancel",
                    false);
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  }
  if (accepted && search->operation != TIMUI_BORLAND_SEARCH_FIND &&
      !search->replacement) {
    memcpy(search->query, prompt.bytes.ptr, prompt.length);
    search->query_len = prompt.length;
    search->query[prompt.length] = 0;
    if (!sample_dialog_(
            app, model, action,
            app->run_supported
                ? SAMPLE_SPAN("Replace")
                : SAMPLE_SPAN("Replacement: Enter replaces all / Esc cancels"),
            true, (TimuiBorlandSpan){NULL, 0}, false))
      return 0;
    search->replacement = true;
    return 1;
  }
  completion.expected_current_model_epoch = model->value.epoch;
  completion.barrier_id = model->value.workspace.barrier.id;
  completion.barrier_event_id = action->request.event_id;
  completion.accepted = accepted;
  completion.operation = search->operation == TIMUI_BORLAND_SEARCH_FIND
                             ? TIMUI_BORLAND_SEARCH_FIND
                             : TIMUI_BORLAND_SEARCH_REPLACE_ALL;
  completion.query = search->replacement
                         ? (TimuiBorlandSpan){search->query, search->query_len}
                         : prompt.bytes;
  if (search->replacement)
    completion.replacement = prompt.bytes;
  completion.find_case = TIMUI_BORLAND_FIND_EXACT;
  outcome = timui_borland_workbench_search_complete(
      app->workbench, &search->request, &completion);
  /* Completion consumes on EVERY result. Only this authenticated ACK can
   * retry after OOM; the accepted Search must never be invoked a second time.
   */
  search->ack_pending = true;
  search->ack_owner = app->workbench;
  search->workbench_id = app->workbench_id;
  search->workbench_generation = app->workbench_generation;
  search->barrier_id = completion.barrier_id;
  search->event_id = completion.barrier_event_id;
  if (outcome.result == TIMUI_BORLAND_CANCELLED)
    sample_message_(app, "Cancelled Search", false);
  else if (outcome.result != TIMUI_BORLAND_OK) {
    (void)snprintf(message, sizeof message, "Search refused: %s",
                   timui_borland_error_string(outcome.result));
    sample_message_(app, message, false);
  } else
    sample_message_(app,
                    completion.operation == TIMUI_BORLAND_SEARCH_FIND
                        ? outcome.found ? "Find matched" : "Find: no match"
                        : "Replace All completed (one Undo)",
                    false);
  (void)sample_search_ack_(app);
  return !app->failed;
}

/* Search modal query prompt and find context label painting. */
static void
sample_paint_search_modal_(const SampleApp *app, TimuiCellBuffer *buffer,
                           const TimuiBorlandWindowState *mw,
                           const TimuiBorlandWorkbenchEditorView *mv) {
  if (((*mv).frame_flags & TIMUI_BORLAND_FRAME_CARD) &&
      !mv->options.read_only && mw->rect.h == 7 && mw->rect.w >= 24 &&
      app->search.request) {
    const char *label = app->search.replacement ? "New text:" : "Text to find:";
    if (label) {
      int lx = mw->rect.x + 3;
      int ly = mw->rect.y + 1;
      size_t llen = strlen(label);
      timui_draw_text(buffer, lx, ly, (TimuiStr){label, llen},
                      SAMPLE_CARD_BASE_STYLE);
      timui_draw_text(buffer, lx, ly, (TimuiStr){label, 1},
                      SAMPLE_CARD_HOTKEY_STYLE);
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
                            SAMPLE_CARD_BASE_STYLE);
        }
      }
    }
  }
}
#endif
