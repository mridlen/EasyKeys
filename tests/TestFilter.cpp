// The Filter effect: each of its models, and the two filters together.

#include "Tests.h"
#include "core/SavedFormat.h"
#include "effects/FilterModels.h"

using filters::Core;
using filters::models;

/** One model by itself over a signal, at the speed that filters run at inside the effect. */
static std::vector<float> filtered (int model, std::vector<float> x, float hz, float res, float shape, double rate = 96000.0, float calm = 0.0f)
{
    Core c;
    c.prepare ((float) rate);
    c.choose (model);
    x.resize (x.size() / 16 * 16);
    for (size_t i = 0; i < x.size(); i += 16) { c.tune (hz, res, shape, calm); c.run (x.data() + i, 16); }
    return x;
}

static std::vector<float> chordOfSaws (double seconds, double rate, float level = 0.1f)
{
    std::vector<float> x ((size_t) (seconds * rate));
    for (double f : { 110.0, 220.0, 277.2, 329.6 })
        for (int h = 1; h * f < 18000.0; ++h) // the same at every rate
        {
            const auto turn = std::polar (1.0, juce::MathConstants<double>::twoPi * f * h / rate);
            std::complex<double> z (0.0, 0.6 * level / h);
            for (auto& v : x) { v += (float) z.real(); z *= turn; }
        }
    return x;
}

static double levelOf (const std::vector<float>& x) { double s = 0; for (auto i = x.size() / 4; i < x.size(); ++i) s += x[i] * x[i]; return 10.0 * std::log10 (1.0e-12 + s / (0.75 * (double) x.size())); }

/** What a model does to one pitch, in dB, softly enough for none to distort. */
static double passes (const std::vector<float>& ring, double hz, double rate = 96000.0)
{
    std::complex<double> sum;
    for (size_t i = 0; i < ring.size(); ++i) sum += (double) ring[i] * std::polar (1.0, -juce::MathConstants<double>::twoPi * hz * (double) i / rate);
    return 20.0 * std::log10 (1.0e-9 + std::abs (sum) / 0.01);
}
static std::vector<float> ringOf (const char* id, float hz, float res, float shape)
{
    std::vector<float> x (32768); x[0] = 0.01f;
    return filtered (filters::indexOf (id), x, hz, res, shape);
}

EK_TEST ("filter models")
{
    const auto& all = models();
    std::set<std::string> ids;
    for (const auto& m : all) ids.insert (m.id);
    std::cout << all.size() << " models" << std::endl;
    check (all.size() > 100 && ids.size() == all.size(), "there are over a hundred, each with a name of its own to be saved by");
    check (filters::indexOf ("no such") == -1, "and no others");

    std::map<double, std::vector<float>> chords;
    for (double rate : { 88200.0, 96000.0, 192000.0 }) chords[rate] = chordOfSaws (0.4, rate);
    std::map<double, double> plain;
    for (auto& [rate, x] : chords) plain[rate] = levelOf (x);

    for (int i = 0; i < (int) all.size(); ++i)
    {
        const juce::String name = juce::String (all[(size_t) i].id) + ": ";
        std::map<double, double> loud;
        for (auto& [rate, x] : chords) loud[rate] = levelOf (filtered (i, x, 1000, 0.4f, 0.3f, rate)) - plain[rate];
        check (std::abs (loud[88200.0] - loud[96000.0]) < 0.7 && std::abs (loud[192000.0] - loud[96000.0]) < 0.9,
               name + "sounds the same at every sample rate: " + juce::String (loud[88200.0], 2) + ", " + juce::String (loud[96000.0], 2) + ", " + juce::String (loud[192000.0], 2));
        check (loud[96000.0] > -14.0 && loud[96000.0] < 5.0, name + "is about as loud as the others: " + juce::String (loud[96000.0], 1) + " dB");

        const auto& in = chords[96000.0];
        const auto out = filtered (i, in, 1000, 0.4f, 0.3f);
        double change = 0; for (size_t k = 0; k < out.size(); ++k) change = juce::jmax (change, (double) std::abs (out[k] - in[k]));
        check (change > 0.01, name + "changes the sound");

        // Knobs at their ends, a sound far too loud, and everything thrown about; then silence
        juce::Random r (i + 1);
        bool finite = true; float peak = 0, tail = 0;
        for (int way = 0; way < 6; ++way)
        {
            Core c; c.prepare (96000.0f); c.choose (i);
            float x[16];
            const auto n = 9000; // a second and a half
            for (int b = 0; b < n; ++b)
            {
                const auto isOver = b >= n / 6;
                if (way < 4) c.tune ((way & 1) != 0 ? 20000.0f : 150.0f, 1.0f, (way & 2) != 0 ? 1.0f : 0.0f, isOver ? 1.0f : 0.0f);
                else if (isOver) c.tune (400, 1, 0.5f, 1);
                else c.tune (20.0f * std::pow (1000.0f, r.nextFloat()), r.nextFloat(), r.nextFloat());
                for (auto& v : x) v = isOver ? 0.0f : 4.0f * r.nextFloat() - 2.0f;
                c.run (x, 16);
                for (auto v : x) { finite = finite && std::isfinite (v); peak = juce::jmax (peak, std::abs (v)); if (b > n * 9 / 10) tail = juce::jmax (tail, std::abs (v)); }
            }
        }
        check (finite && peak <= 2.001f, name + "holds together whatever is done to it, peak " + juce::String (peak));
        check (tail < 0.12f, name + "and dies away once nothing comes in: " + juce::String (tail, 5));
    }
}

