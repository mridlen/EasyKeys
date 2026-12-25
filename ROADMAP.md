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

### Bug: the Supersaw's filter knobs are dots
Asked 2026-12-25. On the Supersaw's *Sound* page, the filter's Cutoff, Resonance, Envelope and Key track show as dots.
- **Cause** (worked out from the layout code, not yet seen in a picture): it happens with a backing track loaded. The track's bar takes 40 off
  the height, which leaves the panel 396 at the usual window shape, and the page's two rows want 452. The bottom row is cut to 154, the
  filter's picture still takes its least height of 40 (`SectionView::resized`), and the filter type's line takes another 36, so the
  knobs get 30 of their 76: a dial 4 wide. The two envelopes beside it have no such line, so theirs only shrink a little.
- **To do**: whole knobs in place of the filter's picture, which the user is happy to lose. Without it the filter's knobs just fit, at
  their full 76. Dragging the picture for cutoff and resonance goes with it; the knobs do the same.
- The envelopes' knobs should be whole too, by letting their pictures get smaller. Better still in `SectionView` itself: knobs first, and the
  picture gets what is left, or isn't shown when that is too little. That covers every panel.
- **Test**: "every knob is whole on every panel" never has a backing track, so it missed this. Run it with one too, and fix whichever other
  panels it finds.

### A full code review
Asked 2026-12-25. Many synthesizers and features came quickly, so slow down and go over all of it: bugs, use of memory and processor,
deprecated calls, and whatever else turns up. The tests had their review on 2026-12-23; this one is of the program: about 66,000 lines in `src`,
half of them instruments, and our changes to what is in `third_party`.
- **First a report, then the fixes**, as with the tests: findings in `docs/code-review.md`, worst first, each with its place, what goes wrong and
  how sure it is. The user picks; the fixes go up in batches small enough to check. Best with no new features going in meanwhile.
- **Order**, by what would hurt most on stage:
  1. The sound's own thread: `src/core`, `AudioHost`. No waiting, no memory taken, no files; what is shared with the screen; what happens
     when sounds, effects and songs change while playing. Look for the cause of "the muting bug" and "backing track echoes" below.
  2. Songs, sounds and settings: saving, loading, older files, damaged or strange ones, imports (`PresetImport.cpp` is the largest file), and
     the control by other programs.
  3. The instruments, then the effects: hanging notes, clicks, tuning at every sample rate, and NaN (`jlimit` lets one through).
  4. The screen, the external plugins, the VST3, and the build with its CI.
- **Memory and processor**: measure each instrument and effect at rest and playing, and a large song; big buffers only when needed; nothing
  drawn or computed for what is off, silent or hidden. Compare before and after.
- **Deprecations and versions**: every compiler warning, ours and in what we build on; JUCE and the other libraries, which are held at fixed versions; the
  CI's actions and machines.
- **The same thing written many times**: envelopes, filters, LFOs, voices and glide across the instruments. Share them only where the sound
  stays the same, sample for sample.
- **Not to change**: how saved songs and sounds sound, and the full ASAN and TSAN checks. A bug that is fixed gets a test that fails without the fix.

### What the tests don't cover yet
From the review of the tests ([docs/test-review.md](docs/test-review.md)): a keyboard unplugged and plugged in again, a song that can't be
saved (disk full, folder not writable), and a song file from a newer EasyKeys.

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
The instruments of PR #25, PR #27, PR #29 and PR #30 were set by measured levels, pitches and spectra, not by ear. Listen through the
Binaural Poly, the chiptune synthesizers, the Modelled Piano, Guitar, Bass, Brass, Woodwinds and Strings, the Talking Synth, the Tape and the
Amplifier, and say which sounds to change. The same for the Compressor's characters and the Analog Color, whose amounts were set by
measured overtones. For the Talking Synth, say which words it gets wrong.

