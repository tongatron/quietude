<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/media/logo-github-dark.png">
    <img src="docs/media/logo-readme.png" width="320" alt="Quietude logo: a glowing circle, an FM-1 panel and a soft sound wave">
  </picture>
</p>

<h1 align="center">Quietude</h1>

<p align="center"><b>Quietude — white noise generator</b><br><i>Sound to soften the world.</i></p>

<p align="center">
  <a href="https://github.com/tongatron/Quietude/releases/latest"><img src="https://img.shields.io/github/v/release/tongatron/Quietude?label=release" alt="Latest release"></a>
  <a href="LICENSING.md"><img src="https://img.shields.io/badge/licence-GPL--3.0--only-blue" alt="Licence: GPL-3.0-only"></a>
  <img src="https://img.shields.io/badge/device-M--VAVE%20FM--1-ff8fa6" alt="Device: M-VAVE FM-1">
  <a href="https://github.com/konsumer/foma"><img src="https://img.shields.io/badge/built%20on-foma-555" alt="Built on foma"></a>
</p>

<p align="center">
  <a href="https://quietude.tongatron.org/"><b>The page</b></a>:
  <a href="https://quietude.tongatron.org/#try">try it in the browser</a> ·
  <a href="https://quietude.tongatron.org/#install">install</a> ·
  <a href="https://quietude.tongatron.org/#use">how to use</a> ·
  <a href="https://quietude.tongatron.org/#tech">technical</a> ·
  <a href="https://github.com/tongatron/Quietude/releases">all versions</a>
</p>

Quietude turns the M-VAVE FM-1 into a bedside sound machine. Every sound is synthesised live as it plays—so there is never a loop for the ear to catch onto. Blend white, pink and brown noise across every shade in between, layer ten living textures (rain, sea, wind, fan, fire, stream, womb, train, crickets, thunder), shape tone and stereo width, and let a sleep timer gently fade it out over the final minute. The screen mirrors what you hear with quiet animations, while only active controls light up on the panel.

<p align="center">
  <img src="docs/media/home.png" width="128" alt="Quietude's home screen on the FM-1: the name on pink, bars rising and falling">
  <img src="docs/media/toast.png" width="128" alt="KNOB4 turned: SLEEP TIMER 15 MIN in big figures">
  <img src="docs/media/bars.png" width="128" alt="The spectrum's bars of pink noise">
  <img src="docs/media/bright.png" width="128" alt="Max bright: a white screen with the sleep timer">
  <img src="docs/media/rain.png" width="128" alt="RAIN: raindrops fall and rings spread where they land">
  <img src="docs/media/fire.png" width="128" alt="FIRE: embers, flames and sparks that rise and cool">
  <br>
  <img src="docs/media/sea-full.png" width="128" alt="SEA on the whole screen: three swells one behind the other, foam on the nearest">
  <img src="docs/media/fire-full.png" width="128" alt="FIRE on the whole screen">
  <img src="docs/media/womb-full.png" width="128" alt="WOMB: the heart swells and a ring leaves it on every beat">
  <img src="docs/media/train-full.png" width="128" alt="TRAIN: a night ride, poles and wires, far lights, sleepers under the rails">
  <img src="docs/media/crickets-full.png" width="128" alt="CRICKETS: fireflies that glow and fade, grass at the bottom">
  <img src="docs/media/thunder-full.png" width="128" alt="THUNDER: dark rain and a branching bolt that lights the sky">
</p>

The screens of version 0.12: the home, a control turned, the spectrum, max bright, and the animations of rain, fire, sea, womb, train, crickets and thunder (the other textures have theirs too).

## Why a white noise machine

Most of what wakes us at night is a change, not a loud sound: a steady sound raises the floor, so a door or a car stands
out less. The research is encouraging and modest:

