# Fruscio

Home page, emulator and download: https://fm1-whitenoise.tongatron.org/

A noise machine for the [M-VAVE FM-1](https://m-vave.com): white, pink and brown noise, made live (there is no loop
to hear repeat), with a spectrum on the 240 x 240 screen. Firmware, built on [foma](https://github.com/konsumer/foma).

> **Status: builds with the FM-1 toolchain and runs in the emulator; installed and working on a real FM-1 (bootloader `m-bootloader 2.4-395e6cc`, flash chip `0x856014 (old)`, 1 MiB; not tried on other variants).**
> The sound and the screen's analyser are measured on a computer (tables below). `./fm1 build` passes (code 54 of
> 567 KiB, RAM 12 of 96 KiB, pool 127 of 336 KiB) and the emulator shows the screen and the spectrum while playing.
> Nothing has been installed on an FM-1, and the sound has not been listened to.

## What it does now

| Control | |
| --- | --- |
| PLAY | start / stop, with a 2 s fade each way |
| KNOB1 | colour: 0 white, 64 pink (-3 dB/octave), 128 brown (-6 dB/octave), smooth in between |
| KNOB2 | stereo width: 0 mono .. 100 two independent noises |
| KNOB3 | level trim, 0 .. 100 |
| MASTER | the FM-1's volume (the platform applies it) |

Every colour comes out at the same RMS (-15 dBFS before level and MASTER). Settings are saved to flash, only when
nothing is playing.

## What was measured (`tests/run.sh`, on a computer)

| | Result | Limit |
| --- | --- | --- |
| Slope 100 Hz .. 10 kHz, white / pink / brown | +0.01 / -3.00 / -5.95 dB/octave | 0 / -3 / -6, +-0.5 |
| RMS across colour 0 .. 128 and width 0 .. 100 % | within 0.08 dB | within 1 dB |
| Left / right correlation, full width / mono | +0.004 / 1.0000 | < 0.02 / > 0.999 |
| DC | -79.8 dBFS or better | below -60 dBFS |
| Peak after 10 min of brown noise in mono at full level | 26 948 of 32 767, 0.002 % of samples in the soft-clip knee | never on the rail |
| Screen analyser, full-scale sine on a one-bin bar | 62 of 64, right bar for 7 test frequencies | 62 +-4 |
| Screen analyser, noise slope white / pink / brown | -0.01 / -3.19 / -6.41 dB/octave | +-0.8 / 0.8 / 1.2 |

The tests also run under the undefined-behaviour sanitizer (`tests/run.sh --sanitize`) and compile the DSP with
`-mgeneral-regs-only`, which fails on any floating point.

## Measured on the chip

The ARP screen of 0.3 reads how long `audio()` takes per block. On one FM-1 (bootloader `m-bootloader 2.4-395e6cc`, flash
`0x856014 (old)`), three settings, all with a texture at 85 %: FIRE, tone -10, colour 72: average 1457 us, maximum
1462 us, 0 of 21639 blocks too slow; WIND, tone +50 (the brightest), colour 104: average 1403, maximum 1461, 0 of 13738;
FIRE, tone -10, colour 0 (white): average 1455, maximum 1461, 0 of 3734. That is **24-25 % of the 5805 us a block
lasts**, about four times of margin. The two extremes of the tone and a white and a mixed colour are covered; plain noise
with no texture was not read (on the host it costs about half as much).

## What was not measured

- Hours of running, and the battery. (The audio load was read on an FM-1: see above.)
- How long drawing the spectrum takes on the real screen (estimated from foma's 0.3 ms a row).
- Anything about how it sounds, in the emulator or on the built-in speaker or headphones.

## Develop

Only Docker is needed for the firmware; the DSP tests need only a C compiler.

```sh
tests/run.sh          # the noise and the analyser, on this computer
./fm1 dev             # http://localhost:8000: the emulator, rebuilds when you save
./fm1 build           # build/fruscio-0.6.fwsc and the site in build/web
```

`CLAUDE.md` is the working agreement for Claude Code (and a short map for people): the chip's rules, what "done"
means, and how the level matching is calibrated. `docs/design.html` is the design page (in Italian): the interface,
the roadmap, the tools.

## Installing on an FM-1

Not done yet, and it is your call: installing firmware is at your own risk. foma's page installs from Chrome or Edge
over USB. If the FM-1 does not start, hold OCT- while switching it on (the USB rescue) and install from the page again.
Read `docs/foma.md` ("Commands" and "When it goes wrong") first: it also covers going back to the stock firmware.

## Not built yet

Nothing: every item of the design page's roadmap is built. What is left is listening, tuning, and long runs.
See `docs/design.html`.

## License

GPL-3.0-only, as foma. Credits and third-party parts: [LICENSING.md](LICENSING.md). "M-VAVE" and "FM-1" belong to their
owners; this project is not made or endorsed by them.
