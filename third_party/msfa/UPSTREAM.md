# msfa FM engine (EasyKeys fork)

- Upstream: https://github.com/asb2m10/dexed, folder `source/msfa`
- Commit: `c314161a25409519dcb9eb15011273f6f554dde1` (2026-11-25)
- Licence: Apache-2.0 (see `LICENSE` and each file), which AGPLv3 can include.
  The rest of Dexed is GPL-3.0-or-later and isn't used.
- Dexed's `builtin_pgm.zip` is **not** included: its README thanks the authors of the
  programs, but nothing gives a licence for them.
  EasyKeys' FM sounds are its own (`src/instruments/FmSounds.cpp`).

## Local changes
- Every file: wrapped in `namespace msfa`.
- `tuning.h`: replaced by a small equal temperament version; `tuning.cc` left out.
- `env.cc`: `Env::update` carries on from the current stage, so turning a knob doesn't
  restart the notes that are sounding.
- `controllers.h`, `env.cc`: no longer include Dexed's logger.
