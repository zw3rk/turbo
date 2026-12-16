/* Sample-only Run lifecycle. The workbench owns documents/history/clipboard;
 * terminal handoff closes only the native UI and later opens a fresh owner.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#ifndef TIMUI_BORLAND_SAMPLE_RUN_H
#define TIMUI_BORLAND_SAMPLE_RUN_H
static int sample_ui_attach_(SampleApp *app) {
  TimuiTheme theme = sample_theme_build_(app->theme_id);
  TimuiBorlandAppearance appearance = timui_borland_appearance(app->args.ascii);
  TimuiResult result;
  if (app->run_supported) {
    appearance.parts[TIMUI_BORLAND_PART_TITLE_ACTIVE].padding = 1;
    appearance.parts[TIMUI_BORLAND_PART_TITLE_INACTIVE].padding = 1;
  }
  sample_theme_apply_appearance_(app, &theme, &appearance);
  app->theme = theme;
  result = app->ui ? TIMUI_OK : TIMUI_ERR_INVALID_ARGUMENT;
  if (result != TIMUI_OK ||
      timui_routed_input_configure(app->ui, true) != TIMUI_OK ||
      timui_borland_style_install(&app->context, app->ui, &app->style, &theme,
                                  &appearance, NULL, 1,
                                  NULL) != TIMUI_BORLAND_OK) {
    sample_message_(app, "Native UI open or style installation failed", true);
    return 0;
  }
  if (app->workbench) {
    app->editor_config.style = app->style;
    if (!sample_refresh_files_(app)) {
      sample_message_(app, "Run return: editor configuration failed", true);
      return 0;
    }
  }
  app->terminal_w = app->terminal_h = 0;
  app->terminal_px_w = app->terminal_px_h = 0;
  return 1;
}
static int sample_ui_open_(SampleApp *app, const TimuiConfig *config,
                           const TimuiOutputOptions *output) {
  TimuiResult result =
      timui_open_bounded(config, output, timui_now_ms() + 1000, &app->ui);
  if (result != TIMUI_OK && result != TIMUI_ERR_WOULD_BLOCK) {
    sample_message_(app, "Native UI open or style installation failed", true);
    return 0;
  }
  if (!sample_ui_attach_(app))
    return 0;
  if (app->run_supported && config->output_fd >= 0)
    (void)write(config->output_fd, "\x1b[?1036h\x1b[?1039h", 16);
  timui_full_redraw(app->ui);
  return 1;
}
/* Called after a normal public frame: queued edits and paste receipts settle
 * before destroying the routed owner. Recheck event-time identity here, after
 * reducing input that arrived while the compiler ran. */
static int sample_run_prepare_(SampleApp *app) {
  TimuiInputStatus input;
  TimuiBorlandWorkbenchModel pending;
  SampleModel model;
  struct stat info;
  if (app->done)
    return 1;
  if (timui_input_status(app->ui, &input) != TIMUI_OK ||
      timui_borland_workbench_snapshot(app->workbench, &pending) !=
          TIMUI_BORLAND_OK)
    return 0;
  if (app->retry || app->proposal || app->paste_receipt.paste_id ||
      input.queued || input.maintenance_pending || pending.paste.active ||
      pending.paste.draining || app->search.request || app->search.ack_pending)
    return 1;
  if (sample_compile_stale_(app)) {
    sample_message_(app, "Run cancelled: source changed", false);
    sample_run_artifact_remove_(app);
    app->run_phase = SAMPLE_RUN_IDLE;
    return 1;
  }
  {
    /* CABOL-family languages never take the terminal handoff: their run
     * verbs emit text into the tool window and produce no executable. */
    const SampleLanguageProfile *lang =
        sample_app_language_(app, app->file_count ? app->files[0].path : NULL);
    if (lang && lang->compile_verb) {
      sample_message_(app, "Run: language CLI output shown in tool window",
                      false);
      app->run_phase = SAMPLE_RUN_IDLE;
      return 1;
    }
  }
  if (lstat(app->run_executable, &info) < 0 || !S_ISREG(info.st_mode) ||
      access(app->run_executable, X_OK) < 0) {
    sample_message_(app, "Run refused: compiler produced no executable", true);
    sample_run_artifact_remove_(app);
    app->run_phase = SAMPLE_RUN_IDLE;
    return 1;
  }
  if (!sample_model_(app, &model))
    return 0;
  model.value.workspace.popup_scope = 0;
  if (model.value.workspace.capture.kind != TIMUI_BORLAND_GESTURE_NONE) {
    /* Cancel private drag/repeat state while the old model owns the gesture.
     * Its tombstone belongs to the old parser, not the fresh routed owner. */
    model.value.workspace.capture.kind = TIMUI_BORLAND_GESTURE_CANCELLED;
    if (timui_borland_workbench_editor_replace(app->workbench, &model.value) !=
        TIMUI_BORLAND_OK)
      return 0;
    /* Accepted replacement expires nested title borrows from the old model. */
    if (!sample_model_(app, &model))
      return 0;
  }
  memset(&model.value.workspace.capture, 0,
         sizeof model.value.workspace.capture);
  if (timui_borland_workbench_editor_replace(app->workbench, &model.value) !=
      TIMUI_BORLAND_OK)
    return 0;
  timui_borland_workbench_proposal_release(&app->proposal);
  app->run_phase = SAMPLE_RUN_CLOSING;
  return 1;
}
static void sample_run_status_(SampleApp *app) {
  if (app->run.exec_error || app->run.job.outcome == TURBO_C_JOB_IO_FAILED)
    sample_message_(app, "Run execution failed", true);
  else if (app->run.job.outcome == TURBO_C_JOB_CANCELLED)
    sample_message_(app, "Run cancelled", false);
  else {
    char message[128];
    (void)snprintf(message, sizeof message,
                   app->run.job.term_signal ? "Run signal: %d"
                                            : "Run exited: %d",
                   app->run.job.term_signal ? app->run.job.term_signal
                                            : app->run.job.exit_code);
    sample_message_(app, message, false);
  }
}
static int sample_run_resume_(SampleApp *app, const TimuiConfig *config,
                              const TimuiOutputOptions *output) {
  if (turbo_c_run_release(&app->run) != TURBO_C_OK) {
    sample_message_(app, "Run return: terminal restoration failed", true);
    return 0;
  }
  sample_run_artifact_remove_(app);
  app->run_phase = SAMPLE_RUN_IDLE;
  return sample_stop || sample_ui_open_(app, config, output);
}
/* No UI frames or input publication while the child owns the terminal. Each
 * tick is nonblocking; child group lifetime stays owned through reap. */
