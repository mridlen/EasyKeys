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

### Duophonic Synth, in the style of the ARP Odyssey
A new built-in synth; "Duophonic Synth" is the working name. An original instrument "in the style of", with no
trademark in the app and no code copied from other clones. What makes it that synth:
- Two oscillators and two-note playing: one key plays both; with two held, one oscillator takes the lowest note and
  the other the highest. Both share one filter and one amplifier, with glide.
- Oscillator sync, pulse width modulation, a ring modulator, and white and pink noise.
- Sample and hold with its own small mixer, and an LFO, sent to pitch, pulse width or filter.
- A resonant low-pass with a choice of the three filters it had over the years (one 12 dB, two 24 dB), and a
  high-pass after it.
- Two envelopes, ADSR and AR, which the LFO can retrigger.

Sliders suit it better than knobs, as on the original. Presets as for every synth, and Surprise too.

### 3-Osc Analog: one panel, laid out like a Minimoog
Asked for because today's panel isn't as intuitive as the classic single one. It has three pages (Sound, Voices, More),
the oscillators stand side by side, and what belongs to one oscillator is spread out: its variable wave, sync and FM are
on More, away from its range and wave on Sound. Wanted:
- The three oscillators as three lines, one under the other, with the same control in the same column: range, tune,
  wave, variable wave and level. Oscillator 2's sync, and oscillator 3's keys switch and FM, sit on their own line.
- The sound read from left to right, as on the original: movement and glide, oscillators, mixer, then the filter and
  loudness envelopes.
- Everything on one page if it fits, or two at most: then the second holds only what was added beyond the
  Minimoog (voices and spread, the filter modes, slope and spacing, the second bus).

Knobs stay full size (the panel tests check it) and easy to touch; the graphs can shrink or go to make room.
Only the layout changes: the same controls and ids, so sounds, presets and saved songs stay as they are.

### FM8 import: what PR #20 left out
PR #20 brought FM8 imports nearer the ballpark (operator switches, touch, Hz offsets, both LFOs, the pitch envelope).
Still left out: operator pan, key scaling, envelope curves and loops, Z's filter, and FM8's effects (an imported
sound could bring EasyKeys effects with it). FM8's waves are best guesses (the sine stays a sine, the others become
the richer sine); confirm their place in the file and map them more closely, if presets made for the purpose turn up.
Same rules: FM Matrix's own sounds and saved songs must sound the same.

### Nord Lead 4: 31 quiet bells and performances
From PR #20's import: 31 dark bell programs come out very quiet; check whether that is the import or the sound.
Performances (`.nl4pbundle`, four slots with splits and layers) could come in later as layered parts.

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
