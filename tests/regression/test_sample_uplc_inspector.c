/* Wave 4 regression: Options colour schemes + CRT (§9, Alt-O) and the
 * UPLC Inspector split pane with `.uplc.map` line sync (§10, Alt-U).
 * Covers the map decoder (synthetic + real golden fixture), `.uplc`
 * highlighting, menu checkmarks/keybindings, theme switching, the ed.conf
 * theme/crt round trip, and Inspector view loading/staleness.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE
#define _DEFAULT_SOURCE
#include <stdint.h>
#define TIMUI_IMPLEMENTATION
#include "timui.h"
#define TIMUI_BORLAND_LEGACY_OPTION_TEXT
#define TIMUI_BORLAND_IMPLEMENTATION
#include "timui_borland.h"
#include "../../borland_sample.h"
#include "../sample_native_fixture.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static SampleApp *g_app;
static uint64_t g_next_id = 4000;

static int decode_str_(const char *json, int *u2s, size_t n) {
  return sample_uplc_map_decode_(json, strlen(json), u2s, n);
}

static void map_decoder_synthetic_(void) {
  int u2s[8];
  /* Line-level map: one segment per generated line. */
  assert(decode_str_("{\"version\":3,\"mappings\":\"AAAA;AACA;AACA\"}", u2s,
                     8) == 3);
  assert(u2s[0] == 0 && u2s[1] == 1 && u2s[2] == 2);
  /* Multi-segment lines: only the first segment sets the row, but later
   * segments still advance the cumulative source line for later rows. */
  assert(decode_str_("{\"mappings\":\"AAAA;AACA,AAEA;AACA\"}", u2s, 8) == 3);
  assert(u2s[0] == 0 && u2s[1] == 1 && u2s[2] == 4);
  assert(decode_str_("{\"mappings\":\"AAAA,ICAA;AACA\"}", u2s, 8) == 2);
  assert(u2s[0] == 0 && u2s[1] == 1);
  /* Empty generated line and unmapped first segment. */
  assert(decode_str_("{\"mappings\":\"AAAA;;AACA\"}", u2s, 8) == 3);
  assert(u2s[0] == 0 && u2s[1] == -1 && u2s[2] == 1);
  assert(decode_str_("{\"mappings\":\"A;AACA\"}", u2s, 8) == 2);
  assert(u2s[0] == -1 && u2s[1] == 1);
  /* Empty mappings string is one unmapped line. */
  u2s[0] = 99;
  assert(decode_str_("{\"mappings\":\"\"}", u2s, 8) == 1);
  assert(u2s[0] == -1);
  /* Whitespace around the key/colon and an escaped quote before it. */
  assert(decode_str_("{\"sources\":[\"a\\\"b\"], \"mappings\" : \"AAAA;AACA\"}",
                     u2s, 8) == 2);
  assert(u2s[0] == 0 && u2s[1] == 1);
  /* Out-of-range destination: fills only the first n lines. */
  assert(decode_str_("{\"mappings\":\"AAAA;AACA;AACA\"}", u2s, 2) == 2);
  assert(u2s[0] == 0 && u2s[1] == 1);
  /* Malformed inputs refuse with -1. */
  assert(decode_str_("{\"mappings\":\"AAAA;!!!\"}", u2s, 8) == -1);
  assert(decode_str_("{\"mappings\":\"AAAA;g\"}", u2s, 8) == -1);
  assert(decode_str_("{\"mappings\":\"AA\"}", u2s, 8) == -1);
  assert(decode_str_("{\"version\":3}", u2s, 8) == -1);
  assert(decode_str_("{not json", u2s, 8) == -1);
  assert(sample_uplc_map_decode_(NULL, 0, u2s, 8) == -1);
  /* Inverse lookup. */
  assert(decode_str_("{\"mappings\":\"AAAA;;AACA\"}", u2s, 8) == 3);
  assert(sample_uplc_map_s2u_(u2s, 3, 0) == 0);
  assert(sample_uplc_map_s2u_(u2s, 3, 1) == 2);
  assert(sample_uplc_map_s2u_(u2s, 3, 7) == -1);
  assert(sample_uplc_map_s2u_(u2s, 3, -1) == -1);
  assert(sample_uplc_map_s2u_(NULL, 3, 0) == -1);
}

