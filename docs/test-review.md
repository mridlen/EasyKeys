# Review of the tests

**Agreed and done on 2026-12-23**, all eight proposals. The full memory (ASAN) and thread (TSAN) checks stay as they are.

## What came of it

- Sections add up to 25 minutes, not 32, and the suite takes 7 on the clock, not 9. Hyper Synth's own section went from 165 to 33 seconds.
- 102,529 checks, not a million: the DX7 cartridges now count voices, not values.
- `Tests.h` has one copy of the tools (`play`, `partOf`, `rmsOf`, `cyclesOf`, `hz`) and of what is asked of every instrument:
  `inTune`, `letsGo`, `stable`, `costOf`, and `playSound`, which every ready-made sound goes through once.
- Proven by breaking the Supersaw on purpose: notes that hang, a pitch that is off and a synth that got heavier are all noticed.
- **Limits that moved.** "Stable however it is set" leaves the volume knob alone and allows a peak of 3, not 4 to 9 (more for five that are
  loud by nature). A ready-made sound's peak may be 1.3 for one key and 1.5 for a chord, 2.2 on the Wavetable Synth, whose copies start anywhere
  and may meet; it was 1.0 to 1.4, with another chord. Sounds that still ring after six seconds are followed for sixteen and must have died away.
- **Processor load** is judged at two and a half times what the laptop took, by the time the thread itself worked, and allowing for a slower
  machine. Not in the ASAN and TSAN runs, which slow everything down.
- **Waits (8)**: only the one in "plugins" could go. Tapping a tempo takes the time that it takes, and that nothing is sent can only be seen by waiting a little.
- **Damaged files (6)**: they are checked to give sounds that can be played or none. The reader has no reason to give why, so that isn't checked.

What follows is the review as it was agreed.

12,250 lines, 104 sections, about a million checks. The times are each section's own on the laptop, release build, four at a time:
32 minutes altogether, 9 minutes on the clock.

## In short

- Most of it earns its place. 40 of the 104 sections take two seconds or less, and they cover what would hurt on stage: hanging notes, clicks,
  lost songs, plugins that crash.
- The bloat is in one place. The big synths play every one of their sounds, and then "ready-made sounds" plays every one of them
  again. That is three quarters or more of the time of the slow sections.

| Section | Time alone | Of which its 100 sounds |
|---|---|---|
| hyper synth | 165 s | 129 s |
| grand poly | 97 s | 81 s |
| patch synth | 77 s | 67 s |
| pin synth | 77 s | 63 s |
| vintage poly | 65 s | 55 s |
| fm matrix | 58 s | 48 s |

## What I propose

| | Proposal | What is gained | What is lost |
|---|---|---|---|
| 1 | **Merge** the two loops over the sounds. One pass in "ready-made sounds" loads each sound and checks its settings, level, peak, that it stops, and that it isn't the double of another | Up to a fifth of the suite's time (6 of 32 minutes), and as much of ASAN's and TSAN's. More if a sound is no longer played on once it is silent: each now gets six seconds to fade, needed or not | Nothing: every check is kept, on one rendering |
| 2 | **Merge** the blocks that some fourteen synth sections in `TestInstruments.cpp` each have a copy of (in tune, no whistles, stops, nothing hangs, stable at random settings) into one `common()`, as the later instruments have | Some hundreds of lines | Nothing; limits that differ on purpose are passed in |
| 3 | **Merge** the copied helpers (`partOf`, `hz`, `play`, `rmsOf`, `cycles`) into `Tests.h` | One place to fix | Nothing |
| 4 | **Simplify** the DX7 cartridges' 928,298 checks: one for each voice, not one for each value | A readable count; hardly any time (4 s) | Nothing: the message names the first value that is wrong |
| 5 | **Remove** counts that only say a list is as long as it was: "all twenty synths", "has six models", the `count >= 20` half of "every sound is in the library" | They stop failing when something is added | Nothing real |
| 6 | **Simplify** `check (true, "damaged zips and banks are survived")`: check that the damaged file is refused and says why | A check that can fail | Nothing |
| 7 | **Simplify** the processor figures that are only printed: a generous limit for each, in release builds only, or take them out | A synth that becomes twice as heavy is noticed | A limit can fail on a busy machine, so it must be generous |
| 8 | **Simplify** the fixed waits (0.5 s in "plugins", 0.4 s taps in the tempo test, 0.1 s in the songs) to waiting for what is expected, where that is possible | Fewer chance failures on GitHub | Nothing |

