/* SPDX-License-Identifier: GPL-3.0-only */
/* Quietude engine: stereo noise with colour, stereo width, level, a DC blocker and a soft clip.
 * engine_render() is what audio() calls. Integer only and free of platform headers, like noise.h. */
#ifndef QUIETUDE_ENGINE_H
#define QUIETUDE_ENGINE_H
#include <stdint.h>

#include "noise.h"
#include "texture.h"
#include "tone.h"

/* What the control side asks for. audio() glides to it: no knob turn can click. */
typedef struct {
  int32_t colour;    /* 0 white .. 64 pink .. 128 brown */
  int32_t width_q15; /* 0 mono .. 32768 full stereo (two independent noises) */
  int32_t gain_q15;  /* 0 .. 32768 (1.0): the noise is -15 dBFS RMS at 1.0 */
  int32_t texture;   /* TEX_NONE, or a texture mixed in with the noise */
  int32_t texture_q15; /* how much of it: 0 only noise .. 32768 only texture (equal power in between) */
  int32_t tone;      /* -TONE_STEPS (dark) .. 0 (as it is) .. +TONE_STEPS (bright) */
  int32_t pace;      /* womb, train: 0 as designed .. TEX_PACES - 1 slowest; taken up at the next beat */
} engine_params_t;

#define ENGINE_TAP_LEN 512 /* power of two */

typedef struct {
  noise_gen_t l, r;
  int32_t colour_q8; /* where audio() is now, gliding to params.colour */
  int32_t width_q15;
  int32_t gain_q15;
  texture_t tex;
  int32_t tex_kind; /* the texture sounding now; it changes only while its amount is 0 */
  int32_t tex_amt;  /* gliding to params.texture_q15 */
  int32_t tone_q10; /* gliding to params.tone, in Q10 steps */
  int32_t tone_lp[2];
  int32_t dc_x1[2], dc_y1[2]; /* DC blocker states, Q8 */
  /* a copy of the last output samples (left, 16-bit scale) for the screen's spectrum.
   * Written by audio(), read by loop(): a torn sample only blurs a display. */
  int16_t tap[ENGINE_TAP_LEN];
  volatile uint32_t tap_pos; /* total samples written; the newest is tap[(tap_pos - 1) % LEN] */
} engine_t;

void engine_init(engine_t *e, uint32_t seed);

/* Render `frames` stereo frames and ADD them to out (L R L R ..., +-32767), as foma's audio() wants. */
void engine_render(engine_t *e, const engine_params_t *p, int32_t *out, uint32_t frames);

/* The pieces engine_render is made of, public so the tests can look at each. */
int32_t engine_approach(int32_t cur, int32_t target, int shift); /* one step of a glide, reaches target exactly */
int32_t engine_soft_clip(int32_t x);                              /* 16-bit scale in and out, never beyond +-32767 */

#endif
