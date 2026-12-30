/* SPDX-License-Identifier: GPL-3.0-only */
/* Quietude: a white noise generator for the M-VAVE FM-1. Sound to soften the world. White, pink and brown noise, made live (no loop to hear
 * repeat), with a spectrum on the screen.
 *
 *   PLAY     start / stop, with a 2 s fade each way; its light is on while it plays
 *   KNOB1    colour: 0 white, 64 pink, 128 brown (4 a click)
 *   KNOB2    stereo width: 0 mono .. 100 two independent noises
 *   KNOB3    level: 0 .. 100 (a trim; MASTER is the volume)
 *   SELECT   tone: -50 dark .. 0 .. +50 bright (a click is 5)
 *   PRESETS  texture: none, rain, sea, wind, fan, fire, stream, womb, train, crickets, thunder (mixed in with the noise)
 *   ALGORITHM how much texture: 0 .. 100 (a click is 5)
 *   OCT- OCT+ womb and train only: the heartbeat or the wheels slower / faster, 100 % (as designed) down to 40 % by 10; each
 *            of the two keeps its own; a button is dark where it can go no further
 *   KEYS     the first eight white keys (F3 .. F4) play scenes: the factory's, or the user's after SEL
 *   SEL      switches between the factory's and the user's scenes
 *   SAVE     then a scene key: store the present sound in that user slot
 *   ARP      the load, measured on the chip, in three presses: the audio (how long audio() takes against the 5805 us a block
 *            lasts), then the screen (how long each frame takes to draw, and the longest pass of loop()), then off
 *   FX       the picture: the texture's animation under the values -> the spectrum's bars -> the animation on the whole screen
 *            (one for each texture; the grain of the noise without a texture). Any control that turns shows its name
 *            and value big for 1.5 s.
 *   GLO      held 1 s: max bright, for who sleeps with a light: a white screen with the timer big, every key and button lit;
 *            held again: back. It and night mode exclude each other.
 *   The buttons that do something are lit (PLAY blinks while stopped, SAVE fast while it waits, REC while locked).
 *   REC      held 2 s: lock the panel (MASTER still works); held again: unlock
 *   HOME     held 1 s: night mode (screen black, PLAY light off); any touch lights the screen for 5 s
 *   KNOB4    sleep timer: OFF, 15, 30, 45, 60, 90, 120, 180 min; the last minute fades out and it stops
 *   EDIT     gentle wake-up: OFF, 4 .. 10 h after PLAY; the sound comes back from nothing, grows over 10 min and brightens
 *   MASTER   the FM-1's volume (the platform applies it; the screen shows it)
 *
 * The sound is src/dsp (integers, tested on a computer by tests/run.sh); the screen's spectrum is
 * src/ui; this file is only the panel and the screen. What it can call: platform/fm1.h. */
#include "dsp/engine.h"
#include "dsp/sleeptimer.h"
#include "dsp/wakeup.h"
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
  uint8_t texture; /* TEX_NONE .. TEX_THUNDER */
  uint8_t tex_amt; /* 0 .. 100 */
  int8_t tone;     /* -TONE_STEPS .. TONE_STEPS */
  scene_t user[SCENES]; /* the user's scenes; an unused one has colour SCENE_EMPTY */
  uint8_t wake;         /* index into wake_hours; 0 = off */
  uint8_t pace[2];      /* womb, train: 0 as designed .. TEX_PACES - 1 slowest */
} saved_t;
#define SAVED_MAGIC 0x46525305u /* "FRS" and a layout version */

/* the layout up to 1.0, before the pace: read once, so an update does not lose the user's scenes */
typedef struct {
  uint8_t colour, width, level, texture, tex_amt;
  int8_t tone;
} scene4_t;
typedef struct {
  uint32_t magic;
  uint8_t colour, width, level, sleep, texture, tex_amt;
  int8_t tone;
  scene4_t user[SCENES];
  uint8_t wake;
} saved4_t;
typedef char saved4_size_is_unchanged[sizeof(saved4_t) == 60 ? 1 : -1];
#define SAVED4_MAGIC 0x46525304u
#define EMPTY_SCENE {SCENE_EMPTY, 100, 70, 0, 0, 0, 0}
#define SAVED_DEFAULT {SAVED_MAGIC, NOISE_COLOUR_PINK, 100, 70, 0, TEX_NONE, 50, 0, {EMPTY_SCENE, EMPTY_SCENE, EMPTY_SCENE, EMPTY_SCENE, EMPTY_SCENE, EMPTY_SCENE, EMPTY_SCENE, EMPTY_SCENE}, 0, {0, 0}}
static saved_t saved = SAVED_DEFAULT;

/* which scene is sounding as it was stored (-1: the settings were turned by hand), and which bank the keys read */
static int8_t cur_scene = -1, cur_bank;
static int8_t save_armed; /* SAVE was pressed: the next scene key stores */

/* ---- the sound. loop() writes the next parameters into the idle one of two buffers and flips the index;
 * audio() reads the index once per block. A parameter that changes mid-block is just a block late, and
 * the engine glides to every new value, so nothing clicks. */
static sleeptimer_t timer; /* loop() only */
static wake_t wake;       /* loop() only */
static night_t night;     /* loop() only */
static keylock_t lock;    /* loop() only */
static keylock_t bright;  /* loop() only: max bright, GLO held 1 s (the hold logic of the key lock) */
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

static int8_t tone_now(void) { /* what the engine is asked: the tone set, brightened a little by the wake-up */
  int t = saved.tone + wake_tone_steps(&wake);
  return (int8_t)(t > TONE_STEPS ? TONE_STEPS : t);
}

/* where the pace of a texture is kept: womb and train have one each, the others none (0) */
static uint8_t *pace_of(int tex) { return texture_has_pace(tex) ? &saved.pace[tex == TEX_TRAIN] : 0; }
static int pace_now(void) {
  const uint8_t *p = pace_of(saved.texture);
  return p ? *p : 0;
}

static void publish(int32_t amp_q15) {
  engine_params_t *p = &pbuf[pidx ^ 1];
  p->colour = saved.colour;
  p->width_q15 = width_q15(saved.width);
  p->gain_q15 = MUL15(level_gain_q15(saved.level), amp_q15);
  p->texture = saved.texture;
  p->texture_q15 = width_q15(saved.tex_amt);
  p->tone = tone_now();
  p->pace = pace_now();
  pidx = (uint8_t)(pidx ^ 1);
}

static int params_differ(int32_t amp_q15) {
  const engine_params_t *p = &pbuf[pidx];
  return p->colour != saved.colour || p->width_q15 != width_q15(saved.width) || p->gain_q15 != MUL15(level_gain_q15(saved.level), amp_q15) || p->texture != saved.texture || p->texture_q15 != width_q15(saved.tex_amt) || p->tone != tone_now() || p->pace != pace_now();
}

/* ---- the screen: 240 x 240. Only what changed is drawn: sending a row costs ~0.3 ms. */
#define ACCENT RGB(255, 143, 166)
#define DIM RGB(130, 118, 118)
#define NAME_Y 44
#define LABEL_Y 88
#define VALUE_Y 106
#define TOAST_Y 84 /* the toast: a small label and a big value, rows 84 .. 131 */
#define BARS_BASE 204 /* the bars stand on this row and grow up by SPEC_H */
#define STATUS_Y 206
#define SLEEP_Y 224
enum { VIEW_ANIM, VIEW_BARS, VIEW_FULL, VIEWS }; /* FX: what the screen shows */
static uint8_t view = VIEW_ANIM;

static void draw_centered(int x, int w, int y, const char *s, uint16_t color, int font) {
  rect(x, y, w, text_height(font), BLACK);
  text(x + (w - text_width(s, font)) / 2, y, s, color, font);
}

static const char *colour_name(int c) {
  return c < 8 ? "WHITE" : c < 56 ? "WHITE-PINK" : c <= 72 ? "PINK" : c < 120 ? "PINK-BROWN" : "BROWN";
}

