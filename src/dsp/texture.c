/* SPDX-License-Identifier: GPL-3.0-only */
#include "texture.h"

#define MUL15(a, b) ((int32_t)(((int64_t)(a) * (int64_t)(b) + 16384) >> 15))

/* Measured by `tests/run.sh --calibrate`: Q15 gains that bring each raw texture to NOISE_RMS. */
const int32_t texture_gain[TEX_COUNT] = {32768, 70690, 153593, 151306, 21490, 77729, 39674, 102259, 57382, 70498, 54358};

/* 256 * 100 / TEX_PACE_PCT(step), rounded */
const uint16_t texture_stretch[TEX_PACES] = {256, 284, 320, 366, 427, 512, 640};

/* Measured by `tests/run.sh --calibrate`: fewer beats carry less power, this gives it back (Q15; womb, train). */
const int32_t texture_pace_gain[2][TEX_PACES] = {
    {32768, 33389, 33755, 34236, 34749, 35210, 35755},
    {32768, 32931, 33125, 33308, 33506, 33699, 33896},
};

int texture_has_pace(int kind) { return kind == TEX_WOMB || kind == TEX_TRAIN; }

void texture_set_pace(texture_t *t, int32_t pace) { t->pace = pace < 0 ? 0 : pace >= TEX_PACES ? TEX_PACES - 1 : pace; }

void texture_start(texture_t *t, int kind, int32_t pace) {
  texture_set_pace(t, pace);
  if (texture_has_pace(kind)) {
    t->beat = 0, t->cycle = 4410; /* the first beat after 0.1 s, when the texture has faded in enough to hear it */
    t->thump = t->thump_env = t->thump_dc = 0;
    t->pace_g = texture_pace_gain[kind == TEX_TRAIN][t->pace]; /* nothing sounds yet: no glide needed */
  }
}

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
  t->fq[0] = t->fq[1] = 4000;
  t->beat = 0, t->cycle = 37000, t->hit = 0;
  t->pace = 0, t->stretch = 256, t->pace_g = 32768;
  t->thump = t->thump_env = t->thump_dc = 0;
  for (int i = 0; i < TEX_CRICKET_N; i++) {
    t->cr_ph[i] = 0, t->cr_g[i] = 0, t->cr_on[i] = 0, t->cr_n[i] = 0;
    t->cr_t[i] = 2000u + (uint32_t)i * 9000u; /* they do not start together */
  }
  t->boom = t->boom_pk = 0;
  t->boom_wait = 352800; /* the first thunder after 8 s, so it is heard */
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
  t->hit = 0;
  if (kind == TEX_WOMB) { /* a heartbeat about 70 a minute: lub, and dub 0.27 s later. A slower heart rests longer: lub to dub stays */
    if (++t->beat >= t->cycle) {
      t->beat = 0;
      t->stretch = texture_stretch[t->pace];
      t->cycle = ((35000 + (rnd(&t->g[0]) >> 3)) * t->stretch) >> 8; /* 0.79 .. 0.89 s at step 0: never quite a metronome */
    }
    if (t->beat == 0 || t->beat == 12000) {
      t->thump_env = t->beat == 0 ? 32767 : 21000;
      t->ph = 0x40000000u; /* the tone starts at its zero */
    }
    t->ph += 4382750u; /* 45 Hz */
    t->thump_env -= t->thump_env >> 11;
    int32_t tone = MUL15(tri(t->ph) - 16384, t->thump_env);
    t->thump += MUL15(tone - t->thump, 2500); /* rounds the triangle's corners off */
    t->thump_dc += (t->thump * 256 - t->thump_dc + 256) >> 9; /* Q8, rounded: a decaying tone is not centred, take its mean out */
  }
  if (kind == TEX_TRAIN) { /* the wheels of a car over a rail joint: ta-dum, ... ta-dum, about once a second. A slower train stretches it all */
    if (++t->beat >= t->cycle) {
      t->beat = 0;
      t->stretch = texture_stretch[t->pace];
      t->cycle = ((40000 + ((uint32_t)t->gust >> 3)) * t->stretch) >> 8; /* the speed drifts a little with the gust */
    }
    uint32_t half = (20000u * t->stretch) >> 8, dum = (5500u * t->stretch) >> 8;
    t->hit = t->beat == 0 || t->beat == half ? 32767 : t->beat == dum || t->beat == half + dum ? 24000 : 0;
  }
  if (kind == TEX_CRICKETS) { /* each chirps 3 or 4 pulses of 14 ms, 29 a second, then rests 0.3 .. 1.4 s */
    static const uint32_t INC[TEX_CRICKET_N] = {418783345u, 477218335u, 448000840u, 506435830u}; /* 4.3, 4.9 | 4.6, 5.2 kHz */
    for (int i = 0; i < TEX_CRICKET_N; i++) {
      t->cr_ph[i] += INC[i];
      if (t->cr_t[i]-- == 0) {
        if (t->cr_on[i]) {
          t->cr_on[i] = 0, t->cr_t[i] = 900;
        } else if (t->cr_n[i] > 0) {
          t->cr_on[i] = 1, t->cr_t[i] = 600, t->cr_n[i]--;
        } else {
          uint32_t r = rnd(&t->g[i & 1]);
          t->cr_t[i] = 13000u + r + (r >> 1);
          t->cr_n[i] = (uint8_t)(3 + (r & 1));
        }
      }
      t->cr_g[i] += ((t->cr_on[i] ? 32767 : 0) - t->cr_g[i]) >> 6; /* 1.5 ms edges: no clicks */
    }
  }
  if (kind == TEX_THUNDER) { /* a far rumble every 20 .. 60 s: rises in 0.2 s, dies away over seconds */
    if (t->boom_wait-- == 0) {
      uint32_t r = rnd(&t->g[0]);
      t->boom_pk = 14000 + (int32_t)(r >> 1);
      t->boom_wait = 882000u + r * 54u;
    }
    if (t->boom_pk) {
      t->boom += (t->boom_pk - t->boom) >> 13;
      if (t->boom >= t->boom_pk - (t->boom_pk >> 4)) {
        t->boom_pk = 0;
      }
    } else {
      t->boom -= t->boom >> 17;
    }
  }
}