### FM8 and Nord Lead 4 imports: what is still a guess
- FM8: the loops inside envelopes (where they start and end in the file isn't known), the cabinet and the talk wah, and
  its waves, which are named nowhere we could read. Each needs a preset saved twice in FM8 with only that changed.
- Nord Lead 4: the arpeggiator's speed has no unit in the notes, and is taken as slow, middling or fast.

### Binaural Poly and the chiptune synthesizers: what PR #25 leaves
- **Binaural Poly**: the Super Gemini's two layers, sequencer
  and delay are left to EasyKeys' own layers, arpeggiator and effects.
- **The chips**: the 8-Bit Console has no recorded samples (the fifth channel of the
  original), and the 16-Bit Console's vibrato moves all operators alike. No import of old song or
  instrument files (such as `.sid`, `.nsf`, `.vgm`, `.tfi`).

### Modelled instruments: what could follow
- No recording that may be used was found of a steel-string acoustic, a fretless bass or slapped notes, so those are still by
  published numbers. Hammer-ons, muted notes and squeaks weren't measured either.
- The piano's strings and hammers are computed for each string alone; energy doesn't travel back from the soundboard
  into them, except as the sympathy control adds it.
- The guitar can't yet be given a chord chart; it lays out the keys that are held. No bottleneck that leaves the frets.
- The Talking Synth speaks English only. A dozen words with two sounds (*read*, *live*, *wind*) go by the words beside them;
  others, and longer sentences, can still come out wrong.
- Brass, woodwinds and strings: no recordings were found of a flugelhorn, an English horn, an alto or baritone saxophone or
  a solo viola or cello, so those are worked out from their nearest relatives or from a section. Each note has a string or a
  player of its own; no double stops that share a bow, and no fingerings that jump between registers.

### Watch for: backing track echoes
The user heard the backing track repeat, like an echo (not late). Looked at in PR #17 with no cause in the code: the
track is added once, after everything else, and a test plays a burst through a song with a delay and a reverb and
hears it once. A live audio input (the laptop's microphone hearing its speakers, through an echoing effect) could
do it. If it happens again: note whether an input part was on, keep the song's file before changing anything, and
compare with a build from before PR #14 (`828c150`).

### Watch for: the muting bug
Switching off the last effect in a chain, or a reverb's Mix at 0%, makes the dry sound silent; switching the reverb on
brings it back. Seen again on 2026-12-24 (Solo Viola, everything off but the limiter), so it was not the NaN fixed in PR #15.
A look at the running program found nothing stuck: volumes, switches and limiter were as they should be, and a recording
of its output, perhaps from after it had healed, was at its usual level with left and right the same. Freezing the program for half a minute
(for that look) was followed by the sound coming back. About 6700 rounds of random switching, adding, moving and removing
of effects, on one thread and on several, did not bring it about. **Next time**: don't touch anything, hold some notes and
run `~/.cache/easykeys/mute-bug/catch.sh` on the laptop, which says whether it is lost inside EasyKeys or after it.

## In review

- **PR #33** (asked 2026-12-25):
  - The sequencer, the arpeggiator and the click no longer drop a step that falls between two blocks of sound: at 44.1 kHz and
    120 BPM that was one in 256. Listen to "Jam - Acid riff" again, in case there is a second cause.
  - Tooltips come up at what they belong to, and whole.
  - "<", ">" and the arrow keys stay with the sounds that were searched for.
  - *Keyboard: On* and *Keyboard: Off* on the sequencer page.
  - Tap uses every tap, *Decimal BPM* allows tenths, and tapping along with a backing track finds its first beat. Could follow:
    working the tempo out from the recording itself, with Tap to choose between half and double.

## Ideas mentioned, not scheduled
- **Effects on the whole mix**: they are on each sound today. A chain after all sounds, for one compressor or color over
  everything, would be the usual place for mastering.
- **Virus TI import, closer still** (the import itself is done, PR #12: all 3201 sounds in the user's TI banks load). What
  doesn't come across: the arpeggiator's patterns, its hundred wavetables other than as the nearest of our twelve, its
  filter and bit-crushing distortions other than as a little drive, and routes past the twelfth.
- The VST3 plugin: AU and CLAP too. JUCE makes an AU by itself, but it needs a Mac to try it on; CLAP needs another
  library. And a hand test of the VST3 in Reaper or Bitwig.
- More impulse responses: OpenAIR has many more (CC BY 4.0: check each); Voxengo's forbid redistribution.

## Done

- **PR #32**: the jam box: a sequencer in every sound, with one Play for all of them, four patterns each, recording, and thirty ready-made
  patterns, that can be transposed; sounds that no keyboard plays, only their sequencer; the Analog Drums and the Punch Drums, in the style of the TR-808 and the TR-909, computed and not sampled, with
  sixteen kits each. And a stronger Analog Color, which could hardly be heard.
- **PR #31**: effects that color: characters for the Compressor (Glue, Smooth, Tube and Punch, with Color and Ignore lows) and the
  Analog Color.
- **PR #30**: Modelled Brass (36 sounds), Modelled Woodwinds (38) and Modelled Strings (40), measured on recordings from VSCO 2
  Community Edition and VCSL: held notes that follow touch, pressure, the wheel or a breath controller all the way through, slurs,
  and up to eight players for each. A capo for the Modelled Guitar; ornaments of sixteen steps; the 16-Bit Console's tremolo on any one
  operator, and as fast as it says (with one key it was six times too slow); waves of the player's own in the Binaural Poly; and
  the Talking Synth tells *I have read* from *I read*.
  Every test reviewed: each ready-made sound is played once, not two or three times, the instruments share one set of checks, and a synth that
  becomes much heavier is noticed.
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