/** A filter of FSM's as his own source has it: biquads at 44.1 kHz, by the formulas of his DSPChips.h, for one pitch. */
struct His
{
    double hz, size = 1.0;
    std::complex<double> z() const { return std::polar (1.0, -juce::MathConstants<double>::twoPi * hz / 44100.0); }
    void put (double b0, double b1, double b2, double a1, double a2) { size *= std::abs ((b0 + z() * (b1 + z() * b2)) / (1.0 + z() * (a1 + z() * a2))); }
    void low (double f, double q, double gain = 1) { const auto o = juce::MathConstants<double>::twoPi * f / 44100, a = std::sin (o) / (2 * q), i = 1 / (1 + a), c = std::cos (o); put (gain * i * (1 - c) / 2, gain * i * (1 - c), gain * i * (1 - c) / 2, -2 * c * i, (1 - a) * i); }
    void high (double f, double q, double gain = 1) { const auto o = juce::MathConstants<double>::twoPi * f / 44100, a = std::sin (o) / (2 * q), i = 1 / (1 + a), c = std::cos (o); put (gain * i * (1 + c) / 2, -gain * i * (1 + c), gain * i * (1 + c) / 2, -2 * c * i, (1 - a) * i); }
    void reject (double f, double q, double gain = 1) { const auto o = juce::MathConstants<double>::twoPi * f / 44100, a = std::sin (o) / (2 * q), i = 1 / (1 + a), c = std::cos (o); put (gain * i, -gain * i * 2 * c, gain * i, -2 * c * i, (1 - a) * i); }
    void peak (double f, double q, double v, double gain = 1) { const auto k = std::tan (juce::MathConstants<double>::pi * f / 44100), i = 1 / (1 + k / q + k * k); put (gain * i * (1 + v * k / q + k * k), gain * i * 2 * (k * k - 1), gain * i * (1 - v * k / q + k * k), i * 2 * (k * k - 1), i * (1 - k / q + k * k)); }
};

