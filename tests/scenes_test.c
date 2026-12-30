/* SPDX-License-Identifier: GPL-3.0-only */
/* Scenes: every factory scene is valid and named, the keys map one to one onto white keys, empty slots and
 * corrupt data are told apart. */
#include <string.h>

#include "check.h"
#include "dsp/texture.h"
#include "ui/scenes.h"

int main(void) {
  for (int n = 0; n < SCENES; n++) {
    CHECK(scene_valid(&scene_factory[n]) && !scene_empty(&scene_factory[n]), "factory scene %d is not valid", n);
    size_t len = strlen(scene_factory_name[n]);
    CHECK(len > 0 && len <= SCENE_NAME, "factory scene %d has a name of %d characters", n, (int)len);
    for (int m = n + 1; m < SCENES; m++) {
      CHECK(strcmp(scene_factory_name[n], scene_factory_name[m]) != 0, "scenes %d and %d share a name", n, m);
      CHECK(memcmp(&scene_factory[n], &scene_factory[m], sizeof(scene_t)) != 0, "scenes %d and %d are the same sound", n, m);
    }
  }

  /* keys: a bijection onto white keys (F3 is key 0, MIDI 53: a key is white if its pitch class is) */
  for (int n = 0; n < SCENES; n++) {
    int k = scene_key(n);
    int pc = (53 + k) % 12;
    int white = pc == 0 || pc == 2 || pc == 4 || pc == 5 || pc == 7 || pc == 9 || pc == 11;
    CHECK(k >= 0 && k < 27 && white, "scene %d is on key %d, which is not a white key", n, k);
    CHECK(scene_of_key(k) == n, "key %d does not lead back to scene %d", k, n);
    if (n > 0) CHECK(k > scene_key(n - 1), "scene %d is not to the right of scene %d", n, n - 1);
  }
  int mapped = 0;
  for (int k = 0; k < 27; k++) mapped += scene_of_key(k) >= 0;
  CHECK(mapped == SCENES, "%d keys lead to a scene, not %d", mapped, SCENES);
  CHECK(scene_key(-1) == -1 && scene_key(SCENES) == -1, "keys out of range lead somewhere");

  /* empty slots and corrupt data */
  scene_t s;
  scene_clear(&s);
  CHECK(scene_empty(&s) && scene_valid(&s), "a cleared slot is not an empty valid slot");
  s = scene_factory[3];
  CHECK(!scene_empty(&s), "a factory scene reads as empty");
  scene_t bad[7];
  for (int i = 0; i < 7; i++) bad[i] = scene_factory[3];
  bad[0].colour = 129;
  bad[1].width = 101;
  bad[2].level = 101;
  bad[3].texture = TEX_COUNT; /* the first one that does not exist */
  bad[4].tex_amt = 101;
  bad[5].tone = 11;
  bad[6].pace = TEX_PACES;
  for (int i = 0; i < 7; i++) CHECK(!scene_valid(&bad[i]), "corrupt scene %d was accepted", i);
  bad[5].tone = -11;
  CHECK(!scene_valid(&bad[5]), "tone -11 was accepted");
  return checks_report("scenes_test");
}
