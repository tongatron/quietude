/* SPDX-License-Identifier: GPL-3.0-only */
/* Fruscio: a noise machine for the M-VAVE FM-1. White, pink and brown noise, made live (no loop to hear
 * repeat), with a spectrum on the screen.
 *
 *   PLAY     start / stop, with a 2 s fade each way; its light is on while it plays
 *   KNOB1    colour: 0 white, 64 pink, 128 brown (4 a click)
 *   KNOB2    stereo width: 0 mono .. 100 two independent noises
 *   KNOB3    level: 0 .. 100 (a trim; MASTER is the volume)
 *   SELECT   tone: -50 dark .. 0 .. +50 bright (a click is 5)
 *   PRESETS  texture: none, rain, sea, wind, fan, fire (mixed in with the noise)
 *   ALGORITHM how much texture: 0 .. 100 (a click is 5)
 *   KEYS     the first eight white keys (F3 .. F4) play scenes: the factory's, or the user's after SEL
 *   SEL      switches between the factory's and the user's scenes
 *   SAVE     then a scene key: store the present sound in that user slot
 *   ARP      the audio load, measured on the chip: how long audio() takes against the 5805 us a block lasts
 *   FX       the picture under the values: bars of the spectrum, or an animation of the texture (fire, rain, sea, wind, fan)
 *   REC      held 2 s: lock the panel (MASTER still works); held again: unlock
 *   HOME     held 1 s: night mode (screen black, PLAY light off); any touch lights the screen for 5 s
 *   KNOB4    sleep timer: OFF, 15, 30, 45, 60, 90, 120, 180 min; the last minute fades out and it stops
 *   MASTER   the FM-1's volume (the platform applies it; the screen shows it)
 *
 * The sound is src/dsp (integers, tested on a computer by tests/run.sh); the screen's spectrum is
 * src/ui; this file is only the panel and the screen. What it can call: platform/fm1.h. */
#include "dsp/engine.h"
#include "dsp/sleeptimer.h"
#include "fm1.h"
#include "ui/keylock.h"
#include "ui/night.h"
#include "ui/scenes.h"
#include "ui/spectrum.h"
#include "ui/viz.h"

#define MUL15(a, b) ((int32_t)(((int64_t)(a) * (int64_t)(b) + 16384) >> 15))

/* ---- what survives power-off. Saved only when nothing plays (a save stalls the sound ~50 ms a sector). */
typedef struct {
  uint32_t magic;
  uint8_t colour; /* 0 .. 128 */
  uint8_t width;  /* 0 .. 100 */
  uint8_t level;  /* 0 .. 100 */
  uint8_t sleep; /* index into sleep_minutes; 0 = off */
  uint8_t texture; /* TEX_NONE .. TEX_FIRE */
  uint8_t tex_amt; /* 0 .. 100 */
  int8_t tone;     /* -TONE_STEPS .. TONE_STEPS */
  scene_t user[SCENES]; /* the user's scenes; an unused one has colour SCENE_EMPTY */
} saved_t;
#define SAVED_MAGIC 0x46525304u /* "FRS" and a layout version */
#define EMPTY_SCENE {SCENE_EMPTY, 100, 70, 0, 0, 0}
#define SAVED_DEFAULT {SAVED_MAGIC, NOISE_COLOUR_PINK, 100, 70, 0, TEX_NONE, 50, 0, {EMPTY_SCENE, EMPTY_SCENE, EMPTY_SCENE, EMPTY_SCENE, EMPTY_SCENE, EMPTY_SCENE, EMPTY_SCENE, EMPTY_SCENE}}
static saved_t saved = SAVED_DEFAULT;

/* which scene is sounding as it was stored (-1: the settings were turned by hand), and which bank the keys read */
static int8_t cur_scene = -1, cur_bank;
static int8_t save_armed; /* SAVE was pressed: the next scene key stores */

/* ---- the sound. loop() writes the next parameters into the idle one of two buffers and flips the index;
 * audio() reads the index once per block. A parameter that changes mid-block is just a block late, and
 * the engine glides to every new value, so nothing clicks. */
static sleeptimer_t timer; /* loop() only */
static night_t night;     /* loop() only */
static keylock_t lock;    /* loop() only */
static engine_t eng;
static engine_params_t pbuf[2];
static volatile uint8_t pidx;
static volatile uint8_t active; /* audio() renders only while this is 1: a stopped machine costs nothing */

/* How long audio() takes, measured with the chip's own microsecond timer (a register read). audio() writes,
 * loop() reads for the ARP screen; a torn read only blurs a figure on a diagnostic screen. */
