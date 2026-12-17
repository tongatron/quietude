/* SPDX-License-Identifier: GPL-3.0-only */
#include "noise.h"

/* Q15 multiply, rounded. 64-bit multiplication is fine on the FM-1 (foma's README: only 64-bit division
 * is missing); there is no division at all in this file. Rounding, not truncating: a truncating shift
 * leaves a -0.5 LSB bias that a filter with a pole near 1 turns into a DC offset. */
#define MUL15(a, b) ((int32_t)(((int64_t)(a) * (int64_t)(b) + 16384) >> 15))

/* Gains that bring each raw colour to NOISE_RMS, Q15 (white, pink, brown). Measured by
 * `tests/run.sh --calibrate`; the test run fails if the result drifts by more than 1 dB, so change the
 * filters and these together. */
const int32_t noise_gain[3] = {10092, 3404, 10214};

/* Mixing white->pink->brown with linear weights makes the RMS dip in between (the three are correlated:
 * they come from one white sample). noise_comp is the Q15 gain that cancels the dip, every 8 colour
 * steps (0, 8, ... 128), measured by the same calibration at the engine's output, so it also makes up for
 * what the engine's DC blocker takes out of brown noise (energy below 7 Hz, which nothing plays). */
const int32_t noise_comp[17] = {32768, 34554, 36096, 37280, 37945, 37842, 37371, 36042, 34592, 36274, 37896, 39395, 40315, 41208, 41272, 40976, 39462};

void noise_seed(noise_gen_t *g, uint32_t seed) {
  g->s = seed ? seed : 0x9E3779B9u;
  g->b0 = g->b1 = g->b2 = g->br = 0;
  for (int i = 0; i < 8; i++) { /* a few steps so close seeds do not start alike */
    noise_white_q8(g);
  }
}

/* xorshift32 (period 2^32 - 1, 27 hours at 44.1 kHz), top 17 bits, forced odd: the values are the odd
 * numbers -65535..65535, all equally likely, so the mean is exactly 0. Read as Q8 of the 16-bit scale
 * that is +-32767.5 with 1/2 LSB steps: uniform white noise with RMS 18918. */
int32_t noise_white_q8(noise_gen_t *g) {
  uint32_t x = g->s;
  x ^= x << 13;
  x ^= x >> 17;
  x ^= x << 5;
  g->s = x;
  return (((int32_t)x >> 15) | 1) * 128;
}

void noise_raw_q8(noise_gen_t *g, int32_t *w, int32_t *p, int32_t *b) {
  int32_t x = noise_white_q8(g);

  /* pink: Paul Kellet's "economy" filter, three leaky integrators + the white sample itself.
   * Poles 0.99765, 0.963, 0.57: about -3 dB/octave from 10 Hz up to near Nyquist. States are Q8. */
  g->b0 = (int32_t)(((int64_t)g->b0 * 32691 + (int64_t)x * 3246 + 16384) >> 15);
  g->b1 = (int32_t)(((int64_t)g->b1 * 31556 + (int64_t)x * 9716 + 16384) >> 15);
  g->b2 = (int32_t)(((int64_t)g->b2 * 18678 + (int64_t)x * 34495 + 16384) >> 15);

  /* brown: a leaky integrator, pole 1 - 1/512 (corner 14 Hz, -6 dB/octave above it). The input is
   * scaled by 1/16 so its RMS lands where the white one is. */
  g->br += (x >> 4) - ((g->br + 256) >> 9);

  *w = x;
  *p = g->b0 + g->b1 + g->b2 + MUL15(x, 6056);
  *b = g->br;
}

void noise_mix_for(int32_t c, noise_mix_t *m) {
  const int32_t half = NOISE_COLOUR_PINK * NOISE_ONE; /* 2^14: the pink point, Q8 */
  int32_t t;                                          /* Q15 position inside the segment */
  if (c < 0) {
    c = 0;
  }
  if (c > NOISE_COLOUR_BROWN * NOISE_ONE) {
    c = NOISE_COLOUR_BROWN * NOISE_ONE;
  }
  if (c < half) { /* white -> pink */
    t = c * 2;
    m->w = MUL15(noise_gain[0], 32768 - t);
    m->p = MUL15(noise_gain[1], t);
    m->b = 0;
  } else { /* pink -> brown */
    t = (c - half) * 2;
    m->w = 0;
    m->p = MUL15(noise_gain[1], 32768 - t);
    m->b = MUL15(noise_gain[2], t);
  }
  int32_t i = c >> 11, f = (c & 2047) << 4; /* noise_comp index and Q15 fraction */
  int32_t comp = i >= 16 ? noise_comp[16] : noise_comp[i] + MUL15(noise_comp[i + 1] - noise_comp[i], f);
  m->w = MUL15(m->w, comp);
  m->p = MUL15(m->p, comp);
  m->b = MUL15(m->b, comp);
}

int32_t noise_colour_q8(noise_gen_t *g, const noise_mix_t *m) {
  int32_t w, p, b;
  noise_raw_q8(g, &w, &p, &b);
  return MUL15(w, m->w) + MUL15(p, m->p) + MUL15(b, m->b);
}
