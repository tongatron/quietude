/* SPDX-License-Identifier: GPL-3.0-only */
/* Fruscio textures: rain, sea, wind, fan, fire. Each is made live from white noise (no recording, no loop),
 * integer only and free of platform headers, like noise.h. Every texture comes out Q8 (24-bit on the 16-bit
 * scale) at the same RMS as the noise, NOISE_RMS, so switching between them does not change the loudness. */
#ifndef FRUSCIO_TEXTURE_H
#define FRUSCIO_TEXTURE_H
#include <stdint.h>

#include "noise.h"

enum { TEX_NONE, TEX_RAIN, TEX_SEA, TEX_WIND, TEX_FAN, TEX_FIRE, TEX_COUNT };

typedef struct {
  noise_gen_t g[2];
  int32_t s[2][4]; /* filter states per channel, Q8 */
  int32_t env[2];  /* drop / crackle envelopes, Q15 */
  uint32_t ph;     /* swell / hum phase */
  uint32_t inc;    /* its step per sample */
  int32_t gust, gust_to; /* slow random drift shared by both channels, Q15 */
  uint32_t until;        /* samples until the next gust is chosen */
} texture_t;

void texture_init(texture_t *t, uint32_t seed);

/* One stereo frame of texture `kind` (TEX_RAIN .. TEX_FIRE), Q8, RMS about NOISE_RMS. */
void texture_frame(texture_t *t, int kind, int32_t *l, int32_t *r);

/* The same before level matching, and the measured gains (Q15) that match it: for the tests. */
void texture_raw(texture_t *t, int kind, int32_t *l, int32_t *r);
extern const int32_t texture_gain[TEX_COUNT];

#endif
