#pragma once

#include "ChipModule.h"
#include "DuoSynthModule.h"

namespace ek::chip
{

/** What is heard of a wave made of steps during one sample: the middle of its stretch of them, so that they don't whistle.
    `at` and `step` are in steps. */
template <typename Height> float stretch (Height height, int count, double& at, double step) noexcept
{
    auto togo = step;
    auto area = 0.0f;
    while (togo > 1.0e-9)
    {
        const auto k = std::floor (at), part = juce::jmin (togo, k + 1.0 - at);
        area += height ((int) k) * (float) part;
        at = part < togo ? k + 1.0 : at + part;
        if (at >= (double) count) at -= (double) count;
        togo -= part;
    }
    return area / (float) step;
}

/** The short waves that such chips were given, 32 steps of them, from -1 to 1 and without an offset. The last isn't here:
    it is the player's own. */
constexpr int waveSteps = 32;
using Wave = std::array<float, waveSteps>;
inline const std::vector<std::pair<const char*, Wave>>& waves()
{
    static const auto all = []
    {
        std::vector<std::pair<const char*, Wave>> v;
        const auto put = [&v] (const char* name, auto f)
        {
            Wave w {};
            for (int i = 0; i < waveSteps; ++i) w[(size_t) i] = f ((float) i / (float) waveSteps, i);
            const auto [low, high] = std::minmax_element (w.begin(), w.end());
            const auto middle = 0.5f * (*low + *high), size = juce::jmax (1.0e-3f, 0.5f * (*high - *low));
            for (auto& x : w) x = (x - middle) / size;
            v.push_back ({ name, w });
        };
        const auto partials = [] (std::initializer_list<float> loud, float turned = 0.0f)
        {
            return [loud = std::vector<float> (loud), turned] (float t, int)
            {
                auto sum = 0.0f;
                for (size_t n = 0; n < loud.size(); ++n) sum += loud[n] * std::sin (juce::MathConstants<float>::twoPi * (float) (n + 1) * t + turned * (float) (n * n));
                return sum;
            };
        };
        put ("Sine", partials ({ 1 }));
        put ("Triangle", [] (float t, int) { return std::abs (t - 0.5f); });
        put ("Saw", [] (float t, int) { return -t; });
        put ("Square", [] (float t, int) { return t < 0.5f ? 1.0f : 0.0f; });
        put ("Quarter pulse", [] (float t, int) { return t < 0.25f ? 1.0f : 0.0f; });
        put ("Thin pulse", [] (float t, int) { return t < 0.125f ? 1.0f : 0.0f; });
        put ("Organ", partials ({ 1, 0.8f, 0, 0.6f, 0, 0, 0, 0.4f }));
        put ("Reed", partials ({ 1, 0.1f, 0.75f, 0.1f, 0.5f, 0.1f, 0.35f }, 0.4f));
        put ("Bell", partials ({ 1, 0, 0, 0.55f, 0, 0, 0.6f, 0, 0, 0, 0.35f }, 0.7f));
        put ("Harp", partials ({ 1, 0.6f, 0.35f, 0.25f, 0.12f, 0.1f }, 0.3f));
        put ("Strings", partials ({ 0.8f, 0.7f, 0.65f, 0.4f, 0.45f, 0.3f, 0.3f, 0.2f, 0.2f }, 1.1f));
        put ("Brass", partials ({ 0.6f, 0.9f, 1, 0.8f, 0.6f, 0.4f, 0.25f, 0.15f }));
        put ("Voice, ah", partials ({ 0.6f, 0.7f, 1, 0.9f, 0.3f, 0.15f, 0.1f, 0.05f, 0.2f }, 0.5f));
        put ("Voice, oo", partials ({ 1, 0.7f, 0.12f, 0.05f, 0, 0.06f }));
        put ("Soft bass", partials ({ 1, 0.45f, 0.18f }, 1.57f));
        put ("Hollow", partials ({ 1, 0, 0.6f, 0, 0, 0, 0.3f }));
        put ("Stairs", [] (float t, int) { return -std::floor (t * 5.0f); });
        put ("Double saw", [] (float t, int) { return -t - 0.8f * (t < 0.5f ? 2.0f * t : 2.0f * t - 1.0f); });
        put ("Teeth", [] (float t, int i) { return (i % 4 < 2 ? 1.0f : 0.0f) * (1.0f - 0.7f * t); });
        put ("Metal", [] (float, int i) { auto h = (juce::uint32) (i * 7 + 3) * 2654435761u; h ^= h >> 15; h *= 2246822519u; h ^= h >> 13; return (float) (h & 1023u); });
        return v;
    }();
    return all;
}
inline juce::StringArray waveNames()
{
    juce::StringArray n;
    for (const auto& w : waves()) n.add (w.first);
    n.add ("My own");
    return n;
}

/** As near as a chip with so many heights gets to it. */
inline float rounded (float x, int heights) noexcept { const auto most = 0.5f * (float) (heights - 1); return std::round ((x + 1.0f) * most) / most - 1.0f; }

/** The feedback registers that chips made noise with, and patterns out of them. */
struct Register
{
    juce::uint32 bits = 1;
    /** `other` is the place of the bit that goes in with the lowest, and `size` how many there are. */
    float next (int other, int size) noexcept
    {
        const auto in = (bits ^ (bits >> other)) & 1u;
        bits = (bits >> 1) | (in << (size - 1));
        return (bits & 1u) != 0 ? 1.0f : -1.0f;
    }
};

/** Noise at a speed of its own, `step` in turns of the register for each sample. */
struct Hiss
{
    Register bits;
    float turn = 0.0f, now = 0.0f;
    float next (float step, int other, int size) noexcept
    {
        turn += step;
        auto got = 0.0f;
        auto count = 0;
        while (turn >= 1.0f) { turn -= 1.0f; got += bits.next (other, size); ++count; }
        if (count > 0) now = got / (float) count;
        return now;
    }
};

inline Cell one (Control c) { Cell cell; cell.controls = { std::move (c) }; return cell; }
inline Cell text (const char* t) { Cell cell; cell.text = t; return cell; }

/** Ornaments and ways of playing by name, for the ready-made sounds. */
namespace names
{
enum { inChords, single, singleJoined, shareChip };
enum { none, halfUp, above, slideUp, flick, below, fifthOctave, mordent, turn, trill, major, minor, majorFall, minorFall, seventh, suspended, octaves, fallingOctaves, mine };
}

} // namespace ek::chip
