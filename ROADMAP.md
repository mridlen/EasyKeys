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

### "Audio" becomes "Settings"
Asked 2026-12-27. The *Audio* button at the top opens a window that has long held more than audio: the sound device, the keyboards and
their numbers, and the switch that lets other programs control EasyKeys. Call the button and the window **Settings**.
- The button (`TopBar.h`), which is 66 wide and needs room for the longer word, and the window's title (`MainView::showAudioSettings`).
- The texts that send the player there: "Choose one under Audio" (`InputModule.cpp`), "A smaller buffer, under Audio" (`InputPanel.cpp`)
  and "Keyboard numbers are set in Audio settings" (`SplitView.cpp`). `TestSongs.cpp` looks for "Audio" in the first.
- `README.md`, in three places: the keyboards' numbers, dropouts, and *Audio > Let other programs on this computer control EasyKeys*.
- "Audio input" stays: that is a kind of sound, not the window.

### The backing track's Options become a down arrow at its title
Asked 2026-12-27. The *Options* button at the far right of the backing track's bar is in the wrong place, doesn't say what it is for, and is easily confused
with *Settings* (above). The user recommends a down arrow by the track's title that opens the same menu: *Choose another file...* and *Remove from the song*.
- In `TrackBar`: take the button away and put a "▾" right after the title, like the one beside *Record*. A click on the title itself could open
  the menu too (proposed), as a larger place to touch. The picture of the track gets the room that the button had.
- A long title must stop with "..." before the arrow, and the menu opens under the arrow. Keep a tooltip, and a name for screen readers.
- When the file is missing the bar says "Find it under Options": change it to say where the menu is now. The arrow must work then as well.

### Symbols on the backing track's buttons
Asked 2026-12-27. *Play* and *Start over* in `TrackBar` show symbols in place of words: a triangle, that turns into two bars while the track plays, and a bar with a
triangle pointing back to it. Easier to know at a glance, and the picture of the track gets the room: they are 78 and 86 wide, and about 44 each is
still enough for a finger.
- Draw them as shapes, as `ChainStrip` does with its arrows. A symbol from a font may look different or be missing on another system.
- The words stay in the tooltip and as the name for screen readers: *Play track* / *Pause track* and *Start over*. Play's tooltip only says "Space bar" now.
- MIDI learn on *Play* stays.
- *Loop* gets a symbol too, two arrows going round, and moves from the right end of the bar to the other two: Play, Start over, Loop, then the title (decided
  2026-12-27). It stays lit while it is on, and its tooltip says *Loop*.
- *Play sequencer* (below) keeps its words. That also tells the two apart.

### The bar of layouts: a menu on the layout, no Tap, a tempo to type, and two Plays told apart
Asked 2026-12-27. All in `LayoutBar` and `TempoView`.
- **The layout's Options**: the user suggests calling it *Layout*, or a down arrow on the layout itself. Proposed: the arrow, on the tab of the layout that is
  played, as the song and the backing track (above) have. Same menu, and right-click stays. Pressing the arrow must not start a drag. Tabs too narrow for a name
  have no room for it either: the one that is played has to stay wide enough, as a touchscreen has no right-click.
- **Tap** goes from the main page, as the tempo box has one. That one is a plain button: make it a `StepButton` with the same `tap` parameter,
  or a pedal could no longer be connected to it by MIDI learn. Learned pedals keep working. The tooltip and tap tests in `TestScreens.cpp` use the one that goes.
- **Typing the tempo**: a click on the number in the tempo box makes it a field; Enter sets it, Escape leaves it. Held to the range of the knob. Typing
  tenths, such as 92.5, switches *Decimal BPM* on (proposed). While typing, digits must not change the layout, nor letters play notes. Off while a DAW's tempo is followed.
- **Two Play buttons**, one for the sequencers here and one for the backing track: name them for what they play, *Play sequencer* / *Stop sequencer* here, in
  the room that Tap and Options leave, and *Play track* / *Pause track* there, where it is the tooltip of a symbol (above). *Start* in the tempo box does the same as the one here: it goes, or gets the same name.
  - Only the names change. The user doesn't expect people to use sequencers and a backing track together (2026-12-27), so what happens then stays as
    it is: the track's Play runs the sequencers too, and stopping the sequencers pauses the track.
  - `Space` stays as it is: the track, or the sequencers in a song without one. The README names *Play*, *Tap* and *Start* in several places.

### Finding songs: a search box, and Open recent
Asked 2026-12-27, for when there are many songs. *Songs...* in the song menu opens the list of all saved songs (`SongsView`): give it a box above the list that leaves
only the songs whose name has what is typed.
- As the sounds list does it (`PatchBrowser`): "Search songs" while it is empty, capitals don't matter, and several words may come in any order.
- The keyboard starts in the box. Down goes to the list, Enter opens the song when one is chosen or only one is left, and Escape empties the box first.
- What is hidden must not stay chosen, or *Delete* and *Export* would take songs that can't be seen.
- After a rename or a delete the search stays. A renamed song that no longer fits is shown all the same, or it would seem gone. With nothing found, say so.
- **Open recent** (decided 2026-12-27): *Open* in the song menu gets that name and shows only the ten songs opened or saved last, the latest first, with the open one
  ticked. Every song is in *Songs...*. The order has to be remembered from one start to the next, on this computer; renaming and deleting a song go for
  this list too. The first time, before anything is remembered, go by when the songs' files were last changed.