#define BLOCK_US 5805u /* 256 frames at 44100 Hz */
static volatile uint32_t prof_sum, prof_blocks, prof_max, prof_over;

void audio(int32_t *out, uint32_t frames) {
  if (active) {
    uint32_t t0 = micros();
    engine_render(&eng, &pbuf[pidx], out, frames);
    uint32_t d = micros() - t0;
    prof_sum += d;
    prof_blocks++;
    if (d > prof_max) {
      prof_max = d;
    }
    if (d > BLOCK_US) {
      prof_over++; /* the block took longer than it lasts: the sound breaks up */
    }
  }
}

/* ---- control values to engine values */
static int32_t level_gain_q15(int level) { return (level * level * 32768 + 5000) / 10000; } /* a squared curve: 50 is -12 dB */
static int32_t width_q15(int width) { return (width * 32768 + 50) / 100; }

static void publish(int32_t amp_q15) {
  engine_params_t *p = &pbuf[pidx ^ 1];
  p->colour = saved.colour;
  p->width_q15 = width_q15(saved.width);
  p->gain_q15 = MUL15(level_gain_q15(saved.level), amp_q15);
  p->texture = saved.texture;
  p->texture_q15 = width_q15(saved.tex_amt);
  p->tone = saved.tone;
  pidx = (uint8_t)(pidx ^ 1);
}

static int params_differ(int32_t amp_q15) {
  const engine_params_t *p = &pbuf[pidx];
  return p->colour != saved.colour || p->width_q15 != width_q15(saved.width) || p->gain_q15 != MUL15(level_gain_q15(saved.level), amp_q15) || p->texture != saved.texture || p->texture_q15 != width_q15(saved.tex_amt) || p->tone != saved.tone;
}

/* ---- the screen: 240 x 240. Only what changed is drawn: sending a row costs ~0.3 ms. */
#define ACCENT RGB(255, 143, 166)
#define DIM RGB(130, 118, 118)
#define NAME_Y 44
#define LABEL_Y 84
#define VALUE_Y 100
#define BARS_BASE 204 /* the bars stand on this row and grow up by SPEC_H */
#define STATUS_Y 206
#define SLEEP_Y 224

static void draw_centered(int x, int w, int y, const char *s, uint16_t color, int font) {
  rect(x, y, w, text_height(font), BLACK);
  text(x + (w - text_width(s, font)) / 2, y, s, color, font);
}

static const char *colour_name(int c) {
  return c < 8 ? "WHITE" : c < 56 ? "WHITE-PINK" : c <= 72 ? "PINK" : c < 120 ? "PINK-BROWN" : "BROWN";
}

static void draw_value(int col, const char *label, int v) { /* four columns of 60 px; v < 0 gets its sign from format_int, v > 0 and signed gets a plus */
  char s[12];
  format_int(s, v);
  draw_centered(col * 60, 60, LABEL_Y, label, DIM, FONT_SMALL);
  draw_centered(col * 60, 60, VALUE_Y, s, ACCENT, FONT_BIG);
}

static const char *const TEX_NAME[TEX_COUNT] = {"NO TEXTURE", "RAIN", "SEA", "WIND", "FAN", "FIRE"};

/* The bottom row: the texture and how much of it on the left; the sleep timer on the right, "SLEEP 45 MIN"
 * when set and "SLEEP 12:30" counting down while it plays. */
static void draw_bottom(const sleeptimer_t *t, int play) {
  rect(0, SLEEP_Y, SCREEN_W, text_height(FONT_SMALL), BLACK);
  char s[20], n[12];
  int i = 0;
  for (const char *c = TEX_NAME[saved.texture]; *c; c++) s[i++] = *c;
  if (saved.texture != TEX_NONE) {
    s[i++] = ' ';
    format_int(n, saved.tex_amt);
    for (int k = 0; n[k]; k++) s[i++] = n[k];
    s[i++] = '%';
  }
  s[i] = 0;
  text(8, SLEEP_Y, s, saved.texture != TEX_NONE ? ACCENT : DIM, FONT_SMALL);
  if (t->idx == 0) {
    text(SCREEN_W - 8 - text_width("SLEEP OFF", FONT_SMALL), SLEEP_Y, "SLEEP OFF", DIM, FONT_SMALL);
    return;
  }
  char z[20] = "SLEEP ";
  i = 6;
  if (play) {
    uint32_t left = sleeptimer_left_s(t);
    format_int(n, (int32_t)(left / 60));
    for (int k = 0; n[k]; k++) z[i++] = n[k];
    z[i++] = ':';
    z[i++] = (char)('0' + (left % 60) / 10);
    z[i++] = (char)('0' + (left % 60) % 10);
  } else {
    format_int(n, sleep_minutes[t->idx]);
    for (int k = 0; n[k]; k++) z[i++] = n[k];
    z[i++] = ' ', z[i++] = 'M', z[i++] = 'I', z[i++] = 'N';
  }
  z[i] = 0;
  text(SCREEN_W - 8 - text_width(z, FONT_SMALL), SLEEP_Y, z, play ? ACCENT : DIM, FONT_SMALL);
}

