#pragma once

#include "../core/Module.h"

namespace ek
{

/** What makes a vocoder: a voice and another sound go through the same row of narrow filters, and how loud
    the voice is in each sets how loud the other is there. The Vocoder and the vocoder effect share it. */
template <int maxBands>
struct VocoderBands
{
    static constexpr float lowest = 120.0f, highest = 7600.0f; // where words are
    using Bands = std::array<float, maxBands>;

    /** Two band-pass filters in a row for every band. */
    struct Filters
    {
        Bands a1 {}, a2 {}, a3 {}, peak {};

        void tune (int band, float f, float q, float sampleRate)
        {
            const auto b = (size_t) band;
            const auto g = std::tan (juce::MathConstants<float>::pi * juce::jlimit (30.0f, sampleRate * 0.45f, f) / sampleRate);
            const auto k = 1.0f / q;
            a1[b] = 1.0f / (1.0f + g * (g + k));
            a2[b] = g * a1[b];
            a3[b] = g * a2[b];
            peak[b] = k; // brings the middle of the band to a gain of one
        }
    };
    struct Memory
    {
        Bands s1 {}, s2 {}, s3 {}, s4 {};

        void run (const Filters& f, float in, Bands& out, int n)
        {
            for (size_t b = 0; b < (size_t) n; ++b)
            {
                const auto v3 = in - s2[b];
                const auto v1 = f.a1[b] * s1[b] + f.a2[b] * v3, v2 = s2[b] + f.a2[b] * s1[b] + f.a3[b] * v3;
                s1[b] = 2.0f * v1 - s1[b];
                s2[b] = 2.0f * v2 - s2[b];

                const auto w3 = v1 * f.peak[b] - s4[b];
                const auto w1 = f.a1[b] * s3[b] + f.a2[b] * w3, w2 = s4[b] + f.a2[b] * s3[b] + f.a3[b] * w3;
                s3[b] = 2.0f * w1 - s3[b];
                s4[b] = 2.0f * w2 - s4[b];
                out[b] = w1 * f.peak[b];
            }
        }
    };

    /** Another number of bands means other filters, which start from silence. */
    void set (int n, float sampleRate)
    {
        count = n;
        rate = sampleRate;
        const auto step = std::pow (highest / lowest, 1.0f / (float) (n - 1));
        quality = 0.75f * std::sqrt (step) / (step - 1.0f); // so that neighbours just meet
        for (int b = 0; b < n; ++b)
        {
            const auto f = hz[(size_t) b] = lowest * std::pow (step, (float) b);
            hearing.tune (b, f, quality, rate);
            rise[(size_t) b] = 1.0f - std::exp (-1.0f / (juce::jmax (0.0015f, 0.5f / f) * rate)); // deep bands need longer, or they buzz
        }
        clear();
        tune();
    }

    /** Moves the bands of the sound that sings, by `shift` semitones, and sets how bright it is. */
    void tune()
    {
        const auto moved = std::pow (2.0f, shift / 12.0f);
        for (int b = 0; b < count; ++b)
        {
            const auto i = (size_t) b;
            speaking.tune (b, hz[i] * moved, quality, rate);
            // Both a voice and a synth get weaker towards the top, and multiplied they would do so
            // twice. Every other band is turned over because neighbours are out of step where they meet.
            gain[i] = (b % 2 == 0 ? 1.0f : -1.0f) * 9.0f * std::pow (hz[i] / 700.0f, 0.1f + 0.9f * tilt);
        }
    }

    void clear()
    {
        ear = mouthL = mouthR = {};
        follow.fill (0.0f);
        level.fill (0.0f);
    }

    /** One sample of the voice. `fall` and `settle` are how fast the bands let go. */
    void listen (float in, float fall, float settle)
    {
        Bands heardIn;
        ear.run (hearing, in, heardIn, count);
        for (size_t b = 0; b < (size_t) count; ++b)
        {
            const auto x = std::abs (heardIn[b]);
            follow[b] += (x - follow[b]) * (x > follow[b] ? rise[b] : fall);
            level[b] += (follow[b] - level[b]) * settle;
        }
    }

    static float settling (float smoothMs, float sampleRate) { return 1.0f - std::exp (-1.0f / (juce::jlimit (0.002f, 0.03f, smoothMs * 0.00025f) * sampleRate)); }
    static float falling (float smoothMs, float sampleRate)  { return 1.0f - std::exp (-1.0f / (smoothMs * 0.001f * sampleRate)); }

    float shown (size_t b) const { return level[b] * std::sqrt (hz[b] / lowest); }

    int count = 16;
    float rate = 48000.0f, quality = 1.0f, shift = 0.0f, tilt = 0.5f;
    Bands hz {}, gain {}, rise {}, follow {}, level {};
    Filters hearing, speaking;
    Memory ear, mouthL, mouthR;
};

/** How loud the voice is in each band, as bars. */
void drawVocoderBands (juce::Graphics&, juce::Rectangle<float>, const std::atomic<float>* shown, int count, juce::Colour);

/** What a vocoder says about the voice it listens to. `heard` is how many inputs there are, times two, plus
    one if they are live, or -1 before any sound. */
juce::String vocoderStatus (int heard, int voice, const juce::String& voiceName);
Module::Remedy vocoderRemedy (int heard, int voice);

} // namespace ek
