/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#define _POSIX_C_SOURCE 200809L
#define _XOPEN_SOURCE 700
#define _DARWIN_C_SOURCE
#define TURBO_C_WEB_TESTING
#include <stdlib.h>

static int web_alloc_calls;
static int web_alloc_frees;
static int web_fail_call = -1;

static int web_should_fail_(void) {
  int call = web_alloc_calls++;
  return call == web_fail_call;
}

static void *web_test_calloc_(size_t count, size_t size) {
  return web_should_fail_() ? NULL : calloc(count, size);
}

static void *web_test_malloc_(size_t size) {
  return web_should_fail_() ? NULL : malloc(size);
}

static void web_test_free_(void *ptr) {
  if (ptr)
    ++web_alloc_frees;
  free(ptr);
}

#define TURBO_C_WEB_CALLOC web_test_calloc_
#define TURBO_C_WEB_MALLOC web_test_malloc_
#define TURBO_C_WEB_FREE web_test_free_
#include "../turbo_c_web.c"

#include <assert.h>
#include <sys/stat.h>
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

static void check_literal_unicode(void) {
  static const unsigned char committed[] =
      "\xc3\xa9\xcf\x80\xc3\xa5\xc3\xa7\xc3\xb1"; /* éπåçñ */
  static const unsigned char menu[] = "\033f";
  /* Escape closes the dropdown, then its still-active menu bar. */
  static const unsigned char escape[] = "\033[27u\033[27u";
  static const unsigned char nul[] = {0};
  uintptr_t handle = turbo_c_start(80, 22);
  TurboCWebSession *session;
  char before[256], after[256];
  size_t length;
  assert(handle);
  session = turbo_c_web_session_(handle);
  assert(turbo_c_frame(handle) == 0);
  length = file_text(session->app, before, sizeof before);
  assert(turbo_c_input(handle, committed, sizeof committed - 1u) ==
         (int)(sizeof committed - 1u));
  for (int i = 0; i < 4; ++i)
    assert(turbo_c_frame(handle) >= 0);
  assert(file_text(session->app, after, sizeof after) ==
         length + sizeof committed - 1u);
  assert(memcmp(after, committed, sizeof committed - 1u) == 0);
  assert(memcmp(after + sizeof committed - 1u, before, length) == 0);
  assert(!session->app->workbench->frontend.menu.open && !session->app->modal &&
         !session->app->dock_right);
  assert(strstr(turbo_c_probe(handle), "\"debt\":false"));

  /* Literal text policy does not suppress explicit Alt commands or turn
   * control bytes into text. Both travel through the production parser. */
  assert(turbo_c_input(handle, menu, sizeof menu - 1u) ==
         (int)(sizeof menu - 1u));
  for (int i = 0; i < 4; ++i)
    assert(turbo_c_frame(handle) >= 0);
  assert(session->app->workbench->frontend.menu.open);
  assert(turbo_c_input(handle, escape, sizeof escape - 1u) ==
         (int)(sizeof escape - 1u));
  assert(turbo_c_input(handle, nul, sizeof nul) == (int)sizeof nul);
  for (int i = 0; i < 4; ++i)
    assert(turbo_c_frame(handle) >= 0);
  assert(!session->app->workbench->frontend.menu.open);
  assert(file_text(session->app, before, sizeof before) ==
         length + sizeof committed - 1u);
  assert(memcmp(before, after, length + sizeof committed - 1u) == 0);
  assert(strstr(turbo_c_probe(handle), "\"debt\":false"));
  turbo_c_stop(handle);
}