EK_TEST ("FSM's filters are his")
{
    // Against his formulas written out again, with cutoff 1200 Hz, resonance 120 of 240 and his Theviderness at 0.4
    const double cf = 1200, r = 0.5;
    const auto thin = [&] (double from) { return std::pow (cf / from, 0.4); };
    const std::map<const char*, std::function<void (His&)>> his {
        { "fsm-multipeak", [&] (His& h) { const auto q = 0.707 + 7 * r * thin (20000); h.low (cf / 3, q, std::sqrt (0.707) / std::sqrt (q)); h.low (2 * cf / 3, q / 2); h.low (cf, q / 3); } },
        { "fsm-separated", [&] (His& h) { const auto q = 1.5 + 10.6 * r * thin (22000), s = 0.05 + 0.6 * r; h.low (cf, q, 0.3 / std::pow (q / 2.5, 0.05)); h.low (cf * (1 - s), q); h.low (cf * (1 + s), q); } },
        { "fsm-twinpeaks", [&] (His& h) { const auto q = 0.71 + 5 * r * thin (20000); h.low (cf, q, 0.3 / juce::jmax (std::sqrt (q) * q, 1.0)); h.low (cf, q); h.peak (cf / 2, 3 * (q - 0.7) + 1, 8 * (q - 0.7) + 1); } },
        { "fsm-killah", [&] (His& h) { const auto q = 0.71 + 5 * r * thin (20000); h.low (cf / 1.41, q, 0.6 / juce::jmax (std::sqrt (q) * q, 1.0)); h.low (cf * 1.41, q); h.peak (cf, 16 / q, q * 4); } },
        { "fsm-phlatt2", [&] (His& h) { const auto q = 1 + 4 * (1 - r); h.low (cf, 1.007, 0.8 / juce::jmax (std::sqrt (q), 1.0)); h.reject (cf * 0.707, q / 2); h.reject (cf, q / 2); } },
        { "fsm-relaxed", [&] (His& h) { const auto q = 0.71 + r * 2.6, s = std::pow (1.3 + 3 * (1 - r), 1 - cf / 20000); h.high (cf, q, 0.71 / std::pow (q, 0.7)); h.high (cf / s, q); h.high (cf * s, q); } },
        { "fsm-batguy", [&] (His& h) { const auto q = 2.1 + r * 9.6; h.peak (cf / 4, 1, q, 0.25 / std::sqrt (q)); h.peak (cf / 2, 2, 1 / q); h.peak (cf, 1, q); } } };
    for (const auto& [id, make] : his)
    {
        const auto ring = ringOf (id, (float) cf, (float) r, 0.4f);
        const auto level = models()[(size_t) filters::indexOf (id)].level;
        double off = 0, at = 0;
        for (double hz : { 100.0, 200.0, 300.0, 400.0, 600.0, 800.0, 850.0, 1000.0, 1200.0, 1500.0, 1700.0, 2400.0, 3500.0 })
        {
            His h { hz }; make (h);
            const auto want = 20 * std::log10 (h.size), have = passes (ring, hz) - level;
            if (want > -50 && std::abs (want - have) > off) { off = std::abs (want - have); at = hz; }
        }
        check (off < 0.8, juce::String (id) + " is within " + juce::String (off, 2) + " dB of his, furthest at " + juce::String (at) + " Hz");
    }
}

EK_TEST ("filter slopes and pitches")
{
    int poles[] { 1, 2, 3, 4, 6, 8 };
    for (int i = 0; i < 6; ++i)
    {
        const auto n = juce::String (6 * poles[i]);
        const auto low = ringOf (("low" + n).toRawUTF8(), 1000, 0, 0.5f), high = ringOf (("high" + n).toRawUTF8(), 1000, 0, 0.5f);
        const auto down = passes (low, 2000) - passes (low, 4000), up = passes (high, 500) - passes (high, 250);
        check (std::abs (down - 6.02 * poles[i]) < 0.12 * 6.02 * poles[i] + 0.3 && std::abs (up - 6.02 * poles[i]) < 0.12 * 6.02 * poles[i] + 0.3, n + " dB per octave: " + juce::String (down, 1) + " and " + juce::String (up, 1));
        check (std::abs (passes (low, 60)) < 0.3 && std::abs (passes (high, 12000)) < 0.3 && std::abs (passes (low, 1000) + 3.0) < 0.5, n + " dB: untouched on its own side, and 3 dB down at the cutoff");
    }
    // Those that sing do so at the cutoff, and combs and strings ring at it
    for (auto* id : { "ladder24", "patch-low", "smooth24", "bright-low", "mix-low4", "comb-ring", "comb-hollow", "string" })
        for (float hz : { 220.0f, 880.0f })
        {
            std::vector<float> x (96000); for (size_t i = 0; i < 40; ++i) x[i] = 0.4f;
            const auto y = filtered (filters::indexOf (id), x, hz, 1.0f, 0.5f);
            const auto pitch = finePitchOf (y, hz, 96000.0, 0.2, 0.5);
            check (rmsOf (y, 0.2, 0.7, 96000.0) > 1.0e-4 && std::abs (1200 * std::log2 (pitch / hz)) < 50, juce::String (id) + " rings at " + juce::String (hz) + " Hz: " + juce::String (pitch, 1) + ", " + juce::String (rmsOf (y, 0.2, 0.7, 96000.0), 6));
        }
    // The low-pass gate opens with a sound and shuts after it
    std::vector<float> x (96000); for (size_t i = 0; i < x.size(); ++i) x[i] = (i < 24000 ? 0.4f : 0.01f) * std::sin (0.05f * (float) i);
    const auto y = filtered (filters::indexOf ("gate"), x, 3000, 0.2f, 0.2f);
    check (rmsOf (y, 0.1, 0.25, 96000.0) > 0.1 && rmsOf (y, 0.7, 0.9, 96000.0) < 0.1 * 0.01, "the low-pass gate shuts further than the sound falls");
}