static char *read_whole_file_(const char *path, size_t *len_out) {
  FILE *fp = fopen(path, "rb");
  char *buf = NULL;
  size_t len = 0, cap = 0;
  assert(fp);
  for (;;) {
    size_t got;
    if (len == cap) {
      cap = cap ? cap * 2u : 4096u;
      buf = (char *)realloc(buf, cap + 1u);
      assert(buf);
    }
    got = fread(buf + len, 1, cap - len, fp);
    len += got;
    if (got == 0)
      break;
  }
  assert(fclose(fp) == 0);
  buf[len] = '\0';
  *len_out = len;
  return buf;
}

static void map_decoder_golden_(void) {
  static const char kMapPath[] = "tests/fixtures/nft-minting-example.uplc.map";
  static const char kUplcPath[] = "tests/fixtures/nft-minting-example.uplc";
  size_t map_len = 0, uplc_len = 0, i, newlines = 0;
  char *map = read_whole_file_(kMapPath, &map_len);
  char *uplc = read_whole_file_(kUplcPath, &uplc_len);
  int u2s[16];
  int decoded;
  /* The real term-level cabol map is a single generated line whose first
   * segment maps to source line 0. */
  decoded = sample_uplc_map_decode_(map, map_len, u2s, 16);
  assert(decoded == 1);
  assert(u2s[0] == 0);
  assert(sample_uplc_map_s2u_(u2s, 1, 0) == 0);
  assert(sample_uplc_map_s2u_(u2s, 1, 3) == -1);
  for (i = 0; i < uplc_len; ++i)
    if (uplc[i] == '\n')
      ++newlines;
  assert(uplc_len > 1000u);
  assert(strstr(uplc, "(program") == uplc);
  assert(newlines == 0 || (newlines == 1u && uplc[uplc_len - 1u] == '\n'));
  free(map);
  free(uplc);
}

static void uplc_snapshot_(const char *text, TimuiBorlandTextBuffer **buf,
                           TimuiBorlandTextSnapshot *snap) {
  TimuiBorlandTextOptions options =
      TIMUI_BORLAND_TEXT_OPTIONS_INIT(g_next_id++, 1);
  options.max_bytes = 65536;
  options.max_lines = 4096;
  options.max_history_bytes = 65536;
  options.max_history_units = 64;
  assert(timui_borland_text_create(&g_app->context, &options,
                                   (TimuiBorlandSpan){text, strlen(text)},
                                   buf) == TIMUI_BORLAND_OK);
  assert(timui_borland_text_snapshot(*buf, snap) == TIMUI_BORLAND_OK);
}

static TimuiBorlandSyntaxRole uplc_role_(const SampleLanguageProfile *lang,
                                         const char *text, const char *needle) {
  TimuiBorlandTextBuffer *buf = NULL;
  TimuiBorlandTextSnapshot snap;
  const TimuiBorlandDecoration *spans = NULL;
  size_t count = 0, i, off;
  TimuiBorlandSyntaxRole role = TIMUI_BORLAND_SYNTAX_PLAIN;
  const char *found = strstr(text, needle);
  assert(found);
  off = (size_t)(found - text);
  uplc_snapshot_(text, &buf, &snap);
  assert(lang->tokenize(NULL, &snap, &g_app->scratch, &spans, &count) ==
         TIMUI_BORLAND_OK);
  for (i = 0; i < count; ++i)
    if (spans[i].start <= off && off < spans[i].end) {
      role = spans[i].role;
      break;
    }
  assert(timui_borland_text_destroy(&buf) == TIMUI_BORLAND_OK);
  return role;
}

