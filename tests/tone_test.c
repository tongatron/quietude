/* SPDX-License-Identifier: GPL-3.0-only */
/* The tone control: its frequency response from dark to bright, that the centre changes nothing, that the
 * level stays put through the range, and that it adds no DC.
 *   tone_test --calibrate   print tone_comp for src/dsp/tone.c */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "check.h"
#include "dsp/engine.h"
#include "dsp/tone.h"

#define PI 3.14159265358979

/* gain in dB of the tone alone (no level compensation) on a sine of f Hz */
static double response_db(int step, double f) {
  tone_coefs_t c;
  tone_coefs(step * TONE_ONE, 64 * 256, &c);
  c.comp = 32768;
  int32_t lp = 0;
  double si = 0, so = 0;
  const int n = 44100;
  for (int i = 0; i < n + 4410; i++) {
    int32_t x = (int32_t)lround(1000.0 * 256.0 * sin(2 * PI * f * i / 44100.0));
    int32_t y = tone_process(&lp, x, &c);
    if (i >= 4410) { /* the filter has settled */
      si += (double)x * x;
      so += (double)y * y;
    }
  }
  return 10 * log10(so / si);
}

/* RMS and DC of the engine's output at a tone step, for a colour */
static void engine_level(int colour, int step, double *rms, double *dc_dbfs, double *knee_pct) {
  engine_t e;
  engine_init(&e, 4242);
  engine_params_t p = {colour, 32768, 32768, TEX_NONE, 0, step, 0};
  int32_t out[512];
  double s = 0, m = 0;
  long n = 0, knee = 0;
  for (int b = 0; b < 20000; b++) { /* 116 s */
    memset(out, 0, sizeof out);
    engine_render(&e, &p, out, 256);
    if (b < 200) continue;
    for (int i = 0; i < 512; i += 2) {
      s += (double)out[i] * out[i];
      m += out[i];
      knee += out[i] > 24575 || out[i] < -24575;
      n++;
    }
  }
  *rms = sqrt(s / (double)n);
  *dc_dbfs = 20 * log10(fabs(m / (double)n) / 32768.0 + 1e-9);
  *knee_pct = 100.0 * (double)knee / (double)n;
}

static int calibrate(void) {
  static const int COL[TONE_COLOURS] = {0, 32, 64, 96, 128};
  printf("tone_comp (paste into src/dsp/tone.c; colours 0, 32, 64, 96, 128; measured with the table as it is now):\n{\n");
  for (int ci = 0; ci < TONE_COLOURS; ci++) {
    printf("    {");
    for (int i = 0; i <= 2 * TONE_STEPS; i++) {
      int step = i - TONE_STEPS;
      double rms, dc, knee;
      engine_level(COL[ci], step, &rms, &dc, &knee);
      double comp = step == 0 ? 32768.0 : tone_comp[ci][i] * NOISE_RMS / rms;
      printf("%s%.0f", i ? ", " : "", comp);
    }
    printf("}%s\n", ci < TONE_COLOURS - 1 ? "," : "");
  }
  printf("}\n");
  return 0;
}