I recommend all eight. 1 is the one that saves time; 2 to 6 make the tests easier to live with.

## Section by section

| Sections | Time | Verdict |
|---|---|---|
| hyper synth, grand poly, patch synth, pin synth, vintage poly, fm matrix, atomic galaxy, morph lead, supersaw, wavetable synth, duophonic synth, mono synth, bass line, 3-osc analog | 167, 98, 77, 77, 68, 61, 52, 52, 30, 31, 27, 11, 6, 13 s | Merge (1, 2). Keep what is each synth's own: sync, filters, matrix, patching |
| ready-made sounds: virtual analog, analog polys, analog monos, digital, chiptune | 112, 110, 83, 68, 22 s | Keep; takes over the loops (1) |
| binaural poly, hybrid poly, block synth, granular synth, spectral synth, phase distortion, 8-bit console, 16-bit console, 8-bit computer | 90, 35, 29, 25, 20, 15, 9, 19, 15 s | Keep; they already share `common()`. Their loops over the sounds go into (1) |
| modelled piano, guitar, bass, mallets, electric piano, brass, woodwinds, strings; string machine, talking synth | 11, 15, 7, 4, 3, 11, 17, 13; 6, 4 s | Keep; they are not in "ready-made sounds", so nothing is played twice |
| pipe organ, tonewheel organ, electric clav, FM synth, tape and amplifier | 12, 3, 4, 5, 3 s | Keep; helpers (3) |
| safe randomizer | 78 s | Keep: it is what makes Surprise safe to press |
| songs and layouts | 62 s | Keep: the most useful of all |
| convolution reverb | 55 s | Keep; perhaps shorter rooms |
| every factory sound, installed sample packs, presets for other synths | 49, 24, 6 s | Keep: the only check that each one loads and is heard |
| the dry sound gets through the effects, effects, limiter, vocoders, harmonizer, compressor, flanger, distortion, reverb controls, effects that follow the tempo | 16, 5 s, the rest 0 to 2 s | Keep; "has six models" goes (5) |
| plugins, CLAP and LV2, inside a DAW | 13, 1, 0 s | Keep: a plugin that crashes or hangs must not take the app along. Waits (8) |
| several processor cores, sound priority, MIDI clock, what the computer is doing | 13, 3, 2, 0 s | Keep, but they lean on the machine: a failure on GitHub alone may be chance |
| DX7 cartridges, Casio CZ presets | 4, 0 s | Simplify (4) |
| no clicks, sounds that sleep, save and restore, linked parts, keysplits, set lists, backing track, recording, looper, MIDI learn, several keyboards, audio inputs, exporting, control by other programs, downloading instruments | 0 to 8 s | Keep |
| every knob is whole, every panel control names a real parameter, choosing an instrument, inputs, keysplit and mixer on screen, credits, presets, ornaments, and the rest at two seconds or less | 0 to 9 s | Keep: they have found real faults, one this week (knobs cut off on the 8-Bit Console) |

## What is not tested

- **A keyboard unplugged and plugged in again**: `AudioHost` opens them anew, but no test goes there. The likeliest of these to matter live.
- **A song that can't be saved** (disk full, folder not writable). Only a recording that can't be written is tested.
- **A song file from a newer EasyKeys.** Song packs have a check for it; I found none for plain songs.
- **How heavy a synth is**: printed, never judged (7).
- **How anything sounds to a person.** The tests measure pitch, level and likeness; they can't say whether a trumpet is a good one.
