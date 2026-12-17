/* SPDX-License-Identifier: GPL-3.0-only */
#include "keylock.h"

static int before(uint32_t a, uint32_t b) { return (int32_t)(a - b) < 0; } /* millis() wraps: signed difference */

void keylock_init(keylock_t *k) {
  k->on = 0;
  k->hold_done = 0;
  k->hold_since = 0;
}

int keylock_update(keylock_t *k, int rec_held, uint32_t now) {
  if (!rec_held) {
    k->hold_since = 0;
    k->hold_done = 0;
    return 0;
  }
  if (k->hold_since == 0) {
    k->hold_since = now ? now : 1u; /* 0 means "not held" */
  }
  if (!k->hold_done && !before(now, k->hold_since + KEYLOCK_HOLD_MS)) {
    k->hold_done = 1;
    k->on = !k->on;
    return 1;
  }
  return 0;
}
