# Measuring pianos for the Modelled Piano

These scripts made `src/instruments/PianoTable.h`: how loud each partial of a piano is, and how fast it dies, at first and
later. They need Python with numpy, and ffmpeg. `PIANO` in the environment names the piano (none for the first grand).

1. `decode.py <folder>` and `decode2.py <folder> <name>` read the recordings (the Sampler's Grand Piano; VCSL's
   *Steinway B* and *Knight*, one strong layer of each).
2. `allref.py 14` finds the partials of every recorded key and fits two decays to each.
3. `table.py start <PianoTable.h>` writes a table with no corrections. Then, a few times over: play every key with the
   model (key number, velocity 105, soundboard, noises, sympathy, growl and width at 0, lid at 1) into
   `<folder>/<key>_105.f32` (48 kHz, stereo, 32-bit floats), and `table.py step <folder> <PianoTable.h>`. It prints how
   far the model still is from the recording.

The program that plays the model into files was a throwaway and isn't here; any that calls `PianoModule` will do.
The others compare: `cmp.py` octave bands over time, `vel.py` and `soft.py` soft against strong, `knock.py` and
`board.py` the wood, `stereo.py` left against right, `odd.py` partials that stand out by mistake.
