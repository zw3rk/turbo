/* Native Save As regression: exact bytes, shared ownership and refused paths.
 * Issue: docs/handoff/2026-10-04-turbo-menu-save-as.md.
 * Parser, routing and frames share explicit logical time; no sleeps.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
struct Timui;
static unsigned long long save_as_now_(const struct Timui *ui);
#define TIMUI_INPUT_NOW_MS_(ui) save_as_now_(ui)
#define TIMUI_IMPLEMENTATION
#include "timui.h"
#define TIMUI_BORLAND_IMPLEMENTATION
#include "timui_borland.h"
#include <assert.h>
#include <errno.h>
#include <stdio.h>
typedef struct {
  bool refuse_rename, refuse_after_rename, refuse_next;
  size_t live, refused, renames;
} SaveAsFault;
/* Single native fixture owns the syscall hook; the callback signature has no
 * context argument. All allocator ownership remains in fixture->fault. */
static SaveAsFault *active_fault_;
static int save_as_rename_(const char *from, const char *to) {
  int result;
  assert(active_fault_);
  ++active_fault_->renames;
  if (active_fault_->refuse_rename) {
    errno = EIO;
    return -1;
  }
  result = rename(from, to);
  if (!result && active_fault_->refuse_after_rename) {
    active_fault_->refuse_after_rename = false;
    active_fault_->refuse_next = true;
  }
  return result;
}
#define TURBO_C_SAVE_RENAME save_as_rename_
#include "../../../examples/borland_sample.h"
#include "../sample_shared_view_fixture.h"

typedef struct {
  SampleApp *app;
  uint64_t now_ms;
  char directory[64], original[128], target[128];
  int sink;
  SaveAsFault fault;
} SaveAsFixture;
typedef struct {
  uint64_t revision, state_id, serial;
  size_t history;
  char path[128], title[256];
  bool dirty;
} SaveAsBefore;

static bool refuse_alloc_(SaveAsFault *fault) {
  if (!fault->refuse_next)
    return false;
  fault->refuse_next = false;
  ++fault->refused;
  return true;
}
static void *alloc_(void *context, size_t size) {
  SaveAsFault *fault = context;
  void *ptr;
  if (refuse_alloc_(fault))
    return NULL;
  ptr = malloc(size);
  if (ptr)
    ++fault->live;
  return ptr;
}
static void *realloc_(void *context, void *ptr, size_t old, size_t size) {
  SaveAsFault *fault = context;
  bool absent = ptr == NULL;
  void *value;
  (void)old;
  if (refuse_alloc_(fault))
    return NULL;
  value = realloc(ptr, size);
  if (value && absent)
    ++fault->live;
  return value;
}
static void free_(void *context, void *ptr, size_t size) {
  SaveAsFault *fault = context;
  (void)size;
  if (ptr) {
    assert(fault->live);
    --fault->live;
    free(ptr);
  }
}

