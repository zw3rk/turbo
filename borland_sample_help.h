/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
 * Sample Help uses the owned registry and the stock read-only modal editor. */
#ifndef TIMUI_BORLAND_SAMPLE_HELP_H
#define TIMUI_BORLAND_SAMPLE_HELP_H
static int sample_help_(SampleApp *app, SampleModel *model,
                        const TimuiBorlandWorkbenchAction *action) {
  const SampleWorkbenchProfile *prof = sample_app_profile_(app);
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
  if (app->run_supported) {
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
        "  Ctrl-F8     Toggle Breakpoint    F4          Go to Cursor\n"
        "  F7          Trace Into           F8          Step Over\n"
        "\n"
        "  --- Compiler, Run & Docks --------------------------------------\n"
        "  F9 / Alt-F9 Compile / Make       Ctrl-F9     %s\n"
        "  Alt-0       Workspace dock       Alt-M       Messages dock\n"
        "  Alt-E       Ed AI dock           Alt-A       Ask Ed\n"
        "%s",
        prof->has_toolchain ? "Build & Run program" : "Run (Turbo C only)",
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
  } else {
    for (i = 0;
         i < sizeof ids / sizeof ids[0] + (prof->has_toolchain ? 3u : 0u);
         ++i) {
      uint64_t id = i < sizeof ids / sizeof ids[0]         ? ids[i]
                    : i == sizeof ids / sizeof ids[0]      ? SAMPLE_COMPILE
                    : i == sizeof ids / sizeof ids[0] + 1u ? SAMPLE_RUN
                                                           : SAMPLE_CANCEL;
      TimuiBorlandCommand command;
      if (timui_borland_workbench_editor_command(app->workbench, id,
                                                 &command) != TIMUI_BORLAND_OK)
        return 0;
      n = snprintf(text + at, sizeof text - at, "%.*s%s%.*s\n",
                   (int)command.shortcut.len,
                   command.shortcut.ptr ? command.shortcut.ptr : "",
                   command.shortcut.len ? "  " : "Menu: ",
                   (int)command.label.len, command.label.ptr);
      if (n < 0 || (size_t)n >= sizeof text - at)
        return 0;
      at += (size_t)n;
    }
    n = snprintf(
        text + at, sizeof text - at,
        "\nF4 Go to Cursor / F7 Trace Into / F8 Step Over:\n"
        "debugger requires an interactive TTY session.\n"
        "%s"
        "%sF11/F12 Undo/Redo are sample extensions.\n"
        "Reopen: File menu. Cancel compiler: Compile menu.\n"
        "Alt-0 Workspace / Alt-E Ed / Alt-M Messages toggle docks.\n"
        "Alt-A Ask Ed (OpenCode deepseek-v4.1-flash-free).\n"
        "Alt-F/S/C/W/H or F10 opens menus; [x]/Alt-F3/Esc closes dialogs.\n"
        "Use arrows/PgUp/PgDn to scroll this Help.\n",
        prof->has_toolchain
            ? "Run uses terminal input; Ctrl-C stops the program.\n"
              "Enter returns from its user screen to the IDE.\n"
            : "Ctrl-F9 Run: unavailable in the editor.\n",
        prof->has_toolchain ? "Alt-F9 also invokes Make (single-file build).\n"
                            : "");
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
  }
  if (!sample_dialog_(app, model, action,
                      app->run_supported ? SAMPLE_SPAN("Help")
                                         : SAMPLE_SPAN("Help: Esc/F1 closes"),
                      false, (TimuiBorlandSpan){text, at}, true))
    return 0;
  app->help_visible = app->modal && app->path_document != NULL;
  return 1;
}
static const char *sample_about_headline_(const SampleApp *app) {
  const SampleWorkbenchProfile *prof = sample_app_profile_(app);
  if (prof && prof->about_headline && prof->about_headline[0])
    return prof->about_headline;
  return (prof && prof->has_toolchain) ? "Turbo C IDE" : "Text Editor";
}

static int sample_about_(SampleApp *app, SampleModel *model,
                         const TimuiBorlandWorkbenchAction *action) {
  const SampleWorkbenchProfile *prof = sample_app_profile_(app);
  const char *hdr = sample_about_headline_(app);
  char body[256];
  (void)snprintf(body, sizeof body,
                 "                 %s\n"
                 "             Version 0.4.0 (2026)\n"
                 "       Copyright (c) 2026 zw3rk pte. ltd.\n"
                 "      License: APL2 (Apache License 2.0)\n",
                 hdr);
  if (app->about_visible)
    return sample_close_(app, model, action);
  const char *about_title = (prof && prof->about_title) ? prof->about_title
                            : (prof && prof->has_toolchain)
                                ? "About Turbo C"
                                : "About Text Editor";
  if (!sample_dialog_(app, model, action,
                      (TimuiBorlandSpan){about_title, strlen(about_title)},
                      false, (TimuiBorlandSpan){body, strlen(body)}, true))
    return 0;
  app->about_visible = app->modal && app->path_document != NULL;
  return 1;
}

