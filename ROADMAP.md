# EasyKeys roadmap

What's planned, what's open, and what's done. Anyone working on EasyKeys, people or Claude sessions, keeps this file
up to date: add an item when it's asked for, and move it to **Done** when its pull request is merged.

How work goes in:
- Each batch of changes goes up as one pull request from its own branch, never straight to `main`.
- Before a pull request: the release tests, then the full memory (ASAN) and thread (TSAN) checks from clean builds.
- Builds use two jobs at most (`-j2`).
- CI must stay green on Linux, macOS and Windows. Tests wait for conditions, never for fixed times.
- Every instrument, sample set, impulse response or library added is credited in `CREDITS.md` and in the app.

## Next

### A full review of the tests: is there bloat, and is each one useful and practical?
Asked 2026-12-23. PR #14 went through the tests for flakiness only; this one asks whether each test earns its place. Read
all of `tests/` (about 12,000 lines) and, for every section, ask:
- **Useful**: which real fault would it catch? Is it one that a player would notice, or that has happened before?
- **Bloat**: is the same thing checked elsewhere, does it only repeat what the code says, or is it far longer than what it
  proves? Can sections that differ only in the instrument share one?
- **Practical**: how long does it take (in the release, ASAN and TSAN runs), does it break when a sound is changed on
  purpose, and does its message say what went wrong?

First a list for the user, with the time each section takes and a verdict: keep, simplify, merge or remove, and why. Nothing
is removed until the user has agreed to the list. Note gaps found on the way as well. The full ASAN and TSAN checks stay as they are.

### Modelled Brass and Modelled Woodwinds
Asked 2026-12-23: two instruments, made the way the Modelled Piano, Guitar, Bass, Mallets and Electric Piano were:
- Worked out as you play, with no recordings in the app. Real ones are measured (how loud each partial is, soft and loud,
  how a note starts and stops, breath and noise), and the model is set by those numbers. The scripts in `tools/piano`,
  `tools/pluck` and `tools/mallets` are the starting point; new ones go beside them.
- Only recordings whose licence allows it are measured, and each is credited in `CREDITS.md` and in the app. First to
  look at: VCSL (the piano's source too) and VSCO 2 Community Edition (CC0, the recorded Strings' source); which
  brass and woodwinds they have is to be checked.
- Processor time and memory are measured early, and each instrument gets its own ready-made sounds and tests.

What is new here is that these notes are held by breath, not struck and left to ring. Loudness and brightness must follow
the breath all through the note (from pressure, the wheel, a breath controller or an envelope), and overlapping notes
should slur.
- **Modelled Brass**: lips on a tube with a bell. Trumpet, flugelhorn, trombone (with its slide), French horn and tuba;
  the brassy edge when played loud, mutes, falls and growls; one player or a section.
- **Modelled Woodwinds**: an air jet (flute, piccolo, recorder, pan pipes), a single reed (clarinet, saxophones) and a
  double reed (oboe, English horn, bassoon); breath and key noise, vibrato, overblowing and growl.

### Modelled Strings
Asked 2026-12-23: bowed strings as a serious stand-in for real ones, made the same way as Modelled Brass and Woodwinds
(above): no recordings in the app, set by measurements of real ones. It is neither the String Machine, which is a Solina-style
synthesizer, nor the recorded Strings, which stay.
- Violin, viola, cello and double bass, each with the resonances of its own body; a solo player, or a section of
  players who differ a little in pitch, timing and vibrato, as real ones do.
- The bow is what makes it: its speed, its pressure and its place on the string, followed all through the note from the
  same controls as the breath, with bow noise and a scratch when pressed too hard.
- Ways of playing: long bows, slurs and slides, short and bounced bows, tremolo, plucked, harmonics, near the bridge or
  over the fingerboard, and mutes. The Modelled Guitar and Bass's strings (`src/instruments/PluckedModule.cpp`) may serve for the plucking.
- To measure first: VSCO 2 Community Edition, which the recorded Strings come from (CC0; violins, violas, cellos and a
  double bass). Solo players and single strokes to be looked for.
- A section costs a string for every player and note: measure the processor time early.

### Atomic Galaxy: Andromeda import, and a real Ion bank
PR #23 brought the synth and Ion and Micron import. Both of these need files that we don't have:
- **Andromeda import** (messages that start `F0 00 00 0E 1D`, 2350 bytes for each program). Alesis's "A6 MIDI Sysex
  Specification" gives the places, but no units for most values, so it needs a real bank to check against. The one the
  user downloaded, `alesis_andromeda_g.syx`, is a mislabelled Roland JV/XP-series bank.
