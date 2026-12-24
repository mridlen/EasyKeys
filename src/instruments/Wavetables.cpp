#include "Wavetables.h"
#include <atomic>
#include <complex>
#include <thread>
#include <juce_dsp/juce_dsp.h>

namespace ek
{

using Spectrum = std::vector<std::complex<float>>; // from the fundamental, which is at 1
static constexpr float pi = juce::MathConstants<float>::pi, twoPi = juce::MathConstants<float>::twoPi;
static constexpr int order = 12, points = 1 << order; // for waves that are drawn rather than added up

Mouth vowelAt (float v) noexcept
{
    static constexpr float mouths[5][3] { { 310, 850, 2250 }, { 480, 900, 2400 }, { 760, 1180, 2550 }, { 560, 1800, 2600 }, { 290, 2300, 3100 } };
    static constexpr float strengths[5][3] { { 1, 0.35f, 0.05f }, { 1, 0.6f, 0.08f }, { 1, 0.9f, 0.3f }, { 1, 1.1f, 0.7f }, { 0.9f, 1.5f, 1.1f } };
    v = juce::jlimit (0.0f, 4.0f, v);
    const auto i = juce::jmin (3, (int) v);
    const auto t = v - (float) i;
    Mouth m;
    for (size_t k = 0; k < 3; ++k)
    {
        m.hz[k] = mouths[i][k] * std::pow (mouths[i + 1][k] / mouths[i][k], t);
        m.strength[k] = strengths[i][k] + t * (strengths[i + 1][k] - strengths[i][k]);
    }
    return m;
}

//==============================================================================
namespace
{
float mix (float a, float b, float t)     { return a + t * (b - a); }
float ease (float t)                      { return 0.5f - 0.5f * std::cos (pi * juce::jlimit (0.0f, 1.0f, t)); }

/** A buzz through the resonances of a mouth, as if sung at this pitch. */
void mouth (Spectrum& s, float vowel, float pitch, float width, float tilt, float dry)
{
    const auto [f, strength] = vowelAt (vowel);
    for (int n = 1; n <= Wavetable::mostHarmonics; ++n)
    {
        const auto hz = (float) n * pitch;
        std::complex<float> sum (dry, 0.0f);
        for (size_t k = 0; k < 3; ++k)
        {
            const auto w = width * (80.0f + 0.04f * f[k]);
            const std::complex<float> below (f[k] * f[k] - hz * hz, hz * w);
            sum += strength[k] * std::complex<float> (0.0f, hz * w) / below * (k == 1 ? -1.0f : 1.0f);
        }
        s[(size_t) n] = sum * std::pow ((float) n, -tilt) * std::complex<float> (0.0f, -1.0f);
    }
}

/** Bursts of a tone, which may lie between two harmonics. One for each cycle, as from the throat. */
float burst (float phase, float harmonic, float width)
{
    const auto low = std::floor (harmonic);
    const auto t = harmonic - low, p = phase - 0.5f;
    const auto window = std::exp (-p * p * width);
    return window * mix (std::cos (twoPi * low * p), std::cos (twoPi * (low + 1.0f) * p), t);
}

struct Recipe
{
    const char* name;
    std::function<void (float, Spectrum&)> harmonics; // one or the other
    std::function<float (float, float)> wave;         // position in the row, phase
};

const std::vector<Recipe>& recipes()
{
    static const std::vector<Recipe> all {
        { "Basic Shapes", [] (float m, Spectrum& s)
        {
            // Sine, triangle, saw, square and narrow pulse
            const auto at = m * 4.0f;
            const auto i = juce::jmin (3, (int) at);
            const auto t = at - (float) i;
            const auto shape = [] (int which, int n) -> float
            {
                const auto x = (float) n, odd = n % 2 == 1 ? 1.0f : 0.0f;
                switch (which)
                {
                    case 0:  return n == 1 ? 1.0f : 0.0f;
                    case 1:  return odd * 0.81f * (n % 4 == 1 ? 1.0f : -1.0f) / (x * x);
                    case 2:  return 0.64f / x;
                    case 3:  return odd * 1.0f / x;
                    default: return 0.9f * std::sin (pi * 0.12f * x) / x;
                }
            };
            for (int n = 1; n <= Wavetable::mostHarmonics; ++n) s[(size_t) n] = { 0.0f, -mix (shape (i, n), shape (i + 1, n), t) };
        }, {} },
        { "Talker", [] (float m, Spectrum& s) { mouth (s, 4.0f * m, 55.0f, 0.8f, 0.35f, 0.04f); }, {} },
        { "Yoi", {}, [] (float m, float p)
        {
            // Two bursts that close in on each other and part again, over a driven low tone
            const auto open = std::sin (pi * m), rise = ease (m);
            const auto a = mix (4.0f, 14.0f, open), b = mix (43.0f, 22.0f, open) - 10.0f * rise * (1.0f - open);
            return std::tanh (1.6f * (burst (p, a, 14.0f + 30.0f * open) + 0.75f * burst (p, b, 40.0f) + 0.5f * std::sin (twoPi * p)));
        } },
        { "FM Growl", {}, [] (float m, float p)
        {
            const auto depth = 0.4f + 6.5f * ease (m);
            const auto inner = std::sin (twoPi * p + 0.35f * depth * std::sin (twoPi * 2.0f * p));
            return std::sin (twoPi * p + depth * inner + 0.5f * m * std::sin (twoPi * 5.0f * p));
        } },
        { "FM Talk", {}, [] (float m, float p)
        {
            // The carrier sits where a mouth would put it, and the modulator is the voice
            const auto [v, strength] = vowelAt (4.0f * (0.5f - 0.5f * std::cos (pi * 2.0f * m) * (1.0f - 0.35f * m)));
            const auto tone = [&] (float hz, float depth)
            {
                const auto h = hz / 55.0f, low = std::floor (h), t = h - low;
                const auto push = depth * std::sin (twoPi * p);
                return mix (std::cos (twoPi * low * p + push), std::cos (twoPi * (low + 1.0f) * p + push), t);
            };
            return strength[0] * tone (v[0], 2.2f) + strength[1] * tone (v[1], 2.8f) + 0.6f * strength[2] * tone (v[2], 3.5f) + 0.35f * std::sin (twoPi * p);
        } },
        { "Throat", {}, [] (float m, float p)
        {
            const auto x = std::sin (twoPi * p) + 0.6f * std::sin (twoPi * 2.0f * p + 1.0f);
            const auto folded = std::sin ((1.0f + 7.0f * m) * x);
            return folded + 0.9f * burst (p, mix (6.0f, 30.0f, m * m), 60.0f);
        } },
        { "Machine", {}, [] (float m, float p)
        {
            const auto steps = std::exp2 (mix (5.0f, 1.2f, m));
            const auto x = std::sin (twoPi * p + 2.5f * m * std::sin (twoPi * 3.0f * p) + 1.2f * m * std::sin (twoPi * 7.0f * p));
            return mix (x, std::round (x * steps) / steps, 0.85f);
        } },
        { "Sync Sweep", {}, [] (float m, float p)
        {
            const auto q = p * (1.0f + 7.0f * m);
            return (2.0f * (q - std::floor (q)) - 1.0f) * (1.0f - std::pow (p, 6.0f));
        } },
        { "Choir", [] (float m, Spectrum& s)
        {
            mouth (s, 0.3f + 2.2f * m, 220.0f, 1.8f, 0.9f, 0.12f);
            for (int n = 1; n <= Wavetable::mostHarmonics; ++n) s[(size_t) n] *= std::polar (1.0f, 2.4f * (float) (n * n % 17)); // softer without a sharp peak
        }, {} },
        { "Glass", [] (float m, Spectrum& s)
        {
            static constexpr int bells[] { 1, 3, 7, 12, 19, 27, 37, 48 };
            for (int k = 0; k < 8; ++k)
            {
                const auto when = m * 8.5f - (float) k;
                s[(size_t) bells[k]] = std::polar (ease (when + 1.0f) * (k == 0 ? 1.0f : 0.75f * std::pow (0.8f, (float) k)) * (1.0f - 0.5f * ease ((when - 2.0f) / 4.0f)), 1.3f * (float) k);
            }
            s[1] = 1.0f;
        }, {} },
        { "Comb Organ", [] (float m, Spectrum& s)
        {
            for (int n = 1; n <= 200; ++n)
            {
                const auto comb = 0.5f + 0.5f * std::cos (twoPi * (float) (n - 1) * mix (0.02f, 0.5f, m));
                s[(size_t) n] = std::polar (std::pow (comb, 1.5f) * std::pow ((float) n, -0.85f), 0.7f * (float) (n * n % 11));
            }
        }, {} },
        { "Swarm", [] (float m, Spectrum& s)
        {
            juce::Random r (77);
            for (int n = 1; n <= 300; ++n)
            {
                const auto turn = r.nextFloat() * twoPi, speed = 1.0f + (float) r.nextInt (4), start = r.nextFloat();
                const auto loud = 0.5f + 0.5f * std::sin (twoPi * (speed * m + start));
                s[(size_t) n] = std::polar (loud * loud * loud * std::pow ((float) n, -0.6f), turn);
            }
        }, {} },
    };
    return all;
}

Wavetable make (const Recipe& recipe, int frames = Wavetable::frames)
{
    Wavetable t;
    t.name = recipe.name;
    for (int l = 0; l < Wavetable::levels; ++l) t.data[(size_t) l].assign ((size_t) (frames * (Wavetable::size (l) + 3)), 0.0f);

    std::vector<std::unique_ptr<juce::dsp::FFT>> back;
    for (int l = 0; l < Wavetable::levels; ++l) back.push_back (std::make_unique<juce::dsp::FFT> (juce::roundToInt (std::log2 ((double) Wavetable::size (l)))));
    juce::dsp::FFT forward (order);
    std::vector<float> work ((size_t) points * 2);

    for (int f = 0; f < frames; ++f)
    {
        const auto m = (float) f / (float) (frames - 1);
        Spectrum s ((size_t) Wavetable::mostHarmonics + 1);
        if (recipe.harmonics) recipe.harmonics (m, s);
        else
        {
            std::fill (work.begin(), work.end(), 0.0f);
            for (int i = 0; i < points; ++i) work[(size_t) i] = recipe.wave (m, (float) i / (float) points);
            forward.performRealOnlyForwardTransform (work.data(), true);
            for (int n = 1; n <= Wavetable::mostHarmonics; ++n) s[(size_t) n] = { work[(size_t) (2 * n)], work[(size_t) (2 * n) + 1] };
        }
        float power = 0.0f;
        for (int n = 1; n <= Wavetable::mostHarmonics; ++n) power += std::norm (s[(size_t) n]);
        const auto gain = 0.33f / std::sqrt (0.5f * power + 1.0e-12f); // all equally loud

        for (int l = 0; l < Wavetable::levels; ++l)
        {
            const auto size = Wavetable::size (l);
            std::fill (work.begin(), work.end(), 0.0f);
            for (int n = 1; n <= Wavetable::harmonics (l); ++n)
            {
                const auto c = s[(size_t) n] * gain * 0.5f * (float) size; // the transform divides by its size
                work[(size_t) (2 * n)] = c.real();             work[(size_t) (2 * n) + 1] = c.imag();
                work[(size_t) (2 * (size - n))] = c.real();    work[(size_t) (2 * (size - n)) + 1] = -c.imag();
            }
            back[(size_t) l]->performRealOnlyInverseTransform (work.data());
            auto* to = t.data[(size_t) l].data() + f * (size + 3);
            for (int i = 0; i < size + 3; ++i) to[i] = work[(size_t) ((i + size - 1) % size)]; // one before and two after, for the curve between points
        }
    }
    return t;
}
}

/** How many samples the note takes to come round, near this place, or 0 where there is no note. */
static double turnOf (const std::vector<float>& samples, double rate, int from, int length)
{
    const auto shortest = juce::jmax (8, (int) (rate / 2000.0)), longest = juce::jmin (length / 2, (int) (rate / 30.0));
    const auto n = juce::jmin (length - longest, 2 * longest);
    const auto alike = [&] (int lag)
    {
        double both = 0, a = 1.0e-9, b = 1.0e-9;
        for (int i = from; i < from + n; ++i) { const auto x = (double) samples[(size_t) i], y = (double) samples[(size_t) (i + lag)]; both += x * y; a += x * x; b += y * y; }
        return both / std::sqrt (a * b);
    };
    if (longest <= shortest + 2) return 0.0;
    std::vector<double> at ((size_t) longest + 1);
    double best = 0.0;
    for (int lag = shortest; lag <= longest; ++lag) best = juce::jmax (best, at[(size_t) lag] = alike (lag));
    auto fallen = false; // from being like itself
    for (int lag = shortest; lag < longest; ++lag)
    {
        const auto y = at[(size_t) lag];
        fallen = fallen || y < 0.5 * best;
        if (! fallen || y < 0.93 * best || y < at[(size_t) lag - 1] || y < at[(size_t) lag + 1]) continue;
        const auto l = at[(size_t) lag - 1], h = at[(size_t) lag + 1], bend = l - 2.0 * y + h;
        return best > 0.3 ? lag + (bend < 0.0 ? 0.5 * (l - h) / bend : 0.0) : 0.0;
    }
    return 0.0;
}

Wavetable wavetableFrom (const std::vector<float>& samples, double rate)
{
    const auto n = (int) samples.size();
    std::array<double, 2> from {}, takes {};
    auto isRow = false;
    if (n <= 4096 && n % 2048 != 0) takes = { (double) n, (double) n };        // one wave
    else if (n % 2048 == 0) { isRow = true; takes = { 2048.0, 2048.0 }; from[1] = (double) n - 2048.0; }
    else
        for (size_t k = 0; k < 2; ++k)
        {
            const auto start = (int) ((k == 0 ? 0.15 : 0.7) * n), length = juce::jmin (n - start, (int) (0.2 * rate));
            const auto turn = turnOf (samples, rate, start, length);
            takes[k] = turn > 0.0 ? turn : juce::jmin (2048.0, 0.5 * length);
            from[k] = start + takes[k]; // the turn before it is needed too
        }
    const auto isPart = ! isRow && ! juce::exactlyEqual (takes[0], (double) n);
    const Recipe recipe { "Your own", {}, [&] (float m, float phase)
    {
        const auto k = m < 0.5f ? size_t { 0 } : size_t { 1 };
        const auto whole = [&] (double at) { return (double) samples[(size_t) juce::jlimit (0, n - 1, (int) at)]; };
        const auto read = [&] (double at) // round and round for a wave, onward for a recording
        {
            const auto f = at - std::floor (at);
            const auto a = std::floor (at), b = a + 1.0;
            return whole (a) + f * (whole (! isPart && b >= from[k] + takes[k] ? from[k] : b) - whole (a));
        };
        const auto at = from[k] + phase * takes[k];
        // A turn of a recording ends a little differently from how it began, so it goes over into the end of the turn before
        return (float) ((isPart ? (1.0 - phase) * read (at) + phase * read (at - takes[k]) : read (at)));
    } };
    return make (recipe, 2);
}

const std::vector<Wavetable>& wavetables()
{
    static const auto all = []
    {
        const auto& list = recipes();
        std::vector<Wavetable> v (list.size());
        std::atomic<size_t> next { 0 };
        const auto work = [&] { for (size_t i; (i = next++) < list.size();) v[i] = make (list[i]); };
        std::vector<std::thread> helpers; // or starting the program would take noticeably longer
        for (int i = 1; i < juce::jlimit (1, 4, (int) std::thread::hardware_concurrency()); ++i) helpers.emplace_back (work);
        work();
        for (auto& h : helpers) h.join();
        return v;
    }();
    return all;
}

const juce::StringArray& wavetableNames()
{
    static const auto all = [] { juce::StringArray n; for (const auto& r : recipes()) n.add (r.name); return n; }();
    return all;
}

} // namespace ek
