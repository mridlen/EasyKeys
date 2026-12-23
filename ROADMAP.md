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

### Tests in pieces, so that a run that stops can be resumed
Asked for 2026-12-23. All tests are in one file of over 10,000 lines, most of them in one long `main()`, and ctest sees them as one
test. When a run crashes, hangs or is stopped for want of memory, as thread (TSAN) runs have been near their end, everything
starts over. `--section=<name>` runs one part already, but nothing lists the parts or remembers which have passed.
- **A test of its own in ctest for each section**, each in its own process, so that one crash or lack of memory costs one section,
  each has its own time limit, and `ctest --rerun-failed` or `-R <name>` runs only what is needed. A `--list-sections` gives
  the names, so that no list is kept by hand, and an unknown name is an error rather than a pass with nothing run.
- **Resuming**: a runner that notes each section passed, for that very build and kind of check, and with `--resume` goes on from the
  first that hasn't. A new build starts from nothing, so that an old pass is never taken for a new one.
- **Sections that stand alone**: none may lean on what an earlier one left behind. Each has its own temporary folder and
  home, so that they can run in any order. Then see whether two at once fit in memory; one at a time stays the default.
- **The file split up** by subject (instruments, imports, effects, songs, plugins, screens), with the helpers in a header. It also
  builds faster after a small change, and does away with Windows' special stack size for the long `main()`.
- **Nothing is trimmed**: the same checks run as before, and the full ASAN and TSAN runs stay. Count the checks before and after to
  show it. CI keeps running everything on all three systems, and names the section that failed.