static int sample_run_step_(SampleApp *app, const TimuiConfig *config,
                            const TimuiOutputOptions *output) {
  if (app->run_phase == SAMPLE_RUN_CLOSING) {
    if (app->run_supported && config->output_fd >= 0)
      (void)write(config->output_fd, "\x1b[?1039l\x1b[?1036l", 16);
    TimuiResult closed = timui_close_result(app->ui, timui_now_ms());
    TurboCResult started;
    if (closed == TIMUI_ERR_WOULD_BLOCK)
      return 1;
    if (closed != TIMUI_OK || timui_close_release(&app->ui) != TIMUI_OK) {
      sample_message_(app, "Run handoff: UI close failed", true);
      return 0;
    }
    started = turbo_c_run_start(&app->run, app->run_executable, timui_now_ms());
    if (started != TURBO_C_OK && app->run.job.state == TURBO_C_JOB_IDLE) {
      sample_message_(app, "Run execution failed", true);
      return sample_run_resume_(app, config, output);
    }
    app->run_phase = SAMPLE_RUN_RUNNING;
  }
  if (app->run_phase == SAMPLE_RUN_RUNNING) {
    TurboCResult progress = turbo_c_run_poll(&app->run, timui_now_ms());
    if (app->run.job.state != TURBO_C_JOB_DONE)
      return 1;
    if (progress != TURBO_C_OK) {
      sample_message_(app, "Run return: terminal restoration failed", true);
      return 0;
    }
    sample_run_status_(app);
    if (turbo_c_run_prompt_begin(&app->run, app->status) != TURBO_C_OK) {
      sample_message_(app, "Run return: user-screen prompt failed", true);
      return 0;
    }
    app->run_phase = SAMPLE_RUN_USER_SCREEN;
  }
  if (app->run_phase == SAMPLE_RUN_USER_SCREEN) {
    int acknowledged = 0;
    if (turbo_c_run_prompt_poll(&app->run, &acknowledged) != TURBO_C_OK) {
      sample_message_(app, "Run return: user-screen input failed", true);
      return 0;
    }
    if (acknowledged)
      return sample_run_resume_(app, config, output);
  }
  return 1;
}
static void sample_run_cleanup_(SampleApp *app) {
#ifdef TURBO_C_NO_HOST
  app->run_phase = SAMPLE_RUN_IDLE;
  sample_run_artifact_remove_(app);
#else
  if (app->run.job.state != TURBO_C_JOB_IDLE) {
    (void)turbo_c_job_cancel(&app->run.job, timui_now_ms());
    while (app->run.job.state != TURBO_C_JOB_DONE) {
      (void)turbo_c_run_poll(&app->run, timui_now_ms());
      if (app->run.job.state != TURBO_C_JOB_DONE)
        (void)poll(NULL, 0, 16);
    }
    if (turbo_c_run_release(&app->run) != TURBO_C_OK) {
      sample_message_(app, "Run shutdown: terminal restoration failed", true);
      app->failed = true;
    }
  }
  sample_run_artifact_remove_(app);
#endif
}
#endif