//==============================================================================
static std::array<std::vector<float>, 2> through (Module& m, const std::vector<float>& in, const std::function<void (int, juce::MidiBuffer&)>& perBlock = {}, int block = 64, double sr = 48000.0)
{
    m.prepare (sr, block);
    std::array<std::vector<float>, 2> out;
    juce::AudioBuffer<float> b (2, block);
    for (size_t at = 0; at + (size_t) block <= in.size(); at += (size_t) block)
    {
        juce::MidiBuffer midi;
        if (perBlock) perBlock ((int) at / block, midi);
        for (int ch = 0; ch < 2; ++ch) std::copy_n (in.data() + at, block, b.getWritePointer (ch));
        m.process (b, midi);
        for (int ch = 0; ch < 2; ++ch) out[(size_t) ch].insert (out[(size_t) ch].end(), b.getReadPointer (ch), b.getReadPointer (ch) + block);
    }
    return out;
}
static std::vector<float> toneOf (double hz, float size, double seconds)
{
    std::vector<float> x ((size_t) (seconds * 48000)); for (size_t i = 0; i < x.size(); ++i) x[i] = size * (float) std::sin (juce::MathConstants<double>::twoPi * hz * (double) i / 48000.0); return x;
}
static float model (const char* id) { return (float) filters::indexOf (id); }

