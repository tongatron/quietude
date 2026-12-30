/* SPDX-License-Identifier: GPL-3.0-only */
/* The textures: each one at the noise's level, with no DC, not left/right copies, and the character that
 * makes it that texture (drops, swell, gusts, hum, crackle). Also the engine's mix of texture and noise.
 *   texture_test --calibrate   print texture_gain for src/dsp/texture.c */
#define _USE_MATH_DEFINES
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#include "check.h"
#include "dsp/engine.h"
#include "dsp/texture.h"

#define FS 44100
#define SECONDS 120
#define N ((long)FS * SECONDS)

static const char *NAME[TEX_COUNT] = {"none", "rain", "sea", "wind", "fan", "fire", "stream", "womb", "train", "crickets", "thunder"};
static float bufl[N], bufr[N];

static double cycle_s; /* womb, train: the mean length of a cycle in the last render */

static void render(int kind, int raw, int pace) {
  texture_t t;
  texture_init(&t, 12345);
  texture_set_pace(&t, pace);
  long first = -1, last = 0, beats = 0;
  for (long i = 0; i < N; i++) {
    int32_t l, r;
    if (raw) {
      texture_raw(&t, kind, &l, &r);
    } else {
      texture_frame(&t, kind, &l, &r);
    }
    bufl[i] = (float)(l / 256.0);
    bufr[i] = (float)(r / 256.0);
    if (texture_has_pace(kind) && t.beat == 0) {
      if (first < 0) first = i;
      else beats++;
      last = i;
    }
  }
  cycle_s = beats ? (double)(last - first) / (double)beats / FS : 0;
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
    render(k, 1, 0);
    double rms = (rms_of(bufl, N) + rms_of(bufr, N)) / 2;
    printf(", %.0f", NOISE_RMS / rms * 32768.0);
  }
  printf("}\ntexture_pace_gain (the same file):\n");
  for (int w = 0; w < 2; w++) {
    int k = w ? TEX_TRAIN : TEX_WOMB;
    double ref = 0;
    for (int p = 0; p < TEX_PACES; p++) {
      render(k, 1, p);
      double rms = (rms_of(bufl, N) + rms_of(bufr, N)) / 2;
      if (p == 0) ref = rms;
      printf("%s%.0f", p ? ", " : "    {", ref / rms * 32768.0);
    }
    printf("},\n");
  }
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


/* The envelope: RMS of frames of `ms`, in dB; how deep it moves (the 90th over the 10th percentile), and how
 * regular it is (the highest autocorrelation of the envelope between two lags, in frames). */
#define MAXF 30000
static double envl[MAXF], envlin[MAXF];
static int envelope(const float *x, long n, int ms) {
  long fl = FS * ms / 1000;
  int k = 0;
  for (long i = 0; i + fl <= n && k < MAXF; i += fl) {
    envlin[k] = rms_of(x + i, fl);
    envl[k] = 20 * log10(envlin[k] + 1e-3);
    k++;
  }
  return k;
}
static int cmpd(const void *a, const void *b) { double d = *(const double *)a - *(const double *)b; return (d > 0) - (d < 0); }
static double depth(int k) {
  static double tmp[MAXF];
  memcpy(tmp, envl, sizeof(double) * (size_t)k);
  qsort(tmp, (size_t)k, sizeof(double), cmpd);
  return tmp[k * 9 / 10] - tmp[k / 10];
}
static double regular(int k, int lo, int hi) {
  double m = 0, best = -1;
  for (int i = 0; i < k; i++) m += envlin[i];
  m /= k;
  double v = 0;
  for (int i = 0; i < k; i++) v += (envlin[i] - m) * (envlin[i] - m);
  for (int lag = lo; lag <= hi; lag++) {
    double a = 0;
    for (int i = 0; i + lag < k; i++) a += (envlin[i] - m) * (envlin[i + lag] - m);
    if (a / v > best) best = a / v;
  }
  return best;
}
/* Averaged power spectrum over the first 20 s (Hann, 1024 points): the fraction of power between f0 and f1 Hz,
 * and the tonality of a band, the strongest bin over the median bin in dB (white noise: about 8 dB; a pure
 * tone in noise: much more). */
