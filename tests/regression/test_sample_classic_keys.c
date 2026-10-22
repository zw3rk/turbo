/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
 * Regression: approved classic Turbo sample keys, 2026-10-03.
 * Issue: docs/handoff/2026-10-02-borland-editor-0.4-implementation.md. */
#define TIMUI_IMPLEMENTATION
#include "timui.h"
#define TIMUI_BORLAND_IMPLEMENTATION
#include "timui_borland.h"
#include "../../../examples/borland_sample.h"
#include "../sample_native_fixture.h"

typedef struct {
  SampleApp *app;
  char path[64];
  int sink;
} ClassicFixture;
typedef struct {
  SampleModel model;
  char bytes[32];
  size_t length;
  uint64_t revision, state_id, save_serial;
} ClassicSource;

/* Turbo must be selected before the first sample frame creates its config. */
static ClassicFixture open_(bool turbo, bool read_only) {
  ClassicFixture fixture;
  SampleApp *app;
  TimuiConfig config = TIMUI_CONFIG_INIT;
  TimuiOutputOptions output = TIMUI_OUTPUT_OPTIONS_INIT;
  TimuiTheme theme = timui_borland_theme();
  TimuiBorlandAppearance appearance = timui_borland_appearance(true);
  int file;
  memset(&fixture, 0, sizeof fixture);
  memcpy(fixture.path, "/tmp/timui-classic-XXXXXX",
         sizeof "/tmp/timui-classic-XXXXXX");
  file = mkstemp(fixture.path);
  fixture.sink = open("/dev/null", O_WRONLY);
  assert(file >= 0 && fixture.sink >= 0 && write(file, "alpha", 5) == 5 &&
         close(file) == 0);
  app = (SampleApp *)calloc(1, sizeof *app);
  assert(app);
  fixture.app = app;
  /* The caller repairs this pointer after the value fixture is returned. */
  app->args.path = fixture.path;
  app->args.read_only = read_only;
  app->args.compile_timeout_ms = 10000;
  app->turbo = turbo;
  app->job = TURBO_C_JOB_INIT;
  app->input_pipe[0] = app->input_pipe[1] = -1;
  assert(pipe(app->input_pipe) == 0);
  assert(timui_borland_context_init(&app->context, NULL) == TIMUI_BORLAND_OK);
  assert(timui_borland_scratch_init(&app->scratch, &app->context,
                                    128u * 1024u) == TIMUI_BORLAND_OK);
  config.flags = 0;
  config.input_fd = app->input_pipe[0];
  config.output_fd = fixture.sink;
  output.mode = TIMUI_OUTPUT_RETAINED;
  output.max_pending_bytes = 1024u * 1024u;
  assert(timui_open_bounded(&config, &output, timui_now_ms() + 1000,
                            &app->ui) == TIMUI_OK);
  assert(timui_ui_resize(app->ui, 100, 30) == TIMUI_OK);
  assert(timui_routed_input_configure(app->ui, true) == TIMUI_OK);
  assert(timui_borland_style_install(&app->context, app->ui, &app->style,
                                     &theme, &appearance, NULL, 1,
                                     NULL) == TIMUI_BORLAND_OK);
  assert(sample_native_step_(app));
  assert(sample_fixture_shared_view_(app));
  return fixture;
}
static void close_(ClassicFixture *fixture) {
  sample_cleanup_(fixture->app);
  assert(!fixture->app->failed);
  free(fixture->app);
  assert(close(fixture->sink) == 0 && unlink(fixture->path) == 0);
}
static ClassicSource source_(SampleApp *app) {
  ClassicSource value;
  TimuiBorlandTextSnapshot text;
  memset(&value, 0, sizeof value);
  assert(sample_model_(app, &value.model));
  assert(timui_borland_text_snapshot(app->files[0].text, &text) ==
         TIMUI_BORLAND_OK);
  assert(text.length <= sizeof value.bytes);
  memcpy(value.bytes, text.bytes.ptr, text.length);
  value.length = text.length;
  value.revision = text.revision;
  value.state_id = text.state_id;
  value.save_serial = app->files[0].save_serial;
  return value;
}
static void preserved_(SampleApp *app, const ClassicSource *before,
                       bool restored) {
  ClassicSource after = source_(app);
  size_t i, j;
  assert(after.length == before->length &&
         !memcmp(after.bytes, before->bytes, before->length) &&
         after.revision == before->revision &&
         after.state_id == before->state_id &&
         after.save_serial == before->save_serial && !app->done &&
         !app->failed);
  for (i = 0; i < before->model.value.view_count; ++i) {
    const TimuiBorlandEditorState *old = &before->model.views[i].state;
    for (j = 0; j < after.model.value.view_count; ++j)
      if (after.model.views[j].state.view_id == old->view_id)
        break;
    assert(j < after.model.value.view_count);
    {
      const TimuiBorlandEditorState *now = &after.model.views[j].state;
      assert(now->document_id == old->document_id &&
             now->document_generation == old->document_generation &&
             now->cursor == old->cursor && now->anchor == old->anchor &&
             now->scroll_x == old->scroll_x && now->scroll_y == old->scroll_y);
    }
  }
  if (restored)
    assert(after.model.value.workspace.active_window ==
               before->model.value.workspace.active_window &&
           after.model.value.view_count == before->model.value.view_count &&
           after.model.value.document_count ==
               before->model.value.document_count);
}
static uint64_t binding_(SampleApp *app, TimuiKey key, uint32_t mods) {
  size_t i;
  for (i = 0; i < app->editor_config.binding_count; ++i) {
    const TimuiBorlandBinding *binding = &app->editor_config.bindings[i];
    if (!binding->scope_id && binding->key == key && binding->mods == mods &&
        !binding->codepoint)
      return binding->command_id;
  }
  return 0;
}
static const TimuiBorlandMenuDefinition *group_(SampleApp *app,
                                                const char *label) {
  const TimuiBorlandMenuDefinition *root = NULL;
  uint64_t child = 0;
  size_t i;
  for (i = 0; i < app->editor_config.menu_count; ++i)
    if (app->editor_config.menus[i].id == app->editor_config.menu_root_id)
      root = &app->editor_config.menus[i];
  assert(root);
  for (i = 0; i < root->entry_count; ++i)
    if (root->entries[i].label.len == strlen(label) &&
        !memcmp(root->entries[i].label.ptr, label, strlen(label)))
      child = root->entries[i].submenu_id;
  for (i = 0; i < app->editor_config.menu_count; ++i)
    if (app->editor_config.menus[i].id == child)
      return &app->editor_config.menus[i];
  return NULL;
}
static bool has_command_(const TimuiBorlandMenuDefinition *group, uint64_t id) {
  size_t i;
  if (!group)
    return false;
  for (i = 0; i < group->entry_count; ++i)
    if (group->entries[i].command_id == id)
      return true;
  return false;
}
static void menu_(SampleApp *app, char mnemonic, uint64_t command) {
  char keys[128] = "\033[21~\033[A";
  size_t i, at = strlen(keys);
  const TimuiBorlandMenuDefinition *group =
      group_(app, mnemonic == 'f'   ? "File"
                  : mnemonic == 'c' ? "Compile"
                                    : "Help");
  assert(group);
  keys[at++] = mnemonic;
  for (i = 0; i < group->entry_count && group->entries[i].command_id != command;
       ++i) {
    memcpy(keys + at, "\033[B", 3);
    at += 3;
  }
  assert(i < group->entry_count && at + 2 < sizeof keys);
  keys[at++] = '\r';
  keys[at] = 0;
  assert(sample_native_keys_(app, keys));
}
static bool help_painted_(SampleApp *app) {
  TimuiFrame *frame = NULL;
  TimuiBorlandWorkbenchEditorInput input;
  TimuiCellBuffer *cells;
  TimuiRect root;
  int x, y;
  bool seen = false;
  assert(timui_begin_nonblocking_result(app->ui, &frame) == TIMUI_OK && frame);
  root = timui_root(frame);
  memset(&input, 0, sizeof input);
  input.now_ms = timui_now_ms();
  assert(timui_borland_workbench_draw(app->workbench, frame, &input) ==
         TIMUI_BORLAND_OK);
  assert(sample_paint_(app, frame, root));
  cells = timui_frame_buffer(frame);
  for (y = 1; y < root.h - 2; ++y) {
    char row[128];
    for (x = 0; x < root.w && x < 127; ++x) {
      uint32_t cp = timui_cells_get(cells, x, y)->codepoint;
      row[x] = cp > 0 && cp < 128 ? (char)cp : ' ';
    }
    row[x] = 0;
    if (strstr(row, "Help: Esc/F1 closes"))
      seen = true;
  }
  timui_end(frame);
  assert(timui_output_progress(app->ui, timui_now_ms() + 1000, NULL) ==
         TIMUI_OK);
  return seen;
}
static TimuiBorlandTextSnapshot help_text_(SampleApp *app,
                                           char text[TURBO_C_PATH_BYTES + 1u]) {
  TimuiBorlandTextSnapshot source;
  assert(app->modal && app->path_document);
  assert(timui_borland_text_snapshot(app->path_document, &source) ==
             TIMUI_BORLAND_OK &&
         source.length <= TURBO_C_PATH_BYTES);
  memcpy(text, source.bytes.ptr, source.length);
  text[source.length] = 0;
  return source;
}
static void help_(bool turbo, bool read_only) {
  ClassicFixture fixture = open_(turbo, read_only);
  SampleApp *app = fixture.app;
  ClassicSource before;
  SampleModel model;
  TimuiBorlandTextSnapshot prompt;
  char text[TURBO_C_PATH_BYTES + 1u];
  uint64_t help_revision, help_state;
  size_t help_length;
  uint64_t help, prompt_id;
  size_t i;
  app->args.path = fixture.path;
  assert(sample_native_keys_(app, "\033[C\033[C"));
  before = source_(app);
  assert(sample_native_keys_(app, "\033OP") && app->modal &&
         help_painted_(app));
  assert(sample_model_(app, &model));
  for (i = 0; i < model.value.view_count; ++i)
    if (model.views[i].state.document_id == app->path_id)
      break;
  assert(i < model.value.view_count && model.views[i].options.read_only &&
         !model.views[i].options.writable);
  prompt = help_text_(app, text);
  help_revision = prompt.revision;
  help_state = prompt.state_id;
  help_length = prompt.length;
  assert(strstr(text, "F1  Help") && strstr(text, "F2  Save") &&
         strstr(text, "F3  Open file") && strstr(text, "Menu: Reopen file") &&
         !strstr(text, "F4  Reopen") && !strstr(text, "F8  Cancel"));
  if (turbo)
    assert(strstr(text, "F9  Make") && strstr(text, "Menu: Cancel compiler"));
  assert(sample_native_keys_(app, "Z\033[C\r\033OQ\033[20~"));
  assert(app->modal && help_painted_(app) &&
         app->job.state == TURBO_C_JOB_IDLE);
  prompt = help_text_(app, text);
  assert(prompt.revision == help_revision && prompt.state_id == help_state &&
         prompt.length == help_length);
  preserved_(app, &before, false);
  assert(sample_native_keys_(app, "\033[27u") && !app->modal &&
         !help_painted_(app));
  preserved_(app, &before, true);
  assert(sample_native_keys_(app, "\033OP\033OP") && !app->modal);
  preserved_(app, &before, true);
  help = binding_(app, TIMUI_KEY_F1, 0);
  assert(help);
  menu_(app, 'h', help);
  assert(app->modal && help_painted_(app));
  assert(sample_native_keys_(app, "\033[13;3~") && !app->modal);
  preserved_(app, &before, true);
  /* F1 during a path prompt is local disabled input, not nested Help. */
  assert(sample_native_keys_(app, "\033ORabc") && app->modal);
  prompt_id = app->path_id;
  assert(sample_native_keys_(app, "\033OP") && app->modal &&
         app->path_id == prompt_id && !help_painted_(app));
  assert(timui_borland_text_snapshot(app->path_document, &prompt) ==
             TIMUI_BORLAND_OK &&
         prompt.length == 3 && !memcmp(prompt.bytes.ptr, "abc", 3));
  assert(sample_native_keys_(app, "\033[27u") && !app->modal);
  preserved_(app, &before, true);
  close_(&fixture);
}
static void help_registry_(bool turbo) {
  ClassicFixture fixture = open_(turbo, false);
  SampleApp *app = fixture.app;
  TimuiBorlandWorkbenchEditorConfig config = app->editor_config;
  TimuiBorlandWorkbenchCommand commands[32];
  TimuiBorlandBinding bindings[32];
  ClassicSource before;
  char text[TURBO_C_PATH_BYTES + 1u];
  size_t i;
  app->args.path = fixture.path;
  assert(config.command_count <= 32 && config.binding_count <= 32);
  memcpy(commands, config.commands, config.command_count * sizeof *commands);
  memcpy(bindings, config.bindings, config.binding_count * sizeof *bindings);
  for (i = 0; i < config.command_count; ++i)
    if (commands[i].descriptor.id == SAMPLE_OPEN) {
      commands[i].descriptor.label = (TimuiBorlandSpan){"Load", 4};
      commands[i].descriptor.shortcut = (TimuiBorlandSpan){"Alt-P", 5};
    }
  for (i = 0; i < config.binding_count; ++i)
    if (bindings[i].command_id == SAMPLE_OPEN) {
      bindings[i].key = TIMUI_KEY_UNKNOWN;
      bindings[i].codepoint = 'p';
      bindings[i].mods = TIMUI_MOD_ALT;
    }
  config.keymap = TIMUI_BORLAND_KEYMAP_MODERN;
  config.commands = commands;
  config.bindings = bindings;
  assert(timui_borland_workbench_editor_configure(app->workbench, &config) ==
         TIMUI_BORLAND_OK);
  before = source_(app);
  assert(sample_native_keys_(app, "\033OP") && app->modal &&
         help_painted_(app));
  (void)help_text_(app, text);
  assert(strstr(text, "Ctrl-S  Save") && strstr(text, "Alt-P  Load") &&
         !strstr(text, "F2  Save") && !strstr(text, "F3  Open file") &&
         !strstr(text, "F4  Reopen") && !strstr(text, "F8  Cancel"));
  assert(sample_native_keys_(app, "\033[27u") && !app->modal);
  preserved_(app, &before, true);
  close_(&fixture);
}
/* The interactive (run_supported) Help is the surface that advertises
 * Ctrl-Space; it must disclose that the key needs a kitty-keyboard
 * terminal and offer the everywhere LSP-menu command instead. */
