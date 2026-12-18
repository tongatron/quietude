/* SPDX-License-Identifier: GPL-3.0-only */
/* The sleep timer: counts down while the noise plays, and in its last minute lowers the sound to nothing.
 * Integer, no platform headers: tests/sleeptimer_test.c runs this very file. loop() owns it; audio() never
 * sees it, only the gain it makes. */
#ifndef QUIETUDE_SLEEPTIMER_H
#define QUIETUDE_SLEEPTIMER_H
#include <stdint.h>

#define SLEEP_STEPS 8
#define SLEEP_FADE_MS 60000u /* the last minute fades out */

extern const uint16_t sleep_minutes[SLEEP_STEPS]; /* 0 (off), 15, 30, 45, 60, 90, 120, 180 */

typedef struct {
  uint8_t idx;      /* which of sleep_minutes */
  uint32_t left_ms; /* what is left to run; meaningless while idx is 0 */
} sleeptimer_t;

void sleeptimer_arm(sleeptimer_t *t, int idx);         /* choose a step and start it from the full time */
int sleeptimer_tick(sleeptimer_t *t, uint32_t dt_ms);  /* 1 once, when the time is up; never with the timer off */
int32_t sleeptimer_gain_q15(const sleeptimer_t *t);    /* 32768 until the last minute, then down to 0, squared */
uint32_t sleeptimer_left_s(const sleeptimer_t *t);     /* seconds left, rounded up; 0 when off */

#endif
