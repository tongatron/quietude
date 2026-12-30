/* SPDX-License-Identifier: GPL-3.0-only */
/* Host tests for the screen's spectrum analyser (src/ui/spectrum.c): a sine lights the right bar at the
 * right height, silence is flat, and the three noise colours show the tilt they have. Built and run by
 * tests/run.sh. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "dsp/engine.h"
#include "ui/spectrum.h"
#include "ui/spectrum_tables.h"

#define PI 3.14159265358979323846
#define FS 44100.0

static int bar_of_bin(int k) {
  for (int b = 0; b < SPEC_BARS; b++) {
    if (k >= SPEC_EDGE[b] && k < SPEC_EDGE[b + 1]) {
      return b;
    }
  }
  return -1;
}

static double bar_centre_hz(int b) { return 0.5 * (SPEC_EDGE[b] + SPEC_EDGE[b + 1] - 1) * FS / SPEC_N; }

static void test_tables(void) {
  printf("tables\n");
  int ok = SPEC_EDGE[0] == 1 && SPEC_EDGE[SPEC_BARS] == SPEC_N / 2;
  for (int b = 0; b < SPEC_BARS; b++) {
    ok &= SPEC_EDGE[b + 1] > SPEC_EDGE[b];
    ok &= abs((int)SPEC_RECIP[b] * (SPEC_EDGE[b + 1] - SPEC_EDGE[b]) - 65536) <= SPEC_EDGE[b + 1] - SPEC_EDGE[b];
  }
  CHECK(ok, "the bar edges are not 1 .. %d, strictly rising, with matching reciprocals", SPEC_N / 2);
  CHECK(SPEC_COS[0] == 32767 && SPEC_COS[SPEC_N / 2] == -32767 && abs(SPEC_COS[SPEC_N / 4]) <= 1, "cos table anchors");
}

static void test_silence_and_monotonic(void) {
  printf("silence and the dB mapping\n");
  int16_t zero[SPEC_N];
  uint8_t h[SPEC_BARS];
  memset(zero, 0, sizeof zero);
  spectrum_analyse(zero, h);
  int sum = 0;
  for (int b = 0; b < SPEC_BARS; b++) {
    sum += h[b];
  }
  CHECK(sum == 0, "silence draws bars (total height %d)", sum);
  int prev = 0, ok = 1;
  for (int k = 0; k < 28; k++) {
    int v = spectrum_height(1u << k);
    ok &= v >= prev;
    prev = v;
  }
  CHECK(ok, "height does not rise with power");
  CHECK(spectrum_height(0) == 0 && spectrum_height(0xFFFFFFFFu) == SPEC_H, "height ends are not 0 and %d", SPEC_H);
  /* 10 dB of power is 10 steps, to within the mantissa's 0.26 dB */
  int d = spectrum_height(1000000u) - spectrum_height(100000u);
  CHECK(d >= 9 && d <= 11, "10x power moved %d steps", d);
}

static void test_sines(void) {
  printf("a full-scale sine on a bin centre\n");
  static const int bins[] = {2, 5, 10, 20, 40, 80, 120};
  for (unsigned n = 0; n < sizeof bins / sizeof *bins; n++) {
    int k = bins[n];
    int16_t x[SPEC_N];
    uint8_t h[SPEC_BARS];
    for (int i = 0; i < SPEC_N; i++) {
      x[i] = (int16_t)lrint(32767.0 * sin(2.0 * PI * k * i / SPEC_N + 0.7));
    }
    spectrum_analyse(x, h);
    int top = 0;
    for (int b = 1; b < SPEC_BARS; b++) {
      top = h[b] > h[top] ? b : top;
    }
    int want = bar_of_bin(k);
    printf("  bin %3d (%5.0f Hz): bar %2d lit, height %2d, wanted bar %2d\n", k, k * FS / SPEC_N, top, h[top], want);
    CHECK(top == want, "bin %d lit bar %d, not %d", k, top, want);
    if (SPEC_EDGE[want + 1] - SPEC_EDGE[want] == 1) { /* one bin: the whole 78 dB reaches the bar */
      CHECK(h[top] >= 58 && h[top] <= 66, "bin %d height %d, wanted about 62", k, h[top]);
    }
  }
}

/* Average the power of many frames, then to bars: the way to see a noise spectrum without the 5.6 dB
 * scatter of a single FFT. Then the slope of bar height against log frequency, in dB per octave, over
 * the bars that are neither on the floor nor at the top. */
static double noise_slope(int colour, double *level_white_bar) {
  static engine_t e;
  engine_params_t p = {colour, 32768, 32768, TEX_NONE, 0, 0, 0};
  int32_t buf[512];
  int16_t x[SPEC_N];
  double acc[SPEC_BARS] = {0};
  const int frames = 600;
  engine_init(&e, 4);
  for (int i = 0; i < 128; i++) { /* arrive */
    memset(buf, 0, sizeof buf);
    engine_render(&e, &p, buf, 256);
  }
  for (int f = 0; f < frames; f++) {
    memset(buf, 0, sizeof buf);
    engine_render(&e, &p, buf, 256);
    for (int i = 0; i < SPEC_N; i++) {
      x[i] = (int16_t)buf[2 * i];
    }
    uint32_t pw[SPEC_BARS];
    spectrum_power(x, pw);
    for (int b = 0; b < SPEC_BARS; b++) {
      acc[b] += pw[b];
    }
  }
  double sx = 0, sy = 0, sxx = 0, sxy = 0;
  int used = 0;
  printf("  colour %3d heights:", colour);
  for (int b = 0; b < SPEC_BARS; b++) {
    int h = spectrum_height((uint32_t)(acc[b] / frames));
    printf(" %d", h);
    if (h > 1 && h < SPEC_H - 1) {
      double xl = log2(bar_centre_hz(b));
      sx += xl;
      sy += h;
      sxx += xl * xl;
      sxy += xl * h;
      used++;
    }
  }
  printf("\n");
  if (level_white_bar) {
    *level_white_bar = spectrum_height((uint32_t)(acc[SPEC_BARS - 1] / frames));
  }
  if (used < 10) {
    return 99.0;
  }
  return (used * sxy - sx * sy) / (used * sxx - sx * sx);
}

static void test_noise(void) {
  printf("noise through the analyser (600 frames averaged), slope in dB/octave\n");
  double top_white;
  double white = noise_slope(NOISE_COLOUR_WHITE, &top_white);
  double pink = noise_slope(NOISE_COLOUR_PINK, NULL);
  double brown = noise_slope(NOISE_COLOUR_BROWN, NULL);
  printf("  slopes: white %+.2f  pink %+.2f  brown %+.2f\n", white, pink, brown);
  CHECK(fabs(white - 0.0) <= 0.8, "white shows %+.2f dB/octave", white);
  CHECK(fabs(pink + 3.0) <= 0.8, "pink shows %+.2f dB/octave", pink);
  CHECK(fabs(brown + 6.0) <= 1.2, "brown shows %+.2f dB/octave", brown);
  /* white at the nominal level reads 31 steps (47 dB per bin, 16 dB floor) on the top bar */
  CHECK(fabs(top_white - 31.0) <= 3.0, "white bar height %.0f, wanted about 31", top_white);
}

int main(void) {
  test_tables();
  test_silence_and_monotonic();
  test_sines();
  test_noise();
  return checks_report("ui_test");
}
