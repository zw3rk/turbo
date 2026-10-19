/* Immutable menu hierarchy, command specifications, and shortcut keybindings.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#ifndef TIMUI_BORLAND_SAMPLE_MENUS_H
#define TIMUI_BORLAND_SAMPLE_MENUS_H
static void sample_menu_config_(const SampleApp *app,
                                TimuiBorlandWorkbenchEditorConfig *config) {
#define SAMPLE_SYS_ROOT_ITEMS_                                                 \
  {0, 2, SAMPLE_SPAN("File"), 'f', false},                                     \
      {0, 3, SAMPLE_SPAN("Edit"), 'e', false},                                 \
      {0, 4, SAMPLE_SPAN("Search"), 's', false},                               \
      {0, 9, SAMPLE_SPAN("LSP"), 'l', false},                                  \
      {0, 7, SAMPLE_SPAN("Compile"), 'c', false},                              \
      {0, 5, SAMPLE_SPAN("Window"), 'w', false}, {                             \
    0, 6, SAMPLE_SPAN("Help"), 'h', false                                      \
  }

  static const TimuiBorlandMenuEntry root_classic[] = {
      {0, 2, SAMPLE_SPAN("File"), 'f', false},
      {0, 3, SAMPLE_SPAN("Edit"), 'e', false},
      {0, 4, SAMPLE_SPAN("Search"), 's', false},
      {0, 7, SAMPLE_SPAN("Compile"), 'c', false},
      {0, 5, SAMPLE_SPAN("Window"), 'w', false},
      {0, 6, SAMPLE_SPAN("Help"), 'h', false}};
  static const TimuiBorlandMenuEntry root_sys_unicode[] = {
      {0, 8, SAMPLE_SPAN("\342\211\241"), ' ', false}, SAMPLE_SYS_ROOT_ITEMS_};
  static const TimuiBorlandMenuEntry root_sys_ascii[] = {
      {0, 8, SAMPLE_SPAN("="), ' ', false}, SAMPLE_SYS_ROOT_ITEMS_};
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
  static const TimuiBorlandMenuEntry search_sys[] = {
      {TIMUI_BORLAND_COMMAND_FIND, 0, {NULL, 0}, 0, false},
      {TIMUI_BORLAND_COMMAND_REPLACE, 0, {NULL, 0}, 0, false}};
  static const TimuiBorlandMenuEntry lsp_sys[] = {
      {SAMPLE_QUICK_FIX, 0, {NULL, 0}, 0, false},
      {0, 0, {NULL, 0}, 0, true},
      {SAMPLE_HOVER, 0, {NULL, 0}, 0, false},
      {SAMPLE_GOTO_DEF, 0, {NULL, 0}, 0, false},
      {SAMPLE_COMPLETE, 0, {NULL, 0}, 0, false},
      {SAMPLE_OUTLINE, 0, {NULL, 0}, 0, false}};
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
      {1, root_classic, sizeof root_classic / sizeof root_classic[0]},
      {2, file, sizeof file / sizeof file[0]},
      {3, edit, sizeof edit / sizeof edit[0]},
      {4, search_sys, sizeof search_sys / sizeof search_sys[0]},
      {5, window, sizeof window / sizeof window[0]},
      {6, help, sizeof help / sizeof help[0]},
      {7, compile_sys, 3}};
  static TimuiBorlandMenuDefinition menus_sys[] = {
      {1, root_sys_unicode,
       sizeof root_sys_unicode / sizeof root_sys_unicode[0]},
      {2, file, sizeof file / sizeof file[0]},
      {3, edit, sizeof edit / sizeof edit[0]},
      {4, search_sys, sizeof search_sys / sizeof search_sys[0]},
      {5, window, sizeof window / sizeof window[0]},
      {6, help, 2},
      {7, compile_sys, sizeof compile_sys / sizeof compile_sys[0]},
      {8, sys, sizeof sys / sizeof sys[0]},
      {9, lsp_sys, sizeof lsp_sys / sizeof lsp_sys[0]}};
  if (app && (app->tty_session || app->run_supported)) {
    menus_sys[0].entries =
        (app && app->args.ascii) ? root_sys_ascii : root_sys_unicode;
    config->menus = menus_sys;
    config->menu_count = sizeof menus_sys / sizeof menus_sys[0];
  } else {
    config->menus = menus;
    config->menu_count = sizeof menus / sizeof menus[0];
  }
  config->menu_root_id = 1;
  config->menu_bar = true;
#undef SAMPLE_SYS_ROOT_ITEMS_

#define SAMPLE_APP_CMD_(id, lbl, desc, key, acc)                               \
  {{(id), SAMPLE_SPAN(lbl), (desc), (key), (acc)},                             \
   TIMUI_BORLAND_SEMANTIC_APPLICATION,                                         \
   TIMUI_BORLAND_EDITOR_NONE,                                                  \
   true}
#define SAMPLE_SAVE_CMD_(id, lbl, desc, key, acc)                              \
  {                                                                            \
    {(id), SAMPLE_SPAN(lbl), (desc), (key), (acc)},                            \
        TIMUI_BORLAND_SEMANTIC_SAVE, TIMUI_BORLAND_EDITOR_NONE, false          \
  }
  static const TimuiBorlandWorkbenchCommand commands[] = {
      SAMPLE_APP_CMD_(SAMPLE_OPEN, "Open file",
                      SAMPLE_SPAN("Open a path in a new window"),
                      SAMPLE_SPAN("F3"), 'O'),
      SAMPLE_APP_CMD_(SAMPLE_REOPEN, "Reopen file",
                      SAMPLE_SPAN("Reload the current saved path"),
                      ((TimuiBorlandSpan){NULL, 0}), 'R'),
      SAMPLE_APP_CMD_(SAMPLE_QUIT, "Quit", SAMPLE_SPAN("Close the application"),
                      SAMPLE_SPAN("Alt-X"), 'X'),
      SAMPLE_SAVE_CMD_(SAMPLE_COMPILE, "Make",
                       SAMPLE_SPAN("Save then compile and link"),
                       SAMPLE_SPAN("F9"), 'M'),
      SAMPLE_SAVE_CMD_(SAMPLE_RUN, "Run",
                       SAMPLE_SPAN("Save, build and run with terminal input"),
                       SAMPLE_SPAN("Ctrl-F9"), 'R'),
      {{SAMPLE_CANCEL,
        SAMPLE_SPAN("Cancel compiler"),
        SAMPLE_SPAN("Cancel and reap the compiler group"),
        {NULL, 0},
        'C'},
       TIMUI_BORLAND_SEMANTIC_APPLICATION,
       TIMUI_BORLAND_EDITOR_NONE,
       false},
      SAMPLE_APP_CMD_(SAMPLE_OPEN_ACCEPT, "Accept path",
                      SAMPLE_SPAN("Open the entered path"),
                      SAMPLE_SPAN("Enter"), 'A'),
      SAMPLE_APP_CMD_(SAMPLE_MODAL_CANCEL, "Cancel path",
                      SAMPLE_SPAN("Dismiss the path dialog"),
                      SAMPLE_SPAN("Esc"), 'D'),
      SAMPLE_APP_CMD_(SAMPLE_HELP, "Help",
                      SAMPLE_SPAN("Show sample commands and available keys"),
                      SAMPLE_SPAN("F1"), 'H'),
      SAMPLE_APP_CMD_(SAMPLE_SAVE_AS, "Save As...",
                      SAMPLE_SPAN("Save the current buffer under another path"),
                      ((TimuiBorlandSpan){NULL, 0}), 'A'),
      SAMPLE_APP_CMD_(SAMPLE_STACK, "Stack",
                      SAMPLE_SPAN("Overlap all windows in a stack"),
                      ((TimuiBorlandSpan){NULL, 0}), 'S'),
      SAMPLE_APP_CMD_(SAMPLE_DOCK_LEFT, "Workspace",
                      SAMPLE_SPAN("Show or hide the Workspace dock"),
                      SAMPLE_SPAN("Alt-0"), 'W'),
      SAMPLE_APP_CMD_(SAMPLE_DOCK_RIGHT, "Ed",
                      SAMPLE_SPAN("Show or hide the Ed dock"),
                      SAMPLE_SPAN("Alt-1"), 'E'),
      SAMPLE_APP_CMD_(SAMPLE_DOCK_BOTTOM, "Messages",
                      SAMPLE_SPAN("Show or hide the Message dock"),
                      SAMPLE_SPAN("Alt-M"), 'M'),
      SAMPLE_APP_CMD_(SAMPLE_ABOUT, "About...",
                      SAMPLE_SPAN("Show version and copyright information"),
                      ((TimuiBorlandSpan){NULL, 0}), 'A'),
      SAMPLE_APP_CMD_(SAMPLE_ASK_ED, "Ask Ed...",
                      SAMPLE_SPAN("Ask OpenCode Ed (deepseek-v4.1-flash-free)"),
                      SAMPLE_SPAN("Alt-A"), 'K'),
      SAMPLE_APP_CMD_(
          SAMPLE_CONFIGURE_ED, "Configure Ed...",
          SAMPLE_SPAN("Configure Ed AI provider, endpoint, and model"),
          ((TimuiBorlandSpan){NULL, 0}), 'C'),
      SAMPLE_APP_CMD_(SAMPLE_COMPLETE, "Complete Symbol",
                      SAMPLE_SPAN("Show LSP / symbol auto-completion popup"),
                      SAMPLE_SPAN("Ctrl-Space"), 'L'),
      SAMPLE_APP_CMD_(SAMPLE_GOTO_DEF, "Go to Definition",
                      SAMPLE_SPAN("Jump to symbol definition via AST / LSP"),
                      SAMPLE_SPAN("Alt-G"), 'G'),
      SAMPLE_APP_CMD_(SAMPLE_HOVER, "Hover Info",
                      SAMPLE_SPAN("Show type and signature info at cursor"),
                      SAMPLE_SPAN("Alt-I"), 'I'),
      SAMPLE_APP_CMD_(SAMPLE_OUTLINE, "Symbol Outline...",
                      SAMPLE_SPAN("Browse AST functions, structs, and macros"),
                      SAMPLE_SPAN("Alt-O"), 'O'),
      SAMPLE_APP_CMD_(SAMPLE_DBG_BREAKPOINT, "Toggle Breakpoint",
                      SAMPLE_SPAN("Toggle debugger breakpoint on current line"),
                      SAMPLE_SPAN("Ctrl-F8"), 'B'),
      SAMPLE_SAVE_CMD_(SAMPLE_DBG_STEP_OVER, "Step Over",
                       SAMPLE_SPAN("Save, build and step over in debugger"),
                       SAMPLE_SPAN("F8"), 'S'),
      SAMPLE_SAVE_CMD_(SAMPLE_DBG_STEP_INTO, "Trace Into",
                       SAMPLE_SPAN("Save, build and trace into in debugger"),
                       SAMPLE_SPAN("F7"), 'T'),
      SAMPLE_SAVE_CMD_(SAMPLE_DBG_RUN_CURSOR, "Go to Cursor",
                       SAMPLE_SPAN("Save, build and run to cursor in debugger"),
                       SAMPLE_SPAN("F4"), 'U'),
      SAMPLE_APP_CMD_(SAMPLE_CONSOLE, "Drop-Down ~I~RC Console",
                      SAMPLE_SPAN("Toggle drop-down language IRC console"),
                      SAMPLE_SPAN("F12"), 'I'),
      SAMPLE_APP_CMD_(SAMPLE_QUICK_FIX, "~Q~uick Fix",
                      SAMPLE_SPAN("Apply LSP codeAction quick-fix on line"),
                      SAMPLE_SPAN("Alt-."), 'Q')};
#undef SAMPLE_APP_CMD_
#undef SAMPLE_SAVE_CMD_
  static const TimuiBorlandBinding bindings[] = {
      {SAMPLE_HELP, 0, TIMUI_KEY_F1, 0, 0, false},
      {SAMPLE_OPEN, 0, TIMUI_KEY_F3, 0, 0, false},
      {SAMPLE_QUIT, 0, TIMUI_KEY_UNKNOWN, 'x', TIMUI_MOD_ALT, false},
      {SAMPLE_DOCK_LEFT, 0, TIMUI_KEY_UNKNOWN, '0', TIMUI_MOD_ALT, false},
      {SAMPLE_DOCK_RIGHT, 0, TIMUI_KEY_UNKNOWN, '1', TIMUI_MOD_ALT, false},
      {SAMPLE_ASK_ED, 0, TIMUI_KEY_UNKNOWN, 'a', TIMUI_MOD_ALT, false},
      {SAMPLE_DOCK_BOTTOM, 0, TIMUI_KEY_UNKNOWN, 'm', TIMUI_MOD_ALT, false},
      {TIMUI_BORLAND_COMMAND_NEXT_WINDOW, 0, TIMUI_KEY_UNKNOWN, 'n',
       TIMUI_MOD_ALT, false},
      {SAMPLE_COMPILE, 0, TIMUI_KEY_F9, 0, 0, false},
      {SAMPLE_COMPILE, 0, TIMUI_KEY_F9, 0, TIMUI_MOD_ALT, false},
      {SAMPLE_RUN, 0, TIMUI_KEY_F9, 0, TIMUI_MOD_CTRL, false},
      {SAMPLE_OPEN_ACCEPT, 2, TIMUI_KEY_ENTER, 0, 0, false},
      {SAMPLE_MODAL_CANCEL, 2, TIMUI_KEY_ESCAPE, 0, 0, false},
      {TIMUI_BORLAND_COMMAND_UNDO, 0, TIMUI_KEY_F11, 0, 0, false},
      {TIMUI_BORLAND_COMMAND_REDO, 0, TIMUI_KEY_F12, 0, 0, false},
      {SAMPLE_OUTLINE, 0, TIMUI_KEY_UNKNOWN, 'o', TIMUI_MOD_ALT, false},
      {SAMPLE_GOTO_DEF, 0, TIMUI_KEY_UNKNOWN, 'g', TIMUI_MOD_ALT, false},
      {SAMPLE_HOVER, 0, TIMUI_KEY_UNKNOWN, 'i', TIMUI_MOD_ALT, false},
      {SAMPLE_QUICK_FIX, 0, TIMUI_KEY_UNKNOWN, '.', TIMUI_MOD_ALT, false},
      {SAMPLE_CONSOLE, 0, TIMUI_KEY_UNKNOWN, '`', TIMUI_MOD_ALT, false},
      {SAMPLE_DBG_BREAKPOINT, 0, TIMUI_KEY_F8, 0, TIMUI_MOD_CTRL, false},
      {SAMPLE_DBG_STEP_OVER, 0, TIMUI_KEY_F8, 0, 0, false},
      {SAMPLE_DBG_STEP_INTO, 0, TIMUI_KEY_F7, 0, 0, false},
      {SAMPLE_DBG_RUN_CURSOR, 0, TIMUI_KEY_F4, 0, 0, false}};

  config->commands = commands;
  config->command_count = sizeof commands / sizeof commands[0];
  config->bindings = bindings;
  config->binding_count =
      (sizeof bindings / sizeof bindings[0]) -
      ((app && (app->tty_session || app->run_supported)) ? 0u : 4u);
}

#endif
