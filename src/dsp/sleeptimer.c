/* SPDX-License-Identifier: GPL-3.0-only */
#include "sleeptimer.h"

const uint16_t sleep_minutes[SLEEP_STEPS] = {0, 15, 30, 45, 60, 90, 120, 180};

void sleeptimer_arm(sleeptimer_t *t, int idx) {
  t->idx = (uint8_t)(idx < 0 ? 0 : idx >= SLEEP_STEPS ? SLEEP_STEPS - 1 : idx);
  t->left_ms = (uint32_t)sleep_minutes[t->idx] * 60000u;
}

int sleeptimer_tick(sleeptimer_t *t, uint32_t dt_ms) {
  if (t->idx == 0 || t->left_ms == 0) {
    return 0;
  }
  if (dt_ms >= t->left_ms) {
    t->left_ms = 0;
    return 1;
  }
  t->left_ms -= dt_ms;
  return 0;
}

int32_t sleeptimer_gain_q15(const sleeptimer_t *t) {
  if (t->idx == 0 || t->left_ms >= SLEEP_FADE_MS) {
    return 32768;
  }
  int32_t lin = (int32_t)((t->left_ms * 32768u) / SLEEP_FADE_MS); /* 0 .. 32767 */
  return (lin * lin + 16384) >> 15; /* squared: it sounds like an even fade */
}

uint32_t sleeptimer_left_s(const sleeptimer_t *t) { return t->idx == 0 ? 0 : (t->left_ms + 999u) / 1000u; }
