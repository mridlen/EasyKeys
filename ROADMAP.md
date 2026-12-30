# EasyKeys roadmap

What's planned, what's open, and what's done. Anyone working on EasyKeys, people or Claude sessions, keeps this file
up to date: add an item when it's asked for, and move it to **Done** when its pull request is merged.

How work goes in:
- Each batch of changes goes up as one pull request from its own branch, never straight to `main`.
- Before a pull request: the release tests, then the full memory (ASAN) and thread (TSAN) checks from clean builds.
- Builds use two jobs at most (`-j2`).
- CI must stay green on Linux, macOS and Windows. Tests wait for conditions, never for fixed times.
- What an older EasyKeys would lose from a song raises the number in `src/core/SavedFormat.h`. Songs from every release keep opening.
- Every instrument, sample set, impulse response or library added is credited in `CREDITS.md` and in the app.

## Next

### A Filter effect: one filter to rule them all
Asked 2026-12-30: not a generic filter, but the full gamut of filter models, with FSM's Philthy for Jeskola Buzz as the example. There is none for a sound's own chain: the EQ
has three bands and no low-pass or high-pass, the Wah is one voiced peak, and the Envelope Filter and Talking Filter are only pedals in the Pedalboard. What the user asked for is
the range of models; the lists and the rest are proposed, for the user to change.