- In a randomised trial, 80 % of newborns fell asleep within five minutes with white noise, against 25 % without
  ([Spencer et al., *Arch Dis Child*, 1990](https://pubmed.ncbi.nlm.nih.gov/2405784/)).
- Added to recorded intensive-care noise, white noise brought brief awakenings from 48 to 16 an hour
  ([Stanchina et al., *Sleep Medicine*, 2005](https://pubmed.ncbi.nlm.nih.gov/16139772/)).
- New Yorkers kept awake by noise fell asleep faster and slept longer with it
  ([Ebben et al., *Sleep Medicine*, 2021](https://pubmed.ncbi.nlm.nih.gov/34049045/)).
- Pink noise timed to slow waves deepened deep sleep and helped memory in older adults
  ([Papalambros et al., *Front Hum Neurosci*, 2017](https://pubmed.ncbi.nlm.nih.gov/28337134/)).

But a systematic review of 38 studies rated the evidence as very low quality
([Riedy et al., *Sleep Med Rev*, 2021](https://pubmed.ncbi.nlm.nih.gov/33007706/)), and sleep machines can be loud
enough to harm hearing ([Hugh et al., *Pediatrics*, 2014](https://pubmed.ncbi.nlm.nih.gov/24590753/)): keep the volume
low and the FM-1 away from the pillow, and let the sleep timer end it. More on
[the page](https://quietude.tongatron.org/#why). Not medical advice.

## Install

1. Download `quietude-0.12.fwsc` from [the page](https://quietude.tongatron.org/#install) or from
   [the latest release](https://github.com/tongatron/Quietude/releases/latest).
2. Connect the FM-1 with a USB data cable and install the file with **M-Flasher**.
3. Wait until it restarts by itself. Then press **PLAY**.

> [!WARNING]
> Tested on one FM-1: bootloader `m-bootloader 2.4-395e6cc`, flash chip `0x856014 (old)`, 1 MiB. Not tried on units
> with the newer flash. Installing firmware is at your own risk: back up your FM-1 and know how to go back to the
> official firmware (V15) first. If it does not start, hold **OCT−** while switching on: the USB rescue.

## Controls

| Control | Does |
| --- | --- |
| **PLAY** | start / stop, with a 2 s fade (blinks while stopped) |
| **MASTER** | volume |
| **KNOB1** | colour: 0 white, 64 pink, 128 brown |
| **KNOB2** | stereo width: mono to two independent noises |
| **KNOB3** | level |
| **KNOB4** | sleep timer: off, 15, 30, 45, 60, 90, 120, 180 minutes; the last minute fades out |
| **SELECT** | tone: −50 dark to +50 bright |
| **PRESETS** | texture: none, rain, sea, wind, fan, fire, stream, womb, train, crickets, thunder |
| **EDIT** | gentle wake-up: off, 4 to 10 hours after PLAY; the sound comes back from nothing and grows over 10 minutes (needs a sleep timer) |
| **ALGORITHM** | texture amount, 0 to 100 % |
| **White keys F3–F4** | eight scenes: white, pink, brown, rain, sea, wind, fan, fire |
| **SEL** | factory scenes or your own eight |
| **SAVE**, then a key | save the sound on that key |
| **FX** | the picture: animation, spectrum bars, animation on the whole screen |
| **HOME** held 1 s | night mode: screen and lights off, a touch lights them for 5 s |
| **GLO** held 1 s | max bright: white screen, the timer big, every light on |
| **REC** held 2 s | key lock (MASTER still works) |
| **ARP** | load, measured on the chip: press once for the audio (time per block), twice for the screen (time to draw a frame, longest pass), a third time to leave |

Turn any control and its name and value appear big for a moment. The full guide is on
[the page](https://quietude.tongatron.org/#use).

## Try it without an FM-1

[The page](https://quietude.tongatron.org/#try) runs this firmware, compiled to WebAssembly, in the browser:
press **Switch on**, then **PLAY**. The keys `Z X C V B N M ,` play the scenes.

## Measured

| | Result | Limit |
| --- | --- | --- |
| Slope 100 Hz .. 10 kHz, white / pink / brown | +0.01 / −3.00 / −5.95 dB/octave | 0 / −3 / −6, ±0.5 |
| Level across colour, width, textures, tone | within 1 dB of −15 dBFS (noise within 0.08 dB) | 1 dB |
| DC | −79.8 dBFS or better | below −60 dBFS |
| Headroom: 10 min of brown mono at full level | never on the rail; 0.002 % in the soft-clip knee | never on the rail |
| **Audio load on a real FM-1** (ARP screen, texture 85 % + tone) | **24–25 % of each 5.8 ms block, 0 of 39 111 blocks late** | under 100 % |
| Size | code 65 of 567 KiB, RAM 19 of 96 KiB | |

About 2 million automated checks run on the computer (`tests/run.sh`), on the very C files the FM-1 runs, also under
the undefined-behaviour sanitizer and with floating point forbidden. Not measured yet: a whole night, the battery, the
screen's drawing time on the chip, the newer flash variant.

## Build

Only Docker is needed for the firmware; the tests need only a C compiler.

```sh
tests/run.sh          # every host test
./fm1 dev             # the emulator on http://localhost:8000, rebuilt on save
./fm1 build           # build/quietude-VERSION.fwsc and the site in build/web
```

| Path | What |
| --- | --- |
| `src/main.c` | the panel and the screen |
| `src/dsp/` | noise, textures, tone, the engine, the sleep timer: integer C99, no platform headers |
| `src/ui/` | the spectrum, the animations, scenes, night mode, key lock |
| `tests/` | the host tests and `run.sh` |
| `docs/index.html` | [the page](https://quietude.tongatron.org/); `docs/design.html` the design notes (Italian) |
| `platform/`, `web/`, `tools/` | foma's: the platform, the emulator page, the build |

`CLAUDE.md` is the working agreement for Claude Code, which wrote this firmware with the author: the chip's rules,
what "done" means, how the level matching is calibrated.

## Releases

Each version is a [GitHub release](https://github.com/tongatron/Quietude/releases) with its `.fwsc` package
attached. The package identity is `FM-1_95` and the minor version's last digit (0.12 is `FM-1_952`).

## Licence

GPL-3.0-only, as foma. Credits and third-party parts: [LICENSING.md](LICENSING.md). Made by
[tongatron](https://tongatron.org). "M-VAVE" and "FM-1" belong to their owners; this project is not made or endorsed by
them.
