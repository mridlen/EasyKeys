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

### Nord Lead 4 presets in the Morph Lead
Load Nord Lead 4 programs into the Morph Lead, where the Nord Lead 2 and 3 imports already go. In the ballpark, as
for FM8: the same kind of sound, not an exact copy. Same rules as the other imports: the Morph Lead may grow (new
settings at the end with neutral defaults, choice lists only appended), its own sounds and saved songs unchanged,
and the nearest fit, said in the README, where it can't match.
What the user downloaded (`~/Downloads/Nord_Lead_4_Sound_Banks.zip`, 2026-12-20): the factory banks (v1.2 revA) and
artist banks (ASL, JD73, Federico Solazzo, Kristofer Ulfves, Palle Dahlstedt, Richard Devine, Ulf "Vinyl" Stenberg,
Åke Danielson, Freemasons, Nick Jarl). Zips inside zips; in them, `.nl4sbundle` program bundles and `.nl4pbundle`
performance bundles, each itself a zip. 976 programs in all, each a `.nl4s` file of exactly 343 bytes named after
the sound (`Program/Bank 1/Bell          AD.nl4s`), starting `CBIN` ... `nl4s`: Nord Sound Manager's format, the
same family as the Nord Lead 3's. Performances (four slots, each a program, with splits and layers) could come
later, as layered parts.
Still to find: where each setting sits in the 343 bytes. Nord doesn't publish it, and no reader like go-nordlead3
is known for the Lead 4; search for one first, then work it out from the banks (programs whose names say what they
are, such as "4 Osc Sync", and the Nord Lead 4 manual's list of settings). Import from the bundles and zips as they
come, without unpacking by hand. Check the banks' terms before any file goes into the repo as test data; the
tests can build their own.

### A safe sound randomizer for every instrument
Asked for 2026-12-21: a button on each instrument (built-in synths first, plugins never) that makes a new sound by
changing only the settings that can't spoil it, so whatever comes out is playable. None exists today, and `Param`
says nothing about which settings are safe, so each instrument says it, once, with the settings themselves.
- **Changed:** what shapes the sound: waves and their mix, filter type, cutoff and resonance within a musical
  range, envelope times, modulation amounts within limits, detune, FM amounts and ratios from the usual steps.
- **Left alone:** volume, tuning and transpose, voices, one note or chords, glide, bend range, the arpeggiator,
  routing that can silence a sound (an operator heard by nothing, a mixer at zero), and the effects.
- **Kept playable:** each new sound is played once out of sight and tried again if it is silent, too loud, or
  not finite, as the preset imports are checked. Resonance and feedback are kept under where they scream.
- **Two ways:** a new sound from scratch, or *Vary*, which nudges the current sound a little (an amount to choose),
  for finding a neighbour of a sound one likes.
- **Undo**, and a way to keep a result among the sounds. It changes nothing until asked, and nothing saved.
- Same rules as ever: adding the safe list adds no settings, so saved sounds and songs are unchanged.
Tests: for each instrument, many random sounds are all finite, heard, and not too loud, and every setting marked
safe really is (none of them, at any value, makes a sound silent or runaway). An open question for the user: which
instruments matter most, and whether the effects should get one too.

### A limiter, on by default, last in every chain
Asked for 2026-12-21, to keep unwanted volume spikes down (a resonant sweep, a hard key, a loud imported preset).
Today the only guard is the safety limiter on the whole output (`AudioHost`, a ceiling of 0.97 with no look-ahead):
it stops clipping, but lets through any spike under full scale, and when one part spikes it turns every part down
with it. The Compressor effect can do the job, but is off unless added.
- **A Limiter effect**, its own entry among the effects: ceiling (default a little under full scale, say -1 dB),
  release, and a small look-ahead (about 1 ms) so a fast spike is caught, not clipped; a gain-reduction meter. Stereo
  linked, so the sound doesn't move side to side.
- **On by default, and last:** every new part's chain starts with it at the end, and effects added later go before
  it, so it always sees the finished sound. It can still be switched off or removed.
- **Saved songs:** decide with the user whether songs saved before it get one when loaded (it could change how they
  sound) or only new parts and new songs do. The VST3 plugin's chains follow the same rule.
- **Cost:** look-ahead adds that much latency, which a live player may feel; keep it to about 1 ms, or offer zero.
  Measure its memory and CPU like the other effects (`--memory`, the "% of one core" figures).
- The output's safety limiter stays, as the last line.
Tests: a burst far over the ceiling comes out under it on every part, quiet playing passes through unchanged (no
pumping), the limiter is last in a new chain and stays last as effects are added, and old songs load as decided.

### A performance monitor behind the CPU figure
Asked for 2026-12-21: click the CPU figure in the top bar ("x ms  y%") for a bigger monitor that shows how many
processes EasyKeys has started and what each processor core is doing, light enough not to change what it measures.
Today that figure is JUCE's audio load (the share of each block's time spent making it), not the computer's CPU, and
EasyKeys shows nothing else. What it runs: the audio thread, its helpers (`Crew`, one thread per core), threads for
MIDI clock, the backing track, recording, the control API, importing and plugin lists, and a process of its own for
each plugin (`--plugin-worker`) and each plugin scan (`--plugin-scan`).
- **The panel:** a window or panel over the main view, closed with the same click or Escape.
  - **Per core:** use of each core, as bars with a short history, and which cores the audio helpers are on.
  - **Audio:** the load figure as now, its peak, the block size and latency, and dropouts (blocks that came late),
    counted since the panel opened, as these are what a player hears.
  - **Processes and threads:** EasyKeys and its plugin workers, each with CPU and memory, and how many have been
    started since launch (a count that keeps rising would show a leak); the number of threads.
  - **Per part, if cheap:** how much of the audio time each part's instrument and effects take.
