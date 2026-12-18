/* SPDX-License-Identifier: GPL-3.0-only */
/* Night mode: the screen is black and the lights are off. Any touch of the panel lights the screen for a
 * few seconds; holding HOME for a second turns the mode on or off. Integer, no platform headers: the very
 * file the FM-1 runs is tested by tests/night_test.c. loop() owns it. */
#ifndef QUIETUDE_NIGHT_H
#define QUIETUDE_NIGHT_H
#include <stdint.h>

#define NIGHT_HOLD_MS 1000u /* HOME held this long toggles the mode */
#define NIGHT_WAKE_MS 5000u /* a touch lights the screen this long */

typedef struct {
  uint8_t on;          /* night mode is on */
  uint8_t hold_done;   /* this hold of HOME has already toggled */
  uint32_t awake_until; /* ms: the screen is lit until then */
  uint32_t hold_since;  /* ms: when HOME went down; 0 = not held */
} night_t;

void night_init(night_t *n);

/* Any touch of the panel (a button, an encoder, MASTER): in night mode light the screen for NIGHT_WAKE_MS. */
void night_touch(night_t *n, uint32_t now);

/* Call every pass with whether HOME is held. Returns 1, once per hold, when the mode was just toggled. */
int night_home(night_t *n, int home_held, uint32_t now);

/* Is the screen to be lit now? Always, outside night mode. */
int night_lit(const night_t *n, uint32_t now);

#endif