static void start_and_check(const char *expected, size_t expected_len) {
  uintptr_t handle = turbo_c_start(80, 22);
  TurboCWebSession *session;
  char text[256];
  assert(handle != 0);
  session = turbo_c_web_session_(handle);
  assert(session->app->args.compile_timeout_ms == 30000u);
  assert(session->app->args.frames == 0u && !session->app->args.demo);
  assert(session->app->profile == &sample_profile_turbo_c_);
  assert(session->app->args.path == sample_profile_turbo_c_.default_filename);
  assert(session->app->tty_session && session->app->run_supported);
  assert(session->app->input_pipe[0] == -1 &&
         session->app->input_pipe[1] == -1);
  assert(session->app->job.state == TURBO_C_JOB_IDLE &&
         session->app->job.pipe_fd == -1);
  assert(session->app->ed.job.state == TURBO_C_JOB_IDLE &&
         session->app->ed.job.pipe_fd == -1);
  assert(session->app->lsp_job.state == TURBO_C_JOB_IDLE &&
         session->app->lsp_job.pipe_fd == -1);
  assert(session->app->dbg.job.state == TURBO_C_JOB_IDLE &&
         session->app->dbg.job.pipe_fd == -1);
  assert(session->app->run.job.state == TURBO_C_JOB_IDLE &&
         session->app->run.job.pipe_fd == -1);
  assert(session->app->context_initialized &&
         session->app->scratch_initialized &&
         session->app->scratch.capacity == 128u * 1024u);
  assert(turbo_c_frame(handle) == 0);
  {
    TimuiBorlandWorkbench *workbench = session->app->workbench;
    const char *probe;
    const char *document_prefix = expected_len == 0u ? "\"document\":\"\""
                                  : expected[0] == '#'
                                      ? "\"document\":\"#include <stdio.h>"
                                      : "\"document\":\"int main(void)";
    probe = turbo_c_probe(handle);
    assert(probe != NULL && strlen(probe) < session->probe_capacity);
    assert(strstr(probe, document_prefix) != NULL);
    assert(strstr(probe, "\"compile\":\"idle\"") != NULL);
    assert(strstr(probe, "\"run_phase\":0") != NULL);
    assert(strstr(probe, "\"workbench_ok\":true") != NULL);
    assert(strstr(probe, "\"capture_kind\":0") != NULL);
    assert(strstr(probe, "\"capture_active\":false") != NULL);
    assert(strstr(probe, "\"debt\":false") != NULL);
    session->app->workbench = NULL;
    probe = turbo_c_probe(handle);
    assert(strstr(probe, "\"capture_kind\":-1") != NULL);
    assert(strstr(probe, "\"capture_active\":true") != NULL);
    assert(strstr(probe, "\"workbench_ok\":false") != NULL);
    assert(strstr(probe, "\"debt\":true") != NULL);
    session->app->workbench = workbench;
  }
  assert(file_text(session->app, text, sizeof text) == expected_len);
  assert(memcmp(text, expected, expected_len) == 0);
  turbo_c_stop(handle);
}

static int fail_write_(TimuiTransport *transport, const void *src, size_t len) {
  (void)transport;
  (void)src;
  (void)len;
  return 0;
}

static void check_resize(void) {
  uintptr_t handle = turbo_c_start(80, 22);
  TurboCWebSession *session = turbo_c_web_session_(handle);
  SampleModel model;
  TimuiRect restore;
  static const int sizes[][2] = {{240, 100}, {80, 22}, {400, 140}};
  assert(handle);
  assert(turbo_c_frame(handle) == 0);
  for (size_t i = 0; i < sizeof sizes / sizeof sizes[0]; ++i) {
    assert(turbo_c_resize(handle, sizes[i][0], sizes[i][1]) == 0);
    assert(turbo_c_frame(handle) == 0);
    assert(turbo_c_frame(handle) ==
           0); /* Exercise both resized snapshot blocks. */
    assert(sample_model_(session->app, &model));
    assert(model.windows[0].maximized);
    assert(sample_rect_eq_(model.windows[0].rect,
                           session->app->dock_layout.center));
  }
  /* A deliberate restore remains a normal window on later growth. */
  restore = (TimuiRect){25, 3, 35, 12};
  model.windows[0].maximized = false;
  model.windows[0].rect = model.windows[0].restore_rect = restore;
  ++model.value.workspace.epoch;
  assert(timui_borland_workbench_editor_replace(
             session->app->workbench, &model.value) == TIMUI_BORLAND_OK);
  assert(turbo_c_resize(handle, 160, 60) == 0);
  assert(turbo_c_frame(handle) == 0);
  assert(sample_model_(session->app, &model));
  assert(!model.windows[0].maximized);
  assert(sample_rect_eq_(model.windows[0].rect, restore));
  turbo_c_stop(handle);
}

static void *fail_ui_alloc_(void *userdata, size_t size) {
  (void)userdata;
  (void)size;
  return NULL;
}

