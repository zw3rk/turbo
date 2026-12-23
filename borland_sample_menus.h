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
      {0, 11, SAMPLE_SPAN("Chain"), 'n', false},                               \
      {0, 10, SAMPLE_SPAN("Options"), 'o', false},                             \
      {0, 5, SAMPLE_SPAN("Window"), 'w', false}, {                             \
    0, 6, SAMPLE_SPAN("Help"), 'h', false                                      \
  }

  static const TimuiBorlandMenuEntry root_classic[] = {
      {0, 2, SAMPLE_SPAN("File"), 'f', false},
      {0, 3, SAMPLE_SPAN("Edit"), 'e', false},
      {0, 4, SAMPLE_SPAN("Search"), 's', false},
      {0, 7, SAMPLE_SPAN("Compile"), 'c', false},
      {0, 11, SAMPLE_SPAN("Chain"), 'n', false},
      {0, 10, SAMPLE_SPAN("Options"), 'o', false},
      {0, 5, SAMPLE_SPAN("Window"), 'w', false},
      {0, 6, SAMPLE_SPAN("Help"), 'h', false}};
  static const TimuiBorlandMenuEntry root_sys_unicode[] = {
      {0, 8, SAMPLE_SPAN("\342\211\241"), ' ', false}, SAMPLE_SYS_ROOT_ITEMS_};
  static const TimuiBorlandMenuEntry root_sys_ascii[] = {
      {0, 8, SAMPLE_SPAN("="), ' ', false}, SAMPLE_SYS_ROOT_ITEMS_};
