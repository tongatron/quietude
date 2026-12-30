/* SPDX-License-Identifier: GPL-3.0-only */
#include "viz.h"

/* a quarter of a sine: round(127 * sin(i * pi / 128)), i = 0 .. 64 */
static const uint8_t quarter[65] = {0, 3, 6, 9, 12, 16, 19, 22, 25, 28, 31, 34, 37, 40, 43, 46, 49, 51, 54, 57, 60, 63, 65, 68, 71, 73, 76, 78, 81, 83, 85, 88, 90, 92, 94, 96, 98, 100, 102, 104, 106, 107, 109, 111, 112, 113, 115, 116, 117, 118, 120, 121, 122, 122, 123, 124, 125, 125, 126, 126, 126, 127, 127, 127, 127};

int viz_sin(uint32_t phase) {
  uint32_t p = phase & 255u, i = p & 127u;
  if (i > 64u) {
    i = 128u - i;
  }
  return p < 128u ? (int)quarter[i] : -(int)quarter[i];
}

uint32_t viz_rand(uint32_t *s) {
  uint32_t x = *s ? *s : 0x9E3779B9u;
  x ^= x << 13, x ^= x >> 17, x ^= x << 5;
  return *s = x;
}

void viz_fire_step(uint8_t *heat, uint32_t *rng, int fuel, int fh) {
  uint32_t cool = 512u / (uint32_t)(fh > 0 ? fh : 1); /* 32 for 16 rows: the flames die out higher up */
  for (int y = 0; y < fh - 1; y++) {
    for (int x = 0; x < VIZ_FW; x++) {
      int l = x > 0 ? x - 1 : x, r = x < VIZ_FW - 1 ? x + 1 : x, y2 = y + 2 < fh ? y + 2 : fh - 1;
      int sum = heat[(y + 1) * VIZ_FW + l] + heat[(y + 1) * VIZ_FW + x] + heat[(y + 1) * VIZ_FW + r] + heat[y2 * VIZ_FW + x];
      int v = (sum >> 2) - (int)(viz_rand(rng) % cool);
      heat[y * VIZ_FW + x] = (uint8_t)(v > 0 ? v : 0);
    }
  }
  for (int x = 0; x < VIZ_FW; x++) {
    int v = 128 + (int)((viz_rand(rng) >> 8) & 127u);
    heat[(fh - 1) * VIZ_FW + x] = (uint8_t)(v * fuel / 100);
  }
}

void viz_drop_init(viz_drop_t *d, uint32_t *rng, int horizontal, int h) {
  d->len = (uint8_t)(horizontal ? 10 + viz_rand(rng) % 21u : 4 + viz_rand(rng) % 3u);
  d->speed = (uint8_t)(horizontal ? 4 + viz_rand(rng) % 7u : 4 + viz_rand(rng) % 5u);
  if (!horizontal && h > VIZ_H) {
    d->len = (uint8_t)(d->len * 2), d->speed = (uint8_t)(d->speed * 2); /* closer: longer, faster */
  }
  d->x = (int16_t)(viz_rand(rng) % (VIZ_W - 1));
  d->y = (int16_t)(viz_rand(rng) % (uint32_t)h);
}

void viz_drop_step(viz_drop_t *d, uint32_t *rng, int horizontal, int boost, int h) {
  int s = d->speed + boost;
  if (horizontal) {
    d->x = (int16_t)(d->x + s);
    if (d->x >= VIZ_W) {
      viz_drop_init(d, rng, 1, h);
      d->x = (int16_t)(-d->len);
    }
  } else {
    d->y = (int16_t)(d->y + s);
    if (d->y >= h) {
      viz_drop_init(d, rng, 0, h);
      d->y = (int16_t)(-d->len);
    }
  }
}

int viz_wave_y(int col, uint32_t t, int amp, int h) {
  int a = viz_sin((uint32_t)col * 6u + t * 4u) * amp + viz_sin((uint32_t)col * 3u + 256u - t * 3u) * (amp / 2);
  int y = h / 2 - 2 + a / 128;
  return y < 2 ? 2 : y > h - 4 ? h - 4 : y;
}

int viz_heart(uint32_t ms) {
  int s = (int)(ms % 850u);
  if (s < 60) {
    return s * 255 / 60;
  }
  if (s < 260) {
    return (260 - s) * 255 / 200;
  }
  if (s >= 270 && s < 320) {
    return (s - 270) * 170 / 50;
  }
  if (s >= 320 && s < 520) {
    return (520 - s) * 170 / 200;
  }
  return 0;
}

int viz_scroll(uint8_t *rest, int step, int pct) {
  int hundredths = *rest + step * pct;
  *rest = (uint8_t)(hundredths % 100);
  return hundredths / 100;
}

int viz_isqrt(int v) {
  int r = 0, bit = 1 << 30;
  if (v < 0) {
    return 0;
  }
  while (bit > v) {
    bit >>= 2;
  }
  while (bit) {
    if (v >= r + bit) {
      v -= r + bit;
      r = (r >> 1) + bit;
    } else {
      r >>= 1;
    }
    bit >>= 2;
  }
  return r;
}
