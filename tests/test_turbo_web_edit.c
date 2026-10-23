/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#define _POSIX_C_SOURCE 200809L
#define _XOPEN_SOURCE 700
#define _DARWIN_C_SOURCE
#define TURBO_C_WEB_TESTING
#include "../../examples/turbo_c_web.c"
#include <assert.h>
#include <unistd.h>

static size_t file_text(SampleApp *app, char *out, size_t cap) {
  TimuiBorlandTextSnapshot snap;
  assert(app->file_count == 1u);
  assert(timui_borland_text_snapshot(app->files[0].text, &snap) ==
         TIMUI_BORLAND_OK);
  assert(snap.bytes.len < cap);
  memcpy(out, snap.bytes.ptr, snap.bytes.len);
  out[snap.bytes.len] = '\0';
  return snap.bytes.len;
}

static void put32(unsigned char *p, uint32_t n) {
  for (unsigned i = 0; i < 4; ++i)
    p[i] = (unsigned char)(n >> (8u * i));
}
static int edit(uintptr_t h, uint32_t id, uint32_t seq, uint32_t kind,
                const char *old, const char *next) {
  unsigned char packet[4096] = {0, 'T', 'C', 'E', 'D', 'I', 'T', 1};
  size_t a = strlen(old), b = strlen(next), n = 32 + a + b;
  assert(n <= sizeof packet);
  put32(packet + 8, id);
  put32(packet + 12, seq);
  put32(packet + 16, kind);
  put32(packet + 20, (uint32_t)a);
  put32(packet + 24, (uint32_t)b);
  memcpy(packet + 32, old, a);
  memcpy(packet + 32 + a, next, b);
  int result = turbo_c_input(h, packet, n);
  return result > 0 ? (assert(result == (int)n), 1) : result;
}
static void keys(uintptr_t h, const char *bytes) {
  assert(turbo_c_input(h, (const unsigned char *)bytes, strlen(bytes)) ==
         (int)strlen(bytes));
  for (int i = 0; i < 4; ++i)
    assert(turbo_c_frame(h) >= 0);
}
static void exact(uintptr_t h, const char *prefix, const char *suffix) {
  char value[4096];
  size_t n = file_text(turbo_c_web_session_(h)->app, value, sizeof value);
  assert(n == strlen(prefix) + strlen(suffix));
  assert(!memcmp(value, prefix, strlen(prefix)));
  assert(!strcmp(value + strlen(prefix), suffix));
}
static void pack_boundary(TurboCWebSession *s) {
  TimuiBorlandWorkbench *wb = s->app->workbench;
  TimuiBorlandTextSnapshot text;
  assert(timui_borland_text_snapshot(s->app->files[0].text, &text) ==
         TIMUI_BORLAND_OK);
  TimuiBorlandTextEdit e = {0, 0, {"x", 1}, 1};
  TimuiBorlandWorkbenchChange change = {text.document_id,
                                        text.generation,
                                        text.revision,
                                        TIMUI_BORLAND_WORKBENCH_EDITS,
                                        &e,
                                        1};
  TimuiBorlandWorkbenchBundleSpec spec = {0};
  TimuiBorlandWorkbenchProposal *proposal = NULL;
  spec.proposal_id = wb->issued + 1;
  spec.after = &wb->model.value;
  spec.changes = &change;
  spec.change_count = 1;
  assert(timui_borland_workbench_pack(wb, &spec, &proposal) ==
         TIMUI_BORLAND_INVALID_ARGUMENT);
  assert(!proposal);
  assert(borland_wb_pack_(wb, &spec, &proposal, true) == TIMUI_BORLAND_OK);
  timui_borland_workbench_proposal_release(&proposal);
  spec.proposal_id = wb->issued + 1;
  TimuiBorlandWorkbenchActionDraft action = {0};
  spec.actions = &action;
  spec.action_count = 1;
  assert(borland_wb_pack_(wb, &spec, &proposal, true) ==
         TIMUI_BORLAND_INVALID_ARGUMENT);
  spec.action_count = 0;
  change.kind = TIMUI_BORLAND_WORKBENCH_UNDO;
  assert(borland_wb_pack_(wb, &spec, &proposal, true) ==
         TIMUI_BORLAND_INVALID_ARGUMENT);
}
static void modes(void) {
  uintptr_t h = turbo_c_start(80, 22);
  char original[4096];
  assert(h && turbo_c_frame(h) >= 0);
  SampleApp *app = turbo_c_web_session_(h)->app;
  file_text(app, original, sizeof original);
  SampleModel model;
  assert(sample_model_(app, &model));
  model.views[0].state.anchor = 0;
  model.views[0].state.cursor = 3;
  model.views[0].state.overwrite = true;
  assert(timui_borland_workbench_editor_replace(app->workbench, &model.value) ==
         TIMUI_BORLAND_OK);
  assert(edit(h, 1, 1, 1, "", "ㄱ") == 1);
  exact(h, "ㄱ", original + 3);
  assert(edit(h, 1, 2, 2, "ㄱ", "가") == 1);
  exact(h, "가", original + 3);
  /* Replacement never consumes the following source. Genuine subsequent
   * insertions still obey the editor's overwrite mode. */
  assert(edit(h, 1, 3, 1, "가", "가나") == 1);
  assert(edit(h, 1, 4, 1, "가나", "가나1") == 1);
  exact(h, "가나1", original + 5);
  /* The focused-view report carries the live editor state the run pins. */
  TimuiBorlandEditStatus owner_status;
  TimuiBorlandWorkbenchModel owner_model = {0};
  TurboCWebEditOwner owner;
  assert(timui_borland_workbench_edit_status(app->workbench, &owner_status) ==
         TIMUI_BORLAND_OK);
  assert(timui_borland_workbench_snapshot(app->workbench, &owner_model) ==
         TIMUI_BORLAND_OK);
  assert(web_edit_owner_(app, &owner_status, &owner_model, &owner));
  assert(owner_status.owner.writable && owner_status.owner.view.overwrite);
  keys(h, "\032");
  exact(h, "", original);
  keys(h, "\031");
  exact(h, "가나1", original + 5);
  assert(sample_model_(app, &model));
  model.views[0].options.read_only = true;
  assert(timui_borland_workbench_editor_replace(app->workbench, &model.value) ==
         TIMUI_BORLAND_OK);
  assert(edit(h, 2, 1, 1, "", "x") < 0);
  exact(h, "가나1", original + 5);
  turbo_c_stop(h);
}
static void owners(void) {
  uintptr_t h = turbo_c_start(80, 22);
  char original[4096];
  assert(h && turbo_c_frame(h) >= 0);
  SampleApp *app = turbo_c_web_session_(h)->app;
  file_text(app, original, sizeof original);
  keys(h, "\033[13~"); /* F3: real Open prompt. */
  assert(app->modal && app->path_document);
  assert(edit(h, 1, 1, 1, "", "ㄱ") == 1);
  assert(edit(h, 1, 2, 2, "ㄱ", "가") == 1);
  TimuiBorlandTextSnapshot prompt;
  assert(timui_borland_text_snapshot(app->path_document, &prompt) ==
         TIMUI_BORLAND_OK);
  assert(prompt.bytes.len == strlen("가") &&
         !memcmp(prompt.bytes.ptr, "가", prompt.bytes.len));
  exact(h, "", original);
  keys(h, "\033[27u");
  keys(h, "\033a"); /* Real Ask Ed route. */
  assert(app->dock_right && app->ed.input_focused);
  assert(edit(h, 2, 1, 1, "", "ㄱ") == 1);
  assert(edit(h, 2, 2, 2, "ㄱ", "가") == 1);
  assert(!strcmp(app->ed.input, "가"));
  assert(edit(h, 2, 3, 1, "가", "가\n") < 0);
  assert(!strcmp(app->ed.input, "가"));
  exact(h, "", original);
  /* Capacity refusal leaves the full standalone buffer/cursor untouched. */
  memset(app->ed.input, 'x', sizeof app->ed.input - 1u);
  app->ed.input_len = app->ed.input_cursor = sizeof app->ed.input - 1u;
  app->ed.input[app->ed.input_len] = '\0';
  assert(edit(h, 3, 1, 1, "", "가") < 0);
  assert(app->ed.input_len == sizeof app->ed.input - 1u &&
         app->ed.input_cursor == app->ed.input_len);
  for (size_t i = 0; i < app->ed.input_len; ++i)
    assert(app->ed.input[i] == 'x');
  turbo_c_stop(h);
}
static TimuiAllocator allocation_base;
static int allocation_index, allocation_fail;
static void *fail_alloc(void *userdata, size_t size) {
  return allocation_index++ == allocation_fail
             ? NULL
             : allocation_base.alloc(userdata, size);
}
static void allocation_refusals(void) {
  uintptr_t h = turbo_c_start(80, 22);
  char original[4096];
  assert(h && turbo_c_frame(h) >= 0);
  TurboCWebSession *session = turbo_c_web_session_(h);
  SampleApp *app = session->app;
  file_text(app, original, sizeof original);
  assert(edit(h, 1, 1, 1, "", "ㄱ") == 1);
  allocation_base = app->workbench->context.allocator;
  TimuiAllocator text_base = app->files[0].text->context.allocator;
  bool completed = false;
  for (int i = 0; i < 256; ++i) {
    allocation_index = 0;
    allocation_fail = i;
    app->workbench->context.allocator.alloc = fail_alloc;
    app->files[0].text->context.allocator.alloc = fail_alloc;
    int result = edit(h, 1, 2, 2, "ㄱ", "가");
    app->workbench->context.allocator = allocation_base;
    app->files[0].text->context.allocator = text_base;
    if (result == 1) {
      assert(i >= 8);
      printf("native edit: %d allocation refusal points preserved state\n", i);
      completed = true;
      break;
    }
    assert(result < 0 && session->doc_edit.active &&
           session->doc_edit.sequence == 1);
    exact(h, "ㄱ", original);
    TimuiBorlandEditStatus owner_status;
    TimuiBorlandWorkbenchModel owner_model = {0};
    TurboCWebEditOwner owner;
    assert(timui_borland_workbench_edit_status(app->workbench,
                                               &owner_status) ==
           TIMUI_BORLAND_OK);
    assert(timui_borland_workbench_snapshot(app->workbench, &owner_model) ==
           TIMUI_BORLAND_OK);
    assert(web_edit_owner_(app, &owner_status, &owner_model, &owner));
    assert(owner_status.owner.view.cursor == strlen("ㄱ"));
  }
  assert(completed);
  exact(h, "가", original);
  keys(h, "\032");
  exact(h, "", original);
  keys(h, "\031");
  exact(h, "가", original);
  turbo_c_stop(h);
}
static void ineligible_owners(void) {
  uintptr_t h = turbo_c_start(80, 22);
  char original[4096], report[80];
  assert(h && turbo_c_frame(h) >= 0);
  TurboCWebSession *session = turbo_c_web_session_(h);
  SampleApp *app = session->app;
  file_text(app, original, sizeof original);
  SampleModel model;
  TimuiBorlandFrameSpec spec = {0};
  TimuiBorlandFrameLayout layout;
  assert(sample_model_(app, &model));
  spec.bounds = model.windows[0].rect;
  spec.flags = model.views[0].frame_flags | TIMUI_BORLAND_FRAME_ACTIVE;
  spec.title = model.views[0].title;
  assert(timui_borland_frame_layout(&app->context, &app->style, &spec,
                                    &layout) == TIMUI_BORLAND_OK);
  int x = layout.content.x + 5, y = layout.content.y;
  int n = snprintf(report, sizeof report, "\033[<0;%d;%dM", x + 1, y + 1);
  assert(n > 0 && (size_t)n < sizeof report);
  keys(h, report);
  assert(app->workbench->model.value.workspace.capture.kind !=
         TIMUI_BORLAND_GESTURE_NONE);
  /* This packet would stand ahead of the matching release in the JS FIFO. */
  assert(edit(h, 1, 1, 1, "", "ㄱ") < 0);
  exact(h, "", original);
  assert(!session->doc_edit.active && session->doc_edit.run_id == 0);
  n = snprintf(report, sizeof report, "\033[<0;%d;%dm", x + 1, y + 1);
  assert(n > 0 && (size_t)n < sizeof report);
  keys(h, report);
  assert(app->workbench->model.value.workspace.capture.kind ==
         TIMUI_BORLAND_GESTURE_NONE);
  assert(edit(h, 1, 1, 1, "", "ㄱ") == 1);

  assert(sample_model_(app, &model));
  model.value.workspace.barrier = (TimuiBorlandBarrierState){
      91, 92, model.value.workspace.epoch, TIMUI_BORLAND_BARRIER_UNRESOLVED};
  assert(timui_borland_workbench_editor_replace(app->workbench, &model.value) ==
         TIMUI_BORLAND_OK);
  file_text(app, original, sizeof original);
  assert(turbo_c_input(h, (const unsigned char *)"\033[27u", 5) == 5);
  assert(session->ring_used > 0);
  assert(edit(h, 2, 1, 1, "", "x") < 0);
  exact(h, "", original);
  assert(!session->doc_edit.active && session->doc_edit.run_id == 1 &&
         session->doc_edit.sequence == 1);
  assert(sample_model_(app, &model));
  model.value.workspace.barrier = (TimuiBorlandBarrierState){0};
  assert(timui_borland_workbench_editor_replace(app->workbench, &model.value) ==
         TIMUI_BORLAND_OK);
  for (int i = 0; i < 4; ++i)
    assert(turbo_c_frame(h) >= 0);
  app->ed.paste_active = true;
  assert(edit(h, 2, 1, 1, "", "x") < 0);
  exact(h, "", original);
  app->ed.paste_active = false;
  assert(edit(h, 2, 1, 1, "", "x") == 1);
  turbo_c_stop(h);
}
static void sequence(void) {
  uintptr_t h = turbo_c_start(80, 22);
  char original[4096];
  assert(h && turbo_c_frame(h) >= 0);
  TurboCWebSession *s = turbo_c_web_session_(h);
  file_text(s->app, original, sizeof original);
  pack_boundary(s);
  const void *published = turbo_c_snapshot(h);
  uint32_t descriptor[16], cells[80u * 22u * 6u];
  memcpy(descriptor, published, sizeof descriptor);
  memcpy(cells, s->published.cells, sizeof cells);
  assert(edit(h, 1, 1, 1, "", "ㄱ") == 1);
  assert(turbo_c_snapshot(h) == published);
  assert(!memcmp(descriptor, published, sizeof descriptor));
  assert(!memcmp(cells, s->published.cells, sizeof cells));
  exact(h, "ㄱ", original);
  assert(edit(h, 1, 2, 2, "ㄱ", "가") == 1);
  assert(edit(h, 1, 3, 2, "가", "간") == 1);
  assert(edit(h, 1, 4, 2, "간", "가") == 1);
  assert(edit(h, 1, 5, 1, "가", "가나") == 1);
  uint64_t before_noop = s->doc_edit.owner.view.revision;
  assert(edit(h, 1, 6, 2, "가나", "가나") == 1);
  assert(s->doc_edit.owner.view.revision == before_noop);
  assert(edit(h, 1, 7, 1, "가나", "가나1") == 1);
  exact(h, "가나1", original);
  assert(turbo_c_frame(h) >= 0);
  assert(edit(h, 1, 8, 2, "wrong", "x") < 0);
  assert(edit(h, 2, 1, 2, "", "x") < 0);
  assert(edit(h, 2, 1, 1, "", "\033") < 0);
  assert(edit(h, 2, 1, 1, "", "\xc0\xaf") < 0);
  assert(edit(h, 2, 1, 1, "", "\xc2\x85") < 0);
  exact(h, "가나1", original);
  s->app->retry = true;
  assert(edit(h, 1, 8, 2, "가나1", "가나") == 0);
  s->app->retry = false;
  assert(edit(h, 1, 8, 2, "가나1", "가나") == 1);
  exact(h, "가나", original);
  assert(edit(h, 1, 9, 2, "가나", "") == 1);
  exact(h, "", original);
  assert(edit(h, 1, 10, 1, "", "가") == 1);
  keys(h, "X");
  assert(edit(h, 1, 11, 2, "가", "나") < 0);
  exact(h, "가X", original);
  assert(turbo_c_input(h, (const unsigned char *)"Y", 1) == 1);
  assert(edit(h, 2, 1, 1, "", "나") == 0);
  exact(h, "가X", original);
  for (int i = 0; i < 4; ++i)
    assert(turbo_c_frame(h) >= 0);
  assert(edit(h, 2, 1, 1, "", "나") == 1);
  exact(h, "가XY나", original);
  turbo_c_stop(h);
}
int main(void) {
  char cwd[4096], dir[] = "/tmp/turbo-web-edit-XXXXXX";
  assert(getcwd(cwd, sizeof cwd) && mkdtemp(dir) && chdir(dir) == 0);
  sequence();
  modes();
  owners();
  allocation_refusals();
  ineligible_owners();
  assert(remove("new.c") == 0);
  assert(remove(turbo_c_web_seed_marker_) == 0);
  assert(chdir(cwd) == 0 && rmdir(dir) == 0);
  return 0;
}