int main(int argc, char **argv) {
  if (argc > 1 && strcmp(argv[1], "--calibrate") == 0) {
    return calibrate();
  }

  /* the centre changes nothing: the very samples */
  {
    tone_coefs_t c;
    tone_coefs(0, 64 * 256, &c);
    int32_t lp = 0, bad = 0;
    for (int i = 0; i < 100000; i++) {
      int32_t x = (i * 7919 % 2000001 - 1000000) * 8;
      bad += tone_process(&lp, x, &c) != x;
    }
    CHECK(bad == 0, "the centre changed %d samples", bad);
  }

  /* the response: the low end stays put, the top follows the control steadily */
  static const double F[] = {100, 1000, 4000, 10000, 16000};
  double prev[5];
  for (int f = 0; f < 5; f++) prev[f] = -1000;
  printf("  tone response in dB at 100 Hz / 1 / 4 / 10 / 16 kHz\n");
  for (int step = -TONE_STEPS; step <= TONE_STEPS; step++) {
    double g[5];
    for (int f = 0; f < 5; f++) {
      g[f] = response_db(step, F[f]);
      CHECK(g[f] >= prev[f] - 0.05, "step %d: the gain at %.0f Hz went down (%.2f after %.2f)", step, F[f], g[f], prev[f]);
      prev[f] = g[f];
    }
    CHECK(fabs(g[0]) < 1.0, "step %d: 100 Hz moved by %.2f dB", step, g[0]);
    if (step % 5 == 0) {
      printf("  %+3d   %+6.2f %+6.2f %+6.2f %+6.2f %+6.2f\n", step, g[0], g[1], g[2], g[3], g[4]);
    }
    if (step == -TONE_STEPS) {
      CHECK(g[3] < -25, "the darkest step leaves %.1f dB at 10 kHz", g[3]);
    }
    if (step == TONE_STEPS) {
      CHECK(g[3] > 6.5 && g[3] < 8.5, "the brightest step gives %.1f dB at 10 kHz", g[3]);
      CHECK(g[1] > 3.0, "the brightest step gives only %.1f dB at 1 kHz", g[1]);
    }
  }

  /* the level through the range, on the engine's three colours, and no DC */
  static const int COL[3] = {NOISE_COLOUR_WHITE, NOISE_COLOUR_PINK, NOISE_COLOUR_BROWN};
  static const char *CN[3] = {"white", "pink", "brown"};
  for (int ci = 0; ci < 3; ci++) {
    double worst = 0;
    for (int step = -TONE_STEPS; step <= TONE_STEPS; step += 2) {
      double rms, dc, knee;
      engine_level(COL[ci], step, &rms, &dc, &knee);
      double db = 20 * log10(rms / NOISE_RMS);
      if (fabs(db) > fabs(worst)) worst = db;
      CHECK(dc < -60, "%s tone %d: DC %.1f dBFS", CN[ci], step, dc);
      CHECK(knee < 0.01, "%s tone %d: %.4f%% of samples above the soft-clip knee", CN[ci], step, knee);
      CHECK(fabs(db) < 1.0, "%s tone %d: level %+.2f dB from the noise", CN[ci], step, db);
    }
    CHECK(fabs(worst) < 1.0, "%s: the level wanders %+.2f dB over the tone range", CN[ci], worst);
    printf("  %-5s level: worst %+.2f dB over the range\n", CN[ci], worst);
  }

  /* between the three colours the compensation is interpolated: the level stays near */
  for (int colour = 16; colour < 128; colour += 32) {
    double worst = 0;
    for (int step = -TONE_STEPS; step <= TONE_STEPS; step += 5) {
      double rms, dc, knee;
      engine_level(colour, step, &rms, &dc, &knee);
      double db = 20 * log10(rms / NOISE_RMS);
      if (fabs(db) > fabs(worst)) worst = db;
    }
    CHECK(fabs(worst) < 2.0, "colour %d: the level wanders %+.2f dB over the tone range", colour, worst);
    printf("  colour %3d level: worst %+.2f dB over the range\n", colour, worst);
  }

  /* a glide: the position reaches its target, and does not overshoot */
  {
    engine_t e;
    engine_init(&e, 9);
    engine_params_t p = {NOISE_COLOUR_PINK, 32768, 32768, TEX_NONE, 0, TONE_STEPS, 0};
    int32_t out[512];
    int32_t last = -1;
    for (int b = 0; b < 100; b++) {
      memset(out, 0, sizeof out);
      engine_render(&e, &p, out, 256);
      CHECK(e.tone_q10 >= last && e.tone_q10 <= TONE_STEPS * TONE_ONE, "the tone glide went to %d", (int)e.tone_q10);
      last = e.tone_q10;
    }
    CHECK(e.tone_q10 == TONE_STEPS * TONE_ONE, "the tone glide stopped at %d of %d", (int)e.tone_q10, TONE_STEPS * TONE_ONE);
  }
  return checks_report("tone_test");
}
