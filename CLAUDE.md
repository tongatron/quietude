# Quietude: white noise generator firmware for the M-VAVE FM-1

White, pink and brown noise made live (no loop to hear repeat), with a spectrum on the screen. Built on
[foma](https://github.com/konsumer/foma) (GPL-3.0-only): `platform/` is foma's, vendored, and is not ours to change.
`docs/foma.md` is foma's own README; `docs/index.html` is the project's home page (English, served at `/`);
`docs/design/index.html` is the design notes (Italian, on purpose: leave it Italian; served at `/design/`).

**Language:** everything in this repo is English (code, comments, on-device text, docs, commit messages), except
`docs/design/index.html`. The people working on it talk in Italian; that stays in chat.

## Commands

```sh
tests/run.sh               # host tests: spectrum, level, DC, headroom of the noise; the screen's analyser. No Docker.
tests/run.sh --sanitize    # the same under the undefined-behaviour sanitizer
tests/run.sh --calibrate   # print noise_gain / noise_comp, texture_gain, tone_comp (see "Calibration")
python3 tools/gen_tables.py --check   # src/ui/spectrum_tables.h is generated: rewrite it without --check
./fm1 dev                  # Docker: build, serve the emulator on http://localhost:8000, rebuild on save
./fm1 build                # Docker: build/quietude-VERSION.fwsc and the site in build/web
./fm1 fmt                  # clang-format, prettier, ruff
```

## The chip and the API (from `platform/fm1.h`, read it before using anything else)

- No FPU: `float` / `double` fail the FM-1 build (the emulator still runs them, which hides the mistake). No 64-bit
  division. No libc (`printf`, `malloc`, `sin`). 64-bit multiplication is fine. Test divisors: a division by zero does
  not trap on the FM-1 and crashes the emulator.
- `void audio(int32_t *out, uint32_t frames)` runs in an interrupt, 256 frames at 44 100 Hz (5.8 ms). It **adds** to
  `out`, L R L R, +-32767.
- `loop()` runs over and over; keep each pass to a few ms. It is where the panel is read and the screen is drawn.
- Screen 240 x 240 RGB565, drawn in `loop()`, only the changed rows are sent (~0.3 ms a row): redraw only what changed.
- Controls: `button_pressed(BTN_PLAY)`, `encoder(ENC_KNOB1)` (detents since the last pass; call it once a pass),
  `master_knob()` 0..1023. **MASTER is the volume and the platform applies it**: do not scale by it.
- 96 KiB RAM. `const` data lives in flash. `settings_save` stalls the sound for ~50 ms a sector.

`QUIETUDE_VERSION` in `src/main.c` (shown on the home) must match `version` in `firmware.json`.

## Rules

1. **Nothing in `audio()` but `engine_render()`** (and the two `micros()` reads that time it for the ARP screen). No allocation, flash, drawing, `print`, waiting, division, float.
2. **DSP is integer C99 with no platform headers**: `src/dsp/` and `src/ui/spectrum.c` include only `<stdint.h>` and
   each other, so `tests/run.sh` runs the very same files the FM-1 runs. `tests/run.sh` also compiles them with
   `-mgeneral-regs-only`, which fails on any float. Keep it that way: do not include `fm1.h` from there.
3. **Q8 inside the filters** (24-bit on the 16-bit scale). A Q0 one-pole filter with a pole near 1 turns the -0.5 LSB of
   a truncating shift into a large DC offset; Q8 states and rounded multiplies (`MUL15`) are why DC is below -79 dBFS.
4. **`loop()` hands parameters to `audio()` through two buffers and an index** (`pbuf`, `pidx` in `src/main.c`), and
   the engine glides to every new value (`engine_approach`): no knob turn may click. Never write engine state from
   `loop()`.
5. **Flash only from `loop()`, only in silence** (not playing, fade finished, `active == 0`), through `settings_save`
   with a `magic` and a range check on load. Never during the sleep timer, never in a loop.
6. **Never flash the device**, never run `./fm1 flash`, never touch `platform/` (it holds the updater and the USB
   rescue). Building and the emulator are yours; installing is for the human, who has read the build report. A bad
   image is recoverable (hold OCT- while switching on: the USB rescue), but not by you.
7. Change a filter or a constant and **run `tests/run.sh --calibrate` and `tests/run.sh`**: the level matching is
   measured, not derived.

## Checks (what "done" means)

All of these are in the tests; a change is done when `tests/run.sh` and `./fm1 build` are green.

| What | Limit |
| --- | --- |
| Spectrum slope, 100 Hz .. 10 kHz (Welch, third-octave bands, least squares) | white 0, pink -3, brown -6 dB/octave, +-0.5 |
| Slope across the colour control | goes steadily from 0 to -6, never back up |
| RMS of every colour (0 .. 128 by 8) and width (0 .. 100 %) | within 1 dB of `NOISE_RMS` (5827, -15 dBFS) |
| Left / right correlation | width 100 %: abs(r) < 0.02; width 0: > 0.999 |
| DC (mean of the output) | below -60 dBFS (now -79 dBFS or better) |
| Headroom at full level | no sample on the rail in 10 min of brown mono; < 0.001 % of samples in the soft-clip knee |
| Soft clip | monotonic, continuous, linear below 24575, never beyond +-32767 |
| Textures (120 s each) | RMS of every texture and of every mix 0..100 % within 1 dB of `NOISE_RMS`; DC below -60 dBFS; left/right correlation < 0.2 (fan, womb < 0.4: their hum and heartbeat are common); above the soft-clip knee < 0.25 % (a looser limit than the noise: drops and crackles are peaks); rain kurtosis > 4, fire > 3.5, sea swell > 6 dB, wind gusts > 1.5 dB, fan steady (< 1.5 dB, kurtosis < 3); stream kurtosis > 3.6 and steady (< 3 dB); womb > 50 % of its power below 250 Hz, beat moves the 20 ms envelope > 6 dB, regular; train envelope > 4 dB, regular, > 50 % below 250 Hz; crickets tonality > 12 dB in 3.8 .. 6 kHz and a moving envelope; thunder kurtosis > 3.2 and a rumble > 2.5 dB |
| Pace (womb, train; 100 .. 40 % by 10) | the mean cycle within 1 point of the pace asked; at every pace the limits above for that texture (level, DC, correlation, knee, envelope, regularity, low power); a new pace never cuts a cycle short and its level glides; after a switch from any texture the first beat comes within 0.2 s, at its own pace; the drawn train slows at every step |
| Tone | centre changes no sample; 100 Hz moves < 1 dB at every step; darkest step < -25 dB at 10 kHz; brightest +6.5..+8.5 dB at 10 kHz; steady in between; RMS within 1 dB of `NOISE_RMS` at colours 0/32/64/96/128 over the whole range (2 dB between the anchors); no DC |
| Scenes | every factory scene valid, named, distinct; scene keys are white keys, one to one, left to right; empty and corrupt user slots are told apart |
| Animations | stay inside the 240 x 64 band; the sine within 1 of 127 sin; fire hottest at the bottom, reaches the middle at full fuel, dies with none, lower with less |
| Key lock | REC held 2 s toggles once per hold; a short press does nothing; correct across the `millis()` wrap; the same hold logic at 1 s for max bright (GLO) |
| Night mode | HOME held 1 s toggles once per hold; a touch lights the screen exactly 5 s; correct across the 49-day `millis()` wrap |
| Wake-up | each step waits exactly its hours and fires once; from nothing, the gain never goes down and has no jump (< 700 of 32768 in 100 ms), ends whole; the tone never goes down, ends at +6; a huge pass fires once; cancel stops it |
| Sleep timer | each step runs exactly its minutes and fires once; the last minute's gain never rises and has no jump |
| Screen analyser | a full-scale sine lights the right bar at 62 +-4; noise shows 0 / -3 / -6 dB/octave +-0.8 / 0.8 / 1.2 |
| Build | `./fm1 build` passes, and its size / RAM report is read, not skimmed |

Also, before calling a UI change done: run `./fm1 dev`, look at the emulator, take a screenshot.

## Calibration

`noise_gain[3]` (raw white, pink, brown to `NOISE_RMS`) and `noise_comp[17]` (the RMS dip of mixing correlated colours,
and what the DC blocker takes out of brown) are measured. After any change to `src/dsp/`: `tests/run.sh --calibrate`,
paste the gains (`texture_gain` and `texture_pace_gain` go in src/dsp/texture.c), run it again, paste the comp table, run `tests/run.sh`. The calibration measures at the engine output
because the target is the level you hear, not the level of energy below 7 Hz that no speaker plays.

## Layout

```
firmware.json          name QUIETUDE, version, identity FM-1_37 (+ the minor version's last digit: 1.0 is FM-1_370, 1.1 FM-1_371; 0.x releases used FM-1_95x, which other firmware on The Firmware Hub also use, so it was changed at 1.0; platform/build.py allows only FM-1_ + two digits, and the next minor digit repeats every ten minors: pick another identity before that); usb_audio / trs_midi / midi_clock are off (not used)
src/main.c             panel and screen only: PLAY fade, KNOB1 colour (4 a click), KNOB2 width, KNOB3 level, KNOB4 sleep timer, HOME held night mode, REC held key lock, GLO held max bright (white screen, timer big, every light on; excludes night mode), lit buttons that have a function, FX view (animation / bars / whole-screen animation), a toast with the name and value of any control that turns, SELECT tone, white keys scenes, SEL bank, SAVE + key store, PRESETS texture, ALGORITHM texture amount, OCT- / OCT+ womb and train pace, settings (layout 5; `load4` reads the layout of 1.0 and before)
src/dsp/tone.[ch]      tone: dark low-pass / bright shelf, level compensated per colour (tone_comp, measured)
src/ui/scenes.[ch]      8 factory + 8 user scenes on the first eight white keys (tests/scenes_test.c)
ARP screen        (main.c) three presses: audio() time per block against the 5805 us a block lasts (average, maximum, blocks too slow); the screen (time to draw a frame with micros(), longest pass of loop() before a save); off. The emulator's micros() reads 0: the figures come from the chip
src/ui/viz.[ch]        the animations of FX (fire, rain, sea, wind, fan, stream, womb heart, train, crickets, thunder), any height: the band or the whole screen; integer maths (tests/viz_test.c); main.c draws them, the pink home and the control toasts
                       the drawing of each texture's animation is one function in src/main.c (anim_fire, anim_rain, anim_sea, anim_wind, anim_fan, anim_stream, anim_womb, anim_train, anim_crickets, anim_thunder); from 0.12: fire with sparks, rain with rings, three swells, snaking wind, bladed fan with wake, rippling stream, womb with a ring per beat, night train, glowing fireflies, branching lightning
src/ui/keylock.[ch]    key lock: REC held 2 s (tests/keylock_test.c)
src/ui/night.[ch]       night mode: HOME held 1 s toggles, a touch lights the screen 5 s (tests/night_test.c)
src/dsp/wakeup.[ch]    gentle wake-up (EDIT): 4..10 h after PLAY the sound returns from nothing, grows over 10 min, tone +6 steps; counts millis(); needs a sleep timer (tests/wakeup_test.c)
src/dsp/texture.[ch]   rain, sea, wind, fan, fire, stream, womb, train, crickets, thunder: Q8, matched to NOISE_RMS by texture_gain (measured); womb and train have a pace (texture_set_pace, matched by texture_pace_gain, measured)
src/dsp/sleeptimer.[ch] sleep timer: steps, countdown, last-minute fade gain (tests/sleeptimer_test.c)
src/dsp/noise.[ch]     xorshift32 white; Kellet pink (Q8); leaky-integrator brown; colour mix with level matching
src/dsp/engine.[ch]    stereo pair, glides, DC blocker, mid/side width, soft clip, a tap for the spectrum
src/ui/spectrum.[ch]   256-point integer FFT -> 24 bars; spectrum_tables.h is generated by tools/gen_tables.py
tests/                 check.h, spectrum_test.c (the noise), ui_test.c (the analyser), run.sh
tools/gen_tables.py    writes src/ui/spectrum_tables.h
platform/ web/ tools/  foma's (build.py, flash.py, ...): not ours
deploy/                make_emu.py: turns foma's build/web into the files the pages load (/emu/app.js ...): run `python3 deploy/make_emu.py build/web docs/emu` after every build; the site is published by GitHub Pages from docs/. The site has no page for the emulator: it sits inside docs/index.html and docs/design.html (markup in docs/emu-snippet.html)
docs/                  the site served by GitHub Pages at quietude.tongatron.org (CNAME): index.html, design/index.html (Italian), emu/ (make_emu.py output, committed: run `python3 deploy/make_emu.py build/web docs/emu` after every build), download/ (the current .fwsc), media/, foma.md
```

## Unknowns (do not state these as facts)

- **CPU on the FM-1: read on 0.3, three settings.** ARP screen, a texture at 85 % each time: FIRE, tone -10, colour 72:
  avg 1457 us, max 1462; WIND, tone +50, colour 104: avg 1403, max 1461; FIRE, tone -10, colour 0: avg 1455, max 1461.
  0 slow blocks in 21639 + 13738 + 3734, of the 5805 us a block lasts (24-25 %). On a FM-1 with m-bootloader 2.4-395e6cc,
  flash 0x856014 (old). Not read: plain noise (no texture; ~half on the host), hours, battery.
- **Read on the chip (the audio page of ARP; a photo of each): three of the 0.9 textures at 100 %**, colour 76, level 82, tone 40, wake-up 9 h,
  sleep timer running: CRICKETS avg 1600 us (27 %), max 1615; THUNDER avg 1693 (29 %), max 1698; STREAM avg 1546 (26 %), max 1715 (29 %).
  0 slow blocks in 6564, 8978 and 11653, of the 5805 us a block lasts. The firmware version was not on the screen: the audio code is the
  same from 0.9 to 0.12. So these textures cost 26-29 %, a little above fire's 24-25 % at 85 % (the host said within 11 %). Not read yet:
  WOMB and TRAIN, the plain noise, the DRAW page of ARP for the 0.12 animations, a whole night, the battery. Not listened to by anyone
  but the author (the sound itself is not judged here).
- **The wake-up** is measured on the computer and run in the emulator (hours shrunk to seconds); it is set (WAKE 9H) in these photos
  but its firing, hours later, has not been reported.
- Screen cost of the spectrum (a 64-row dirty band at ~12 frames a second) is estimated from foma's "0.3 ms a row", not
  measured; 0.10's ARP second page reads it on the chip (DRAW avg / max, PASS max): nobody has read it yet.
- **The ten animations new in 0.12** are checked in the emulator (band and whole screen), not read on the chip: sea, womb and train redraw more rows than before, so the DRAW figures on the ARP screen's second page may be higher than for 0.11. Nobody has read them.
- foma's emulator plays the sound; it does not prove the chip's timing.
- Verified so far: `./fm1 build` passes (code 54 of 567 KiB, RAM 12 of 96 KiB, pool 127 of 336 KiB) and the emulator draws
  the screen and spectrum. Verified by the human on one real FM-1 (bootloader `m-bootloader 2.4-395e6cc`, flash chip `0x856014 (old)`, 1 MiB): it installs and works. Also reported by the human as tried on the newer flash (0xB36014); no readings from that unit are recorded here. Still not measured: battery, a whole night, the screen cost. The audio load is read: 24-25 % of a block.

## Not built yet (the roadmap on `docs/design/index.html`)

Nothing: every roadmap item is built (noise, textures, tone, sleep timer, scenes, night mode, key lock). What is left is
not code: listen to it on the FM-1 and tune, measure the CPU of `audio()` on the chip, read the same figures on the newer flash. Anything
new needs the same treatment as the noise: integer DSP in `src/dsp/`, a host test with a stated limit, a glide on every
parameter.