- **Light:** sampled a few times a second on the message thread, never the audio thread (it already keeps the
  numbers needed; per-part timing only while the panel is open). Read what the system already counts (`/proc` on
  Linux, the Mach and Windows equivalents), no polling tools started. Nothing is measured while it is closed.
  Measure its own cost with it open and closed, and show that too.
- **All three systems:** Linux, macOS and Windows, each read its own way, behind one small interface; where a
  number isn't available, say so rather than guess. In the VST3 plugin, the DAW shows its own, so only the app.
Tests: the readings are sane (cores between 0 and 100%, the counts of processes match the plugins loaded, a plugin
worker that is closed is no longer counted), and the panel open costs little (compare the "% of one core" figures).

### A new layer starts as a copy of the sound it's layered on
Asked for 2026-12-21. Today "Layer on the same keys" (the + menu over the part tabs, `MainView::addPart`) loads the
library's first "Strings" sound, so the player has to find their sound again to layer it, e.g. to detune or
octave-double it. Wanted: the new layer starts as a copy of the selected part's sound, its instrument with all its
settings as they are now (not as last saved), and its whole effects chain: the same effects, in the same
order, with the same settings and each switched on or off as it is. The browser is right there to change it. It gets its
own copy, not a link: changing one layer leaves the other alone. "Divide its keys evenly" already copies the selected
sound (`Keysplit::divide`), so reuse that.
- Only layers change; "Split, new sound on the left/right" still start from a Basses or Leads sound.
- The control API's `add-part {where: layer}` does the same. A part that is a plugin is copied with its state, in
  its own worker process like any plugin part.
Tests: a new layer has the same instrument, settings and effects (order, settings, on/off) as the part it came from, on the same keys;
changing one leaves the other as it was; and a split still starts from its usual category.

### Rearrange and delete sounds from the sound bar
Asked for 2026-12-21. The bar of sound tabs with the add button (`PartTabs`) only selects a sound when one is
clicked; dragging scrolls the row. Deleting a sound is only on the keysplit page and in the mixer.
- **Drag to rearrange:** press on a tab and drag it sideways to move it among the others; the other tabs make room
  as it passes, and it drops where it is let go. Dragging must still scroll the bar when there are more tabs than
  fit (e.g. a tab picked up after a short hold, or after moving it a little sideways, with the bar scrolling by itself
  near its ends), and it must work by touch. The new order is saved with the layout, with undo as usual.
  The order also sets the order in the mixer. Decided 2026-12-21: a sound keeps its colour when moved, so it stays
  recognisable on the keysplit page. Today the colour comes from the order (`Keysplit::colourOf`), so it has to be
  kept with the part instead (saved with it), and songs saved before keep the colours they show now.
- **Right-click menu** (long-press on touch) on a tab, with **Delete**, the same as deleting it from the keysplit page:
  the last sound can't be deleted, and the next one is selected if the deleted one was. The same menu could later
  hold other things for one sound (rename, duplicate, add a layer).
- Linked ranges of one sound (one part shown as several tabs) move and delete as the keysplit page already treats them.
- The control API gets a way to move a part, as it has `remove-part`.
Tests: moving a part changes the order and nothing else (sounds, ranges, settings and every part's colour stay), a saved and reloaded song
keeps the new order, delete from the menu removes the right part and never the last one, and the bar still scrolls by
dragging.

### Drag to rearrange layouts
Asked for 2026-12-21, alongside the sound bar's dragging above, and to work the same way (press and drag a tab
sideways, the others make room, touch too, the bar still scrolls when it doesn't all fit). The layout tabs in the
top bar (`LayoutBar`) can be moved today only one step at a time, with Move left / Move right in their right-click
menu; dragging uses the same `Song::moveLayout`, so the menu, the control API's `move-layout` and undo stay as they are.
A layout's number comes from its place ("1 Layout 1"), so a moved layout's number changes with it: check that
whatever picks a layout by number (footswitch, MIDI, set lists, the control API) still reaches the one the player
means, or say clearly in the app that it follows the new order. Share the dragging code with the sound bar.
Tests: dragging a layout to a new place gives the same order as Move left/right would, its parts and sounds go with
it, the playing layout stays the playing one, and the order is kept when the song is saved and loaded.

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