static unsigned long long save_as_now_(const Timui *ui) {
  const SaveAsFixture *fixture = timui_userdata(ui);
  assert(fixture);
  return fixture->now_ms;
}
static void disk_write_(const char *path, const char *bytes) {
  size_t length = strlen(bytes);
  int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
  assert(fd >= 0 && write(fd, bytes, length) == (ssize_t)length);
  assert(close(fd) == 0);
}
static void disk_bytes_(const char *path, const char *expected) {
  char bytes[128];
  size_t length = strlen(expected);
  int fd = open(path, O_RDONLY);
  assert(fd >= 0 && length < sizeof bytes);
  assert(read(fd, bytes, sizeof bytes) == (ssize_t)length);
  assert(!memcmp(bytes, expected, length) && close(fd) == 0);
}
static void text_bytes_(TimuiBorlandTextBuffer *text, const char *expected) {
  TimuiBorlandTextSnapshot source;
  assert(timui_borland_text_snapshot(text, &source) == TIMUI_BORLAND_OK);
  assert(source.length == strlen(expected));
  assert(!memcmp(source.bytes.ptr, expected, source.length));
}
static void step_(SaveAsFixture *fixture) {
  TimuiFrame *frame = NULL;
  assert(timui_begin_nonblocking_result(fixture->app->ui, &frame) == TIMUI_OK);
  assert(frame && sample_frame_at_(fixture->app, frame, fixture->now_ms));
  /* /dev/null has no asynchronous output behavior; this real deadline only
   * contains native descriptor cleanup, never decides a UI predicate. */
  assert(timui_output_progress(fixture->app->ui, timui_now_ms(), NULL) ==
         TIMUI_OK);
  assert(!fixture->app->failed);
}
static void keys_(SaveAsFixture *fixture, const char *keys) {
  size_t i, length = strlen(keys);
  TimuiInputStatus input;
  assert(write(fixture->app->input_pipe[1], keys, length) == (ssize_t)length);
  for (i = 0; i < 64; ++i) {
    step_(fixture);
    assert(timui_input_status(fixture->app->ui, &input) == TIMUI_OK);
    if (!input.queued && !input.maintenance_pending)
      return;
    fixture->now_ms +=
        input.maintenance_pending ? input.maintenance_delay_ms : 1u;
  }
  assert(!"input debt must drain within 64 explicit frames");
}
static void open_(SaveAsFixture *fixture, bool turbo, bool read_only) {
  SampleApp *app;
  TimuiConfig config = TIMUI_CONFIG_INIT;
  TimuiOutputOptions output = TIMUI_OUTPUT_OPTIONS_INIT;
  TimuiTheme theme = timui_borland_theme();
  TimuiBorlandAppearance appearance = timui_borland_appearance(true);
  TimuiAllocator allocator;
  memset(fixture, 0, sizeof *fixture);
  active_fault_ = &fixture->fault;
  allocator = (TimuiAllocator){&fixture->fault, alloc_, realloc_, free_};
  fixture->now_ms = 100;
  memcpy(fixture->directory, "/tmp/timui-save-as-XXXXXX",
         sizeof "/tmp/timui-save-as-XXXXXX");
  assert(mkdtemp(fixture->directory));
  assert(snprintf(fixture->original, sizeof fixture->original, "%s/old.c",
                  fixture->directory) > 0);
  assert(snprintf(fixture->target, sizeof fixture->target, "%s/new file;$.c",
                  fixture->directory) > 0);
  disk_write_(fixture->original, "alpha");
  fixture->sink = open("/dev/null", O_WRONLY);
  assert(fixture->sink >= 0);
  app = calloc(1, sizeof *app);
  assert(app);
  fixture->app = app;
  app->args.path = fixture->original;
  app->args.read_only = read_only;
  app->turbo = turbo;
  app->job = TURBO_C_JOB_INIT;
  app->input_pipe[0] = app->input_pipe[1] = -1;
  assert(pipe(app->input_pipe) == 0);
  assert(timui_borland_context_init(&app->context, &allocator) ==
         TIMUI_BORLAND_OK);
  assert(timui_borland_scratch_init(&app->scratch, &app->context,
                                    128u * 1024u) == TIMUI_BORLAND_OK);
  config.flags = 0;
  config.input_fd = app->input_pipe[0];
  config.output_fd = fixture->sink;
  config.userdata = fixture;
  config.allocator = allocator;
  output.mode = TIMUI_OUTPUT_RETAINED;
  output.max_pending_bytes = 1024u * 1024u;
  assert(timui_open_bounded(&config, &output, timui_now_ms(), &app->ui) ==
         TIMUI_OK);
  assert(timui_ui_resize(app->ui, 100, 30) == TIMUI_OK);
  assert(timui_routed_input_configure(app->ui, true) == TIMUI_OK);
  assert(timui_borland_style_install(&app->context, app->ui, &app->style,
                                     &theme, &appearance, NULL, 1,
                                     NULL) == TIMUI_BORLAND_OK);
  step_(fixture);
}
static void open_two_(SaveAsFixture *fixture, bool turbo, bool read_only) {
  open_(fixture, turbo, read_only);
  assert(sample_fixture_shared_view_(fixture->app));
  step_(fixture);
}
static void close_(SaveAsFixture *fixture) {
  sample_cleanup_(fixture->app);
  assert(!fixture->app->failed);
  assert(fixture->fault.live == 0);
  free(fixture->app);
  assert(close(fixture->sink) == 0);
  assert(unlink(fixture->original) == 0);
  if (unlink(fixture->target) < 0)
    assert(errno == ENOENT);
  assert(rmdir(fixture->directory) == 0);
  active_fault_ = NULL;
}
static SaveAsBefore before_(SaveAsFixture *fixture) {
  SaveAsBefore before;
  TimuiBorlandTextSnapshot source;
  SampleFile *file = &fixture->app->files[0];
  assert(timui_borland_text_snapshot(file->text, &source) == TIMUI_BORLAND_OK);
  memset(&before, 0, sizeof before);
  before.revision = source.revision;
  before.state_id = source.state_id;
  before.serial = file->save_serial;
  before.history = timui_borland_text_history_bytes(file->text);
  before.dirty = timui_borland_text_dirty(file->text) != 0;
  assert(strlen(file->path) < sizeof before.path);
  memcpy(before.path, file->path, strlen(file->path) + 1);
  memcpy(before.title, file->title, strlen(file->title) + 1);
  return before;
}
static void unchanged_(SaveAsFixture *fixture, const SaveAsBefore *before) {
  SaveAsBefore after = before_(fixture);
  assert(after.revision == before->revision &&
         after.state_id == before->state_id && after.serial == before->serial &&
         after.history == before->history && after.dirty == before->dirty);
  assert(!strcmp(after.path, before->path) &&
         !strcmp(after.title, before->title));
  text_bytes_(fixture->app->files[0].text, before->dirty ? "Xalpha" : "alpha");
}
static uint64_t save_as_command_(SampleApp *app) {
  size_t i;
  for (i = 0; i < app->editor_config.command_count; ++i) {
    const TimuiBorlandCommand *command =
        &app->editor_config.commands[i].descriptor;
    if (command->label.len == sizeof "Save As..." - 1 &&
        !memcmp(command->label.ptr, "Save As...", sizeof "Save As..." - 1))
      return command->id;
  }
  assert(!"File must expose a Save As... command");
  return 0;
}
static void menu_(SaveAsFixture *fixture) {
  SampleApp *app = fixture->app;
  const TimuiBorlandMenuDefinition *file = NULL;
  uint64_t command = save_as_command_(app), child = 0;
  size_t i, j;
  for (i = 0; i < app->editor_config.menu_count; ++i)
    if (app->editor_config.menus[i].id == app->editor_config.menu_root_id)
      for (j = 0; j < app->editor_config.menus[i].entry_count; ++j) {
        const TimuiBorlandMenuEntry *entry =
            &app->editor_config.menus[i].entries[j];
        if (entry->label.len == 4 && !memcmp(entry->label.ptr, "File", 4))
          child = entry->submenu_id;
      }
  for (i = 0; i < app->editor_config.menu_count; ++i)
    if (app->editor_config.menus[i].id == child)
      file = &app->editor_config.menus[i];
  assert(file);
  keys_(fixture, "\033[21~f");
  for (i = 0; i < file->entry_count && file->entries[i].command_id != command;
       ++i)
    if (!file->entries[i].separator)
      keys_(fixture, "\033[B");
  assert(i < file->entry_count);
  keys_(fixture, "\r");
}
static void prompt_(SaveAsFixture *fixture, const char *path) {
  SampleApp *app = fixture->app;
  assert(app->modal && app->path_document);
  keys_(fixture, "\001"); /* Borland Ctrl-A selects the initial path. */
  keys_(fixture, "\177");
  keys_(fixture, path);
  text_bytes_(app->path_document, path);
}
static void accepted_(SaveAsFixture *fixture, const SaveAsBefore *before,
                      const char *path) {
  SampleApp *app = fixture->app;
  SampleModel model;
  SaveAsBefore after = before_(fixture);
  size_t i;
  const char *title = strrchr(path, '/');
  title = title ? title + 1 : path;
  assert(!app->modal && !app->failed && app->file_count == 1);
  assert(!strcmp(app->files[0].path, path) &&
         !strcmp(app->files[0].title, title));
  assert(after.revision == before->revision &&
         after.state_id == before->state_id &&
         after.history == before->history &&
         after.serial == before->serial + 1);
  assert(!timui_borland_text_dirty(app->files[0].text));
  assert(sample_model_(app, &model) && model.value.view_count == 2 &&
         model.value.document_count == 1);
  for (i = 0; i < model.value.view_count; ++i) {
    assert(model.views[i].title.len == strlen(title));
    assert(!memcmp(model.views[i].title.ptr, title, strlen(title)));
    assert(model.views[i].state.document_id == app->files[0].id);
  }
  disk_bytes_(path, before->dirty ? "Xalpha" : "alpha");
}
static void success_(bool turbo, bool existing, bool same) {
  SaveAsFixture fixture;
  SaveAsBefore before;
  const char *target;
  open_two_(&fixture, turbo, false);
  target = same ? fixture.original : fixture.target;
  if (existing)
    disk_write_(fixture.target, "replace me");
  keys_(&fixture, "X");
  before = before_(&fixture);
  menu_(&fixture);
  text_bytes_(fixture.app->path_document, fixture.original);
  {
    SampleModel model;
    size_t i;
    assert(sample_model_(fixture.app, &model));
    for (i = 0; i < model.value.view_count; ++i)
      if (model.views[i].state.document_id == fixture.app->path_id)
        break;
    assert(i < model.value.view_count);
    assert(model.views[i].state.anchor == 0 &&
           model.views[i].state.cursor == strlen(fixture.original));
  }
  prompt_(&fixture, target);
  keys_(&fixture, "\r");
  accepted_(&fixture, &before, target);
  if (!same)
    disk_bytes_(fixture.original, "alpha");
  /* F2 follows the accepted new path; one Undo still restores original text. */
  keys_(&fixture, "\033[23~");
  text_bytes_(fixture.app->files[0].text, "alpha");
  assert(timui_borland_text_dirty(fixture.app->files[0].text));
  keys_(&fixture, "\033OQ");
  disk_bytes_(target, "alpha");
  close_(&fixture);
}
static void refusal_(unsigned which) {
  SaveAsFixture fixture;
  SaveAsBefore before;
  char path[256];
  SampleModel model;
  size_t i;
  open_two_(&fixture, true, which == 6);
  if (which != 6)
    keys_(&fixture, "X");
  before = before_(&fixture);
  if (which == 6) {
    (void)save_as_command_(fixture.app);
    keys_(&fixture, "\033[21~fa");
    assert(!fixture.app->modal); /* Read-only menu command stays disabled. */
    unchanged_(&fixture, &before);
    keys_(&fixture, "\033");
    keys_(&fixture, "\033");
    close_(&fixture);
    return;
  }
  menu_(&fixture);
  assert(fixture.app->modal);
  if (which == 0) {
    prompt_(&fixture, fixture.target);
    keys_(&fixture, "\033");
    assert(!fixture.app->modal);
  } else {
    if (which == 1)
      path[0] = 0;
    else if (which == 2)
      assert(snprintf(path, sizeof path, "%s/missing/file.c",
                      fixture.directory) > 0);
    else
      assert(snprintf(path, sizeof path, "%s", fixture.target) > 0);
    if (which == 3)
      assert(symlink(fixture.original, fixture.target) == 0);
    if (which == 4)
      fixture.fault.refuse_rename = true;
    if (which == 5 || which == 7) {
      assert(sample_model_(fixture.app, &model));
      for (i = 0; i < model.value.view_count; ++i)
        if (model.views[i].state.document_id == fixture.app->files[0].id) {
          if (which == 5) {
            TimuiBorlandTextSnapshot source;
            TimuiBorlandEditorState *state = &model.views[i].state;
            size_t j;
            assert(timui_borland_text_snapshot(fixture.app->files[0].text,
                                               &source) == TIMUI_BORLAND_OK);
            assert(timui_borland_editor_state_init(
                       &fixture.app->context, &source, state->view_id,
                       state->generation + 1, state) == TIMUI_BORLAND_OK);
            for (j = 0; j < model.value.workspace.window_count; ++j)
              if (model.windows[j].view_id == state->view_id) {
                model.windows[j].view_generation = state->generation;
                model.windows[j].focus_generation = state->generation;
              }
          } else {
            model.views[i].options.read_only = true;
            model.views[i].options.writable = false;
          }
          ++model.views[i].epoch;
        }
      ++model.value.workspace.epoch;
      assert(timui_borland_workbench_editor_replace(
                 fixture.app->workbench, &model.value) == TIMUI_BORLAND_OK);
    }
    prompt_(&fixture, path);
    keys_(&fixture, "\r");
    fixture.fault.refuse_rename = false;
    assert(fixture.app->modal);
    unchanged_(&fixture, &before);
    disk_bytes_(fixture.original, "alpha");
    if (which == 4) {
      assert(access(fixture.target, F_OK) < 0 && errno == ENOENT);
      /* Retry is a new decision, and no refused rename changed path/state. */
      keys_(&fixture, "\r");
      accepted_(&fixture, &before, fixture.target);
    } else
      keys_(&fixture, "\033");
    assert(!fixture.app->modal);
  }
  if (which != 4)
    unchanged_(&fixture, &before);
  disk_bytes_(fixture.original, "alpha");
  if (which != 3 && which != 4)
    assert(access(fixture.target, F_OK) < 0 && errno == ENOENT);
  close_(&fixture);
}
static void collision_(void) {
  SaveAsFixture fixture;
  SaveAsBefore before;
  open_two_(&fixture, true, false);
  disk_write_(fixture.target, "second");
  keys_(&fixture, "\033OR");
  assert(fixture.app->modal);
  keys_(&fixture, fixture.target);
  keys_(&fixture, "\r");
  assert(!fixture.app->modal && fixture.app->file_count == 2);
  keys_(&fixture, "\033[17~X"); /* F6 returns to original shared buffer. */
  text_bytes_(fixture.app->files[0].text, "Xalpha");
  before = before_(&fixture);
  menu_(&fixture);
  prompt_(&fixture, fixture.target);
  keys_(&fixture, "\r");
  assert(fixture.app->modal && fixture.app->file_count == 2);
  unchanged_(&fixture, &before);
  disk_bytes_(fixture.target, "second");
  text_bytes_(fixture.app->files[1].text, "second");
  keys_(&fixture, "\033");
  close_(&fixture);
}
static void malformed_(void) {
  SaveAsFixture fixture;
  SaveAsBefore before;
  open_two_(&fixture, true, false);
  keys_(&fixture, "X");
  before = before_(&fixture);
  menu_(&fixture);
  prompt_(&fixture, "");
  keys_(&fixture, "\033[200~bad\npath\033[201~");
  text_bytes_(fixture.app->path_document, "bad\npath");
  keys_(&fixture, "\r");
  assert(fixture.app->modal);
  unchanged_(&fixture, &before);
  disk_bytes_(fixture.original, "alpha");
  keys_(&fixture, "\033");
  close_(&fixture);
}
static void retained_tail_(void) {
  SaveAsFixture fixture;
  open_two_(&fixture, true, false);
  keys_(&fixture, "X");
  menu_(&fixture);
  prompt_(&fixture, fixture.target);
  keys_(&fixture, "\rY");
  assert(!fixture.app->modal &&
         !strcmp(fixture.app->files[0].path, fixture.target));
  disk_bytes_(fixture.original, "alpha");
  disk_bytes_(fixture.target, "Xalpha");
  text_bytes_(fixture.app->files[0].text, "XYalpha");
  assert(timui_borland_text_dirty(fixture.app->files[0].text) &&
         fixture.app->files[0].save_serial == 1);
  keys_(&fixture, "\033[23~");
  text_bytes_(fixture.app->files[0].text, "Xalpha");
  assert(!timui_borland_text_dirty(fixture.app->files[0].text));
  close_(&fixture);
}
static void acknowledgement_retry_(void) {
  SaveAsFixture fixture;
  SaveAsBefore before;
  TimuiInputStatus input;
  open_two_(&fixture, true, false);
  keys_(&fixture, "X");
  before = before_(&fixture);
  menu_(&fixture);
  prompt_(&fixture, fixture.target);
  fixture.fault.refuse_after_rename = true;
  assert(write(fixture.app->input_pipe[1], "\rY", 2) == 2);
  step_(&fixture);
  assert(fixture.fault.refused == 1 && fixture.fault.renames == 1);
  assert(fixture.app->modal && !fixture.app->failed);
  unchanged_(&fixture, &before);
  disk_bytes_(fixture.target, "Xalpha");
  assert(timui_input_status(fixture.app->ui, &input) == TIMUI_OK &&
         input.queued);
  /* A consumed successful write is retained. Fresh frames settle only its
   * model ACK, then route the queued Y exactly once. */
  keys_(&fixture, "");
  assert(!fixture.app->modal && fixture.fault.renames == 1 &&
         fixture.app->files[0].save_serial == before.serial + 1);
  assert(!strcmp(fixture.app->files[0].path, fixture.target));
  text_bytes_(fixture.app->files[0].text, "XYalpha");
  disk_bytes_(fixture.target, "Xalpha");
  assert(timui_borland_text_dirty(fixture.app->files[0].text));
  keys_(&fixture, "\033[23~");
  text_bytes_(fixture.app->files[0].text, "Xalpha");
  assert(!timui_borland_text_dirty(fixture.app->files[0].text));
  close_(&fixture);
}
int main(int argc, char **argv) {
  unsigned which;
  (void)borland_sample_run;
  if (argc == 2) {
    which = (unsigned)strtoul(argv[1], NULL, 10);
    assert(which < 16);
    if (which < 4)
      success_(which != 0, which == 2, which == 3);
    else if (which < 12)
      refusal_(which - 4);
    else if (which == 12)
      collision_();
    else if (which == 13)
      malformed_();
    else if (which == 14)
      retained_tail_();
    else
      acknowledgement_retry_();
  } else {
    for (which = 0; which < 4; ++which)
      success_(which != 0, which == 2, which == 3);
    for (which = 0; which < 8; ++which)
      refusal_(which);
    collision_();
    malformed_();
    retained_tail_();
    acknowledgement_retry_();
  }
  puts("sample Save As: exact bytes / shared titles / new Save target / Undo / "
       "cancel / empty / I/O / symlink / failed rename retry / stale / "
       "read-only / open-buffer collision / malformed path / retained tail "
       "/ consumed-write ACK retry PASS");
  return 0;
}
