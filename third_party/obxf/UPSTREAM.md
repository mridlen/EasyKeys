# OB-Xf engine (EasyKeys fork)

- Upstream: https://github.com/surge-synthesizer/OB-Xf
- Commit: `6c1d73f7d7334c9a5cd4d5c7a0c733b1a5ace094` (2026-12-10)
- Licence: GPL-3.0-or-later (see `LICENSE`)
- Factory patches (`resources/obxf-patches`): CC0 / public domain as marked in each patch file.

OB-Xf was chosen over the original 2DaT/Obxd because Obxd's source headers say
"GPL Version 2" with no "or later", which cannot be combined with AGPLv3 JUCE.

Only the DSP engine and parameter tables are taken. Upstream's GUI, MIDI handler,
state manager and plugin wrapper are replaced by `src/instruments/ObxfModule.cpp`.

## Local changes
- `engine/AudioUtils.h`: no longer includes upstream's `Utils.h`.
- `engine/EngineBindings.h`: new file, extracted from `ParameterCoordinator.h`.