static void check_resize_refusal(void) {
  uintptr_t handle = turbo_c_start(80, 22);
  TurboCWebSession *session = turbo_c_web_session_(handle);
  uint32_t descriptor[16], *cells;
  size_t bytes;
  assert(handle && turbo_c_frame(handle) == 0);
  bytes =
      session->published.cell_count * TURBO_C_WEB_CELL_WORDS * sizeof(uint32_t);
  cells = malloc(bytes);
  assert(cells);
  memcpy(descriptor, turbo_c_snapshot(handle), sizeof descriptor);
  memcpy(cells, session->published.cells, bytes);
  for (int failure = 0; failure < 3; ++failure) {
    TimuiAllocator saved = session->app->ui->alloc;
    int freed = web_alloc_frees;
    if (failure < 2)
      web_fail_call = web_alloc_calls + failure;
    else
      session->app->ui->alloc.alloc = fail_ui_alloc_;
    assert(turbo_c_resize(handle, 240, 100) < 0);
    web_fail_call = -1;
    session->app->ui->alloc = saved;
    assert(session->cols == 80 && session->rows == 22);
    assert(session->app->ui->w == 80 && session->app->ui->h == 22);
    assert(turbo_c_snapshot(handle));
    assert(memcmp(descriptor, turbo_c_snapshot(handle), sizeof descriptor) ==
           0);
    assert(memcmp(cells, session->published.cells, bytes) == 0);
    assert(web_alloc_frees - freed == (failure == 2 ? 2 : failure));
  }
  assert(turbo_c_resize(handle, 4097, 22) < 0);
  assert(turbo_c_resize(handle, 4096, 65) < 0); /* Aggregate cell budget. */
  assert(memcmp(descriptor, turbo_c_snapshot(handle), sizeof descriptor) == 0);
  assert(turbo_c_resize(handle, 240, 100) == 0);
  assert(!turbo_c_snapshot(handle));
  assert(turbo_c_frame(handle) == 0 && turbo_c_frame(handle) == 0);
  assert(turbo_c_snapshot(handle)[2] == 240u &&
         turbo_c_snapshot(handle)[3] == 100u);
  free(cells);
  turbo_c_stop(handle);
  handle = turbo_c_start(240, 100);
  assert(handle && turbo_c_frame(handle) == 0);
  turbo_c_stop(handle);
  assert(!turbo_c_start(4096, 65));
}

static void check_links(void) {
  static const char uri[] = "https://www.apache.org/licenses/LICENSE-2.0";
  uintptr_t handle = turbo_c_start(80, 22);
  TurboCWebSession *session = turbo_c_web_session_(handle);
  TimuiCellBuffer buffer = {0};
  TimuiAllocator allocator = timui_default_allocator();
  TimuiStyle style = {0x0000aau, 0xaaaaaau, TIMUI_ATTR_UNDERLINE};
  const uint32_t *links;
  uint32_t generation, id;
  assert(handle);
  assert(timui_cells_init(&buffer, 6, 2, &allocator) == TIMUI_OK);
  id = timui_hyperlink_set(&buffer, uri);
  assert(id);
  timui_draw_text_linked(&buffer, 3, 0, (TimuiStr){"APL", 3}, style, id);
  timui_draw_text_linked(&buffer, 0, 1, (TimuiStr){"2", 1}, style, id);
  assert(turbo_c_web_snapshot_test_pack(handle, &buffer, 0, 0, 0));
  assert(session->published.link_count == 2u);
  assert(turbo_c_snapshot(handle)[15] == 2u);
  links = session->published.links;
  assert(links[0] == 0u && links[1] == 3u && links[2] == 3u);
  assert(links[5] == 1u && links[6] == 0u && links[7] == 1u);
  assert(links[4] == sizeof uri - 1u && links[9] == sizeof uri - 1u);
  assert(memcmp(session->published.arena + links[3], uri, sizeof uri - 1u) ==
         0);
  /* Targets are owned after the cell buffer is changed or destroyed. */
  memset(buffer.links[0].uri, 'x', sizeof uri - 1u);
  assert(memcmp(session->published.arena + links[3], uri, sizeof uri - 1u) ==
         0);
  generation = turbo_c_snapshot(handle)[1];
  buffer.cells[3].hyperlink_id = id + 1u;
  assert(!turbo_c_web_snapshot_test_pack(handle, &buffer, 0, 0, 0));
  assert(turbo_c_snapshot(handle)[1] == generation);
  buffer.cells[3].hyperlink_id = id;
  session->staging.arena_capacity = 0;
  assert(!turbo_c_web_snapshot_test_pack(handle, &buffer, 0, 0, 0));
  assert(turbo_c_snapshot(handle)[1] == generation);
  timui_cells_destroy(&buffer);
  assert(memcmp(session->published.arena + links[3], uri, sizeof uri - 1u) ==
         0);
  turbo_c_stop(handle);
}

