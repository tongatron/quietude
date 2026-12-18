#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Host tests for Quietude: the DSP is built for this computer and measured. No Docker, no device.
#
#   tests/run.sh               build and run every test
#   tests/run.sh --calibrate   print the level-matching constants for src/dsp/noise.c
#   tests/run.sh --sanitize    the same, built with the undefined-behaviour sanitizer (slower)
#
# CC=clang tests/run.sh   picks the compiler.
set -e
cd "$(dirname "$0")/.."
OUT=build/test
mkdir -p "$OUT"
CC="${CC:-cc}"
CFLAGS="-std=c99 -O2 -Wall -Wextra -Wpedantic -Werror -Isrc"
MODE="$1"
if [ "$MODE" = "--sanitize" ]; then
  CFLAGS="$CFLAGS -O1 -g -fsanitize=undefined,address -fno-sanitize-recover=all"
fi

# 1. The DSP and the screen's analyser must build with no floating point at all (the FM-1 has no FPU:
#    a float there fails the FM-1 build, but the emulator would still run it).
if $CC -mgeneral-regs-only -x c -c /dev/null -o /dev/null 2>/dev/null; then
  for f in src/dsp/*.c src/ui/*.c; do
    [ -f "$f" ] || continue
    $CC $CFLAGS -mgeneral-regs-only -c "$f" -o "$OUT/$(basename "$f").o"
  done
  echo "no floating point in src/dsp and src/ui: ok"
else
  echo "warning: $CC has no -mgeneral-regs-only, so float use in src/dsp and src/ui was not checked"
fi

# 2. The spectrum, level and headroom of the noise.
$CC $CFLAGS tests/spectrum_test.c src/dsp/noise.c src/dsp/texture.c src/dsp/tone.c src/dsp/engine.c -lm -o "$OUT/spectrum_test"
if [ "$MODE" = "--calibrate" ]; then
  "$OUT/spectrum_test" --calibrate
  $CC $CFLAGS tests/texture_test.c src/dsp/texture.c src/dsp/noise.c src/dsp/tone.c src/dsp/engine.c -lm -o "$OUT/texture_test"
  "$OUT/texture_test" --calibrate
  $CC $CFLAGS tests/tone_test.c src/dsp/tone.c src/dsp/texture.c src/dsp/noise.c src/dsp/engine.c -lm -o "$OUT/tone_test"
  "$OUT/tone_test" --calibrate
  exit 0
fi
"$OUT/spectrum_test"

# 3. The screen's spectrum analyser.
if [ -f tests/ui_test.c ]; then
  $CC $CFLAGS tests/ui_test.c src/ui/spectrum.c src/dsp/noise.c src/dsp/texture.c src/dsp/tone.c src/dsp/engine.c -lm -o "$OUT/ui_test"
  "$OUT/ui_test"
fi
# 4. The textures.
$CC $CFLAGS tests/texture_test.c src/dsp/texture.c src/dsp/noise.c src/dsp/tone.c src/dsp/engine.c -lm -o "$OUT/texture_test"
"$OUT/texture_test"

# 5. The sleep timer.
$CC $CFLAGS tests/sleeptimer_test.c src/dsp/sleeptimer.c -o "$OUT/sleeptimer_test"
"$OUT/sleeptimer_test"
# 5b. The gentle wake-up.
$CC $CFLAGS tests/wakeup_test.c src/dsp/wakeup.c -o "$OUT/wakeup_test"
"$OUT/wakeup_test"
# 6. The tone control.
$CC $CFLAGS tests/tone_test.c src/dsp/tone.c src/dsp/texture.c src/dsp/noise.c src/dsp/engine.c -lm -o "$OUT/tone_test"
"$OUT/tone_test"

# 7. Scenes.
$CC $CFLAGS tests/scenes_test.c src/ui/scenes.c -o "$OUT/scenes_test"
"$OUT/scenes_test"

# 8. Key lock.
$CC $CFLAGS tests/keylock_test.c src/ui/keylock.c -o "$OUT/keylock_test"
"$OUT/keylock_test"

# 9. The animations of the screen.
$CC $CFLAGS tests/viz_test.c src/ui/viz.c -lm -o "$OUT/viz_test"
"$OUT/viz_test"

# 10. Night mode.
$CC $CFLAGS tests/night_test.c src/ui/night.c -o "$OUT/night_test"
"$OUT/night_test"
echo "all tests passed"
