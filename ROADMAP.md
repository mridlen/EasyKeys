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

### Atomic Galaxy: Andromeda import, and a real Ion bank
PR #23 brought the synth and Ion and Micron import. Still open:
- **Andromeda import** (messages that start `F0 00 00 0E 1D`, 2350 bytes for each program). Alesis's "A6 MIDI Sysex
  Specification" gives the places, but no units for most values, so it needs a real bank to check against. The one the
  user downloaded, `alesis_andromeda_g.syx`, is a mislabelled Roland JV/XP-series bank.
- **A real Ion bank** to try the import on; so far only the Micron's 578 programs were. `alesis_ion_DivIssues(v2).syx`
  is a mislabelled Roland D-50 bank.
- Of the Micron's programs, 32 come out nearly silent (4 need an audio input) and 13 loud with four-note chords.
- The Micron's effects could bring EasyKeys effects with them.

### FM8 and Nord Lead 4 imports: what PR #24 left
- FM8: its noise operator (X), which the FM Matrix has nothing for (sounds made only of noise are silent); the loops
  inside envelopes (where they start and end in the file isn't known); cabinet and talk wah; its waves, which are still
  best guesses. The FM Matrix's own sounds and saved songs must sound the same.
- Nord Lead 4: the impulse morph buttons, the arpeggiator and the effects. 22 of 1273 programs can hardly be heard
  even with the wheel up.

### Binaural Poly and the chiptune synthesizers: what PR #25 leaves
- Their sounds were set by measured levels, not by ear: listen through them, and say which to change.
- **Binaural Poly**: the Super Gemini's two layers, sequencer, arpeggiator and delay are left to EasyKeys' own layers,
  arpeggiator and effects. The player's own waves can't be loaded as its digital waves.
- **The chips**: ornaments have eight steps at most. The 8-Bit Console has no recorded samples (the fifth channel of the
  original), and the 16-Bit Console's LFO bends pitch and loudness for all operators alike. No import of old song or
  instrument files (such as `.sid`, `.nsf`, `.vgm`, `.tfi`).

### Modelled piano
Asked for 2026-12-22: a piano made by physical modelling, not samples, similar to Pianoteq. The sampled grand stays.
- To model: felt hammers that get harder the harder they strike, one to three slightly detuned strings for each key
  with their stiffness (stretched partials) and two-stage decay, a soundboard and case, dampers, and strings that ring
  in sympathy under the sustain pedal.
- To adjust: hammer hardness, string length, tuning and stretch, unison detune, lid, where it is heard from, pedal,
  key-release and hammer noise. Half-pedalling and the soft and sostenuto pedals where the keyboard sends them.
- Presets from concert grand to upright, felted and honky-tonk, and some that no real piano could be.
- The load needs watching: many strings ring at once with the pedal down. Measure it early, with a limit on voices.
- An original instrument: no trademark in the app, and no code or data taken from Pianoteq.

### Modelled guitar and bass
Asked for 2026-12-22: guitars and basses made by physical modelling, not samples, as fully featured as possible.
- Steel-string and nylon acoustics, electric guitar, and fingered, picked, slapped and fretless bass.
- Strings: where and with what they are plucked (finger, pick, thumb), stiffness, age, fret noise and buzz.
- Pickups (single coil or humbucker, their place, tone and volume) for the electrics, a body for the acoustics.
- Playing: hammer-ons, pull-offs, slides, bends, vibrato, palm mute, harmonics, dead notes, and strumming, with chords
  laid out on six strings as a hand could play them. Needs a way to reach these from a keyboard: touch, overlapping
  notes, the wheel, pressure or key switches.
- An amplifier and cabinet would make the electrics complete; perhaps as an effect, so that any sound can use it.
- The strings, and the body's resonances, could share code with the modelled piano, so build the two with that in mind.

### README cleanup
Asked for 2026-12-22: organise `README.md`. *What works* is one list of over two hundred lines, mixing instruments,
effects and everything else.
- An **Instruments** section, grouped as in the app's menu (synthesizers, chiptune synthesizers, samplers, organs and
  keys, plugins), and an **Effects** section with an entry for each effect.
- The other features divided by subject, such as: playing (arpeggiator, tempo, MIDI clock), keyboards and MIDI learn,
  keysplits and layouts, songs and set lists, audio inputs and backing tracks, recording, sounds and presets.
- A short summary and table of contents at the top. Move and tidy what's there; don't lose facts.

### Tape effect
Asked for 2026-12-22: tape distortion, as its own effect or as a model of the Distortion, whichever makes sense.
Decided: its own effect, **Tape**. The Distortion's models are fixed curves, each sample shaped by itself, while tape
remembers what came before (hysteresis) and also changes the pitch and the tone, with controls the others don't need.
- Input drive, bias, tape speed (with its low bump and loss of highs), wow and flutter, hiss (off to begin with),
  level and mix.
- Presets from gentle glue to a worn-out cassette. Oversampled, as saturation makes harsh aliases otherwise.

### Speaking and singing synthesizer
Asked for 2026-12-22: computer vocals of the old school, not AI: type a word, and it is pronounced phonetically, spoken
or sung. "Or something along those lines", so the design is open.
- Suggested: a formant synthesizer in the manner of the 1980s speech programs. Rules turn English spelling into
  phonemes, which can be corrected by hand where the rules get a word wrong.
- The keys give the pitch. Each key says the next syllable or the whole text (a choice), and a held key holds the
  vowel. A Speak mode uses its own intonation instead.
- Voice size (child to giant), breath, robot-flat to natural pitch, speed, vibrato and glide; one voice or a choir.
- The words are saved with the sound, and presets come with words of their own.
- Check licences before using any code or rules: SAM's reverse-engineered source has no clear licence; eSpeak NG is
  GPL-3-or-later. Credit whatever is used.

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
- Bass Line: accent and slide steps in the arpeggiator's pattern builder.
- Voyager presets that sing from the filter alone, at full resonance, come out quiet in the 3-Osc Analog; its filter
  could ring more, if that leaves its own sounds as they are.
- More impulse responses for the Convolution Reverb, for example from OpenAIR (many CC BY 4.0: check each);
  Voxengo's forbid redistribution.
- Presets buttons for plugins and the Sample Player.
- The VST3 plugin: maybe AU and CLAP too, and a hand test in Reaper or Bitwig.

## Done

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