static void uplc_highlighting_(void) {
  const SampleLanguageProfile *uplc = sample_language_by_name_("uplc");
  static const char text[] =
      "(program 1.1.0 (lam x (con integer 42) (con bytestring #abcd1234) "
      "(con string \"hi\") (builtin addInteger) (force (delay (con unit ()))) "
      "myVar -7 (error)))";
  assert(uplc && uplc->compile_verb == NULL);
  assert(uplc_role_(uplc, text, "program") == TIMUI_BORLAND_SYNTAX_KEYWORD);
  assert(uplc_role_(uplc, text, "lam") == TIMUI_BORLAND_SYNTAX_KEYWORD);
  assert(uplc_role_(uplc, text, "builtin") == TIMUI_BORLAND_SYNTAX_KEYWORD);
  assert(uplc_role_(uplc, text, "con") == TIMUI_BORLAND_SYNTAX_KEYWORD);
  assert(uplc_role_(uplc, text, "delay") == TIMUI_BORLAND_SYNTAX_KEYWORD);
  assert(uplc_role_(uplc, text, "force") == TIMUI_BORLAND_SYNTAX_KEYWORD);
  assert(uplc_role_(uplc, text, "error") == TIMUI_BORLAND_SYNTAX_KEYWORD);
  assert(uplc_role_(uplc, text, "integer") == TIMUI_BORLAND_SYNTAX_TYPE);
  assert(uplc_role_(uplc, text, "bytestring") == TIMUI_BORLAND_SYNTAX_TYPE);
  assert(uplc_role_(uplc, text, "string") == TIMUI_BORLAND_SYNTAX_TYPE);
  assert(uplc_role_(uplc, text, "unit") == TIMUI_BORLAND_SYNTAX_TYPE);
  assert(uplc_role_(uplc, text, "42") == TIMUI_BORLAND_SYNTAX_NUMBER);
  assert(uplc_role_(uplc, text, "-7") == TIMUI_BORLAND_SYNTAX_NUMBER);
  assert(uplc_role_(uplc, text, "\"hi\"") == TIMUI_BORLAND_SYNTAX_STRING);
  assert(uplc_role_(uplc, text, "#abcd1234") == TIMUI_BORLAND_SYNTAX_STRING);
  assert(uplc_role_(uplc, text, "myVar") == TIMUI_BORLAND_SYNTAX_PLAIN);
  assert(uplc_role_(uplc, text, "addInteger") == TIMUI_BORLAND_SYNTAX_PLAIN);
}

static const TimuiBorlandMenuDefinition *menu_by_id_(uint64_t id) {
  size_t i;
  for (i = 0; i < g_app->editor_config.menu_count; ++i)
    if (g_app->editor_config.menus[i].id == id)
      return &g_app->editor_config.menus[i];
  return NULL;
}

static const TimuiBorlandWorkbenchCommand *command_by_id_(uint64_t id) {
  size_t i;
  for (i = 0; i < g_app->editor_config.command_count; ++i)
    if (g_app->editor_config.commands[i].descriptor.id == id)
      return &g_app->editor_config.commands[i];
  return NULL;
}

static bool span_eq_(TimuiBorlandSpan span, const char *text) {
  return span.len == strlen(text) && !memcmp(span.ptr, text, span.len);
}

static bool checked_(uint64_t command_id) {
  TimuiBorlandWorkbenchEnabledContext ctx = {0};
  ctx.command_id = command_id;
  return sample_checked_(g_app, &ctx);
}

