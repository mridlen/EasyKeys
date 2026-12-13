# EasyKeys

A keyboard performance instrument for Linux, Windows and macOS, in the spirit of MainStage.
`SPEC.md` holds the full vision. This file covers what exists now.

## Milestone 1: one synth, polished

- **OB Analog**, a 32-voice analog polysynth built on a fork of the OB-Xf engine, with 621 factory sounds
- Drive, EQ, chorus, delay and reverb: switch them, drag them into any order
- Opens every connected MIDI keyboard by itself, including ones plugged in later
- Save your own sounds (instrument and effects together); the session is restored on restart

Computer keys: `A W S E D F ...` play notes, left/right change sound, `Esc` silences everything, `Ctrl+S` saves.

## Build

Needs CMake 3.24+, a C++20 compiler and, on Linux, the ALSA, JACK, FreeType, Fontconfig and
X11 development packages. Other dependencies are downloaded at pinned versions.

    cmake --preset linux          # also for macOS; on Windows: --preset windows
    cmake --build --preset linux
    ~/.cache/easykeys/build/EasyKeys_artefacts/Release/EasyKeys

The build tree is kept outside this folder so that Dropbox doesn't sync it.

Tests render audio offline and play every factory sound:

    ~/.cache/easykeys/build/easykeys_tests_artefacts/Release/easykeys_tests
    .../easykeys_tests --snapshot=some/folder    # PNG of every panel

Only Linux has been built and tested so far.

## Layout

| Folder | Contents |
|---|---|
| `src/core` | `Param`, `Module` (base of every built-in), `Chain` (instrument + effects) |
| `src/instruments`, `src/effects` | the built-ins |
| `src/library` | factory and user sounds |
| `src/app` | audio/MIDI devices, `main` |
| `src/ui` | theme, controls, and `ModulePanel`, which draws any module |
| `third_party/obxf` | forked synth engine; see its `UPSTREAM.md` |

**Adding a built-in:** subclass `Module`, `add()` its parameters, process audio, and return a
description of its panel from `panel()`. Modules never draw themselves, which is what keeps
them consistent.

## Licence

AGPL-3.0 (see `LICENSE`), which JUCE's open-source licence requires.
OB-Xf: GPL-3.0-or-later. Factory sounds: CC0 as marked in each file. Barlow fonts: OFL.
MTS-ESP client: 0BSD-style. sst-basic-blocks: GPL-3.0. simde, fmt: MIT.
