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

### Linked parts: one instrument in several key ranges
**In PR #17**: a range sends its notes into the first part's chain (one instrument, one memory), with its own keys,
octave and transpose; level, pan, mute and solo are the first part's. Songs saved with PR #14's copies load as ranges.
PR #14 made linked parts as separate instruments with their settings mirrored. That is wrong: a mono synth can't glide
between the two ranges. Wanted instead:
- one part, one chain, several key ranges; notes from every range go into the same instrument, so glide, mono
  priority, legato and the arpeggiator work across ranges, and memory is used once
- level and pan are shared; each range may have its own octave and transpose
- on the keysplit page the part shows as several blocks with the same name and colour; the menu item becomes "add
  another range for this sound", and unlinking turns a range into an ordinary part
- replace the mirroring code (`Keysplit::syncLinks` and friends), convert songs saved with PR #14's `link`
  attribute, and keep the control API's `add-part where=linked` and `unlink-part` working

### Effect knobs shrunk to a dot
**In PR #17**: a line of a panel was given knob height only when its first control was a knob, so the Reverb's line
starting with its Type box squeezed its knobs. Any knob now makes a line tall; a test checks every knob of every
instrument and effect panel.
Since PR #14 some effect panels show a dot where a knob used to be (likely the Reverb, Distortion and maybe the
Convolution Reverb). Every knob must be whole again: there is room, so make the effect's graph smaller or move it
rather than squeezing knobs. Check every effect panel at the usual window sizes.

### Backing track echoes
**Looked at in PR #17, no cause found in the code**: the track is added once, after everything else, and its ring
can't be overrun. A new test plays a short burst through a song whose keys have a delay and a reverb, from a file at
the card's rate and at another, and finds it once with nothing after. None of the saved songs has an audio input,
and the input device is the laptop's own (its microphone could hear the speakers if an input were live). If it
happens again, note whether an input part was on, and keep the song file.
The user hears the backing track repeat, like an echo (not late). `Song::render` adds the track straight to the output
with no effects, so look for it coming back in through a live audio input (a microphone or loopback) whose effects
echo it, or the track playing twice. Compare with a build from before PR #14 (`828c150`) to see if it is new.
If it comes back, keep a copy of that song's file before changing anything, so a test can load it.

### Where the 3-osc instrument's first NaN comes from
**Looked at in PR #17, not seen again**: the whole suite, built in `ubuntu:24.04` with gcc 13.3 as CI is, with every
3-osc oscillator and knob checked at the start of each block, found no NaN (the 3-osc code has changed since, for the
Voyager). Reading the code finds nothing uninitialised. A `juce::jlimit` that could keep a NaN in a feedback loop
(the Pin Synth's ring modulator) now refuses it; the rest are settings, or caught by `Chain::render`. (In a container
with no display, the set-lists test crashes in a message box; CI runs that part under a virtual display.)
On Ubuntu 24.04 with gcc 13 (CI's Linux), the first 3-osc instrument made in a process had oscillator 2's phase
already NaN at its first note. It doesn't happen with gcc 16, and valgrind finds no uninitialised reads. PR #15 made it
harmless (the oscillator repairs itself, and `Chain::render` drops a non-finite block and resets the module that made
it), but the source is unknown: maybe a stray write. It reproduces in an `ubuntu:24.04` podman container built like
CI. Also check other modules for `juce::jlimit` on values that could be NaN, since it lets NaN through.

### The muting bug, if it returns
**PR #17**: the song half of the dry-sound test measured too late for short plucks (it heard only the reverb's
tail); it now measures from the start of the note, so it guards plucks too.
Reported: switching off the last effect in a chain, or a reverb's Mix at 0%, made a sound silent; removing and
re-adding the effect fixed it. Most likely the NaN above (a reverb passes NaN on even at Mix 0%), fixed by PR #15.
If it happens again, keep a copy of the song or sound file before touching it.

### Impulse responses to ship with the Convolution Reverb
**In PR #17**: three Desert Canyon spaces (short, middle, long) from Canyon Soundings by Nathan Snider (CC0,
credited), sites F, I and K, cut where they have fallen 60 dB and kept as 16-bit FLAC (450 KB in all, in the app;
read only when chosen). Two sounds use them. Appended after "Your own file", so saved songs keep their spaces.
More could follow from OpenAIR (many CC BY 4.0: check each); Voxengo's forbid redistribution.

### Nord Lead 3 switches
**In PR #17**: the switches' places, and spare bits between them, are as in jstefani's go-nordlead3, and fit all
1280 real programs (spares all zero, every value in range).
The import reads names, knobs, oscillator and LFO 1 settings, transpose and morphs correctly (checked against 1280
real programs). From LFO 2's switches to the end of the switches, real programs don't match Clavia's manual, so those
come in as defaults. Fix if a reference turns up: someone with a Nord Lead 3, a documented format, or programs whose
settings are known.

