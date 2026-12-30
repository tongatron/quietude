/* SPDX-License-Identifier: GPL-3.0-only */
#include "scenes.h"

#include "../dsp/noise.h"
#include "../dsp/texture.h"
#include "../dsp/tone.h"

/* colour, width, level, texture, amount, tone, pace. Chosen by reasoning, not by ear: to be tuned on the FM-1. */
const scene_t scene_factory[SCENES] = {
    {NOISE_COLOUR_WHITE, 100, 70, TEX_NONE, 0, 0, 0},
    {NOISE_COLOUR_PINK, 100, 70, TEX_NONE, 0, 0, 0},
    {NOISE_COLOUR_BROWN, 100, 70, TEX_NONE, 0, 0, 0},
    {56, 100, 70, TEX_RAIN, 70, 0, 0},
    {100, 100, 70, TEX_SEA, 75, -2, 0},
    {90, 100, 70, TEX_WIND, 70, -1, 0},
    {40, 80, 70, TEX_FAN, 60, 0, 0},
    {110, 100, 70, TEX_FIRE, 60, -2, 0},
};

const char scene_factory_name[SCENES][SCENE_NAME + 1] = {"WHITE", "PINK", "BROWN", "RAIN", "SEA", "WIND", "FAN", "FIRE"};

int scene_empty(const scene_t *s) { return s->colour == SCENE_EMPTY; }

void scene_clear(scene_t *s) {
  s->colour = SCENE_EMPTY;
  s->width = 100;
  s->level = 70;
  s->texture = TEX_NONE;
  s->tex_amt = 0;
  s->tone = 0;
  s->pace = 0;
}

int scene_valid(const scene_t *s) {
  if (scene_empty(s)) {
    return 1;
  }
  return s->colour <= NOISE_COLOUR_BROWN && s->width <= 100 && s->level <= 100 && s->texture < TEX_COUNT && s->tex_amt <= 100 &&
         s->tone >= -TONE_STEPS && s->tone <= TONE_STEPS && s->pace < TEX_PACES;
}

/* The white keys from F3: F G A B C D E F (keys 0 2 4 6 7 9 11 12) */
static const int8_t WHITE[SCENES] = {0, 2, 4, 6, 7, 9, 11, 12};

int scene_key(int n) { return n >= 0 && n < SCENES ? WHITE[n] : -1; }

int scene_of_key(int key) {
  for (int n = 0; n < SCENES; n++) {
    if (WHITE[n] == key) {
      return n;
    }
  }
  return -1;
}
