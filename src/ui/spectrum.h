/* SPDX-License-Identifier: GPL-3.0-only */
/* The screen's spectrum: a 256-point FFT in integers, folded into 24 log-spaced bars.
 * No platform headers and no float, like src/dsp: the host tests (tests/ui_test.c) run this file too.
 * Call it from loop(), never from audio(): it takes a few hundred microseconds. */
#ifndef QUIETUDE_SPECTRUM_H
#define QUIETUDE_SPECTRUM_H
#include <stdint.h>

#define SPEC_N 256   /* samples in, 5.8 ms; bins are 172 Hz apart */
#define SPEC_BARS 24 /* bars out */
#define SPEC_H 64    /* a bar is 0 .. SPEC_H high: one step is one dB, a full-scale sine is the top */

/* Mean power per bin in each bar (a linear number, so a caller can average it over several frames
 * before it goes to dB). x is SPEC_N mono samples on the 16-bit scale. */
void spectrum_power(const int16_t *x, uint32_t power[SPEC_BARS]);

/* A power from spectrum_power as a bar height, 0 .. SPEC_H. */
int spectrum_height(uint32_t power);

/* Both at once. */
void spectrum_analyse(const int16_t *x, uint8_t height[SPEC_BARS]);

#endif