### Minimoog Voyager patches in the 3-Osc Analog
**In PR #17**: sync, linear FM, a variable wave, two low-passes in stereo or high-pass into low-pass, 24 to 6 dB
slopes, sample and hold, and a second bus, all at the end with neutral defaults; six sounds that use them; import of
banks and single presets (`.syx`, `.mid`). The order of the buses' sources and destinations is a best fit to real
banks, as Moog's document doesn't give it. All 512 presets of four real banks load and play; most of the quiet ones are empty
"Default PROG" slots, and a few sing from the filter alone, which the 3-Osc Analog's filter hardly does (a possible
next step, if it can be done without changing its own sounds).
Load Voyager patches into the 3-Osc Analog, as Nord Lead patches load into Morph Lead and Virus patches into
Hyper Synth. The 3-Osc Analog grows toward a Voyager for this, the way Hyper Synth grew for the Virus TI: append to
choice lists, add new settings at the end with neutral defaults, and keep existing sounds and saved songs sounding
the same. What the Voyager has that the Model D-style instrument lacks:
- hard sync, oscillator 2 to oscillator 1 (left out at first because the Model D has none; wanted now as part of this)
- linear FM, oscillator 3 to oscillator 1
- a waveform knob that sweeps smoothly through the shapes, rather than a switch
- two filters: dual low-pass (stereo) or high-pass and low-pass
- two modulation buses with more sources and destinations, and a dedicated LFO

Still to find: the Voyager's SysEx patch and bank format (from its manual or another reference) and real patch files
to test against (ask the user whether they have banks). Presets that show off the new features, as for every synth.

### FM8 patches in FM Matrix
**In PR #17**: `.nfm8` import from the layout Hans Baier measured (nfm8-format, MIT): ratios, levels, the matrix,
envelopes folded to ADSR, transpose, one note and glide, and Z's filter. Left out for now: waves other than the
sine, the LFOs, effects, morphing and the arpeggiator. The SS047 pack's licence is unknown, so no real preset is in
the tests; they build one in that layout.
Load Native Instruments FM8 patches into FM Matrix, the instrument built in FM8's style (operators A-F, a free routing
matrix, modulation to any amount). Same rules as the other imports: FM Matrix may grow to cover what FM8 patches use
(more waves, X/Z operators, its effects, morphing), appending to choice lists and adding new settings at the end, so
existing FM Matrix sounds and saved songs sound the same. Where FM8 has something FM Matrix can't match, take the
nearest fit and say so in the README, as the Nord Lead 3 import does.
Still to find: FM8's own `.fm8` file format is not published, so it must be worked out from real patch files
(compare patches whose settings are known; ask the user whether they have FM8 banks).
A first one to test with: `~/Downloads/SS047/SS047_Fm8_Skrillex_Growl.nfm8` (1.9 KB, from a "SS047" sound pack,
with `SS047_Fm8_Growl.als`, an Ableton Live set that may hold the same patch as the plugin's saved state). It is
Native Instruments' chunked container (`hsin`/`DSIN` chunks, version string "1.2.0.1010"), mostly uncompressed, so the
settings are likely plain numbers inside. Check the pack's licence before any of its files go into the repo as test
data. DX7 banks that FM8 also loads
already import into FM Digital, and could be offered for FM Matrix too.

### FM8 sounds in the ballpark
Asked for after PR #17: imported FM8 presets load and play, but too much of what makes them sound like themselves is
left out. Not an exact copy: each should be recognisably the same kind of sound, in the same register, at about
the same loudness and brightness. In order of how much each is likely to help:
- **Waves.** FM8 has 32 per operator, FM Matrix 8. Read FM8's wave choice and map each to the nearest of ours
  (triangle, saw, square and the like directly; the rest to the closest in brightness). If a few common FM8 waves
  have no near fit, FM Matrix may gain them (appended to its wave list).
- **LFOs and the modulation envelope**, and where they go (pitch for vibrato, operator levels for tremolo and
  movement): FM Matrix has two LFOs, a mod envelope and mod slots for them.
- **Envelopes beyond ADSR.** FM8's breakpoints and loops are folded into attack, decay, sustain and release, which
  loses swells, double decays and repeating movement. Fit better (the shape's loudest point, its longest stage), or
  let FM Matrix's envelopes have an extra stage or a loop, added at the end with neutral defaults.
- **Per operator:** touch (velocity), key scaling, pan and fixed pitch, which FM Matrix has already.
- **Operator F's on/off switch**, still unmeasured; F always counts as on.
- **Z's filter** as FM8 has it, on only what is sent into Z, if FM Matrix can do that without changing its sounds.
- **Effects** (FM8's reverb, delay, chorus and the like): an imported sound could bring EasyKeys effects with it.

How to know it's in the ballpark: a few FM8 presets the user knows the sound of, and for each, notes from FM8
itself on its waves, LFOs and envelopes (or presets made for the purpose: one change each from a plain sine), so
each new field's place in the file is confirmed, not guessed. Compare by ear, and in the tests by loudness,
brightness and length against what FM8's settings say. The user has 11 real presets in
`~/.cache/easykeys/fm8-presets`; their packs' licences are unknown, so the tests keep building their own files.
Same rules as before: FM Matrix's own sounds and saved songs must sound the same.

## Ideas mentioned, not scheduled
- Bass Line: accent and slide steps in the arpeggiator's pattern builder.
- Presets buttons for plugins and the Sample Player.
- The VST3 plugin: maybe AU and CLAP too, and a hand test in Reaper or Bitwig.

## Done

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
