# EasyKeys

A keyboard performance instrument for Linux, Windows and macOS, in the spirit of MainStage.
`SPEC.md` holds the full vision. This file covers what exists now, `CHANGELOG.md` what each release brought, and `ROADMAP.md` what is planned.

EasyKeys has fifty instruments of its own and plays the plugins you have. Split or layer up to 64 sounds over your
keyboards, put up to ten effects on each, arrange them in songs with layouts and set lists, and connect every knob to
your keyboard's controls. It runs as a program or as a VST3 plugin in a DAW.

![The 3-Osc Analog, with its sounds at the left and its effects above](docs/screenshots/analog.png)

<table>
<tr>
<td width="50%"><img src="docs/screenshots/hyper-synth.png" alt="The Hyper Synth, one of the virtual analogs"><br>The Hyper Synth, one of the virtual analogs</td>
<td width="50%"><img src="docs/screenshots/pin-synth.png" alt="The Pin Synth, whose board joins anything to anything"><br>The Pin Synth, whose board joins anything to anything</td>
</tr>
<tr>
<td width="50%"><img src="docs/screenshots/keysplit.png" alt="Four sounds over one keyboard, some of them layered"><br>Four sounds over one keyboard, some of them layered</td>
<td width="50%"><img src="docs/screenshots/sequencer.png" alt="The sequencer, with the Analog Drums"><br>The sequencer, with the Analog Drums</td>
</tr>
<tr>
<td width="50%"><img src="docs/screenshots/pedalboard.png" alt="A pedalboard, here behind the Modelled Guitar"><br>A pedalboard, here behind the Modelled Guitar</td>
<td width="50%"><img src="docs/screenshots/filter.png" alt="The Filter, with over a hundred models"><br>The Filter, two models at a time</td>
</tr>
</table>