static void draw_status(int play, int fade_pct, const sleeptimer_t *timer) {
  char master[20] = "MASTER ", n[12];
  format_int(n, (int32_t)((master_knob() * 100u + 511u) / 1023u));
  for (int i = 0; n[i]; i++) {
    master[7 + i] = n[i];
    master[8 + i] = 0;
  }
  rect(0, STATUS_Y, SCREEN_W, text_height(FONT_SMALL), BLACK);
  if (lock.on) {
    text(8, STATUS_Y, "LOCKED", WHITE, FONT_SMALL);
  } else {
    text(8, STATUS_Y, play ? (fade_pct < 100 ? "FADING IN" : "PLAYING") : (fade_pct > 0 ? "FADING OUT" : "STOPPED"), play ? ACCENT : DIM, FONT_SMALL);
  }
  text(SCREEN_W - 8 - text_width(master, FONT_SMALL), STATUS_Y, master, DIM, FONT_SMALL);
  draw_bottom(timer, play);
}

/* The bars grow with the sound and fall back 3 steps a frame; only the part that moved is drawn. */
static uint8_t shown[SPEC_BARS];

static void update_bars(int live) {
  uint8_t h[SPEC_BARS] = {0};
  if (live) {
    int16_t x[SPEC_N];
    uint32_t pos = eng.tap_pos;
    for (uint32_t i = 0; i < SPEC_N; i++) {
      x[i] = eng.tap[(pos - SPEC_N + i) & (ENGINE_TAP_LEN - 1)];
    }
    spectrum_analyse(x, h);
  }
  for (int b = 0; b < SPEC_BARS; b++) {
    int now = h[b] >= shown[b] ? h[b] : (shown[b] > 3 ? shown[b] - 3 : 0), x0 = b * 10 + 1;
    if (now > shown[b]) {
      rect(x0, BARS_BASE - now, 8, now - shown[b], ACCENT);
    } else if (now < shown[b]) {
      rect(x0, BARS_BASE - shown[b], 8, shown[b] - now, BLACK);
    }
    shown[b] = (uint8_t)now;
  }
}


/* ---- the picture under the values (FX): the spectrum's bars, or an animation of the texture that plays.
 * Both live in the same band of 240 x 64 pixels and are drawn the same way: only what moved. */
#define FRUSCIO_VERSION "0.4"
#define VIZ_Y (BARS_BASE - VIZ_H)
static uint8_t viz_mode = 1; /* 0 bars, 1 the animation of the texture */
static uint8_t viz_reset = 1, viz_blank = 1;
static int8_t viz_tex_drawn = -1;
static uint32_t viz_t, viz_rng = 0x2545F491u;
static uint8_t fire_heat[VIZ_FW * VIZ_FH], fire_shown[VIZ_FW * VIZ_FH];
static uint16_t fire_pal[16];
static viz_drop_t drops[VIZ_DROPS];
static int16_t sea_y[VIZ_COLS];
static uint8_t fan_phase, grain_x[40], grain_y[40];

/* a rectangle in band coordinates, clipped to the band */
static void vrect(int x, int y, int w, int h, uint16_t c) {
  int x1 = x + w, y1 = y + h;
  x = x < 0 ? 0 : x, y = y < 0 ? 0 : y, x1 = x1 > VIZ_W ? VIZ_W : x1, y1 = y1 > VIZ_H ? VIZ_H : y1;
  if (x1 > x && y1 > y) {
    rect(x, VIZ_Y + y, x1 - x, y1 - y, c);
  }
}

static void fan_blades(int phase, uint16_t c) {
  for (int k = 0; k < 3; k++) {
    int a = phase + k * 85;
    for (int w = 0; w < 2; w++) {
      int a0 = a + w * 6, a1 = a + 6 + w * 8;
      int x0 = 120 + viz_sin(a0 + 64) * 7 / 128, y0 = VIZ_H / 2 + viz_sin(a0) * 7 / 128;
      int x1 = 120 + viz_sin(a1 + 64) * 29 / 128, y1 = VIZ_H / 2 + viz_sin(a1) * 29 / 128;
      line(x0, VIZ_Y + y0, x1, VIZ_Y + y1, c);
    }
  }
}

