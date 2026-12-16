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
int turbo_c_get_check_mode(uintptr_t handle);
void turbo_c_set_metrics(uintptr_t handle, unsigned long flat, double cpu,
                         double mem, int estimate);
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
