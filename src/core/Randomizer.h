#pragma once

#include "Module.h"

namespace ek
{

/** New sounds for the built-in synths, changing only the settings that shape the sound and can't spoil it:
    volume, tuning, pitch, voices, glide, bend, what the wheel and pressure do, the synths' own effects and
    anything that could silence a sound are left alone, and resonance, cutoff, attack, release, drive and noise are
    kept within what sounds well. Every new sound is played out of sight first, on a copy, and tried again if it
    is silent, too loud or no number. */
namespace randomizer
{
    enum class How { fresh, little, lot };

    /** Whether there are sounds to make for it: the built-in synths, not organs, samplers, plugins or effects. */
    bool canChange (const Module&);

    /** Whether this setting of that instrument may change, and between which normalised values. */
    bool isSafe (const Module&, const Param&, float& lowest, float& highest);

    struct Result
    {
        std::vector<std::pair<Param*, float>> values; // normalised, for the module that was given
        int tries = 0;
        bool found = false;
    };

    /** Works out a new sound for the module (whose settings it starts from), on a copy, without changing the
        module. Message thread. */
    Result make (const Module&, How, juce::Random&, int mostTries = 12);

    /** How a sound plays out of sight: a chord held, then let go. */
    struct Heard { float rms = 0.0f, peak = 0.0f; bool finite = true; };
    Heard listen (Module&, double sampleRate = 48000.0);
}

} // namespace ek