static void help_interactive_(bool turbo, bool emacs) {
  ClassicFixture fixture = open_(turbo, false);
  SampleApp *app = fixture.app;
  ClassicSource before;
  char text[TURBO_C_PATH_BYTES + 1u];
  app->args.path = fixture.path;
  /* The fixture output is not a foreground TTY, so the sample never sets
   * run_supported itself; flipping it after startup selects the same
   * interactive Help text. emacs only stretches the rendered text. */
  app->args.emacs_keys = emacs;
  before = source_(app);
  app->run_supported = true;
  assert(sample_native_keys_(app, "\033OP") && app->modal);
  (void)help_text_(app, text);
  assert(strstr(text, "Ctrl-Space* Complete symbol") &&
         strstr(text, "Ctrl-Space needs a kitty-keyboard terminal") &&
         strstr(text, "Complete Symbol command works on every terminal") &&
         /* Correct sibling: untouched rows keep their advertised keys. */
         strstr(text, "Alt-G       Go to Definition"));
  assert(sample_native_keys_(app, "\033[27u") && !app->modal);
  preserved_(app, &before, true);
  close_(&fixture);
}
static bool rect_equal_(TimuiRect a, TimuiRect b) {
  return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}
static bool windows_preserved_(const SampleModel *before,
                               const SampleModel *after, const char *key) {
  size_t i, j;
  bool same = true;
  for (i = 0; i < before->value.workspace.window_count; ++i) {
    const TimuiBorlandWindowState *old = &before->windows[i];
    for (j = 0; j < after->value.workspace.window_count; ++j)
      if (after->windows[j].id == old->id)
        break;
    assert(j < after->value.workspace.window_count);
    if (!rect_equal_(old->rect, after->windows[j].rect) ||
        !rect_equal_(old->restore_rect, after->windows[j].restore_rect) ||
        old->maximized != after->windows[j].maximized) {
      fprintf(stderr,
              "Help %s moved window %llu: (%d,%d,%d,%d) -> "
              "(%d,%d,%d,%d)\n",
              key, (unsigned long long)old->id, old->rect.x, old->rect.y,
              old->rect.w, old->rect.h, after->windows[j].rect.x,
              after->windows[j].rect.y, after->windows[j].rect.w,
              after->windows[j].rect.h);
      same = false;
    }
  }
  return same;
}
static bool modal_window_command_(bool turbo, size_t which) {
  static const char *keys[] = {"\033[15;5~", "\033[15;2~", "\033[17~",
                               "\033[17;2~"};
  static const char *names[] = {"Tile", "Cascade", "Next", "Previous"};
  ClassicFixture fixture = open_(turbo, false);
  SampleApp *app = fixture.app;
  ClassicSource before, after;
  SampleModel help, changed;
  size_t i;
  bool kept, moved = false;
  app->args.path = fixture.path;
  before = source_(app);
  /* Positive: the same layout/cycling command remains effective normally. */
  assert(sample_native_keys_(app, keys[which]));
  after = source_(app);
  if (which < 2) {
    for (i = 0; i < before.model.value.workspace.window_count; ++i) {
      size_t j;
      for (j = 0; j < after.model.value.workspace.window_count; ++j)
        if (after.model.windows[j].id == before.model.windows[i].id)
          break;
      assert(j < after.model.value.workspace.window_count);
      moved = moved || !rect_equal_(before.model.windows[i].rect,
                                    after.model.windows[j].rect);
    }
    assert(moved);
  } else
    assert(before.model.value.workspace.active_window !=
           after.model.value.workspace.active_window);
  assert(before.length == after.length &&
         !memcmp(before.bytes, after.bytes, before.length) &&
         before.revision == after.revision &&
         before.state_id == after.state_id);
  /* Cascade must start from a different arrangement in its negative control. */
  if (which == 1) {
    assert(sample_native_keys_(app, keys[0]));
    after = source_(app);
  }
  before = after;
  assert(sample_native_keys_(app, "\033OP") && app->modal &&
         help_painted_(app) && sample_model_(app, &help));
  assert(sample_native_keys_(app, keys[which]) && app->modal &&
         sample_model_(app, &changed));
  kept = windows_preserved_(&before.model, &changed, names[which]);
  if (changed.value.workspace.active_window !=
          help.value.workspace.active_window ||
      !help_painted_(app)) {
    fprintf(stderr, "Help %s changed active window %llu -> %llu or hid Help\n",
            names[which],
            (unsigned long long)help.value.workspace.active_window,
            (unsigned long long)changed.value.workspace.active_window);
    kept = false;
  }
  for (i = 0; i < help.value.workspace.window_count; ++i)
    if (help.windows[i].id != changed.windows[i].id)
      kept = false;
  preserved_(app, &before, false);
  assert(sample_native_keys_(app, "\033[27u") && !app->modal);
  after = source_(app);
  kept = windows_preserved_(&before.model, &after.model, names[which]) && kept;
  preserved_(app, &before, true);
  close_(&fixture);
  return kept;
}
static void help_search_history_(void) {
  ClassicFixture fixture = open_(true, false);
  SampleApp *app = fixture.app;
  ClassicSource before, edited;
  TimuiBorlandTextSnapshot prompt;
  TimuiBorlandWorkbenchOwnedAction *search;
  uint64_t prompt_id, prompt_revision, prompt_state;
  app->args.path = fixture.path;
  /* Two separate edits, then one Undo populate both sides of history. */
  assert(sample_native_keys_(app, "Z\033[CX"));
  edited = source_(app);
  assert(sample_native_keys_(app, "\033[23~"));
  assert(timui_borland_text_can_undo(app->files[0].text) &&
         timui_borland_text_can_redo(app->files[0].text));
  before = source_(app);
  assert(sample_native_keys_(app, "\033OP\033[23~\033[24~\032\031") &&
         app->modal && help_painted_(app));
  preserved_(app, &before, false);
  assert(timui_borland_text_can_undo(app->files[0].text) &&
         timui_borland_text_can_redo(app->files[0].text));
  assert(sample_native_keys_(app, "\033[27u") && !app->modal);
  preserved_(app, &before, true);
  /* F1 while a populated Search prompt is live preserves its owned request. */
  assert(sample_native_keys_(app, "\006alp") && app->modal &&
         app->search.request);
  search = app->search.request;
  prompt_id = app->path_id;
  assert(timui_borland_text_snapshot(app->path_document, &prompt) ==
         TIMUI_BORLAND_OK);
  prompt_revision = prompt.revision;
  prompt_state = prompt.state_id;
  assert(sample_native_keys_(app, "\033OP") && app->modal &&
         !help_painted_(app) && app->path_id == prompt_id &&
         app->search.request == search);
  assert(timui_borland_text_snapshot(app->path_document, &prompt) ==
             TIMUI_BORLAND_OK &&
         prompt.length == 3 && !memcmp(prompt.bytes.ptr, "alp", 3) &&
         prompt.revision == prompt_revision && prompt.state_id == prompt_state);
  preserved_(app, &before, false);
  assert(sample_native_keys_(app, "\033[27u") && !app->modal);
  preserved_(app, &before, true);
  /* The original redo and both undo units still carry their exact bytes. */
  assert(sample_native_keys_(app, "\033[24~"));
  {
    ClassicSource redone = source_(app);
    assert(redone.length == edited.length &&
           !memcmp(redone.bytes, edited.bytes, edited.length));
  }
  assert(sample_native_keys_(app, "\033[23~\033[23~"));
  {
    ClassicSource undone = source_(app);
    assert(undone.length == 5 && !memcmp(undone.bytes, "alpha", 5));
  }
  close_(&fixture);
}
static void defaults_(bool turbo) {
  ClassicFixture fixture = open_(turbo, false);
  SampleApp *app = fixture.app;
  SampleModel before, after;
  TimuiBorlandCommand command;
  ClassicSource source;
  size_t i;
  char saved[8] = {0};
  int file;
  app->args.path = fixture.path;
  assert(group_(app, "Compile") &&
         has_command_(group_(app, "Compile"), SAMPLE_COMPILE) &&
         has_command_(group_(app, "Compile"), SAMPLE_CANCEL));
  assert(!has_command_(group_(app, "Help"), SAMPLE_COMPILE) &&
         !has_command_(group_(app, "Help"), SAMPLE_CANCEL));
  assert(has_command_(group_(app, "File"), SAMPLE_REOPEN));
  for (i = 0; i < app->editor_config.binding_count; ++i) {
    const TimuiBorlandBinding *binding = &app->editor_config.bindings[i];
    assert(binding->command_id != SAMPLE_REOPEN &&
           binding->command_id != SAMPLE_CANCEL);
    assert(binding->key != TIMUI_KEY_F4 && binding->key != TIMUI_KEY_F7 &&
           binding->key != TIMUI_KEY_F8);
  }
  assert(binding_(app, TIMUI_KEY_F9, 0) == SAMPLE_COMPILE &&
         binding_(app, TIMUI_KEY_F9, TIMUI_MOD_ALT) == SAMPLE_COMPILE &&
         binding_(app, TIMUI_KEY_F9, TIMUI_MOD_CTRL) == SAMPLE_RUN);
  assert(timui_borland_workbench_editor_command(app->workbench, SAMPLE_REOPEN,
                                                &command) == TIMUI_BORLAND_OK &&
         !command.shortcut.len);
  assert(timui_borland_workbench_editor_command(app->workbench, SAMPLE_CANCEL,
                                                &command) == TIMUI_BORLAND_OK &&
         !command.shortcut.len);
  assert(sample_native_keys_(app, "Z\033OQ")); /* F2 saves. */
  assert(!timui_borland_text_dirty(app->files[0].text));
  file = open(fixture.path, O_RDONLY);
  assert(file >= 0 && read(file, saved, sizeof saved) == 6 &&
         close(file) == 0 && !memcmp(saved, "Zalpha", 6));
  assert(sample_model_(app, &before));
  assert(sample_native_keys_(app, "\033[15~") && sample_model_(app, &after));
  assert(after.windows[after.value.workspace.window_count - 1].maximized);
  assert(sample_native_keys_(app, "\033[15~\033[17~") &&
         sample_model_(app, &after));
  assert(after.value.workspace.active_window !=
         before.value.workspace.active_window);
  assert(sample_native_keys_(app, "\033[17;2~") && sample_model_(app, &after));
  assert(after.value.workspace.active_window ==
         before.value.workspace.active_window);
  source = source_(app);
  /* F4 must not reload externally changed bytes; F7 must not close a view. */
  file = open(fixture.path, O_WRONLY | O_TRUNC);
  assert(file >= 0 && write(file, "beta!", 5) == 5 && close(file) == 0);
  assert(sample_native_keys_(app, "\033OS\033[18~\033[19~\033[20;5~"));
  preserved_(app, &source, true);
  assert(app->job.state == TURBO_C_JOB_IDLE);
  menu_(app, 'f', SAMPLE_REOPEN);
  source = source_(app);
  assert(source.length == 5 && !memcmp(source.bytes, "beta!", 5));
  /* F10 still reaches the same Open command, and debugger keys keep it open. */
  assert(sample_native_keys_(app, "\033[21~\r\r") && app->modal);
  assert(sample_native_keys_(app, "\033OS\033[18~\033[19~") && app->modal);
  assert(sample_native_keys_(app, "\033[27u") && !app->modal);
  assert(sample_native_keys_(app, "\033[13;3~") && sample_model_(app, &after));
  assert(after.value.workspace.window_count == 1 && app->file_count == 1);
  assert(sample_native_keys_(app, "\033x") && app->done);
  close_(&fixture);
}
static void wait_job_(SampleApp *app) {
  uint64_t deadline = timui_now_ms() + 2500;
  while (app->job.state != TURBO_C_JOB_IDLE && timui_now_ms() < deadline) {
    assert(sample_job_poll_(app));
    (void)poll(NULL, 0, 5);
  }
  assert(app->job.state == TURBO_C_JOB_IDLE && app->compile_finished &&
         app->compile_outcome == TURBO_C_JOB_CANCELLED);
}
static void compiler_(const char *compiler) {
  ClassicFixture fixture = open_(true, false);
  SampleApp *app = fixture.app;
  char record[] = "/tmp/timui-classic-cc-XXXXXX", flags[128];
  const char *old_cc = getenv("CC"), *old_flags = getenv("CFLAGS");
  char *saved_cc = old_cc ? strdup(old_cc) : NULL;
  char *saved_flags = old_flags ? strdup(old_flags) : NULL;
  const char *keys[] = {"\033[20~", "\033[20;3~"};
  size_t i;
  int file = mkstemp(record);
  assert(file >= 0 && close(file) == 0);
  assert((!old_cc || saved_cc) && (!old_flags || saved_flags));
  assert(snprintf(flags, sizeof flags, "--record %s --hang", record) > 0);
  assert(setenv("CC", compiler, 1) == 0 && setenv("CFLAGS", flags, 1) == 0);
  app->args.path = fixture.path;
  for (i = 0; i < sizeof keys / sizeof keys[0]; ++i) {
    ClassicSource before;
    pid_t child;
    assert(sample_native_keys_(app, keys[i]) &&
           app->job.state == TURBO_C_JOB_RUNNING && app->compile_tag.valid);
    child = app->job.pid;
    before = source_(app);
    assert(sample_native_keys_(app, "\033OS\033[18~\033[19~\033[20;5~"));
    assert(app->job.state == TURBO_C_JOB_RUNNING && app->job.pid == child &&
           kill(child, 0) == 0);
    preserved_(app, &before, true);
    menu_(app, 'c', SAMPLE_CANCEL);
    assert(app->job.state == TURBO_C_JOB_STOPPING);
    wait_job_(app);
  }
  assert(saved_cc ? setenv("CC", saved_cc, 1) == 0 : unsetenv("CC") == 0);
  assert(saved_flags ? setenv("CFLAGS", saved_flags, 1) == 0
                     : unsetenv("CFLAGS") == 0);
  free(saved_cc);
  free(saved_flags);
  close_(&fixture);
  assert(unlink(record) == 0);
}
int main(int argc, char **argv) {
  size_t i;
  bool kept = true;
  (void)borland_sample_run;
  (void)sample_native_open_;
  assert(argc == 2);
  help_search_history_();
  for (i = 0; i < 4; ++i) {
    kept = modal_window_command_(false, i) && kept;
    kept = modal_window_command_(true, i) && kept;
  }
  assert(kept);
  help_(false, false);
  help_(true, false);
  help_(true, true);
  help_registry_(false);
  help_registry_(true);
  help_interactive_(true, false);
  help_interactive_(false, true);
  defaults_(false);
  defaults_(true);
  compiler_(argv[1]);
  puts("classic sample keys: Help/modal isolation, reserved debugger keys, "
       "retained defaults and compiler aliases PASS");
  return 0;
}