EK_TEST ("the filter effect")
{
    const auto f = createFilter();
    check (f->madeBy().contains ("Krzysztof Foltman"), "it says whose FSM's filters are");
    const auto at = [] (const std::vector<float>& x, double hz) { return partOf (x, hz, 0.3); };
    const auto both = [&] { auto x = toneOf (200, 0.2f, 0.8); const auto y = toneOf (5000, 0.2f, 0.8); for (size_t i = 0; i < x.size(); ++i) x[i] += y[i]; return x; }();

    f->apply ({ { "modelA", model ("low24") }, { "cutoffA", 1000 }, { "resonanceA", 0 }, { "mix", 0 } });
    auto y = through (*f, both);
    check (y[0] == both && y[1] == both, "with a mix of nothing the sound is as it was, to the last bit");
    f->apply ({ { "modelA", model ("low24") }, { "cutoffA", 1000 }, { "resonanceA", 0 } });
    y = through (*f, both);
    check (at (y[0], 200) > 0.19 && at (y[0], 5000) < 0.001, "a low-pass lets lows through and not highs");
    for (int block : { 1, 7, 100, 512 })
    {
        const auto z = through (*f, both, {}, block);
        float off = 0; for (size_t i = 0; i < juce::jmin (z[0].size(), y[0].size()); ++i) off = juce::jmax (off, std::abs (z[0][i] - y[0][i]));
        check (off < 0.02f, "blocks of " + juce::String (block) + " sound the same: " + juce::String (off, 5));
    }

    // The five ways to use two
    const auto ways = [&] (int routing, float blend) { f->apply ({ { "modelA", model ("low24") }, { "cutoffA", 1000 }, { "resonanceA", 0 }, { "modelB", model ("high24") }, { "cutoffB", 1000 }, { "routing", (float) routing }, { "blend", blend } }); return through (*f, both); };
    y = ways (1, 0.5f); check (at (y[0], 200) < 0.002 && at (y[0], 5000) < 0.002, "one after the other leaves nothing");
    y = ways (2, 0.5f); check (at (y[0], 200) > 0.12 && at (y[0], 5000) > 0.12, "side by side leaves both");
    y = ways (3, 0.5f); check (at (y[0], 200) > 0.19 && at (y[0], 5000) < 0.002 && at (y[1], 200) < 0.002 && at (y[1], 5000) > 0.19, "or one is on the left and the other on the right");
    y = ways (4, 0.0f); check (at (y[0], 200) > 0.19 && at (y[0], 5000) < 0.002, "a morph begins at A");
    y = ways (4, 1.0f); check (at (y[0], 200) < 0.002 && at (y[0], 5000) > 0.19, "and ends at B");
    y = ways (0, 1.0f); check (at (y[0], 200) > 0.19 && at (y[0], 5000) < 0.002, "with only A there is no B");

    // What moves the cutoff
    f->apply ({ { "modelA", model ("low24") }, { "cutoffA", 300 }, { "resonanceA", 0 }, { "touch", 5 } });
    const auto loud = through (*f, toneOf (2000, 0.5f, 0.8))[0], soft = through (*f, toneOf (2000, 0.005f, 0.8))[0];
    check (at (loud, 2000) / 0.5 > 10 * at (soft, 2000) / 0.005, "playing harder opens it");
    f->apply ({ { "modelA", model ("band24") }, { "cutoffA", 500 }, { "resonanceA", 0.5f }, { "keys", 100 } });
    const auto keyed = [&] (int note) { return at (through (*f, toneOf (1000, 0.2f, 0.8), [&] (int b, juce::MidiBuffer& m) { if (b == 0) m.addEvent (juce::MidiMessage::noteOn (1, note, 0.8f), 0); })[0], 1000); };
    check (keyed (72) > 5 * keyed (60), "it follows the keys, an octave for an octave");
    f->apply ({ { "modelA", model ("low24") }, { "cutoffA", 1000 }, { "resonanceA", 0 }, { "rate", 4 }, { "amount", 2 }, { "stereo", 1 } });
    y = through (*f, toneOf (1500, 0.3f, 1.2));
    float most = 0, least = 1; bool apart = false;
    for (double t = 0.3; t < 1.1; t += 0.01) { const auto l = (float) rmsOf (y[0], t, t + 0.01), r = (float) rmsOf (y[1], t, t + 0.01); most = juce::jmax (most, l); least = juce::jmin (least, l); apart = apart || l > 4 * r; }
    check (most > 8 * least && apart, "the LFO sweeps it, one side against the other");
    f->apply ({ { "modelA", model ("low24") }, { "cutoffA", 1000 }, { "resonanceA", 0 }, { "spread", -2 } });
    y = through (*f, toneOf (1500, 0.3f, 0.8));
    check (at (y[0], 1500) > 5 * at (y[1], 1500), "and the sides can stand apart");

    // What rings by itself goes when the playing stops
    f->apply ({ { "modelA", model ("ladder24") }, { "cutoffA", 440 }, { "resonanceA", 1 } });
    auto burst = toneOf (440, 0.3f, 4.0); std::fill (burst.begin() + 24000, burst.end(), 0.0f);
    y = through (*f, burst);
    check (rmsOf (y[0], 0.55, 0.7) > 0.02 && rmsOf (y[0], 3.5, 3.9) < 1.0e-4, "a filter that sings by itself falls silent after the sound does: " + juce::String (rmsOf (y[0], 0.55, 0.7), 4) + ", " + juce::String (rmsOf (y[0], 3.5, 3.9), 6));

    // Every knob and every model while it plays
    const auto steps = [&] (bool turning)
    {
        f->apply ({ { "routing", 1 } });
        juce::Random r (5);
        const auto z = through (*f, toneOf (150, 0.2f, 6.0), [&] (int b, juce::MidiBuffer&)
        {
            if (! turning || b % 90 != 0 || b == 0) return;
            for (auto* p : f->params())
                if (const auto id = p->spec.id; id == "modelA" || id == "modelB") p->set (Module::positionOf (*p, model (r.nextBool() ? "low24" : r.nextBool() ? "man" : r.nextBool() ? "phaser8" : "sweep")));
                else if (id != "drive" && id != "level" && ! id.startsWith ("resonance") && id != "wave" && id != "rate" && id != "amount" && id != "sense" && id != "attack") p->set (r.nextFloat());
        });
        float step = 0; for (size_t i = 9600; i < z[0].size(); ++i) step = juce::jmax (step, std::abs (z[0][i] - z[0][i - 1]));
        return step;
    };
    const auto calm = steps (false), busy = steps (true);
    std::cout << "largest step, still " << calm << ", with everything turned " << busy << std::endl;
    check (busy < 0.06f, "nothing clicks while everything is turned: " + juce::String (busy, 4));

    for (double sr : { 44100.0, 96000.0, 192000.0 })
    {
        f->apply ({ { "modelA", model ("acid") }, { "resonanceA", 1 }, { "drive", 36 }, { "routing", 1 }, { "modelB", model ("comb-ring") }, { "resonanceB", 1 }, { "amount", 5 }, { "rate", 20 }, { "level", 0 } });
        const auto z = through (*f, chordOfSaws (0.6, sr, 0.3f), {}, 256, sr);
        float p = 0; bool finite = true; for (auto v : z[0]) { p = juce::jmax (p, std::abs (v)); finite = finite && std::isfinite (v); }
        check (finite && p < 3.0f, "stays within bounds at " + juce::String (sr) + ": " + juce::String (p));
    }
}

