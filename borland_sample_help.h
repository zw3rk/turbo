/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
 * Sample Help uses the owned registry and the stock read-only modal editor. */
#ifndef TIMUI_BORLAND_SAMPLE_HELP_H
#define TIMUI_BORLAND_SAMPLE_HELP_H
static int sample_help_(SampleApp *app, SampleModel *model,
                        const TimuiBorlandWorkbenchAction *action) {
  static const uint64_t ids[] = {SAMPLE_HELP,
                                 TIMUI_BORLAND_COMMAND_SAVE,
                                 SAMPLE_OPEN,
                                 TIMUI_BORLAND_COMMAND_CLOSE,
                                 TIMUI_BORLAND_COMMAND_ZOOM,
                                 TIMUI_BORLAND_COMMAND_NEXT_WINDOW,
                                 TIMUI_BORLAND_COMMAND_PREVIOUS_WINDOW,
                                 TIMUI_BORLAND_COMMAND_MENU,
                                 SAMPLE_QUIT,
                                 SAMPLE_REOPEN,
                                 TIMUI_BORLAND_COMMAND_FIND,
                                 TIMUI_BORLAND_COMMAND_REPLACE,
                                 TIMUI_BORLAND_COMMAND_UNDO,
                                 TIMUI_BORLAND_COMMAND_REDO};
  char text[TURBO_C_PATH_BYTES + 1u];
  size_t i, at = 0;
  int n;
  if (app->help_visible)
    return sample_close_(app, model, action);
  for (i = 0; i < sizeof ids / sizeof ids[0] + (app->turbo ? 3u : 0u); ++i) {
    uint64_t id = i < sizeof ids / sizeof ids[0]         ? ids[i]
                  : i == sizeof ids / sizeof ids[0]      ? SAMPLE_COMPILE
                  : i == sizeof ids / sizeof ids[0] + 1u ? SAMPLE_RUN
                                                         : SAMPLE_CANCEL;
    TimuiBorlandCommand command;
    if (timui_borland_workbench_editor_command(app->workbench, id, &command) !=
        TIMUI_BORLAND_OK)
      return 0;
    n = snprintf(text + at, sizeof text - at, "%.*s%s%.*s\n",
                 (int)command.shortcut.len,
                 command.shortcut.ptr ? command.shortcut.ptr : "",
                 command.shortcut.len ? "  " : "Menu: ", (int)command.label.len,
                 command.label.ptr);
    if (n < 0 || (size_t)n >= sizeof text - at)
      return 0;
    at += (size_t)n;
  }
  n = snprintf(
      text + at, sizeof text - at,
      "\nF4 Go to Cursor / F7 Trace Into / F8 Step Over:\n"
      "reserved; this sample has no debugger.\n"
      "%s"
      "%sF11/F12 Undo/Redo are sample extensions.\n"
      "Reopen: File menu. Cancel compiler: Compile menu.\n"
      "Alt-0 Workspace / Alt-E Ed / Alt-M Messages toggle docks.\n"
      "Alt-A Ask Ed (OpenCode deepseek-v4.1-flash-free).\n"
      "Alt-F/S/C/W/H or F10 opens menus; [x]/Alt-F3/Esc closes dialogs.\n"
      "Use arrows/PgUp/PgDn to scroll this Help.\n",
      app->turbo ? "Run uses terminal input; Ctrl-C stops the program.\n"
                   "Enter returns from its user screen to the IDE.\n"
                 : "Ctrl-F9 Run: unavailable in the editor.\n",
      app->turbo ? "Alt-F9 also invokes Make (single-file CC build).\n" : "");
  if (n < 0 || (size_t)n >= sizeof text - at)
    return 0;
  at += (size_t)n;
  if (app->args.emacs_keys) {
    n = snprintf(text + at, sizeof text - at,
                 "\nEmacs: Ctrl-A/E line start/end; Ctrl-B/F left/right.\n"
                 "Ctrl-P/N up/down; Ctrl-D delete; Ctrl-K kill line.\n"
                 "Ctrl-Y paste; Ctrl-W/Alt-W cut/copy; Alt-B/F words.\n"
                 "One clipboard; no kill ring.\n");
    if (n < 0 || (size_t)n >= sizeof text - at)
      return 0;
    at += (size_t)n;
  }
  if (app->run_supported) {
    at = 0;
    n = snprintf(
        text, sizeof text,
        "  --- File & Workspace -------------------------------------------\n"
        "  F1          Help                 F2          Save file\n"
        "  F3          Open file            Alt-X       Quit IDE\n"
        "  Alt-F3      Close window         F5          Zoom / unzoom\n"
        "  F6 / Alt-N  Next window          Shift-F6    Previous window\n"
        "  F10         Menu bar             Alt-Space   System menu\n"
        "\n"
        "  --- Editing & Search -------------------------------------------\n"
        "  Ctrl-F      Find text            Ctrl-R      Replace all\n"
        "  F11         Undo                 F12         Redo\n"
        "  Ctrl-Ins    Copy selection       Shift-Del   Cut selection\n"
        "  Shift-Ins   Paste clipboard      Ins         Overwrite mode\n"
        "\n"
        "  --- Intelligence (LSP / AST) & Debugger ------------------------\n"
        "  Ctrl-Space  Complete symbol      Alt-O       Symbol Outline\n"
        "  Alt-G       Go to Definition     Alt-I       Hover type / docs\n"
        "  Ctrl-F8     Toggle Breakpoint    F4          Go to Cursor (LLDB)\n"
        "  F7          Trace Into (LLDB)    F8          Step Over (LLDB)\n"
        "\n"
        "  --- Compiler, Run & Docks --------------------------------------\n"
        "  F9 / Alt-F9 Compile / Make       Ctrl-F9     %s\n"
        "  Alt-0       Workspace dock       Alt-M       Messages dock\n"
        "  Alt-E       Ed AI dock           Alt-A       Ask Ed\n"
        "%s",
        app->turbo ? "Build & Run program" : "Run (Turbo C only)",
        app->args.emacs_keys
            ? "\n"
              "  --- Emacs Keys (--keys emacs) "
              "----------------------------------\n"
              "  Ctrl-A/E    Line start/end       Ctrl-B/F    Left/right\n"
              "  Ctrl-P/N    Up/down              Ctrl-K/Y    Kill/yank\n"
            : "");
    if (n < 0 || (size_t)n >= sizeof text)
      return 0;
    at = (size_t)n;
  }
  if (!sample_dialog_(app, model, action,
                      app->run_supported ? SAMPLE_SPAN("Help")
                                         : SAMPLE_SPAN("Help: Esc/F1 closes"),
                      false, (TimuiBorlandSpan){text, at}, true))
    return 0;
  app->help_visible = app->modal && app->path_document != NULL;
  return 1;
}
static int sample_about_(SampleApp *app, SampleModel *model,
                         const TimuiBorlandWorkbenchAction *action) {
  static const char turbo_text[] = "                 Turbo C IDE\n"
                                   "             Version 0.4.0 (2026)\n"
                                   "       Copyright (c) 2026 zw3rk pte. ltd.\n"
                                   "      License: APL2 (Apache License 2.0)\n";
  static const char editor_text[] =
      "                 Text Editor\n"
      "             Version 0.4.0 (2026)\n"
      "       Copyright (c) 2026 zw3rk pte. ltd.\n"
      "      License: APL2 (Apache License 2.0)\n";
  const char *body = app->turbo ? turbo_text : editor_text;
  if (app->about_visible)
    return sample_close_(app, model, action);
  if (!sample_dialog_(app, model, action,
                      app->turbo ? SAMPLE_SPAN("About Turbo C")
                                 : SAMPLE_SPAN("About Text Editor"),
                      false, (TimuiBorlandSpan){body, strlen(body)}, true))
    return 0;
  app->about_visible = app->modal && app->path_document != NULL;
  return 1;
}
#endif
