/* SPDX-License-Identifier: GPL-3.0-only */
/* Quietude tone: one control from dark to bright, applied to the whole sound.
 *   below 0  a low-pass whose corner comes down from the top of the band to ~250 Hz
 *   above 0  a high shelf: the treble, from about 1 kHz up, gains up to ~8 dB
 *   0        does nothing at all (the exact samples go through)
 * Integer only, no platform headers, like noise.h. Signals are Q8 (24-bit on the 16-bit scale). */
#ifndef QUIETUDE_TONE_H
#define QUIETUDE_TONE_H
#include <stdint.h>

#define TONE_STEPS 10 /* the control runs -TONE_STEPS .. +TONE_STEPS */
#define TONE_COLOURS 5 /* compensation anchors: colour 0, 32, 64, 96, 128 */
#define TONE_ONE 1024 /* a step in the Q10 position tone_coefs wants, so it can glide */

typedef struct {
  int32_t a;    /* low-pass coefficient, Q15: 32768 passes everything */
  int32_t g;    /* shelf gain, Q15: 0 adds nothing */
  int32_t comp; /* level compensation, Q15 */
} tone_coefs_t;

/* The coefficients for a position in Q10 steps (-TONE_STEPS * TONE_ONE .. +) and the noise colour (Q8, 0 white
 * .. 128 * 256 brown): between two steps they are interpolated, so a glide in the position is a smooth glide
 * in the sound. The level compensation depends on the colour because a dark tone takes much more out of white
 * (its energy is high up) than out of brown. */
void tone_coefs(int32_t pos_q10, int32_t colour_q8, tone_coefs_t *c);

/* One sample through the tone. `lp` is the filter state of that channel (start it at 0). */
int32_t tone_process(int32_t *lp, int32_t x, const tone_coefs_t *c);

/* The measured loudness compensation (Q15), at colours 0, 32, 64, 96 and 128: one per step from -TONE_STEPS to
 * +TONE_STEPS. Between the colours it is interpolated. */
extern const int32_t tone_comp[TONE_COLOURS][2 * TONE_STEPS + 1];

#endif
