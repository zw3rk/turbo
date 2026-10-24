/* Regression: an async Quick Fix applies only to the document it was requested
 * against (DEFECTS F01). This is the sample-driven F01 half of the upstream
 * tests/borland/regression/test_intelligence_apply.c binary; the shared-view
 * replacement half (F02) stayed with the library.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#define TIMUI_IMPLEMENTATION
#include "timui.h"
#define TIMUI_BORLAND_IMPLEMENTATION
#include "timui_borland.h"
#include "../../borland_sample.h"
#include "../sample_native_fixture.h"
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static int failures;
#define CHECK(c)                                                               \
  do {                                                                         \
    if (!(c)) {                                                                \
      fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c);                  \
      ++failures;                                                              \
    }                                                                          \
  } while (0)

static SampleApp *open_app_(char *path, const char *content,
                            TimuiAllocator *allocator, int *sink) {
  int fd = mkstemp(path);
  SampleApp *app;
  if (fd < 0)
    return NULL;
  if (write(fd, content, strlen(content)) != (ssize_t)strlen(content) ||
      close(fd) != 0) {
    close(fd);
    return NULL;
  }
  *sink = open("/dev/null", O_WRONLY);
  if (*sink < 0)
    return NULL;
  app = sample_native_open_(path, *sink, allocator);
  return app;
}

static void close_app_(SampleApp *app, int sink, const char *path) {
  sample_cleanup_(app);
  free(app);
  assert(close(sink) == 0);
  assert(unlink(path) == 0);
}

static bool bytes_(SampleApp *app, size_t index, const char *expected) {
  TimuiBorlandTextSnapshot snap;
  if (index >= app->file_count || !app->files[index].text ||
      timui_borland_text_snapshot(app->files[index].text, &snap) !=
          TIMUI_BORLAND_OK)
    return false;
  return snap.length == strlen(expected) &&
         !memcmp(snap.bytes.ptr, expected, snap.length);
}

/* Mirror the exact request identity sample_lsp_start_snap_ records for a
 * Quick Fix request started against files[index]. */
static bool arm_fix_(SampleApp *app, size_t index, uint64_t *out_revision) {
  TimuiBorlandTextSnapshot snap;
  if (index >= app->file_count || !app->files[index].text ||
      timui_borland_text_snapshot(app->files[index].text, &snap) !=
          TIMUI_BORLAND_OK)
    return false;
  app->lsp_fix = (SampleCompileTag){snap.document_id,
                                    snap.generation,
                                    snap.revision,
                                    snap.state_id,
                                    0,
                                    0,
                                    true};
  if (out_revision)
    *out_revision = snap.revision;
  return true;
}

/* Completed-job fixture: a real DONE lsp job whose output is the given FIX
 * response, consumed through the production poll handler. */
static void complete_fix_(SampleApp *app, const char *response) {
  app->lsp_job = TURBO_C_JOB_INIT;
  app->lsp_job.state = TURBO_C_JOB_DONE;
  app->lsp_job.output_len = strlen(response);
  memcpy(app->lsp_job.output, response, app->lsp_job.output_len + 1u);
  sample_lsp_poll_(app);
}

/* Open a second real document in its own window; the new window becomes the
 * active one, mirroring a user switch while the request is in flight. */
static bool open_second_document_(SampleApp *app, const char *path) {
  SampleModel model;
  SampleFile *file;
  TimuiRect rect;
  if (app->file_count != 1 || !sample_model_(app, &model) ||
      model.value.document_count != 1)
    return false;
  file = &app->files[1];
  file->id = sample_id_(app);
  file->generation = 1;
  (void)sample_copy_str_(file->path, sizeof file->path, path);
  sample_title_(file->path, file->title, sizeof file->title);
  if (!sample_load_(app, file->path, file->id, file->generation, &file->text))
    return false;
  app->file_count = 2;
  model.documents[model.value.document_count++] =
      (TimuiBorlandWorkbenchDocument){file->id, file->generation, file->text};
  rect = model.windows[model.value.workspace.window_count - 1u].rect;
  if (rect.w > 8 && rect.h > 5) {
    rect.x += 2;
    rect.y += 1;
    rect.w -= 4;
    rect.h -= 2;
  }
  if (!sample_add_view_(app, &model, file->text,
                        (TimuiBorlandSpan){file->title, strlen(file->title)}, 1,
                        rect))
    return false;
  if (model.value.workspace.epoch == UINT64_MAX)
    return false;
  ++model.value.workspace.epoch;
  return timui_borland_workbench_editor_replace(app->workbench, &model.value) ==
         TIMUI_BORLAND_OK;
}

