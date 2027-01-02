# Change log

What each release of EasyKeys brings, newest first. The [releases page](https://github.com/mridlen/EasyKeys/releases) also lists the pull requests in each one.

<!-- A release whose number has a heading here shows what is under it on its page. Keep every paragraph and point on one line: GitHub breaks the lines there where they are broken here. -->

## 1.0.6

- **EQ (31-Band)**, a new effect: a slider for each third of an octave. Draw across them to set many at once. What they show is what you hear, also when neighbours are pushed up together.
- **EQ (Parametric)**, a new effect: up to 64 bands of eight kinds, set by dragging points on the graph, with the mouse wheel for the bandwidth. It shows notes beside frequencies, the phase, and a full view for fine work.
- **Delay (Advanced)**, a new effect in the style of Fuzzpilz's UnwieldyDelay for Jeskola Buzz: three lines that feed each other, forwards, backwards or back and forth, with filters, a limit, inertia, and up to three other effects inside the repeats.
- Effects of a kind are now next to each other in the menu: the Granular Delay is **Delay (Granular)**, and the Convolution and Shimmer Reverb are **Reverb (Convolution)** and **Reverb (Shimmer)**. They sound the same, and songs with them open as before.
- Songs that use one of the three new effects need 1.0.6.

## 1.0.5

- **General MIDI sounds**: choose a SoundFont (`.sf2` or `.sf3`) with *Import Presets...*, and every instrument in it is in the list of sounds, by family, to search, split and layer like any other. EasyKeys comes with none; the manual names some free ones.
- **Linux: an AppImage**, the whole program in one file, next to the `.tar.gz`. It uses the plugins on your system like the others do.
- **Virus TI sounds come across closer**: nearly everything that their matrix moves, LFOs that only go up, the rectifier and the bit, rate and filter distortions, and the arpeggiator, with its rhythm where the sound has one of its own. Banks you imported before gain this by themselves, so TI sounds can sound different from before. Songs keep what was saved in them.
- **Hyper Synth**: six more routes; each route can be brought in by a second source (the wheel brings in the vibrato, say); and routes to the envelopes' times and amounts, the LFOs' speeds, the sub, ring modulation, drive and effects. Its drive can also rectify, take away bits or lower the rate.
- **Arpeggiator**: with *My rhythm*, going up, down and so on plays to the rhythm of your pattern.
- Songs that use the new parts of the Hyper Synth or *My rhythm* need 1.0.5.
- The SoundFont Player's own small instruments play again when you choose one after a SoundFont.
- The manual starts with pictures of the program.

## 1.0.3

- **Filter**, a new effect: one filter to rule them all. Over a hundred models, two at a time: all seventeen of FSM's Philthy for Jeskola Buzz, classic circuits, clean filters from 6 to 48 dB per octave, several peaks or notches at once, voices, combs, phasers, things that ring, and some that are broken on purpose. An LFO, an envelope that the notes start, how hard you play and the keys can move them. Songs that use it need 1.0.3.

## 1.0.2

- **Modelled Strings**: the bow no longer hits like a drum at the start of each note. Its scrape is now a roughness in the string's own tone, as strong as on recordings or a little less, for each player at their own time and place. *Bite* goes all the way down, and also makes notes start sooner; *Noise* turns down the scrape as well as the bow's hiss, and the hiss now follows each stroke of *Short bows* and *Tremolo*. Songs with it will sound different from before.

## 1.0.1

Seven new instruments, a better Modelled Piano and Modelled Strings, and a size for the plugin's window. Songs from 1.0.0 open as they are; one that uses what is new here needs 1.0.1

- **Five more chiptune synths**: the Pocket Console, 16-Bit Computer, Early Console, Small Waves and Sound Card, with some fifty sounds each. The 8-Bit Console has a new page with what cartridges and the disk drive added to it, and fifteen sounds that use it.
- **SoundFont Player**: opens your `.sf2` and `.sf3` files.
- **Tracker Sampler**: one recording of yours over the whole keyboard, with a loop, slices, and the roughness of old machines if you want it. It finds the recording's note by itself.
- **Modelled Piano**: from about C4 up, notes swell as a struck string does, and no longer sound plucked like a harp's. The hammer's thump is heard.
- **Modelled Strings**: the bow scrapes and catches the string, most of all on cello and double bass, which sounded like brass. Vibrato is narrower and less regular, soft notes take longer to begin, notes waver as a player's do, and a solo player is heard in a small room instead of in mono. Songs with these two will sound different from before.
- **The VST3's window can be made larger or smaller**, from 0.75x to 2x, under *Settings*, for DAWs that have no way to resize it.
- An instrument that was left silent for many hours no longer starts to use the processor as if it were playing.

## 1.0.0

The first full release of EasyKeys: a keyboard performance instrument for Linux, Windows and macOS, in the spirit of MainStage. Split and layer sounds over your keyboards, add effects, arrange it all in songs and set lists, and play. It is free software, and runs as a program or as a VST3 instrument in a DAW.

The [manual](https://github.com/mridlen/EasyKeys#readme) has the details of everything here.

### Instruments and sounds

- **43 instruments of its own**, with more than 3,200 ready-made sounds:
  - **Analog-style synths**: 3-Osc Analog, Bass Line, Duophonic Synth, Mono Synth, Patch Synth, Pin Synth, Binaural Poly, Grand Poly, Hybrid Poly, OB Analog, String Machine and Vintage Poly
  - **Virtual analog synths**: Atomic Galaxy, Block Synth, Hyper Synth, Morph Lead and Supersaw
  - **Digital synths**: FM Digital, FM Matrix, Granular Synth, Phase Distortion, Spectral Synth and Wavetable Synth
  - **Chiptune synths**: 8-Bit Computer, 8-Bit Console and 16-Bit Console
  - **Voices**: the Talking Synth, which says or sings what you type, and a Vocoder
  - **Pianos, organs and keys**: Modelled Piano, Modelled Electric Piano, Electric Clav, Tonewheel Organ and Pipe Organ
  - **Modelled instruments**, worked out as you play instead of recorded: Guitar, Bass, Brass, Woodwinds, Strings and Mallets
  - **Drum machines**: Analog Drums and Punch Drums, each with sixteen kits that bring a beat
  - **Samplers**: recordings of a grand piano, an electric piano, strings and bells (a free download from inside the program), and a Sample Player for recordings of your own
- **Your plugins too**: VST3, LV2 and CLAP instruments and effects. Each runs in a program of its own, so when one crashes, EasyKeys plays on.
- **Preset import** from Nord Lead 2, 2X, 3 and 4, Access Virus A, B, C and TI, Alesis Ion and Micron, Minimoog Voyager, Prophet-5 and Prophet-10 Rev4, Yamaha DX7, Casio CZ, FM8, Synth1 and OB-Xf. DX7 and OB-Xf sounds play on the engine they were made for; the others are translated, so they come close rather than match.
- **Surprise** makes a new sound out of the one you have, a little different or very different. **Presets** saves the settings of any instrument, effect or plugin.

### Effects

- **24 effects**, up to ten on each sound in any order: reverbs, delays, modulation, distortion, compressor, EQ, tape, looper, amplifier and more. The whole song can have effects of its own as well.
- **For guitar and bass**: a pedalboard with 45 pedals, twelve ready-made boards, eight scenes, a tuner, a view to read while standing, and nine amplifiers and cabinets. It also loads Neural Amp Modeler captures and cabinet recordings of your own.

### Playing

- **Keysplits** of up to 64 sounds, split or layered, over several keyboards. One sound can be in more than one place.
- **MIDI learn** connects nearly any control to your keyboard's knobs, sliders, buttons and pedals, differently in each layout if you like.
- **An arpeggiator** on every sound, with patterns you can draw.
- **A sequencer** on every sound, all in step with each other: four patterns each, recording, and thirty ready-made patterns.
- **Tempo**: tap it, type it, or follow a MIDI clock or the DAW.

### Songs and shows

- **Songs** with up to 16 layouts. Held notes keep their sound when you change from one to another.
- **Set lists** that step through a whole gig with one pedal, with the next song made ready while you play.
- **Backing tracks**, up to four audio inputs, a mixer, and notes for lyrics and chords in large type.
- **Recording** to 24-bit FLAC, and it can keep the last few minutes for when something good has already happened.
- **Export** a song or a whole set list to one file, for another computer or for safe keeping.

### Getting it

| System | Needs |
|---|---|
| Windows | Windows 10 or later, 64 bits |
| macOS | macOS 11 or later, Apple or Intel processor |
| Linux | 64 bits (x86), glibc 2.38 or later, such as Ubuntu 24.04 or Debian 13 |

The files with `VST3` in their name are for DAWs; the others are the program. On Linux and macOS you can also build it yourself with `install.sh`.

### Good to know

- EasyKeys isn't signed with paid certificates, so Windows and macOS ask about it the first time. [How to open it](https://github.com/mridlen/EasyKeys#install).
- The VST3 hasn't been tried by hand in a DAW on a Mac yet. If you try it, please [say how it went](https://github.com/mridlen/EasyKeys/issues).
- The Talking Synth speaks English only.

### If you used the 0.1.0 builds

- Releases are now numbered 1.0.1, 1.0.2 and so on, and the version is beside *EasyKeys* at the top left.
- Your songs and sounds open as before. From now on, a file saved by a newer EasyKeys that an older one can't fully read is refused with a reason and left as it is, instead of losing what the older one doesn't know.
- The Mac programs are for Intel processors as well as Apple's.
