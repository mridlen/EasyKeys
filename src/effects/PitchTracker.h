#pragma once

#include "EffectTools.h"

namespace ek
{

/** Hears which note one string is playing, for a tuner. The audio thread only writes down what it hears, a few thousand
    numbers a second; the screen works out the pitch when it draws. From a five-string bass's low B up to about 1100 Hz. */
class PitchTracker
{
public:
    void prepare (double sampleRate)
    {
        every = juce::jmax (1, (int) std::round (sampleRate / 12000.0));
        rate.store (sampleRate / every);
        for (auto& f : low) { f.z = 0.0f; f.setCutoff (1500.0f, sampleRate); }
        count = 0;
        for (auto& k : kept) k.store (0.0f, std::memory_order_relaxed);
    }

    void write (const float* l, const float* r, int n) noexcept
    {
        auto at = place.load (std::memory_order_relaxed);
        for (int i = 0; i < n; ++i)
        {
            const auto x = low[2].low (low[1].low (low[0].low (0.5f * (l[i] + r[i]))));
            if (++count < every) continue;
            count = 0;
            kept[(size_t) (at++ & mask)].store (x, std::memory_order_relaxed);
        }
        place.store (at, std::memory_order_release);
    }

    struct Heard { float hz = 0.0f; float loud = 0.0f; };

    /** 0 Hz if it is quiet or no single note. Not for the audio thread. */
    Heard hear() const
    {
        constexpr int size = 2048, longest = 440, window = size - longest;
        std::array<float, (size_t) size> x;
        const auto end = place.load (std::memory_order_acquire);
        auto mean = 0.0f;
        for (int i = 0; i < size; ++i) mean += x[(size_t) i] = kept[(size_t) ((end - (juce::uint32) size + (juce::uint32) i) & mask)].load (std::memory_order_relaxed);
        mean /= (float) size;
        auto energy = 0.0f;
        for (auto& v : x) { v -= mean; energy += v * v; }
        Heard h;
        h.loud = std::sqrt (energy / (float) size);
        if (h.loud < 0.0008f) return h;

        // How alike the sound is to itself a while later: 1 after a whole turn of the wave (McLeod and Wyvill's measure)
        std::array<float, (size_t) longest + 2> like {};
        const auto alike = [&] (int lag)
        {
            auto both = 0.0f, size2 = 1.0e-12f;
            for (int i = 0; i < window; ++i) { const auto a = x[(size_t) i], b = x[(size_t) (i + lag)]; both += a * b; size2 += a * a + b * b; }
            return 2.0f * both / size2;
        };
        const auto sr = (float) rate.load();
        const auto shortest = juce::jmax (2, (int) (sr / 1200.0f));
        for (int lag = 1; lag < longest; ++lag) like[(size_t) lag] = alike (lag);

        const auto isTop = [&] (int k) { return like[(size_t) k] > like[(size_t) k - 1] && like[(size_t) k] >= like[(size_t) k + 1]; };
        auto best = 0.0f;
        auto from = 1;
        while (from < longest && like[(size_t) from] > 0.0f) ++from; // out of the first hill, where it is only itself
        from = juce::jmax (from, shortest);
        for (int k = from; k < longest - 1; ++k) if (isTop (k)) best = juce::jmax (best, like[(size_t) k]);
        if (best < 0.8f) return h;
        auto lag = 0;
        for (int k = from; k < longest - 1 && lag == 0; ++k) if (isTop (k) && like[(size_t) k] > 0.93f * best) lag = k;
        if (lag == 0) return h;

        const auto between = [&] (int k)
        {
            const auto a = like[(size_t) k - 1], b = like[(size_t) k], c = like[(size_t) k + 1], d = a - 2.0f * b + c;
            return (float) k + (d < 0.0f ? juce::jlimit (-0.5f, 0.5f, 0.5f * (a - c) / d) : 0.0f);
        };
        auto period = between (lag);
        // Several turns together tell it more closely than one
        for (int turns = 2; (int) (period * (float) turns) + 3 < longest; ++turns)
        {
            const auto near = juce::roundToInt (period * (float) turns);
            auto top = near;
            for (int k = near - 2; k <= near + 2; ++k) if (like[(size_t) k] > like[(size_t) top]) top = k;
            if (like[(size_t) top] < 0.85f * best || ! isTop (top)) break;
            period = between (top) / (float) turns;
        }
        h.hz = sr / period;
        return h;
    }

    /** The nearest key, and how far off in cents. */
    static std::pair<int, float> nearest (float hz, float a4 = 440.0f)
    {
        const auto key = 69.0f + 12.0f * std::log2 (hz / a4);
        const auto k = juce::roundToInt (key);
        return { k, 100.0f * (key - (float) k) };
    }

private:
    static constexpr juce::uint32 mask = 4095;
    std::array<std::atomic<float>, mask + 1> kept {};
    std::atomic<juce::uint32> place { 0 };
    std::atomic<double> rate { 12000.0 };
    tools::OnePole low[3];
    int every = 4, count = 0;
};

} // namespace ek
