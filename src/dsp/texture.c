/* SPDX-License-Identifier: GPL-3.0-only */
#include "texture.h"

#define MUL15(a, b) ((int32_t)(((int64_t)(a) * (int64_t)(b) + 16384) >> 15))

/* Measured by `tests/run.sh --calibrate`: Q15 gains that bring each raw texture to NOISE_RMS. */
const int32_t texture_gain[TEX_COUNT] = {32768, 70690, 153593, 151306, 21490, 77729};

/* A one-pole low-pass on a Q8 state: a is Q15, 32768 passes everything. */
static int32_t lp(int32_t *s, int32_t x, int32_t a) {
  *s += MUL15(x - *s, a);
  return *s;
}

static uint32_t rnd(noise_gen_t *g) { return (uint32_t)(noise_white_q8(g) + 8388608) >> 9; } /* 0 .. 32767 */

void texture_init(texture_t *t, uint32_t seed) {
  noise_seed(&t->g[0], seed * 2654435761u + 7u);
  noise_seed(&t->g[1], seed * 2246822519u + 0x9E3779B9u);
  for (int c = 0; c < 2; c++) {
    for (int i = 0; i < 4; i++) {
      t->s[c][i] = 0;
    }
    t->env[c] = 0;
  }
  t->ph = 0;
  t->inc = 10820; /* a swell every 9 s */
  t->gust = 16384;
  t->gust_to = 16384;
  t->until = 1;
}

/* Triangle of a 32-bit phase, 0 .. 32767. */
static int32_t tri(uint32_t ph) {
  uint32_t u = ph >> 17; /* 0 .. 32767 */
  return (int32_t)(u < 16384 ? u * 2 : (32767 - u) * 2);
}

/* What is shared by the two channels, once a frame: the swell / hum phase and the gust. */
static void advance(texture_t *t, int kind) {
  uint32_t before = t->ph;
  t->ph += t->inc;
  if (kind == TEX_SEA && t->ph < before) {
    t->inc = 9000 + ((rnd(&t->g[0]) >> 3) * 3); /* each swell a little longer or shorter: 7 .. 11 s */
  }
  if (t->until-- == 0) {
    t->gust_to = (int32_t)rnd(&t->g[0]);
    t->until = 60000 + (rnd(&t->g[1]) << 3); /* every 1.4 .. 7 s */
  }
  t->gust += (t->gust_to - t->gust) >> 15;
  if (kind == TEX_FAN) {
    t->inc = 9740000u + (uint32_t)t->gust * 24; /* about 100 Hz, wandering a few Hz */
  }
}

static int32_t channel(texture_t *t, int kind, int c) {
  noise_gen_t *g = &t->g[c];
  int32_t *s = t->s[c];
  int32_t x = noise_white_q8(g);
  switch (kind) {
  case TEX_RAIN: { /* a steady hiss and drops: short, bright, random bursts */
    int32_t hp = x - lp(&s[0], x, 6000);
    int32_t hiss = hp >> 3;
    if ((uint32_t)(noise_white_q8(g) + 8388608) < 15250u) { /* ~40 drops a second */
      int32_t a = 6144 + (int32_t)(rnd(g) >> 2) + (int32_t)(rnd(g) >> 3);
      if (a > t->env[c]) {
        t->env[c] = a;
      }
    }
    t->env[c] -= t->env[c] >> 7;
    int32_t bright = x - lp(&s[1], x, 14000);
    return hiss + MUL15(bright, t->env[c]);
  }
  case TEX_SEA: { /* low rumble under a slow swell, the two sides a little out of step */
    int32_t y = lp(&s[1], lp(&s[0], x, 1500), 1500);
    int32_t sw = tri(t->ph + (uint32_t)c * 0x18000000u);
    sw = MUL15(sw, sw);
    return MUL15(y, 12000 + MUL15(sw, 20768));
  }
  case TEX_WIND: { /* a band of noise whose pitch and strength follow the gusts */
    int32_t a = 900 + MUL15(t->gust, 3600);
    int32_t y = lp(&s[1], lp(&s[0], x, a), a);
    return MUL15(y, 24000 - MUL15(t->gust, 9000));
  }
  case TEX_FAN: { /* a steady airy hiss and a hum at the blade rate */
    int32_t air = lp(&s[0], x, 9000);
    /* the state is kept on the 16-bit scale and scaled up after: folded into one constant, the centring
     * would be -4194304 (0xffc00000), which the FM-1 build refuses (it lies in the chip ROM) */
    int32_t hum = lp(&s[1], tri(t->ph + (uint32_t)c * 0x04000000u) - 16384, 4000) * 256;
    return air + (hum >> 1);
  }
  default: { /* TEX_FIRE: a low rumble and crackles */
    int32_t rumble = lp(&s[1], lp(&s[0], x, 500), 500);
    if ((uint32_t)(noise_white_q8(g) + 8388608) < 6700u) { /* ~18 crackles a second */
      int32_t r = (int32_t)rnd(g);
      int32_t a = 2500 + MUL15(r, r);
      if (a > t->env[c]) {
        t->env[c] = a;
      }
    }
    t->env[c] -= t->env[c] >> 6;
    int32_t bright = x - lp(&s[2], x, 12000);
    return rumble * 2 + MUL15(bright, t->env[c]);
  }
  }
}

void texture_raw(texture_t *t, int kind, int32_t *l, int32_t *r) {
  advance(t, kind);
  *l = channel(t, kind, 0);
  *r = channel(t, kind, 1);
}

void texture_frame(texture_t *t, int kind, int32_t *l, int32_t *r) {
  if (kind <= TEX_NONE || kind >= TEX_COUNT) {
    *l = *r = 0;
    return;
  }
  texture_raw(t, kind, l, r);
  *l = MUL15(*l, texture_gain[kind]);
  *r = MUL15(*r, texture_gain[kind]);
}
