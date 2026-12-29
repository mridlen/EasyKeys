#include "Recordings.h"
#include "Samples.h"
#include "Wavetables.h"
#include <map>
#include <mutex>

namespace ek
{
namespace
{
constexpr float rate = 44100.0f, twoPi = juce::MathConstants<float>::twoPi, c4 = 261.6256f;

struct Sketch
{
    std::vector<float> x;
    juce::Random dice;
    explicit Sketch (float seconds, int seed) : x ((size_t) (seconds * rate), 0.0f), dice (seed) {}
    float seconds() const { return (float) x.size() / rate; }

    /** A sine whose loudness and pitch are said for each moment, worked out 64 samples at a time. */
    template <typename Loud, typename Hz> void sine (Loud loud, Hz hz)
    {
        auto phase = dice.nextFloat();
        auto was = loud (0.0f);
        for (size_t i = 0; i < x.size(); i += 64)
        {
            const auto t = (float) (i + 64) / rate, to = loud (t), step = hz (t) / rate;
            for (size_t k = 0; k < 64 && i + k < x.size(); ++k)
            {
                phase += step;
                if (step < 0.45f) x[i + k] += (was + (to - was) * (float) k / 64.0f) * std::sin (twoPi * phase);
            }
            phase -= std::floor (phase);
            was = to;
        }
    }
    /** Noise through a resonance that moves. */
    template <typename Loud, typename Hz> void noise (Loud loud, Hz hz, float narrow)
    {
        float low = 0, band = 0;
        for (size_t i = 0; i < x.size(); ++i)
        {
            const auto t = (float) i / rate;
            const auto f = 2.0f * std::sin (juce::MathConstants<float>::pi * juce::jmin (0.16f, hz (t) / rate));
            const auto high = 2.0f * dice.nextFloat() - 1.0f - low - narrow * band;
            band += f * high; low += f * band;
            x[i] += loud (t) * band;
        }
    }
    /** Something that is struck: partials that die away, from `at` on. */
    void strike (float at, float hz, std::initializer_list<std::array<float, 3>> partials, float loud) // each: ratio, loudness, seconds
    {
        for (const auto& [ratio, size, lasts] : partials)
        {
            const auto w = twoPi * hz * ratio / rate, fall = std::exp (-6.9f / (lasts * rate));
            if (w > 2.8f) continue;
            const auto c = 2.0f * std::cos (w) * fall, d = fall * fall;
            auto a = 0.0f, b = std::sin (w) * loud * size;
            for (auto i = (size_t) (at * rate); i < x.size(); ++i) { const auto y = c * b - d * a; a = b; b = y; x[i] += y; if (std::abs (a) + std::abs (b) < 1.0e-6f) break; }
        }
    }
};
float hump (float t, float middle, float wide) { const auto d = (t - middle) / wide; return std::exp (-d * d); }

using Maker = void (*) (Sketch&);
struct Recipe { const char* name; float seconds; Maker make; };
const Recipe recipes[] {
    { "Glass strings", 6, [] (Sketch& s) // dark at first, bright at the end
        { for (int n = 1; n <= 24; ++n) { const auto k = (float) n; const auto off = s.dice.nextFloat(); s.sine ([k, off, &s] (float t) { return std::pow (k, -2.4f + 1.7f * t / s.seconds()) * (0.7f + 0.3f * std::sin (twoPi * (0.7f * t + off))); }, [k, off] (float t) { return c4 * k * (1.0f + 0.0015f * std::sin (twoPi * (4.6f * t + off))); }); } } },
    { "Choir of vowels", 6, [] (Sketch& s) // from oo through ah to ee
        { for (int voice = 0; voice < 3; ++voice) { const auto off = s.dice.nextFloat(); for (int n = 1; n <= 16; ++n) { const auto k = (float) n; const auto f = c4 * (1.0f + 0.004f * (float) (voice - 1));
              s.sine ([k, f, &s] (float t) { const auto m = vowelAt (4.0f * t / s.seconds()); auto a = 0.02f; for (size_t i = 0; i < 3; ++i) { const auto d = (f * k - m.hz[i]) / (90.0f + 0.06f * m.hz[i]); a += m.strength[i] / (1.0f + d * d); } return 0.3f * a / std::sqrt (k); },
                      [k, f, off] (float t) { return f * k * (1.0f + 0.006f * std::sin (twoPi * (5.1f * t + off))); }); } } } },
    { "Bowed metal", 7, [] (Sketch& s) // partials that are nobody's overtones, each with its own time
        { const float r[] { 1, 1.51f, 2.0f, 2.43f, 2.98f, 3.61f, 4.17f, 5.43f, 6.8f, 8.21f, 9.9f }; for (int i = 0; i < 11; ++i) { const auto k = r[i], mid = 0.6f + 5.8f * s.dice.nextFloat(), off = s.dice.nextFloat(); s.sine ([=] (float t) { return (0.12f + hump (t, mid, 0.9f)) / std::pow (k, 0.7f) * (0.8f + 0.2f * std::sin (twoPi * (3.0f * t + off))); }, [=] (float) { return c4 * k; }); } } },
    { "Plucked strings", 6, [] (Sketch& s) // twelve plucks, each brighter
        { for (int p = 0; p < 12; ++p) { const auto b = (float) p / 11.0f; for (int n = 1; n <= 14; ++n) { const auto k = (float) n; s.strike (0.5f * (float) p, c4, { { k * (1.0f + 0.0002f * k * k), std::abs (std::sin (0.6f * k)) * std::pow (k, -1.9f + 1.1f * b), 1.4f / (1.0f + 0.25f * k) } }, 0.8f); } } } },
    { "Bells", 7, [] (Sketch& s) // C, G, E and the octave
        { const float notes[] { 1, 1.5f, 1.26f, 2, 0.75f, 1.5f, 1 }; for (int i = 0; i < 7; ++i) s.strike ((float) i, c4 * notes[i], { { 1, 1, 3 }, { 2.0f, 0.5f, 2.2f }, { 2.76f, 0.6f, 1.6f }, { 4.07f, 0.4f, 1.1f }, { 5.4f, 0.35f, 0.8f }, { 8.9f, 0.2f, 0.4f } }, 0.5f); } },
    { "Breath", 5, [] (Sketch& s) // air across a bottle
        { s.noise ([] (float t) { return 0.35f + 0.25f * std::sin (twoPi * 0.4f * t); }, [] (float) { return c4; }, 0.03f); s.noise ([] (float t) { return 0.12f + 0.1f * std::sin (twoPi * 0.55f * t + 1.0f); }, [] (float) { return 3.0f * c4; }, 0.05f); s.noise ([] (float) { return 0.03f; }, [] (float t) { return 3500.0f + 1500.0f * std::sin (twoPi * 0.2f * t); }, 1.0f); } },
    { "Rain", 5, [] (Sketch& s)
        { for (int i = 0; i < 900; ++i) s.strike (4.95f * s.dice.nextFloat(), 1200.0f * std::exp2 (2.6f * s.dice.nextFloat()), { { 1, 1, 0.012f + 0.02f * s.dice.nextFloat() } }, 0.05f + 0.5f * std::pow (s.dice.nextFloat(), 4.0f)); s.noise ([] (float) { return 0.025f; }, [] (float) { return 5000.0f; }, 1.2f); } },
    { "Surf", 8, [] (Sketch& s)
        { s.noise ([] (float t) { return 0.08f + 0.5f * hump (t, 2.4f, 1.0f) + 0.4f * hump (t, 6.0f, 1.1f); }, [] (float t) { return 300.0f + 1600.0f * hump (t, 2.2f, 0.9f) + 2200.0f * hump (t, 5.8f, 1.0f); }, 1.1f); } },
    { "Machine room", 5, [] (Sketch& s) // turns, knocks and a whine
        { for (int i = 0; i < 20; ++i) { s.strike (0.25f * (float) i, i % 4 == 0 ? 0.5f * c4 : c4 * 0.75f, { { 1, 1, 0.2f }, { 2.7f, 0.5f, 0.1f }, { 6.1f, 0.4f, 0.05f } }, 0.6f); s.strike (0.25f * (float) i + 0.14f, 2.0f * c4, { { 1.41f, 0.5f, 0.05f }, { 3.9f, 0.4f, 0.03f } }, 0.4f); } for (int n = 1; n < 12; n += 2) s.sine ([n] (float t) { return 0.12f / (float) n * (1.0f + 0.5f * std::sin (twoPi * 4.0f * t)); }, [n] (float) { return 0.5f * c4 * (float) n; }); } },
    { "Warm saws", 6, [] (Sketch& s) // seven of them, opening
        { for (int v = 0; v < 5; ++v) for (int n = 1; n <= 18; ++n) { const auto k = (float) n, d = 1.0f + 0.0035f * (float) (v - 2); s.sine ([k, &s] (float t) { const auto top = 2.5f + 15.0f * t / s.seconds(); return 0.35f / k / (1.0f + std::pow (k / top, 4.0f)); }, [k, d] (float) { return c4 * k * d; }); } } },
    { "Someone talking", 6, [] (Sketch& s) // in no language: a voice that goes from vowel to vowel
        { std::array<float, 32> to {}; for (auto& v : to) v = 4.0f * s.dice.nextFloat(); std::array<float, 32> on {}; for (auto& v : on) v = s.dice.nextFloat() < 0.25f ? 0.05f : 1.0f;
          for (int n = 1; n <= 26; ++n) { const auto k = (float) n; const auto pitch = [] (float t) { return 0.5f * c4 * std::exp2 (0.14f * std::sin (twoPi * 0.45f * t) + 0.08f * std::sin (twoPi * 1.3f * t)); };
              s.sine ([=] (float t) { const auto at = t * 5.0f; const auto i = juce::jmin ((size_t) 30, (size_t) at); const auto f = juce::jmin (1.0f, 3.0f * (at - (float) i)); const auto m = vowelAt (to[i] + f * (to[i + 1] - to[i])); const auto h = pitch (t) * k; auto a = 0.0f; for (size_t q = 0; q < 3; ++q) { const auto d = (h - m.hz[q]) / (70.0f + 0.05f * m.hz[q]); a += m.strength[q] / (1.0f + d * d); } return 0.35f * a * (on[i] + f * (on[i + 1] - on[i])); }, [=] (float t) { return pitch (t) * k; }); } } },
    { "Old record", 5, [] (Sketch& s) // crackle, hum and a distant chord
        { for (int i = 0; i < 260; ++i) s.strike (4.95f * s.dice.nextFloat(), 900.0f + 3000.0f * s.dice.nextFloat(), { { 1, 1, 0.004f } }, 0.1f + 0.9f * std::pow (s.dice.nextFloat(), 6.0f)); for (const auto k : { 0.5f, 1.0f, 1.26f, 1.498f, 2.0f }) for (const auto n : { 1.0f, 2.0f, 3.0f }) s.sine ([n] (float t) { return 0.08f / n * (1.0f + 0.4f * std::sin (twoPi * 0.5f * t)); }, [=] (float t) { return c4 * k * n * (1.0f + 0.006f * std::sin (twoPi * 0.55f * t)); }); } },
    { "Flute", 5, [] (Sketch& s)
        { const auto v = [] (float t) { return 1.0f + 0.008f * juce::jmin (1.0f, 0.5f * t) * std::sin (twoPi * 5.2f * t); }; for (int n = 1; n <= 5; ++n) { const float a[] { 1, 0.35f, 0.18f, 0.05f, 0.03f }; s.sine ([=] (float t) { return a[n - 1] * (0.85f + 0.15f * std::sin (twoPi * 5.2f * t)) * juce::jmin (1.0f, 8.0f * t); }, [=] (float t) { return c4 * (float) n * v (t); }); } s.noise ([] (float) { return 0.03f; }, [] (float) { return 2.0f * c4; }, 0.3f); } },
    { "Brass swell", 5, [] (Sketch& s) // held above nothing, as the sine of pi comes out just below it
        { for (int n = 1; n <= 22; ++n) { const auto k = (float) n; s.sine ([k] (float t) { const auto up = juce::jmax (0.0f, std::sin (juce::MathConstants<float>::pi * juce::jmin (1.0f, t / 5.0f))); return 0.5f * std::pow (k, -0.7f) * std::pow (up, 0.3f + 0.35f * k); }, [k] (float t) { return c4 * k * (1.0f + 0.003f * std::sin (twoPi * 4.9f * t)); }); } } },
    { "Short-wave radio", 6, [] (Sketch& s) // whistles that slide past, and hiss
        { for (int i = 0; i < 7; ++i) { const auto a = 0.4f + 4.0f * s.dice.nextFloat(), b = 0.4f + 4.0f * s.dice.nextFloat(), mid = 6.0f * s.dice.nextFloat(); s.sine ([=] (float t) { return 0.5f * hump (t, mid, 0.8f); }, [=] (float t) { return c4 * std::exp2 (std::log2 (a) + (std::log2 (b) - std::log2 (a)) * t / 6.0f); }); } s.noise ([] (float t) { return 0.06f + 0.05f * std::sin (twoPi * 7.0f * t) * std::sin (twoPi * 0.7f * t); }, [] (float t) { return 1800.0f + 900.0f * std::sin (twoPi * 0.3f * t); }, 0.5f); } },
    { "Drops of water", 6, [] (Sketch& s) // each a bubble, whose pitch rises
        { for (int i = 0; i < 26; ++i) { const auto at = 5.7f * s.dice.nextFloat(), hz = c4 * std::array<float, 5> { 2, 2.25f, 2.5f, 3, 3.33f }[(size_t) s.dice.nextInt (5)] * (s.dice.nextBool() ? 1.0f : 2.0f), loud = 0.2f + 0.5f * s.dice.nextFloat(); s.sine ([=] (float t) { return t < at ? 0.0f : loud * std::exp (-(t - at) * 22.0f) * juce::jmin (1.0f, (t - at) * 900.0f); }, [=] (float t) { return hz * (1.0f + 2.2f * juce::jlimit (0.0f, 0.3f, t - at)); }); } } },
};

/** Short ones, as songs of the trackers were made of. At C4 too, but for the drums. */
void drum (Sketch& s, int which, float at) // a bass drum, a snare and a hat
{
    const auto since = [at] (float t) { return t - at; };
    if (which == 0) { auto from = (size_t) (at * rate); auto phase = 0.0f; for (size_t i = from; i < s.x.size() && i < from + (size_t) (0.35f * rate); ++i) { const auto t = (float) (i - from) / rate; phase += (46.0f + 130.0f * std::exp (-t * 34.0f)) / rate; s.x[i] += 0.95f * std::sin (twoPi * phase) * std::exp (-t * 11.0f); } }
    if (which == 1) { s.strike (at, 186.0f, { { 1, 0.6f, 0.13f }, { 1.6f, 0.35f, 0.1f } }, 0.7f); s.noise ([=] (float t) { return since (t) < 0.0f ? 0.0f : 0.42f * std::exp (-since (t) * 19.0f); }, [] (float) { return 3400.0f; }, 1.1f); }
    if (which == 2) s.noise ([=] (float t) { return since (t) < 0.0f ? 0.0f : 0.3f * std::exp (-since (t) * 75.0f); }, [] (float) { return 7000.0f; }, 0.7f);
}
const Recipe shorts[] {
    { "String section", 1.6f, [] (Sketch& s)
        { for (int v = 0; v < 6; ++v) { const auto off = s.dice.nextFloat(), d = 1.0f + 0.004f * (s.dice.nextFloat() - 0.5f) * 2.0f, speed = 4.6f + 1.3f * s.dice.nextFloat(); for (int n = 1; n <= 20; ++n) { const auto k = (float) n; const auto body = 0.5f + std::abs (std::sin (1.7f * k + 0.6f));
              s.sine ([=] (float t) { return 0.2f * body / k * juce::jmin (1.0f, 9.0f * t); }, [=] (float t) { return c4 * k * d * (1.0f + 0.005f * std::sin (twoPi * (speed * t + off))); }); } } } },
    { "Choir", 1.6f, [] (Sketch& s)
        { for (int v = 0; v < 5; ++v) { const auto off = s.dice.nextFloat(), f = c4 * (1.0f + 0.003f * (float) (v - 2)); const auto m = vowelAt (2.0f); for (int n = 1; n <= 16; ++n) { const auto k = (float) n; auto a = 0.02f; for (size_t q = 0; q < 3; ++q) { const auto d = (f * k - m.hz[q]) / (90.0f + 0.06f * m.hz[q]); a += m.strength[q] / (1.0f + d * d); }
              s.sine ([=] (float t) { return 0.25f * a / std::sqrt (k) * juce::jmin (1.0f, 7.0f * t); }, [=] (float t) { return f * k * (1.0f + 0.006f * std::sin (twoPi * (5.0f * t + off))); }); } } } },
    { "Orchestra hit", 1.1f, [] (Sketch& s) // everyone at once
        { for (const auto note : { 0.25f, 0.5f, 0.749f, 1.0f, 1.189f, 1.498f, 2.0f, 2.378f }) for (int n = 1; n <= 12; ++n) { const auto k = (float) n, d = 1.0f + 0.004f * (s.dice.nextFloat() - 0.5f); if (c4 * note * k < 9000.0f) s.sine ([=] (float t) { return 0.22f * std::pow (k, -0.9f) * std::exp (-t * (2.6f + 0.35f * k)); }, [=] (float) { return c4 * note * k * d; }); }
          s.noise ([] (float t) { return 0.35f * std::exp (-t * 14.0f); }, [] (float t) { return 700.0f + 2500.0f * std::exp (-t * 20.0f); }, 0.8f); drum (s, 0, 0.0f); } },
    { "Minor chord stab", 0.9f, [] (Sketch& s)
        { for (const auto note : { 0.5f, 1.0f, 1.189f, 1.498f }) for (int v = 0; v < 2; ++v) for (int n = 1; n <= 22; ++n) { const auto k = (float) n, d = 1.0f + 0.004f * (float) v; s.sine ([=] (float t) { return 0.25f / k / (1.0f + std::pow (k * note / (2.0f + 16.0f * std::exp (-t * 9.0f)), 3.0f)) * std::exp (-t * 3.0f); }, [=] (float) { return c4 * note * k * d; }); } } },
    { "Piano", 2.2f, [] (Sketch& s)
        { for (int n = 1; n <= 16; ++n) { const auto k = (float) n; s.strike (0.0f, c4, { { k * std::sqrt (1.0f + 0.0004f * k * k), (0.3f + std::abs (std::sin (0.41f * k + 0.5f))) * std::pow (k, -1.35f), 3.2f / (1.0f + 0.3f * k) } }, 0.8f); } s.noise ([] (float t) { return 0.12f * std::exp (-t * 60.0f); }, [] (float) { return 900.0f; }, 0.7f); } },
    { "Electric piano", 1.8f, [] (Sketch& s) { s.strike (0.0f, c4, { { 1, 1, 2.6f }, { 2, 0.25f, 1.6f }, { 3, 0.08f, 1.0f }, { 14.0f, 0.22f, 0.12f }, { 7.0f, 0.12f, 0.22f } }, 0.9f); } },
    { "Slap bass", 0.9f, [] (Sketch& s)
        { for (int n = 1; n <= 24; ++n) { const auto k = (float) n; s.strike (0.0f, c4, { { k, std::abs (std::sin (0.33f * k)) * std::pow (k, -0.55f), 1.1f / (1.0f + 0.35f * k) } }, 0.6f); } s.noise ([] (float t) { return 0.5f * std::exp (-t * 130.0f); }, [] (float) { return 3000.0f; }, 0.6f); } },
    { "Overdriven guitar", 1.6f, [] (Sketch& s)
        { for (const auto note : { 1.0f, 1.498f }) for (int n = 1; n <= 12; ++n) { const auto k = (float) n; s.strike (0.0f, c4 * note, { { k, std::abs (std::sin (0.5f * k)) / k, 4.0f / (1.0f + 0.12f * k) } }, 1.0f); }
          auto low = 0.0f; for (auto& x : s.x) { low += (std::tanh (7.0f * x) - low) * 0.42f; x = low; } } },
    { "Pan pipe", 1.4f, [] (Sketch& s)
        { s.sine ([] (float t) { return 0.8f * juce::jmin (1.0f, 25.0f * t); }, [] (float t) { return c4 * (1.0f - 0.03f * std::exp (-t * 30.0f) + 0.004f * std::sin (twoPi * 5.0f * t)); }); s.sine ([] (float t) { return 0.12f * juce::jmin (1.0f, 25.0f * t); }, [] (float) { return 3.0f * c4; });
          s.noise ([] (float t) { return 0.05f + 0.3f * std::exp (-t * 18.0f); }, [] (float) { return 2.0f * c4; }, 0.25f); } },
    { "Bass drum", 0.4f, [] (Sketch& s) { drum (s, 0, 0.0f); s.noise ([] (float t) { return 0.3f * std::exp (-t * 220.0f); }, [] (float) { return 2500.0f; }, 0.8f); } },
    { "Snare drum", 0.35f, [] (Sketch& s) { drum (s, 1, 0.0f); } },
    { "Drum break", 1.846f, [] (Sketch& s) // a bar at 130, to be cut up
        { constexpr float step = 1.846f / 16.0f; for (const auto i : { 0, 2, 5, 10, 11 }) drum (s, 0, step * (float) i); for (const auto i : { 4, 7, 9, 12, 15 }) drum (s, 1, step * (float) i); for (int i = 0; i < 16; ++i) drum (s, 2, step * (float) i); } },
};

std::shared_ptr<const Recording> finish (std::vector<float>& x, double sampleRate)
{
    // Offset away, the ends rounded, and as loud as the rest
    double mean = 0; for (auto v : x) mean += v;
    mean /= (double) juce::jmax ((size_t) 1, x.size());
    auto peak = 1.0e-6f; double sum = 0;
    for (auto& v : x) { v -= (float) mean; peak = juce::jmax (peak, std::abs (v)); sum += v * v; }
    const auto soft = juce::jmin (x.size() / 4, (size_t) (0.004 * sampleRate));
    for (size_t i = 0; i < soft; ++i) { const auto g = (float) i / (float) soft; x[i] *= g; x[x.size() - 1 - i] *= g; }
    auto r = std::make_shared<Recording>();
    r->rate = sampleRate;
    r->samples.resize (x.size() + 4, 0);
    for (size_t i = 0; i < x.size(); ++i) r->samples[i + 1] = (juce::int16) std::lround (32000.0f * x[i] / peak);
    const auto rms = (float) std::sqrt (sum / (double) juce::jmax ((size_t) 1, x.size())) / peak;
    r->strength = juce::jlimit (0.5f, 3.0f, 0.2f / juce::jmax (0.01f, rms)) / 32000.0f;
    return r;
}
} // namespace

const juce::StringArray& Recording::names()
{
    static const auto all = [] { juce::StringArray n; for (const auto& r : recipes) n.add (r.name); return n; }();
    return all;
}

const juce::StringArray& Recording::shortNames()
{
    static const auto all = [] { juce::StringArray n; for (const auto& r : shorts) n.add (r.name); return n; }();
    return all;
}

static std::shared_ptr<const Recording> makeOne (const Recipe& recipe, int number)
{
    static std::mutex mutex;
    static std::map<int, std::weak_ptr<const Recording>> known; // gone again once nobody uses it
    const std::lock_guard<std::mutex> lock (mutex);
    if (auto r = known[number].lock()) return r;
    Sketch s (recipe.seconds, 40 + number);
    recipe.make (s);
    auto r = finish (s.x, ek::rate);
    known[number] = r;
    return r;
}

std::shared_ptr<const Recording> Recording::made (int which) { return juce::isPositiveAndBelow (which, names().size()) ? makeOne (recipes[which], which) : nullptr; }
std::shared_ptr<const Recording> Recording::madeShort (int which) { return juce::isPositiveAndBelow (which, shortNames().size()) ? makeOne (shorts[which], 1000 + which) : nullptr; }

std::shared_ptr<const Recording> Recording::own (const juce::String& file)
{
    static std::map<juce::String, std::weak_ptr<const Recording>> known;
    if (auto r = known[file].lock()) return r;
    double sampleRate = 0;
    auto x = ownAsItIs (file, sampleRate);
    if (x.size() < 256) return nullptr;
    auto r = finish (x, sampleRate);
    known[file] = r;
    return r;
}

std::vector<float> Recording::ownAsItIs (const juce::String& file, double& sampleRate)
{
    if (file.isEmpty() || juce::File::createLegalFileName (file) != file) return {}; // a song from elsewhere can't point just anywhere
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (SampleStore::ownFolder().getChildFile (file)));
    if (reader == nullptr || reader->sampleRate <= 0 || reader->lengthInSamples < 1) return {};
    sampleRate = reader->sampleRate;
    const auto n = (int) std::min (reader->lengthInSamples, (juce::int64) (60.0 * reader->sampleRate));
    juce::AudioBuffer<float> b (2, n);
    reader->read (&b, 0, n, 0, true, true);
    if (reader->numChannels == 1) b.copyFrom (1, 0, b, 0, 0, n);
    std::vector<float> x ((size_t) n);
    for (int i = 0; i < n; ++i) x[(size_t) i] = 0.5f * (b.getSample (0, i) + b.getSample (1, i));
    return x;
}

} // namespace ek
