/* SPDX-License-Identifier: GPL-3.0-only */
#include "engine.h"

#define MUL15(a, b) ((int32_t)(((int64_t)(a) * (int64_t)(b) + 16384) >> 15))

/* One step of a glide: cur moves a 2^-shift part of the way to target, at least 1 so it arrives. */
int32_t engine_approach(int32_t cur, int32_t target, int shift) {
  int32_t d = target - cur, step = d >> shift;
  if (step == 0) {
    step = (d > 0) - (d < 0);
  }
  return cur + step;
}

/* Linear up to 24575 (0.75 of full scale), then a quadratic knee that arrives at 32767 with slope 0
 * (input 40958 and beyond all give 32767). Smooth, so a rare peak is rounded, never clipped hard. */
int32_t engine_soft_clip(int32_t x) {
  const int32_t knee = 24575, span = 8192;
  int32_t a = x < 0 ? -x : x;
  if (a > knee) {
    int32_t u = a - knee;
    a = u >= 2 * span ? knee + span : knee + u - ((u * u) >> 15);
  }
  return x < 0 ? -a : a;
}

void engine_init(engine_t *e, uint32_t seed) {
  noise_seed(&e->l, seed * 2654435761u + 1u);
  noise_seed(&e->r, seed * 2246822519u + 0x85EBCA6Bu);
  e->colour_q8 = NOISE_COLOUR_PINK * NOISE_ONE;
  e->width_q15 = 32768;
  e->gain_q15 = 0;
  texture_init(&e->tex, seed ^ 0xA5A5A5A5u);
  e->tex_kind = TEX_NONE;
  e->tex_amt = 0;
  e->tone_q10 = 0;
  e->tone_lp[0] = e->tone_lp[1] = 0;
  for (int i = 0; i < 2; i++) {
    e->dc_x1[i] = e->dc_y1[i] = 0;
  }
  for (int i = 0; i < ENGINE_TAP_LEN; i++) {
    e->tap[i] = 0;
  }
  e->tap_pos = 0;
}

/* A one-pole high-pass at 6.9 Hz (pole 1 - 2^-10), Q8. Brown noise has a lot of energy below 20 Hz that
 * no speaker plays and that only eats headroom; this takes it, and any DC, out. */
static int32_t dc_block(engine_t *e, int ch, int32_t x) {
  int32_t y = x - e->dc_x1[ch] + e->dc_y1[ch] - ((e->dc_y1[ch] + 512) >> 10);
  e->dc_x1[ch] = x;
  e->dc_y1[ch] = y;
  return y;
}

static int32_t clamp(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }

void engine_render(engine_t *e, const engine_params_t *p, int32_t *out, uint32_t frames) {
  const int32_t colour_t = clamp(p->colour, 0, NOISE_COLOUR_BROWN) * NOISE_ONE;
  const int32_t width_t = clamp(p->width_q15, 0, 32768);
  const int32_t gain_t = clamp(p->gain_q15, 0, 32768);
  const int32_t want = clamp(p->texture, TEX_NONE, TEX_COUNT - 1);
  const int32_t tone_t = clamp(p->tone, -TONE_STEPS, TONE_STEPS) * TONE_ONE;
  const int32_t amt_t = want == e->tex_kind ? clamp(p->texture_q15, 0, 32768) : 0; /* another texture: fade this one out first */
  uint32_t pos = e->tap_pos;
  if (want == e->tex_kind) {
    texture_set_pace(&e->tex, p->pace); /* a texture on its way out keeps its own */
  }

  for (uint32_t i = 0; i < frames; i++) {
    e->colour_q8 = engine_approach(e->colour_q8, colour_t, 10); /* 23 ms glides: no zipper noise */
    e->width_q15 = engine_approach(e->width_q15, width_t, 9);
    e->gain_q15 = engine_approach(e->gain_q15, gain_t, 9);
    e->tex_amt = engine_approach(e->tex_amt, amt_t, 12); /* 93 ms */
    if (e->tex_amt == 0 && e->tex_kind != want) {
      e->tex_kind = want;
      texture_start(&e->tex, want, p->pace);
    }
    e->tone_q10 = engine_approach(e->tone_q10, tone_t, 11); /* 46 ms */

    noise_mix_t mix;
    noise_mix_for(e->colour_q8, &mix);
    int32_t nl = noise_colour_q8(&e->l, &mix), nr = noise_colour_q8(&e->r, &mix);
    if (e->tex_kind != TEX_NONE && e->tex_amt > 0) {
      /* equal power: noise cos-ish, texture sin-ish (1 - a^2 and a (2 - a); within 0.5 dB of constant) */
      int32_t a = e->tex_amt, gn = 32768 - MUL15(a, a), gt = MUL15(a, 65536 - a), tl, tr;
      texture_frame(&e->tex, e->tex_kind, &tl, &tr);
      nl = MUL15(nl, gn) + MUL15(tl, gt);
      nr = MUL15(nr, gn) + MUL15(tr, gt);
    }
    int32_t l = dc_block(e, 0, nl);
    int32_t r = dc_block(e, 1, nr);
    if (e->tone_q10 != 0) {
      tone_coefs_t tc;
      tone_coefs(e->tone_q10, e->colour_q8, &tc);
      l = tone_process(&e->tone_lp[0], l, &tc);
      r = tone_process(&e->tone_lp[1], r, &tc);
    } else {
      e->tone_lp[0] = l, e->tone_lp[1] = r; /* the filters follow, so leaving the centre starts from here */
    }

    /* Width by mid/side. The two noises are not correlated, so mid and side carry half the power each;
     * the mid gain sqrt(2 - w^2) (here sqrt(2) - 0.41421 w^2, within 0.15 dB) keeps the total power the
     * same from full stereo (w = 1, gain 1) to mono (w = 0, gain sqrt(2)). */
    int32_t mid = (l + r) >> 1;
    int32_t side = MUL15((l - r) >> 1, e->width_q15);
    mid = MUL15(mid, 46341 - MUL15(13573, MUL15(e->width_q15, e->width_q15)));

    int32_t ol = engine_soft_clip((MUL15(mid + side, e->gain_q15) + 128) >> 8);
    int32_t orr = engine_soft_clip((MUL15(mid - side, e->gain_q15) + 128) >> 8);
    out[2 * i] += ol;
    out[2 * i + 1] += orr;
    e->tap[pos & (ENGINE_TAP_LEN - 1)] = (int16_t)ol;
    pos++;
  }
  e->tap_pos = pos;
}