static void check_snapshot(void) {
  static const char combining[] = "e\xCC\x81";
  static const char zwj[] = "\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x92\xBB";
  static const char wide[] = "\xE7\x95\x8C";
  uintptr_t handle = turbo_c_start(80, 22);
  TurboCWebSession *session;
  const uint32_t *descriptor, *cells;
  const char *arena;
  size_t cell_count, arena_len, i;
  TimuiCellBuffer buffer = {0};
  TimuiAllocator allocator = timui_default_allocator();
  TimuiStyle style = {0xffff55u, 0x0000aau, TIMUI_ATTR_BOLD};
  TimuiCell scalar = {0};
  unsigned char *payload;
  int frame_result;
  assert(handle != 0);
  session = turbo_c_web_session_(handle);
  assert(turbo_c_snapshot(handle) == NULL);
  assert(turbo_c_frame(handle) == 0);
  descriptor = turbo_c_snapshot(handle);
  assert(descriptor != NULL);
  assert(descriptor[0] == 1u && descriptor[1] == 1u);
  assert(descriptor[2] == 80u && descriptor[3] == 22u);
  assert(descriptor[4] == 0u && descriptor[5] == 24u);
  assert(descriptor[6] == 80u * 22u && descriptor[7] == 0u);
  assert(descriptor[8] == 0u && descriptor[11] == 1u);
  assert(descriptor[12] == 0xffff55u && descriptor[13] == 0x0000aau);
  assert(descriptor[14] == 0u && descriptor[15] == 0u);
  assert(turbo_c_resize(handle, 79, 22) < 0);
  assert(turbo_c_snapshot(handle)[1] == 1u);
  assert(turbo_c_resize(handle, 81, 23) == 0);
  assert(turbo_c_resize(handle, 81, 23) == 0);
  assert(turbo_c_snapshot(handle) == NULL);
  assert(turbo_c_frame(handle) == 0);
  descriptor = turbo_c_snapshot(handle);
  assert(descriptor && descriptor[1] == 2u && descriptor[2] == 81u &&
         descriptor[3] == 23u);

  assert(timui_cells_init(&buffer, 6, 1, &allocator) == TIMUI_OK);
  scalar.codepoint = 'A';
  scalar.fg = TIMUI_COLOR_DEFAULT;
  scalar.bg = TIMUI_COLOR_DEFAULT;
  scalar.width = 1u;
  scalar.attrs = TIMUI_ATTR_BOLD;
  assert(timui_cells_put(&buffer, 0, 0, &scalar));
  assert(timui_cells_put_grapheme(&buffer, 1, 0, (TimuiStr){wide, 3u}, style) ==
         TIMUI_OK);
  assert(timui_cells_put_grapheme(&buffer, 3, 0,
                                  (TimuiStr){combining, sizeof combining - 1u},
                                  style) == TIMUI_OK);
  assert(timui_cells_put_grapheme(&buffer, 4, 0,
                                  (TimuiStr){zwj, sizeof zwj - 1u},
                                  style) == TIMUI_OK);
  assert(turbo_c_web_snapshot_test_pack(handle, &buffer, -2, 4, 0));
  descriptor = turbo_c_snapshot(handle);
  assert(descriptor && descriptor[1] == 3u && descriptor[2] == 6u &&
         descriptor[3] == 1u && (int32_t)descriptor[9] == -2 &&
         descriptor[10] == 4u && descriptor[11] == 0u);
  cells = turbo_c_web_snapshot_cells(handle, &cell_count);
  arena = turbo_c_web_snapshot_arena(handle, &arena_len);
  assert(cells && cell_count == 6u && arena &&
         arena_len == 3u + sizeof zwj - 1u);
  assert(cells[0] == 'A' && cells[1] == TIMUI_COLOR_DEFAULT &&
         cells[2] == TIMUI_COLOR_DEFAULT && ((cells[3] >> 16) & 0xffu) == 1u);
  assert(cells[6] == 0x754cu && ((cells[9] >> 16) & 0xffu) == 2u);
  assert(cells[12] == 0u && (cells[15] & (1u << 24)) != 0u);
  assert(cells[18] == (uint32_t)'e' && cells[22] == 0u && cells[23] == 3u);
  assert(memcmp(arena, combining, sizeof combining - 1u) == 0);
  assert(cells[24] == 0x1f469u && cells[28] == 3u &&
         cells[29] == sizeof zwj - 1u);
  assert(memcmp(arena + cells[28], zwj, sizeof zwj - 1u) == 0);

  descriptor = turbo_c_snapshot(handle);
  assert(descriptor != NULL);
  session->app->ui->transport.write = fail_write_;
  timui_request_redraw(session->app->ui);
  frame_result = turbo_c_frame(handle);
  assert(frame_result != 0);
  descriptor = turbo_c_snapshot(handle);
  assert(descriptor != NULL && descriptor[1] == 3u);
  for (i = 0; i < 2u; ++i)
    assert(session->published.descriptor[i] == descriptor[i]);
  timui_cells_destroy(&buffer);

  payload = (unsigned char *)malloc(TURBO_C_WEB_RING_BYTES + 1u);
  assert(payload != NULL);
  memset(payload, 'x', TURBO_C_WEB_RING_BYTES + 1u);
  assert(turbo_c_input(handle, payload, TURBO_C_WEB_RING_BYTES) ==
         TURBO_C_WEB_RING_BYTES);
  assert(turbo_c_input(handle, payload, 1u) == 0);
  assert(turbo_c_input(handle, payload, TURBO_C_WEB_RING_BYTES + 1u) < 0);
  assert(session->ring_used == TURBO_C_WEB_RING_BYTES);
  free(payload);
  turbo_c_stop(handle);
}

