#pragma once

#include <array>
#include <cmath>
#include <numeric>
#include <juce_core/juce_core.h>

namespace ek
{

/** For instruments that are made at twice the sound card's rate: takes two samples and gives one, without what would fold back.
    A windowed sinc of 31 steps, the same for all of them. */
struct HalfBand
{
    static constexpr int taps = 31;
    using History = std::array<float, 64>; // of one channel

    static std::array<float, taps> makeKernel()
    {
        std::array<float, taps> kernel {};
        for (int i = 0; i < taps; ++i)
        {
            const auto x = (float) (i - taps / 2), pi = juce::MathConstants<float>::pi;
            const auto sinc = x == 0.0f ? 0.5f : std::sin (0.5f * pi * x) / (pi * x);
            const auto w = 2.0f * pi * (float) (i + 1) / (float) (taps + 1);
            kernel[(size_t) i] = sinc * (0.42f - 0.5f * std::cos (w) + 0.08f * std::cos (2.0f * w));
        }
        const auto sum = std::accumulate (kernel.begin(), kernel.end(), 0.0f);
        for (auto& k : kernel) k /= sum;
        return kernel;
    }

    /** `at` is where the second of the two goes, and goes up by 2 each time. */
    static float next (History& history, int at, float first, float second) noexcept
    {
        history[(size_t) ((at - 1) & 63)] = first;
        history[(size_t) at] = second;
        auto sum = 0.0f;
        for (int t = 0; t < taps; ++t) sum += kernel[(size_t) t] * history[(size_t) ((at - t) & 63)];
        return sum;
    }

private:
    static const std::array<float, taps> kernel;
};
inline const std::array<float, HalfBand::taps> HalfBand::kernel = HalfBand::makeKernel();

} // namespace ek
