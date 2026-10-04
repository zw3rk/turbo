/* Explicit deterministic editing mode. Every edit is native input consumed by
 * the stock facade; receipts follow checks of actual model/file state.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#ifndef TIMUI_BORLAND_SAMPLE_DEMO_H
#define TIMUI_BORLAND_SAMPLE_DEMO_H
static int sample_demo_key_(SampleApp *app, const char *bytes, size_t length) {
  ssize_t n;
  do {
    n = write(app->input_pipe[1], bytes, length);
  } while (n < 0 && errno == EINTR);
  return n >= 0 && (size_t)n == length;
}
static int sample_demo_matches_(SampleApp *app, const char *prefix, bool disk) {
  TimuiBorlandTextSnapshot baseline, current;
  BorlandSampleBytes bytes = BORLAND_SAMPLE_BYTES_INIT;
  size_t n = strlen(prefix);
  int ok;
  if (!app->file_count ||
      timui_borland_text_owned_snapshot(app->demo.baseline, &baseline) !=
          TIMUI_BORLAND_OK ||
      timui_borland_text_snapshot(app->files[0].text, &current) !=
          TIMUI_BORLAND_OK)
    return 0;
  if (disk) {
    if (borland_sample_read_file(app->files[0].path, 0, &bytes) != TURBO_C_OK)
      return 0;
    ok = bytes.len == baseline.length + n &&
         (!n || !memcmp(bytes.ptr, prefix, n)) &&
         (!baseline.length ||
          !memcmp(bytes.ptr + n, baseline.bytes.ptr, baseline.length));
    borland_sample_bytes_free(&bytes);
    return ok;
  }
  return current.length == baseline.length + n &&
         (!n || !memcmp(current.bytes.ptr, prefix, n)) &&
         (!baseline.length ||
          !memcmp(current.bytes.ptr + n, baseline.bytes.ptr, baseline.length));
}
static int sample_demo_shared_(SampleApp *app, const SampleModel *model) {
  TimuiBorlandTextSnapshot source;
  size_t i;
  if (model->value.view_count != 2 || model->value.document_count != 1 ||
      !app->file_count ||
      timui_borland_text_snapshot(app->files[0].text, &source) !=
          TIMUI_BORLAND_OK)
    return 0;
  for (i = 0; i < model->value.view_count; ++i)
    if (model->views[i].state.document_id != source.document_id ||
        model->views[i].state.document_generation != source.generation ||
        model->views[i].state.revision != source.revision)
      return 0;
  return 1;
}
static int sample_demo_send_(SampleApp *app, const char *keys) {
  if (!app->demo.sent) {
    if (!sample_demo_key_(app, keys, strlen(keys)))
      return 0;
    app->demo.sent = true;
  }
  return 1;
}
static void sample_demo_next_(SampleApp *app) {
  ++app->demo.stage;
  app->demo.sent = false;
}
static int sample_demo_step_(SampleApp *app) {
  SampleModel model;
  TimuiBorlandTextSnapshot source;
  size_t i;
  if (!app->args.demo || app->done)
    return 1;
  if (timui_now_ms() - app->demo.started > 8000 || !sample_model_(app, &model))
    return 0;
  switch (app->demo.stage) {
  case 0:
    if (!sample_demo_shared_(app, &model) ||
        timui_borland_text_snapshot(app->files[0].text, &source) !=
            TIMUI_BORLAND_OK ||
        timui_borland_text_snapshot_own(
            &app->context, &source, &app->demo.baseline) != TIMUI_BORLAND_OK ||
        timui_ui_resize(app->ui, 3, 2) != TIMUI_OK)
      return 0;
    app->demo.open = 1;
    sample_demo_next_(app);
    break;
  case 1:
    if (app->desktop.w != 3 || app->desktop.h != 1)
      break;
    for (i = 0; i < model.value.workspace.window_count; ++i) {
      TimuiRect r = model.windows[i].rect;
      if (r.w < 0 || r.h < 0 || r.x < app->desktop.x || r.y < app->desktop.y ||
          r.x + r.w > app->desktop.x + app->desktop.w ||
          r.y + r.h > app->desktop.y + app->desktop.h)
        return 0;
    }
    app->demo.tiny = 1;
    if (timui_ui_resize(app->ui, 80, 24) != TIMUI_OK)
      return 0;
    sample_demo_next_(app);
    break;
  case 2:
    if (app->desktop.w != 80)
      break;
    if (!sample_demo_send_(app, "Z"))
      return 0;
    if (sample_demo_matches_(app, "Z", false)) {
      ++app->demo.edit;
      sample_demo_next_(app);
    }
    break;
  case 3:
    if (!sample_demo_send_(app, "\033[23~"))
      return 0;
    if (sample_demo_matches_(app, "", false)) {
      ++app->demo.undo;
      sample_demo_next_(app);
    }
    break;
  case 4:
    if (!sample_demo_send_(app, "\033[24~"))
      return 0;
    if (sample_demo_matches_(app, "Z", false)) {
      ++app->demo.redo;
      sample_demo_next_(app);
    }
    break;
  case 5:
    if (!sample_demo_send_(app, "\033OQ"))
      return 0;
    if (app->demo.save == 1 && sample_demo_matches_(app, "Z", true) &&
        !timui_borland_text_dirty(app->files[0].text))
      sample_demo_next_(app);
    break;
  case 6:
    if (!sample_demo_send_(app, "\033[17~\033[HQ"))
      return 0;
    if (sample_demo_matches_(app, "QZ", false)) {
      if (!sample_demo_shared_(app, &model))
        return 0;
      ++app->demo.edit;
      app->demo.shared = 1;
      sample_demo_next_(app);
    }
    break;
  case 7:
    if (!sample_demo_send_(app, "\033OQ"))
      return 0;
    if (app->demo.save == 2 && sample_demo_matches_(app, "QZ", true) &&
        !timui_borland_text_dirty(app->files[0].text))
      sample_demo_next_(app);
    break;
  case 8:
    if (!sample_demo_send_(app, "\033[13;3~"))
      return 0;
    if (app->demo.close == 1 && model.value.view_count == 1 &&
        app->file_count == 1)
      sample_demo_next_(app);
    break;
  case 9:
    if (!sample_demo_send_(app, "\033[21~fr"))
      return 0;
    if (app->demo.reopen == 1 && sample_demo_matches_(app, "QZ", false) &&
        app->files[0].generation == 2 &&
        !timui_borland_text_dirty(app->files[0].text))
      sample_demo_next_(app);
    break;
  case 10:
    if (!app->turbo) {
      app->demo.stage = 12;
      app->demo.sent = false;
    } else if (sample_demo_send_(app, "\033[20~") && app->compile_tag.valid)
      sample_demo_next_(app);
    else if (!app->demo.sent)
      return 0;
    break;
  case 11:
    if (app->args.cancel_compile && app->tool_len && !app->demo.sent &&
        !sample_demo_send_(app, "\033[21~\033[Acc"))
      return 0;
    if (app->compile_finished) {
      if (sample_compile_stale_(app) ||
          (app->compile_outcome != TURBO_C_JOB_CANCELLED &&
           (app->compile_outcome != TURBO_C_JOB_EXITED ||
            app->compile_exit != 0)))
        app->failed = true;
      sample_demo_next_(app);
    }
    break;
  case 12:
    if (!sample_demo_send_(app, app->turbo && app->tool_visible
                                    ? "\033[17~\033[13;3~\033[13;3~"
                                    : "\033[13;3~"))
      return 0;
    break;
  default:
    return 0;
  }
  return 1;
}
#endif
