/* SPDX-License-Identifier: GPL-3.0-only */
/* Quietude textures: rain, sea, wind, fan, fire, stream, womb, train, crickets, thunder. Each is made live from white noise (no recording, no loop),
 * integer only and free of platform headers, like noise.h. Every texture comes out Q8 (24-bit on the 16-bit
 * scale) at the same RMS as the noise, NOISE_RMS, so switching between them does not change the loudness. */
#ifndef QUIETUDE_TEXTURE_H
#define QUIETUDE_TEXTURE_H
#include <stdint.h>

#include "noise.h"

enum { TEX_NONE, TEX_RAIN, TEX_SEA, TEX_WIND, TEX_FAN, TEX_FIRE, TEX_STREAM, TEX_WOMB, TEX_TRAIN, TEX_CRICKETS, TEX_THUNDER, TEX_COUNT };
#define TEX_CRICKET_N 4 /* two on each side */

typedef struct {
  noise_gen_t g[2];
  int32_t s[2][4]; /* filter states per channel, Q8 */
  int32_t env[2];  /* drop / crackle envelopes, Q15 */
  uint32_t ph;     /* swell / hum phase */
  uint32_t inc;    /* its step per sample */
  int32_t gust, gust_to; /* slow random drift shared by both channels, Q15 */
  uint32_t until;        /* samples until the next gust is chosen */
  int32_t fq[2];         /* stream: each side's bubble pitch, Q15 (a state-variable filter's f) */
  uint32_t beat, cycle;  /* womb, train: samples into the present cycle, and its length */
  int32_t hit;           /* womb, train: what struck this frame (Q15), 0 if nothing */
  int32_t thump, thump_env, thump_dc; /* womb: the heartbeat's low tone (16-bit scale), its envelope (Q15), its mean (Q8) */
  uint32_t cr_ph[TEX_CRICKET_N], cr_t[TEX_CRICKET_N]; /* crickets: tone phase, samples to the next change */
  int32_t cr_g[TEX_CRICKET_N];                         /* their gate, gliding, Q15 */
  uint8_t cr_on[TEX_CRICKET_N], cr_n[TEX_CRICKET_N];  /* the gate is open; pulses left in this chirp */
  int32_t boom, boom_pk; /* thunder: its envelope (Q15) and the peak it is rising to (0: falling) */
  uint32_t boom_wait;    /* samples to the next thunder */
} texture_t;

void texture_init(texture_t *t, uint32_t seed);

/* One stereo frame of texture `kind` (TEX_RAIN .. TEX_THUNDER), Q8, RMS about NOISE_RMS. */
void texture_frame(texture_t *t, int kind, int32_t *l, int32_t *r);

/* The same before level matching, and the measured gains (Q15) that match it: for the tests. */
void texture_raw(texture_t *t, int kind, int32_t *l, int32_t *r);
extern const int32_t texture_gain[TEX_COUNT];

#endif
