/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#ifndef TIMUI_TURBO_C_WEB_H
#define TIMUI_TURBO_C_WEB_H
#include <stddef.h>
#include <stdint.h>

uintptr_t turbo_c_start(int cols, int rows);
/* lang: NULL/"" = Turbo C; otherwise any alias accepted by --lang
 * (cabol, pascard, adabasic|abas, cardalog|clog, karda, TurboCABOL, ...).
 * Unknown aliases return 0. flags: bit0 = --unchecked check mode. */
uintptr_t turbo_c_start_ex(int cols, int rows, const char *lang,
                           unsigned flags);
/* Like turbo_c_start_ex, but initial_file ("/workspace/<name>", already
 * present in the FS) opens instead of the profile default file when
 * valid; NULL/""/invalid/missing falls back to the default file. */
uintptr_t turbo_c_start_ex2(int cols, int rows, const char *lang,
                            unsigned flags, const char *initial_file);
int turbo_c_get_check_mode(uintptr_t handle);
/* Packed theme state: bits 0-1 scheme (0 cobalt, 1 amber, 2 emerald),
 * bit 2 CRT scanlines. -1 for an invalid handle. */
int turbo_c_get_theme_state(uintptr_t handle);
void turbo_c_set_metrics(uintptr_t handle, unsigned long flat, double cpu,
                         double mem, int estimate);
/* JS-hosted tool seam (TURBO_C_WEB_TOOL_HOST builds): returns NULL or the
 * pending JSON tool request for app->job. turbo_c_tool_result delivers the
 * host result (0 ok, -1 refused: stale id, no pending job, bad handle). */
const char *turbo_c_tool_request(uintptr_t handle);
int turbo_c_tool_result(uintptr_t handle, uint32_t id, int exit_code,
                        const char *stdout_text);
/* Breakpoint sidecar sync: set fills dbg.breakpoints (max 16, 0 dropped);
 * get copies up to cap lines and returns the stored count. */
void turbo_c_set_breakpoints(uintptr_t handle, const uint32_t *lines, size_t n);
size_t turbo_c_get_breakpoints(uintptr_t handle, uint32_t *out, size_t cap);
int turbo_c_frame(uintptr_t session);
/* Ordinary bytes are queued atomically. Private TCEDIT v1 packets (NUL,
 * TCEDIT, version byte 1) are semantic transactions: full length means
 * accepted, zero means retry without applying the edit, negative means refused.
 * Packets are never passed to the native terminal parser. */
int turbo_c_input(uintptr_t session, const unsigned char *bytes, size_t len);
int turbo_c_resize(uintptr_t session, int cols, int rows);
const uint32_t *turbo_c_snapshot(uintptr_t session);
void turbo_c_stop(uintptr_t session);

#ifdef TURBO_C_WEB_TESTING
const uint32_t *turbo_c_web_snapshot_cells(uintptr_t session,
                                           size_t *cell_count);
const char *turbo_c_web_snapshot_arena(uintptr_t session, size_t *byte_count);
const char *turbo_c_probe(uintptr_t session);
#endif

#endif
