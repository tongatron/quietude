/* SPDX-License-Identifier: GPL-3.0-only */
/* Key lock: REC held for two seconds locks the panel (every key, button and knob but MASTER and REC itself)
 * and another two seconds unlocks it. For the night and for children. Integer, no platform headers, tested by
 * tests/keylock_test.c. loop() owns it. */
#ifndef QUIETUDE_KEYLOCK_H
#define QUIETUDE_KEYLOCK_H
#include <stdint.h>

#define KEYLOCK_HOLD_MS 2000u

typedef struct {
  uint8_t on;
  uint8_t hold_done; /* this hold has already toggled */
  uint32_t hold_since; /* ms; 0 = not held */
} keylock_t;

void keylock_init(keylock_t *k);

/* Every pass, with whether REC is held. Returns 1, once per hold, when the lock was just toggled. */
int keylock_update(keylock_t *k, int rec_held, uint32_t now);

/* The same for any button held hold_ms (max bright: GLO held 1 s). */
int keylock_update_ms(keylock_t *k, int held, uint32_t now, uint32_t hold_ms);

#endif
