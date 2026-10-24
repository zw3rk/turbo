/* Proposed additive private clock API; declarations demand link-time RED.
 * No UiNativeOptions/UiNativeAction layout or public TimUI ABI change.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#ifndef TIMUI_TEST_UI_CLOCK_CONTRACT_H
#define TIMUI_TEST_UI_CLOCK_CONTRACT_H
#include "../ui_native/runner.h"

/* The initial logical value, including zero, is set before the first frame.
 * Each runner owns its clock through complete destruction. Existing create
 * calls retain real time. The original options and initial bytes are unchanged.
 */
UiNativeRunner *ui_native_create_clocked(const UiNativeOptions *options,
                                         const void *initial, size_t length,
                                         uint64_t initial_now_ms);
/* An accepted action uses this value for input reads, parser maintenance and
 * every SampleApp frame it drains. Equal time is valid. Backward time returns
 * INVALID before changing the clock, input, geometry, counters or observation.
 * Ordinary ui_native_apply on a clocked runner keeps its clock frozen.
 * Output/open/close/cleanup deadlines keep real monotonic time.
 */
UiNativeStatus ui_native_apply_at(UiNativeRunner *runner,
                                  const UiNativeAction *action,
                                  uint64_t now_ms);
/* False for a legacy real-clock runner or invalid arguments. A failed getter
 * leaves the caller's output untouched; no clock value acts as a sentinel.
 */
bool ui_native_clock_get(const UiNativeRunner *runner, uint64_t *now_ms);
#endif
