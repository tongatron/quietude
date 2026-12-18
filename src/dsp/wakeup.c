/* SPDX-License-Identifier: GPL-3.0-only */
#include "wakeup.h"

const uint8_t wake_hours[WAKE_STEPS] = {0, 4, 5, 6, 7, 8, 9, 10};

void wake_init(wake_t *w) {
  w->idx = 0, w->phase = WAKE_OFF, w->ms = 0;
}

void wake_start(wake_t *w, int idx) {
  w->idx = (uint8_t)(idx < 0 ? 0 : idx >= WAKE_STEPS ? WAKE_STEPS - 1 : idx);
  w->phase = w->idx ? WAKE_WAIT : WAKE_OFF;
  w->ms = (uint32_t)wake_hours[w->idx] * 3600000u;
}

void wake_cancel(wake_t *w) {
  w->phase = WAKE_OFF, w->ms = 0;
}

int wake_tick(wake_t *w, uint32_t dt_ms) {
  if (w->phase == WAKE_WAIT) {
    if (dt_ms < w->ms) {
      w->ms -= dt_ms;
      return 0;
    }
    w->phase = WAKE_RISE, w->ms = 0;
    return 1;
  }
  if (w->phase == WAKE_RISE) {
    w->ms += dt_ms;
    if (w->ms >= WAKE_RISE_MS) {
      w->phase = WAKE_ON, w->ms = WAKE_RISE_MS;
    }
  }
  return 0;
}

int32_t wake_gain_q15(const wake_t *w) {
  if (w->phase != WAKE_RISE) {
    return 32768;
  }
  /* ms * 32768 would not fit 32 bits over ten minutes: both sides in 16 ms units (37500 of them) */
  int32_t lin = (int32_t)(((w->ms >> 4) * 32768u) / (WAKE_RISE_MS >> 4)); /* 0 .. 32767 */
  return (lin * lin + 16384) >> 15; /* squared: starts very quietly, sounds like an even climb */
}

int wake_tone_steps(const wake_t *w) {
  if (w->phase == WAKE_ON) {
    return WAKE_TONE;
  }
  return w->phase == WAKE_RISE ? (int)((w->ms * WAKE_TONE) / WAKE_RISE_MS) : 0;
}

uint32_t wake_left_s(const wake_t *w) { return w->phase == WAKE_WAIT ? (w->ms + 999u) / 1000u : 0; }