static void viz_update(int live) {
  int tex = saved.texture, amt = saved.tex_amt, n = 4 + amt * (VIZ_DROPS - 4) / 100;
  if (!live) {
    if (!viz_blank) {
      rect(0, VIZ_Y, VIZ_W, VIZ_H, BLACK); /* silence: nothing moves */
      viz_blank = 1;
    }
    viz_reset = 1;
    return;
  }
  if (viz_reset || viz_tex_drawn != tex) {
    rect(0, VIZ_Y, VIZ_W, VIZ_H, BLACK);
    viz_reset = 0, viz_blank = 0, viz_tex_drawn = (int8_t)tex;
    for (int i = 0; i < VIZ_FW * VIZ_FH; i++) fire_heat[i] = fire_shown[i] = 0;
    for (int i = 0; i < VIZ_DROPS; i++) viz_drop_init(&drops[i], &viz_rng, tex == TEX_WIND);
    for (int i = 0; i < VIZ_COLS; i++) sea_y[i] = VIZ_H;
    for (int i = 0; i < 40; i++) grain_x[i] = grain_y[i] = 0;
    for (int c = 0; c < 16; c++) {
      fire_pal[c] = RGB(c >= 7 ? 255 : c * 36, c < 5 ? 0 : c >= 13 ? 255 : (c - 4) * 28, c < 12 ? 0 : (c - 11) * 60);
    }
    if (tex == TEX_FAN) {
      rect(116, VIZ_Y + VIZ_H / 2 - 4, 8, 8, ACCENT); /* the hub */
    }
  }
  viz_t++;
  if (tex == TEX_FIRE) {
    viz_fire_step(fire_heat, &viz_rng, amt);
    for (int y = 0; y < VIZ_FH; y++) {
      for (int x = 0; x < VIZ_FW; x++) {
        int i = y * VIZ_FW + x, c = fire_heat[i] >> 4;
        if (c != fire_shown[i]) {
          fire_shown[i] = (uint8_t)c;
          rect(x * 4, VIZ_Y + y * 4, 4, 4, fire_pal[c]);
        }
      }
    }
  } else if (tex == TEX_RAIN) {
    for (int i = 0; i < VIZ_DROPS; i++) {
      vrect(drops[i].x, drops[i].y, 2, drops[i].len, BLACK);
      if (i < n) {
        viz_drop_step(&drops[i], &viz_rng, 0, amt / 25);
        vrect(drops[i].x, drops[i].y, 2, drops[i].len, RGB(130, 180, 255));
      }
    }
  } else if (tex == TEX_WIND) {
    int boost = amt / 16 + ((viz_sin(viz_t * 3) + 127) >> 6); /* it gusts */
    for (int i = 0; i < VIZ_DROPS; i++) {
      vrect(drops[i].x, drops[i].y, drops[i].len, 1, BLACK);
      if (i < n) {
        viz_drop_step(&drops[i], &viz_rng, 1, boost);
        vrect(drops[i].x, drops[i].y, drops[i].len, 1, RGB(205, 215, 225));
      }
    }
  } else if (tex == TEX_SEA) {
    int amp = 3 + amt * 15 / 100;
    for (int c = 0; c < VIZ_COLS; c++) {
      int y = viz_wave_y(c, viz_t, amp), old = sea_y[c];
      if (y == old) {
        continue;
      }
      if (y < old) {
        vrect(c * 4, y, 4, old + 2 - y, RGB(30, 100, 200));
      } else {
        vrect(c * 4, old, 4, y - old, BLACK);
      }
      vrect(c * 4, y, 4, 2, RGB(170, 220, 255));
      sea_y[c] = (int16_t)y;
    }
  } else if (tex == TEX_FAN) {
    fan_blades(fan_phase, BLACK);
    fan_phase = (uint8_t)(fan_phase + 2 + amt * 22 / 100);
    fan_blades(fan_phase, ACCENT);
  } else { /* no texture: the grain of the noise itself, dots as white, pink or brown as the colour */
    uint16_t c = saved.colour < 40 ? WHITE : saved.colour < 90 ? ACCENT : RGB(160, 100, 70);
    int dots = 8 + saved.level * 32 / 100;
    for (int i = 0; i < 40; i++) {
      vrect(grain_x[i], grain_y[i], 2, 2, BLACK);
      if (i < dots) {
        grain_x[i] = (uint8_t)(viz_rand(&viz_rng) % (VIZ_W - 2)), grain_y[i] = (uint8_t)(viz_rand(&viz_rng) % (VIZ_H - 2));
        vrect(grain_x[i], grain_y[i], 2, 2, c);
      }
    }
  }
}

