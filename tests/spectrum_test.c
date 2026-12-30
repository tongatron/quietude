/* SPDX-License-Identifier: GPL-3.0-only */
/* Host tests for the noise engine: what comes out must have the right spectrum, level and headroom.
 * The DSP is integer only; this file is not, and that is fine, it only measures. Built and run by
 * tests/run.sh:  cc -Isrc tests/spectrum_test.c src/dsp/noise.c src/dsp/engine.c -lm
 *
 *   spectrum_test               run the checks
 *   spectrum_test --calibrate   print the level-matching constants for src/dsp/noise.c */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "dsp/engine.h"

#define PI 3.14159265358979323846
#define FS 44100.0

/* ---- what the specification says (CLAUDE.md "Checks") */
#define SLOPE_TOL 0.5       /* dB/octave, 100 Hz .. 10 kHz */
#define RMS_TOL_DB 1.0      /* every colour and width within this of NOISE_RMS */
#define DC_LIMIT_DB (-60.0) /* mean of the output, relative to full scale */
#define SLOPE_N (1u << 20)  /* 24 s */
#define RMS_N (1u << 21)    /* 48 s: the brown RMS wanders a little, so it needs a long look */

/* ---- measuring */
static double rms_of(const double *x, size_t n) {
  double s = 0;
  for (size_t i = 0; i < n; i++) {
    s += x[i] * x[i];
  }
  return sqrt(s / (double)n);
}

static double mean_of(const double *x, size_t n) {
  double s = 0;
  for (size_t i = 0; i < n; i++) {
    s += x[i];
  }
  return s / (double)n;
}

static double to_db(double x) { return 20.0 * log10(x); }

static void fft(double *re, double *im, int n) {
  for (int i = 1, j = 0; i < n; i++) {
    int bit = n >> 1;
    for (; j & bit; bit >>= 1) {
      j ^= bit;
    }
    j ^= bit;
    if (i < j) {
      double t = re[i];
      re[i] = re[j];
      re[j] = t;
      t = im[i];
      im[i] = im[j];
      im[j] = t;
    }
  }
  for (int len = 2; len <= n; len <<= 1) {
    double ang = -2.0 * PI / len;
    for (int i = 0; i < n; i += len) {
      for (int k = 0; k < len / 2; k++) {
        double c = cos(ang * k), s = sin(ang * k);
        int a = i + k, b = i + k + len / 2;
        double tr = re[b] * c - im[b] * s, ti = re[b] * s + im[b] * c;
        re[b] = re[a] - tr;
        im[b] = im[a] - ti;
        re[a] += tr;
        im[a] += ti;
      }
    }
  }
}

/* The slope of the power spectrum between 100 Hz and 10 kHz, in dB per octave. Welch (4096 points, Hann,
 * half overlap) averaged into third-octave bands, then a straight line through them: white 0, pink -3,
 * brown -6. Band levels go to `bands` (20 values) if it is not NULL. */
#define WELCH_N 4096
#define BANDS 20
static double spectrum_slope(const double *x, size_t n, double *bands) {
  static double acc[WELCH_N / 2 + 1], re[WELCH_N], im[WELCH_N], win[WELCH_N];
  int segs = 0;
  memset(acc, 0, sizeof acc);
  for (int i = 0; i < WELCH_N; i++) {
    win[i] = 0.5 - 0.5 * cos(2.0 * PI * i / WELCH_N);
  }
  for (size_t s = 0; s + WELCH_N <= n; s += WELCH_N / 2) {
    for (int i = 0; i < WELCH_N; i++) {
      re[i] = x[s + (size_t)i] * win[i];
      im[i] = 0;
    }
    fft(re, im, WELCH_N);
    for (int k = 0; k <= WELCH_N / 2; k++) {
      acc[k] += re[k] * re[k] + im[k] * im[k];
    }
    segs++;
  }
  double sx = 0, sy = 0, sxx = 0, sxy = 0;
  for (int j = 0; j < BANDS; j++) {
    double f0 = 100.0 * pow(2.0, j / 3.0), f1 = 100.0 * pow(2.0, (j + 1) / 3.0);
    int k0 = (int)ceil(f0 * WELCH_N / FS), k1 = (int)ceil(f1 * WELCH_N / FS), m = 0;
    double p = 0;
    for (int k = k0; k < k1; k++, m++) {
      p += acc[k];
    }
    double xl = log2(sqrt(f0 * f1)), yl = 10.0 * log10(p / (m * segs));
    if (bands) {
      bands[j] = yl;
    }
    sx += xl;
    sy += yl;
    sxx += xl * xl;
    sxy += xl * yl;
  }
  return (BANDS * sxy - sx * sy) / (BANDS * sxx - sx * sx);
}