#define SAMPLE_ITEM_(id) {(id), 0, {NULL, 0}, 0, false}
#define SAMPLE_SEP_                                                            \
  {                                                                            \
    0, 0, {NULL, 0}, 0, true                                                   \
  }
  static const TimuiBorlandMenuEntry sys[] = {
      SAMPLE_ITEM_(SAMPLE_ABOUT), SAMPLE_SEP_,
      SAMPLE_ITEM_(SAMPLE_CONFIGURE_ED), SAMPLE_SEP_,
      SAMPLE_ITEM_(SAMPLE_QUIT)};
  static const TimuiBorlandMenuEntry file[] = {
      SAMPLE_ITEM_(SAMPLE_OPEN),
      SAMPLE_ITEM_(TIMUI_BORLAND_COMMAND_SAVE),
      SAMPLE_ITEM_(SAMPLE_SAVE_AS),
      SAMPLE_ITEM_(SAMPLE_REOPEN),
      SAMPLE_ITEM_(TIMUI_BORLAND_COMMAND_CLOSE),
      SAMPLE_SEP_,
      SAMPLE_ITEM_(SAMPLE_EXPORT_BUNDLE),
      SAMPLE_ITEM_(SAMPLE_HANDOFF_IMPORT),
      SAMPLE_SEP_,
      SAMPLE_ITEM_(SAMPLE_QUIT)};
  static const TimuiBorlandMenuEntry edit[] = {
      SAMPLE_ITEM_(TIMUI_BORLAND_COMMAND_UNDO),
      SAMPLE_ITEM_(TIMUI_BORLAND_COMMAND_REDO),
      SAMPLE_SEP_,
      SAMPLE_ITEM_(TIMUI_BORLAND_COMMAND_COPY),
      SAMPLE_ITEM_(TIMUI_BORLAND_COMMAND_CUT),
      SAMPLE_ITEM_(TIMUI_BORLAND_COMMAND_PASTE)};
  static const TimuiBorlandMenuEntry search_sys[] = {
      SAMPLE_ITEM_(TIMUI_BORLAND_COMMAND_FIND),
      SAMPLE_ITEM_(TIMUI_BORLAND_COMMAND_REPLACE)};
  static const TimuiBorlandMenuEntry lsp_sys[] = {
      SAMPLE_ITEM_(SAMPLE_QUICK_FIX), SAMPLE_SEP_,
      SAMPLE_ITEM_(SAMPLE_HOVER),     SAMPLE_ITEM_(SAMPLE_GOTO_DEF),
      SAMPLE_ITEM_(SAMPLE_COMPLETE),  SAMPLE_ITEM_(SAMPLE_OUTLINE)};
  static const TimuiBorlandMenuEntry window[] = {
      SAMPLE_ITEM_(TIMUI_BORLAND_COMMAND_FILES),
      SAMPLE_ITEM_(TIMUI_BORLAND_COMMAND_NEXT_WINDOW),
      SAMPLE_ITEM_(TIMUI_BORLAND_COMMAND_PREVIOUS_WINDOW),
      SAMPLE_ITEM_(TIMUI_BORLAND_COMMAND_ZOOM),
      SAMPLE_SEP_,
      SAMPLE_ITEM_(TIMUI_BORLAND_COMMAND_TILE),
      SAMPLE_ITEM_(TIMUI_BORLAND_COMMAND_CASCADE),
      SAMPLE_ITEM_(SAMPLE_STACK),
      SAMPLE_SEP_,
      SAMPLE_ITEM_(SAMPLE_DOCK_LEFT),
      SAMPLE_ITEM_(SAMPLE_DOCK_RIGHT),
      SAMPLE_ITEM_(SAMPLE_DOCK_BOTTOM),
      SAMPLE_ITEM_(SAMPLE_UPLC_INSPECTOR)};
  static const TimuiBorlandMenuEntry help[] = {
      SAMPLE_ITEM_(SAMPLE_HELP), SAMPLE_ITEM_(SAMPLE_ASK_ED),
      SAMPLE_ITEM_(SAMPLE_CONFIGURE_ED), SAMPLE_SEP_,
      SAMPLE_ITEM_(SAMPLE_ABOUT)};
  static const TimuiBorlandMenuEntry compile_sys[] = {
      SAMPLE_ITEM_(SAMPLE_COMPILE),
      SAMPLE_ITEM_(SAMPLE_RUN),
      SAMPLE_ITEM_(SAMPLE_CANCEL),
      SAMPLE_SEP_,
      SAMPLE_ITEM_(SAMPLE_CHECK_CHECKED),
      SAMPLE_ITEM_(SAMPLE_CHECK_UNCHECKED),
      SAMPLE_SEP_,
      SAMPLE_ITEM_(SAMPLE_DBG_BREAKPOINT),
      SAMPLE_ITEM_(SAMPLE_DBG_STEP_OVER),
      SAMPLE_ITEM_(SAMPLE_DBG_STEP_INTO),
      SAMPLE_ITEM_(SAMPLE_DBG_RUN_CURSOR)};
  static const TimuiBorlandMenuEntry chain_menu[] = {
      SAMPLE_ITEM_(SAMPLE_CHAIN_CONNECT),
      SAMPLE_ITEM_(SAMPLE_CHAIN_DEPLOY),
      SAMPLE_ITEM_(SAMPLE_CHAIN_INTERACT),
      SAMPLE_ITEM_(SAMPLE_CHAIN_SUBMIT),
      SAMPLE_SEP_,
      SAMPLE_ITEM_(SAMPLE_CHAIN_STATUS),
      SAMPLE_ITEM_(SAMPLE_CHAIN_DISCONNECT)};
  static const TimuiBorlandMenuEntry options_menu[] = {
      SAMPLE_ITEM_(SAMPLE_THEME_COBALT), SAMPLE_ITEM_(SAMPLE_THEME_AMBER),
      SAMPLE_ITEM_(SAMPLE_THEME_EMERALD), SAMPLE_SEP_,
      SAMPLE_ITEM_(SAMPLE_CRT_TOGGLE)};