/* ---- the home: pink, with bars that rise and fall like the spectrum will, for SPLASH_MS at power-on */
#define SPLASH_MS 2400u
#define DEEP RGB(190, 45, 90)
#define SPLASH_BASE 196
static uint8_t splash = 1, splash_shown[SPEC_BARS];

static void splash_start(void) {
  clear(ACCENT);
  for (int b = 0; b < SPEC_BARS; b++) splash_shown[b] = 0;
  const char *t = "FRUSCIO";
  int x = (SCREEN_W - text_width(t, FONT_BIG)) / 2;
  text(x + 3, 43, t, DEEP, FONT_BIG);
  text(x, 40, t, WHITE, FONT_BIG);
  draw_centered(0, SCREEN_W, 84, "NOISE MACHINE", DEEP, FONT_SMALL);
  rect(60, 106, 120, 2, WHITE);
  draw_centered(0, SCREEN_W, 208, "WHITE  PINK  BROWN", DEEP, FONT_SMALL);
  draw_centered(0, SCREEN_W, 224, "FM-1  V" FRUSCIO_VERSION, WHITE, FONT_SMALL);
}

static void splash_frame(uint32_t el) { /* the bars swell in, then ripple */
  int grow = (int)(el > 800u ? 256u : el * 256u / 800u);
  for (int b = 0; b < SPEC_BARS; b++) {
    int w = viz_sin((uint32_t)b * 14u + el / 9u) + viz_sin((uint32_t)b * 5u + 256u - el / 5u) / 2 + 190; /* 63 .. 317 */
    int h = 6 + (w * 70 / 317) * grow / 256, old = splash_shown[b], x0 = b * 10 + 1;
    if (h > old) {
      rect(x0, SPLASH_BASE - h, 8, h - old, DEEP);
    } else if (h < old) {
      rect(x0, SPLASH_BASE - old, 8, old - h, ACCENT);
    }
    splash_shown[b] = (uint8_t)h;
  }
}

/* detents turned this pass -> steps: a slow turn is 1 a detent, a fast spin up to 4 */
static int accel(int e, int32_t detents) {
  static uint32_t last[ENC_COUNT];
  uint32_t now = millis(), dt = now - last[e];
  if (!detents) {
    return 0;
  }
  last[e] = now;
  detents = detents > 3 ? 3 : detents < -3 ? -3 : detents; /* never a jump, however many clicks arrive in one pass */
  return detents * (dt < 25 ? 4 : dt < 60 ? 2 : 1);
}

/* The panel as the sound sees it: nothing while it is locked */
static int btn_p(int b) { return !lock.on && button_pressed(b); }
static int key_p(int k) { return !lock.on && key_pressed(k); }
static int32_t enc_in(int e) { return lock.on ? 0 : encoder(e); }