#define L 1024
static double psd[L / 2];
static void spectrum_of(const float *x, long n) {
  for (int b = 0; b < L / 2; b++) psd[b] = 0;
  for (long st = 0; st + L <= n && st < (long)FS * 20; st += L * 4) {
    for (int b = 1; b < L / 2; b++) {
      double re = 0, im = 0, w = 2 * M_PI * b / L;
      for (int i = 0; i < L; i++) {
        double h = 0.5 - 0.5 * cos(2 * M_PI * i / L);
        re += x[st + i] * h * cos(w * i);
        im -= x[st + i] * h * sin(w * i);
      }
      psd[b] += re * re + im * im;
    }
  }
}
static double band_fraction(double f0, double f1) {
  double in = 0, all = 0;
  for (int b = 1; b < L / 2; b++) {
    double f = (double)b * FS / L;
    all += psd[b];
    if (f >= f0 && f < f1) in += psd[b];
  }
  return in / all;
}
static double tonality(double f0, double f1) {
  double v[L / 2], mx = 0;
  int k = 0;
  for (int b = 1; b < L / 2; b++) {
    double f = (double)b * FS / L;
    if (f >= f0 && f < f1) {
      v[k++] = psd[b];
      if (psd[b] > mx) mx = psd[b];
    }
  }
  qsort(v, (size_t)k, sizeof(double), cmpd);
  return 10 * log10(mx / v[k / 2]);
}