/* ---- running the engine */
typedef struct {
  double *l, *r;
  size_t n;
} stereo_t;

static stereo_t render(int colour, int width_q15, int gain_q15, size_t frames, uint32_t seed) {
  static engine_t e;
  engine_params_t p = {colour, width_q15, gain_q15, TEX_NONE, 0, 0, 0};
  int32_t buf[512];
  stereo_t o = {malloc(frames * sizeof(double)), malloc(frames * sizeof(double)), frames};
  engine_init(&e, seed);
  for (int i = 0; i < 128; i++) { /* let the glides arrive (32768 frames) */
    memset(buf, 0, sizeof buf);
    engine_render(&e, &p, buf, 256);
  }
  for (size_t done = 0; done < frames; done += 256) {
    size_t blk = frames - done < 256 ? frames - done : 256;
    memset(buf, 0, sizeof buf);
    engine_render(&e, &p, buf, (uint32_t)blk);
    for (size_t i = 0; i < blk; i++) {
      o.l[done + i] = buf[2 * i];
      o.r[done + i] = buf[2 * i + 1];
    }
  }
  return o;
}

static void release(stereo_t *s) {
  free(s->l);
  free(s->r);
}

/* ---- --calibrate: the constants behind noise_mix_for */
static int calibrate(void) {
  static const char *const name[3] = {"white", "pink", "brown"};
  const size_t n = 1u << 22;
  double sum[3] = {0, 0, 0};
  noise_gen_t g;
  noise_seed(&g, 12345);
  for (size_t i = 0; i < n; i++) {
    int32_t v[3];
    noise_raw_q8(&g, &v[0], &v[1], &v[2]);
    for (int k = 0; k < 3; k++) {
      double x = v[k] / 256.0;
      sum[k] += x * x;
    }
  }
  printf("raw RMS on the 16-bit scale (target %d):\n", NOISE_RMS);
  int32_t gain[3];
  for (int k = 0; k < 3; k++) {
    double r = sqrt(sum[k] / (double)n);
    gain[k] = (int32_t)floor(NOISE_RMS * 32768.0 / r + 0.5);
    printf("  %-5s raw %9.1f   gain now %6d   gain for the target %6d\n", name[k], r, noise_gain[k], gain[k]);
  }
  printf("const int32_t noise_gain[3] = {%d, %d, %d};\n", gain[0], gain[1], gain[2]);

  /* The comp table is measured at the engine's output, after the DC blocker: brown noise has a lot of
   * energy below 7 Hz that no speaker plays, and the target is the RMS you can hear. */
  printf("\nlevel at the engine output across the colour control, constants as they are now:\n");
  int32_t comp[17];
  for (int i = 0; i <= 16; i++) {
    stereo_t o = render(i * 8, 32768, 32768, 1u << 22, 777u + (uint32_t)i);
    double r = rms_of(o.l, o.n);
    comp[i] = (int32_t)floor(noise_comp[i] * NOISE_RMS / r + 0.5);
    printf("  colour %3d  RMS %7.1f  %+6.2f dB   comp now %6d  for the target %6d\n", i * 8, r, to_db(r / NOISE_RMS), noise_comp[i], comp[i]);
    release(&o);
  }
  printf("const int32_t noise_comp[17] = {");
  for (int i = 0; i <= 16; i++) {
    printf("%d%s", comp[i], i < 16 ? ", " : "};\n");
  }
  printf("\n(Put the gains in first, run this again, then the comp table: it is measured with the gains as\n"
         "they are, so a second pass settles both. The brown RMS wanders about 0.1 dB with the seed.)\n");
  return 0;
}

/* ---- the checks */
static void test_white_source(void) {
  printf("white source\n");
  noise_gen_t g;
  noise_seed(&g, 0); /* 0 must not lock the generator */
  double sum = 0, sq = 0;
  uint32_t zero = 0, n = 1u << 22;
  int32_t lo = 0, hi = 0;
  for (uint32_t i = 0; i < n; i++) {
    int32_t v = noise_white_q8(&g);
    zero += g.s == 0;
    lo = v < lo ? v : lo;
    hi = v > hi ? v : hi;
    sum += v / 256.0;
    sq += (v / 256.0) * (v / 256.0);
  }
  double rms = sqrt(sq / n), mean = sum / n;
  printf("  RMS %.1f (uniform: 18918), mean %.2f LSB, range %.1f .. %.1f\n", rms, mean, lo / 256.0, hi / 256.0);
  CHECK(zero == 0, "xorshift state hit 0");
  CHECK(fabs(rms - 18918.0) < 60.0, "white RMS %.1f is not the uniform 18918", rms);
  CHECK(fabs(mean) < 25.0, "white mean %.2f LSB: not centred", mean); /* 3 sigma of the mean is ~14 */
  CHECK(lo / 256.0 > -32768.0 && hi / 256.0 < 32768.0, "white leaves the 16-bit range");
  CHECK(lo / 256.0 < -32700.0 && hi / 256.0 > 32700.0, "white does not use the range");
}