EK_TEST ("the filter's envelope")
{
    // A steady high tone under a low-pass that only the envelope opens: how much is heard shows where the envelope is
    const auto f = createFilter();
    const std::vector<std::pair<const char*, float>> usual { { "modelA", model ("low24") }, { "cutoffA", 300 }, { "resonanceA", 0 }, { "envAmount", 5 }, { "envAttack", 10 }, { "envDecay", 100 }, { "envSustain", 0.5f }, { "envRelease", 100 }, { "envVelocity", 0 } };
    const auto with = [&] (std::vector<std::pair<const char*, float>> more) { Module::Settings s; for (const auto& x : usual) s.emplace_back (x.first, x.second); for (const auto& x : more) s.emplace_back (x.first, x.second); f->apply (s); };
    using Notes = std::vector<std::pair<double, juce::MidiMessage>>;
    const auto play = [&] (const Notes& notes, const std::vector<float>& in, int block = 64)
    {
        return through (*f, in, [&] (int b, juce::MidiBuffer& m)
        {
            for (const auto& [t, e] : notes) if (const auto at = (int) std::lround (t * 48000.0); at >= b * block && at < (b + 1) * block) m.addEvent (e, at - b * block);
        }, block)[0];
    };
    const auto on = [] (int note, float velocity = 1.0f) { return juce::MidiMessage::noteOn (1, note, velocity); };
    const auto off = [] (int note) { return juce::MidiMessage::noteOff (1, note); };
    const auto pedal = [] (bool isDown) { return juce::MidiMessage::controllerEvent (1, 64, isDown ? 127 : 0); };
    const auto tone = toneOf (3000, 0.2f, 2.0);
    const auto loud = [] (const std::vector<float>& x, double t) { return rmsOf (x, t, t + 0.02); };

    with ({});
    auto y = play ({ { 0.5, on (60) }, { 1.2, off (60) } }, tone);
    check (loud (y, 0.4) < 0.001 && loud (y, 0.515) > 0.1, "shut before a note, open with it: " + juce::String (loud (y, 0.4), 5) + ", " + juce::String (loud (y, 0.515), 3));
    check (loud (y, 1.1) < 0.5 * loud (y, 0.515) && loud (y, 1.1) > 10 * loud (y, 1.8), "it falls to its sustain while the key is down");
    check (loud (y, 1.8) < 0.001, "and shuts when the key is up");
    for (int block : { 1, 7, 100, 512 })
    {
        const auto z = play ({ { 0.5, on (60) }, { 1.2, off (60) } }, tone, block);
        float apart = 0; for (size_t i = 0; i < juce::jmin (z.size(), y.size()); ++i) apart = juce::jmax (apart, std::abs (z[i] - y[i]));
        check (apart < 0.03f, "in blocks of " + juce::String (block) + " too: " + juce::String (apart, 4));
    }

    // A second key while the first is down
    with ({ { "envSustain", 0 } });
    const Notes two { { 0.2, on (60) }, { 1.0, on (64) }, { 1.1, off (64) }, { 1.2, off (60) }, { 1.5, on (60) } };
    y = play (two, tone);
    const auto start = [] (const std::vector<float>& x, double t) { return rmsOf (x, t + 0.008, t + 0.018); }; // while it is open: it falls fast
    check (start (y, 0.2) > 0.06 && start (y, 1.0) > 0.06 && loud (y, 0.9) < 0.001, "every note starts it again: " + juce::String (start (y, 0.2), 3) + ", " + juce::String (start (y, 1.0), 3));
    with ({ { "envSustain", 0 }, { "envTrigger", 1 } });
    y = play (two, tone);
    check (start (y, 0.2) > 0.06 && start (y, 1.0) < 0.001 && start (y, 1.5) > 0.06, "or only the first, until all keys have been up: " + juce::String (start (y, 0.2), 3) + ", " + juce::String (start (y, 1.0), 5) + ", " + juce::String (start (y, 1.5), 3));

    // The pedal, letting go of everything, and keys let go of while the effect was off
    with ({ { "envSustain", 1 } });
    y = play ({ { 0.1, pedal (true) }, { 0.2, on (60) }, { 0.4, off (60) }, { 1.2, pedal (false) } }, tone);
    check (loud (y, 1.1) > 0.1 && loud (y, 1.8) < 0.001, "the pedal holds it, and lets it go");
    y = play ({ { 0.2, on (60) }, { 0.3, on (64) }, { 0.8, juce::MidiMessage::allNotesOff (1) } }, tone);
    check (loud (y, 0.7) > 0.1 && loud (y, 1.4) < 0.001, "all notes off lets it go");
    with ({ { "envSustain", 1 }, { "envTrigger", 1 } });
    play ({ { 0.2, on (60) } }, tone);
    f->reset();
    {
        juce::AudioBuffer<float> b (2, 64); float most = 0;
        for (int i = 0; i < 100; ++i)
        {
            juce::MidiBuffer m; if (i == 20) m.addEvent (on (64), 0);
            for (int ch = 0; ch < 2; ++ch) std::copy_n (tone.data() + i * 64, 64, b.getWritePointer (ch));
            f->process (b, m); most = juce::jmax (most, b.getMagnitude (0, 64));
        }
        check (most > 0.1f, "and one that was held before it was switched off is forgotten");
    }

    with ({ { "envVelocity", 1 }, { "envSustain", 1 } });
    const auto soft = play ({ { 0.2, on (60, 0.3f) } }, tone), hard = play ({ { 0.2, on (60, 1.0f) } }, tone);
    check (loud (hard, 0.6) > 5 * loud (soft, 0.6), "harder notes open it further");
    with ({ { "cutoffA", 8000 }, { "envAmount", -5 }, { "envSustain", 1 } });
    y = play ({ { 0.5, on (60) } }, tone);
    check (loud (y, 0.4) > 0.1 && loud (y, 0.8) < 0.01, "or it closes");
    with ({ { "envAmount", 0 }, { "routing", 4 }, { "blend", 0 }, { "modelB", model ("high12") }, { "cutoffB", 100 }, { "envMorph", 100 }, { "envSustain", 1 } });
    y = play ({ { 0.5, on (60) } }, tone);
    check (loud (y, 0.4) < 0.001 && loud (y, 0.8) > 0.1, "it morphs from A to B");

    // Without notes, from the sound: three bursts, and a steady one that starts it once
    with ({ { "envTrigger", 2 }, { "envSustain", 0 } });
    auto bursts = tone; for (size_t i = 0; i < bursts.size(); ++i) if (i % 28800 > 14400) bursts[i] = 0;
    y = play ({}, bursts);
    check (loud (y, 0.012) > 0.06 && loud (y, 0.612) > 0.06 && loud (y, 1.212) > 0.06 && loud (y, 0.27) < 0.02, "each start of a sound starts it: " + juce::String (loud (y, 0.012), 3) + ", " + juce::String (loud (y, 0.612), 3) + ", " + juce::String (loud (y, 1.212), 3) + ", then " + juce::String (loud (y, 0.27), 4));
    for (double hz : { 41.2, 110.0, 3000.0 })
    {
        const auto steady = toneOf (hz, 0.3f, 2.0);
        const auto at = [&] (float opens) { with ({ { "envTrigger", 2 }, { "envSustain", 0 }, { "cutoffA", (float) hz * 0.5f }, { "envAmount", opens } }); return play ({}, steady); };
        const auto shut = at (0), opened = at (5);
        const auto more = rmsOf (opened, 0.8, 1.9) / rmsOf (shut, 0.8, 1.9);
        check (rmsOf (opened, 0.0, 0.1) > 1.5 * rmsOf (shut, 0.0, 0.1) && more < 1.02, "a steady " + juce::String (hz) + " Hz starts it once, and not again: " + juce::String (more, 4) + " of what a shut one lets through");
    }

    // Behind an instrument, in a chain, where the arpeggiator's and the player's notes come through
    {
        Chain c;
        while (c.numEffects() > 0) c.removeEffect (0);
        auto* e = c.addEffect ("filter", 0);
        e->enabled = true;
        const auto run = [&] (float opens)
        {
            e->apply ({ { "modelA", model ("low24") }, { "cutoffA", 60 }, { "resonanceA", 0 }, { "envAmount", opens }, { "envSustain", 1 }, { "envVelocity", 0 } });
            c.prepare (48000, 256);
            juce::AudioBuffer<float> b (2, 256); double sum = 0;
            for (int i = 0; i < 150; ++i) { juce::MidiBuffer m; if (i == 30) m.addEvent (on (72), 0); c.render (b, m); if (i > 60) sum += b.getRMSLevel (0, 0, 256); }
            return sum;
        };
        const auto shut = run (0), open = run (7);
        check (open > 5 * shut && open > 0.1, "notes to the instrument open it: " + juce::String (shut, 4) + ", " + juce::String (open, 4));
    }
}