/* The steady hiss and the drops of rain: on s[0], s[1] and env, for TEX_RAIN and TEX_THUNDER */
static int32_t rain(texture_t *t, int c, int32_t x) {
  noise_gen_t *g = &t->g[c];
  int32_t *s = t->s[c];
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

static int32_t channel(texture_t *t, int kind, int c) {
  noise_gen_t *g = &t->g[c];
  int32_t *s = t->s[c];
  int32_t x = noise_white_q8(g);
  switch (kind) {
  case TEX_RAIN: /* a steady hiss and drops: short, bright, random bursts */
    return rain(t, c, x);
  case TEX_THUNDER: { /* rain, and now and then a far rumble under it */
    int32_t rumble = lp(&s[3], lp(&s[2], x, 700), 700); /* ~150 Hz and below */
    return rain(t, c, x) + MUL15(rumble, t->boom) * 3;
  }
  case TEX_STREAM: { /* a busy rush and bubbles: short ringing blips whose pitch rises, ~120 a second a side */
    int32_t rush = lp(&s[0], x, 7000) - lp(&s[1], x, 700); /* ~150 Hz .. 1.7 kHz */
    if ((uint32_t)(noise_white_q8(g) + 8388608) < 45650u) {
      int32_t r = (int32_t)rnd(g);
      t->env[c] = 8000 + (r >> 1);
      t->fq[c] = 2300 + MUL15((int32_t)rnd(g), 9200); /* ~500 Hz .. 2.5 kHz */
    }
    t->env[c] -= t->env[c] >> 8;
    if (t->fq[c] < 14000) {
      t->fq[c] += t->fq[c] >> 11; /* a bubble's pitch rises as it closes */
    }
    int32_t f = t->fq[c], exc = MUL15(x, t->env[c]); /* a state-variable filter rung by the burst: s[2] low, s[3] band */
    s[2] += MUL15(s[3], f);
    int32_t high = exc - s[2] - MUL15(s[3], 2000);
    s[3] += MUL15(high, f);
    return (rush >> 1) + (s[3] >> 1);
  }
  case TEX_WOMB: { /* a deep whoosh that swells with each beat, and the heartbeat's low thump in the middle */
    int32_t rumble = lp(&s[1], lp(&s[0], x, 400), 400);
    return MUL15(rumble, 24000 + (t->thump_env >> 2)) * 2 + (t->thump * 256 - t->thump_dc) / 2;
  }
  case TEX_TRAIN: { /* the low body of the train, and the clack of the wheels on the joints */
    if (t->hit && t->hit > t->env[c]) {
      t->env[c] = t->hit;
    }
    t->env[c] -= t->env[c] >> 9;
    int32_t body = lp(&s[1], lp(&s[0], x, 900), 900);
    int32_t clack = lp(&s[2], x, 9000) - lp(&s[3], x, 1500);
    return body * 2 + MUL15(clack, t->env[c]) + (MUL15(clack, t->env[c]) >> 1);
  }
  case TEX_CRICKETS: { /* two crickets a side, near and far, over a dark, quiet night air */
    int32_t air = lp(&s[0], x, 1200);
    int a = c * 2, b = a + 1;
    int32_t tone = MUL15(tri(t->cr_ph[a]) - 16384, t->cr_g[a]) + (MUL15(tri(t->cr_ph[b]) - 16384, t->cr_g[b]) >> 1);
    return air + tone * 96;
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
  if (!texture_has_pace(kind)) {
    t->pace_g = 32768;
    return;
  }
  int32_t d = texture_pace_gain[kind == TEX_TRAIN][t->pace] - t->pace_g;
  t->pace_g += (d >> 12) + (d > 0 && d < 4096); /* at least 1 a sample, so it arrives: under 0.1 s, no click */
  if (t->pace_g != 32768) {
    *l = MUL15(*l, t->pace_g);
    *r = MUL15(*r, t->pace_g);
  }
}