static void test_slopes(void) {
  printf("spectrum slope, 100 Hz .. 10 kHz (dB/octave)\n");
  static const struct {
    int colour;
    const char *name;
    double want;
  } anchor[] = {{NOISE_COLOUR_WHITE, "white", 0.0}, {NOISE_COLOUR_PINK, "pink", -3.0}, {NOISE_COLOUR_BROWN, "brown", -6.0}};
  for (int a = 0; a < 3; a++) {
    stereo_t s = render(anchor[a].colour, 32768, 32768, SLOPE_N, 1);
    double sl = spectrum_slope(s.l, s.n, NULL), sr = spectrum_slope(s.r, s.n, NULL);
    printf("  %-5s colour %3d: L %+.2f  R %+.2f  (want %+.1f +- %.1f)\n", anchor[a].name, anchor[a].colour, sl, sr, anchor[a].want, SLOPE_TOL);
    CHECK(fabs(sl - anchor[a].want) <= SLOPE_TOL, "%s left slope %+.2f", anchor[a].name, sl);
    CHECK(fabs(sr - anchor[a].want) <= SLOPE_TOL, "%s right slope %+.2f", anchor[a].name, sr);
    release(&s);
  }

  /* in between: it must go steadily from 0 to -6, never back */
  double prev = 1.0;
  printf("  across the control:");
  for (int c = 0; c <= NOISE_COLOUR_BROWN; c += 16) {
    stereo_t s = render(c, 32768, 32768, SLOPE_N, 3);
    double sl = spectrum_slope(s.l, s.n, NULL);
    printf(" %d:%+.2f", c, sl);
    CHECK(sl <= prev + 0.1, "slope goes back up at colour %d (%+.2f after %+.2f)", c, sl, prev);
    CHECK(sl <= 0.3 && sl >= -6.5, "slope %+.2f at colour %d is out of 0 .. -6", sl, c);
    prev = sl;
    release(&s);
  }
  printf("\n");
}

static void test_levels(void) {
  printf("level: every colour and width within %.1f dB of the target RMS %d\n", RMS_TOL_DB, NOISE_RMS);
  double worst = 0;
  printf("  colour:");
  for (int c = 0; c <= NOISE_COLOUR_BROWN; c += 8) {
    stereo_t s = render(c, 32768, 32768, RMS_N, 5);
    double d = to_db(rms_of(s.l, s.n) / NOISE_RMS);
    printf(" %d:%+.2f", c, d);
    worst = fabs(d) > fabs(worst) ? d : worst;
    CHECK(fabs(d) <= RMS_TOL_DB, "colour %d is %+.2f dB from the target", c, d);
    release(&s);
  }
  printf("\n  width at pink:");
  for (int w = 0; w <= 4; w++) {
    stereo_t s = render(NOISE_COLOUR_PINK, w * 8192, 32768, RMS_N, 5);
    double d = to_db(rms_of(s.l, s.n) / NOISE_RMS), dr = to_db(rms_of(s.r, s.n) / NOISE_RMS);
    printf(" %d%%:%+.2f/%+.2f", w * 25, d, dr);
    CHECK(fabs(d) <= RMS_TOL_DB && fabs(dr) <= RMS_TOL_DB, "width %d%% is %+.2f / %+.2f dB from the target", w * 25, d, dr);
    release(&s);
  }
  printf("\n  worst colour: %+.2f dB\n", worst);
}

static void test_stereo(void) {
  printf("stereo: left and right correlation\n");
  static const struct {
    int width_q15;
    double lo, hi;
  } cases[] = {{32768, -0.02, 0.02}, {0, 0.999, 1.0001}};
  for (int c = 0; c < 2; c++) {
    stereo_t s = render(NOISE_COLOUR_PINK, cases[c].width_q15, 32768, 1u << 20, 9);
    double lr = 0, ll = 0, rr = 0;
    for (size_t i = 0; i < s.n; i++) {
      lr += s.l[i] * s.r[i];
      ll += s.l[i] * s.l[i];
      rr += s.r[i] * s.r[i];
    }
    double rho = lr / sqrt(ll * rr);
    printf("  width %5d: correlation %+.4f\n", cases[c].width_q15, rho);
    CHECK(rho >= cases[c].lo && rho <= cases[c].hi, "width %d correlation %+.4f", cases[c].width_q15, rho);
    release(&s);
  }
}