EK_TEST ("the filter is saved by its models' names")
{
    Chain c;
    check (c.saveState()->getIntAttribute ("format") == 1, "a sound without it is saved as before");
    auto* f = c.addEffect ("filter", 0);
    check (f != nullptr, "it is among the effects");
    f->apply ({ { "modelA", model ("fsm-killah") }, { "modelB", model ("bell") }, { "cutoffA", 777 }, { "routing", 2 } });
    const auto xml = c.saveState();
    check (xml->getIntAttribute ("format") == 3 && xml->getIntAttribute ("format") <= saved::newest, "a sound with it needs an EasyKeys that has it");
    auto* e = xml->getChildByAttribute ("id", "filter");
    check (e != nullptr && e->getStringAttribute ("modelA") == "fsm-killah" && e->getStringAttribute ("modelB") == "bell", "the models are named");
    // As if the list had grown in the middle since: the number is another model's by now, the name is right
    if (e != nullptr) if (auto* p = e->getChildByAttribute ("id", "modelA")) p->setAttribute ("value", 0.99);
    Chain d;
    d.loadState (*xml);
    auto& g = d.effectAt (0);
    check (g.info.id == "filter" && g.param ("modelA").choiceIndex() == filters::indexOf ("fsm-killah") && g.param ("modelB").choiceIndex() == filters::indexOf ("bell")
           && std::abs (g.param ("cutoffA").natural() - 777.0f) < 1.0f, "with the same models and knobs");
    // The menu has a part for each family, with a few words about each model, and choosing there chooses
    {
        const auto control = makeControl (g.param ("modelA"), "Model", juce::Colours::white);
        juce::ComboBox* menu = nullptr;
        for (auto* child : control->getChildren()) if (auto* box = dynamic_cast<juce::ComboBox*> (child)) menu = box;
        int parts = 0, inside = 0, about = 0;
        if (menu != nullptr)
            for (juce::PopupMenu::MenuItemIterator it (*menu->getRootMenu(), false); it.next();)
                if (const auto& item = it.getItem(); item.subMenu != nullptr)
                {
                    ++parts;
                    for (juce::PopupMenu::MenuItemIterator in (*item.subMenu, false); in.next();) { ++inside; about += in.getItem().shortcutKeyDescription.isNotEmpty(); }
                }
        check (parts == filters::numFamilies && inside == (int) models().size() && about == inside, "the menu is in " + juce::String (parts) + " parts, with " + juce::String (inside) + " models");
        check (menu != nullptr && menu->getText() == "4L Killah", "and shows the one that plays");
        if (menu != nullptr) menu->setSelectedId (filters::indexOf ("acid") + 1, juce::sendNotificationSync);
        check (g.param ("modelA").choiceIndex() == filters::indexOf ("acid"), "choosing there chooses");
        g.param ("modelA").set (Module::positionOf (g.param ("modelA"), model ("fsm-killah")));
    }
    check (g.param ("modelA").text() == "4L Killah" && g.param ("shapeA").text().startsWith ("Thinning"), "which go by their names: " + g.param ("shapeA").text());
}

