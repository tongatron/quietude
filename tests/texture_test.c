/* SPDX-License-Identifier: GPL-3.0-only */
/* The textures: each one at the noise's level, with no DC, not left/right copies, and the character that
 * makes it that texture (drops, swell, gusts, hum, crackle). Also the engine's mix of texture and noise.
 *   texture_test --calibrate   print texture_gain for src/dsp/texture.c */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "check.h"
#include "dsp/engine.h"
#include "dsp/texture.h"

#define FS 44100
#define SECONDS 120
#define N ((long)FS * SECONDS)

static const char *NAME[TEX_COUNT] = {"none", "rain", "sea", "wind", "fan", "fire"};
static float bufl[N], bufr[N];

static void render(int kind, int raw) {
  texture_t t;
  texture_init(&t, 12345);
  for (long i = 0; i < N; i++) {
    int32_t l, r;
    if (raw) {
      texture_raw(&t, kind, &l, &r);
    } else {
      texture_frame(&t, kind, &l, &r);
    }
    bufl[i] = (float)(l / 256.0);
    bufr[i] = (float)(r / 256.0);
  }
}

static double rms_of(const float *x, long n) {
  double s = 0;
  for (long i = 0; i < n; i++) {
    s += (double)x[i] * x[i];
  }
  return sqrt(s / (double)n);
}

static int calibrate(void) {
  printf("texture_gain (paste into src/dsp/texture.c):\n{32768");
  for (int k = 1; k < TEX_COUNT; k++) {
    render(k, 1);
    double rms = (rms_of(bufl, N) + rms_of(bufr, N)) / 2;
    printf(", %.0f", NOISE_RMS / rms * 32768.0);
  }
  printf("}\n");
  return 0;
}

/* The loudest and the quietest second, in dB (RMS), and the fraction of samples above 24575. */
static void windows(double *hi, double *lo) {
  *hi = -200, *lo = 200;
  for (long i = 0; i + FS <= N; i += FS) {
    double db = 20 * log10(rms_of(bufl + i, FS) / NOISE_RMS);
    if (db > *hi) *hi = db;
    if (db < *lo) *lo = db;
  }
}

static double kurtosis(const float *x, long n) {
  double m2 = 0, m4 = 0;
  for (long i = 0; i < n; i++) {
    double v = x[i];
    m2 += v * v;
    m4 += v * v * v * v;
  }
  m2 /= (double)n, m4 /= (double)n;
  return m4 / (m2 * m2);
}

static double autocorr(const float *x, long n, long lag) {
  double a = 0, b = 0;
  for (long i = 0; i + lag < n; i++) {
    a += (double)x[i] * x[i + lag];
    b += (double)x[i] * x[i];
  }
  return a / b;
}

static void measure_engine_mix(int kind) {
  /* the texture through the engine: the level stays within 1 dB from 0 to 100 % texture */
  for (int amt = 0; amt <= 32768; amt += 8192) {
    engine_t e;
    engine_init(&e, 777);
    engine_params_t p = {NOISE_COLOUR_PINK, 32768, 32768, kind, amt, 0};
    int32_t out[512];
    double s = 0, m = 0;
    long n = 0;
    for (int b = 0; b < 40000; b++) { /* 230 s */
      memset(out, 0, sizeof out);
      engine_render(&e, &p, out, 256);
      if (b < 200) continue; /* glides settle */
      for (int i = 0; i < 512; i += 2) {
        s += (double)out[i] * out[i];
        m += out[i];
        n++;
      }
    }
    double db = 20 * log10(sqrt(s / (double)n) / NOISE_RMS), dc = 20 * log10(fabs(m / (double)n) / 32768.0 + 1e-9);
    CHECK(fabs(db) < 1.0, "%s at %d%% texture: level %+.2f dB from the noise", NAME[kind], amt * 100 / 32768, db);
    CHECK(dc < -60, "%s at %d%% texture: DC %.1f dBFS", NAME[kind], amt * 100 / 32768, dc);
  }
}

int main(int argc, char **argv) {
  if (argc > 1 && strcmp(argv[1], "--calibrate") == 0) {
    return calibrate();
  }
  double hi[TEX_COUNT], lo[TEX_COUNT], kurt[TEX_COUNT], ac[TEX_COUNT];
  for (int k = 1; k < TEX_COUNT; k++) {
    render(k, 0);
    double rl = rms_of(bufl, N), rr = rms_of(bufr, N);
    double dl = 20 * log10(rl / NOISE_RMS), dr = 20 * log10(rr / NOISE_RMS);
    CHECK(fabs(dl) < 1.0 && fabs(dr) < 1.0, "%s: level %+.2f / %+.2f dB from the noise", NAME[k], dl, dr);
    double mean = 0, cross = 0, peak = 0;
    long knee = 0;
    for (long i = 0; i < N; i++) {
      mean += bufl[i];
      cross += (double)bufl[i] * bufr[i];
      if (fabs(bufl[i]) > peak) peak = fabs(bufl[i]);
      if (fabs(bufl[i]) > 24575) knee++;
    }
    mean /= (double)N;
    double corr = cross / ((double)N * rl * rr);
    CHECK(20 * log10(fabs(mean) / 32768.0 + 1e-9) < -60, "%s: DC %.1f dBFS", NAME[k], 20 * log10(fabs(mean) / 32768.0 + 1e-9));
    CHECK(fabs(corr) < (k == TEX_FAN ? 0.4 : 0.2), "%s: left/right correlation %.3f", NAME[k], corr); /* the fan hum is the same on both sides */
    CHECK(100.0 * (double)knee / (double)N < 0.25, "%s: %.4f%% of samples above the soft-clip knee", NAME[k], 100.0 * (double)knee / (double)N);
    windows(&hi[k], &lo[k]);
    kurt[k] = kurtosis(bufl, N);
    ac[k] = autocorr(bufl, N, 441);
    printf("  %-5s level %+.2f/%+.2f dB  corr %+.3f  peak %5.0f  knee %.4f%%  1 s RMS %+.1f..%+.1f dB  kurtosis %.1f  autocorr(441) %+.3f\n",
           NAME[k], dl, dr, corr, peak, 100.0 * (double)knee / (double)N, lo[k], hi[k], kurt[k], ac[k]);
  }
  /* the character of each, with limits set from these measurements */
  CHECK(kurt[TEX_RAIN] > 4.0, "rain is not made of drops: kurtosis %.1f (white is 1.8)", kurt[TEX_RAIN]);
  CHECK(kurt[TEX_FIRE] > 3.5, "fire does not crackle: kurtosis %.1f", kurt[TEX_FIRE]);
  CHECK(hi[TEX_SEA] - lo[TEX_SEA] > 6.0, "the sea has no swell: %.1f dB between its loudest and quietest second", hi[TEX_SEA] - lo[TEX_SEA]);
  CHECK(hi[TEX_WIND] - lo[TEX_WIND] > 1.5, "the wind has no gusts: %.1f dB between its loudest and quietest second", hi[TEX_WIND] - lo[TEX_WIND]);
  CHECK(hi[TEX_FAN] - lo[TEX_FAN] < 1.5, "the fan is not steady: %.1f dB between its loudest and quietest second", hi[TEX_FAN] - lo[TEX_FAN]);
  CHECK(kurt[TEX_FAN] < 3.0, "the fan has bursts: kurtosis %.1f", kurt[TEX_FAN]);

  for (int k = 1; k < TEX_COUNT; k++) {
    measure_engine_mix(k);
  }
  return checks_report("texture_test");
}
