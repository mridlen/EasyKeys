#pragma once

#include "../core/Module.h"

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