- **Set lists** (decided 2026-12-27): adding songs to a set gets the same search box. It is a menu of every song now (`SetListsView::addSongs`), and a menu can't have a box to type in, so it
  becomes a small list that opens from the button. Songs that are in the set already stay ticked, and *All of them* stays, for when nothing is searched for.

### Effects on the master mix
Asked 2026-12-27. Effects are on each sound or audio input today; the user wants a chain of them on the whole mix too, reached from one of the mixers.
All the effects that a sound can have, plugins included, but no instrument, arpeggiator or sequencer.
- **Where** (proposed): the song mixer, on its *Whole song* strip, which has every layout, the audio inputs and the backing track in it. The
  mixer of the parts shows one layout only. A button there opens the usual row of effects and their panels.
- **In the sound** (proposed): in `Song::render`, after everything is added together and before the song's volume, so that the volume doesn't change how hard a
  compressor works. The click stays out of it, and the limiter in `AudioHost` stays last. Recordings and exported songs get the effects as well.
- `Chain` always has a source, an instrument or an audio input: it needs a third kind that takes the mix as it comes.
- Saved with the song, and songs without it sound as they did. Presets, MIDI learn and the control API (`add-effect` and the others go by part) should reach it.
- It must run on while echoes ring out, and cost nothing while it is empty.
- Decided 2026-12-27: the Vocoder effect is allowed there as well. The microphone it listens to can be muted in the song mixer, so that its plain voice isn't
  in the mix too.
- Decided 2026-12-27: a new song starts with none, as long as a limiter without delay is always on. It is: the one in `AudioHost`, with no look-ahead
  and no switch, comes after the song and the main volume, and recordings have one like it. Keep it so.

### What the code review left
From [docs/code-review.md](docs/code-review.md), whose 23 findings are all fixed (see In review):
- Still to read line by line: the instruments and our changes to `third_party`. They were run hard, not read.
- The envelope is written out in 14 instruments and the smoothed saw in 11. To be shared only when one of them is worked on anyway.
- To try with a real keyboard: unplugged while a key is down, and plugged in again.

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
A possible cause is gone since the code review: in the Linux downloads the OB could leave the processor so that other synths and effects with an LFO
made invalid numbers. It isn't known to be this bug.

## In review

- **Guitar and bass** (asked 2026-12-26): a Pedalboard effect with forty-odd pedals and a picker that says what each does and plays it (*Try it*), eight scenes,
  footswitches on controllers, notes and programs, a stage view with a large tuner; bass pedals, an octaver and a whammy; three more amplifiers and cabinets, a
  linked tone stack, the player's own cabinet recordings, and `.nam` captures of real amplifiers. *Plug in a guitar* or *a bass* in the Song menu sets it all up.
  Made without a guitar or a foot controller at hand: the levels and pitches are measured, the feel is a best guess. To try with real ones: the delay, how the drives
  answer to picking, the tuner on a real string, and a real foot controller.

- **The Supersaw's filter knobs, and the code review with its fixes** (asked 2026-12-25):
  - Whole knobs for the Supersaw's cutoff, resonance, envelope and key track, in place of the filter's picture. With a backing track loaded they were dots.
  - On every panel the knobs come first now, and a picture gets what is left or goes. Where a page is still too full, its knobs are all a little smaller.
    The same trouble showed on 10 other instruments, found by the test that now has a backing track too.
  - The report, and all 23 of its findings fixed. For the player: a keyboard's own Start and Stop buttons work, the arpeggiator switched on
    with the pedal down no longer leaves notes hanging, an unplugged keyboard lets go of its keys, plugins follow the song's tempo, no note is lost
    while the instrument is changed, and the Modelled Guitar and Bass are as loud at every sample rate. A sound takes 2.3 MB rather than 6.4.
  - In the Linux downloads, a synth played after the OB could go silent and stay so. Found by GitHub's tests of this.

## Ideas mentioned, not scheduled
- **Virus TI import, closer still** (the import itself is done, PR #12: all 3201 sounds in the user's TI banks load). What
  doesn't come across: the arpeggiator's patterns, its hundred wavetables other than as the nearest of our twelve, its
  filter and bit-crushing distortions other than as a little drive, and routes past the twelfth.
- The VST3 plugin: AU and CLAP too. JUCE makes an AU by itself, but it needs a Mac to try it on; CLAP needs another
  library. And a hand test of the VST3 in Reaper or Bitwig.
- More impulse responses: OpenAIR has many more (CC BY 4.0: check each); Voxengo's forbid redistribution.

## Done

- **PR #33**:
  - The sequencer, the arpeggiator and the click no longer drop a step that falls between two blocks of sound: at 44.1 kHz and
    120 BPM that was one in 256. Listen to "Jam - Acid riff" again, in case there is a second cause.
  - Tooltips come up at what they belong to, and whole.
  - "<", ">" and the arrow keys stay with the sounds that were searched for.
  - *Keyboard: On* and *Keyboard: Off* on the sequencer page.
  - Tap uses every tap, *Decimal BPM* allows tenths, and tapping along with a backing track finds its first beat. Could follow:
    working the tempo out from the recording itself, with Tap to choose between half and double.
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