#undef SAMPLE_ITEM_
#undef SAMPLE_SEP_
  bool is_sys = app && (app->tty_session || app->run_supported);
  static TimuiBorlandMenuDefinition menus[] = {
      {1, root_classic, sizeof root_classic / sizeof root_classic[0]},
      {2, file, sizeof file / sizeof file[0]},
      {3, edit, sizeof edit / sizeof edit[0]},
      {4, search_sys, sizeof search_sys / sizeof search_sys[0]},
      {5, window, sizeof window / sizeof window[0]},
      {6, help, sizeof help / sizeof help[0]},
      {7, compile_sys, sizeof compile_sys / sizeof compile_sys[0]},
      {8, sys, sizeof sys / sizeof sys[0]},
      {9, lsp_sys, sizeof lsp_sys / sizeof lsp_sys[0]},
      {10, options_menu, sizeof options_menu / sizeof options_menu[0]},
      {11, chain_menu, sizeof chain_menu / sizeof chain_menu[0]}};
  menus[0].entries = !is_sys           ? root_classic
                     : app->args.ascii ? root_sys_ascii
                                       : root_sys_unicode;
  menus[0].entry_count =
      is_sys ? sizeof root_sys_unicode / sizeof root_sys_unicode[0]
             : sizeof root_classic / sizeof root_classic[0];
  menus[5].entry_count = is_sys ? 2u : sizeof help / sizeof help[0];
  menus[6].entry_count =
      is_sys ? sizeof compile_sys / sizeof compile_sys[0] : 3u;
  config->menus = menus;
  /* Options (id 10) is appended last so menus[5]/menus[6] keep their
   * truncation indices; every definition is passed in both modes (the
   * classic root simply does not reference ids 8/9). */
  config->menu_count = sizeof menus / sizeof menus[0];
  config->menu_root_id = 1;
  config->menu_bar = true;
#undef SAMPLE_SYS_ROOT_ITEMS_

#define SAMPLE_NO_KEY_ ((TimuiBorlandSpan){NULL, 0})
#define SAMPLE_APP_CMD_(id, lbl, desc, key, acc)                               \
  {{(id), SAMPLE_SPAN(lbl), SAMPLE_SPAN(desc), (key), (acc)},                  \
   TIMUI_BORLAND_SEMANTIC_APPLICATION,                                         \
   TIMUI_BORLAND_EDITOR_NONE,                                                  \
   true}