/* F01 trigger: the request targets document one, the user switches to document
 * two while the request is in flight, then the completion lands. The offsets
 * must reach document one and never the now-active document two. */
static void fix_switched_document_case_(void) {
  char path1[] = "/tmp/turbo-intel-fix-doc1-XXXXXX";
  char path2[] = "/tmp/turbo-intel-fix-doc2-XXXXXX";
  TimuiAllocator allocator = timui_default_allocator();
  SampleModel model;
  SampleApp *app;
  uint64_t revision = 0;
  int sink = -1, fd2;
  app = open_app_(path1, "alpha", &allocator, &sink);
  CHECK(app != NULL);
  if (!app)
    return;
  fd2 = mkstemp(path2);
  CHECK(fd2 >= 0 && write(fd2, "beta", 4) == 4 && close(fd2) == 0);
  CHECK(open_second_document_(app, path2));
  CHECK(arm_fix_(app, 0, &revision));
  complete_fix_(app, "FIX:0:5:replace alpha\nXelta");
  CHECK(bytes_(app, 0, "Xelta")); /* Requested document one got the fix. */
  CHECK(bytes_(app, 1, "beta"));  /* Active document two is untouched. */
  CHECK(!app->lsp_fix.valid);
  CHECK(strstr(app->status, "LSP: replace alpha") != NULL);
  CHECK(!app->error[0]);
  /* The refreshed model still drives a real production frame. */
  CHECK(sample_native_keys_(app, ""));
  /* The shared views of document one published at the new revision. */
  CHECK(sample_model_(app, &model));
  CHECK(model.value.view_count == 3);
  CHECK(model.views[0].state.revision == revision + 1u);
  CHECK(model.views[1].state.revision == revision + 1u);
  CHECK(model.views[2].state.document_id == app->files[1].id);
  close_app_(app, sink, path1);
  (void)unlink(path2);
}

/* F01 trigger: the requested document's revision moves past the request before
 * completion. The response applies nothing and surfaces the dock error. */
static void fix_stale_revision_case_(void) {
  char path1[] = "/tmp/turbo-intel-fix-stale-XXXXXX";
  TimuiAllocator allocator = timui_default_allocator();
  TimuiBorlandTextSnapshot snap;
  SampleApp *app;
  int sink = -1;
  app = open_app_(path1, "alpha", &allocator, &sink);
  CHECK(app != NULL);
  if (!app)
    return;
  CHECK(arm_fix_(app, 0, NULL));
  CHECK(timui_borland_text_snapshot(app->files[0].text, &snap) ==
        TIMUI_BORLAND_OK);
  CHECK(borland_sample_text_replace_span(app->files[0].text, snap.revision, 0,
                                         0, "Z", 1) == TIMUI_BORLAND_OK);
  complete_fix_(app, "FIX:0:5:replace alpha\nXelta");
  CHECK(bytes_(app, 0, "Zalpha")); /* Only the manual edit; no fix applied. */
  CHECK(!app->lsp_fix.valid);
  CHECK(strstr(app->error, "quick fix target changed") != NULL);
  CHECK(strstr(app->messages_text, "quick fix target changed") != NULL);
  close_app_(app, sink, path1);
}

/* Correct sibling: completing while the requested document is still current
 * applies the fix normally. */
static void fix_same_document_case_(void) {
  char path1[] = "/tmp/turbo-intel-fix-same-XXXXXX";
  TimuiAllocator allocator = timui_default_allocator();
  SampleApp *app;
  int sink = -1;
  app = open_app_(path1, "alpha", &allocator, &sink);
  CHECK(app != NULL);
  if (!app)
    return;
  CHECK(arm_fix_(app, 0, NULL));
  complete_fix_(app, "FIX:0:5:replace alpha\nXelta");
  CHECK(bytes_(app, 0, "Xelta"));
  CHECK(!app->lsp_fix.valid);
  CHECK(strstr(app->status, "LSP: replace alpha") != NULL);
  CHECK(!app->error[0]);
  CHECK(sample_native_keys_(app, ""));
  close_app_(app, sink, path1);
}

int main(void) {
  (void)borland_sample_run;
  fix_switched_document_case_();
  fix_stale_revision_case_();
  fix_same_document_case_();
  return failures ? 1 : 0;
}