static void sample_paint_help_and_about_(const SampleApp *app,
                                         TimuiCellBuffer *buffer,
                                         const TimuiBorlandWindowState *mw) {
  /* Classic Borland Turbo Vision Cyan Help Window styling in interactive
   * mode. */
  if (app->help_visible && app->run_supported) {
    TimuiRect hr = mw->rect;
    int x, y;
    uint32_t cyan_bg = 0x00aaaau;
    for (y = hr.y; y < hr.y + hr.h && y < buffer->h; ++y) {
      if (y < 0)
        continue;
      for (x = hr.x; x < hr.x + hr.w && x < buffer->w; ++x) {
        TimuiCell *c = timui_cells_get(buffer, x, y);
        if (!c)
          continue;
        bool on_border = (x == hr.x || x == hr.x + hr.w - 1 || y == hr.y ||
                          y == hr.y + hr.h - 1);
        c->bg = cyan_bg;
        if (on_border) {
          c->fg = 0xffffffu;
        } else {
          int rel_x = x - (hr.x + 1);
          TimuiCell *line_start = timui_cells_get(buffer, hr.x + 3, y);
          bool is_header = line_start && line_start->codepoint == '-';
          if (is_header) {
            c->fg = 0xffffffu;
            c->attrs |= TIMUI_ATTR_BOLD;
          } else if ((rel_x >= 2 && rel_x < 14) ||
                     (rel_x >= 35 && rel_x < 47)) {
            c->fg = 0xffff55u;
            c->attrs |= TIMUI_ATTR_BOLD;
          } else {
            c->fg = 0x000000u;
          }
        }
      }
    }
    if (hr.w > 36 && hr.y + hr.h - 1 < buffer->h) {
      static const char hint[] = " Esc/F1 Close  PgUp/PgDn Scroll ";
      TimuiStyle hs = {0xffff55u, cyan_bg, TIMUI_ATTR_BOLD};
      timui_draw_text(buffer, hr.x + 3, hr.y + hr.h - 1,
                      (TimuiStr){hint, sizeof(hint) - 1u}, hs);
    }
  }
  /* Static About card interior & clickable Apache-2.0 OSC 8 hyperlink. */
  if (app->about_visible && mw->rect.h >= 11 && mw->rect.w >= 40) {
    const char *hdr = sample_about_headline_(app);
    size_t hdr_len = strlen(hdr);
    static const char ver_txt[] = "Version 0.4.0 (2026)";
    static const char cpy_txt[] = "Copyright (c) 2026 zw3rk pte. ltd.";
    static const char lic_uri[] = "https://www.apache.org/licenses/LICENSE-2.0";
    static const char lic_lbl[] = "License: ";
    static const char lic_txt[] = "APL2 (Apache License 2.0)";
    TimuiStyle hdr_st = {0x000000u, 0xaaaaaau, TIMUI_ATTR_BOLD};
    TimuiStyle lbl_st = {0x000000u, 0xaaaaaau, 0};
    TimuiStyle lnk_st = {0x0000aau, 0xaaaaaau, TIMUI_ATTR_UNDERLINE};
    int cx = mw->rect.x;
    int cw = mw->rect.w;
    int ly = mw->rect.y + 5;
    int lx = cx + (cw - (int)(sizeof(lic_lbl) + sizeof(lic_txt) - 2u)) / 2;
    uint32_t link_id = timui_hyperlink_set(buffer, lic_uri);
    timui_draw_fill(buffer,
                    (TimuiRect){cx + 2, mw->rect.y + 2, cw - 4, mw->rect.h - 6},
                    lbl_st);
    timui_draw_text(buffer, cx + (cw - (int)hdr_len) / 2, mw->rect.y + 2,
                    (TimuiStr){hdr, hdr_len}, hdr_st);
    timui_draw_text(buffer, cx + (cw - (int)(sizeof(ver_txt) - 1u)) / 2,
                    mw->rect.y + 3, (TimuiStr){ver_txt, sizeof(ver_txt) - 1u},
                    lbl_st);
    timui_draw_text(buffer, cx + (cw - (int)(sizeof(cpy_txt) - 1u)) / 2,
                    mw->rect.y + 4, (TimuiStr){cpy_txt, sizeof(cpy_txt) - 1u},
                    lbl_st);
    timui_draw_text(buffer, lx, ly, (TimuiStr){lic_lbl, sizeof(lic_lbl) - 1u},
                    lbl_st);
    if (link_id)
      timui_draw_text_linked(buffer, lx + (int)(sizeof(lic_lbl) - 1u), ly,
                             (TimuiStr){lic_txt, sizeof(lic_txt) - 1u}, lnk_st,
                             link_id);
    else
      timui_draw_text(buffer, lx + (int)(sizeof(lic_lbl) - 1u), ly,
                      (TimuiStr){lic_txt, sizeof(lic_txt) - 1u}, lnk_st);
  }
}
#endif