EK_TEST ("the filter's presets")
{
    const auto f = createFilter();
    const auto ready = f->factoryPresets();
    std::set<int> used; std::set<juce::String> names, groups; juce::String group;
    const auto chord = chordOfSaws (1.0, 48000.0);
    const auto plain = levelOf (chord);
    for (const auto& p : ready)
    {
        check (names.insert (p.name).second, p.name + " is there once");
        if (p.group != group) { group = p.group; check (groups.insert (group).second, "each part of the menu is in one piece: " + group); }
        f->applyPreset (p);
        used.insert (f->param ("modelA").choiceIndex());
        const auto y = through (*f, chord, [] (int b, juce::MidiBuffer& m) { if (b == 0) m.addEvent (juce::MidiMessage::noteOn (1, 57, 0.8f), 0); }, 256);
        const auto loud = levelOf (y[0]) - plain;
        float peak = 0; for (auto v : y[0]) peak = juce::jmax (peak, std::abs (v));
        check (loud > -18.0 && loud < 6.0 && peak < 2.1f, p.name + " is about as loud as the sound was: " + juce::String (loud, 1) + " dB, peak " + juce::String (peak, 2));
    }
    check (used.size() == models().size(), "every model has one: " + juce::String ((int) used.size()) + " of " + juce::String ((int) models().size()));
}
