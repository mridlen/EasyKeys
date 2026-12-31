#pragma once

#include "../core/Module.h"
#include <complex>

// What EasyKeys' own effects are made from

namespace ek::tools
{

inline constexpr float twoPi = juce::MathConstants<float>::twoPi;

struct Smooth : juce::SmoothedValue<float>
{
    void prepare (double sr, float start, double seconds = 0.03)
    {
        reset (sr, seconds);
        setCurrentAndTargetValue (start);
    }
};

/** Equal-power balance of dry and wet. */
struct MixGains
{
    float dry, wet;
    explicit MixGains (float mix)
        : dry (std::cos (mix * juce::MathConstants<float>::halfPi)),
          wet (std::sin (mix * juce::MathConstants<float>::halfPi)) {}
};

/** Lengths that an effect can follow the song's tempo by, the first being off. */
inline juce::StringArray noteNames() { return { "Off", "2 bars", "1 bar", "1/2", "1/4 dotted", "1/4", "1/4 triplet", "1/8 dotted", "1/8", "1/8 triplet", "1/16" }; }
inline double noteBeats (int choice)
{
    static constexpr double beats[] { 0.0, 8.0, 4.0, 2.0, 1.5, 1.0, 2.0 / 3.0, 0.75, 0.5, 1.0 / 3.0, 0.25 };
    return beats[(size_t) juce::jlimit (0, 10, choice)];
}

/** A turn that goes at its own speed or by the song's tempo. In a song it is pulled gently into its place in the bar. */
struct Turn
{
    float at = 0.0f;
    void go (const Module::Clock& clock, double beats, float hz, double sr, int samples)
    {
        const auto tempo = juce::jmax (1.0, clock.tempo.load (std::memory_order_relaxed)), beat = clock.beat.load (std::memory_order_relaxed);
        at += (float) ((beats > 0.0 ? tempo / 60.0 / beats : (double) hz) / sr * samples);
        if (beats > 0.0 && beat >= 0.0)
        {
            auto off = (float) std::fmod (beat / beats, 1.0) - at;
            off -= std::round (off);
            at += off * juce::jmin (1.0f, 0.002f * (float) samples);
        }
        at -= std::floor (at);
    }
};

/** Delay line read at fractional positions. */
class Line
{
public:
    void prepare (int maxSamples)
    {
        buffer.assign ((size_t) juce::nextPowerOfTwo (maxSamples + 4), 0.0f);
        mask = (int) buffer.size() - 1;
        pos = 0;
    }
    void clear()                { std::fill (buffer.begin(), buffer.end(), 0.0f); }
    void write (float x)        { pos = (pos + 1) & mask; buffer[(size_t) pos] = x; }
    float at (int delay) const  { return buffer[(size_t) ((pos - delay) & mask)]; }
    float at (float delay) const
    {
        const auto i = (int) delay;
        const auto f = delay - (float) i;
        return at (i) + f * (at (i + 1) - at (i));
    }
    /** The same through four points, which keeps the highs while it moves. From one sample on. */
    float smoothAt (float delay) const
    {
        const auto i = (int) delay;
        const auto f = delay - (float) i;
        const auto a = at (i - 1), b = at (i), c = at (i + 1), d = at (i + 2);
        return b + 0.5f * f * (c - a + f * (2.0f * a - 5.0f * b + 4.0f * c - d + f * (3.0f * (b - c) + d - a)));
    }

private:
    std::vector<float> buffer;
    int mask = 0, pos = 0;
};

struct OnePole
{
    float z = 0.0f, a = 1.0f;
    void setCutoff (float hz, double sr) { a = 1.0f - std::exp (-twoPi * juce::jmin (hz, (float) sr * 0.49f) / (float) sr); }
    float low (float x)  { return z += a * (x - z); }
    float high (float x) { return x - low (x); }
};

/** Biquad with the formulas from Robert Bristow-Johnson's Audio EQ Cookbook. */
struct Biquad
{
    enum Type { lowShelf, peak, highShelf, lowPass, highPass };
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    float z1[2] {}, z2[2] {};

    void set (Type type, float hz, float q, float db, double sr)
    {
        if (db == 0.0f && type != lowPass && type != highPass)
        {
            // Nothing at all, rather than a sum that comes to nothing: rounding leaves something of it, more on some computers
            b0 = 1; b1 = b2 = a1 = a2 = 0;
            return;
        }
        const auto A = std::pow (10.0f, db / 40.0f);
        const auto w = twoPi * juce::jmin (hz, (float) sr * 0.45f) / (float) sr;
        const auto c = std::cos (w), alpha = std::sin (w) / (2.0f * q), k = 2.0f * std::sqrt (A) * alpha;
        float a0;
        if (type == peak)
        {
            a0 = 1 + alpha / A;
            b0 = 1 + alpha * A; b1 = -2 * c; b2 = 1 - alpha * A;
            a1 = -2 * c; a2 = 1 - alpha / A;
        }
        else if (type == lowPass || type == highPass)
        {
            const auto s = type == lowPass ? 1.0f : -1.0f; // the gain is left out
            a0 = 1 + alpha;
            b1 = s * (1 - s * c); b0 = b2 = 0.5f * (1 - s * c);
            a1 = -2 * c; a2 = 1 - alpha;
        }
        else
        {
            const auto s = type == lowShelf ? 1.0f : -1.0f;
            a0 = (A + 1) + s * (A - 1) * c + k;
            b0 = A * ((A + 1) - s * (A - 1) * c + k);
            b1 = s * 2 * A * ((A - 1) - s * (A + 1) * c);
            b2 = A * ((A + 1) - s * (A - 1) * c - k);
            a1 = -s * 2 * ((A - 1) + s * (A + 1) * c);
            a2 = (A + 1) + s * (A - 1) * c - k;
        }
        b0 /= a0; b1 /= a0; b2 /= a0; a1 /= a0; a2 /= a0;
    }

    void clear() { for (int c = 0; c < 2; ++c) z1[c] = z2[c] = 0.0f; }

    float tick (int ch, float x)
    {
        const auto y = b0 * x + z1[ch];
        z1[ch] = b1 * x - a1 * y + z2[ch];
        z2[ch] = b2 * x - a2 * y;
        return y;
    }

    float magnitude (float hz, double sr) const
    {
        const auto z = std::polar (1.0f, -twoPi * hz / (float) sr);
        return std::abs ((b0 + b1 * z + b2 * z * z) / (1.0f + a1 * z + a2 * z * z));
    }
};

inline Graph curveGraph (std::function<float (float)> fn, juce::StringArray watched,
                  juce::String dragX = {}, juce::String dragY = {}, bool bipolar = false)
{
    Graph g;
    g.type = Graph::Type::curve;
    g.curve = std::move (fn);
    g.watched = std::move (watched);
    g.dragX = std::move (dragX);
    g.dragY = std::move (dragY);
    g.bipolar = bipolar;
    return g;
}

} // namespace ek::tools
