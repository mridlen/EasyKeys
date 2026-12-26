# Review of the code

Asked 2026-12-25, and on the same day the user approved all of it. **What was done about each number is just below**; the rest is the report as it was
written, before anything was fixed. The bugs have tests of their own, in `tests/TestReview.cpp` unless it says otherwise.

*Proven* means it was made to happen by running the real code. *By reading* means the code says so, but it hasn't been seen.

## What was done

| | |
|---|---|
| 1 | A keyboard's Start, Stop and Continue work the backing track. While *follow* is on they are the followed clock's, which start and stop the beat; Continue does so now too |
| 2 | The pedal is let go in the instrument when the arpeggiator takes over, and pressed again when it is switched off with the pedal still down |
| 3 | A keyboard that is unplugged lets go of its keys, pedal and wheels. It is closed too: one that came back at the same place counted as still open, and so wasn't heard. That part needs a real keyboard to try |
| 4 | The Modelled Guitar and Bass are as loud at every sample rate. At 48 kHz they are the same, sample for sample; **at 44.1 kHz 0.7 dB quieter, at 96 kHz 6 dB louder than before** |
| 5 | Plugins hear the song's tempo, beat and bars. They are still always told that it plays, as their arpeggiators and delays would stop otherwise (`tests/TestPlugins.cpp`) |
| 6 | A recording only counts what it lost itself |
| 7 | Asked at once, the VST3 gives the session it was just given (`tests/Tests.cpp`, with `--vst3`) |
| 8 | Notes played while the instrument changes wait for the new one, at most a hundredth of a second |
| 9 | Data entry and its selectors aren't sent again later. A sleeping sound wakes for them, so that they arrive in their order |
| 10 | Room for all the pieces is found first, or none are made |
| 11 | A sleeping sound follows the wheels in small steps, unheard, so nothing is left for the block with the first note, unless that comes within 50 ms of the wheel. It isn't told again what it knows |
| 12, 13 | No instrument asks for memory while it plays, and a test goes through all of them. It found one more: the Pipe Organ made room for each pipe's place the first time it spoke |
| 14 | Long system messages stop at the door |
| 15 | Each instrument is made when a sound first wants it. **A sound takes 2.3 MB rather than 6.4** (a few, such as Hyper Synth, 4.5), and is made in 3 ms |
| 16, 17 | Those threads sleep until there is something to do: none of them wakes any more, where they woke 320 times a second together |
| 18 | The song is only written out if something seems to have changed, and every 15 seconds in any case. EasyKeys at rest takes as much with 32 sounds as with one |
| 19, 20, 21 | Done. CI runs the current versions of its actions, and CLAP is 1.2.11 |
| 22 | The halving filter is in one place, `HalfBand.h`, for all 16. Every instrument gives the same samples as before. The envelopes and the saw were left, as suggested |
| 23 | The feedback starts from silence, and the sums go round in a way that is promised to work. The same turned out to be true of the synth's LFO, whose place in its wave came from memory too: also fixed |

**One more, found by GitHub's tests of these fixes: a synth could go silent on Linux, and stay so.** The compiler that makes the Linux downloads (GCC 13)
used old MMX registers in the OB's voices and didn't clear up after them. From then on `std::fmod` could answer "not a number", so a Hyper Synth
sound whose LFO follows the beat, played after an OB sound, stayed silent in that place, until the song was opened again. The code is the same in every Linux download so far;
the newer compiler on the development laptop doesn't do it, nor do macOS and Windows. The compiler is now told not to use them, and a test looks after every instrument.
It may or may not have to do with the muting bug: that was seen with effects, which this doesn't explain by itself.