static void draw_value(int col, const char *label, int v) { /* four small columns of 60 px under the colour */
  char t[12];
  format_int(t, v);
  draw_centered(col * 60, 60, LABEL_Y, label, DIM, FONT_SMALL);
  draw_centered(col * 60, 60, VALUE_Y, t, WHITE, FONT_SMALL);
}

static const char *const TEX_NAME[TEX_COUNT] = {"NO TEXTURE", "RAIN", "SEA", "WIND", "FAN", "FIRE", "STREAM", "WOMB", "TRAIN", "CRICKETS", "THUNDER"};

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
  if (wake.phase == WAKE_RISE || wake.phase == WAKE_ON) {
    text(SCREEN_W - 8 - text_width("WAKING UP", FONT_SMALL), SLEEP_Y, "WAKING UP", ACCENT, FONT_SMALL);
    return;
  }
  if (wake.phase == WAKE_WAIT && (!play || t->idx == 0)) { /* the sound is off (or has no sleep timer): count to the wake-up */
    char w[20] = "WAKE ";
    uint32_t m = (wake_left_s(&wake) + 59u) / 60u;
    format_int(n, (int32_t)(m / 60));
    int j = 5;
    for (int k = 0; n[k]; k++) w[j++] = n[k];
    w[j++] = ':', w[j++] = (char)('0' + (m % 60) / 10), w[j++] = (char)('0' + (m % 60) % 10), w[j] = 0;
    text(SCREEN_W - 8 - text_width(w, FONT_SMALL), SLEEP_Y, w, ACCENT, FONT_SMALL);
    return;
  }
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
  if (view == VIEW_FULL) {
    draw_bottom(timer, play); /* the whole-screen view keeps only the bottom line */
    return;
  }
  rect(0, STATUS_Y, SCREEN_W, text_height(FONT_SMALL), BLACK);
  if (lock.on) {
    text(8, STATUS_Y, "LOCKED", WHITE, FONT_SMALL);
  } else {
    text(8, STATUS_Y, play ? (fade_pct < 100 ? "FADING IN" : "PLAYING") : (fade_pct > 0 ? "FADING OUT" : "STOPPED"), play ? ACCENT : DIM, FONT_SMALL);
  }
  if (saved.wake) { /* between the two: the wake-up that is set */
    char w[12] = "WAKE ";
    int j = 5;
    format_int(n, wake_hours[saved.wake]);
    for (int k = 0; n[k]; k++) w[j++] = n[k];
    w[j++] = 'H', w[j] = 0;
    text((SCREEN_W - text_width(w, FONT_SMALL)) / 2, STATUS_Y, w, DIM, FONT_SMALL);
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


/* ---- the picture (FX), three views: the animation of the texture under the values, the spectrum's bars under the
 * values, or the animation on the whole screen with only a line of text above and below. Drawn the same way as the
 * bars: only what moved. */
#define QUIETUDE_VERSION "1.0"
#define FULL_Y 24 /* the whole-screen animation: rows 24 .. 215 */
static int viz_y0 = BARS_BASE - VIZ_H, viz_h = VIZ_H;
static uint8_t viz_reset = 1, viz_blank = 1;
static int8_t viz_tex_drawn = -1;
static uint32_t viz_t, viz_rng = 0x2545F491u;
static uint8_t fire_heat[VIZ_FW * VIZ_FHMAX], fire_shown[VIZ_FW * VIZ_FHMAX];
static uint16_t fire_pal[16];
static viz_drop_t drops[VIZ_DROPS_MAX];
static uint8_t fan_phase, grain_x[120], grain_y[120];
static int16_t womb_w[VIZ_HMAX]; /* the half width drawn on each row of the heart's disc */
static uint8_t train_off, bolt_on;
static int16_t bolt_x[9];

static void view_geometry(void) {
  viz_y0 = view == VIEW_FULL ? FULL_Y : BARS_BASE - VIZ_H;
  viz_h = view == VIEW_FULL ? VIZ_HMAX : VIZ_H;
}

/* a rectangle in animation coordinates, clipped to it */
static void vrect(int x, int y, int w, int h, uint16_t c) {
  int x1 = x + w, y1 = y + h;
  x = x < 0 ? 0 : x, y = y < 0 ? 0 : y, x1 = x1 > VIZ_W ? VIZ_W : x1, y1 = y1 > viz_h ? viz_h : y1;
  if (x1 > x && y1 > y) {
    rect(x, viz_y0 + y, x1 - x, y1 - y, c);
  }
}

/* ---- the animations of the ten textures, version B. Each preset has its own function (anim_fire, anim_rain, ...), so any
 * of them can be taken on its own. They only draw: the maths that is tested (viz.c) is the same. */
#define SPARKS 16
#define RIPPLES 8
#define FLIES 120
typedef struct {
  int16_t x, y;
  int8_t vx, vy;
  uint8_t life;
} spark_t;
typedef struct {
  int16_t x, y;
  uint8_t r;
} ripple_t;
static spark_t sparks[SPARKS];
static ripple_t ripples[RIPPLES];
static uint8_t fly_life[FLIES], flash, ring_age[3], pole_off, far_off;
static int16_t br_x[5], sea_cache[3 * VIZ_COLS];
static uint32_t womb_ms, womb_at; /* where the drawn heart is in its beat, and when that was */
static uint8_t womb_first, train_rest[3]; /* the parts of a pixel the train's three layers still owe */

/* a line in animation coordinates, its ends held inside the band */
static void vline(int x0, int y0, int x1, int y1, uint16_t c) {
  int ymax = viz_h - 1;
  x0 = x0 < 0 ? 0 : x0 > VIZ_W - 1 ? VIZ_W - 1 : x0, x1 = x1 < 0 ? 0 : x1 > VIZ_W - 1 ? VIZ_W - 1 : x1;
  y0 = y0 < 0 ? 0 : y0 > ymax ? ymax : y0, y1 = y1 < 0 ? 0 : y1 > ymax ? ymax : y1;
  line(x0, viz_y0 + y0, x1, viz_y0 + y1, c);
}

/* an ellipse outline of seg segments */
static void vellipse(int cx, int cy, int a, int b, int seg, uint16_t c) {
  int px = cx + a, py = cy;
  for (int i = 1; i <= seg; i++) {
    uint32_t ang = (uint32_t)i * 256u / (uint32_t)seg;
    int x = cx + viz_sin(ang + 64u) * a / 127, y = cy + viz_sin(ang) * b / 127;
    vline(px, py, x, y, c);
    px = x, py = y;
  }
}

static uint16_t scale565(int r, int g, int b, int k, int kmax) { /* a colour dimmed to k / kmax */
  return RGB(r * k / kmax, g * k / kmax, b * k / kmax);
}

/* FIRE: a deeper palette (embers, red, orange, gold, a white-hot core) and sparks that leave the flames and cool as they rise */
static void anim_fire(int amt, int big, int fh) {
  int sc = big ? 3 : 2;
  for (int i = 0; i < SPARKS; i++) { /* wipe a spark by asking the fire to repaint the cells under it */
    if (sparks[i].life) {
      for (int cy = sparks[i].y / 4; cy <= (sparks[i].y + sc - 1) / 4; cy++) {
        for (int cx = sparks[i].x / 4; cx <= (sparks[i].x + sc - 1) / 4; cx++) {
          if (cx >= 0 && cx < VIZ_FW && cy >= 0 && cy < fh) {
            fire_shown[cy * VIZ_FW + cx] = 0xFF;
          }
        }
      }
    }
  }
  viz_fire_step(fire_heat, &viz_rng, amt, fh);
  for (int y = 0; y < fh; y++) {
    for (int x = 0; x < VIZ_FW; x++) {
      int i = y * VIZ_FW + x, c = fire_heat[i] >> 4;
      if (c != fire_shown[i]) {
        fire_shown[i] = (uint8_t)c;
        rect(x * 4, viz_y0 + y * 4, 4, 4, fire_pal[c]);
      }
    }
  }
  if (amt > 4 && viz_rand(&viz_rng) % 100u < (uint32_t)(amt / 3 + 8)) {
    for (int i = 0; i < SPARKS; i++) {
      if (!sparks[i].life) {
        sparks[i].x = (int16_t)(20 + viz_rand(&viz_rng) % (VIZ_W - 40));
        sparks[i].y = (int16_t)(viz_h - 6 - (int)(viz_rand(&viz_rng) % (uint32_t)(viz_h / 3)));
        sparks[i].vx = (int8_t)((int)(viz_rand(&viz_rng) % 5u) - 2);
        sparks[i].vy = (int8_t)(-(1 + (int)(viz_rand(&viz_rng) % 3u)) * (big ? 2 : 1));
        sparks[i].life = (uint8_t)(18 + viz_rand(&viz_rng) % 30u);
        break;
      }
    }
  }
  for (int i = 0; i < SPARKS; i++) {
    spark_t *s = &sparks[i];
    if (!s->life) {
      continue;
    }
    s->life--, s->x = (int16_t)(s->x + s->vx), s->y = (int16_t)(s->y + s->vy);
    if (s->y < 0 || s->x < 0 || s->x > VIZ_W - sc) {
      s->life = 0;
      continue;
    }
    vrect(s->x, s->y, sc, sc, s->life > 24 ? RGB(255, 240, 170) : s->life > 12 ? RGB(255, 150, 30) : RGB(200, 45, 0));
  }
}

/* RAIN: drops fall; where one lands, a ring spreads over the ground and fades */
static void anim_rain(int amt, int big, int ndrops, int nmax) {
  int w = big ? 3 : 2, maxr = big ? 26 : 13;
  for (int i = 0; i < RIPPLES; i++) {
    if (ripples[i].r) {
      vellipse(ripples[i].x, ripples[i].y, ripples[i].r, ripples[i].r / 3 + 1, 12, BLACK);
    }
  }
  for (int i = 0; i < nmax; i++) {
    vrect(drops[i].x, drops[i].y, w, drops[i].len, BLACK);
    if (i < ndrops) {
      int ox = drops[i].x, oy = drops[i].y;
      viz_drop_step(&drops[i], &viz_rng, 0, amt / 25, viz_h);
      if (drops[i].y < oy) { /* it landed */
        for (int k = 0; k < RIPPLES; k++) {
          if (!ripples[k].r) {
            ripples[k].x = (int16_t)ox, ripples[k].r = 2;
            ripples[k].y = (int16_t)(viz_h - 3 - (int)(viz_rand(&viz_rng) % (uint32_t)(viz_h / 6 + 1)));
            break;
          }
        }
      }
      vrect(drops[i].x, drops[i].y, w, drops[i].len, RGB(120, 175, 255));
    }
  }
  for (int i = 0; i < RIPPLES; i++) {
    if (ripples[i].r) {
      ripples[i].r++;
      if (ripples[i].r > maxr) {
        ripples[i].r = 0;
      } else {
        vellipse(ripples[i].x, ripples[i].y, ripples[i].r, ripples[i].r / 3 + 1, 12, scale565(150, 205, 255, maxr + 1 - ripples[i].r, maxr));
      }
    }
  }
}

/* THUNDER: dark rain; now and then a branching bolt that lights the whole sky for two frames and fades */
static void anim_thunder(int amt, int big, int ndrops, int nmax) {
  int w = big ? 3 : 2, filled = 0;
  if (!flash && viz_rand(&viz_rng) % 60u == 0) {
    br_x[0] = bolt_x[0] = (int16_t)(40 + viz_rand(&viz_rng) % 160u);
    for (int i = 1; i < 9; i++) {
      bolt_x[i] = (int16_t)(bolt_x[i - 1] + (int)(viz_rand(&viz_rng) % 31u) - 15);
    }
    br_x[0] = bolt_x[3];
    for (int i = 1; i < 5; i++) {
      br_x[i] = (int16_t)(br_x[i - 1] + (int)(viz_rand(&viz_rng) % 25u) - 4 + (bolt_x[8] > bolt_x[0] ? 8 : -8));
    }
    flash = 3;
  }
  if (flash) {
    rect(0, viz_y0, VIZ_W, viz_h, flash == 3 ? RGB(34, 42, 78) : flash == 2 ? RGB(15, 19, 38) : BLACK);
    filled = 1;
    if (flash >= 2) {
      uint16_t c = flash == 3 ? RGB(255, 255, 240) : RGB(200, 200, 170);
      for (int i = 0; i < 8; i++) {
        vline(bolt_x[i], i * viz_h / 8, bolt_x[i + 1], (i + 1) * viz_h / 8, c);
        vline(bolt_x[i] + 1, i * viz_h / 8, bolt_x[i + 1] + 1, (i + 1) * viz_h / 8, c);
      }
      for (int i = 0; i < 4; i++) {
        vline(br_x[i], (3 + i) * viz_h / 8, br_x[i + 1], (4 + i) * viz_h / 8, c);
      }
    }
    flash--;
  }
  for (int i = 0; i < nmax; i++) {
    if (!filled) {
      vrect(drops[i].x, drops[i].y, w, drops[i].len, BLACK);
    }
    if (i < ndrops) {
      viz_drop_step(&drops[i], &viz_rng, 0, amt / 25, viz_h);
      vrect(drops[i].x, drops[i].y, w, drops[i].len, RGB(90, 120, 180));
    }
  }
}

/* WIND: streaks that snake as they fly, the faster ones brighter */
static void wind_streak(const viz_drop_t *d, int th, uint16_t c, uint32_t t, int fast) {
  int amp = viz_h > VIZ_H ? 7 : 3, px = d->x, py = d->y + viz_sin((uint32_t)(px & 255) * 3u + t * 5u) * amp / 127;
  for (int k = 1; k <= 4; k++) {
    int x = d->x + k * d->len / 4, y = d->y + viz_sin((uint32_t)(x & 255) * 3u + t * 5u) * amp / 127;
    vline(px, py, x, y, c);
    if (th > 1) {
      vline(px, py + 1, x, y + 1, c);
    }
    px = x, py = y;
  }
  (void)fast;
}

static void anim_wind(int amt, int big, int ndrops, int nmax) {
  int boost = amt / 16 + ((viz_sin(viz_t * 3) + 127) >> 6), th = big ? 2 : 1;
  for (int i = 0; i < nmax; i++) {
    wind_streak(&drops[i], th, BLACK, viz_t - 1u, 0);
    if (i < ndrops) {
      viz_drop_step(&drops[i], &viz_rng, 1, boost, viz_h);
      wind_streak(&drops[i], th, drops[i].speed + boost > 9 ? RGB(228, 235, 245) : RGB(150, 168, 190), viz_t, 1);
    }
  }
}

/* STREAM: ribbons of water that ripple as they run, with glints on top */
static void ribbon(int row, int idx, uint16_t c, uint32_t t) {
  int amp = viz_h > VIZ_H ? 6 : 3, px = 0, py = row + viz_sin(t * (uint32_t)(5 + idx * 2)) * amp / 127;
  for (int k = 1; k <= 8; k++) {
    int x = k * 30, y = row + viz_sin((uint32_t)x * 2u + t * (uint32_t)(5 + idx * 2)) * amp / 127;
    vline(px, py, x, y, c);
    vline(px, py + 1, x, y + 1, c);
    px = x, py = y;
  }
}

static void anim_stream(int amt, int big, int ndrops, int nmax) {
  int nr = big ? 10 : 4, boost = 1 + amt / 40;
  static const uint16_t col[3] = {RGB(35, 140, 180), RGB(80, 195, 225), RGB(25, 105, 155)};
  for (int i = 0; i < nr; i++) {
    ribbon((i + 1) * viz_h / (nr + 1), i, BLACK, viz_t - 1u);
  }
  for (int i = 0; i < nmax; i++) {
    vrect(drops[i].x, drops[i].y, drops[i].len / 3 + 2, 2, BLACK);
    if (i < ndrops / 2) {
      viz_drop_step(&drops[i], &viz_rng, 1, boost, viz_h);
    }
  }
  for (int i = 0; i < nr; i++) {
    ribbon((i + 1) * viz_h / (nr + 1), i, col[i % 3], viz_t);
  }
  for (int i = 0; i < ndrops / 2; i++) {
    vrect(drops[i].x, drops[i].y, drops[i].len / 3 + 2, 2, RGB(210, 245, 255));
  }
}

/* WOMB: the heart swells with each beat and, on every beat, a ring leaves it and spreads out, fading */
static void anim_womb(int big) {
  int rmax = viz_h / 4, rmin = rmax * 6 / 10, cy = viz_h / 2, rlim = viz_h / 2 - 1;
  uint32_t ms = millis(), period = (850u * texture_stretch[pace_now()]) >> 8; /* as slow as the sound's; the pulse itself keeps its shape */
  womb_ms += ms - womb_at, womb_at = ms;
  for (int k = 0; k < 3; k++) {
    if (ring_age[k]) {
      int b = rmax + 2 + ring_age[k] * (rlim - rmax - 2) / 30;
      vellipse(120, cy, b * 5 / 2, b, 16, BLACK);
    }
  }
  for (int k = 0; k < 3; k++) { /* what was drawn is gone: the rings move on one step */
    if (ring_age[k]) {
      ring_age[k] = ring_age[k] >= 30 ? 0 : (uint8_t)(ring_age[k] + 1);
    }
  }
  if (womb_first || womb_ms >= period) { /* a new beat */
    womb_ms = womb_first || womb_ms >= 2 * period ? 0 : womb_ms - period, womb_first = 0;
    for (int k = 0; k < 3; k++) {
      if (!ring_age[k]) {
        ring_age[k] = 1;
        break;
      }
    }
  }
  int r = rmin + (rmax - rmin) * viz_heart(womb_ms < 849 ? womb_ms : 849) / 255;
  for (int dy = -rmax; dy <= rmax; dy++) {
    int wd = dy > r || -dy > r ? 0 : viz_isqrt(r * r - dy * dy), old = womb_w[cy + dy];
    if (wd == old) {
      continue;
    }
    uint16_t c = wd > old ? RGB(240, 95, 130) : BLACK;
    int a = wd > old ? old : wd, b = wd > old ? wd : old;
    vrect(120 - b, cy + dy, b - a, 1, c);
    vrect(120 + a, cy + dy, b - a, 1, c);
    womb_w[cy + dy] = (int16_t)wd;
  }
  (void)big;
  for (int k = 0; k < 3; k++) {
    if (ring_age[k]) {
      int b = rmax + 2 + ring_age[k] * (rlim - rmax - 2) / 30;
      vellipse(120, cy, b * 5 / 2, b, 16, scale565(240, 95, 130, 31 - ring_age[k], 30));
    }
  }
}

/* TRAIN: a night ride: far lights, telegraph poles with their wires, and the sleepers under the rails, each at its own speed */
static void anim_train(int amt, int big) {
  int step = 4 + amt / 12, pct = TEX_PACE_PCT(pace_now()), yr1 = viz_h * 7 / 10, yr2 = viz_h * 9 / 10, yp = viz_h / 8, th = yr2 - yr1 + 6;
  (void)big;
  for (int k = 0; k < 4; k++) {
    vrect(far_off + k * 80, viz_h * 5 / 12, 3, 3, BLACK);
  }
  for (int k = 0; k < 3; k++) {
    vrect(pole_off + k * 96 - 96, yp, 12, yr1 - yp - 2, BLACK);
  }
  for (int k = 0; k < 6; k++) {
    vrect(train_off + k * 48, yr1 - 3, 10, th, BLACK);
  }
  far_off = (uint8_t)((far_off + 80 - viz_scroll(&train_rest[0], (step + 2) / 3, pct) % 80) % 80);
  pole_off = (uint8_t)((pole_off + 96 - viz_scroll(&train_rest[1], step * 6 / 10, pct) % 96) % 96);
  train_off = (uint8_t)((train_off + 48 - viz_scroll(&train_rest[2], step, pct)) % 48);
  for (int k = 0; k < 4; k++) {
    vrect(far_off + k * 80, viz_h * 5 / 12, 3, 3, RGB(235, 200, 110));
  }
  for (int k = 0; k < 3; k++) {
    int x = pole_off + k * 96 - 96;
    vrect(x + 4, yp, 3, yr1 - yp - 2, RGB(105, 78, 55));
    vrect(x, yp + 2, 12, 2, RGB(105, 78, 55));
  }
  vrect(0, yp + 3, VIZ_W, 1, RGB(120, 125, 135));
  vrect(0, yp + 8, VIZ_W, 1, RGB(120, 125, 135));
  for (int k = 0; k < 6; k++) {
    vrect(train_off + k * 48, yr1 - 3, 10, th, RGB(120, 85, 60));
  }
  vrect(0, yr1, VIZ_W, 3, RGB(200, 205, 215));
  vrect(0, yr2, VIZ_W, 3, RGB(200, 205, 215));
}

/* CRICKETS: fireflies that glow up, hang, and fade out in one place, then light somewhere else; grass at the bottom */
static void anim_crickets(int amt, int big) {
  int dots = (10 + amt * 20 / 100) * (big ? 3 : 1), gh = big ? 18 : 8, ymax = viz_h - gh - 8;
  dots = dots > FLIES ? FLIES : dots;
  for (int i = 0; i < FLIES; i++) {
    if (fly_life[i] != 255) {
      vrect(grain_x[i] - 1, grain_y[i] - 1, 5, 5, BLACK);
    }
    if (i >= dots) {
      fly_life[i] = 255;
      continue;
    }
    if (fly_life[i] == 255 || ++fly_life[i] >= 48) {
      fly_life[i] = fly_life[i] == 255 ? (uint8_t)(viz_rand(&viz_rng) % 48u) : 0; /* new ones start at any point of their glow */
      grain_x[i] = (uint8_t)(2 + viz_rand(&viz_rng) % (VIZ_W - 5));
      grain_y[i] = (uint8_t)(2 + viz_rand(&viz_rng) % (uint32_t)(ymax - 2));
    }
    int b = fly_life[i] < 24 ? fly_life[i] : 47 - fly_life[i];
    if (b > 3) {
      vrect(grain_x[i] - 1, grain_y[i] - 1, 5, 5, RGB(b * 3, b * 4, 0));
    }
    if (b > 6) {
      vrect(grain_x[i], grain_y[i], 3, 3, RGB(110 + b * 6, 150 + b * 4, 20));
    }
  }
}

/* SEA: three swells one behind the other, each in its own blue and its own rhythm, with foam on the nearest */
static void anim_sea(int amt, int big) {
  int amp = (3 + amt * 15 / 100) * (big ? 3 : 1), sh = viz_h / 6, hmax = viz_h - 2;
  for (int c = 0; c < VIZ_COLS; c++) {
    int yb = viz_wave_y(c + 23, viz_t * 2u / 3u, amp * 6 / 10, viz_h) - sh;
    int ym = viz_wave_y(c, viz_t, amp, viz_h);
    int yf = viz_wave_y(c + 41, viz_t * 3u / 2u + 9u, amp * 8 / 10, viz_h) + sh;
    yb = yb < 1 ? 1 : yb > hmax ? hmax : yb, yf = yf < 1 ? 1 : yf > hmax ? hmax : yf;
    if (yb == sea_cache[c] && ym == sea_cache[VIZ_COLS + c] && yf == sea_cache[2 * VIZ_COLS + c]) {
      continue;
    }
    sea_cache[c] = (int16_t)yb, sea_cache[VIZ_COLS + c] = (int16_t)ym, sea_cache[2 * VIZ_COLS + c] = (int16_t)yf;
    vrect(c * 4, 0, 4, viz_h, BLACK);
    vrect(c * 4, yb, 4, viz_h - yb, RGB(12, 42, 100));
    vrect(c * 4, ym, 4, viz_h - ym, RGB(28, 95, 190));
    vrect(c * 4, ym, 4, 1, RGB(120, 185, 245));
    vrect(c * 4, yf, 4, viz_h - yf, RGB(55, 140, 225));
    vrect(c * 4, yf, 4, 2, RGB(205, 238, 255));
  }
}

/* FAN: five blades, each trailing a dim wake, inside a guard ring */
static void fan_blades(int phase, int draw) {
  int r = viz_h / 2 - 8, r0 = r / 4 + 3, cy = viz_y0 + viz_h / 2, nw = viz_h > VIZ_H ? 6 : 2;
  for (int k = 0; k < 5; k++) {
    int a = phase + k * 51;
    for (int pass = 0; pass < 2; pass++) { /* the wake first, then the blade */
      uint16_t c = !draw ? BLACK : pass == 0 ? RGB(85, 42, 58) : ACCENT;
      int base = a - (pass == 0 ? 12 : 0);
      for (int w = 0; w < nw; w++) {
        int a0 = base + w * 3, a1 = base + 8 + w * 3;
        line(120 + viz_sin(a0 + 64) * r0 / 128, cy + viz_sin(a0) * r0 / 128, 120 + viz_sin(a1 + 64) * r / 128, cy + viz_sin(a1) * r / 128, c);
      }
    }
  }
  int hub = viz_h > VIZ_H ? 16 : 8;
  rect(120 - hub / 2, cy - hub / 2, hub, hub, RGB(190, 100, 120));
  rect(120 - hub / 4, cy - hub / 4, hub / 2, hub / 2, WHITE);
}

static void anim_fan(int amt) {
  fan_blades(fan_phase, 0);
  fan_phase = (uint8_t)(fan_phase + 2 + amt * 22 / 100);
  fan_blades(fan_phase, 1);
}

static void viz_update(int live) {
  int tex = saved.texture, amt = saved.tex_amt, big = viz_h > VIZ_H, fh = viz_h / 4;
  int ndrops = (4 + amt * (VIZ_DROPS - 4) / 100) * (big ? 3 : 1), nmax = big ? VIZ_DROPS_MAX : VIZ_DROPS;
  if (!live) {
    if (!viz_blank) {
      rect(0, viz_y0, VIZ_W, viz_h, BLACK); /* silence: nothing moves */
      viz_blank = 1;
    }
    viz_reset = 1;
    return;
  }
  if (viz_reset || viz_tex_drawn != tex) {
    rect(0, viz_y0, VIZ_W, viz_h, BLACK);
    viz_reset = 0, viz_blank = 0, viz_tex_drawn = (int8_t)tex;
    for (int i = 0; i < VIZ_FW * VIZ_FHMAX; i++) fire_heat[i] = fire_shown[i] = 0;
    for (int i = 0; i < VIZ_DROPS_MAX; i++) viz_drop_init(&drops[i], &viz_rng, tex == TEX_WIND || tex == TEX_STREAM, viz_h);
    for (int i = 0; i < VIZ_HMAX; i++) womb_w[i] = 0;
    bolt_on = 0, flash = 0, womb_first = 1;
    for (int i = 0; i < SPARKS; i++) sparks[i].life = 0;
    for (int i = 0; i < RIPPLES; i++) ripples[i].r = 0;
    for (int i = 0; i < 3; i++) ring_age[i] = 0;
    for (int i = 0; i < 3 * VIZ_COLS; i++) sea_cache[i] = -1;
    for (int i = 0; i < 120; i++) grain_x[i] = grain_y[i] = 0, fly_life[i] = 255;
    static const uint8_t pr[16] = {0, 30, 70, 120, 170, 215, 245, 255, 255, 255, 255, 255, 255, 255, 255, 255};
    static const uint8_t pg[16] = {0, 0, 2, 8, 24, 50, 80, 115, 150, 185, 215, 235, 245, 250, 252, 255};
    static const uint8_t pb[16] = {0, 0, 0, 0, 0, 4, 8, 14, 24, 40, 70, 110, 150, 190, 225, 245};
    for (int c = 0; c < 16; c++) fire_pal[c] = RGB(pr[c], pg[c], pb[c]);
    if (tex == TEX_FAN) {
      vellipse(120, viz_h / 2, viz_h / 2 - 2, viz_h / 2 - 2, 28, RGB(80, 86, 98));
    } else if (tex == TEX_CRICKETS) { /* grass, drawn once */
      int gh = big ? 18 : 8;
      for (int x = 2; x < VIZ_W; x += 4) {
        int hgt = 3 + (int)(viz_rand(&viz_rng) % (uint32_t)gh), lean = (int)(viz_rand(&viz_rng) % 5u) - 2;
        vline(x, viz_h - 1, x + lean, viz_h - 1 - hgt, RGB(20, 70 + (int)(viz_rand(&viz_rng) % 40u), 30));
      }
    }
  }
  viz_t++;
  if (tex == TEX_FIRE) {
    anim_fire(amt, big, fh);
  } else if (tex == TEX_RAIN) {
    anim_rain(amt, big, ndrops, nmax);
  } else if (tex == TEX_THUNDER) {
    anim_thunder(amt, big, ndrops, nmax);
  } else if (tex == TEX_WIND) {
    anim_wind(amt, big, ndrops, nmax);
  } else if (tex == TEX_STREAM) {
    anim_stream(amt, big, ndrops, nmax);
  } else if (tex == TEX_WOMB) {
    anim_womb(big);
  } else if (tex == TEX_TRAIN) {
    anim_train(amt, big);
  } else if (tex == TEX_CRICKETS) {
    anim_crickets(amt, big);
  } else if (tex == TEX_SEA) {
    anim_sea(amt, big);
  } else if (tex == TEX_FAN) {
    anim_fan(amt);
  } else { /* no texture: the grain of the noise itself, dots as white, pink or brown as the colour */
    uint16_t c = saved.colour < 40 ? WHITE : saved.colour < 90 ? ACCENT : RGB(160, 100, 70);
    int dots = (8 + saved.level * 32 / 100) * (big ? 3 : 1);
    for (int i = 0; i < 120; i++) {
      vrect(grain_x[i], grain_y[i], 2, 2, BLACK);
      if (i < dots) {
        grain_x[i] = (uint8_t)(viz_rand(&viz_rng) % (VIZ_W - 2)), grain_y[i] = (uint8_t)(viz_rand(&viz_rng) % (uint32_t)(viz_h - 2));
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
  const char *t = "QUIETUDE";
  int x = (SCREEN_W - text_width(t, FONT_BIG)) / 2;
  text(x + 3, 43, t, DEEP, FONT_BIG);
  text(x, 40, t, WHITE, FONT_BIG);
  text((SCREEN_W - text_width("WHITE NOISE GENERATOR", FONT_SMALL)) / 2, 84, "WHITE NOISE GENERATOR", DEEP, FONT_SMALL); /* on the pink: no black box */
  rect(60, 106, 120, 2, WHITE);
  text((SCREEN_W - text_width("SOUND TO SOFTEN THE WORLD", FONT_SMALL)) / 2, 204, "SOUND TO SOFTEN THE WORLD", DEEP, FONT_SMALL);
  text((SCREEN_W - text_width("FM-1  V" QUIETUDE_VERSION, FONT_SMALL)) / 2, 222, "FM-1  V" QUIETUDE_VERSION, WHITE, FONT_SMALL);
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
static int stats_y0 = BARS_BASE - SPEC_H; /* the top of the first line: the spectrum's place, or under the colour name */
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
  rect(0, stats_y0 + row * 16, SCREEN_W, 16, BLACK);
  text(8, stats_y0 + row * 16, t, row == 3 && b > 0 ? WHITE : ACCENT, FONT_SMALL);
}

/* The toast: while a control turns, what it is and its value, big, in the place of the four small values (on the
 * whole-screen view, in the top line). It goes after TOAST_MS. */
enum { T_NONE, T_COLOUR, T_WIDTH, T_LEVEL, T_SLEEP, T_TONE, T_TEX, T_AMT, T_WAKE, T_PACE };
#define TOAST_MS 1500u
static uint8_t toast_ctl;
static uint32_t toast_at;

static void cat(char *d, int *i, const char *s) {
  while (*s) d[(*i)++] = *s++;
  d[*i] = 0;
}
static void cat_int(char *d, int *i, int v, int plus) {
  char n[12];
  format_int(n, v);
  if (plus && v > 0) d[(*i)++] = '+';
  cat(d, i, n);
}

static void toast_text(char *label, char *value) {
  int i = 0, j = 0;
  label[0] = value[0] = 0;
  switch (toast_ctl) {
  case T_COLOUR: cat(label, &i, "KNOB1  COLOUR"), cat_int(value, &j, saved.colour, 0); break;
  case T_WIDTH: cat(label, &i, "KNOB2  STEREO WIDTH"), cat_int(value, &j, saved.width, 0), cat(value, &j, "%"); break;
  case T_LEVEL: cat(label, &i, "KNOB3  LEVEL"), cat_int(value, &j, saved.level, 0), cat(value, &j, "%"); break;
  case T_SLEEP:
    cat(label, &i, "KNOB4  SLEEP TIMER");
    if (saved.sleep == 0) {
      cat(value, &j, "OFF");
    } else {
      cat_int(value, &j, sleep_minutes[saved.sleep], 0), cat(value, &j, " MIN");
    }
    break;
  case T_TONE: cat(label, &i, "SELECT  TONE"), cat_int(value, &j, 5 * saved.tone, 1); break;
  case T_TEX: cat(label, &i, "PRESETS  TEXTURE"), cat(value, &j, TEX_NAME[saved.texture]); break;
  case T_AMT: cat(label, &i, "ALGORITHM  AMOUNT"), cat_int(value, &j, saved.tex_amt, 0), cat(value, &j, "%"); break;
  case T_WAKE:
    cat(label, &i, "EDIT  WAKE UP");
    if (saved.wake == 0) {
      cat(value, &j, "OFF");
    } else {
      cat_int(value, &j, wake_hours[saved.wake], 0), cat(value, &j, " H");
    }
    break;
  case T_PACE: cat(label, &i, saved.texture == TEX_TRAIN ? "OCT  TRAIN SPEED" : "OCT  HEARTBEAT SPEED"), cat_int(value, &j, TEX_PACE_PCT(pace_now()), 0), cat(value, &j, "%"); break;
  default: break;
  }
}

/* ---- max bright: a white screen, the sleep timer big, what plays below it. Drawn again when a figure changes. */
#define INK RGB(20, 20, 24)
#define GREY RGB(110, 110, 118)
static void bright_row(int y, const char *s, uint16_t c, int font) {
  rect(0, y, SCREEN_W, text_height(font), WHITE);
  text((SCREEN_W - text_width(s, font)) / 2, y, s, c, font);
}

static void draw_bright(int play, const sleeptimer_t *t, int full) {
  char v[24], w[40];
  int i = 0;
  if (full) {
    clear(WHITE);
    bright_row(14, "QUIETUDE", RGB(190, 45, 90), FONT_BIG);
    bright_row(72, "SLEEP TIMER", GREY, FONT_SMALL);
    bright_row(218, "HOLD GLO TO EXIT", GREY, FONT_SMALL);
  }
  v[0] = 0;
  if (t->idx == 0) {
    cat(v, &i, "OFF");
  } else if (play) {
    uint32_t left = sleeptimer_left_s(t);
    cat_int(v, &i, (int)(left / 60), 0);
    v[i++] = ':', v[i++] = (char)('0' + (left % 60) / 10), v[i++] = (char)('0' + (left % 60) % 10), v[i] = 0;
  } else {
    cat_int(v, &i, sleep_minutes[t->idx], 0), cat(v, &i, " MIN");
  }
  bright_row(94, v, INK, FONT_BIG);
  i = 0, w[0] = 0;
  cat(w, &i, colour_name(saved.colour));
  if (saved.texture != TEX_NONE) {
    cat(w, &i, "  "), cat(w, &i, TEX_NAME[saved.texture]), cat(w, &i, " "), cat_int(w, &i, saved.tex_amt, 0), cat(w, &i, "%");
  }
  bright_row(150, w, INK, FONT_SMALL);
  bright_row(176, play ? "PLAYING" : "STOPPED", play ? RGB(190, 45, 90) : GREY, FONT_SMALL);
}

static void draw_title(void);

/* the four small values, or the toast in their place */
static void draw_values(void) {
  if (view == VIEW_FULL) {
    draw_title(); /* the toast, if any, is in the top line */
    return;
  }
  rect(0, TOAST_Y, SCREEN_W, 48, BLACK);
  if (toast_ctl) {
    char label[32], value[24];
    toast_text(label, value);
    draw_centered(0, SCREEN_W, TOAST_Y, label, DIM, FONT_SMALL);
    draw_centered(0, SCREEN_W, TOAST_Y + 16, value, ACCENT, FONT_BIG);
    return;
  }
  draw_value(0, "COLOUR", saved.colour);
  draw_value(1, "WIDTH", saved.width);
  draw_value(2, "LEVEL", saved.level);
  draw_value(3, "TONE", 5 * saved.tone);
}

static void toast(int ctl, uint32_t now) {
  toast_ctl = (uint8_t)ctl, toast_at = now;
}

/* The title row: the scene that sounds, or what SAVE is waiting for, or the name. On the whole-screen view it is one
 * small line with the colour after it, or the toast. */
static void draw_title(void) {
  char t[40];
  int i = 0;
  t[0] = 0;
  if (view == VIEW_FULL && toast_ctl) {
    char label[32], value[24];
    toast_text(label, value);
    cat(t, &i, label), cat(t, &i, "  "), cat(t, &i, value);
    draw_centered(0, SCREEN_W, 4, t, ACCENT, FONT_SMALL);
    return;
  }
  if (save_armed) {
    cat(t, &i, "SAVE: KEY");
  } else if (cur_scene >= 0 && cur_bank == 0) {
    t[i++] = (char)('1' + cur_scene), t[i++] = ' ', t[i] = 0;
    cat(t, &i, scene_factory_name[cur_scene]);
  } else if (cur_scene >= 0) {
    cat(t, &i, "USER ");
    t[i++] = (char)('1' + cur_scene), t[i] = 0;
    cat(t, &i, scene_empty(&saved.user[cur_scene]) ? " EMPTY" : "");
  } else {
    cat(t, &i, "QUIETUDE");
  }
  if (view == VIEW_FULL) {
    cat(t, &i, "  "), cat(t, &i, colour_name(saved.colour));
    draw_centered(0, SCREEN_W, 4, t, WHITE, FONT_SMALL);
    return;
  }
  draw_centered(0, SCREEN_W, 4, t, ACCENT, FONT_BIG);
}

/* Title, colour name and the values. */
static void draw_controls(void) {
  draw_title();
  if (view != VIEW_FULL) {
    draw_centered(0, SCREEN_W, NAME_Y, colour_name(saved.colour), WHITE, FONT_BIG);
  }
  draw_values();
}

static scene_t capture(void) {
  scene_t c = {saved.colour, saved.width, saved.level, saved.texture, saved.tex_amt, saved.tone, (uint8_t)pace_now()};
  return c;
}
static int same(const scene_t *a, const scene_t *b) {
  return a->colour == b->colour && a->width == b->width && a->level == b->level && a->texture == b->texture && a->tex_amt == b->tex_amt && a->tone == b->tone && a->pace == b->pace;
}

/* The whole screen but the status rows, from the saved values: at power-on and when night mode lets go. */
static void draw_all(void) {
  clear(BLACK);
  for (int b = 0; b < SPEC_BARS; b++) {
    shown[b] = 0; /* the bars are gone with the clear */
  }
  view_geometry();
  viz_reset = 1, viz_blank = 1;
  draw_controls();
}

/* a save of 1.0 or before: the same settings, at the pace they had. 0: there was one */
static int load4(void) {
  saved4_t o;
  if (settings_load(&o, sizeof o) != 0 || o.magic != SAVED4_MAGIC) {
    return -1;
  }
  saved.magic = SAVED_MAGIC;
  saved.colour = o.colour, saved.width = o.width, saved.level = o.level, saved.sleep = o.sleep;
  saved.texture = o.texture, saved.tex_amt = o.tex_amt, saved.tone = o.tone, saved.wake = o.wake;
  for (int i = 0; i < SCENES; i++) {
    const scene4_t *s = &o.user[i];
    saved.user[i] = (scene_t){s->colour, s->width, s->level, s->texture, s->tex_amt, s->tone, 0};
  }
  saved.pace[0] = saved.pace[1] = 0;
  return 0;
}

void setup(void) {
  if ((settings_load(&saved, sizeof saved) != 0 && load4() != 0) || saved.magic != SAVED_MAGIC || saved.colour > NOISE_COLOUR_BROWN || saved.width > 100 || saved.level > 100 || saved.sleep >= SLEEP_STEPS || saved.texture >= TEX_COUNT || saved.tex_amt > 100 || saved.tone < -TONE_STEPS || saved.tone > TONE_STEPS) {
    saved = (saved_t)SAVED_DEFAULT;
  }
  for (int i = 0; i < SCENES; i++) {
    if (!scene_valid(&saved.user[i])) {
      scene_clear(&saved.user[i]); /* one bad slot does not cost the others */
    }
  }
  if (saved.wake >= WAKE_STEPS) {
    saved.wake = 0; /* a save from before had padding here */
  }
  for (int i = 0; i < 2; i++) {
    if (saved.pace[i] >= TEX_PACES) {
      saved.pace[i] = 0;
    }
  }
  sleeptimer_arm(&timer, saved.sleep);
  wake_init(&wake);
  engine_init(&eng, micros() ^ 0x5EED1234u);
  publish(0);
  pbuf[pidx ^ 1] = pbuf[pidx]; /* both buffers start the same */

  night_init(&night);
  keylock_init(&lock);
  keylock_init(&bright);
  print("quietude: up");
}

void loop(void) {
  static uint32_t last_ms, changed_at, quiet_since, bars_at;
  static int32_t fade;
  static uint8_t play, dirty;
  static int drawn_sleep = -1;
  static int drawn_fade = -1, drawn_master = -1, screen_lit = 1, master_seen = -1, drawn_title = -1;
  static uint32_t armed_at, stats_at, last_sum, last_blocks, max_all;
  static uint8_t stats_on; /* ARP: 0 off, 1 the audio's load, 2 the screen's */
  static uint32_t draw_sum, draw_n, draw_max, draw_max_all, pass_max, pass_max_all, pass0;
  pass0 = micros();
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
  if (night_home(&night, !lock.on && button_held(BTN_HOME), now) && night.on) {
    bright.on = 0; /* night and max bright exclude each other */
  }
  if (keylock_update_ms(&bright, !lock.on && button_held(BTN_GLO), now, 1000u) && bright.on) {
    night.on = 0;
  }
  int lit = night_lit(&night, now) && !bright.on;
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
    if (wake.phase == WAKE_RISE || wake.phase == WAKE_ON) {
      play = 0; /* it woke you: PLAY stops it */
      wake_cancel(&wake);
    } else {
      play = !play;
      if (play) {
        sleeptimer_arm(&timer, saved.sleep); /* every start runs the timer from the full time */
        wake_start(&wake, saved.wake);       /* and the wake-up counts from here */
      } else {
        wake_cancel(&wake); /* stopped by hand: no wake-up */
      }
    }
    drawn_sleep = -99;
  }
  if (btn_p(BTN_EDIT)) { /* the gentle wake-up: OFF, 4 .. 10 h */
    saved.wake = (uint8_t)((saved.wake + 1) % WAKE_STEPS);
    if (wake.phase == WAKE_WAIT || (play && wake.phase == WAKE_OFF)) {
      wake_start(&wake, saved.wake); /* counts from now */
    }
    toast(T_WAKE, now);
    dirty = 1, changed_at = now;
  }
  if (btn_p(BTN_FX)) { /* the animation under the values -> the bars -> the animation on the whole screen */
    view = (uint8_t)((view + 1) % VIEWS);
    if (screen_lit) {
      draw_all();
      drawn_fade = drawn_master = -1, drawn_sleep = -99;
    } else {
      view_geometry();
    }
  }
  if (btn_p(BTN_ARP)) {
    stats_on = (uint8_t)((stats_on + 1) % 3);
    max_all = 0, prof_max = 0, prof_over = 0;
    last_sum = prof_sum, last_blocks = prof_blocks;
    draw_sum = draw_n = draw_max = draw_max_all = pass_max = pass_max_all = 0;
    stats_at = 0;
    viz_reset = 1, viz_blank = 0;
    if (screen_lit) {
      if (stats_on == 0) {
        draw_all(); /* the page that covered the values is gone */
        drawn_fade = drawn_master = -1, drawn_sleep = -99;
      } else {
        rect(0, BARS_BASE - SPEC_H, SCREEN_W, SPEC_H, BLACK); /* the spectrum's place */
        for (int b = 0; b < SPEC_BARS; b++) {
          shown[b] = 0;
        }
      }
    }
  }
  const scene_t before = capture();
  int c = clamp_int(saved.colour + 4 * accel(ENC_KNOB1, enc_in(ENC_KNOB1)), 0, NOISE_COLOUR_BROWN);
  int w = clamp_int(saved.width + 2 * accel(ENC_KNOB2, enc_in(ENC_KNOB2)), 0, 100);
  int l = clamp_int(saved.level + 2 * accel(ENC_KNOB3, enc_in(ENC_KNOB3)), 0, 100);
  if (c != saved.colour) {
    saved.colour = (uint8_t)c;
    toast(T_COLOUR, now);
    if (screen_lit && view != VIEW_FULL) {
      draw_centered(0, SCREEN_W, NAME_Y, colour_name(c), WHITE, FONT_BIG);
    }
    dirty = 1, changed_at = now;
  }
  if (w != saved.width) {
    saved.width = (uint8_t)w;
    toast(T_WIDTH, now);
    dirty = 1, changed_at = now;
  }
  if (l != saved.level) {
    saved.level = (uint8_t)l;
    toast(T_LEVEL, now);
    dirty = 1, changed_at = now;
  }
  int tn = clamp_int(saved.tone + (int)enc_in(ENC_SELECT), -TONE_STEPS, TONE_STEPS);
  if (tn != saved.tone) {
    saved.tone = (int8_t)tn;
    toast(T_TONE, now);
    dirty = 1, changed_at = now;
  }
  int tx = clamp_int(saved.texture + (int)enc_in(ENC_PRESETS), 0, TEX_COUNT - 1);
  int ta = clamp_int(saved.tex_amt + 5 * (int)enc_in(ENC_ALGORITHM), 0, 100);
  if (tx != saved.texture || ta != saved.tex_amt) {
    toast(tx != saved.texture ? T_TEX : T_AMT, now);
    saved.texture = (uint8_t)tx, saved.tex_amt = (uint8_t)ta;
    dirty = 1, changed_at = now;
    drawn_sleep = -99; /* redraw the bottom row */
  }
  {
    uint8_t *pace = pace_of(saved.texture);
    int slower = btn_p(BTN_OCT_DOWN), faster = btn_p(BTN_OCT_UP);
    if (pace && (slower || faster)) { /* at either end the toast still says where it is */
      uint8_t next = (uint8_t)clamp_int(*pace + slower - faster, 0, TEX_PACES - 1);
      if (next != *pace) { /* nothing changed: nothing to write to the flash */
        *pace = next;
        dirty = 1, changed_at = now;
      }
      toast(T_PACE, now);
    }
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
        if (pace_of(saved.texture)) {
          *pace_of(saved.texture) = sc->pace;
        }
        if (toast_ctl == T_PACE) {
          toast_ctl = T_NONE; /* it was about the texture that is leaving */
        }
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
    led_key(scene_key(n), (!night.on || night_lit(&night, now)) && (save_armed || n == cur_scene));
  }

  int s = clamp_int(saved.sleep + (int)enc_in(ENC_KNOB4), 0, SLEEP_STEPS - 1);
  if (s != saved.sleep) {
    saved.sleep = (uint8_t)s;
    sleeptimer_arm(&timer, s);
    dirty = 1, changed_at = now;
    toast(T_SLEEP, now);
  }
  /* the toast: drawn when a control turned this pass, gone TOAST_MS after the last turn */
  {
    static uint8_t drawn_ctl;
    static uint32_t drawn_at;
    if (toast_ctl && now - toast_at > TOAST_MS) {
      toast_ctl = 0;
    }
    if (screen_lit && stats_on != 2 && (toast_ctl != drawn_ctl || (toast_ctl && toast_at != drawn_at))) {
      drawn_ctl = toast_ctl, drawn_at = toast_at;
      draw_values();
    }
  }
  if (play && sleeptimer_tick(&timer, raw_dt)) {
    play = 0; /* the time is up: the last minute has already brought the sound to nothing */
  }
  if (wake_tick(&wake, raw_dt)) {
    if (play) {
      wake_cancel(&wake); /* it never stopped (no sleep timer): there is nothing to bring back */
    } else {
      play = 1; /* the wake-up: the sound comes back from nothing, with no sleep timer */
      sleeptimer_arm(&timer, 0);
    }
  }
  /* lights: off at night; all of them in max bright; else the buttons that do something */
  {
    static int8_t bg_was = -1;
    int blink = (now >> 9) & 1, fast = (now >> 7) & 1, dark = night.on && !bright.on && !night_lit(&night, now); /* night mode: dark, but lit with the screen while a touch wakes it */
    for (int b = 0; b < BTN_COUNT; b++) {
      int on = b == BTN_PLAY ? (play || blink) : b == BTN_SAVE ? (!save_armed || fast) : b == BTN_REC ? (!lock.on || blink) : b == BTN_FX || b == BTN_ARP || b == BTN_SEL || b == BTN_HOME || b == BTN_GLO || b == BTN_EDIT || (texture_has_pace(saved.texture) && ((b == BTN_OCT_DOWN && pace_now() < TEX_PACES - 1) || (b == BTN_OCT_UP && pace_now() > 0)));
      led_button(b, bright.on || (!dark && on));
    }
    if (bright.on) {
      for (int k = 0; k < KEY_COUNT; k++) {
        led_key(k, 1);
      }
    }
    if (bg_was != (int8_t)bright.on) {
      bg_was = (int8_t)bright.on;
      led_backlight(bright.on ? 2 : 0);
      if (!bright.on) {
        for (int k = 0; k < KEY_COUNT; k++) {
          led_key(k, 0); /* the scene keys are lit again below, next pass */
        }
      }
    }
  }

  /* fade, and the sound's parameters */
  if (play && fade < FADE_ONE) {
    fade = fade + (int32_t)dt * FADE_STEP > FADE_ONE ? FADE_ONE : fade + (int32_t)dt * FADE_STEP;
  } else if (!play && fade > 0) {
    fade = fade - (int32_t)dt * FADE_STEP < 0 ? 0 : fade - (int32_t)dt * FADE_STEP;
  }
  int32_t amp = MUL15(MUL15(fade >> 10, fade >> 10), MUL15(sleeptimer_gain_q15(&timer), wake_gain_q15(&wake)));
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

  { /* max bright: its own screen, drawn whole on entry, then when a figure changes */
    static int bright_shown, bdrawn_sleep, bdrawn_sig;
    if (bright.on) {
      int ss = timer.idx == 0 ? -1 : play ? (int)sleeptimer_left_s(&timer) : -2 - timer.idx;
      int sig = saved.colour | saved.texture << 8 | saved.tex_amt << 12 | play << 20;
      if (!bright_shown || ss != bdrawn_sleep || sig != bdrawn_sig) {
        draw_bright(play, &timer, !bright_shown);
        bright_shown = 1, bdrawn_sleep = ss, bdrawn_sig = sig;
      }
    } else {
      bright_shown = 0;
    }
  }

  /* screen: status when it changes, the spectrum at ~12 frames a second while there is sound to show */
  int fade_pct = (int)(fade >> 10) * 100 / 32768, master = (int)(master_knob() >> 3);
  int sleep_shown = timer.idx == 0 ? -1 : play ? (int)sleeptimer_left_s(&timer) : -2 - timer.idx;
  int wake_shown = (saved.wake << 20) | (wake.phase << 16) | (wake.phase == WAKE_WAIT ? (int)((wake_left_s(&wake) + 59u) / 60u) : 0); /* what the wake-up shows: its setting, phase, minutes */
  static int drawn_wake = -1;
  if (screen_lit && (fade_pct != drawn_fade || master != drawn_master || sleep_shown != drawn_sleep || wake_shown != drawn_wake)) {
    drawn_fade = fade_pct, drawn_master = master, drawn_sleep = sleep_shown, drawn_wake = wake_shown;
    draw_status(play, fade_pct, &timer);
  }
  if (stats_on == 1 && screen_lit && now - stats_at >= 500) {
    stats_at = now;
    stats_y0 = BARS_BASE - SPEC_H;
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
  if (stats_on != 1 && screen_lit && now - bars_at >= (view == VIEW_FULL ? 120u : 80u)) { /* the whole screen: fewer frames, more rows */
    bars_at = now;
    uint32_t t0 = micros();
    if (view == VIEW_BARS) {
      update_bars(active);
    } else {
      viz_update(active);
    }
    uint32_t d = micros() - t0; /* what drawing this frame took: it is the loop's longest job */
    draw_sum += d, draw_n++;
    if (d > draw_max) {
      draw_max = d;
    }
  }
  {
    uint32_t pd = micros() - pass0; /* this pass of loop(), before a flash save */
    if (pd > pass_max) {
      pass_max = pd;
    }
  }
  if (stats_on == 2 && screen_lit && now - stats_at >= 500 && draw_n) { /* the screen's page: under the colour name, or the title row on the whole screen */
    stats_at = now;
    if (draw_max > draw_max_all) {
      draw_max_all = draw_max;
    }
    if (pass_max > pass_max_all) {
      pass_max_all = pass_max;
    }
    if (view == VIEW_FULL) {
      char t[40];
      int i = 0;
      cat(t, &i, "DRAW "), cat_int(t, &i, (int)(draw_sum / draw_n), 0), cat(t, &i, " MAX "), cat_int(t, &i, (int)draw_max_all, 0), cat(t, &i, " US");
      draw_centered(0, SCREEN_W, 4, t, ACCENT, FONT_SMALL);
    } else {
      stats_y0 = TOAST_Y;
      stats_line(0, "DRAW AVG ", draw_sum / draw_n, " US", 0, 0);
      stats_line(1, "DRAW MAX ", draw_max_all, " US", 0, 0);
      stats_line(2, "PASS MAX ", pass_max_all, " US", 0, 0);
    }
    draw_sum = draw_n = draw_max = pass_max = 0;
  }

  /* save, but only in silence */
  if (dirty && !play && fade == 0 && !active && now - changed_at > 2000) {
    settings_save(&saved, sizeof saved);
    dirty = 0;
  }
}
