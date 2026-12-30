/* SPDX-License-Identifier: GPL-3.0-only */
/* The maths of the screen's animations (fire, rain, wind, sea, fan, and the pulse of the heart): integer, no platform headers, so
 * tests/viz_test.c runs the very same file. Drawing is main.c's; loop() calls these, audio() never does. */
#ifndef QUIETUDE_VIZ_H
#define QUIETUDE_VIZ_H
#include <stdint.h>

#define VIZ_W 240      /* the animation: 240 wide, h high (64 under the values, 192 on the whole screen) */
#define VIZ_H 64       /* the band under the values */
#define VIZ_HMAX 192   /* the whole-screen view */
#define VIZ_FW 60      /* the fire: 60 x h/4 cells of 4 x 4 pixels */
#define VIZ_FH 16
#define VIZ_FHMAX (VIZ_HMAX / 4)
#define VIZ_DROPS 28   /* rain drops or wind streaks in the band; three times as many on the whole screen */
#define VIZ_DROPS_MAX (3 * VIZ_DROPS)
#define VIZ_COLS 60    /* the sea: 60 columns of 4 pixels */

typedef struct {
  int16_t x, y; /* top-left of the drop or streak, in the band */
  uint8_t speed, len;
} viz_drop_t;

/* sine of a phase, 256 to a turn: -127 .. 127 */
int viz_sin(uint32_t phase);
uint32_t viz_rand(uint32_t *s);

/* One step of the fire, fh rows (1 .. VIZ_FHMAX). heat[y * VIZ_FW + x], 0 = cold .. 255; row fh-1 is the fuel, fed by
 * fuel 0 .. 100. The flames reach about the same share of the height whatever fh is. */
void viz_fire_step(uint8_t *heat, uint32_t *rng, int fuel, int fh);

/* Rain falls (horizontal = 0), wind streaks fly right (horizontal = 1), in a band h high; boost 0 .. 8 adds speed. */
void viz_drop_init(viz_drop_t *d, uint32_t *rng, int horizontal, int h);
void viz_drop_step(viz_drop_t *d, uint32_t *rng, int horizontal, int boost, int h);

/* Row of the sea's surface in column col (0 .. VIZ_COLS-1) at time t (frames), in a band h high; amp 0 .. h*5/8 is the swell. */
int viz_wave_y(int col, uint32_t t, int amp, int h);

/* The heart's pulse, 0 .. 255, at ms into a beat of 850 ms (the caller takes ms % 850): a strong lub at 60 ms and a
 * softer dub at 320 ms, each dying away; 0 between the beats. Drives the womb's animation. */
int viz_heart(uint32_t ms);

/* What a layer that moves `step` pixels a frame moves this frame at pct % of its speed. The part of a pixel that is left
 * is kept in *rest (0 .. 99, start it at 0), so over the frames every pct has its own speed; at 100 it is always step. */
int viz_scroll(uint8_t *rest, int step, int pct);

/* floor(sqrt(v)) for 0 <= v <= 2^30, with no division and no float */
int viz_isqrt(int v);

#endif