- [Instruments](#instruments): [drum machines](#drum-machines), [guitars and basses](#guitars-and-basses), [mallets and bells](#mallets-and-bells),
  [organs and keys](#organs-and-keys), [samplers](#samplers), [plugins](#plugins), and synths: [analog monos](#synths-analog-monos), [analog polys](#synths-analog-polys),
  [chiptune](#synths-chiptune), [digital](#synths-digital), [virtual analog](#synths-virtual-analog), [voices](#synths-voices)
- [Effects](#effects), and [playing a guitar or bass through EasyKeys](#playing-a-guitar-or-bass): pedals, scenes, amplifiers and captures
- [Playing](#playing), [the sequencer](#the-sequencer-a-jam-box), [keyboards and keysplits](#keyboards-and-keysplits), [songs and set lists](#songs-and-set-lists),
  [inputs, backing tracks and recording](#inputs-backing-tracks-and-recording), [sounds and presets](#sounds-and-presets),
  [the computer](#the-computer)
- [Install](#install), [in a DAW](#in-a-daw), [importing presets](#importing-presets),
  [control from other programs](#control-from-other-programs), [recordings](#recordings)
- [Build](#build), [layout of the code](#layout), [licence](#licence)

## Instruments

Grouped as in the menu above the list of sounds.

### Brass, winds and strings

- **Modelled Brass**: lips on a tube with a bell. Trumpet, flugelhorn, French horn, trombone, bass trombone, euphonium and
  tuba, with the edge that comes when they are played loud; straight, harmon, cup and plunger mutes and the hand in a
  horn's bell; falls, rises, scoops and growls. Thirty-six sounds
- **Modelled Woodwinds**: an air jet (flutes, piccolo, recorder, pan pipes), a single reed (clarinets and four
  saxophones) and a double reed (oboe, English horn, bassoon), with breath, key noise, overblowing and growl. Thirty-eight sounds
- **Modelled Strings**: violin, viola, cello and double bass under a bow, whose place on the string and weight you choose.
  Long and short bows, tremolo, plucked and harmonics, and a mute. Forty sounds

  All three are worked out as you play, and were measured on real ones. Their notes are held, so loudness and brightness
  follow you all through the note: *Follows* chooses touch, touch and pressure, the mod wheel or a breath controller (CC 2), and an
  expression pedal (CC 11) works as well. With *One note, slurred*, a key pressed while another is held carries on
  without a new start, or slides. *Players* makes a section of up to eight, each a little apart in pitch, time and vibrato.
  Any instrument can be turned gradually into another of its family, or made larger or smaller than anybody builds them

### Drum machines

- **Analog Drums**: in the style of the first drum machines made of circuits that ring: a long, low bass drum, a snare of two
  tones and noise, hats and cymbals made of six square waves, a clap, a cowbell, congas and claves
- **Punch Drums**: in the style of the ones after them: a bass drum that drops, a snare with snap, and dense metal with a
  little grit

  Both have the same sixteen drums on the usual keys (General MIDI), so a beat plays on either, and no key is silent. Every
  drum has its own tuning, decay, colour and level; the whole kit has tuning, decay, accent, width and drive. All of it is
  worked out as you play, with nothing sampled. Sixteen kits each, and every kit brings a beat: choose one and press *Play sequencer*

### Guitars and basses

- **Modelled Guitar**: steel and nylon strings, electric and semi-hollow guitars, worked out as you play rather than
  recorded. Strings with a stiffness, an age and a ring of their own, plucked with fingers, a plectrum or a thumb,
  wherever along them you like; six tunings, a capo, and twelve strings; pickups at five places, single or humbucking; the
  resonances of a body. The panel shows the neck and where each string is held. Twenty-seven sounds, some of which bring an
  amplifier with them
- **Modelled Bass**: the same strings, longer, as an electric, a fretless or an upright bass with four, five or six
  strings, plucked, picked or slapped and popped. Fifteen sounds

  On both, a key pressed while another is held is a hammer-on or a slide, and letting it go pulls off to the first.
  Playing softly can mute with the palm, and playing hard can bring a harmonic, a slide or a pop. *Strum* spreads the
  chord you hold over the strings as a hand would, down, up or in turn. The wheel is vibrato, a palm mute or a whammy
  bar. *Key switches* (off until you say where they are) are nine keys that change how the others play: plain, palm
  mute, dead note, natural and pinch harmonics, slide, and strums down, up and muted; put them wherever they are out
  of the way of your keyboard or your split

### Mallets and bells

- **Modelled Mallets**: vibraphone, marimba, xylophone, glockenspiel, tubular bells, kalimba, steel pan and more, worked out
  as you play. How long each overtone lasts and how loud it is were measured on real ones. Choose the mallet from soft yarn to hard
  plastic, where it strikes, the tubes below the bars, the vibraphone's motor, how the bars are damped, and rolls for
  as long as a key is held; turn one instrument gradually into another, or stretch its overtones into one nobody could
  build. Fifty-two sounds

### Organs and keys

- **Electric Clav**: a steel string for every key, struck by a hammer and heard by two pickups, with the
  four tone switches of the original, a mute, and the sound of the string coming off when you let go.
  Eighteen sounds, made for the wah and the phaser
- **Modelled Electric Piano**: hammers on tines or reeds, or the plucked reeds of the smallest ones, heard by a pickup whose
  place makes the bark when you dig in. The panel shows the tine swinging in front of it. Dampers and their noise, wear, a
  suitcase's stereo tremolo and its amplifier. Measured on real ones. Thirty-two sounds
- **Modelled Piano**, worked out as you play instead of recorded: felt hammers that harden the harder they strike, one
  to three strings for each key with the stiffness and the slow second decay of real ones, a soundboard and a case,
  dampers, and strings that ring along with each other. Choose a grand, a stage grand or an upright: how their partials
  sound and die was measured on real ones. Change the hammers, the strings' length, tuning and stretch,
  how far each key's strings are from one another, the lid, the place you hear it from and the noises it makes; age it,
  or make a piano that nobody could build. Half-pedalling, the sostenuto and the soft pedal work where your keyboard
  sends them. Twenty-one sounds, from concert grands to felted uprights and honky-tonk. The recorded grand is in the Sampler
- **Pipe Organ**, Aeolus by Fons Adriaensen as made into a plugin by Arthur Benilov: three manuals and a pedal
  with fifty-four stops made by additive synthesis, couplers, tremulants and a swell box that follows an expression
  pedal. The keys play one manual or the pedal, so a keysplit puts the pedal under the left hand. Twenty-five
  registrations, four of them for the pedal
- **Tonewheel Organ**: 91 modelled tonewheels with nine drawbars, percussion, vibrato and chorus, key
  click, drive and a rotary speaker whose horn and drum speed up and slow down by themselves. The mod
  wheel switches slow and fast; the sustain pedal can do that instead of holding notes. An expression
  pedal works as the swell. Twenty-two sounds to start from

### Samplers

- **Sample Player**: your own recordings, one on each key. Drop WAV, AIFF, FLAC, Ogg or MP3 files, or a whole
  folder, on a key. Each has its own level, pan, tuning and fade, and plays to the end, while held, or in a
  loop; groups let one sound cut off another, as with hi-hats. Drag a recording to move it to another key. EasyKeys keeps its own copies, in
  `My recordings` next to its `samples` folder, so a song still plays when you move the originals
- **Sampler**, playing recordings of real instruments: a grand piano (eight velocity layers, key-release
  sounds), a 1977 Rhodes, a string section (long, tremolo, short and plucked) and bells (glockenspiel,
  hand chimes, tubular bells and vibraphone). They are streamed from disk, so that they need little
  memory; see *Recordings* below
- **SoundFont Player**: opens a SoundFont of yours (`.sf2`, or `.sf3` with its recordings compressed) and lists the instruments
  in it. Each of them is also a sound in the list, to search, split and layer like any other: see [General MIDI sounds](#general-midi-sounds).
  Only the one you play is loaded. A song remembers which file and which instrument; the file stays where it is, so if
  you move it, choose it again or put it in the `SoundFonts` folder next to `My recordings`. It has ten small instruments of its own to start with
- **Tracker Sampler**: one recording over the whole keyboard, faster for higher notes, as the music programs of the 1980s and
  90s did it. Drop a file in: its note is found by itself, and can be corrected. Drag its start, its end and the part that goes
  round while a key is held; or let each key play a slice of it. It can be as rough as it was then, with few bits, a low
  sample rate, steps between the samples or an echo, and it has the chips' ornaments. Twelve short recordings come with it, and twenty-five sounds

### Plugins

- **Plugins**: VST3, LV2 and CLAP instruments and effects that you have installed. *Plugins...* in the instrument menu, or in
  the **+** menu of the effects, opens a browser that searches them by name, maker, kind or format (each is marked CLAP, LV2 or VST3); it also sets the
  folders to look in, as many as you like. A plugin opens its own window; EasyKeys shows the controls you moved
  there, and all of them on request, to connect them to your keyboard. Each plugin runs in a program of its
  own: when one crashes or hangs, EasyKeys plays on, an effect lets the sound through, and it can be restarted
  as it was. Delays and LFOs in it that follow a tempo follow the song's

### Synths: analog monos

- **3-Osc Analog**, in the style of the Minimoog: three oscillators, a mixer that can growl, a ladder
  filter that can sing by itself, and glide. It plays one note at a time like the original, four
  detuned voices on one key, or chords with eight voices. Everything is on one page, laid out like the
  original, with a line for each oscillator. *Loud ring* lets the filter sing as loud as the oscillators. A hundred sounds
- **Bass Line**, in the style of the classic acid bass machine: one saw or square through a squelchy
  filter that sings. Hold a key and press the next to slide to it; strike hard to accent a note, and
  accents in a row climb brighter. Fifty-two sounds of acid lines, basses and leads
- **Duophonic Synth**, in the style of the two-note performance synths of the 1970s: hold two keys and each of its
  two oscillators plays one. Sync, a ring modulator, sample and hold with a mixer of its own, a choice of the three
  filters those synths had over the years, a high-pass, and two envelopes that the LFO can start. A hundred sounds
- **Mono Synth**, in the style of the small early-80s monos: a saw, a pulse whose width can move, a sub
  one or two octaves down and noise, into a four-pole filter. Its envelope can start again on every key,
  or with every turn of the LFO for trills; glide can be only for joined notes. Fifty-five sounds
- **Patch Synth**, a semi-modular synth patched without cables: every input has a switch that picks what feeds
  it, from any output there is. Three oscillators that can slow down to sweep the others, noise of three colours, a
  ring modulator, sample and hold, a lag, a four-pole filter, two envelopes and a spring reverb; wired from the
  start as a plain synth, and a page that says in words what goes where. A hundred sounds, many of them effects
- **Pin Synth**, patched on a pin board: every source down the side, every destination across, and a pin with a
  level wherever one goes into the other. Three oscillators (the third slows down to sweep the others), coloured
  noise, a ring modulator, a filter that sings on its own, a trapezoid envelope that can repeat, a joystick and a
  spring that can be fed back into the board. A Drone switch keeps it sounding when let go. A hundred sounds,
  many of them drones and effects

### Synths: analog polys

- **Binaural Poly**, in the style of the big binaural hybrids of the 2020s: every one of its ten voices is a pair, a
  synth for the left ear and one for the right, each with its own oscillators, filter and loudness. The first oscillator
  is a stack of seven, spread over both ears, and can blend one wave into the next, also waves of your own: a single one, the first and
  last of a row of them, or taken from early and late in a recorded note. The second follows it, rings with it
  or syncs to it. LFO 1 can be somewhere else in its turn for each ear, which makes sounds circle around you in
  headphones. A drive, a high-pass and a filter that sings, two envelopes (one can go round and round), a matrix from
  eight sources to eight places, unison, a ribbon and a chorus. A hundred sounds
- **Grand Poly**, in the style of the big late-70s two-layer polys: eight voices, each of two layers with
  their own oscillator, high-pass and low-pass filters and envelopes. How hard a key is struck and how hard
  it is pressed after brighten, swell, bend and shake each note; a ring modulator adds bells, and a ribbon
  on the panel bends from wherever it is touched. A hundred sounds of brass, strings, pads, leads, keys,
  bells, basses and effects
- **Hybrid Poly**, in the style of the Novation Summit: three oscillators of plain waves or rows of waves that can bend
  each other, all the way round; two filters in one, side by side or in a row, with a knob that moves them apart; drive before
  and distortion after; two shapes that can go round and round; four slow waves; sixteen routes, each of two sources
  multiplied; and two *Animate* buttons that change the sound while they are on. A hundred and one sounds
- **OB Analog**, a 32-voice analog polysynth built on a fork of the OB-Xf engine, with 621 factory sounds
- **Vintage Poly**, in the style of the late-70s five-voice classics: two oscillators with sync, noise and
  a four-pole filter in each of five or ten voices, or all five in unison. Poly mod lets the filter
  envelope and oscillator B bend A, sweep its pulse or move the filter, for sync sweeps and bells, and a
  Vintage knob lets the voices drift apart. A hundred sounds of brass, pads, leads, keys and basses

- **String Machine**, in the style of the Solina: every key at once from divided-down saws, in six registers, with one slow
  swell and the three-phase ensemble that makes it; a phaser, a plucked sound and a filter as some of its rivals had. Thirty-one sounds

### Synths: chiptune

- Eight **chiptune synthesizers**, each after the sound chips of old machines. All of them play *ornaments*: a few quick
  notes that each key starts with before it stays on its own, or that go round while it is held, the way one voice
  played whole chords in those games. Eighteen are ready made, one more is yours to draw in up to sixteen steps, and they can follow the tempo:
  - **8-Bit Computer**: three oscillators with seven waves, ring modulation and sync, an envelope each, pulse widths
    that sweep, and the one gritty filter they share, as the early or the later chip had it. Fifty sounds
  - **8-Bit Console**: two pulses, a triangle made of steps, and noise that can turn metallic. The second pulse can be
    the first one's echo, and loudness can go in sixteen steps. Its *Cartridge* page adds what some cartridges and the disk drive
    had beside it: two more pulses, a saw, a wave that another one bends, and a very short wave. Sixty-five sounds
  - **16-Bit Console**: six voices of four-operator FM in eight arrangements, with the roughness of the chip's
    converter, a tremolo on the sound or on any one operator, and square waves and noise from its little helper. Fifty-one sounds

  - **Pocket Console**: two pulses, the first with a sweep, a wave of 32 steps to choose or to draw with the mouse, and noise,
    hissing or metallic. Each is heard on the left, on the right or in the middle, through its little speaker if you like. Fifty sounds
  - **16-Bit Computer**: three squares and noise, the buzzing basses that its music programs got out of the volume, and a timer
    that cuts a square into something fatter. Fifty sounds
  - **Early Console**: two of the oldest chips, a console's and a computer's, with ten rough tones made of ones and zeros. In
    tune, or with the few pitches that they really had. Fifty-one sounds
  - **Small Waves**: two short waves at a time, one of which can bend the other, as a console, a cartridge or an arcade
    game played them. Twenty to choose from, or your own, drawn. Fifty sounds
  - **Sound Card**: FM of two or four operators with eight waves, from the years when a computer game asked which sound card you
    had. Fifty sounds

  They can play chords or one note, and most can share one chip's channels among the keys

### Synths: digital

- **FM Digital**, a six-operator FM synth in the style of the DX7, built on Dexed's engine, with
  100 sounds of its own. *Import Presets...* adds any `.syx` cartridge
- **FM Matrix**, a modern FM synth: six operators of eight waves each, any of them changing any other or
  itself through a grid you tap and drag, with ratios or fixed pitches, an envelope each, a filter, two LFOs, a
  mod envelope, noise that can be heard or change any operator, and six routes from the wheel, touch, pressure or the
  key to almost anything. A hundred sounds
  of keys, bells, basses, pads, leads and plucks
- **Granular Synth**: clouds of up to dozens of grains a moment, cut from a recording of your own (*Choose a recording...*) or from one
  of sixteen that EasyKeys makes itself. Where in the recording, how long, how many, how scattered, backwards, in which octaves; a freeze; and
  keys that play the pitch, the place in the recording, or both. A hundred sounds
- **Phase Distortion**, in the style of the Casio CZ: two lines of eight waves bent from a sine, ring and noise modulation, and
  six envelopes of eight steps. It loads CZ presets. A hundred sounds
- **Spectral Synth**: each note a sum of up to 64 partials that drift from one spectrum to another through four, out of
  twenty-five or one that you draw; stretched, shifted, combed, and filtered one by one. An envelope of up to eight
  points can go round and follow the tempo; a second oscillator adds or rings; and a pipe, a swarm or echoes wait
  at the end. A hundred and two sounds
- **Wavetable Synth**: two oscillators that sweep through twelve rows of waves, made for EasyKeys from
  vowels, FM and more, and can be bent, synced or used to bend each other, with up to seven copies of
  each. A filter that can form vowels, drive, and two LFOs, an envelope and the mod wheel to move it
  all. A hundred sounds, many of them talking growls

### Synths: virtual analog

- **Atomic Galaxy**, a deep virtual analog in the style of the Alesis Ion and Micron: three oscillators whose waves
  bend from one shape into another, with sync, FM and ring; two filters out of twenty, from ladders to combs and
  vowels, side by side or one into the other; three envelopes, two LFOs, sample and hold and a curve you draw, and
  twelve routes from anything to nearly anything. It loads Ion and Micron presets. A hundred sounds
- **Block Synth**, in the style of the virtual analog side of the Kurzweils: three layers, each with a wiring you pick out of twelve and five
  blocks you fill: waves, filters, shapers, ways to join two. A layer can go through the next one. *Sums* join two controls into
  one, such as one that is caught each time another rises. A picture shows what each block does. A hundred sounds
- **Hyper Synth**, the virtual analog of trance and dance music: two oscillators that can each be a classic saw or
  pulse, a HyperSaw of up to nine saws, a sweep through a wavetable or a pulse made of one, singing grains of one, a
  cloud of them, or vowels; the second in sync with the first or bent by it (FM); a third oscillator, a sub oscillator,
  noise and ring modulation; two filters in a row, side by side or one for each oscillator, with ladders of one to
  four poles and six kinds of saturation; envelopes whose sustain falls or rises, two more envelopes, three LFOs and
  eighteen free routes, each of which a second source can bring in (the wheel the vibrato, say) and which also reach the
  envelopes' times, the LFOs' speeds and the effects; unison of up to eight voices to a key; and its own drive (or rectifier, fewer bits, lower rate), EQ, chorus, phaser or flanger, echo
  and reverb. A hundred sounds of leads, pads, stabs, basses and movement
- **Morph Lead**, a quick virtual analog for the stage: two oscillators with sync and FM, a short envelope to sweep
  them, a filter of five kinds with drive, punchy envelopes and three-voice unison. Its morph moves up to twelve
  knobs at once from the mod wheel, touch or pressure, and *Impulse* jumps any knobs you choose to other places for as
  long as you like, at a press. A hundred sounds of leads, basses, pads, brass, keys and effects
- **Supersaw**: three to nine saws or squares, each a little out of tune with the others and spread across
  the stereo field, for trance leads, huge pads, stabs and plucks. A second oscillator, a sub and noise, a
  filter with its own envelope, and an LFO that can follow the song's tempo for gates. A hundred sounds

### Synths: voices

- **Talking Synth**, a computer that talks and sings in the manner of the 1980s: type words, and rules turn their
  spelling into the sounds of English, made by a pulse, noise and a row of resonances like those of a mouth. Each key
  sings the next syllable and holds its vowel for as long as it is held; or it says a word, a phrase or everything,
  at its own pace. Words that are spelt alike go by the words around them: *I have read*, *a live band*, *wind it up*. A key of your choice can start the words again (off until you choose one, beside *Start over*). A word the rules get wrong can be spelled as it sounds, or given as its sounds in brackets: `[HH AH L OW]`.
  Mouths from a child's to a giant's, a robot's flat voice or a natural one, breath, whisper, vibrato and glide, one
  singer or a choir. The words are saved with the sound. English only. Thirty-four sounds
- **Vocoder**: sing or talk into one of the song's audio inputs while you play, and the keys get your
  words. It plays its own synth, with thirty-one sounds to start from, and offers to add a microphone if
  the song has none. That microphone starts muted in the song mixer, so that only the vocoder is
  heard: the vocoder listens to muted inputs too. There is a **vocoder effect** as well, which gives your
  words to any sound you put it on, in up to 40 bands

## Effects

Up to ten in each sound, in any order, and more than one of a kind if you like. Right-click one, or hold a finger on it,
to add, swap, copy or remove. The effects' *Presets* buttons offer ready-made settings beside your own. *Plugins* that
are effects go in the same row.

- **Amplifier**: nine amplifiers (clean, tweed, British, lead, bass, acoustic, a chiming combo, modern high gain and modern
  bass) with gain, tone controls, presence, a power stage that sags, and a gate; then a loudspeaker cabinet out of nine, or
  none, and where the microphone stands. *Tone: Linked* makes bass, middle and treble pull on each other as in a real
  amplifier. It also plays captures of real amplifiers and your own cabinet recordings:
  see [below](#captures-and-cabinets-of-your-own). For the guitars and basses, and for anything else
- **Analog Color**: a little warmth, weight or shine, as from good studio equipment, for finishing a sound rather than distorting
  it. Tubes add the octaves, a transformer thickens the lows, a console rounds off the peaks, and an exciter wakes up the highs;
  with body and air to tilt the tone, and a picture of the overtones it adds. It does as much for a soft sound as for a loud one,
  from a touch to plain to hear, and keeps it as loud, so that switching it off and on compares the tone alone. Ten presets
- **Bit Crusher**: fewer bits and fewer samples a second, as in old samplers and games
- **Chorus**, with a depth, a width and an ensemble
- **Compressor**, clean or with some color of its own. *Character* chooses how it moves: clean, glue (lets go by itself, for
  holding a sound together), smooth, tube (firmer the louder you play) or punch. *Color* is how much warmth it adds, more
  the harder it works, and *Ignore lows* keeps deep notes from pulling everything else down. Ten presets
- **Delay**, which can follow the tempo in note values from its *Tempo* menu
- **Delay (Advanced)**: three lines, left, middle and right, that can each feed themselves and each other, in the style of Fuzzpilz's
  UnwieldyDelay for Jeskola Buzz. It starts as a plain stereo delay, and a picture shows its echoes. Each line has a length in milliseconds,
  samples or notes at the song's tempo, a phase (where in the line it is heard), repeats, level, pan and input, a filter that each echo
  goes through once more, up to eight in a row, and a limit, so that it can't run away. Repeats cross from left to right and back, or turn into
  each other by an angle. What is heard and what is fed back go forwards, backwards or back and forth. Up to three of
  the other effects go *inside* the repeats: a harmonizer makes echoes that climb, a reverb ones that melt away. And there are inertia (a new length bends the
  pitch, as on tape), wobble, ducking and a freeze. *Longest length*, on the *Movement* page, goes up to 20 s and is 2 s to begin with, to save memory. Twenty presets
- **Delay (Granular)**: echoes broken into grains, scattered, turned around and moved to other octaves
- **Distortion**, with six models: tube, overdrive, fuzz, soft and hard clipping and foldback
- **EQ**: low, middle and high, for a quick change
- **EQ (31-Band)**: a slider for each third of an octave, from 20 Hz to 20 kHz. Draw across them to set many in one go; double-click one to put it
  back, or press *Flat* for all. What is shown is what you get: sliders next to each other don't add up to more than they say
- **EQ (Parametric)**: up to 64 bands (add a second one for more), each a shelf, a band, a low, high or band pass, a notch or an all-pass, with a switch of its own. Drag
  the points on the graph, with Shift for fine steps; the wheel, or dragging with Alt or Ctrl, sets the bandwidth; double-click an empty place to add
  a band, and right-click one for its kind. Frequencies show the nearest note, such as *440 Hz (A4)*. *Phase* draws the phase as well, and *Full view* gives
  the graph the whole panel
- **Filter**: one for everything, with more than a hundred models in eight families: the seventeen of FSM's Philthy for Jeskola Buzz, classic
  circuits in the style of well-known synths, fifteen ways to use one ladder, clean and exact ones from 6 to 48 dB per octave, several
  peaks or notches at once, voices, combs, phasers and things that ring, and some that are broken on purpose. The *Model* menu says
  what each does. There are two filters, A and B, each of any model: only A, A into B, side by side, one on the left and one on the right, or a
  morph from one to the other. The curves show what they do to the sound, and can be dragged. *Character* is what each model
  has of its own, such as the slope, the vowels' mouth or the brightness of a string. On the *Movement* page an LFO, by itself or in time
  with the song, how hard you play and the keys move the cutoffs. So does an envelope that starts with every note, with the first of several, or, where there are
  no notes, such as on a guitar or on the whole song, with the sound itself. It is one envelope for all the notes together. What rings by itself stops soon after you do. Over a hundred and thirty presets
- **Flanger**: a comb that sweeps, like two tape machines, by itself or in time
- **Frequency Shifter**: moves every overtone by the same amount, or rings the sound with a tone
- **Harmonizer**: two more voices at other pitches
- **Limiter**: every new part ends with one, switched on, that catches sudden loud peaks (a ceiling of -1 dB; under it
  nothing changes); effects you add go in before it. It adds no delay unless you switch on *Look ahead*, which turns peaks
  down more smoothly for 1 ms of delay. Songs and sounds saved before it came keep their effects as they were
- **Looper**: records what you play, goes round with it and adds more on top, with one press or footswitch to record, play and
  add, and another to stop and clear. Loops of up to a minute, as long as you played or to the next whole beat or bar,
  forwards or backwards, and older layers can fade. A loop isn't saved with the song
- **Pedalboard**: up to fourteen guitar and bass pedals in a row, with scenes: see [below](#playing-a-guitar-or-bass)
- **Phaser**
- **Reverb**: a hall, room, plate or spring, with high- and low-pass, a color knob, a bell EQ, width, modulation, early
  reflections, ducking and a pre-delay that can follow the tempo
- **Reverb (Convolution)**: it plays spaces that EasyKeys makes itself (rooms, a chamber, a hall, a cathedral, a plate and a
  spring), recordings that come with it, of a stone church, York Minster and the Hamilton Mausoleum (from OpenAIR, CC BY 4.0)
  and three of a desert canyon (from Canyon Soundings, CC0), or a recording of a space of your own: choose *Your own file* and then a WAV, AIFF or FLAC impulse response, which is copied among your recordings and
  goes with a song exported to another computer
- **Reverb (Shimmer)**: a great space whose echoes climb by an octave, or a fifth, with a freeze
- **Rotary speaker**
- **Tape**: what recording to tape does to a sound. It remembers what came before, as magnetism does, so that loud
  passages round off and thicken; with bias, five speeds from cassette to 30 ips with their own low bump and highs, wow,
  flutter, wear, and hiss (off until you want it). Nine presets, from gentle glue to a worn-out cassette
- **Tremolo**, which can follow the tempo too, its pulses on the beat
- **Vocoder**, which gives your words to any sound you put it on, in up to 40 bands
- **Wah**

The whole song can have effects of its own, up to ten as well, such as a compressor to hold it all together: *Effects* on the *Whole song*
strip of the song mixer. Every layout, the audio inputs and the backing track go through them, the click doesn't, and the
song's volume comes after them. They are saved with the song and are in its recordings. A new song has none; the limiter that
always guards the speakers, without delay, comes after everything as before.

## Playing a guitar or bass

*Song > Plug in a guitar* (or *a bass*) adds an input with a pedalboard and an amplifier on it, ready to play once the input's socket is
chosen in the song mixer. Inputs start switched off, as a laptop's own microphone and speakers would howl. For the shortest delay, use an audio
interface with an instrument (Hi-Z) input and a small buffer, 128 samples or fewer; the input's page says what the delay is.

- **The pedalboard** is an effect like any other, so it goes on a synth or an organ too. *+ Pedal* shows every pedal there is, in groups,
  with a line in plain words on what each does and what kind of pedal it is in the style of. **Try it** plays a short riff on a modelled guitar or bass,
  first without the pedal and then with it, so that you can hear them all without a guitar at hand.
  There are a tuner, boosts, compressors, a noise gate, overdrives, distortions and fuzzes, wahs, an octaver, a whammy, choruses, phasers, a vibe,
  tremolos, echoes, reverbs, a looper and more; for bass a drive that keeps the lows clean, a fuzz, an envelope filter, a compressor, an equalizer and a preamp
- Click a pedal to turn its knobs, and its silver switch to turn it on and off. Drag it to move it. Right-click it, or hold a finger on it, to swap, copy or remove it.
  *More* shows everything else the effect in it can do. *Boards* has twelve ready-made boards beside your own
- **Scenes**: eight a board. A scene is which pedals are on and how their knobs are set, all changed with one press. Press an unused
  one and it starts as things are now; what you change next belongs to it. Echoes and reverbs ring on when they are switched off, unless *Echoes ring on* is off (click beside the pedals)
- **A foot controller**: right-click a scene or a pedal's switch, choose *Connect a footswitch*, and press it. Any MIDI controller that sends
  control changes, notes or program changes will do; a note or program that is connected no longer plays or changes layouts.
  With *Programs choose scenes*, programs 1 to 8 choose the scenes without connecting anything. An expression pedal can be connected to any
  knob; the wahs and the whammy follow one on controller 11 (or the mod wheel) by themselves, and volume pedals follow controller 7
- **Stage view** shows the scenes, the pedals and the tuner over the whole window, to read and press while standing. `Escape` closes it

### Captures and cabinets of your own

- **Captures** (`.nam` files, from [Neural Amp Modeler](https://www.neuralampmodeler.com)) are real amplifiers and pedals learned by a neural
  network. Thousands are shared by players. Choose *Your own capture* as the amplifier and then the file; it is copied to *My amplifiers*. Whether
  the loudspeaker is in it is up to its maker: if it is, switch the cabinet off
- **Cabinets** (impulse responses: `.wav`, `.aiff` or `.flac`): choose *Your own recording* as the cabinet
- Both go with a song that is exported to another computer. Mind their makers' terms before you pass them on

## Playing

- An arpeggiator in front of every sound: up, down, up and down, as played, random or the whole chord, in
  quarters to thirty-seconds and triplets, over up to four octaves, with length, swing and Hold. The first note
  plays as the key goes down and the rest fall on the song's beat. The sustain pedal holds keys for it. It is
  saved with the sound, and stays while you try other sounds with it
- *My pattern* in the arpeggiator: draw your own on a grid of up to 64 steps against the notes you hold, lowest
  first, with how loud, which octave and how likely each step is, and ties into the next step. A step can also
  slide into the next, or be accented, for lines like those of the acid machines (made for the Bass Line, but any sound
  of one note at a time follows). Rows past the
  notes you hold go round them again an octave up, so one key plays a pattern too. Eleven ready-made patterns to
  start from. With *My rhythm* on, the other orders (up, down...) play to the pattern's rhythm instead of evenly: each step that has
  a note plays the next one in the order
- A tempo for each song, to type, turn or *Tap* in the tempo box, with a click that marks the first beat of each bar. Arpeggiators follow it,
  and it starts again when the backing track is started from the beginning. *Tap* can be connected to a pedal.
  Every tap counts, so the longer you tap the closer it comes; a stray one is left out. *Decimal BPM* in the tempo box
  (or typing one, such as 92.5) allows tenths, to stay with a recording that isn't at a whole tempo. Tap along with a backing track, beginning on the
  first of a bar, and the song's first beat is found too, for one that starts with silence or a pickup; *First beat* in
  the tempo box sets it by hand.
  The delay and the tremolo can follow the tempo too
- MIDI clock, from *MIDI clock* in the tempo box: sends the song's tempo to drum machines, sequencers and
  effects, in time with what is heard, with Start, Stop and Continue as the backing track starts and stops, or
  from *Play sequencer*. Or follows a clock that comes in, its tempo and its Start and Stop
- MIDI learn: press the button at the top, tap a control, and move a slider, knob or button on your keyboard.
  One slider can move several things, and something else in each layout. It takes over when it passes where
  the control is, so that nothing jumps. Saved with the song; right-clicking a control works too
- A footswitch: the sustain pedal can work Next and Back, Tap, Record, the backing track's Play, the arpeggiator
  and its Hold, or an effect's switch (*Switch with a button or pedal...* in an effect's menu). Connect it with MIDI
  learn; while anything follows it, it no longer sustains. Forget it to have sustain back

Computer keys: `A W S E D F ...` play notes, left/right change sound, `Space` plays the backing track, or the sequencers in a song without one, `Esc` silences everything, `Ctrl+S` saves.

## The sequencer: a jam box

Every sound has a sequencer, *Seq* in front of it, that plays by itself while you play over it. *Play sequencer*, beside the tempo, or
`Space`, starts and stops those of all sounds together, so the drums of one part, the bass of another and the chords of a
third stay in step.

- Tap a grid to put notes in and take them out: the drums by name on a drum machine, notes on anything else, where dragging
  makes one longer. Up to 64 steps and eight notes in each, with how loud and how likely each is, accents, and slides into the
  next step. A pattern may be of any length, so three steps can go round against four
- Or press *Record* and play along: what you play goes to the nearest step while the pattern goes round, with a click to play to
- Four patterns, A to D. Another one comes in at the next bar, so that everything changes on the beat (or when the pattern
  ends, or at once). The mixer of the parts shows the four letters of every sound, to run a jam from one place, and with MIDI
  learn the pattern, *Play sequencer* and each sequencer can be on your keyboard's buttons
- Thirty ready-made patterns under *Patterns...*: beats from house to bossa, each with a second one, one with less and a
  fill, and bass lines, chords and arpeggios
- *Transpose* above the grid plays the patterns higher or lower, by semitones or octaves, without changing them. It is apart from
  the octave and semitones of the keysplit, which are for what you play, so that you can play over a sequence in another octave
- A sound can be left to its sequencer: *Keyboard: On* above the grid switches it off, as does *From > Keyboard > No keyboard* on the keysplit page. Nothing you play sounds it, except
  while its sequencer records
- Steps from quarters to thirty-seconds and triplets, with swing, note length and transposing. It follows the song's tempo, a MIDI
  clock, the backing track or the DAW. It is saved with the sound, and stays while you try other sounds with it

## Keyboards and keysplits

- Opens every connected MIDI keyboard by itself, including ones plugged in later, and numbers them: Keyboard 1, 2 and
  so on, in the order it first sees them. Click their names at the top left (or *Settings*) for the list, and *Set by
  playing* to number them by pressing a key on each in turn. Each part of a keysplit plays from any keyboard or from
  one (*From* on the keysplit page), or from none at all, and from any MIDI channel or one: a keyboard each for an organ's manuals and a
  pedalboard, or a sound on a keyboard of its own. With several keyboards the keysplit page shows them one at a time
  (*All keyboards*, *1*, *2*...), and a sound added or split there plays from that keyboard. A song names the
  numbers, not the keyboards, so it plays the same with other keyboards; the screen, and a DAW, play every part by
  its channel
- Keysplits: up to 64 sounds, split across the keyboard or layered, or one for each key, with a page that shows where each of
  them lies and another to mix them. Each has its own level,
  pan, octave, semitones, mute, solo and sustain pedal switch. A sound can be in more than one place: *Linked copy on
  the right* in a part's menu makes a part that plays the same sound over its own range, with its own level, pan and
  octave, and a change to the sound in either is made in both (the bass and treble of one organ, without the middle).
  *Layer on the same keys* starts the new layer as a copy of the sound it is layered on, with its effects, ready to
  change or detune. Drag a sound's tab to put it somewhere else in the row (while there are more than fit, hold it
  still a moment first, as a drag scrolls them); it keeps its colour. Right-click a tab, or hold a finger on it, to
  delete that sound
- Uses several processor cores: the sounds of a split or a layer are made side by side

## Songs and set lists

- Songs with up to 16 layouts, switched from the screen, with `Page Up`/`Page Down` or `1` to `9`,
  or by MIDI program changes; held notes keep their sound. Drag a layout's tab to put it in another place; its
  number, and so the key and program change that pick it, go with the place. The arrow on the tab that is played, or a
  right-click on any, renames, moves or deletes a layout
- Set lists: the songs of a gig in order, made under *Set lists...* in the song menu, a song as often as you like.
  While one plays, *Next* and *Back* beside the song's name, or `Page Down` and `Page Up`, step through every layout,
  and after the last one on to the next song. That song is made ready while you play, so the change is immediate and
  held notes ring on. Connect a pedal or a button of your keyboard to them with MIDI learn. Changes to songs are kept
  for the rest of the set, and EasyKeys asks whether to save them when you leave it
- A *Songs* window to search, open, rename, delete and export saved songs. *Open recent* in the song menu has the ten that were
  opened or saved last. Renaming a song renames it in the set lists
  too. Deleted songs and set lists go to the Trash
- Exporting a song, or a whole set list with its songs, to one `.easykeys` file with the sample player's
  recordings and the backing tracks, for another computer or for safe keeping. Importing asks before replacing
  songs with the same names, and says which sample packs and plugins are needed but not there
- Notes for each song: lyrics, chords, cues. *Notes* shows them in large type, scrolled with a finger, and
  they change with the song as you step through a set. Chords written above the words stay above them

## Inputs, backing tracks and recording

- Up to four audio inputs in a song, for voice, guitar or bass, each with gain, low cut, gate, compressor
  and the same effects as the keys. They start switched off, and no microphone is opened before
  a song has an input
- A backing track for each song: WAV, AIFF, FLAC, Ogg or MP3, with a picture to jump around in and a
  loop switch. The arrow at its name changes or removes it. It carries on when the layout changes. `Space`, or a keyboard's own transport buttons
  (unless a MIDI clock is followed, which they then belong to), starts and stops it. The song remembers where the file is; it doesn't keep a copy
- A song mixer for the inputs, the keys, the backing track, the level of each layout and the whole song. *Effects* on its *Whole
  song* strip opens [effects on everything together](#effects). The
  *Song* volume at the top is saved with each song; *Main* is for all of them
- Recording to 24-bit FLAC files in a Recordings folder, named after the song and the time. What is heard is
  recorded, backing track and inputs included, but not the click. *Record* can be connected to a pedal, can
  start and stop with the backing track, and can keep the last few minutes so that something good can be
  saved after it has happened

## Sounds and presets

- A menu above the sound list picks the instrument, grouped as above; each comes back with the sound it last had
- Save your own sounds (instrument and effects together) and keysplits; the session is restored on restart
- Presets: the *Presets* button on any built-in instrument's, plugin's or effect's panel saves its settings alone under a
  name, brings them back, deletes them (to the Trash) or starts again from its plain settings. What your
  keyboard controls stays as it is. An instrument's presets are in the list of sounds too, under its own heading
- Surprise: the *Surprise* button beside *Presets* on each built-in synth (not the organs, samplers or plugins)
  makes a new sound, a little different or very different from the one there. It changes only what shapes the
  sound: waves, filters within a range that sounds well, envelopes, modulation depths. Volume, tuning, pitch,
  voices, glide, bend, what the wheel and pressure do, the synth's own effects, and whatever could silence it stay
  as they are. Each new sound is played out of sight first and tried again if it is silent or too loud. *Back to
  how it was* returns to the sound before the surprises; keep one you like with *Presets* or *Save*
- Import Presets: *Import Presets...* in the menu of the sounds list reads the preset banks of the real synths. It asks
  which synth they were made for, and the sounds play on the instrument here that is closest to it:
  Clavia Nord Lead 2, 2X, 3 and 4 or Synth1 (Morph Lead), Access Virus A, B, C and TI (Hyper Synth), Alesis Ion and Micron
  (Atomic Galaxy), Minimoog Voyager (3-Osc Analog), Sequential Prophet-5 and Prophet-10 Rev4 (Vintage Poly), Native Instruments FM8 (FM Matrix), Yamaha DX7
  (FM Digital), Casio CZ (Phase Distortion) and OB-Xf (OB Analog). It takes `.syx`, MIDI files, `.sy1`, `.nfm8`, `.nl4s`, `.nl4sbundle`, `.nl4p`,
  `.nl4pbundle`, `.fxp`
  and zips of them, each where that synth uses it. The FM Digital and the OB Analog play theirs with the engine
  they were made for; for the others it is a translation, so that a sound is close, rather than the same, and a part the
  instrument here doesn't have is left out. See *Importing presets* below

## The computer

- What the computer is doing: click the latency and load figure at the top left (the load is the share of each
  audio block's time spent making it) for a window with each core's use over the last fifteen seconds, the
  highest load and the dropouts since it opened, and EasyKeys's own process and the ones it started (plugins and
  plugin scans), with their use, memory and threads. It measures only while it is open, four times a second, and
  shows what that costs
- Sound goes before other programs, also on Linux, where nothing needs to be set up for it on most
  desktops. The Settings window tells whether it does, and counts dropouts

## Install

**Ready made**: take the newest [release](https://github.com/mridlen/EasyKeys/releases/latest) for your system and unpack it. The `VST3` files are for
[DAWs](#in-a-daw). *Settings* and *Credits* say which version you have.

| System | Needs | The first time |
|---|---|---|
| Windows | Windows 10 or later, 64 bits | Windows may say that it protected your PC: *More info*, then *Run anyway* |
| macOS | macOS 11 or later, Apple or Intel processor | macOS says that it can't check EasyKeys: *System Settings > Privacy & Security > Open Anyway*. Or, in Terminal, `xattr -dr com.apple.quarantine /Applications/EasyKeys.app` |
| Linux | 64 bits (x86), glibc 2.38 or later, such as Ubuntu 24.04 or Debian 13 | Nothing. The `AppImage` is the whole program in one file: allow it to be run (*Properties > Executable as Program*, or `chmod +x`), and open it |

The questions are asked because EasyKeys isn't signed with certificates, which cost money every year.

**Built by yourself, on Linux or macOS**: a program made on your own Mac isn't questioned.

    git clone https://github.com/mridlen/EasyKeys.git
    cd EasyKeys
    ./install.sh

Builds EasyKeys, adds it to your app menu with an `easykeys` command (Linux) or to the *Applications* folder in your home folder (macOS), puts the
VST3 plugin where DAWs look, and downloads the recordings of real instruments (230 MB). Run it again after changing or pulling code. `--program-only` leaves out
the plugin; `--remove` uninstalls both. No administrator's password is needed. It needs [CMake](https://cmake.org/download) and, on a Mac, Apple's command line tools
(`xcode-select --install`); on Linux what is under [Build](#build).

## In a DAW

EasyKeys is also a VST3 instrument, with the same sounds, songs and screen as the program. Your DAW sends
it MIDI and takes its sound; the program's own sound card, keyboard and latency settings are the DAW's
there. It shares the program's saved sounds, songs and list of plugins, and keeps the song you were
playing, with your MIDI-learned controls, in the DAW's project. A stereo input can be switched on in the
DAW for microphones and the vocoder. Plugins played inside it run in `easykeys-worker`, which comes in
the bundle. It follows the DAW's tempo, beats in a bar and transport: arpeggiators and the click play on
its beat, start with its Play and go back with it when it loops. *Follow the DAW* in the tempo box turns
that off, for EasyKeys' own tempo; the choice is kept in the project.
If its window is too small and your DAW has no way to enlarge it, *Settings* has sizes from 0.75x to 2x. The project keeps the size,
and new ones start with the size you chose last. A few DAWs only follow when the window is closed and opened again.
Each release has it as `EasyKeys-…-VST3-<system>`: unpack `EasyKeys.vst3` into your VST3 folder
(`~/.vst3` on Linux, `~/Library/Audio/Plug-Ins/VST3` on macOS, `C:\Program Files\Common Files\VST3` on Windows).

## Importing presets

EasyKeys comes with no presets from the real synths; bring your own banks. Each bank gets its own heading in the list
of sounds, and is kept in the library folder under `Imports`, in EasyKeys' own form: the files you imported from are not
needed afterwards. To take a bank away, delete its file there.

| Made for | Plays on | Files |
|---|---|---|
| Casio CZ-101, 1000, 3000, 5000, 1 | Phase Distortion | `.syx`, `.mid` |
| Clavia Nord Lead 2, 2X | Morph Lead | `.syx`, `.mid` |
| Clavia Nord Lead 3 | Morph Lead | `.syx`, `.mid` |
| Clavia Nord Lead 4 | Morph Lead | `.nl4s`, `.nl4sbundle` |
| Clavia Nord Lead 4 performances | up to four parts of Morph Lead | `.nl4p`, `.nl4pbundle` |
| Synth1 | Morph Lead | `.sy1`, or the zips that its banks come in |
| Access Virus A, B, C, TI, TI2, Snow | Hyper Synth | `.syx`, `.mid` |
| Alesis Ion, Micron | Atomic Galaxy | `.syx`, `.mid`: single programs, or a file of many |
| Minimoog Voyager | 3-Osc Analog | `.syx`, `.mid`: a bank of 128 or single presets |
| Native Instruments FM8 | FM Matrix | `.nfm8` |
| Sequential Prophet-5 and Prophet-10 (Rev4) | Vintage Poly | `.syx`, `.mid` |
| Yamaha DX7 | FM Digital | `.syx`, `.mid` |
| OB-Xf | OB Analog | `.fxp` |

A zip with any of these in it works too.

Nord Lead 3 programs bring their knobs, switches (filter type, mono, legato, unison, glide, octave, both LFOs and the
mod envelope) and morphs across. Clavia's manual leaves some spare bits out of its table of the switches, so the
places used are the ones that fit 1280 real programs, as jstefani's go-nordlead3 has them too.

Nord Lead 4 programs (`.nl4s`, alone, in a program bundle, or in zips of those as the downloadable banks come) bring
both oscillators (the wavetable waves as a saw, the narrow pulses narrow), FM and sync, the filter and both envelopes,
the mod envelope and the LFO that does most where ours can follow, mono, legato, glide, unison, octave and bend range.
The mod wheel's morph comes along too, and so does the one by touch in programs that don't use the wheel: some Nord
programs have their filter nearly shut until one of these opens it. (Where a program uses both, the wheel moves and touch
is set as for a key struck well.) What the impulse morph
buttons set becomes the Morph Lead's *Impulse* menu, which a pedal or a button of your keyboard can learn. A program made
for the arpeggiator switches ours on until the next sound, unless you have it on already; its speed is a guess. The
effects come as the nearest of ours: crush, compressor, drive, talk (one peak of a wah), comb (a slow phaser), delay and
reverb. The places are
from daneos's nlconvert notes, checked against real programs; those of the morphs and performances, which the notes don't
have, were worked out from 1044 programs and 493 performances in the downloadable banks. All 1273 sounds in those banks
load; about one in forty can hardly be heard with the wheel down, and a third of those come up with it.

Nord Lead 4 performances (`.nl4p`, alone, in a performance bundle or in zips) become a keysplit: a part for each of the
four slots that sounds, layered, or with the first two to the left and the others to the right where the Nord's keyboard is
split. Loading one replaces the parts you have, as loading a keysplit of your own does.

Ion and Micron programs bring nearly everything: oscillators, both filters, the mix, drive, envelopes, LFOs, sample and
hold, the tracking generator (as a curve of nine points) and the twelve routes. The second slider is pressure here.
Their two effects come as the nearest of ours: phasers, flangers (as a chorus), chorus, delays and reverbs, but not the
vocoder. They do not bring the arpeggiator or what an external input did, and the filters are ours, in the style of theirs.

Voyager presets bring their oscillators (with sync, FM and the waveform knob), both filters, both envelopes, glide,
release and which key wins. The mod wheel's bus moves pitch and the filter, as the 3-Osc Analog's wheel does; the
pedal's bus becomes its second bus, which is always on. Moog's document doesn't give the order of the buses' sources and
destinations; the order used is the best fit to real banks, and may be wrong for some. A Voyager sings from its filter alone at full
resonance; for the few presets made that way *Loud ring* is switched on, which lets the 3-Osc Analog's filter do so too.

FM8 presets bring operators A to F: their ratios (with the patch's transpose), levels, the matrix and what is heard,
and each operator's envelope folded into attack, decay, sustain and release. X and Z have no place of their own here,
so what goes through them goes straight on, and Z's filter becomes the FM Matrix filter. They also bring each
operator's switch (F's too), touch and offset in Hz (an operator with no ratio plays at that fixed pitch), the speed of
both LFOs and how much they change the operators and the pitch, and the pitch envelope, played by the mod envelope.
These are best guesses checked against real presets: FM8's 32 waves are named nowhere we could read, so its sine
stays a sine and the others become the richer sine, and its LFO speeds, from 0 to 100, are taken as 0.05 to 30 Hz.
An operator's place, its key scaling and how bent its envelope is come across, and its effects take the place of the
part's own, as when you load a sound you saved yourself (a limiter at the end stays): both overdrives, both EQs (the peak
that does most), phaser, flanger, tremolo, delays and reverb, each by the nearest of ours. Its noise (X) is the FM Matrix's noise, heard and changing
operators as it did there. The cabinet, talk wah,
the envelopes' tempo and stages, morphing and the arpeggiator are left out. FM8 sounds imported by earlier versions keep
what was read then; import the file again to get the rest.

Virus TI sounds bring their oscillators, filters, envelopes, LFOs, EQ and effects, and nearly everything that their matrix moves: also how
much an LFO or another slot does, which becomes a route that the second source brings in. Their distortions come as the nearest of ours, with the
rectifier, the bit and rate reducers and the filters as themselves. The arpeggiator comes along with its order, speed, length, swing and octaves,
and the rhythm where the sound has one of its own. One of the TI's 63 ready-made patterns is only a number in a sound, so it is
played evenly. Hold stays off. Its hundred wavetables are the nearest of our twelve, and its frequency shifter and the filter bank's other settings are left out. Banks imported by
earlier versions gain all this by themselves.

The instruments after the Minimoog, the TB-303, the SH-101, the CS-80 and the ARP 2600 have none to import, since
the originals had no memories that could be sent to a computer.

## General MIDI sounds

EasyKeys plays the instruments of any SoundFont (`.sf2` or `.sf3`), such as the General MIDI sets with their 128 instruments and drum kits. None comes with it.
Choose one with *Import Presets... > A SoundFont* in the menu of the sounds list, or in the SoundFont Player, or put it in the
`SoundFonts` folder next to `My recordings`. Its instruments then are in the list of sounds, by family: *Pianos*, *Basses*, *Drum kits* and so on, each
under the file's name. The file stays where it is. Right-click one of its headings to take it out of the list; a file in the `SoundFonts` folder goes to the Trash then.

Free sets to look for are FluidR3 GM, MuseScore General and GeneralUser GS; read the licence that comes with the file.

## Control from other programs

A script, or an assistant such as Claude Code, can do in EasyKeys what you can: choose sounds and instruments, turn
any knob, add and remove effects, load and save presets and sounds, add parts and layouts, and open and save songs.
It is off until you switch it on, in **Settings > Let other programs on this computer control EasyKeys** (only in the
program, not the plugin). Then EasyKeys listens on this computer only, and answers only requests that carry its key:
a long random one, new each time it starts, in `control.json` beside its settings (`~/.config/EasyKeys` on Linux),
a file only you can read. Switching it off deletes the file.

`tools/easykeys-control` sends one request and prints the answer:

    tools/easykeys-control help
    tools/easykeys-control status
    tools/easykeys-control play-sound name="Low Drone"
    tools/easykeys-control set module=instrument param=cutoff value=800
    tools/easykeys-control set module=song param=tempo value=128
    tools/easykeys-control add-effect type=delay
    tools/easykeys-control add-effect type=pedalboard position=1
    tools/easykeys-control add-effect part=mix type=compressor
    tools/easykeys-control add-effect type=parameq
    tools/easykeys-control add-band hz=250 gain=-3 width=1
    tools/easykeys-control add-effect type=delayadv
    tools/easykeys-control put-inside place=1 type=harmonizer
    tools/easykeys-control pedal-types
    tools/easykeys-control add-pedal type=green
    tools/easykeys-control set module=pedalboard.1 param=drive normalised=0.7
    tools/easykeys-control scene scene=2 name=Solo
    tools/easykeys-control load-pattern name=House
    tools/easykeys-control play on=true
    tools/easykeys-control add-part where=linked

`part=mix` is the whole song, for the commands about effects. Changes are made as if you had made them, so the song shows that it has changed until it is saved. Saving over a
sound, preset or song of the same name needs `replace=true`, and leaving a song with changes needs `discard=true`.
The protocol is one line of JSON each way, `{"key": "...", "do": "status"}`, over a TCP connection to the port in
`control.json`.

## Recordings

The recordings (about 230 MB) are not in this repository but in its
[samples release](https://github.com/mridlen/EasyKeys/releases/tag/samples-1). **Download instruments...** below
the list of sounds gets them while you go on playing, and *Downloaded instruments...* in the menu above it
shows and removes them. This uses `curl`, which comes with Windows, macOS and nearly every Linux.
`install.sh` downloads them too, and so does

    tools/get-samples.sh

They go to `~/.local/share/EasyKeys/samples` on Linux, `~/Library/Application Support/EasyKeys/samples` on macOS
and `%APPDATA%\EasyKeys\samples` on Windows. A `samples` folder next to the program works as well.
`resources/sample-packs.txt` lists the packs and their checksums.
A pack is a folder of FLAC files and a `bank.xml`; `tools/make-samples.py`, which prepared these
from the originals, shows the format.

## Build

Needs CMake 3.24+, a C++20 compiler and, on Linux, the ALSA, JACK, FreeType, Fontconfig and
X11 development packages. Other dependencies are downloaded at pinned versions.

    cmake --preset linux          # also for macOS; on Windows: --preset windows
    cmake --build --preset linux
    ~/.cache/easykeys/build/EasyKeys_artefacts/Release/EasyKeys
    ~/.cache/easykeys/build/EasyKeysPlugin_artefacts/Release/VST3/EasyKeys.vst3   # the plugin

`-DEASYKEYS_PLUGIN=OFF` leaves the plugin out.

The build tree is kept outside this folder so that Dropbox doesn't sync it.

Tests render audio offline and play every factory sound:

    ~/.cache/easykeys/build/easykeys_tests_artefacts/Release/easykeys_tests
    .../easykeys_tests --resume                  # goes on where a run stopped or failed, if nothing was built since
    .../easykeys_tests --jobs=2                  # two sections at a time
    .../easykeys_tests --section="hyper synth"   # those with that in their name; --list-sections names them all
    .../easykeys_tests --snapshot=some/folder    # PNG of every panel
    .../easykeys_tests --screenshots=docs/screenshots   # the pictures at the top of this file, made anew
    .../easykeys_tests --vst3=path/to/EasyKeys.vst3   # loads the plugin as a DAW does

They are in sections, by subject in `tests/Test*.cpp`, and each runs in a process of its own: one that crashes or runs out of
memory doesn't take the others with it. `ctest` has every section as a test, and the plugin's, so `ctest -R` and
`ctest --rerun-failed` work too. A new one is an `EK_TEST ("name")` in any of those files.

Every push is built and tested on Linux, macOS and Windows by GitHub Actions. When all three pass on `main`, the programs are published as a
[release](https://github.com/mridlen/EasyKeys/releases/latest) with what changed since the one before, unless only documents did. Each release is numbered one
higher than the last, `1.0.1`, `1.0.2` and so on, by itself (`tools/next-version.sh`). The first two numbers are `EASYKEYS_SERIES` in `CMakeLists.txt`. `EASYKEYS_STAGE`
there is empty; while it is `rc`, they are previews such as `1.1.0-rc.1`. A release whose number has a heading in `CHANGELOG.md` shows what is under it on its page.

Songs from every release must open in all later ones: `tests/saved` has files from them. When something is added that an older EasyKeys would lose, raise the
number in `src/core/SavedFormat.h`, as it says there.

## Layout

| Folder | Contents |
|---|---|
| `src/core` | `Param`, `Module` (base of every built-in), `Chain` (instrument + effects), `Part` and `Keysplit`, `AudioInput`, `Song` |
| `src/instruments`, `src/effects` | the built-ins |
| `src/library` | factory and user sounds, songs and set lists |
| `src/plugins` | finding external plugins, and running them in another process |
| `src/app` | audio/MIDI devices, `main`, and the worker that runs plugins for the VST3 |
| `src/plugin` | EasyKeys as a VST3: the processor, and a window that borrows the program's screen |
| `src/ui` | theme, controls, and `ModulePanel`, which draws any module |
| `third_party/obxf` | forked synth engine; see its `UPSTREAM.md` |
| `third_party/msfa` | forked FM engine, likewise |

**Adding a built-in:** subclass `Module`, `add()` its parameters, process audio, and return a
description of its panel from `panel()`. Modules never draw themselves, which is what keeps
them consistent.

## Licence

AGPL-3.0 (see `LICENSE`), which JUCE's open-source licence requires.

EasyKeys includes instruments, recordings, sounds and software by other people. `CREDITS.md` names them
all with their licences; the same list is in the program, under *Credits*. **Anything added to EasyKeys
must be added there too.**
