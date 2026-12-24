#pragma once

#include <juce_core/juce_core.h>

namespace ek
{

/** A row of single waves to sweep through. Each wave is kept in several versions with fewer and
    fewer harmonics, so that high notes don't whistle. */
class Wavetable
{
public:
    static constexpr int frames = 64, levels = 9, mostHarmonics = 512;

    juce::String name;

    static constexpr int harmonics (int level) noexcept { return mostHarmonics >> level; }
    static constexpr int size (int level) noexcept      { return juce::jmax (64, 4 * harmonics (level)); }

    /** The version that fits, for a wave that moves this far with each sample. */
    static int levelFor (float step) noexcept
    {
        int l = 0;
        while (l < levels - 1 && (float) harmonics (l) * step > 0.4f) ++l;
        return l;
    }

    /** A place between two waves of the row. position: 0 to 1. */
    struct Place { const float* wave; float blend; };
    Place find (int level, float position) const noexcept
    {
        const auto f = position * (float) (frames - 1);
        const auto f0 = juce::jmin ((int) f, frames - 2);
        return { data[(size_t) level].data() + f0 * (size (level) + 3), f - (float) f0 };
    }

    float read (int level, float position, float phase) const noexcept { return read (find (level, position), size (level), phase); }

    /** phase: 0 to 1 through the wave. */
    static float read (Place place, int n, float phase) noexcept
    {
        const auto p = phase * (float) n;
        const auto i = juce::jmin ((int) p, n - 1);
        const auto t = p - (float) i;
        const auto* a = place.wave + i; // begins one before the wave
        const auto* b = a + n + 3;
        float y[4];
        for (int k = 0; k < 4; ++k) y[k] = a[k] + place.blend * (b[k] - a[k]);
        const auto c1 = 0.5f * (y[2] - y[0]), c2 = y[0] - 2.5f * y[1] + 2.0f * y[2] - 0.5f * y[3], c3 = 0.5f * (y[3] - y[0]) + 1.5f * (y[1] - y[2]);
        return ((c3 * t + c2) * t + c1) * t + y[1];
    }

    std::array<std::vector<float>, levels> data;
};

/** All of EasyKeys' own, worked out when first asked for. Message thread. */
const std::vector<Wavetable>& wavetables();
const juce::StringArray& wavetableNames(); // without working them out

/** Two waves from a file of the player's own: a single wave (both the same), the first and the last of a row of waves of
    2048 samples each, as other synths keep them, or else a turn of the note from early and from late in a recording. */
Wavetable wavetableFrom (const std::vector<float>& samples, double sampleRate);

/** The resonances of the mouth from oo by way of oh, ah and eh to ee, for 0 to 4. */
struct Mouth { std::array<float, 3> hz, strength; };
Mouth vowelAt (float) noexcept;

} // namespace ek