static void options_menu_(void) {
  const TimuiBorlandMenuDefinition *root = menu_by_id_(1);
  const TimuiBorlandMenuDefinition *options = menu_by_id_(10);
  const TimuiBorlandBinding *outline = NULL, *uplc = NULL;
  size_t i;
  int theme_bindings = 0;
  assert(root && options);
  /* Options sits between Compile and Window with mnemonic 'o' (Alt-O). */
  assert(root->entry_count >= 6u);
  assert(span_eq_(root->entries[3].label, "Compile"));
  assert(span_eq_(root->entries[4].label, "Options"));
  assert(root->entries[4].mnemonic == 'o');
  assert(root->entries[4].submenu_id == 10u);
  assert(span_eq_(root->entries[5].label, "Window"));
  /* Options menu: three schemes, separator, CRT toggle. */
  assert(options->entry_count == 5u);
  assert(options->entries[0].command_id == SAMPLE_THEME_COBALT);
  assert(options->entries[1].command_id == SAMPLE_THEME_AMBER);
  assert(options->entries[2].command_id == SAMPLE_THEME_EMERALD);
  assert(options->entries[3].command_id == 0 && options->entries[3].separator);
  assert(options->entries[4].command_id == SAMPLE_CRT_TOGGLE);
  assert(span_eq_(command_by_id_(SAMPLE_THEME_COBALT)->descriptor.label,
                  "Borland Cobalt"));
  assert(
      span_eq_(command_by_id_(SAMPLE_THEME_AMBER)->descriptor.label, "Amber"));
  assert(span_eq_(command_by_id_(SAMPLE_THEME_EMERALD)->descriptor.label,
                  "Emerald"));
  assert(span_eq_(command_by_id_(SAMPLE_CRT_TOGGLE)->descriptor.label,
                  "CRT scanlines"));
  assert(span_eq_(command_by_id_(SAMPLE_UPLC_INSPECTOR)->descriptor.label,
                  "UPLC Inspector"));
  assert(span_eq_(command_by_id_(SAMPLE_OUTLINE)->descriptor.shortcut,
                  "Alt-Shift-O"));
  /* Hotkey Choice A bindings: Outline Alt-Shift-O, Inspector Alt-U. */
  for (i = 0; i < g_app->editor_config.binding_count; ++i) {
    const TimuiBorlandBinding *b = &g_app->editor_config.bindings[i];
    if (b->command_id == SAMPLE_OUTLINE)
      outline = b;
    if (b->command_id == SAMPLE_UPLC_INSPECTOR)
      uplc = b;
    if (b->command_id == SAMPLE_THEME_COBALT ||
        b->command_id == SAMPLE_THEME_AMBER ||
        b->command_id == SAMPLE_THEME_EMERALD ||
        b->command_id == SAMPLE_CRT_TOGGLE)
      ++theme_bindings;
  }
  assert(outline && outline->codepoint == 'o' &&
         outline->mods == (TIMUI_MOD_ALT | TIMUI_MOD_SHIFT));
  assert(uplc && uplc->codepoint == 'u' && uplc->mods == TIMUI_MOD_ALT);
  assert(theme_bindings == 0);
  /* Window menu carries the Inspector after the Messages dock. */
  {
    const TimuiBorlandMenuDefinition *window = menu_by_id_(5);
    bool found = false;
    assert(window);
    for (i = 0; i < window->entry_count; ++i)
      if (window->entries[i].command_id == SAMPLE_UPLC_INSPECTOR)
        found = true;
    assert(found);
  }
}

