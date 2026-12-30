/* SPDX-License-Identifier: GPL-3.0-only */
/* Scenes: a sound you can come back to. Eight of the factory's and eight of the user's, on the first eight
 * white keys. A scene is the sound's settings (colour, width, level, texture, tone, pace); the sleep timer is not
 * part of it. Integer, no platform headers, tested by tests/scenes_test.c. */
#ifndef QUIETUDE_SCENES_H
#define QUIETUDE_SCENES_H
#include <stdint.h>

#define SCENES 8      /* in each bank */
#define SCENE_NAME 6  /* characters in a factory name */
#define SCENE_EMPTY 255

typedef struct {
  uint8_t colour;  /* 0 .. 128, or SCENE_EMPTY for an unused user slot */
  uint8_t width;   /* 0 .. 100 */
  uint8_t level;   /* 0 .. 100 */
  uint8_t texture; /* TEX_NONE .. TEX_THUNDER */
  uint8_t tex_amt; /* 0 .. 100 */
  int8_t tone;     /* -TONE_STEPS .. TONE_STEPS */
  uint8_t pace;    /* womb, train: 0 as designed .. TEX_PACES - 1 slowest; 0 for the others */
} scene_t;

extern const scene_t scene_factory[SCENES];
extern const char scene_factory_name[SCENES][SCENE_NAME + 1];

int scene_valid(const scene_t *s);  /* every field in range (an empty slot is valid) */
int scene_empty(const scene_t *s);
void scene_clear(scene_t *s);       /* make it an empty slot */

/* The first white keys of the keyboard (key 0 is F3): the key index of scene n, and the scene of a key (-1: none). */
int scene_key(int n);
int scene_of_key(int key);

#endif
