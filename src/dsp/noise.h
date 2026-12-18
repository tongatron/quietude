/* SPDX-License-Identifier: GPL-3.0-only */
/* Quietude noise core: white, pink and brown noise, integer only.
 *
 * No platform headers, no float, no 64-bit division: the same file runs on the FM-1, in the browser
 * emulator and in the host tests (tests/run.sh).
 *
 * Fixed point: every signal in here is Q8 of the 16-bit scale, i.e. 24-bit values where 256 means
 * one 16-bit LSB. The extra bits keep the filter states free of truncation bias (a Q0 one-pole filter
 * with a pole near 1 turns a -0.5 LSB rounding error into a large DC offset). */
#ifndef QUIETUDE_NOISE_H
#define QUIETUDE_NOISE_H
#include <stdint.h>

/* The colour control: 0 white (flat), 64 pink (-3 dB/octave), 128 brown (-6 dB/octave). */
#define NOISE_COLOUR_WHITE 0
#define NOISE_COLOUR_PINK 64
#define NOISE_COLOUR_BROWN 128

/* Every colour comes out with the same RMS: -15 dBFS on the 16-bit scale (5827 of 32768). */
#define NOISE_RMS 5827

/* Q8: a signal value times this is how it is carried. */
#define NOISE_ONE 256

/* One noise source. Two of them (different seeds) make a stereo pair that is not correlated. */
typedef struct {
  uint32_t s;         /* xorshift32 state, never 0 */
  int32_t b0, b1, b2; /* Kellet pink filter states, Q8 */
  int32_t br;         /* brown leaky integrator state, Q8 */
} noise_gen_t;

void noise_seed(noise_gen_t *g, uint32_t seed); /* seed 0 is allowed (it is replaced) */

/* Raw sources, before level matching: white and brown share one RMS (~18918), pink is its own.
 * The white one is symmetric (no DC) and uniform in +-65535/2 of the 16-bit scale. */
int32_t noise_white_q8(noise_gen_t *g);

/* How the three raw colours are mixed for one colour setting: Q15 weights that also carry the level
 * matching, so the result is NOISE_RMS whatever the colour. Work them out once per frame and use
 * them for both channels. colour_q8 is 0..NOISE_COLOUR_BROWN*256 (Q8 so it can glide); outside that
 * it is clamped. */
typedef struct {
  int32_t w, p, b;
} noise_mix_t;
void noise_mix_for(int32_t colour_q8, noise_mix_t *m);

/* One sample of coloured noise, Q8. */
int32_t noise_colour_q8(noise_gen_t *g, const noise_mix_t *m);

/* The measured level matching behind noise_mix_for, public so the tests can check and recalibrate it:
 * noise_gain = Q15 gain that brings raw white, pink and brown to NOISE_RMS; noise_comp = Q15 correction
 * every 8 colour steps (0, 8 ... 128) for the dip in between. */
extern const int32_t noise_gain[3];
extern const int32_t noise_comp[17];

/* Raw (unmatched) colours from one white sample, for calibration in the tests. */
void noise_raw_q8(noise_gen_t *g, int32_t *w, int32_t *p, int32_t *b);

#endif
