/* SPDX-License-Identifier: GPL-3.0-only */
/* The gentle wake-up: some hours after the sound started, it comes back by itself, from nothing, and over ten
 * minutes grows to its level while the tone brightens a little. It runs on the FM-1's own millisecond count,
 * so it needs no clock, and it keeps counting when the sleep timer has stopped the sound. Integer, no platform
 * headers: tests/wakeup_test.c runs this very file. loop() owns it; audio() only hears the gain and the tone
 * it makes. */
#ifndef QUIETUDE_WAKEUP_H
#define QUIETUDE_WAKEUP_H
#include <stdint.h>

#define WAKE_STEPS 8
#define WAKE_RISE_MS 600000u /* it grows over ten minutes */
#define WAKE_TONE 6          /* and the tone rises this many steps (30 on the tone scale) */

extern const uint8_t wake_hours[WAKE_STEPS]; /* 0 (off), 4, 5, 6, 7, 8, 9, 10 */

enum { WAKE_OFF, WAKE_WAIT, WAKE_RISE, WAKE_ON };

typedef struct {
  uint8_t idx;   /* which of wake_hours */
  uint8_t phase; /* WAKE_OFF: not counting; WAKE_WAIT: counting down; WAKE_RISE: growing; WAKE_ON: at its level */
  uint32_t ms;   /* WAIT: what is left; RISE: how far it has grown */
} wake_t;

void wake_init(wake_t *w);
void wake_start(wake_t *w, int idx); /* the sound started (or the step changed): count from the full time; idx 0 stops it */
void wake_cancel(wake_t *w);         /* the user stopped the sound */
int wake_tick(wake_t *w, uint32_t dt_ms); /* 1 once, when the wake-up begins; never with the step at 0 */
int32_t wake_gain_q15(const wake_t *w);   /* 32768 except while growing: then 0 up to 32768, squared */
int wake_tone_steps(const wake_t *w);     /* 0 except while growing and after: up to WAKE_TONE */
uint32_t wake_left_s(const wake_t *w);    /* seconds to go while counting, rounded up; 0 otherwise */

#endif