static int clamp_int(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* ---- the play fade: Q25, 0 .. 1 over FADE_MS, squared into an amplitude so it sounds even */
#define FADE_MS 2000
#define FADE_ONE (32768 << 10)
#define FADE_STEP (FADE_ONE / FADE_MS) /* per millisecond */

/* The ARP screen, in the place of the spectrum: four lines of the audio load. */
static void stats_line(int row, const char *label, uint32_t a, const char *mid, uint32_t b, const char *tail) {
  char t[28], n[12];
  int i = 0;
  for (const char *c = label; *c; c++) t[i++] = *c;
  format_int(n, (int32_t)a);
  for (int k = 0; n[k]; k++) t[i++] = n[k];
  for (const char *c = mid; *c; c++) t[i++] = *c;
  if (tail) {
    format_int(n, (int32_t)b);
    for (int k = 0; n[k]; k++) t[i++] = n[k];
    for (const char *c = tail; *c; c++) t[i++] = *c;
  }
  t[i] = 0;
  rect(0, BARS_BASE - SPEC_H + row * 16, SCREEN_W, 16, BLACK);
  text(8, BARS_BASE - SPEC_H + row * 16, t, row == 3 && b > 0 ? WHITE : ACCENT, FONT_SMALL);
}

/* The title row: the scene that sounds, or what SAVE is waiting for, or the name. */
static void draw_title(void) {
  char t[20];
  int i = 0;
  const char *src = "FRUSCIO";
  if (save_armed) {
    src = "SAVE: KEY";
  } else if (cur_scene >= 0 && cur_bank == 0) {
    t[i++] = (char)('1' + cur_scene), t[i++] = ' ';
    src = scene_factory_name[cur_scene];
  } else if (cur_scene >= 0) {
    src = "USER ";
    for (const char *c = src; *c; c++) t[i++] = *c;
    t[i++] = (char)('1' + cur_scene);
    src = scene_empty(&saved.user[cur_scene]) ? " EMPTY" : "";
  }
  for (const char *c = src; *c; c++) t[i++] = *c;
  t[i] = 0;
  draw_centered(0, SCREEN_W, 4, t, ACCENT, FONT_BIG);
}

/* Title, colour name and the four values. */
static void draw_controls(void) {
  draw_title();
  draw_centered(0, SCREEN_W, NAME_Y, colour_name(saved.colour), WHITE, FONT_BIG);
  draw_value(0, "COLOUR", saved.colour);
  draw_value(1, "WIDTH", saved.width);
  draw_value(2, "LEVEL", saved.level);
  draw_value(3, "TONE", 5 * saved.tone);
}

static scene_t capture(void) {
  scene_t c = {saved.colour, saved.width, saved.level, saved.texture, saved.tex_amt, saved.tone};
  return c;
}
static int same(const scene_t *a, const scene_t *b) {
  return a->colour == b->colour && a->width == b->width && a->level == b->level && a->texture == b->texture && a->tex_amt == b->tex_amt && a->tone == b->tone;
}

/* The whole screen but the status rows, from the saved values: at power-on and when night mode lets go. */
static void draw_all(void) {
  clear(BLACK);
  for (int b = 0; b < SPEC_BARS; b++) {
    shown[b] = 0; /* the bars are gone with the clear */
  }
  viz_reset = 1;
  draw_controls();
}

void setup(void) {
  if (settings_load(&saved, sizeof saved) != 0 || saved.magic != SAVED_MAGIC || saved.colour > NOISE_COLOUR_BROWN || saved.width > 100 || saved.level > 100 || saved.sleep >= SLEEP_STEPS || saved.texture >= TEX_COUNT || saved.tex_amt > 100 || saved.tone < -TONE_STEPS || saved.tone > TONE_STEPS) {
    saved = (saved_t)SAVED_DEFAULT;
  }
  for (int i = 0; i < SCENES; i++) {
    if (!scene_valid(&saved.user[i])) {
      scene_clear(&saved.user[i]); /* one bad slot does not cost the others */
    }
  }
  sleeptimer_arm(&timer, saved.sleep);
  engine_init(&eng, micros() ^ 0x5EED1234u);
  publish(0);
  pbuf[pidx ^ 1] = pbuf[pidx]; /* both buffers start the same */

  night_init(&night);
  keylock_init(&lock);
  print("fruscio: up");
}

void loop(void) {
  static uint32_t last_ms, changed_at, quiet_since, bars_at;
  static int32_t fade;
  static uint8_t play, dirty;
  static int drawn_sleep = -1;
  static int drawn_fade = -1, drawn_master = -1, screen_lit = 1, master_seen = -1, drawn_title = -1;
  static uint32_t armed_at, stats_at, last_sum, last_blocks, max_all;
  static uint8_t stats_on;
  uint32_t now = millis(), dt = now - last_ms, raw_dt = dt;
  last_ms = now;
  if (dt > 100) {
    dt = 100; /* a long pass (a save, a slow redraw) must not jump the fade */
  }

  /* night mode: HOME held toggles it; any touch of the panel lights the screen for a few seconds */
  int touched = (int)(master_knob() >> 3) != master_seen;
  master_seen = (int)(master_knob() >> 3);
  for (int b = 0; b < BTN_COUNT; b++) {
    touched |= button_pressed(b);
  }
  for (int e = 0; e < ENC_COUNT; e++) {
    touched |= encoder(e) != 0;
  }
  for (int k = 0; k < KEY_COUNT; k++) {
    touched |= key_pressed(k);
  }
  if (touched) {
    night_touch(&night, now);
  }
  if (keylock_update(&lock, button_held(BTN_REC), now)) {
    drawn_fade = -1; /* the status row says LOCKED or not */
  }
  night_home(&night, !lock.on && button_held(BTN_HOME), now);
  int lit = night_lit(&night, now);
  if (lit && !screen_lit) {
    draw_all();
    drawn_fade = drawn_master = drawn_sleep = -1; /* the status rows are drawn again below */
  } else if (!lit && screen_lit) {
    clear(BLACK);
    for (int b = 0; b < SPEC_BARS; b++) {
      shown[b] = 0;
    }
  }
  screen_lit = lit;

  /* panel */
  if (btn_p(BTN_PLAY)) {
    play = !play;
    if (play) {
      sleeptimer_arm(&timer, saved.sleep); /* every start runs the timer from the full time */
    }
  }
  if (btn_p(BTN_FX)) { /* bars <-> the animation of the texture */
    viz_mode ^= 1;
    if (screen_lit) {
      rect(0, VIZ_Y, VIZ_W, VIZ_H, BLACK);
      for (int b = 0; b < SPEC_BARS; b++) {
        shown[b] = 0;
      }
    }
    viz_reset = 1, viz_blank = 0;
  }
  if (btn_p(BTN_ARP)) {
    stats_on = !stats_on;
    max_all = 0, prof_max = 0, prof_over = 0;
    last_sum = prof_sum, last_blocks = prof_blocks;
    stats_at = 0;
    viz_reset = 1, viz_blank = 0;
    if (screen_lit) {
      rect(0, BARS_BASE - SPEC_H, SCREEN_W, SPEC_H, BLACK); /* the spectrum's place */
      for (int b = 0; b < SPEC_BARS; b++) {
        shown[b] = 0;
      }
    }
  }
  const scene_t before = capture();
  int c = clamp_int(saved.colour + 4 * accel(ENC_KNOB1, enc_in(ENC_KNOB1)), 0, NOISE_COLOUR_BROWN);
  int w = clamp_int(saved.width + 2 * accel(ENC_KNOB2, enc_in(ENC_KNOB2)), 0, 100);
  int l = clamp_int(saved.level + 2 * accel(ENC_KNOB3, enc_in(ENC_KNOB3)), 0, 100);
  if (c != saved.colour) {
    saved.colour = (uint8_t)c;
    if (screen_lit) {
      draw_centered(0, SCREEN_W, NAME_Y, colour_name(c), WHITE, FONT_BIG);
      draw_value(0, "COLOUR", c);
    }
    dirty = 1, changed_at = now;
  }
  if (w != saved.width) {
    saved.width = (uint8_t)w;
    if (screen_lit) {
      draw_value(1, "WIDTH", w);
    }
    dirty = 1, changed_at = now;
  }
  if (l != saved.level) {
    saved.level = (uint8_t)l;
    if (screen_lit) {
      draw_value(2, "LEVEL", l);
    }
    dirty = 1, changed_at = now;
  }
  int tn = clamp_int(saved.tone + (int)enc_in(ENC_SELECT), -TONE_STEPS, TONE_STEPS);
  if (tn != saved.tone) {
    saved.tone = (int8_t)tn;
    if (screen_lit) {
      draw_value(3, "TONE", 5 * tn);
    }
    dirty = 1, changed_at = now;
  }
  int tx = clamp_int(saved.texture + (int)enc_in(ENC_PRESETS), 0, TEX_COUNT - 1);
  int ta = clamp_int(saved.tex_amt + 5 * (int)enc_in(ENC_ALGORITHM), 0, 100);
  if (tx != saved.texture || ta != saved.tex_amt) {
    saved.texture = (uint8_t)tx, saved.tex_amt = (uint8_t)ta;
    dirty = 1, changed_at = now;
    drawn_sleep = -99; /* redraw the bottom row */
  }
  {
    scene_t after = capture();
    if (!same(&before, &after)) {
      cur_scene = -1; /* turned by hand: no longer exactly that scene */
    }
  }

  /* scenes: SEL switches the bank, SAVE then a scene key stores, a scene key alone plays it */
  if (btn_p(BTN_SEL)) {
    cur_bank = !cur_bank;
    cur_scene = -1;
    save_armed = 0;
  }
  if (btn_p(BTN_SAVE)) {
    save_armed = !save_armed;
    armed_at = now;
  }
  if (save_armed && now - armed_at > 6000) {
    save_armed = 0;
  }
  for (int n = 0; n < SCENES; n++) {
    if (!key_p(scene_key(n))) {
      continue;
    }
    if (save_armed) {
      saved.user[n] = capture();
      cur_bank = 1, cur_scene = (int8_t)n, save_armed = 0;
      dirty = 1, changed_at = now;
    } else {
      const scene_t *sc = cur_bank == 0 ? &scene_factory[n] : &saved.user[n];
      cur_scene = (int8_t)n;
      if (!scene_empty(sc)) {
        saved.colour = sc->colour, saved.width = sc->width, saved.level = sc->level;
        saved.texture = sc->texture, saved.tex_amt = sc->tex_amt, saved.tone = sc->tone;
        dirty = 1, changed_at = now;
        drawn_sleep = -99; /* the texture row */
        if (screen_lit) {
          draw_controls();
        }
      }
    }
  }
  {
    int key = save_armed ? 1000 : cur_scene < 0 ? -1 : cur_bank * 100 + cur_scene + (cur_bank && scene_empty(&saved.user[cur_scene]) ? 50 : 0);
    if (screen_lit && key != drawn_title) {
      drawn_title = key;
      draw_title();
    }
  }
  for (int n = 0; n < SCENES; n++) {
    led_key(scene_key(n), !night.on && (save_armed || n == cur_scene));
  }

  int s = clamp_int(saved.sleep + (int)enc_in(ENC_KNOB4), 0, SLEEP_STEPS - 1);
  if (s != saved.sleep) {
    saved.sleep = (uint8_t)s;
    sleeptimer_arm(&timer, s);
    dirty = 1, changed_at = now;
  }
  if (play && sleeptimer_tick(&timer, raw_dt)) {
    play = 0; /* the time is up: the last minute has already brought the sound to nothing */
  }
  led_button(BTN_PLAY, play && !night.on); /* night mode: no light */
  led_button(BTN_REC, lock.on && !night.on); /* the lock shows */

  /* fade, and the sound's parameters */
  if (play && fade < FADE_ONE) {
    fade = fade + (int32_t)dt * FADE_STEP > FADE_ONE ? FADE_ONE : fade + (int32_t)dt * FADE_STEP;
  } else if (!play && fade > 0) {
    fade = fade - (int32_t)dt * FADE_STEP < 0 ? 0 : fade - (int32_t)dt * FADE_STEP;
  }
  int32_t amp = MUL15(MUL15(fade >> 10, fade >> 10), sleeptimer_gain_q15(&timer));
  if (params_differ(amp)) {
    publish(amp);
  }
  if (play || fade > 0) {
    active = 1;
    quiet_since = now;
  } else if (active && now - quiet_since > 150) {
    active = 0; /* the engine has glided to silence by now */
  }

  if (splash) { /* the home first: no panel, no status, until it is done */
    static uint32_t splash_t0, splash_at;
    if (!splash_t0) {
      splash_t0 = now ? now : 1u;
      splash_start();
    }
    if (now - splash_t0 < SPLASH_MS) {
      if (now - splash_at >= 40u) {
        splash_at = now;
        splash_frame(now - splash_t0);
      }
      for (int e = 0; e < ENC_COUNT; e++) {
        (void)encoder(e); /* turns during the home do not count */
      }
      return;
    }
    splash = 0;
    draw_all();
    drawn_fade = drawn_master = -1, drawn_sleep = -9;
  }

  /* screen: status when it changes, the spectrum at ~12 frames a second while there is sound to show */
  int fade_pct = (int)(fade >> 10) * 100 / 32768, master = (int)(master_knob() >> 3);
  int sleep_shown = timer.idx == 0 ? -1 : play ? (int)sleeptimer_left_s(&timer) : -2 - timer.idx;
  if (screen_lit && (fade_pct != drawn_fade || master != drawn_master || sleep_shown != drawn_sleep)) {
    drawn_fade = fade_pct, drawn_master = master, drawn_sleep = sleep_shown;
    draw_status(play, fade_pct, &timer);
  }
  if (stats_on && screen_lit && now - stats_at >= 500) {
    stats_at = now;
    uint32_t sum = prof_sum, blocks = prof_blocks, m = prof_max, over = prof_over;
    prof_max = 0;
    if (m > max_all) {
      max_all = m;
    }
    uint32_t db = blocks - last_blocks, avg = db ? (sum - last_sum) / db : 0;
    last_sum = sum, last_blocks = blocks;
    if (db == 0) {
      stats_line(0, "NO AUDIO: PRESS PLAY", 0, "", 0, 0);
      stats_line(1, "MAX ", max_all, " US", 0, 0);
    } else {
      stats_line(0, "AVG ", avg, " US ", avg * 100 / BLOCK_US, "%");
      stats_line(1, "MAX ", max_all, " US ", max_all * 100 / BLOCK_US, "%");
    }
    stats_line(2, "A BLOCK LASTS ", BLOCK_US, " US", 0, 0);
    stats_line(3, "TOO SLOW: ", over, " OF ", blocks, " BLOCKS");
  }
  if (!stats_on && screen_lit && now - bars_at >= 80) {
    bars_at = now;
    if (viz_mode) {
      viz_update(active);
    } else {
      update_bars(active);
    }
  }

  /* save, but only in silence */
  if (dirty && !play && fade == 0 && !active && now - changed_at > 2000) {
    settings_save(&saved, sizeof saved);
    dirty = 0;
  }
}
