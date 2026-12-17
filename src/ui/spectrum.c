/* SPDX-License-Identifier: GPL-3.0-only */
#include "spectrum.h"

#include "spectrum_tables.h"

/* The bottom of the display: a bar is 0 when its power is 16 dB above one LSB of the scaled FFT. A
 * full-scale sine in a bin comes out about 78 dB, so the 64 steps cover 16 .. 80 dB. */
#define FLOOR_DB 16
/* spectrum_power keeps |X|^2 / 16 so that a sum of bins fits 32 bits; that is 12 dB to put back */
#define SCALE_DB 12

static int32_t re[SPEC_N], im[SPEC_N];

static unsigned bit_reverse8(unsigned v) {
  unsigned r = 0;
  for (int i = 0; i < 8; i++) {
    r = (r << 1) | ((v >> i) & 1u);
  }
  return r;
}

/* In-place radix-2 FFT, decimation in time, each stage halved so nothing can overflow: the result is
 * the true transform divided by SPEC_N. */
static void fft(void) {
  for (unsigned len = 2; len <= SPEC_N; len <<= 1) {
    unsigned step = SPEC_N / len, half = len / 2;
    for (unsigned i = 0; i < SPEC_N; i += len) {
      for (unsigned k = 0; k < half; k++) {
        unsigned idx = k * step;
        int32_t wr = SPEC_COS[idx], wi = -SPEC_COS[(idx + SPEC_N - SPEC_N / 4) % SPEC_N];
        unsigned a = i + k, b = i + k + half;
        int32_t tr = (re[b] * wr - im[b] * wi) >> 15, ti = (re[b] * wi + im[b] * wr) >> 15;
        re[b] = (re[a] - tr) >> 1;
        im[b] = (im[a] - ti) >> 1;
        re[a] = (re[a] + tr) >> 1;
        im[a] = (im[a] + ti) >> 1;
      }
    }
  }
}

void spectrum_power(const int16_t *x, uint32_t power[SPEC_BARS]) {
  for (unsigned i = 0; i < SPEC_N; i++) {
    int32_t hann = (32768 - SPEC_COS[i]) >> 1; /* 0 .. 32767 */
    unsigned j = bit_reverse8(i);
    re[j] = (x[i] * hann) >> 15;
    im[j] = 0;
  }
  fft();
  for (int b = 0; b < SPEC_BARS; b++) {
    uint32_t sum = 0;
    for (int k = SPEC_EDGE[b]; k < SPEC_EDGE[b + 1]; k++) {
      sum += ((uint32_t)(re[k] * re[k]) + (uint32_t)(im[k] * im[k])) >> 4;
    }
    power[b] = (uint32_t)(((uint64_t)sum * SPEC_RECIP[b]) >> 16);
  }
}

/* log2 of x in Q8, the mantissa taken as linear (error under 0.09 octave, 0.26 dB). x must not be 0. */
static int32_t log2_q8(uint32_t x) {
  int n = 0;
  for (uint32_t t = x; t >>= 1;) {
    n++;
  }
  uint32_t m = n >= 8 ? x >> (n - 8) : x << (8 - n); /* 256 .. 511 */
  return n * 256 + (int32_t)(m - 256);
}

int spectrum_height(uint32_t power) {
  if (power == 0) {
    return 0;
  }
  int32_t db = (log2_q8(power) * 771) >> 16; /* x 3.0117 / 256: power in dB */
  db += SCALE_DB - FLOOR_DB;
  return db < 0 ? 0 : db > SPEC_H ? SPEC_H : db;
}

void spectrum_analyse(const int16_t *x, uint8_t height[SPEC_BARS]) {
  uint32_t power[SPEC_BARS];
  spectrum_power(x, power);
  for (int b = 0; b < SPEC_BARS; b++) {
    height[b] = (uint8_t)spectrum_height(power[b]);
  }
}
