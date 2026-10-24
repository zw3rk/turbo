/* Stock SampleApp repeat/drag boundary and due-time release characterizations.
 * Source vectors: docs/handoff/2026-10-03-turbo-testing-clock-edges.md.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#include "fixture.h"
#include "timui.h"
#include "timui_borland.h"
#include <stdio.h>

typedef struct {
  UiNativeRunner *runner;
  UiNativeObservation *initial;
  int x, y, height;
  uint64_t delay;
  bool outside;
} Gesture;

static UiNativeStatus mouse_(UiNativeRunner *runner, unsigned code, int x,
                             int y, bool release, uint64_t now) {
  char packet[64];
  int length = snprintf(packet, sizeof packet, "\033[<%u;%d;%d%c", code, x + 1,
                        y + 1, release ? 'm' : 'M');
  assert(length > 0 && (size_t)length < sizeof packet);
  return edge_keys_(runner, packet, now);
}
static TimuiBorlandFrameLayout layout_(const UiNativeObservation *value) {
  TimuiBorlandContext context;
  TimuiBorlandStyleContext style;
  TimuiTheme theme = timui_borland_theme();
  TimuiBorlandAppearance appearance = timui_borland_appearance(true);
  TimuiBorlandFrameSpec spec = {0};
  TimuiBorlandFrameLayout layout;
  bool found = false;
  assert(timui_borland_context_init(&context, NULL) == TIMUI_BORLAND_OK);
  assert(timui_borland_style_context_init(&context, &style, &theme, &appearance,
                                          NULL, 1, NULL) == TIMUI_BORLAND_OK);
  for (size_t i = 0; i < value->window_count; ++i)
    if (value->windows[i].id == value->active_window) {
      UiNativeRect rect = value->windows[i].rect;
      spec.bounds = TIMUI_RECT(rect.x, rect.y, rect.width, rect.height);
      found = true;
    }
  assert(found);
  spec.flags = TIMUI_BORLAND_FRAME_ACTIVE | TIMUI_BORLAND_FRAME_CLOSE |
               TIMUI_BORLAND_FRAME_ZOOM | TIMUI_BORLAND_FRAME_RESIZE |
               TIMUI_BORLAND_FRAME_HSCROLL | TIMUI_BORLAND_FRAME_VSCROLL;
  assert(timui_borland_frame_layout(&context, &style, &spec, &layout) ==
         TIMUI_BORLAND_OK);
  return layout;
}
static Gesture press_(bool outside) {
  UiNativeOptions options = UI_NATIVE_OPTIONS_INIT;
  char document[128] = {0};
  Gesture gesture = {0};
  TimuiBorlandFrameLayout layout;
  UiNativeObservation *pressed;
  for (size_t line = 0; line < 64; ++line) {
    document[line * 2] = 'a';
    if (line < 63)
      document[line * 2 + 1] = '\n';
  }
  gesture.runner = ui_native_create_clocked(&options, document, 127, 1000);
  assert(gesture.runner);
  gesture.initial = edge_observe_(gesture.runner);
  layout = layout_(gesture.initial);
  gesture.outside = outside;
  gesture.height = layout.content.h;
  gesture.delay = outside ? 80 : 40;
  assert(layout.content.h > 1 && layout.content.h + 2 < 64 &&
         layout.vscroll.h > 1);
  gesture.x = outside ? layout.content.x : layout.vscroll.x;
  gesture.y =
      outside ? layout.content.y : layout.vscroll.y + layout.vscroll.h - 1;
  assert(mouse_(gesture.runner, 0, gesture.x, gesture.y, false, 1000) ==
         UI_NATIVE_PENDING);
  if (outside) {
    gesture.y += gesture.height;
    assert(mouse_(gesture.runner, 32, gesture.x, gesture.y, false, 1000) ==
           UI_NATIVE_PENDING);
  }
  pressed = edge_observe_(gesture.runner);
  edge_same_primary_(gesture.initial, pressed);
  assert(edge_active_(pressed)->scroll_y == 1 &&
         edge_active_(pressed)->anchor == 0);
  assert(edge_active_(pressed)->cursor ==
         (outside ? (size_t)(2 * gesture.height) : 0));
  assert(pressed->debt.capture && pressed->debt.wakeup &&
         pressed->debt.wakeup_deadline_ms == 1000 + gesture.delay);
  ui_native_observation_destroy(&pressed);
  return gesture;
}
static void check_(Gesture *gesture, size_t scroll, uint64_t now, bool held) {
  UiNativeObservation *value = edge_observe_(gesture->runner);
  const UiNativeView *view = edge_active_(value);
  edge_same_primary_(gesture->initial, value);
  assert(view->scroll_y == scroll && view->anchor == 0);
  assert(view->cursor ==
         (gesture->outside ? (size_t)(2 * (gesture->height + (int)scroll - 1))
                           : 0));
  assert(value->debt.capture == held && value->debt.wakeup == held);
  if (!held)
    assert(value->capture_kind == TIMUI_BORLAND_GESTURE_NONE);
  edge_time_(gesture->runner, now);
  ui_native_observation_destroy(&value);
}
static void boundaries_(bool outside) {
  for (uint64_t boundary = 0; boundary < 3; ++boundary) {
    Gesture gesture = press_(outside);
    uint64_t now = 1000 + gesture.delay - 1 + boundary;
    size_t scroll = boundary == 0 ? 1 : 2;
    UiNativeObservation *value;
    assert(edge_drain_(gesture.runner, now) == UI_NATIVE_PENDING);
    check_(&gesture, scroll, now, true);
    value = edge_observe_(gesture.runner);
    assert(value->debt.wakeup_deadline_ms ==
           (boundary == 0 ? 1000 + gesture.delay : now + gesture.delay));
    ui_native_observation_destroy(&value);
    assert(edge_drain_(gesture.runner, now) == UI_NATIVE_PENDING);
    check_(&gesture, scroll, now, true);
    assert(mouse_(gesture.runner, 0, gesture.x, gesture.y, true, now) ==
           UI_NATIVE_COMPLETED);
    check_(&gesture, scroll, now, false);
    assert(edge_drain_(gesture.runner, now + 1000) == UI_NATIVE_COMPLETED);
    check_(&gesture, scroll, now + 1000, false);
    edge_close_(&gesture.runner);
    ui_native_observation_destroy(&gesture.initial);
  }
}
static void release_at_deadline_(bool outside) {
  Gesture gesture = press_(outside);
  uint64_t now = 1000 + gesture.delay;
  /* This fresh release is the race control for the fresh due-time empty
   * drain above. An input event suppresses the timer in that frame. */
  assert(mouse_(gesture.runner, 0, gesture.x, gesture.y, true, now) ==
         UI_NATIVE_COMPLETED);
  check_(&gesture, 1, now, false);
  assert(edge_drain_(gesture.runner, now + 1000) == UI_NATIVE_COMPLETED);
  check_(&gesture, 1, now + 1000, false);
  edge_close_(&gesture.runner);
  ui_native_observation_destroy(&gesture.initial);
}
int main(void) {
  boundaries_(false);
  boundaries_(true);
  release_at_deadline_(false);
  release_at_deadline_(true);
  puts("clock stock timing: 40ms repeat / 80ms drag / frozen drain / release "
       "PASS");
  return 0;
}