**How it was checked.** With 1 to 6, 8 to 11, 14, 16 to 18, 23 and the organ's room taken out again, the tests of each failed as they should. All 40 instruments were recorded before and
after at 48 kHz, from the same start: every sample is the same. (The OB's oscillators start anywhere, as they did before, so two takes of it always differ.)

## In short

- The program is in good shape. No memory errors, no lost songs, nothing that can crash it was found. Songs, sounds and presets are always
  written to another file first and then swapped in. The control server only listens to this computer and asks for its key.
- **Two bugs that a player will meet**: a keyboard's transport buttons do nothing (1), and a note can hang for ever when the arpeggiator is
  switched on with the pedal down (2). A third is likely: unplugging a keyboard while keys are held (3).
- **One that depends on the sound card**: the Modelled Guitar and Bass are half as loud at 96 kHz (4).
- **Two places where the sound's own thread does too much**: waking a sleeping sound (11), and asking for memory while playing (12, 13).
- **Memory**: each sound takes 6.4 MB, about 4 of it for instruments that it doesn't use (15).
- Neither "the muting bug" nor "backing track echoes" was explained. See further down.

## Bugs

| | What goes wrong | Where | How sure |
|---|---|---|---|
| 1 | **A keyboard's transport buttons do nothing.** Start, Stop and Continue never reach the backing track, though the README promises it. The MIDI clock takes them all, also when *follow* is off. Since the clock came (`f319c3f`); the test for it goes round the part that is broken | `AudioHost::receive`, `MidiClock::received` | Proven |
| 2 | **A note hangs when the arpeggiator is switched on with the sustain pedal down.** The arpeggiator keeps the pedal's release for itself, so the instrument holds every later note until Panic. Six seconds after the key was let go it was still at full level | `Arpeggiator::run` | Proven |
| 3 | **A keyboard unplugged with keys or the pedal down leaves them down**, until Panic. Nothing lets go of them when it disappears | `AudioHost::openAllKeyboards` | By reading |
| 4 | **The Modelled Guitar and Bass get quieter as the sample rate goes up**: by 5 to 6 dB from 48 to 96 kHz, 12 dB to 192. At 44.1 kHz they are 0.7 dB louder. The pluck is spread over more samples, each one smaller, and nothing makes up for it. At 48 kHz nothing would change | `PluckedModule`, `pluckSize` in `strike` and `join` | Proven |
| 5 | **External plugins always hear 120 BPM.** Their tempo-synced delays, LFOs and arpeggiators don't follow the song. Nothing says so on screen or in the README | `PluginWorker::getPosition` | By reading |
| 6 | **A recording can be blamed for what was lost before it began.** With *keep the last minutes* on and a slow disk earlier, a perfect recording says that seconds are missing | `Recorder::start`, `lost` | Proven |
| 7 | A DAW that restores the VST3's session and asks for it back at once gets the old one, as it is loaded a moment later | `Plugin.cpp`, `setStateInformation` | By reading |
| 8 | A note played within 10 ms of choosing another instrument is lost: it goes to the old one, which is then silenced | `Chain::render` | Proven |
| 9 | Opening a song's layout sends every remembered controller again in order of number, data entry (6, 38) and its selectors (98 to 101) too, which can set the wrong thing in a plugin | `Song::activate` | By reading |
| 10 | Sharing out the keys between several sounds, when there is no room for all of them, leaves the first pieces behind | `Keysplit::divide` | By reading |
| 23 | The FM synth's feedback starts from whatever was in memory, for the first note of each voice. It fades in from nothing, so it can hardly be heard, but the same note isn't quite the same twice. Its sums also overflow with some patches, which works, but isn't promised to | `third_party/msfa`: `Dx7Note`, `fb_buf_`; `fm_op_kernel.cc` | Proven |

## The sound's own thread

It has a few thousandths of a second for each block, and anything late is a click. Every instrument and effect was run with its memory calls counted.

| | What | Measured |
|---|---|---|
| 11 | **Waking a sleeping sound costs up to 60% of a block at once.** A silent sound costs nothing, which is good. But if a wheel or knob moved while it slept, it first computes 50 ms that nobody hears, all in the block with the first note. Two such layers together don't fit in 2.7 ms. Better: put the wheels where they are without gliding, or catch up a little in each block | 0.5 to 1.6 ms of 2.7, on this laptop; Guitar and Piano the worst |
| 12 | **The Pipe Organ asks for memory eight times in every block**, by looking up its knobs by name as text. The other instruments keep them at hand | 68,270 times in the test |
| 13 | **Modelled Brass, Woodwinds and Strings** give memory back and ask for it again on some keys: JUCE's list shrinks itself when a key leaves it, which undoes the room that was set aside | 1 to 7 times in 3 seconds |
| 14 | Long system messages from a keyboard travel all the way through, copied with new memory once for each sound. Nothing uses them, so drop them at the door | By reading |

## Memory and processor

| | What | Measured |
|---|---|---|
| 15 | **Every sound holds all 40 or so instruments**, made and ready, to play one. Making each when it is first chosen would save most of it. `Song.h` still says "nearly 4 MB each" | 6.4 MB a sound; the most allowed, 256 sounds, would take 1.6 GB |
| 16 | The backing track's thread wakes for ever once a track has been opened, also when it is paused or taken away again | 245 times a second |
| 17 | The MIDI clock's and the recorder's threads look for work all the time, also when nothing is connected or recorded | 50 and 25 times a second |
| 18 | The whole song is written out as text every 1.5 seconds, on the screen's thread, to see if it changed. Each sound already counts its changes, which could say so | 18 ms with 32 sounds |

The window at rest takes 2 to 4% of one core, and an empty instrument between 0.1 and 1.3%. Of one core at 48 kHz, for eight notes (from 1.5 to 3 seconds of sound each, so
give or take a few percent):

| Heavy | | Light | |
|---|---|---|---|
| Hyper Synth | 38 to 47% | Drums, Mallets | under 1% |
| Binaural Poly | 30 to 35% | Electric piano, String Machine | 1 to 1.5% |
| Grand Poly, Patch Synth, Morph Lead | 20 to 24% | Organ, Clav, Voice, OB | 2 to 3% |
| Supersaw, FM Matrix, Atomic | 16 to 18% | Guitar, Brass, Winds, Strings, Piano | 4 to 9% |

Of the effects only the Convolution Reverb is heavy (11% and 13 MB at 48 kHz, 38% at 96 kHz); every other is under 3%. The Looper keeps 22 MB, for as
long as it is in a chain, also when nothing is recorded in it.

## Deprecated and out of date

| | What |
|---|---|
| 19 | JUCE 9.0.7 is the newest. **Deprecated calls of ours**: `ZipFile::Builder::addEntry` (`SongPack.cpp`, twice, and twice in tests), a number compared with an enum (`PresetImport.cpp:1296`), `createEditorIfNeeded` (tests). No other warning in our code |
| 20 | CI's actions are behind: `checkout` v5 (now v7), `upload-artifact` v5 (v7), `download-artifact` v5 (v8). They work, but GitHub stops running old ones in time |
| 21 | CLAP is 1.2.9, now 1.2.11: small, no hurry |

## The same thing written many times

| | What |
|---|---|
| 22 | The filter that halves the sample rate is written out in 16 instruments, the envelope in 14, and the smoothed saw wave in 11. The newer instruments share `VoiceParts.h` and `PolyModule.h`. The older ones work and are tuned by ear, so moving them gains no sound, only less to maintain. **Suggestion**: move only the halving filter, where it can be checked sample for sample, and leave the rest until an instrument is changed anyway |

## What was checked and is fine

- **Tuning**: every instrument, at 22, 44.1, 48, 88.2, 96 and 192 kHz: the same pitch within 3 cents. The Granular Synth moves by up to 5, which is its grains, and the OB by as much, which is its drift. **Loudness**: the same within
  1.5 dB at 44.1 to 96 kHz for all but the Guitar and the Bass.
- **Stress**: every instrument and effect with random knobs, keys, wheels, pedals, sample rates and blocks of 1 to 1024 samples: nothing that
  isn't a number, nothing that runs away. FM and Phase Distortion can ring for ever if an envelope is set to do so, as on the real ones.
- **Damaged files**: 164,000 of them, random and half right, through every import: no crash. A song file with a knob set to something that isn't a number gets the knob's usual setting.
- How layouts, sounds and effects change while playing: all without waiting, and nothing is freed while it may be heard.
- The limiters: they can't get stuck, so they are not the muting bug.
- Downloads are checked against their fingerprints before anything is unpacked.

## Still a mystery

- **The muting bug**: no cause found inside EasyKeys. Reading how effects are switched agrees with what was seen in December: it looks
  as if the sound is lost after the program. `catch.sh` is still the way to find out.
- **Backing track echoes**: the track is added once, after everything else. No second path was found.

## How it was done

Read in full: `src/core`, `src/app`, the VST3, the sequencer, songs, set lists, packs and downloads. Read in part: imports, plugins, effects, screens. The
instruments, 30,000 lines, were not read line by line, but all were run as above. clang-tidy went over most of the files (up to 113 of 128, before memory ran short); its five warnings of bad memory use were looked at, and none can happen. `third_party` was only run,
not read.

Before the fixes and after them the release tests pass. The memory check (ASAN), this time with one for undefined behaviour as well, finds nothing wrong
with memory in EasyKeys. One section, "sample player", ends with a leak of 27 KB that isn't ours: a system library keeps it when JUCE asks for the
hand-shaped mouse cursor. The checked builds of PR #32 and PR #33 leak exactly the same. The thread check (TSAN), run on the fixed code, finds nothing.
"songs and layouts" needs over 3 GB in it, so on a laptop with 7 GB it has to run alone.
