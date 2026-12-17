/* SPDX-License-Identifier: GPL-3.0-only */
#include "tone.h"

#define MUL15(a, b) ((int32_t)(((int64_t)(a) * (int64_t)(b) + 16384) >> 15))

/* Low-pass coefficients (Q15) for the dark side, step 0 .. 10: a = 1 - exp(-2 pi fc / 44100) for the corners
 * fc = (none), 12 k, 7 k, 4.2 k, 2.6 k, 1.7 k, 1.1 k, 750, 520, 380, 280 Hz. */
static const int32_t dark_a[TONE_STEPS + 1] = {32768, 26900, 20700, 14700, 10100, 7050, 4750, 3300, 2340, 1730, 1280};

#define SHELF_A 4400      /* the bright side's corner, ~940 Hz */
#define SHELF_G_MAX 49152 /* 1.5: the treble is 2.5 times, +8 dB, at step 10 */

/* Measured by `tests/run.sh --calibrate`: Q15 gains that keep the level through the range, white, pink, brown. */
const int32_t tone_comp[TONE_COLOURS][2 * TONE_STEPS + 1] = {
    {234378, 200267, 170990, 142648, 117376, 94440, 76789, 60938, 48220, 39263, 32768, 28981, 25965, 23508, 21469, 19752, 18286, 17021, 15919, 14949, 14090},
    {77558, 73292, 69315, 65035, 60633, 55834, 51293, 46220, 41089, 36606, 32768, 29673, 27089, 24877, 22971, 21318, 19873, 18603, 17478, 16477, 15580},
    {48726, 46702, 44904, 43090, 41368, 39649, 38149, 36587, 35096, 33817, 32768, 30917, 29248, 27673, 26199, 24829, 23561, 22390, 21308, 20310, 19389},
    {38578, 37820, 37165, 36517, 35914, 35320, 34802, 34253, 33710, 33222, 32768, 31937, 31081, 30203, 29316, 28430, 27553, 26693, 25854, 25039, 24252},
    {33872, 33557, 33323, 33129, 32985, 32877, 32809, 32758, 32724, 32701, 32768, 32587, 32480, 32361, 32231, 32091, 31941, 31782, 31613, 31436, 31251}};

static int32_t lerp(int32_t v0, int32_t v1, int32_t frac_q10) { return v0 + (int32_t)(((int64_t)(v1 - v0) * frac_q10) >> 10); }

/* The compensation of one step, between the colour anchors (every 32 colour steps). */
static int32_t comp_at(int idx, int32_t colour_q8) {
  int32_t c = colour_q8 < 0 ? 0 : colour_q8 > 128 * 256 ? 128 * 256 : colour_q8;
  int32_t k = c >> 13, k2 = k < TONE_COLOURS - 1 ? k + 1 : k; /* 8192 = 32 colour steps in Q8 */
  return lerp(tone_comp[k][idx], tone_comp[k2][idx], (c & 8191) >> 3);
}

void tone_coefs(int32_t pos_q10, int32_t colour_q8, tone_coefs_t *c) {
  int32_t lim = TONE_STEPS * TONE_ONE;
  pos_q10 = pos_q10 < -lim ? -lim : pos_q10 > lim ? lim : pos_q10;
  int32_t mag = pos_q10 < 0 ? -pos_q10 : pos_q10;
  int32_t i = mag >> 10, frac = mag & (TONE_ONE - 1), j = i < TONE_STEPS ? i + 1 : i;
  int32_t side = pos_q10 < 0 ? -1 : 1;
  c->comp = lerp(comp_at(TONE_STEPS + side * i, colour_q8), comp_at(TONE_STEPS + side * j, colour_q8), frac);
  if (pos_q10 < 0) {
    c->a = lerp(dark_a[i], dark_a[j], frac);
    c->g = 0;
  } else {
    c->a = 32768;
    c->g = (mag * (SHELF_G_MAX / TONE_STEPS)) >> 10; /* no division on the FM-1: SHELF_G_MAX / TONE_STEPS is a constant */
  }
}

int32_t tone_process(int32_t *lp, int32_t x, const tone_coefs_t *c) {
  int32_t y;
  if (c->g > 0) { /* the shelf: the sound plus g times what is above the corner */
    *lp += MUL15(x - *lp, SHELF_A);
    y = x + MUL15(x - *lp, c->g);
  } else if (c->a < 32768) { /* the low-pass */
    *lp += MUL15(x - *lp, c->a);
    y = *lp;
  } else {
    *lp = x; /* centred: nothing is changed, and the state follows so a move starts from here */
    return x;
  }
  return MUL15(y, c->comp);
}