**The models**, in families, in a picker that says what each does, as the Pedalboard's does:
- **FSM's seventeen**, all of Philthy's, under his names: 6L Multipeak, 6L Separated, 6L HiSquelch, 4L Skull D, 4L Twin Peaks, 4L Killah, 4L Phlatt, 2L Phlatt, 2L FrontFlt, 2L LaserOne,
  2L FMish, Notchez, 6H Relaxed, 6B Plain, 6X BatGuy, 6X Vocal1, 6X Vocal2. Philthy is the filters of his Infector synth, whose source is published:
  [`FSM/Infector/Filters.cpp`](https://github.com/Buzztrax/buzzmachines/blob/master/FSM/Infector/Filters.cpp), Krzysztof Foltman, Library GPL 2 or later, which fits our licence. Credit him.
  Each is three two-pole filters in a row, and the name is his recipe: the number is the poles that cut, L, H, B and X are low, high, band and other, and what is left of the
  three adds peaks or notches at set distances from the cutoff. It is written for 44.1 kHz only: ours must sound the same at every rate. The source is from 2007 and Philthy 0.5
  from 2003, so compare with the user's own copy by ear.
- **Classic circuits**, each with its own way of overloading and ringing, "in the style of" and without trademarks: the transistor ladder (6, 12, 18 and 24 dB); the diode ladder of acid
  basses; the screaming low-pass and high-pass pair of the MS-20; the SEM's sweep from low-pass through notch to high-pass; the Oberheim four-pole and the many mixed modes of
  the Xpander; the smooth Japanese four-pole of the Jupiter and Juno; the Prophet's; the Steiner-Parker; the dirty Wasp; the harsh Polivoks; the Synthi's; and the low-pass gate that
  closes like a struck drum.
- **Clean and exact**: low-pass and high-pass from 6 to 48 dB per octave, band-pass, notch, peak, shelves, tilt and all-pass.
- **Several at once**: two or three peaks that move together or apart, low-pass with high-pass, rows of notches.
- **Voices**: vowels to glide between, for a man, a woman and a child, and a choir.
- **Combs and phases**: combs that add or take away, tuned to the keys; phaser and flanger shapes from 2 to 24 stages; a bank of resonators, for strings, bells, tubes and wood.
- **Broken on purpose**: filters with distortion inside the loop, that bend their own cutoff or resonance; feedback that screams; sample and hold; ring modulation at the cutoff.

**Around the models**
- Two filters, A and B, each any model: one after the other, side by side, left and right, or a morph from one to the other.
- Cutoff, resonance, drive and mix always in sight, and one more knob whose name and work go with the model (spacing, vowel, stages, slope). The curve can be dragged, and moves as the filter does.
- What moves the cutoff, all usable together: an LFO (several shapes, free or in time with the song), how hard one plays, the keys, and a spread between left and right.
- Cutoff and resonance glide without steps under a knob, a pedal or MIDI learn. Changing the model while playing doesn't click.
- Ready-made sounds for every family: at least one for each model, and DJ sweeps, rhythmic sweeps, auto-wah and telephone.

**To mind while building**
- Look first at what there is: Atomic Galaxy has twenty kinds of filter, and the 3-Osc Analog, Bass Line, Duophonic Synth and Pin Synth have circuits of their own. Those synths must sound the same after.
  For the rest, [sst-filters](https://github.com/surge-synthesizer/sst-filters) of Surge XT (GPL 3) has ladders, diode, MS-20, Oberheim and Xpander kinds, combs and warping
  filters: take or write our own, crediting either.
- Tests for every model: at 44.1, 48 and 96 kHz, cutoff and resonance at both ends and swept fast, nothing invalid or dangerously loud. Models near the same loudness.
- Only the chosen models take memory and processor time. The circuits that distort need oversampling: measure what the dearest one takes.
- Model numbers are saved in songs: new ones are only ever added at the end, whatever order the picker shows. Mix at 0% leaves the sound as it was.
- The Wah, the EQ and the pedals stay as they are. Songs that use the Filter need a higher number in `src/core/SavedFormat.h`.

### The chips, the samplers, the piano and the strings: what 1.0.1 leaves
- **A clicking after some 8 hours idle**, which stopped at the first note (3-Osc Analog's Fat Bass, VST3 on Windows, WASAPI, 48 kHz, 1056 samples): the cause isn't known. The
  counters of silence that were found while looking for it can no longer overflow, but they didn't explain a sound. If it comes back: which DAW, and whether its meter shows it.
- **The size of the plugin's window** is to be tried in Jeskola Buzz with the Polac VST loader, where it was missed.
- **The piano and the strings** are nearer to the recordings by measurement; how near they are by ear is for the user to say. Not measured for the strings: slurs, the end of
  a note, short bows and plucking. Scripts: `~/.cache/easykeys/piano-harp` and `~/.cache/easykeys/strings-synthetic` on the laptop.
- **SoundFonts**: a General MIDI set to download, if one is found whose licence is clear; modulators other than those for velocity; `.sfz`.
- **Tracker sampler**: several recordings over the keyboard, and the instruments out of `.mod`, `.xm` and `.it` files.
- **Chips**: recorded samples on the 8-Bit Console and the pocket one's wave channel.

### After 1.0
Good to have, from the list made for 1.0 (2026-12-27):
- The Linux download is a bare program, without the menu entry and icon, and needs glibc 2.38. An AppImage or Flatpak built on an older system would do for both.
- An installer for Windows. Signing it costs money, as Apple's does: decided 2026-12-27, no paid signature for the Mac.
- A short page for somebody new: download, first sound, connect a keyboard. The README is a reference.
- A place to report bugs: a form on GitHub that asks for the version, the system and the song.
- Tests for a song that can't be saved and a keyboard unplugged and plugged in again (see below), and listening through the instruments (see below).
- Trying the VST3 by hand in a DAW on a Mac: nobody has, and the notes of 1.0.0 say so.

### What the code review left
From [docs/code-review.md](docs/code-review.md), whose 23 findings are all fixed (PR #34):
- Still to read line by line: the instruments and our changes to `third_party`. They were run hard, not read.
- The envelope is written out in 14 instruments and the smoothed saw in 11. To be shared only when one of them is worked on anyway.
- To try with a real keyboard: unplugged while a key is down, and plugged in again.

### What the tests don't cover yet
From the review of the tests ([docs/test-review.md](docs/test-review.md)): a keyboard unplugged and plugged in again, and a song that can't be
saved (disk full, folder not writable).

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
On 2026-12-28 the user hadn't noticed it in a very long time, so it may be gone with one of the fixes since, and 1.0 doesn't wait for it.
They will say if they catch it while it happens.

## In review

- **1.0.1: more chips, two samplers, the piano, the strings and the plugin's window** (asked 2026-12-29, PR #40): five chiptune synths (Pocket Console, 16-Bit Computer, Early Console,
  Small Waves, Sound Card), the 8-Bit Console's *Cartridge* page, the SoundFont Player and the Tracker Sampler; the Modelled Piano's start and the Modelled Strings' bow, measured against recordings;
  a size for the VST3's window; counters of silence that can't overflow. Songs that use what is new are saved as format 2.

- **EasyKeys 1.0.0** (asked 2026-12-28): `CHANGELOG.md`, with what 1.0 is, which the release shows on its page. Later releases show what is written there under their
  number, if anything, above the list of pull requests. `EASYKEYS_STAGE` is empty, so the merge publishes 1.0.0, and every one after it 1.0.1, 1.0.2 and so on.

## Ideas mentioned, not scheduled
- **Virus TI import, closer still** (the import itself is done, PR #12: all 3201 sounds in the user's TI banks load). What
  doesn't come across: the arpeggiator's patterns, its hundred wavetables other than as the nearest of our twelve, its
  filter and bit-crushing distortions other than as a little drive, and routes past the twelfth.
- The VST3 plugin: AU and CLAP too. JUCE makes an AU by itself, but it needs a Mac to try it on; CLAP needs another
  library. And a hand test of the VST3 in Reaper or Bitwig.
- More impulse responses: OpenAIR has many more (CC BY 4.0: check each); Voxengo's forbid redistribution.

## Done

- **The last things before 1.0** (asked 2026-12-28, PR #38):
  - A program built with `install.sh` says which release it comes after and by how many changes, `1.0.0-rc.1+3`, where it said `1.0.0`.
  - The version is beside *EasyKeys* in the top left corner, so that a picture of the screen shows it.
  - Paragraphs in *Credits* are no longer broken where the lines of the file are.
  - Pull requests are built with a version, as releases are. No preview of 1.0 was ever published: Windows cut the version in two the first time, and GitHub
    had no Mac free the second.
  - Tried by hand by the user on 2026-12-28, with builds slightly older than the last: the program on macOS, downloaded and built with `install.sh`, and the program
    and the VST3 on Windows. All of it worked.
- **Towards 1.0** (asked 2026-12-27, PR #37):
  - Releases are numbered 1.0.0, 1.0.1 and so on by themselves, and the program, the VST3, the tag and the downloads all say the same. *Settings* and *Credits* show it. Changes to
    documents alone make no release.
  - A song, sound, preset, set list, export or DAW project from a newer EasyKeys is refused, with the reason, and left as it is. If it was open when a newer one was last used, it is
    kept among the songs.
  - Files as 1.0 saves them, with every instrument and effect, are in `tests/saved`, and every build must open them with nothing lost.
  - The downloads have the licence, the credits, the licences of what is in them, where the source is, and how to open EasyKeys the first time.
  - The Mac programs are for Apple and Intel processors, and sealed with the free kind of signature. `install.sh` works on a Mac.
- **Clearer names and buttons, finding songs, and effects on the whole song** (asked 2026-12-27, PR #36):
  - *Audio* is called *Settings*. The backing track's *Options* became a down arrow at its title, and its Play, Start over and Loop are symbols, side by side.
  - The layouts' *Options* became an arrow on the tab of the one that is played, which stays wide enough for it. *Tap* is only in the tempo box, where a pedal can still
    be connected to it, and where the tempo can be typed; tenths switch *Decimal BPM* on.
  - *Play sequencer* and *Play track* tell the two Plays apart. Only the names changed: sequencers and a backing track are seldom used together, so what happens
    then stays as it was. *Start* in the tempo box went, as it did the same as *Play sequencer*.
  - A search box in *Songs...* and for adding songs to a set list. *Open recent* in the song menu has the ten songs opened or saved last, remembered on this computer.
  - Effects on the whole song, from *Effects* on the *Whole song* strip of the song mixer: before the song's volume, without the click, the Vocoder allowed. A new
    song has none. The limiter in `AudioHost`, without delay and always on, stays last: keep it so. To try by ear: a compressor on a full mix.
- **Guitar and bass** (PR #35, asked 2026-12-26): a Pedalboard effect with forty-odd pedals and a picker that says what each does and plays it (*Try it*), eight scenes,
  footswitches on controllers, notes and programs, a stage view with a large tuner; bass pedals, an octaver and a whammy; three more amplifiers and cabinets, a
  linked tone stack, the player's own cabinet recordings, and `.nam` captures of real amplifiers. *Plug in a guitar* or *a bass* in the Song menu sets it all up.
  Made without a guitar or a foot controller at hand: the levels and pitches are measured, the feel is a best guess. To try with real ones: the delay, how the drives
  answer to picking, the tuner on a real string, and a real foot controller.
- **The Supersaw's filter knobs, and the code review with its fixes** (PR #34, asked 2026-12-25):
  - Whole knobs for the Supersaw's cutoff, resonance, envelope and key track, in place of the filter's picture. With a backing track loaded they were dots.
  - On every panel the knobs come first now, and a picture gets what is left or goes. Where a page is still too full, its knobs are all a little smaller.
    The same trouble showed on 10 other instruments, found by the test that now has a backing track too.
  - The report, and all 23 of its findings fixed. For the player: a keyboard's own Start and Stop buttons work, the arpeggiator switched on
    with the pedal down no longer leaves notes hanging, an unplugged keyboard lets go of its keys, plugins follow the song's tempo, no note is lost
    while the instrument is changed, and the Modelled Guitar and Bass are as loud at every sample rate. A sound takes 2.3 MB rather than 6.4.
  - In the Linux downloads, a synth played after the OB could go silent and stay so. Found by GitHub's tests of this.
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