static void measure_engine_mix(int kind, int pace) {
  /* the texture through the engine: the level stays within 1 dB from 0 to 100 % texture */
  for (int amt = 0; amt <= 32768; amt += 8192) {
    engine_t e;
    engine_init(&e, 777);
    engine_params_t p = {NOISE_COLOUR_PINK, 32768, 32768, kind, amt, 0, pace};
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

/* Womb and train at every pace: the beat is as slow as asked, and nothing else about the texture is lost. */
static void measure_paces(void) {
  for (int w = 0; w < 2; w++) {
    int k = w ? TEX_TRAIN : TEX_WOMB;
    double ref = 0;
    for (int p = 0; p < TEX_PACES; p++) {
      render(k, 0, p);
      if (p == 0) ref = cycle_s;
      double pct = 100 * ref / cycle_s, rl = rms_of(bufl, N), rr = rms_of(bufr, N), mean = 0, cross = 0;
      long knee = 0;
      for (long i = 0; i < N; i++) {
        mean += bufl[i], cross += (double)bufl[i] * bufr[i], knee += fabs(bufl[i]) > 24575;
      }
      double dl = 20 * log10(rl / NOISE_RMS), dr = 20 * log10(rr / NOISE_RMS), dc = 20 * log10(fabs(mean / (double)N) / 32768.0 + 1e-9);
      double corr = cross / ((double)N * rl * rr), kn = 100.0 * (double)knee / (double)N;
      double de = depth(envelope(bufl, N, 20));
      /* frames as much longer as the cycle is, so a beat spans as many of them, and drifts by as many, as at 100 % */
      double re = regular(envelope(bufl, N, 2000 / TEX_PACE_PCT(p)), w ? 40 : 35, w ? 55 : 50);
      spectrum_of(bufl, N);
      double lo = band_fraction(0, 250);
      printf("  %-5s pace %3d%%: a cycle %.2f s  level %+.2f/%+.2f dB  corr %+.3f  knee %.4f%%  depth %.1f dB  regularity %+.2f  below 250 Hz %.0f%%\n", NAME[k], TEX_PACE_PCT(p), cycle_s, dl, dr, corr, kn, de, re, 100 * lo);
      CHECK(fabs(pct - TEX_PACE_PCT(p)) < 1.0, "%s asked for %d%% beats at %.1f%%", NAME[k], TEX_PACE_PCT(p), pct);
      CHECK(fabs(dl) < 1.0 && fabs(dr) < 1.0, "%s at %d%%: level %+.2f / %+.2f dB from the noise", NAME[k], TEX_PACE_PCT(p), dl, dr);
      CHECK(dc < -60, "%s at %d%%: DC %.1f dBFS", NAME[k], TEX_PACE_PCT(p), dc);
      CHECK(fabs(corr) < (w ? 0.2 : 0.4), "%s at %d%%: left/right correlation %.3f", NAME[k], TEX_PACE_PCT(p), corr);
      CHECK(kn < 0.25, "%s at %d%%: %.4f%% above the knee", NAME[k], TEX_PACE_PCT(p), kn);
      CHECK(de > (w ? 4.0 : 6.0), "%s at %d%%: the envelope moves %.1f dB", NAME[k], TEX_PACE_PCT(p), de);
      CHECK(re > 0.1, "%s at %d%% is not regular: %+.2f", NAME[k], TEX_PACE_PCT(p), re);
      CHECK(lo > 0.5, "%s at %d%%: %.0f%% of its power below 250 Hz", NAME[k], TEX_PACE_PCT(p), 100 * lo);
    }
    measure_engine_mix(k, TEX_PACES - 1);

    /* a pace turned in the middle of a cycle: that cycle ends when it was going to, and the level glides */
    texture_t t;
    texture_init(&t, 99);
    int32_t g = t.pace_g, worst = 0;
    int cut = 0;
    for (long i = 0; i < 40L * FS; i++) {
      uint32_t next = t.beat + 1, cycle = t.cycle;
      if (i % 7919 == 0) texture_set_pace(&t, (int32_t)((i / 7919 * 5) % TEX_PACES));
      int32_t l, r;
      texture_frame(&t, k, &l, &r);
      if (next < cycle ? (t.beat != next || t.cycle != cycle) : t.beat != 0) cut++;
      if (abs(t.pace_g - g) > worst) worst = abs(t.pace_g - g);
      g = t.pace_g;
    }
    CHECK(cut == 0, "%s: %d samples off the beat the cycle was going to have", NAME[k], cut);
    CHECK(worst <= 8, "%s: the level jumps by %d of 32768 in a sample", NAME[k], (int)worst);
    texture_set_pace(&t, -3);
    CHECK(t.pace == 0, "pace -3 is not held to 0");
    texture_set_pace(&t, 99);
    CHECK(t.pace == TEX_PACES - 1, "pace 99 is not held to the slowest");
  }
}

/* Switching between textures in the engine: whatever the outgoing one was doing, and whenever it is turned, the first beat
 * of womb and train comes soon and its cycle is at its own pace; the others are left with no pace gain. */
static void measure_switches(void) {
  static const int FROM[3] = {TEX_TRAIN, TEX_WOMB, TEX_RAIN};
  double late = 0;
  for (int f = 0; f < 3; f++) {
    for (int w = 0; w < 2; w++) {
      int to = w ? TEX_TRAIN : TEX_WOMB;
      if (to == FROM[f]) continue;
      for (int at = 0; at < 24; at++) { /* 24 places in the outgoing cycle, 0.1 s apart */
        engine_t e;
        engine_init(&e, 4242);
        engine_params_t p = {NOISE_COLOUR_PINK, 32768, 32768, FROM[f], 32768, 0, TEX_PACES - 1};
        int32_t out[2];
        for (long i = 0; i < 3L * FS + at * 4410L; i++) out[0] = out[1] = 0, engine_render(&e, &p, out, 1);
        p.texture = to, p.pace = 0;
        long since = -1;
        for (long i = 0; i < 4L * FS && !(since > 100 && e.tex.beat == 0); i++) {
          out[0] = out[1] = 0;
          engine_render(&e, &p, out, 1);
          if (e.tex_kind == to) since++;
        }
        if ((double)since / FS > late) late = (double)since / FS;
        CHECK(e.tex.beat == 0 && since < FS / 5, "%s after %s: the first beat after %.2f s", NAME[to], NAME[FROM[f]], (double)since / FS);
        CHECK(e.tex.stretch == 256 && e.tex.cycle >= 35000 && e.tex.cycle < 45000, "%s after %s: the first cycle is %u samples, not at its own pace", NAME[to], NAME[FROM[f]], (unsigned)e.tex.cycle);
        p.texture = TEX_RAIN;
        for (long i = 0; i < 2L * FS; i++) out[0] = out[1] = 0, engine_render(&e, &p, out, 1);
        CHECK(e.tex.pace_g == 32768, "rain after %s keeps a pace gain of %d", NAME[to], (int)e.tex.pace_g);
      }
    }
  }
  printf("  after a switch the first beat comes within %.2f s\n", late);
}

int main(int argc, char **argv) {
  if (argc > 1 && strcmp(argv[1], "--calibrate") == 0) {
    return calibrate();
  }
  double hi[TEX_COUNT], lo[TEX_COUNT], kurt[TEX_COUNT], ac[TEX_COUNT], dep[TEX_COUNT], reg[TEX_COUNT], low[TEX_COUNT], ton[TEX_COUNT];
  for (int k = 1; k < TEX_COUNT; k++) {
    render(k, 0, 0);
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
    CHECK(fabs(corr) < (k == TEX_FAN || k == TEX_WOMB ? 0.4 : 0.2), "%s: left/right correlation %.3f", NAME[k], corr); /* the fan hum and the heartbeat are the same on both sides */
    CHECK(100.0 * (double)knee / (double)N < 0.25, "%s: %.4f%% of samples above the soft-clip knee", NAME[k], 100.0 * (double)knee / (double)N);
    windows(&hi[k], &lo[k]);
    kurt[k] = kurtosis(bufl, N);
    ac[k] = autocorr(bufl, N, 441);
    int nf = envelope(bufl, N, 20);
    dep[k] = depth(nf);
    reg[k] = regular(nf, k == TEX_WOMB ? 35 : 40, k == TEX_WOMB ? 50 : 55); /* a heartbeat 0.7 .. 1 s; the train 0.8 .. 1.1 s */
    spectrum_of(bufl, N);
    low[k] = band_fraction(0, 250);
    ton[k] = tonality(3800, 6000);
    printf("  %-8s envelope depth %.1f dB  regularity %+.2f  power below 250 Hz %.0f%%  tonality 3.8 .. 6 kHz %.1f dB\n", NAME[k], dep[k], reg[k], 100 * low[k], ton[k]);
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
  /* the new ones. Stream: a busy rush of bubbles, not a swell and not a hiss: steady over seconds, but with grain */
  CHECK(kurt[TEX_STREAM] > 3.6, "the stream has no bubbles: kurtosis %.1f", kurt[TEX_STREAM]);
  CHECK(hi[TEX_STREAM] - lo[TEX_STREAM] < 3.0, "the stream is not steady: %.1f dB between its loudest and quietest second", hi[TEX_STREAM] - lo[TEX_STREAM]);
  /* Womb: a heartbeat under a dark whoosh: mostly low, and the level goes up and down with the beat (envelope of 20 ms frames) */
  CHECK(low[TEX_WOMB] > 0.5, "the womb is not low: %.0f%% of its power below 250 Hz", 100 * low[TEX_WOMB]);
  CHECK(dep[TEX_WOMB] > 6.0, "the womb has no beat: the envelope moves %.1f dB", dep[TEX_WOMB]);
  CHECK(reg[TEX_WOMB] > 0.1, "the womb's beat is not regular: %+.2f", reg[TEX_WOMB]);
  /* Train: clacks about once a second, over a low rumble */
  CHECK(dep[TEX_TRAIN] > 4.0, "the train has no clacks: the envelope moves %.1f dB", dep[TEX_TRAIN]);
  CHECK(reg[TEX_TRAIN] > 0.1, "the train is not regular: %+.2f", reg[TEX_TRAIN]);
  CHECK(low[TEX_TRAIN] > 0.5, "the train has no low body: %.0f%% of its power below 250 Hz", 100 * low[TEX_TRAIN]);
  /* Crickets: pure tones at 4 .. 5 kHz that come and go: tonal, quiet air, and a level that moves */
  CHECK(ton[TEX_CRICKETS] > 12.0, "the crickets have no tone: %.1f dB over the median in 3.8 .. 6 kHz", ton[TEX_CRICKETS]);
  CHECK(dep[TEX_CRICKETS] > 2.5, "the crickets do not chirp: the envelope moves %.1f dB", dep[TEX_CRICKETS]);
  /* Thunder: rain, and now and then a rumble: a level that moves more than the rain's, some low power */
  CHECK(kurt[TEX_THUNDER] > 3.2, "thunder is not rain: kurtosis %.1f", kurt[TEX_THUNDER]);
  CHECK(hi[TEX_THUNDER] - lo[TEX_THUNDER] > 2.5, "there is no rumble: %.1f dB between its loudest and quietest second", hi[TEX_THUNDER] - lo[TEX_THUNDER]);

  for (int k = 1; k < TEX_COUNT; k++) {
    measure_engine_mix(k, 0);
  }
  measure_paces();
  measure_switches();
  return checks_report("texture_test");
}
