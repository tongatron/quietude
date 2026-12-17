/* SPDX-License-Identifier: GPL-3.0-only */
/* The screen's animations: they stay inside the band, the sine is a sine, the fire burns with fuel and dies without. */
#include "check.h"
#include "ui/viz.h"
#include <math.h>
#include <stdlib.h>

int main(void) {
  for (int p = 0; p < 256; p++) {
    double want = 127.0 * sin(p * 2.0 * M_PI / 256.0);
    CHECK(abs(viz_sin(p) - (int)lround(want)) <= 1, "sin(%d) = %d, want %.1f", p, viz_sin(p), want);
    CHECK(viz_sin(p) == -viz_sin(p + 128), "sin is not odd at %d", p);
  }

  for (int amp = 0; amp <= 40; amp += 4) {
    int lo = 99, hi = -99;
    for (uint32_t t = 0; t < 600; t++) {
      for (int c = 0; c < VIZ_COLS; c++) {
        int y = viz_wave_y(c, t, amp);
        lo = y < lo ? y : lo, hi = y > hi ? y : hi;
      }
    }
    CHECK(lo >= 2 && hi <= VIZ_H - 4, "sea amp %d leaves the band: %d..%d", amp, lo, hi);
    if (amp == 0) {
      CHECK(lo == hi, "a flat sea is not flat: %d..%d", lo, hi);
    }
    if (amp == 40) {
      CHECK(hi - lo > 30, "a big swell only moves %d rows", hi - lo);
    }
  }

  uint32_t rng = 12345;
  for (int horizontal = 0; horizontal < 2; horizontal++) {
    viz_drop_t d[VIZ_DROPS];
    for (int i = 0; i < VIZ_DROPS; i++) viz_drop_init(&d[i], &rng, horizontal);
    int bad = 0, respawn = 0;
    for (int step = 0; step < 5000; step++) {
      for (int i = 0; i < VIZ_DROPS; i++) {
        int before = horizontal ? d[i].x : d[i].y;
        viz_drop_step(&d[i], &rng, horizontal, step % 9);
        int after = horizontal ? d[i].x : d[i].y;
        respawn += after < before;
        bad += d[i].x < -40 || d[i].x >= VIZ_W + 20 || d[i].y < -8 || d[i].y >= VIZ_H + 20 || d[i].len < 4;
      }
    }
    CHECK(bad == 0, "%s: %d drops out of bounds", horizontal ? "wind" : "rain", bad);
    CHECK(respawn > 1000, "%s: drops do not come back (%d)", horizontal ? "wind" : "rain", respawn);
  }

  uint8_t heat[VIZ_FW * VIZ_FH] = {0};
  for (int i = 0; i < 200; i++) viz_fire_step(heat, &rng, 100);
  long bottom = 0, mid = 0, top = 0;
  for (int x = 0; x < VIZ_FW; x++) {
    bottom += heat[(VIZ_FH - 1) * VIZ_FW + x], mid += heat[(VIZ_FH / 2) * VIZ_FW + x], top += heat[x];
  }
  printf("  fire at full fuel, mean heat: bottom %ld mid %ld top %ld\n", bottom / VIZ_FW, mid / VIZ_FW, top / VIZ_FW);
  CHECK(bottom > mid && mid > top, "the fire is not hottest at the bottom");
  CHECK(mid / VIZ_FW > 25, "the flames do not reach the middle (%ld)", mid / VIZ_FW);
  CHECK(top / VIZ_FW < 25, "the flames fill the whole band (%ld)", top / VIZ_FW);
  for (int i = 0; i < 200; i++) viz_fire_step(heat, &rng, 0);
  int left = 0;
  for (int i = 0; i < VIZ_FW * VIZ_FH; i++) left |= heat[i];
  CHECK(left == 0, "the fire does not die with no fuel");
  uint8_t half[VIZ_FW * VIZ_FH] = {0};
  for (int i = 0; i < 200; i++) viz_fire_step(half, &rng, 30);
  long hm = 0;
  for (int x = 0; x < VIZ_FW; x++) hm += half[(VIZ_FH / 2) * VIZ_FW + x];
  CHECK(hm < mid, "less fuel does not mean a lower fire");
  return checks_report("viz_test");
}
