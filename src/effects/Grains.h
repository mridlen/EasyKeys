#pragma once

#include "EffectTools.h"

namespace ek::tools
{

/** Another pitch at the same speed, for both sides at once. It reads a delay line faster or slower than it is
    written, and when it would run out jumps to where the wave looks the same, fading over: so notes stay whole. */
class PitchShifter
{
public:
    void prepare (double sampleRate)
    {
        rate = (float) sampleRate;
        window = (int) (0.030f * rate);
        fade = (int) (0.009f * rate);
        look = (int) (0.010f * rate);
        for (auto& l : lines) l.prepare (3 * window + look + 16);
        clear();
    }
    void clear()
    {
        for (auto& l : lines) l.clear();
        delay = older = (float) (window / 2 + fade);
        left = 0;
    }

    /** Before get(): what is played now. */
    void write (float l, float r) { lines[0].write (l); lines[1].write (r); }

    std::pair<float, float> get (float ratio)
    {
        const auto step = 1.0f - ratio;
        delay += step;
        older += step;
        const auto least = 2.0f + (float) fade * juce::jmax (0.0f, ratio - 1.0f), most = (float) (2 * window);
        if (left == 0 && (delay < least + 2.0f || delay > most)) jump (delay < least + 2.0f);
        delay = juce::jlimit (1.0f, most + (float) window, delay);
        older = juce::jlimit (1.0f, most + (float) window, older);
        if (left > 0)
        {
            const auto g = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * (float) left-- / (float) fade); // of the one that goes
            return { lines[0].smoothAt (delay) * (1.0f - g) + lines[0].smoothAt (older) * g, lines[1].smoothAt (delay) * (1.0f - g) + lines[1].smoothAt (older) * g };
        }
        return { lines[0].smoothAt (delay), lines[1].smoothAt (delay) };
    }

private:
    float both (int d) const { return lines[0].at (d) + lines[1].at (d); }
    void jump (bool back)
    {
        const auto from = (int) delay;
        constexpr int apart = 4;
        const auto lowest = back ? from + window / 2 : juce::jmax (fade + 4, from - 2 * window + window / 4), highest = back ? from + window + window / 2 : from - window / 2;
        auto best = back ? from + window : juce::jmax (fade + 4, from - window);
        auto closest = -1.0e9f;
        const auto score = [&] (int d)
        {
            auto same = 0.0f, size = 1.0e-9f;
            for (int i = 0; i < look; i += apart) { const auto a = both (from + i), b = both (d + i); same += a * b; size += b * b; }
            return same / std::sqrt (size);
        };
        for (int d = lowest; d <= highest; d += apart) if (const auto s = score (d); s > closest) { closest = s; best = d; }
        const auto near = best;
        for (int d = near - apart + 1; d < near + apart; ++d) if (const auto s = score (d); s > closest) { closest = s; best = d; }
        older = delay;
        delay = (float) best + (delay - (float) from);
        left = fade;
    }

    Line lines[2];
    float rate = 48000.0f, delay = 100.0f, older = 100.0f;
    int window = 1440, fade = 432, look = 480, left = 0;
};

} // namespace ek::tools
