/* SPDX-License-Identifier: GPL-3.0-only */
#include "night.h"

/* millis() wraps after 49 days: compare with a signed difference */
static int before(uint32_t a, uint32_t b) { return (int32_t)(a - b) < 0; }

void night_init(night_t *n) {
  n->on = 0;
  n->hold_done = 0;
  n->awake_until = 0;
  n->hold_since = 0;
}

void night_touch(night_t *n, uint32_t now) {
  if (n->on) {
    n->awake_until = now + NIGHT_WAKE_MS;
  }
}

int night_home(night_t *n, int home_held, uint32_t now) {
  if (!home_held) {
    n->hold_since = 0;
    n->hold_done = 0;
    return 0;
  }
  if (n->hold_since == 0) {
    n->hold_since = now ? now : 1u; /* 0 means "not held" */
  }
  if (!n->hold_done && !before(now, n->hold_since + NIGHT_HOLD_MS)) {
    n->hold_done = 1;
    n->on = !n->on;
    n->awake_until = now; /* going dark at once; coming out of it, the screen is simply on */
    return 1;
  }
  return 0;
}

int night_lit(const night_t *n, uint32_t now) { return !n->on || before(now, n->awake_until); }
