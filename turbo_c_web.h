/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#ifndef TIMUI_TURBO_C_WEB_H
#define TIMUI_TURBO_C_WEB_H
#include <stddef.h>
#include <stdint.h>

uintptr_t turbo_c_start(int cols, int rows);
int turbo_c_frame(uintptr_t session);
int turbo_c_input(uintptr_t session, const unsigned char *bytes, size_t len);
int turbo_c_resize(uintptr_t session, int cols, int rows);
void turbo_c_stop(uintptr_t session);

#endif
