#pragma once

#include "EffectTools.h"

// The filters that the EQs and the advanced delay are made of

namespace ek::tools
{

/** What a filter of the second order does to a sound. Computed in double precision and in the way that Andrew Simper published
    (*Solving the continuous SVF equations using trapezoidal integration*), which stays exact down to narrow bands at 20 Hz and
    may be changed at any moment. What goes in, and the two signals inside it, are added up in some measure. */
struct Shape
{
    enum Kind { lowShelf, highShelf, band, lowPass, highPass, bandPass, notch, allPass, numKinds };
    static constexpr const char* names[numKinds] { "Low shelf", "High shelf", "Band", "Low pass", "High pass", "Band pass", "Notch", "All-pass" };
    static bool hasGain (Kind k) { return k == lowShelf || k == highShelf || k == band; }

    double g = 1.0, k = 1.0;             // where it is, and how much it is damped
    double m0 = 1.0, m1 = 0.0, m2 = 0.0; // the measures

    bool isFlat() const noexcept { return m0 == 1.0 && m1 == 0.0 && m2 == 0.0; }
    Shape flat() const noexcept  { return { g, k }; }

    static Shape of (Kind kind, double hz, double damping, double db, double sr)
    {
        const auto A = std::pow (10.0, db / 40.0);
        Shape s { std::tan (juce::MathConstants<double>::pi * juce::jlimit (1.0e-5, 0.49, hz / sr)), damping };
        switch (kind)
        {
            case lowShelf:  s.g /= std::sqrt (A); s.m1 = s.k * (A - 1.0); s.m2 = A * A - 1.0; break;
            case highShelf: s.g *= std::sqrt (A); s.m0 = A * A; s.m1 = s.k * (1.0 - A) * A; s.m2 = 1.0 - A * A; break;
            case band:      s.k /= A; s.m1 = s.k * (A * A - 1.0); break;
            case lowPass:   s.m0 = 0.0; s.m2 = 1.0; break;
            case highPass:  s.m1 = -s.k; s.m2 = -1.0; break;
            case bandPass:  s.m0 = 0.0; s.m1 = s.k; break;
            case notch:     s.m1 = -s.k; break;
            case allPass:   s.m1 = -2.0 * s.k; break;
            case numKinds:  break;
        }
        return s;
    }

    /** The damping for a width in octaves. Near the top of what the sample rate can hold a band would come out narrower than asked. */
    static double dampingFor (Kind kind, double octaves, double hz, double sr)
    {
        const auto half = 0.5 * std::log (2.0) * octaves;
        const auto w = juce::MathConstants<double>::twoPi * juce::jlimit (1.0e-5, 0.49, hz / sr);
        const auto isBand = kind == band || kind == bandPass || kind == notch;
        return 2.0 * std::sinh (isBand ? juce::jmin (3.0, half * w / std::sin (w)) : half);
    }

    std::complex<double> at (double hz, double sr) const
    {
        const std::complex<double> s (0.0, std::tan (juce::MathConstants<double>::pi * juce::jlimit (1.0e-6, 0.4999, hz / sr)) / g);
        return m0 + (m1 * s + m2) / (s * s + k * s + 1.0);
    }
};

/** One such filter, for up to two channels. It glides to whatever it is told to be, of any kind, and costs nothing while it does nothing. */
class Section
{
public:
    void prepare (double sampleRate) { rate = sampleRate; clear(); }
    void clear() { for (auto& c : z) c[0] = c[1] = 0.0; }
    void jumpTo (const Shape& s) { now = to = s; moving = false; }
    void aim (const Shape& s)
    {
        // Nobody hears where one is that does nothing, so it can start from the right place
        if (now.isFlat()) { now.g = s.g; now.k = s.k; if (s.isFlat()) { to = s; moving = false; return; } }
        to = s;
        moving = true;
    }
    void fadeOut() { if (! to.isFlat()) aim (to.flat()); }
    bool sleeps() const noexcept { return ! moving && now.isFlat(); }

    void run (float* const* x, int channels, int n)
    {
        if (sleeps()) return;
        for (int from = 0; from < n; from += step)
        {
            const auto m = juce::jmin (step, n - from);
            auto d0 = 0.0, d1 = 0.0, d2 = 0.0;
            const auto was = now;
            if (moving)
            {
                const auto a = 1.0 - std::exp (-(double) m / (0.012 * rate));
                const auto close = [] (double p, double q) { return std::abs (p - q) < 1.0e-5 * (std::abs (q) + 1.0e-3); };
                now.g *= std::pow (to.g / now.g, a);
                now.k *= std::pow (to.k / now.k, a);
                now.m0 += (to.m0 - now.m0) * a; now.m1 += (to.m1 - now.m1) * a; now.m2 += (to.m2 - now.m2) * a;
                if (close (now.g, to.g) && close (now.k, to.k) && close (now.m0, to.m0) && close (now.m1, to.m1) && close (now.m2, to.m2)) { now = to; moving = false; }
                d0 = (now.m0 - was.m0) / m; d1 = (now.m1 - was.m1) / m; d2 = (now.m2 - was.m2) / m;
            }
            const auto a1 = 1.0 / (1.0 + now.g * (now.g + now.k)), a2 = now.g * a1, a3 = now.g * a2;
            for (int c = 0; c < channels; ++c)
            {
                auto p = z[c][0], q = z[c][1], m0 = was.m0, m1 = was.m1, m2 = was.m2;
                auto* y = x[c] + from;
                for (int i = 0; i < m; ++i)
                {
                    const double in = y[i], v3 = in - q, v1 = a1 * p + a2 * v3, v2 = q + a2 * p + a3 * v3;
                    p = 2.0 * v1 - p;
                    q = 2.0 * v2 - q;
                    m0 += d0; m1 += d1; m2 += d2;
                    y[i] = (float) (m0 * in + m1 * v1 + m2 * v2);
                }
                z[c][0] = std::abs (p) < 1.0e-18 ? 0.0 : p;
                z[c][1] = std::abs (q) < 1.0e-18 ? 0.0 : q;
            }
        }
        if (sleeps()) clear();
    }

private:
    static constexpr int step = 16;
    Shape now, to;
    bool moving = false;
    double rate = 48000.0, z[2][2] {};
};

} // namespace ek::tools