/* Branded edition start (§1): TurboKarda resolves its profile, seeds
 * new.karda with the vesting template, and carries the --unchecked flag;
 * "cobol" is refused exactly like --lang cobol. Caller runs this on a
 * fresh workspace (no seed marker), mirroring a first visit. */
static void check_branded(void) {
  uintptr_t handle;
  TurboCWebSession *session;
  char text[2048];
  FILE *file;
  assert(turbo_c_start_ex(80, 22, "cobol", 0u) == 0);
  assert(turbo_c_get_check_mode((uintptr_t)0) == -1);
  handle = turbo_c_start_ex(80, 22, "TurboKarda", 1u);
  assert(handle != 0);
  session = turbo_c_web_session_(handle);
  assert(session->app->profile == &sample_profile_karda_);
  assert(session->app->lang_override == &sample_language_karda_);
  assert(session->app->args.path == sample_profile_karda_.default_filename);
  assert(session->app->check_mode == SAMPLE_CHECK_UNCHECKED);
  assert(turbo_c_get_check_mode(handle) == 1);
  assert(turbo_c_frame(handle) == 0);
  assert(file_text(session->app, text, sizeof text) > 0u);
  assert(strstr(text, "PlutusV3") != NULL);
  assert(strstr(text, "validator") != NULL);
  file = fopen("new.karda", "rb");
  assert(file != NULL);
  assert(fclose(file) == 0);
  turbo_c_set_metrics(handle, 1208ul, 20300000.0, 73049.0, 1);
  assert(session->app->metrics.valid && session->app->metrics.estimate);
  assert(session->app->metrics.flat_bytes == 1208ul);
  assert(session->app->metrics.cpu == 20300000ull);
  assert(session->app->metrics.mem == 73049ull);
  turbo_c_stop(handle);
}

/* TurboUplC/TurboCardaQL/TurboSPADA/TurboForthano/TurboLamAda/
 * TurboLinAda/TurboAdaTalk branded starts: profile + override resolve,
 * the branded default file seeds with the authentic vesting template.
 * Caller supplies a fresh workspace (seed marker removed). */
static void check_branded_extra(const char *lang_name,
                                const SampleWorkbenchProfile *profile,
                                const SampleLanguageProfile *language,
                                const char *filename, const char *needle1,
                                const char *needle2) {
  uintptr_t handle = turbo_c_start_ex(80, 22, lang_name, 1u);
  TurboCWebSession *session;
  char text[4096];
  FILE *file;
  assert(handle != 0);
  session = turbo_c_web_session_(handle);
  assert(session->app->profile == profile);
  assert(session->app->lang_override == language);
  assert(session->app->args.path == profile->default_filename);
  assert(session->app->check_mode == SAMPLE_CHECK_UNCHECKED);
  assert(turbo_c_frame(handle) == 0);
  assert(file_text(session->app, text, sizeof text) > 0u);
  assert(strstr(text, needle1) != NULL);
  assert(strstr(text, needle2) != NULL);
  file = fopen(filename, "rb");
  assert(file != NULL);
  assert(fclose(file) == 0);
  turbo_c_stop(handle);
}