static void themes_and_checks_(void) {
  /* Cobalt is the untouched Borland theme. */
  sample_theme_apply_(g_app, SAMPLE_THEME_COBALT_ID);
  assert(g_app->theme_id == SAMPLE_THEME_COBALT_ID);
  assert(g_app->theme.slots[TIMUI_SLOT_TEXT].fg == 0xffff55u);
  assert(g_app->theme.slots[TIMUI_SLOT_TEXT].bg == 0x0000aau);
  assert(checked_(SAMPLE_THEME_COBALT));
  assert(!checked_(SAMPLE_THEME_AMBER));
  assert(!checked_(SAMPLE_THEME_EMERALD));
  assert(!checked_(SAMPLE_CRT_TOGGLE));
  assert(!checked_(SAMPLE_UPLC_INSPECTOR));

  sample_theme_apply_(g_app, SAMPLE_THEME_AMBER_ID);
  assert(g_app->theme_id == SAMPLE_THEME_AMBER_ID);
  assert(g_app->theme.slots[TIMUI_SLOT_TEXT].fg == 0xffb000u);
  assert(g_app->theme.slots[TIMUI_SLOT_TEXT].bg == 0x0b0601u);
  assert(g_app->theme.slots[TIMUI_SLOT_PANEL].bg == 0x120a02u);
  assert(g_app->theme.slots[TIMUI_SLOT_BORDER].fg == 0xffcc66u);
  assert(g_app->theme.slots[TIMUI_SLOT_MENU].fg == 0x140b00u);
  assert(g_app->theme.slots[TIMUI_SLOT_MENU].bg == 0xffb000u);
  assert(g_app->theme.slots[TIMUI_SLOT_SELECTION].bg == 0x5a3a00u);
  assert(g_app->style.appearance.parts[TIMUI_BORLAND_PART_SYNTAX_KEYWORD]
             .style.fg == 0xffe08au);
  assert(g_app->style.appearance.parts[TIMUI_BORLAND_PART_SYNTAX_COMMENT]
             .style.fg == 0x8a6420u);
  assert(checked_(SAMPLE_THEME_AMBER));
  assert(!checked_(SAMPLE_THEME_COBALT));

  sample_theme_apply_(g_app, SAMPLE_THEME_EMERALD_ID);
  assert(g_app->theme_id == SAMPLE_THEME_EMERALD_ID);
  assert(g_app->theme.slots[TIMUI_SLOT_TEXT].fg == 0x41ff8au);
  assert(g_app->theme.slots[TIMUI_SLOT_TEXT].bg == 0x020b06u);
  assert(g_app->theme.slots[TIMUI_SLOT_PANEL].bg == 0x03110au);
  assert(g_app->theme.slots[TIMUI_SLOT_BORDER].fg == 0x9dffc0u);
  assert(g_app->theme.slots[TIMUI_SLOT_MENU].fg == 0x02140au);
  assert(g_app->theme.slots[TIMUI_SLOT_MENU].bg == 0x41ff8au);
  assert(g_app->theme.slots[TIMUI_SLOT_SELECTION].bg == 0x0f4a2au);
  assert(g_app->style.appearance.parts[TIMUI_BORLAND_PART_SYNTAX_KEYWORD]
             .style.fg == 0xd8ffe6u);
  assert(g_app->style.appearance.parts[TIMUI_BORLAND_PART_SYNTAX_COMMENT]
             .style.fg == 0x2f8a55u);
  assert(checked_(SAMPLE_THEME_EMERALD));

  g_app->crt = true;
  assert(checked_(SAMPLE_CRT_TOGGLE));
  g_app->right_pane = SAMPLE_RIGHT_UPLC;
  g_app->dock_right = true;
  assert(checked_(SAMPLE_UPLC_INSPECTOR));
  g_app->dock_right = false;
  assert(!checked_(SAMPLE_UPLC_INSPECTOR));
  g_app->right_pane = SAMPLE_RIGHT_ED;
  g_app->crt = false;

  /* Right-dock width: Ed is 30 columns, the Inspector takes half. */
  {
    TimuiBorlandDockSpec spec =
        sample_dock_spec_(g_app, (TimuiRect){0, 0, 120, 40});
    assert(spec.right.size == SAMPLE_DOCK_RIGHT_COLUMNS);
    g_app->right_pane = SAMPLE_RIGHT_UPLC;
    spec = sample_dock_spec_(g_app, (TimuiRect){0, 0, 120, 40});
    assert(spec.right.size == 60);
    g_app->right_pane = SAMPLE_RIGHT_ED;
  }
  sample_theme_apply_(g_app, SAMPLE_THEME_COBALT_ID);
}

static void write_text_file_(const char *path, const char *text) {
  FILE *fp = fopen(path, "wb");
  assert(fp);
  assert(fwrite(text, 1, strlen(text), fp) == strlen(text));
  assert(fclose(fp) == 0);
}

static void ed_conf_round_trip_(const char *home) {
  char conf[600];
  size_t len = 0;
  char *text;
  int n = snprintf(conf, sizeof conf, "%s/.config/timui/ed.conf", home);
  assert(n > 0 && (size_t)n < sizeof conf);
  sample_theme_apply_(g_app, SAMPLE_THEME_AMBER_ID);
  g_app->crt = true;
  sample_ed_config_save_(g_app);
  text = read_whole_file_(conf, &len);
  assert(strstr(text, "theme=amber\n") != NULL);
  assert(strstr(text, "crt=1\n") != NULL);
  free(text);
  g_app->theme_id = SAMPLE_THEME_COBALT_ID;
  g_app->crt = false;
  sample_ed_config_load_(g_app);
  assert(g_app->theme_id == SAMPLE_THEME_AMBER_ID);
  assert(g_app->crt);
  /* Prototype scheme names map on load as well. */
  write_text_file_(conf, "theme=green\ncrt=0\n");
  sample_ed_config_load_(g_app);
  assert(g_app->theme_id == SAMPLE_THEME_EMERALD_ID);
  assert(!g_app->crt);
  write_text_file_(conf, "theme=borland\ncrt=1\n");
  sample_ed_config_load_(g_app);
  assert(g_app->theme_id == SAMPLE_THEME_COBALT_ID);
  assert(g_app->crt);
  /* Unknown scheme keeps the current theme. */
  write_text_file_(conf, "theme=foo\n");
  sample_ed_config_load_(g_app);
  assert(g_app->theme_id == SAMPLE_THEME_COBALT_ID);
  g_app->crt = false;
  sample_theme_apply_(g_app, SAMPLE_THEME_COBALT_ID);
}