### Modelled Guitar and Bass measured on real ones
As PR #28 did for the piano: measure how loud each partial is and how it dies on recordings, then set the model by it,
with a table of numbers in the app and no recording. The scripts in `tools/piano` are the starting point. Besides the
partials, compare what the piano didn't have: the pluck's noise, where along the string it is plucked, soft against hard,
muted and staccato notes, hammer-ons, the sound of letting go, and squeaks. Recordings to measure, each CC0 by the
licence file in its own repository (checked 2026-12-23); credit those that are used:
- **Electric guitar**: Karoryfer's [Emilyguitar](https://github.com/sfzinstruments/karoryfer.emilyguitar) first, as it was
  recorded direct, without an amplifier (four strengths, three takes, releases, noises); then
  [Black And Green Guitars](https://github.com/sfzinstruments/karoryfer.black-and-green-guitars), a Gretsch and a
  Hofner (staccato, hammer-ons, releases).
- **Semi-hollow**: [Shinyguitar](https://github.com/sfzinstruments/karoryfer.shinyguitar), an archtop heard by its pickup
  and by a microphone at once, which could show what the body adds.
- **Nylon**: FreePats' [Spanish classical guitar](https://github.com/freepats/spanish-classical-guitar), one strength only, and
  filtered against noise by its makers, so its top end isn't to be trusted.
- **Electric bass**: [Growlybass](https://github.com/sfzinstruments/karoryfer.growlybass), a Jazz Bass with roundwounds
  recorded direct (four strengths, staccato, releases); [Pastabass](https://github.com/sfzinstruments/karoryfer.pastabass)
  for fingers against a pick and flat strings against round; and
  [Black And Blue Basses](https://github.com/sfzinstruments/karoryfer.black-and-blue-basses), two five-strings.
- **Upright bass**: the plucked notes of [Meatbass](https://github.com/sfzinstruments/karoryfer.meatbass).
- **Still to find**: a steel-string acoustic, a fretless bass, and slapped notes. The Ovation guitar at sfzinstruments has
  no licence, so it can't be used.

### The synthesizers menu, split up
Nineteen instruments are in *Synthesizers*, and more are coming. Agreed with the user 2026-12-23: by how they make their
sound, not by mono and poly, which would be lopsided, as several play both ways. To be built before the new synthesizers:

| Group | Instruments |
|---|---|
| Synths: analog monos | 3-Osc Analog, Bass Line, Duophonic Synth, Mono Synth, Patch Synth, Pin Synth |
| Synths: analog polys | Binaural Poly, Grand Poly, OB Analog, Vintage Poly; to come: the Summit-style synth, the String Machine |
| Synths: digital | FM Digital, FM Matrix, Wavetable Synth; to come: the spectral, phase distortion and granular synths |
| Synths: virtual analog | Atomic Galaxy, Hyper Synth, Morph Lead, Supersaw; to come: the VAST-style synth |
| Synths: voices | Talking Synth, Vocoder |

The common start of the names keeps them together in the alphabetical menu; *Chiptune synthesizers* becomes *Synths:
chiptune*. The electric piano goes under *Organs and keys*, and the mallets need a group (*Mallets and bells*).
*Import Presets...* is in the synthesizers' group today and needs a place of its own, at the menu's end.

### At least 100 ready-made sounds for each synthesizer
Asked for 2026-12-23: 100 or more each, and fewer are fine for the simpler ones, like the Bass Line. Counted that day:

| Goal | Sounds now |
|---|---|
| 100 | 3-Osc Analog 50, Hyper Synth 49, FM Digital 45, Vintage Poly 44, Wavetable Synth 43, Morph Lead 40, FM Matrix 39, Grand Poly 37, Supersaw 37, Patch Synth 31, Atomic Galaxy 30, Binaural Poly 25, Duophonic Synth 25, Pin Synth 24 |
| 50 to 60 (proposed) | Mono Synth 37, Bass Line 30, 8-Bit Console 25, 8-Bit Computer 23, 16-Bit Console 23 |
| 30 to 40 (proposed) | Talking Synth 21, Vocoder 15 |
| Reached | OB Analog 621 |

That is about 880 new sounds for the first row and 140 to 200 for the others. New synthesizers come with their full number.
- **All our own**: none is copied or converted from somebody's bank, the user's imported ones included.
- **Different from each other**: a hundred that a player would tell apart, not ten with a knob moved. Spread them over basses, leads,
  pads, keys, plucks, brass, strings, bells, movement and effects, as suits each synth, and use what only that synth has. Have the
  wheel, touch and pressure do something. A test compares the settings and the spectra, and names any two too alike.
- **Checked as now**: each plays, isn't too quiet or too loud, stays finite and stops when let go; and all are near the
  same loudness, so that going through them is no surprise.
- **Heard**: one synth or two at a time, so that the user can listen and say which to change before the next.
- The sounds there are now keep their names and settings, as songs and layouts use them. Bring the counts in the README up to date.

### A hybrid poly in the style of the Novation Summit
Sixteen voices in two parts, layered, split or dual. In each voice: three oscillators of plain waves or wavetables (rows of five
waves), FM from each oscillator to the next (3 to 1 as well) and from noise to the first, a ring modulator and noise; drive
before a 12 or 24 dB filter and distortion after it, or two 12 dB filters in series or side by side with a knob that moves them
apart; a loudness envelope and two others that can loop; two LFOs, and two more for all voices; sixteen routes with two
sources each; two *Animate* buttons that change the sound while they are held; and chorus, delay and reverb.
- Decide first how it differs from the Binaural Poly and Hyper Synth, so that it isn't a third of the same.
- Its two parts could be EasyKeys' own layers and splits, as with the Super Gemini.
- Importing Summit and Peak patches wasn't asked for. No published description of their files was found; it would need
  real banks and working out.

### A building-block synth in the style of Kurzweil's VAST
Its virtual analog side only: no samples and **no preset import** (the user's choice, as its programs lean on its sample
memory). Each layer picks an algorithm, a drawing of how its blocks are wired, and then what each block does: oscillators
that bend smoothly from one wave to another, hard sync, filters, shapers, wrapping, mixers, ring modulation and gain. Layers
can go through one another's blocks (cascade). Envelopes, LFOs and small sums of two controls (its "FUNs") move anything.
- What sets it apart from the Patch and Pin Synths is the algorithms: pick a shape, then fill it, with nothing to patch.
- Ours needs far fewer layers than the original's 32: a few, with the cost in processor and memory measured.

### A spectral synth, in the ballpark of Absynth
Asked for as additive synthesis with something of Absynth; the user wants the ballpark, not a copy, and **no preset import**.
Only the Tonewheel Organ and the Pipe Organ are additive so far. One instrument:
- **Additive at heart**: each voice a sum of partials, drawn as bars, with loudness, decay, stretch and detune over the
  whole row; a filter that works on the partials themselves; and a slow morph between several spectra. Perhaps later, a
  spectrum taken from a recording.
- **From Absynth**: three channels, each with an oscillator, a filter or shaper and a ring modulator or frequency shifter;
  long envelopes of many points that can loop and follow the tempo, drawn by hand; and strange, moving effects at the end.
- Partials cost processor time: measure early, and drop those too high or too quiet to hear.

### Modelled Mallets (the user: "big yes")
Struck and plucked bars, tines and pans, worked out as you play, as the Modelled Piano is: a mallet from soft yarn to hard
plastic, where it strikes, the bar's own overtones, a resonator tube below it, the vibraphone's motor and pedal, dampening, and
rolls. Vibraphone, marimba, xylophone, glockenspiel, tubular bells, kalimba and steel pan, and ones nobody could build.
Recordings to measure:
- [VCSL](https://github.com/sgossner/VCSL) (CC0): vibraphone, marimba, xylophone, glockenspiel, tubular bells, balafon, two
  kalimbas and three mbiras.
- [jSteelDrum](https://github.com/sfzinstruments/jlearman.SteelDrum) (public domain, Unlicense): a steel pan at five strengths.
- Not Terkelsen's Marimba or Kastendieck's Steel Drum at sfzinstruments: neither has a licence file.

### Modelled Electric Piano
Hammers on tines or reeds, with the pickup that makes the bark when played hard: where it stands, dampers, their noise,
and a suitcase's stereo tremolo. Tines, reeds and, if it fits, the plucked pads of the Pianet. Recordings to measure:
- [jRhodes3d](https://github.com/sfzinstruments/jlearman.jRhodes3d) (CC BY 4.0), the Rhodes our Sampler plays: from the harp
  directly, at five strengths, but with some EQ.
- [Greg Sullivan's E-Pianos](https://github.com/sfzinstruments/GregSullivan.E-Pianos) (CC BY 3.0): a Wurlitzer EP200 and a
  Pianet T, and a CP80 electric grand, which could become a fourth piano for the Modelled Piano.

### String Machine
In the style of the Solina: every key at once from divided-down saws, in a few registers, with one slow envelope and the
three-phase ensemble that makes it. Small, and cheap to run.

### A phase distortion synth in the style of the Casio CZ
The user loves the CZ. Two lines, each with one or two of eight waves, bent from a sine by the phase; three envelopes of
eight steps for each line, for pitch, wave and loudness; ring and noise modulation, detune and vibrato. With **import of CZ
presets** (`.syx`): enorrmann's [casio-cz-sysex-editor](https://github.com/enorrmann/casio-cz-sysex-editor) (MIT) has a
description of them, to be credited if used, and checked against real banks.

### Granular synth
Clouds of grains from the player's own recordings, or from ones made by EasyKeys: place, size, density, pitch, spread and
direction, each with some chance in it; a freeze; and an envelope or the wheel to move through the recording. It keeps its own
copies, as the Sample Player does. The Hyper Synth's grains are of its wavetables only.

### More effects
A flanger; a bit crusher; a frequency shifter and ring modulator; a pitch shifter and harmonizer; a shimmer reverb, with
freeze; a granular delay (it can share its grains with the synth above, and its pitch shifting with the shimmer); and a
looper, which needs thought first: footswitch control, following the tempo, and memory for long loops. Presets for each.

### Atomic Galaxy: Andromeda import, and a real Ion bank
PR #23 brought the synth and Ion and Micron import. Both of these need files that we don't have:
- **Andromeda import** (messages that start `F0 00 00 0E 1D`, 2350 bytes for each program). Alesis's "A6 MIDI Sysex
  Specification" gives the places, but no units for most values, so it needs a real bank to check against. The one the
  user downloaded, `alesis_andromeda_g.syx`, is a mislabelled Roland JV/XP-series bank.
- **A real Ion bank** to try the import on; so far only the Micron's 578 programs were. `alesis_ion_DivIssues(v2).syx`
  is a mislabelled Roland D-50 bank.
- 32 of the Micron's 578 programs come out nearly silent. Most are single drum hits, four need an audio input and one
  waits for the sliders. A few really are too quiet and need looking at: Cyber Washer, UFO Blastoff, Insane Dentist,
  Fly-By and Bromide. The thirteen that peak above full scale with four-note chords are caught by the part's limiter.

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