int main(void) {
  char old_cwd[4096];
  char temp_dir[] = "/tmp/turbo-c-web-session-XXXXXX";
  FILE *file;
  static const char hello[] = "#include <stdio.h>\n\n"
                              "int main(void) {\n"
                              "    puts(\"Hello, world!\");\n"
                              "    return 0;\n"
                              "}\n";
  static const char edited[] = "int main(void) { return 7; }\n";
  int fail_at;
  for (fail_at = 0; fail_at < 8; ++fail_at) {
    web_alloc_calls = 0;
    web_alloc_frees = 0;
    web_fail_call = fail_at;
    assert(turbo_c_start(80, 22) == 0);
    assert(web_alloc_calls == fail_at + 1);
    assert(web_alloc_frees == fail_at);
  }
  web_alloc_calls = 0;
  web_alloc_frees = 0;
  web_fail_call = -1;
  assert(getcwd(old_cwd, sizeof old_cwd) != NULL);
  assert(mkdtemp(temp_dir) != NULL);
  assert(chdir(temp_dir) == 0);
  check_snapshot();
  check_links();
  check_resize();
  check_resize_refusal();
  check_literal_unicode();
  start_and_check(hello, sizeof hello - 1u);

  file = fopen("new.c", "wb");
  assert(file != NULL);
  assert(fwrite(edited, 1u, sizeof edited - 1u, file) == sizeof edited - 1u);
  assert(fclose(file) == 0);
  start_and_check(edited, sizeof edited - 1u);

  assert(remove("new.c") == 0);
  start_and_check("", 0u);
  file = fopen("new.c", "rb");
  assert(file == NULL && errno == ENOENT);
  assert(remove(turbo_c_web_seed_marker_) == 0);
  check_branded();
  assert(remove("new.karda") == 0);
  assert(remove(turbo_c_web_seed_marker_) == 0);
  check_branded_extra(
      "TurboUplC", &sample_profile_uplcc_, &sample_language_uplcc_, "new.upc",
      "plutus_starts_at_or_after", "[[plutus::validator(spending)]]");
  assert(remove("new.upc") == 0);
  assert(remove(turbo_c_web_seed_marker_) == 0);
  check_branded_extra("TurboCardaQL", &sample_profile_cardaql_,
                      &sample_language_cardaql_, "new.upql",
                      "VALIDITY_STARTS_AT_OR_AFTER", "PAYS_PKH");
  assert(remove("new.upql") == 0);
  assert(remove(turbo_c_web_seed_marker_) == 0);
  check_branded_extra("TurboSPADA", &sample_profile_spada_,
                      &sample_language_spada_, "new.ada", "package Vesting is",
                      "Validator_Entry");
  assert(remove("new.ada") == 0);
  assert(remove(turbo_c_web_seed_marker_) == 0);
  check_branded_extra("TurboForthano", &sample_profile_forthano_,
                      &sample_language_forthano_, "new.4th",
                      "RECORD VESTING-DATUM", "ENTRY SPENDING VALIDATE");
  assert(remove("new.4th") == 0);
  assert(remove(turbo_c_web_seed_marker_) == 0);
  check_branded_extra("TurboLamAda", &sample_profile_lamada_,
                      &sample_language_lamada_, "new.lama",
                      "(define-validator vesting spending",
                      "define-record vesting-datum");
  assert(remove("new.lama") == 0);
  assert(remove(turbo_c_web_seed_marker_) == 0);
  check_branded_extra("TurboLinAda", &sample_profile_linada_,
                      &sample_language_linada_, "new.lina", "validator Vesting",
                      "starts_strictly_after");
  assert(remove("new.lina") == 0);
  assert(remove(turbo_c_web_seed_marker_) == 0);
  check_branded_extra("TurboAdaTalk", &sample_profile_adatalk_,
                      &sample_language_adatalk_, "new.atalk",
                      "Validator subclass: Vesting [", "startsStrictlyAfter");
  assert(remove("new.atalk") == 0);
  assert(remove(turbo_c_web_seed_marker_) == 0);
  check_branded_extra("TurboObjUplC", &sample_profile_objuplc_,
                      &sample_language_objuplc_, "new.m",
                      "@validator(spending) Vesting", "validityStartsAfter");
  assert(remove("new.m") == 0);
  assert(remove(turbo_c_web_seed_marker_) == 0);
  assert(chdir(old_cwd) == 0);
  assert(rmdir(temp_dir) == 0);
  return 0;
}