static void uplc_view_load_(void) {
  char src[128], out[160], map_path[176];
  (void)snprintf(src, sizeof src, "/tmp/timui-uplc-view-%ld.cabol",
                 (long)getpid());
  assert(sample_compile_output_path_(sample_language_by_name_("cabol"), src,
                                     out, sizeof out));
  {
    int n = snprintf(map_path, sizeof map_path, "%s.map", out);
    assert(n > 0 && (size_t)n < sizeof map_path);
  }
  write_text_file_(src, "line0\nline1\nline2\n");
  write_text_file_(out, "(program 1.1.0 (con integer 1))\n(con unit ())\n");
  write_text_file_(map_path, "{\"version\":3,\"mappings\":\"AAAA;AACA\"}");
  assert(sample_uplc_view_load_(g_app, src) == 1);
  assert(g_app->uplc_view.text != NULL);
  assert(g_app->uplc_view.lines == 2);
  assert(g_app->uplc_view.u2s[0] == 0 && g_app->uplc_view.u2s[1] == 1);
  assert(!g_app->uplc_view.stale);
  assert(sample_uplc_s2u_above_(&g_app->uplc_view, 1) == 1);
  assert(sample_uplc_s2u_above_(&g_app->uplc_view, 9) == 1);
  /* A check-mode toggle marks the compiled view stale. */
  sample_check_set_(g_app, SAMPLE_CHECK_UNCHECKED);
  assert(g_app->uplc_view.stale);
  sample_check_set_(g_app, SAMPLE_CHECK_CHECKED);
  /* Missing output refuses and clears the view. */
  assert(unlink(out) == 0);
  assert(sample_uplc_view_load_(g_app, src) == 0);
  assert(g_app->uplc_view.text == NULL);
  assert(unlink(src) == 0);
  assert(unlink(map_path) == 0);
}

int main(void) {
  static char home_template[] = "/tmp/timui-uplc-home-XXXXXX";
  char path[] = "/tmp/timui-uplc-open-XXXXXX";
  const char *old_home = getenv("HOME");
  char *old_home_copy = old_home ? strdup(old_home) : NULL;
  int fd, sink;
  char *home;
  (void)borland_sample_run;
  assert(sample_native_keys_ != NULL && sample_native_step_ != NULL);
  map_decoder_synthetic_();
  map_decoder_golden_();
  home = mkdtemp(home_template);
  assert(home);
  assert(setenv("HOME", home, 1) == 0);
  fd = mkstemp(path);
  sink = open("/dev/null", O_WRONLY);
  assert(fd >= 0 && sink >= 0);
  assert(write(fd, "IDENTIFICATION DIVISION.\n", 25) == 25 && close(fd) == 0);
  g_app = sample_native_open_(path, sink, NULL);
  assert(g_app && !g_app->failed);
  assert(timui_ui_resize(g_app->ui, 120, 40) == TIMUI_OK &&
         sample_native_step_(g_app));
  uplc_highlighting_();
  options_menu_();
  themes_and_checks_();
  ed_conf_round_trip_(home);
  uplc_view_load_();
  sample_cleanup_(g_app);
  free(g_app);
  if (old_home_copy) {
    assert(setenv("HOME", old_home_copy, 1) == 0);
    free(old_home_copy);
  } else {
    unsetenv("HOME");
  }
  assert(close(sink) == 0 && unlink(path) == 0);
  puts("sample uplc inspector: map decoder/highlight/themes/ed.conf/view "
       "PASS");
  return 0;
}
