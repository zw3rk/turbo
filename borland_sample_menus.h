/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
 * The sample graph is immutable. Configure owns a copy of every definition. */
#ifndef TIMUI_BORLAND_SAMPLE_MENUS_H
#define TIMUI_BORLAND_SAMPLE_MENUS_H
static void sample_menu_config_(const SampleApp *app,
                                TimuiBorlandWorkbenchEditorConfig *config) {
  static const TimuiBorlandMenuEntry root[] = {
      {0, 2, SAMPLE_SPAN("File"), 'f', false},
      {0, 3, SAMPLE_SPAN("Edit"), 'e', false},
      {0, 4, SAMPLE_SPAN("Search"), 's', false},
      {0, 7, SAMPLE_SPAN("Compile"), 'c', false},
      {0, 5, SAMPLE_SPAN("Window"), 'w', false},
      {0, 6, SAMPLE_SPAN("Help"), 'h', false}};
  static const TimuiBorlandMenuEntry root_sys_unicode[] = {
      {0, 8, SAMPLE_SPAN("\342\211\241"), ' ', false},
      {0, 2, SAMPLE_SPAN("File"), 'f', false},
      {0, 3, SAMPLE_SPAN("Edit"), 'e', false},
      {0, 4, SAMPLE_SPAN("Search"), 's', false},
      {0, 7, SAMPLE_SPAN("Compile"), 'c', false},
      {0, 5, SAMPLE_SPAN("Window"), 'w', false},
      {0, 6, SAMPLE_SPAN("Help"), 'h', false}};
  static const TimuiBorlandMenuEntry root_sys_ascii[] = {
      {0, 8, SAMPLE_SPAN("="), ' ', false},
      {0, 2, SAMPLE_SPAN("File"), 'f', false},
      {0, 3, SAMPLE_SPAN("Edit"), 'e', false},
      {0, 4, SAMPLE_SPAN("Search"), 's', false},
      {0, 7, SAMPLE_SPAN("Compile"), 'c', false},
      {0, 5, SAMPLE_SPAN("Window"), 'w', false},
      {0, 6, SAMPLE_SPAN("Help"), 'h', false}};
  static const TimuiBorlandMenuEntry sys[] = {
      {SAMPLE_ABOUT, 0, {NULL, 0}, 0, false},
      {0, 0, {NULL, 0}, 0, true},
      {SAMPLE_CONFIGURE_ED, 0, {NULL, 0}, 0, false},
      {0, 0, {NULL, 0}, 0, true},
      {SAMPLE_QUIT, 0, {NULL, 0}, 0, false}};
  static const TimuiBorlandMenuEntry file[] = {
      {SAMPLE_OPEN, 0, {NULL, 0}, 0, false},
      {TIMUI_BORLAND_COMMAND_SAVE, 0, {NULL, 0}, 0, false},
      {SAMPLE_SAVE_AS, 0, {NULL, 0}, 0, false},
      {SAMPLE_REOPEN, 0, {NULL, 0}, 0, false},
      {TIMUI_BORLAND_COMMAND_CLOSE, 0, {NULL, 0}, 0, false},
      {0, 0, {NULL, 0}, 0, true},
      {SAMPLE_QUIT, 0, {NULL, 0}, 0, false}};
  static const TimuiBorlandMenuEntry edit[] = {
      {TIMUI_BORLAND_COMMAND_UNDO, 0, {NULL, 0}, 0, false},
      {TIMUI_BORLAND_COMMAND_REDO, 0, {NULL, 0}, 0, false},
      {0, 0, {NULL, 0}, 0, true},
      {TIMUI_BORLAND_COMMAND_COPY, 0, {NULL, 0}, 0, false},
      {TIMUI_BORLAND_COMMAND_CUT, 0, {NULL, 0}, 0, false},
      {TIMUI_BORLAND_COMMAND_PASTE, 0, {NULL, 0}, 0, false}};
  static const TimuiBorlandMenuEntry search[] = {
      {TIMUI_BORLAND_COMMAND_FIND, 0, {NULL, 0}, 0, false},
      {TIMUI_BORLAND_COMMAND_REPLACE, 0, {NULL, 0}, 0, false}};
  static const TimuiBorlandMenuEntry search_sys[] = {
      {TIMUI_BORLAND_COMMAND_FIND, 0, {NULL, 0}, 0, false},
      {TIMUI_BORLAND_COMMAND_REPLACE, 0, {NULL, 0}, 0, false},
      {0, 0, {NULL, 0}, 0, true},
      {SAMPLE_OUTLINE, 0, {NULL, 0}, 0, false},
      {SAMPLE_GOTO_DEF, 0, {NULL, 0}, 0, false},
      {SAMPLE_HOVER, 0, {NULL, 0}, 0, false},
      {SAMPLE_COMPLETE, 0, {NULL, 0}, 0, false}};
  static const TimuiBorlandMenuEntry window[] = {
      {TIMUI_BORLAND_COMMAND_FILES, 0, {NULL, 0}, 0, false},
      {TIMUI_BORLAND_COMMAND_NEXT_WINDOW, 0, {NULL, 0}, 0, false},
      {TIMUI_BORLAND_COMMAND_PREVIOUS_WINDOW, 0, {NULL, 0}, 0, false},
      {TIMUI_BORLAND_COMMAND_ZOOM, 0, {NULL, 0}, 0, false},
      {0, 0, {NULL, 0}, 0, true},
      {TIMUI_BORLAND_COMMAND_TILE, 0, {NULL, 0}, 0, false},
      {TIMUI_BORLAND_COMMAND_CASCADE, 0, {NULL, 0}, 0, false},
      {SAMPLE_STACK, 0, {NULL, 0}, 0, false},
      {0, 0, {NULL, 0}, 0, true},
      {SAMPLE_DOCK_LEFT, 0, {NULL, 0}, 0, false},
      {SAMPLE_DOCK_RIGHT, 0, {NULL, 0}, 0, false},
      {SAMPLE_DOCK_BOTTOM, 0, {NULL, 0}, 0, false}};
  static const TimuiBorlandMenuEntry help[] = {
      {SAMPLE_HELP, 0, {NULL, 0}, 0, false},
      {SAMPLE_ASK_ED, 0, {NULL, 0}, 0, false},
      {SAMPLE_CONFIGURE_ED, 0, {NULL, 0}, 0, false},
      {0, 0, {NULL, 0}, 0, true},
      {SAMPLE_ABOUT, 0, {NULL, 0}, 0, false}};
  static const TimuiBorlandMenuEntry help_sys[] = {
      {SAMPLE_HELP, 0, {NULL, 0}, 0, false},
      {SAMPLE_ASK_ED, 0, {NULL, 0}, 0, false}};
  static const TimuiBorlandMenuEntry compile[] = {
      {SAMPLE_COMPILE, 0, {NULL, 0}, 0, false},
      {SAMPLE_RUN, 0, {NULL, 0}, 0, false},
      {SAMPLE_CANCEL, 0, {NULL, 0}, 0, false}};
  static const TimuiBorlandMenuEntry compile_sys[] = {
      {SAMPLE_COMPILE, 0, {NULL, 0}, 0, false},
      {SAMPLE_RUN, 0, {NULL, 0}, 0, false},
      {SAMPLE_CANCEL, 0, {NULL, 0}, 0, false},
      {0, 0, {NULL, 0}, 0, true},
      {SAMPLE_DBG_BREAKPOINT, 0, {NULL, 0}, 0, false},
      {SAMPLE_DBG_STEP_OVER, 0, {NULL, 0}, 0, false},
      {SAMPLE_DBG_STEP_INTO, 0, {NULL, 0}, 0, false},
      {SAMPLE_DBG_RUN_CURSOR, 0, {NULL, 0}, 0, false}};
  static const TimuiBorlandMenuDefinition menus[] = {
      {1, root, sizeof root / sizeof root[0]},
      {2, file, sizeof file / sizeof file[0]},
      {3, edit, sizeof edit / sizeof edit[0]},
      {4, search, sizeof search / sizeof search[0]},
      {5, window, sizeof window / sizeof window[0]},
      {6, help, sizeof help / sizeof help[0]},
      {7, compile, sizeof compile / sizeof compile[0]}};
  static const TimuiBorlandMenuDefinition menus_sys_unicode[] = {
      {1, root_sys_unicode,
       sizeof root_sys_unicode / sizeof root_sys_unicode[0]},
      {2, file, sizeof file / sizeof file[0]},
      {3, edit, sizeof edit / sizeof edit[0]},
      {4, search_sys, sizeof search_sys / sizeof search_sys[0]},
      {5, window, sizeof window / sizeof window[0]},
      {6, help_sys, sizeof help_sys / sizeof help_sys[0]},
      {7, compile_sys, sizeof compile_sys / sizeof compile_sys[0]},
      {8, sys, sizeof sys / sizeof sys[0]}};
  static const TimuiBorlandMenuDefinition menus_sys_ascii[] = {
      {1, root_sys_ascii, sizeof root_sys_ascii / sizeof root_sys_ascii[0]},
      {2, file, sizeof file / sizeof file[0]},
      {3, edit, sizeof edit / sizeof edit[0]},
      {4, search_sys, sizeof search_sys / sizeof search_sys[0]},
      {5, window, sizeof window / sizeof window[0]},
      {6, help_sys, sizeof help_sys / sizeof help_sys[0]},
      {7, compile_sys, sizeof compile_sys / sizeof compile_sys[0]},
      {8, sys, sizeof sys / sizeof sys[0]}};
  if (app && (app->tty_session || app->run_supported)) {
    config->menus = app->args.ascii ? menus_sys_ascii : menus_sys_unicode;
    config->menu_count = sizeof menus_sys_unicode / sizeof menus_sys_unicode[0];
  } else {
    config->menus = menus;
    config->menu_count = sizeof menus / sizeof menus[0];
  }
  config->menu_root_id = 1;
  config->menu_bar = true;
}
#endif