- **A real Ion bank** to try the import on; so far only the Micron's 578 programs were. `alesis_ion_DivIssues(v2).syx`
  is a mislabelled Roland D-50 bank.
- 25 of the Micron's 578 programs come out nearly silent: single drum hits, four that need an audio input, one that waits for
  the sliders, slow swells such as UFO Blastoff, and a few that are quiet by their own numbers (Cyber Washer has every
  oscillator at nothing). The eighteen that peak above full scale with four-note chords are caught by the part's limiter.

### Listening, by someone with ears
The instruments of PR #25 and of PR #27 were set by measured levels, pitches and spectra, not by ear. Listen through the
Binaural Poly, the chiptune synthesizers, the Modelled Piano, Guitar and Bass, the Talking Synth, the Tape and the
Amplifier, and say which sounds to change. For the Talking Synth, say which words it gets wrong.

### FM8 and Nord Lead 4 imports: what is still a guess
- FM8: the loops inside envelopes (where they start and end in the file isn't known), the cabinet and the talk wah, and
  its waves, which are named nowhere we could read. Each needs a preset saved twice in FM8 with only that changed.
- Nord Lead 4: the arpeggiator's speed has no unit in the notes, and is taken as slow, middling or fast.

### Binaural Poly and the chiptune synthesizers: what PR #25 leaves
- **Binaural Poly**: the player's own waves can't be loaded as its digital waves. The Super Gemini's two layers, sequencer
  and delay are left to EasyKeys' own layers, arpeggiator and effects.
- **The chips**: ornaments have eight steps at most. The 8-Bit Console has no recorded samples (the fifth channel of the
  original), and the 16-Bit Console's LFO bends pitch and loudness for all operators alike. No import of old song or
  instrument files (such as `.sid`, `.nsf`, `.vgm`, `.tfi`).

### Modelled instruments: what could follow
- No recording that may be used was found of a steel-string acoustic, a fretless bass or slapped notes, so those are still by
  published numbers. Hammer-ons, muted notes and squeaks weren't measured either.
- The piano's strings and hammers are computed for each string alone; energy doesn't travel back from the soundboard
  into them, except as the sympathy control adds it.
- The guitar can't yet be given a chord chart; it lays out the keys that are held. No slide guitar, and no capo.
- The Talking Synth speaks English only, and its rules take each word alone, so *read* and *live* have one sound each.

### Watch for: backing track echoes
The user heard the backing track repeat, like an echo (not late). Looked at in PR #17 with no cause in the code: the
track is added once, after everything else, and a test plays a burst through a song with a delay and a reverb and
hears it once. A live audio input (the laptop's microphone hearing its speakers, through an echoing effect) could
do it. If it happens again: note whether an input part was on, keep the song's file before changing anything, and
compare with a build from before PR #14 (`828c150`).

### Watch for: the muting bug
Switching off the last effect in a chain, or a reverb's Mix at 0%, made a sound silent until the effect was removed
and added again. Most likely the NaN fixed in PR #15; not seen since. If it happens again, keep a copy of the song or
sound file before touching it.

## Ideas mentioned, not scheduled
- **Not wanted**: a drum machine. EasyKeys is not a DAW (the user, 2026-12-23).
- **Virus TI import, closer still** (the import itself is done, PR #12: all 3201 sounds in the user's TI banks load). What
  doesn't come across: the arpeggiator's patterns, its hundred wavetables other than as the nearest of our twelve, its
  filter and bit-crushing distortions other than as a little drive, and routes past the twelfth.
- The VST3 plugin: AU and CLAP too. JUCE makes an AU by itself, but it needs a Mac to try it on; CLAP needs another
  library. And a hand test of the VST3 in Reaper or Bitwig.
- More impulse responses: OpenAIR has many more (CC BY 4.0: check each); Voxengo's forbid redistribution.

## Done

- **PR #29**: eight new instruments, each with its ready-made sounds: the Modelled Mallets (52) and the Modelled Electric Piano (32),
  measured on real ones; the String Machine (31); Phase Distortion, in the style of the Casio CZ, with import of its presets (tried on 128 sounds of two real cartridges)
  (100); the Granular Synth (100); the Spectral Synth, in the ballpark of Absynth (102); the Hybrid Poly, in the style of the
  Summit (101); and the Block Synth, in the style of Kurzweil's VAST (100). Seven effects: Flanger, Bit Crusher, Frequency
  Shifter, Harmonizer, Shimmer Reverb, Granular Delay and Looper. The Modelled Guitar and Bass measured on real ones. The synthesizers menu
  split by type. New sounds all near the same loudness. The tests in pieces, each a test of its own, that can be resumed.
  At least 100 ready-made sounds for each synthesizer, and 50 for the simpler ones: a thousand new ones, all written here, and a
  test that names any two that are too alike.
- **PR #28**: the Modelled Piano measured on real ones: a grand, a stage grand and an upright to choose from, each partial as
  loud and as long as on the recordings; a soundboard and a pedal that no longer drown the strings; and a third of the
  work with the pedal down.
- **PR #27**: the Modelled Piano, the Modelled Guitar and the Modelled Bass, made without recordings, with 21, 27
  and 15 sounds; the Talking Synth, which says or sings what is typed, with 21 sounds; the Tape and Amplifier effects; three recorded
  spaces from OpenAIR for the Convolution Reverb; slides and accents in the arpeggiator's patterns; presets for plugins
  and the Sample Player; a louder ring for the 3-Osc Analog's filter, used by Voyager presets that need it; more of what
  is imported: the Nord Lead 4's impulse buttons, arpeggiator and effects, the Micron's effects and FM8's noise; and the
  README in sections.
- **PR #25**: the Binaural Poly, in the style of the UDO Super Gemini, with 25 sounds; a new menu group, Chiptune
  synthesizers, with the 8-Bit Computer (SID), the 8-Bit Console (NES) and the 16-Bit Console (Genesis), 71 sounds
  between them, all with ornaments; the menus in alphabetical order: instruments and their groups, downloads, effects
  and imports.
- **PR #24**: FM8's operator places, key scaling, envelope curves and effects, and the Nord Lead 4's morphs and
  performances, in their imports.
- **PR #23**: the 3-Osc Analog on one panel, oscillators line by line; the vocoder as an effect for any sound; the
  Duophonic Synth, in the style of the ARP Odyssey, with 25 sounds; Atomic Galaxy, in the style of the Ion and Micron,
  with import of their programs; instrument tests that can each be run on their own.
- **PR #21**: a new layer starts as a copy of the sound it's layered on, its effects included; drag a sound's tab
  to another place in the sound bar (it keeps its colour; held still first while the bar scrolls), and right-click
  or long-press it to delete that sound; drag a layout's tab to another place (its number follows the place);
  `move-part` in the control API.
- **PR #20**: a Limiter, on and last in every new part; a window behind the load figure showing what the computer is
  doing (cores, dropouts, EasyKeys and its plugin helpers); Surprise, safe new sounds on all 14 built-in synths; FM8
  imports nearer the ballpark (operator switches, touch, offsets, LFOs, pitch envelope); Nord Lead 4 import into
  the Morph Lead (976 real programs, credited).
- **PR #17**: linked parts as one instrument in several key ranges; effect knobs whole again (and a test of every
  panel's knobs); the 3-Osc Analog grown toward the Minimoog Voyager, with Voyager import; FM8 (`.nfm8`) import into
  FM Matrix; Nord Lead 3 switches from go-nordlead3's layout; three Desert Canyon impulse responses from Canyon
  Soundings (CC0); the 3-osc NaN, closed: not seen again in a CI-like build, with the Pin Synth's ring modulator made
  NaN-safe (if it comes back, it goes back on the list).
- **PR #15**: Nord Lead 3 import fixes (transpose, morph position, untrusted switches as defaults); a NaN can no
  longer silence a sound; a test that the dry sound gets through the effects.
- **PR #14**: Distortion with six models; a fuller Reverb (types, high and low cut, colour, bell EQ, width,
  modulation, early/late, ducking, tempo pre-delay); the Convolution Reverb; linked parts (to be redone, above);
  Nord Lead 3 import; Virus C's third oscillator and sustain slopes; MIDI learn for draggable graphs (the Pin Synth's
  stick); a review of the tests for flakiness.
- **PR #13**: delete an imported bank from the app; bank names stop before the count; right-click a layout tab; the
  control API; the Pin Synth (in the style of the EMS Synthi).
- **PR #12**: Hyper Synth grown toward the Virus TI, with TI, TI2 and Snow import.
- **Preset import**: Nord Lead 2/2X, Synth1, Virus A/B/C, Prophet-5 Rev4, DX7 and OB-Xf banks, and 214 more factory sounds.
- **PR #10**: several keyboards, each playing its own part.
- **PR #7**: the VST3 plugin.
- **PRs #1 to #4**: FM Matrix, Grand Poly, Morph Lead, Hyper Synth, Patch Synth and the Pipe Organ (Aeolus).
- Earlier: grouped instrument menu, Bass Line, Mono Synth, Vintage Poly, presets for every built-in instrument and
  effect, plugins (VST3, LV2, CLAP), set lists, arpeggiator, tempo and Tap, synced effects, recording, song export,
  MIDI clock, song notes and footswitch control.
