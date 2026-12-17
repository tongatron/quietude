/* SPDX-License-Identifier: GPL-3.0-only */
/* The maths of the screen's animations (fire, rain, wind, sea, fan): integer, no platform headers, so
 * tests/viz_test.c runs the very same file. Drawing is main.c's; loop() calls these, audio() never does. */
#ifndef FRUSCIO_VIZ_H
#define FRUSCIO_VIZ_H
#include <stdint.h>

#define VIZ_W 240      /* the animation band: the place of the spectrum */
#define VIZ_H 64
#define VIZ_FW 60      /* the fire: 60 x 16 cells of 4 x 4 pixels */
#define VIZ_FH 16
#define VIZ_DROPS 28   /* rain drops or wind streaks */
#define VIZ_COLS 60    /* the sea: 60 columns of 4 pixels */

typedef struct {
  int16_t x, y; /* top-left of the drop or streak, in the band */
  uint8_t speed, len;
} viz_drop_t;

/* sine of a phase, 256 to a turn: -127 .. 127 */
int viz_sin(uint32_t phase);
uint32_t viz_rand(uint32_t *s);

/* One step of the fire. heat[y * VIZ_FW + x], 0 = cold .. 255; row VIZ_FH-1 is the fuel, fed by fuel 0 .. 100. */
void viz_fire_step(uint8_t *heat, uint32_t *rng, int fuel);

/* Rain falls (horizontal = 0), wind streaks fly right (horizontal = 1); boost 0 .. 8 adds speed. */
void viz_drop_init(viz_drop_t *d, uint32_t *rng, int horizontal);
void viz_drop_step(viz_drop_t *d, uint32_t *rng, int horizontal, int boost);

/* Row of the sea's surface in column col (0 .. VIZ_COLS-1) at time t (frames); amp 0 .. 40 is the swell. */
int viz_wave_y(int col, uint32_t t, int amp);

#endif
