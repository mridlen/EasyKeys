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

### Bug, for the next release: the sequencer drops notes now and then
Asked 2026-12-25. Heard in the song "Jam - Acid riff", with every chance at 100% and the processor nowhere near its limit.
- **Cause**: a step that falls between the last sample of one block and the first of the next is never played.
  `Sequencer::run` rounds its place up, which leaves it to the next block; there the step is a fraction of a sample in the
  past, and is skipped as one that is over. It takes every note of that step, in every sound whose sequencer has a step there.
- **Measured** by running that song's patterns through `Sequencer` for 64 bars, at its 120 BPM: at 44.1 kHz with blocks of 128
  (the user's settings, where a sixteenth is 5512.5 samples) one step in 256 is lost, on the first bar and every 16th after it.
  At 48 kHz none is, as every step is on a whole sample; at 133 BPM some are there too.
- **The same sums** are in `Arpeggiator::run` and in the metronome (`Song::addClick`), which should lose steps and clicks
  the same way. That is from reading them, not measured.
- **To do**: play a step that the last block left over, at the start of the next one, in all three. Test that every note comes out
  once, neither lost nor doubled, at 44.1 and 48 kHz, with several block sizes, tempos and swing. Today's tests use only 48 kHz, 120 BPM
  and blocks of 256, which can't show it. Then listen to the song again, in case there is a second cause.

### Bug: tooltips in the wrong place, and cut off
Asked 2026-12-25. The tooltips of Play, the tempo (BPM) and Tap in the top bar don't show at their buttons, and Play's is too big to be
seen whole.
- **Cause** (from reading the code): the app's only `TooltipWindow` belongs to the sounds list (`PatchBrowser`), and was meant for that alone.
  But JUCE shows the tooltip of anything under the mouse in it, and keeps it inside its parent: the list at the left, 240 wide.
  So every tooltip outside the list lands there, and one wider than the list is cut off.
- **To do**: one `TooltipWindow` for the whole window, inside `MainView`'s scaled `surface` so that it is drawn at the right size, and none in
  the list. Break long ones into lines, and shorten Play's. Test that the tooltips of the top bar's buttons, and of the sounds list, come
  up near what they belong to, whole and inside the window, also at the smallest window size. Check the VST3's window too.

### Bug: "<" and ">" leave the sounds that were searched for
Asked 2026-12-25. With "flute" typed in the sounds list's search and "All instruments" chosen, the "<" and ">" at the top go to sounds that
aren't in the list. They should stay on the ones that were found.
- **Cause** (from reading the code): `MainView::step` asks `PatchBrowser::lists`, which looks only at the chosen instrument. The words of the search
  are used in `PatchBrowser::rebuild` alone. So it happens with one instrument chosen too, and with the left and right arrow keys,
  which take the same way.
- **To do**: one check for both, of the instrument and the words, so that stepping and the list can't differ. If the sound being played isn't among
  those found, go to the nearest one in that direction; after the last comes the first; if nothing was found, stay. Without a search,
  as today. Test it with all instruments and with one, both ways round, and with the arrow keys.

### Turn the keyboard off from the sequencer page
Asked 2026-12-25. While jamming, a sound should be left to its sequencer, or given back to the keyboard, with one button on the
sequencer page. Today that takes a trip to the keysplit page: *From > Keyboard > No keyboard, only its sequencer*.
- The setting is there already (the part's `noKeyboard`), so the button and that menu show and change the same thing.
- Switched back on, the sound plays from the keyboard and channel it had before. The button should change only `noKeyboard`, as the
  menu's "No keyboard" also puts the choice of keyboard back to "Any keyboard".
- It is called "Keyboard: On" and "Keyboard: Off" (decided 2026-12-25): it says how it is now, and is lit while on.
- While the sequencer records, the keys are heard even with the keyboard off, as now; the button's tooltip should say so.

### Tap tempo that is good enough to find a backing track's tempo
Asked 2026-12-25: Tap isn't accurate enough to find a song's tempo while its backing track plays; more taps could go into it.
- **Today** (`MainView::tapTempo`): only the last six taps count, and of those really the first and the last, as it divides the time
  between them by the beats. It sets the tempo from the third tap on, and a pause of two seconds starts again. The tempo is a whole
  number, 40 to 240. Taps on the screen count when the finger comes up; a pedal's are timed up to 10 ms late, when the screen looks.
- **How far off**: simulated at 120 BPM, with taps that stray by 20 ms (an assumed spread), one time in twenty it is off by more
  than 2.7 BPM. A line fitted through all taps brings that to 0.5 with 16 taps and to 0.2 with 32.
- **To do**: keep every tap of a run, and fit a line through them. Leave out a stray tap, and allow for a missed one. Time each tap when
  the finger goes down, or when the pedal's message arrives. Show the number of taps while tapping.
- **Fractions of a BPM**: more taps alone won't keep the song with a recording, as the tempo is rounded: half a BPM off at 120 is
  0.75 s after three minutes. So the tempo window gets a button, "Decimal BPM" (the user wants a button for it, 2026-12-25). Off, the tempo
  is a whole number, as today; on, Tap and the tempo's own control go in steps of 0.1 or finer. Suggested: off at first, and saved with
  the song. Saved songs and learned knobs must keep their tempos.
- **With a backing track playing**: time the taps by the track's own position. The song's first beat is the start of the track, so one
  that begins with silence or a pickup also needs its first beat set, which the taps can give.
- **Could follow**: working the tempo out from the recording itself, with Tap to choose between half and double.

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

- **Jam box** (asked 2026-12-24; it replaces the earlier "no drum machine", but EasyKeys is still not a DAW, so patterns aren't arranged
  into songs): a sequencer in every sound, with one Play for all of them, four patterns each, recording, and thirty ready-made
  patterns, that can be transposed; sounds that no keyboard plays, only their sequencer; the Analog Drums and the Punch Drums, in the style of the TR-808 and the TR-909, computed and not sampled, with
  sixteen kits each. And a stronger Analog Color, which could hardly be heard.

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
