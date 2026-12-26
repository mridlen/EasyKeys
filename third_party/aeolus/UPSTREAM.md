# Aeolus pipe organ engine (EasyKeys fork)

- Upstream: https://github.com/Archie3d/aeolus_plugin (Arthur Benilov), after Aeolus by Fons Adriaensen
- Commit: `1d18ce8eb64974b2744e0a3adde87fc3590ef3ed`
- Licence: GPL-3.0-or-later (see `LICENSE` and every source header)
- Stops (`resources/stops/*.ae0`): Fons Adriaensen's "stops" set, GPL-2.0-or-later
- Stops (`resources/stops/custom/*.json`) and `resources/default_organ.json`: Arthur Benilov, as the code

Only the engine (`Source/aeolus`) is taken. Upstream's editor, plugin wrapper and fonts are replaced by
`src/instruments/PipeOrganModule.cpp`. The impulse responses are left out, as their licences vary; EasyKeys'
own reverb takes their place.

`tools/aeolus_vendor.py` makes this folder again from a download of upstream, with these changes:
- `JuceHeader.h`: new, stands in for a Projucer project's; the stops are embedded as `AeolusData`.
- `aeolus/engine.cpp`: no settings file, no impulse responses, no MTS polling timer; the stops are made
  once, under a lock, however many organs get ready to play.
- `aeolus/engine.h`: the lock, and MTS from `third_party/mts-esp`.
- `aeolus/globals.cpp`: no organ configuration is read from the user's folders.
- `aeolus/simd.cpp`: plain C++ on every system.
- `aeolus/voice.cpp`, `aeolus/dsp/chiff.cpp`: each voice's delay and chiff resonator hold 4096 samples rather
  than a second, which is all a pipe uses. An organ takes 17 MB rather than 173.
- `aeolus/voice.*`, `aeolus/dsp/delay.h`, `aeolus/dsp/spatial.h`: room for a pipe's place is made beforehand, not while it is played.
