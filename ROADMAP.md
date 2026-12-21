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

### FM8 import: what PR #20 left out
PR #20 brought FM8 imports nearer the ballpark (operator switches, touch, Hz offsets, both LFOs, the pitch envelope).
Still left out: operator pan, key scaling, envelope curves and loops, Z's filter, and FM8's effects (an imported
sound could bring EasyKeys effects with it). FM8's waves are best guesses (the sine stays a sine, the others become
the richer sine); confirm their place in the file and map them more closely, if presets made for the purpose turn up.
Same rules: FM Matrix's own sounds and saved songs must sound the same.

### Nord Lead 4: 31 quiet bells and performances
From PR #20's import: 31 dark bell programs come out very quiet; check whether that is the import or the sound.
Performances (`.nl4pbundle`, four slots with splits and layers) could come in later as layered parts.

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