#define SAMPLE_SAVE_CMD_(id, lbl, desc, key, acc)                              \
  {                                                                            \
    {(id), SAMPLE_SPAN(lbl), SAMPLE_SPAN(desc), (key), (acc)},                 \
        TIMUI_BORLAND_SEMANTIC_SAVE, TIMUI_BORLAND_EDITOR_NONE, false          \
  }
  static const TimuiBorlandWorkbenchCommand commands[] = {
      SAMPLE_APP_CMD_(SAMPLE_OPEN, "Open file", "Open a path in a new window",
                      SAMPLE_SPAN("F3"), 'O'),
      SAMPLE_APP_CMD_(SAMPLE_REOPEN, "Reopen file",
                      "Reload the current saved path", SAMPLE_NO_KEY_, 'R'),
      SAMPLE_APP_CMD_(SAMPLE_QUIT, "Quit", "Close the application",
                      SAMPLE_SPAN("Alt-X"), 'X'),
      SAMPLE_SAVE_CMD_(SAMPLE_COMPILE, "Make", "Save then compile and link",
                       SAMPLE_SPAN("F9"), 'M'),
      SAMPLE_SAVE_CMD_(SAMPLE_RUN, "Run",
                       "Save, build and run with terminal input",
                       SAMPLE_SPAN("Ctrl-F9"), 'R'),
      {{SAMPLE_CANCEL, SAMPLE_SPAN("Cancel compiler"),
        SAMPLE_SPAN("Cancel and reap the compiler group"), SAMPLE_NO_KEY_, 'C'},
       TIMUI_BORLAND_SEMANTIC_APPLICATION,
       TIMUI_BORLAND_EDITOR_NONE,
       false},
      SAMPLE_APP_CMD_(SAMPLE_OPEN_ACCEPT, "Accept path",
                      "Open the entered path", SAMPLE_SPAN("Enter"), 'A'),
      SAMPLE_APP_CMD_(SAMPLE_MODAL_CANCEL, "Cancel path",
                      "Dismiss the path dialog", SAMPLE_SPAN("Esc"), 'D'),
      SAMPLE_APP_CMD_(SAMPLE_HELP, "Help",
                      "Show sample commands and available keys",
                      SAMPLE_SPAN("F1"), 'H'),
      SAMPLE_APP_CMD_(SAMPLE_SAVE_AS, "Save As...",
                      "Save the current buffer under another path",
                      SAMPLE_NO_KEY_, 'A'),
      SAMPLE_APP_CMD_(SAMPLE_STACK, "Stack", "Overlap all windows in a stack",
                      SAMPLE_NO_KEY_, 'S'),
      SAMPLE_APP_CMD_(SAMPLE_DOCK_LEFT, "Workspace",
                      "Show or hide the Workspace dock", SAMPLE_SPAN("Alt-0"),
                      'W'),
      SAMPLE_APP_CMD_(SAMPLE_DOCK_RIGHT, "Ed", "Show or hide the Ed dock",
                      SAMPLE_SPAN("Alt-1"), 'E'),
      SAMPLE_APP_CMD_(SAMPLE_DOCK_BOTTOM, "Messages",
                      "Show or hide the Message dock", SAMPLE_SPAN("Alt-M"),
                      'M'),
      SAMPLE_APP_CMD_(SAMPLE_ABOUT, "About...",
                      "Show version and copyright information", SAMPLE_NO_KEY_,
                      'A'),
      SAMPLE_APP_CMD_(SAMPLE_ASK_ED, "Ask Ed...",
                      "Ask OpenCode Ed (deepseek-v4.1-flash-free)",
                      SAMPLE_SPAN("Alt-A"), 'K'),
      SAMPLE_APP_CMD_(SAMPLE_CONFIGURE_ED, "Configure Ed...",
                      "Configure Ed AI provider, endpoint, and model",
                      SAMPLE_NO_KEY_, 'C'),
      SAMPLE_APP_CMD_(SAMPLE_COMPLETE, "Complete Symbol",
                      "Show LSP / symbol auto-completion popup (Ctrl-Space "
                      "needs a kitty-keyboard terminal; this menu command "
                      "works on every terminal)",
                      SAMPLE_SPAN("Ctrl-Space (kitty)"), 'L'),
      SAMPLE_APP_CMD_(SAMPLE_GOTO_DEF, "Go to Definition",
                      "Jump to symbol definition via AST / LSP",
                      SAMPLE_SPAN("Alt-G"), 'G'),
      SAMPLE_APP_CMD_(SAMPLE_HOVER, "Hover Info",
                      "Show type and signature info at cursor",
                      SAMPLE_SPAN("Alt-I"), 'I'),
      SAMPLE_APP_CMD_(SAMPLE_OUTLINE, "Symbol Outline...",
                      "Browse AST functions, structs, and macros",
                      SAMPLE_SPAN("Alt-Shift-O"), 'O'),
      SAMPLE_APP_CMD_(SAMPLE_DBG_BREAKPOINT, "Toggle Breakpoint",
                      "Toggle debugger breakpoint on current line",
                      SAMPLE_SPAN("Ctrl-F8"), 'B'),
      SAMPLE_SAVE_CMD_(SAMPLE_DBG_STEP_OVER, "Step Over",
                       "Save, build and step over in debugger",
                       SAMPLE_SPAN("F8"), 'S'),
      SAMPLE_SAVE_CMD_(SAMPLE_DBG_STEP_INTO, "Trace Into",
                       "Save, build and trace into in debugger",
                       SAMPLE_SPAN("F7"), 'T'),
      SAMPLE_SAVE_CMD_(SAMPLE_DBG_RUN_CURSOR, "Go to Cursor",
                       "Save, build and run to cursor in debugger",
                       SAMPLE_SPAN("F4"), 'U'),
      SAMPLE_APP_CMD_(SAMPLE_CONSOLE, "Drop-Down IRC Console",
                      "Toggle drop-down language IRC console",
                      SAMPLE_SPAN("F12"), 'I'),
      SAMPLE_APP_CMD_(SAMPLE_QUICK_FIX, "Quick Fix",
                      "Apply LSP codeAction quick-fix on line",
                      SAMPLE_SPAN("Alt-."), 'Q'),
      SAMPLE_APP_CMD_(SAMPLE_CHECK_CHECKED, "Checked (defensive)",
                      "Defensive on-chain guards (default)", SAMPLE_NO_KEY_,
                      'h'),
      SAMPLE_APP_CMD_(SAMPLE_CHECK_UNCHECKED, "--unchecked (ledger-trust)",
                      "Trust ledger-guaranteed ScriptContext shape",
                      SAMPLE_NO_KEY_, 'u'),
      SAMPLE_APP_CMD_(SAMPLE_CHECK_TOGGLE, "Toggle check mode",
                      "Toggle Checked / --unchecked", SAMPLE_NO_KEY_, 'T'),
      SAMPLE_APP_CMD_(SAMPLE_EXPORT_BUNDLE, "Export Bundle...",
                      "Download source + .uplc + .uplc.map + manifest.json",
                      SAMPLE_NO_KEY_, 'B'),
      SAMPLE_APP_CMD_(SAMPLE_HANDOFF_IMPORT, "Import Handoff",
                      "Confirm a queued bridge bundle import", SAMPLE_NO_KEY_,
                      'I'),
      SAMPLE_APP_CMD_(SAMPLE_THEME_COBALT, "Borland Cobalt",
                      "Borland Cobalt colour scheme", SAMPLE_NO_KEY_, 'B'),
      SAMPLE_APP_CMD_(SAMPLE_THEME_AMBER, "Amber", "Amber colour scheme",
                      SAMPLE_NO_KEY_, 'A'),
      SAMPLE_APP_CMD_(SAMPLE_THEME_EMERALD, "Emerald", "Emerald colour scheme",
                      SAMPLE_NO_KEY_, 'E'),
      SAMPLE_APP_CMD_(SAMPLE_CRT_TOGGLE, "CRT scanlines",
                      "Toggle CRT scanline overlay (web preview)",
                      SAMPLE_NO_KEY_, 'C'),
      SAMPLE_APP_CMD_(SAMPLE_UPLC_INSPECTOR, "UPLC Inspector",
                      "Show compiled UPLC beside the source (.uplc.map sync)",
                      SAMPLE_SPAN("Alt-U"), 'U'),
      SAMPLE_APP_CMD_(SAMPLE_CHAIN_CONNECT, "Connect Wallet...",
                      "Web: CIP-30 wallet picker; native: .skey path + network",
                      SAMPLE_NO_KEY_, 'C'),
      SAMPLE_APP_CMD_(SAMPLE_CHAIN_DEPLOY, "Deploy Contract...",
                      "Web: compile buffer, lock ADA / publish CIP-33 ref "
                      "script; native: cardano-cli conway build + sign .skey",
                      SAMPLE_NO_KEY_, 'D'),
      SAMPLE_APP_CMD_(SAMPLE_CHAIN_INTERACT, "Interact / Test...",
                      "Web: local CEK test then spend script UTxO on-chain; "
                      "native: sign+submit spend tx",
                      SAMPLE_NO_KEY_, 'I'),
      SAMPLE_APP_CMD_(SAMPLE_CHAIN_SUBMIT, "Submit Raw Tx...",
                      "Web: CIP-30 sign+submit; native: cardano-cli sign .skey",
                      SAMPLE_NO_KEY_, 'S'),
      SAMPLE_APP_CMD_(SAMPLE_CHAIN_STATUS, "Wallet Status",
                      "Print active wallet / .skey status and network",
                      SAMPLE_NO_KEY_, 'W'),
      SAMPLE_APP_CMD_(SAMPLE_CHAIN_DISCONNECT, "Disconnect Wallet",
                      "Clear the active wallet session / .skey path",
                      SAMPLE_NO_KEY_, 'D')};
#undef SAMPLE_NO_KEY_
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
      {SAMPLE_OUTLINE, 0, TIMUI_KEY_UNKNOWN, 'o',
       TIMUI_MOD_ALT | TIMUI_MOD_SHIFT, false},
      {SAMPLE_UPLC_INSPECTOR, 0, TIMUI_KEY_UNKNOWN, 'u', TIMUI_MOD_ALT, false},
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
      (sizeof bindings / sizeof bindings[0]) - (is_sys ? 0u : 4u);
}

#endif