static void test_dc(void) {
  printf("DC: mean of the output, limit %.0f dBFS\n", DC_LIMIT_DB);
  for (int c = 0; c <= NOISE_COLOUR_BROWN; c += 64) {
    stereo_t s = render(c, 32768, 32768, 1u << 22, 11);
    double ml = mean_of(s.l, s.n) / 32768.0, mr = mean_of(s.r, s.n) / 32768.0;
    double dl = to_db(fabs(ml) + 1e-12), dr = to_db(fabs(mr) + 1e-12);
    printf("  colour %3d: L %.1f dBFS  R %.1f dBFS\n", c, dl, dr);
    CHECK(dl < DC_LIMIT_DB && dr < DC_LIMIT_DB, "colour %d has DC: L %.1f R %.1f dBFS", c, dl, dr);
    release(&s);
  }
}

static void test_headroom(void) {
  printf("headroom at full level (soft clip, then 10 minutes of the loudest case)\n");
  int32_t prev = engine_soft_clip(-(1 << 20));
  int ok = 1;
  for (int32_t x = -(1 << 20) + 1; x <= (1 << 20); x++) {
    int32_t y = engine_soft_clip(x);
    ok &= y >= prev && y - prev <= 1 && y >= -32767 && y <= 32767;
    ok &= (x > 24575 || x < -24575) ? 1 : y == x;
    prev = y;
  }
  CHECK(ok, "soft clip is not monotonic, continuous, bounded and linear below the knee");
  CHECK(engine_soft_clip(32767) < 32767 && engine_soft_clip(40958) == 32767, "soft clip ends are wrong");

  static const struct {
    int colour, width_q15;
    size_t frames;
  } runs[] = {{NOISE_COLOUR_BROWN, 0, 44100u * 600u}, {NOISE_COLOUR_PINK, 0, 44100u * 120u}, {NOISE_COLOUR_WHITE, 0, 44100u * 120u}, {NOISE_COLOUR_WHITE, 32768, 44100u * 120u}};
  for (int r = 0; r < 4; r++) {
    static engine_t e;
    engine_params_t p = {runs[r].colour, runs[r].width_q15, 32768, TEX_NONE, 0, 0, 0};
    int32_t buf[512], peak = 0;
    size_t knee = 0, total = 0;
    engine_init(&e, 21);
    for (size_t done = 0; done < runs[r].frames; done += 256) {
      memset(buf, 0, sizeof buf);
      engine_render(&e, &p, buf, 256);
      for (int i = 0; i < 512; i++) {
        int32_t a = buf[i] < 0 ? -buf[i] : buf[i];
        peak = a > peak ? a : peak;
        knee += a > 24575;
        total++;
      }
    }
    printf("  colour %3d width %5d, %4.0f s: peak %d, samples in the knee %.4f %%\n", runs[r].colour, runs[r].width_q15, runs[r].frames / FS, peak, 100.0 * (double)knee / (double)total);
    CHECK(peak < 32767, "colour %d width %d reached the rail (%d)", runs[r].colour, runs[r].width_q15, peak);
    CHECK((double)knee / (double)total < 0.001, "colour %d width %d spends %.3f %% in the knee", runs[r].colour, runs[r].width_q15, 100.0 * (double)knee / (double)total);
  }
}

static void test_glide(void) {
  printf("glide: every parameter arrives, never overshoots\n");
  static const int32_t targets[] = {0, 32768, 12345, 1, 0};
  int32_t cur = 0;
  for (int k = 0; k < 5; k++) {
    int steps = 0, mono = 1, dir = targets[k] >= cur ? 1 : -1;
    while (cur != targets[k] && steps < 100000) {
      int32_t next = engine_approach(cur, targets[k], 9);
      mono &= (next - cur) * dir > 0 && (targets[k] - next) * dir >= 0;
      cur = next;
      steps++;
    }
    printf("  to %5d in %5d samples (%.0f ms)\n", targets[k], steps, 1000.0 * steps / FS);
    CHECK(cur == targets[k] && mono, "glide to %d did not arrive cleanly", targets[k]);
    CHECK(steps < 8000, "glide to %d takes %d samples", targets[k], steps);
  }
}

int main(int argc, char **argv) {
  if (argc > 1 && strcmp(argv[1], "--calibrate") == 0) {
    return calibrate();
  }
  test_white_source();
  test_slopes();
  test_levels();
  test_stereo();
  test_dc();
  test_headroom();
  test_glide();
  return checks_report("spectrum_test");
}
