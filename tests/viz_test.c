/* SPDX-License-Identifier: GPL-3.0-only */
/* The screen's animations: they stay inside the band, the sine is a sine, the fire burns with fuel and dies without. */
#ifndef M_PI
#define M_PI 3.14159265358979323846 /* strict C99 on Linux does not have it */
#endif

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

  static const int heights[2] = {VIZ_H, VIZ_HMAX};
  uint32_t rng = 12345;
  for (int hi_ = 0; hi_ < 2; hi_++) {
    int h = heights[hi_], fh = h / 4;
    for (int amp = 0; amp <= h * 5 / 8; amp += 4) {
      int lo = 9999, hi = -9999;
      for (uint32_t t = 0; t < 600; t++) {
        for (int c = 0; c < VIZ_COLS; c++) {
          int y = viz_wave_y(c, t, amp, h);
          lo = y < lo ? y : lo, hi = y > hi ? y : hi;
        }
      }
      CHECK(lo >= 2 && hi <= h - 4, "h %d: sea amp %d leaves the band: %d..%d", h, amp, lo, hi);
      if (amp == 0) {
        CHECK(lo == hi, "h %d: a flat sea is not flat: %d..%d", h, lo, hi);
      }
      if (amp >= h * 5 / 8 - 3) {
        CHECK(hi - lo > h / 2, "h %d: a big swell only moves %d rows", h, hi - lo);
      }
    }

    for (int horizontal = 0; horizontal < 2; horizontal++) {
      viz_drop_t d[VIZ_DROPS_MAX];
      for (int i = 0; i < VIZ_DROPS_MAX; i++) viz_drop_init(&d[i], &rng, horizontal, h);
      int bad = 0, respawn = 0;
      for (int step = 0; step < 5000; step++) {
        for (int i = 0; i < VIZ_DROPS_MAX; i++) {
          int before = horizontal ? d[i].x : d[i].y;
          viz_drop_step(&d[i], &rng, horizontal, step % 9, h);
          int after = horizontal ? d[i].x : d[i].y;
          respawn += after < before;
          bad += d[i].x < -40 || d[i].x + 2 > VIZ_W + 20 || d[i].y < -16 || d[i].y >= h + 40 || d[i].len < 4;
        }
      }
      CHECK(bad == 0, "h %d %s: %d drops out of bounds", h, horizontal ? "wind" : "rain", bad);
      CHECK(respawn > 1000, "h %d %s: drops do not come back (%d)", h, horizontal ? "wind" : "rain", respawn);
    }

    static uint8_t heat[VIZ_FW * VIZ_FHMAX], half[VIZ_FW * VIZ_FHMAX];
    for (int i = 0; i < VIZ_FW * VIZ_FHMAX; i++) heat[i] = half[i] = 0;
    for (int i = 0; i < 400; i++) viz_fire_step(heat, &rng, 100, fh);
    long bottom = 0, mid = 0, top = 0;
    for (int x = 0; x < VIZ_FW; x++) {
      bottom += heat[(fh - 1) * VIZ_FW + x], mid += heat[(fh / 2) * VIZ_FW + x], top += heat[x];
    }
    printf("  fire, %d rows, full fuel, mean heat: bottom %ld mid %ld top %ld\n", fh, bottom / VIZ_FW, mid / VIZ_FW, top / VIZ_FW);
    CHECK(bottom > mid && mid > top, "h %d: the fire is not hottest at the bottom", h);
    CHECK(mid / VIZ_FW > 25, "h %d: the flames do not reach the middle (%ld)", h, mid / VIZ_FW);
    CHECK(top / VIZ_FW < 25, "h %d: the flames fill the whole band (%ld)", h, top / VIZ_FW);
    for (int i = 0; i < 400; i++) viz_fire_step(heat, &rng, 0, fh);
    int left = 0;
    for (int i = 0; i < VIZ_FW * fh; i++) left |= heat[i];
    CHECK(left == 0, "h %d: the fire does not die with no fuel", h);
    for (int i = 0; i < 400; i++) viz_fire_step(half, &rng, 30, fh);
    long hm = 0;
    for (int x = 0; x < VIZ_FW; x++) hm += half[(fh / 2) * VIZ_FW + x];
    CHECK(hm < mid, "h %d: less fuel does not mean a lower fire", h);
  }
  /* the heart's pulse: two beats, each starting from nothing, in 0 .. 255, nothing between them, and no jumps */
  int mx = 0, peak1 = 0, peak2 = 0, prev = viz_heart(849), worst = 0;
  for (uint32_t ms = 0; ms < 850; ms++) {
    int v = viz_heart(ms);
    CHECK(v >= 0 && v <= 255, "heart(%u) = %d", (unsigned)ms, v);
    if (v > mx) mx = v;
    if (ms < 200 && v > peak1) peak1 = v;
    if (ms >= 270 && ms < 500 && v > peak2) peak2 = v;
    if (ms >= 520 || (ms > 260 && ms < 270)) CHECK(v == 0, "heart(%u) = %d, but it should be quiet between the beats", (unsigned)ms, v);
    if (abs(v - prev) > worst) worst = abs(v - prev);
    prev = v;
  }
  CHECK(mx == 255 && peak1 == 255, "the lub does not reach 255 (%d)", peak1);
  CHECK(peak2 > 150 && peak2 < peak1, "the dub is %d, the lub %d", peak2, peak1);
  CHECK(worst <= 6, "the pulse has a jump of %d in a millisecond", worst);
  CHECK(viz_heart(0) == 0 && viz_heart(850) == 0 && viz_heart(851) == viz_heart(1), "the pulse does not repeat every 850 ms");
  /* a layer's scroll: exact at 100 %, never more than a pixel off, and slower at every pace the train has */
  for (int step = 1; step <= 12; step++) {
    long before = 0;
    for (int pct = 100; pct >= 40; pct -= 10) {
      uint8_t rest = 0;
      long sum = 0;
      for (int i = 0; i < 1000; i++) {
        int px = viz_scroll(&rest, step, pct);
        sum += px;
        CHECK(px * 100 > step * pct - 100 && px * 100 < step * pct + 100, "scroll %d at %d%% moves %d", step, pct, px);
        CHECK(pct != 100 || px == step, "scroll %d at 100%% moves %d", step, px);
      }
      CHECK(sum == 10L * step * pct, "scroll %d at %d%% moved %ld in 1000 frames", step, pct, sum);
      CHECK(pct == 100 || sum < before, "scroll %d is not slower at %d%%", step, pct);
      before = sum;
    }
  }
  /* the integer square root, for the disc */
  for (int v = 0; v <= 70000; v++) {
    int r = viz_isqrt(v);
    CHECK(r * r <= v && (r + 1) * (r + 1) > v, "isqrt(%d) = %d", v, r);
  }
  CHECK(viz_isqrt(-4) == 0 && viz_isqrt(1 << 30) == 32768, "isqrt at its ends");
  return checks_report("viz_test");
}
