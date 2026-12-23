#include "Effects.h"
#include "EffectTools.h"

// The flanger, the bit crusher, and the frequency shifter with its ring modulator

namespace ek
{
namespace
{
using namespace tools;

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

//==============================================================================
class Flanger final : public Module
{
public:
    Flanger() : Module ({ "flanger", "Flanger", "A comb that sweeps, like two tape machines", 0xff7fb2ff })
    {
        rate = &add (Param::logarithmic ("rate", "Speed", 0.02f, 8.0f, 0.18f, "Hz"));
        follow = &add (Param::choice ("follow", "Follow tempo", noteNames(), 0));
        depth = &add (Param::percent ("depth", "Depth", 0.75f));
        delay = &add (Param::logarithmic ("delay", "Delay", 0.2f, 12.0f, 1.8f, "ms"));
        feedback = &add (Param::linear ("feedback", "Feedback", -95.0f, 95.0f, 45.0f, "%"));
        zero = &add (Param::toggle ("zero", "Through zero", false));
        spread = &add (Param::percent ("spread", "Spread", 0.25f));
        mix = &add (Param::percent ("mix", "Mix", 0.5f));
    }

    std::vector<Page> panel() override
    {
        auto g = curveGraph ([this] (float x)
        {
            // Its comb as it is at this moment
            const auto hz = 40.0f * std::pow (400.0f, x), w = mix->get(), again = 0.01f * feedback->natural();
            const auto wet = std::polar (1.0f, -twoPi * hz * 0.001f * shown.load());
            const auto dry = std::polar (1.0f, zero->isOn() ? -twoPi * hz * 0.001f * delay->natural() : 0.0f);
            const auto h = std::abs ((1.0f - w) * dry + w * wet / (1.0f - again * wet));
            return juce::jlimit (0.0f, 1.0f, 0.65f + juce::Decibels::gainToDecibels (h, -60.0f) / 50.0f);
        }, { "mix", "feedback", "delay", "zero" }, "delay", "depth");
        g.live = true;
        return { { "Flanger", { { { "Flanger", 1.0f,
            { { { "rate", "Speed" }, { "depth", "Depth" }, { "delay", "Delay" }, { "feedback", "Feedback" }, { "spread", "Spread" }, { "mix", "Mix" } },
              { { "follow", "Tempo" }, { "zero", "Through zero" } } }, g } } } } };
    }

    std::vector<FactoryPreset> factoryPresets() const override
    {
        return { { "Slow Sweep", { { "rate", 0.1f }, { "depth", 0.8f }, { "feedback", 50 } } },
                 { "Jet", { { "rate", 0.06f }, { "depth", 1 }, { "delay", 2.5f }, { "feedback", 80 }, { "spread", 0.1f } } },
                 { "Two Tape Machines", { { "zero", 1 }, { "rate", 0.08f }, { "delay", 3 }, { "depth", 1 }, { "feedback", 0 }, { "spread", 0 } } },
                 { "Hollow", { { "feedback", -70 }, { "rate", 0.12f }, { "delay", 1.2f } } },
                 { "Metal Pipe", { { "delay", 4 }, { "depth", 0.1f }, { "feedback", 90 }, { "rate", 0.2f }, { "mix", 0.4f } } },
                 { "Wide Shimmer", { { "delay", 0.8f }, { "depth", 0.6f }, { "feedback", 25 }, { "spread", 1 }, { "rate", 0.3f } } },
                 { "One Bar", { { "follow", 2 }, { "depth", 0.9f }, { "feedback", 60 } } },
                 { "Warble", { { "rate", 5 }, { "depth", 0.25f }, { "delay", 3 }, { "feedback", 20 }, { "spread", 0.5f } } } };
    }

    void prepareToPlay (double sr, int) override
    {
        for (auto& l : lines) l.prepare ((int) (sr * 0.055));
        de.prepare (sr, depth->get(), 0.1); ms.prepare (sr, delay->natural(), 0.15); fb.prepare (sr, feedback->natural() * 0.01f);
        ze.prepare (sr, zero->get(), 0.1); sp.prepare (sr, spread->get(), 0.1); m.prepare (sr, mix->get());
        turn.at = 0.0f;
        reset();
    }
    void reset() override { for (auto& l : lines) l.clear(); back[0] = back[1] = 0.0f; }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        const auto sr = getSampleRate();
        de.setTargetValue (depth->get()); ms.setTargetValue (delay->natural()); fb.setTargetValue (feedback->natural() * 0.01f);
        ze.setTargetValue (zero->isOn() ? 1.0f : 0.0f); sp.setTargetValue (spread->get()); m.setTargetValue (mix->get());
        float* out[] { buffer.getWritePointer (0), buffer.getWritePointer (1) };
        const auto perMs = 0.001f * (float) sr;
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            turn.go (clock, noteBeats (follow->choiceIndex()), rate->natural(), sr, 1);
            const auto deep = de.getNextValue(), middle = ms.getNextValue(), again = fb.getNextValue(), through = ze.getNextValue(), apart = sp.getNextValue(), w = m.getNextValue();
            for (size_t ch = 0; ch < 2; ++ch)
            {
                const auto sway = std::sin (twoPi * (turn.at + (ch == 1 ? 0.25f * apart : 0.0f)));
                const auto now = middle * std::exp2 (2.0f * deep * sway);
                if (ch == 0) shown = now;
                const auto x = out[ch][i];
                lines[ch].write (x + back[ch]);
                const auto wet = lines[ch].smoothAt (juce::jmax (1.0f, now * perMs));
                back[ch] = std::tanh (again * wet); // can't run away
                const auto dry = x + through * (lines[ch].smoothAt (juce::jmax (1.0f, middle * perMs)) - x);
                const auto lift = 1.35f - 0.7f * std::abs (w - 0.5f); // what the notches take away
                out[ch][i] = lift * (dry + w * (wet * (1.0f - 0.4f * std::abs (again)) - dry));
            }
        }
    }

private:
    Param *rate, *follow, *depth, *delay, *feedback, *zero, *spread, *mix;
    Line lines[2];
    Smooth de, ms, fb, ze, sp, m;
    Turn turn;
    float back[2] {};
    std::atomic<float> shown { 1.8f };
};

//==============================================================================
class Crusher final : public Module
{
public:
    Crusher() : Module ({ "crusher", "Bit Crusher", "Fewer bits and fewer samples, as in old samplers and games", 0xffb5e655, false, "Crush" })
    {
        bits = &add (Param::linear ("bits", "Bits", 1.0f, 16.0f, 8.0f, "", 1));
        speed = &add (Param::logarithmic ("speed", "Sample rate", 200.0f, 48000.0f, 11000.0f, "Hz"));
        jitter = &add (Param::percent ("jitter", "Jitter", 0.0f));
        drive = &add (Param::linear ("drive", "Drive", 0.0f, 30.0f, 0.0f, "dB", 1));
        gate = &add (Param::toggle ("gate", "Drop the quietest", false));
        smooth = &add (Param::toggle ("smooth", "Smooth", false));
        tone = &add (Param::logarithmic ("tone", "Tone", 400.0f, 20000.0f, 20000.0f, "Hz"));
        mix = &add (Param::percent ("mix", "Mix", 1.0f));
    }

    std::vector<Page> panel() override
    {
        // One turn of a sine, as it leaves here
        auto g = curveGraph ([this] (float x)
        {
            const auto held = juce::jlimit (4.0f, 200.0f, speed->natural() / 110.0f);
            return 0.5f + 0.45f * step (std::sin (twoPi * std::floor (x * held) / held));
        }, { "bits", "speed", "gate" }, "speed", "bits", true);
        return { { "Bit Crusher", { { { "Bit Crusher", 1.0f,
            { { { "bits", "Bits" }, { "speed", "Sample rate" }, { "jitter", "Jitter" }, { "drive", "Drive" }, { "tone", "Tone" }, { "mix", "Mix" } },
              { { "gate", "Drop the quietest" }, { "smooth", "Smooth" } } }, g } } } } };
    }

    std::vector<FactoryPreset> factoryPresets() const override
    {
        return { { "Early Sampler", { { "bits", 12 }, { "speed", 26000 }, { "tone", 11000 }, { "smooth", 1 } } },
                 { "Eight Bits", { { "bits", 8 }, { "speed", 22000 } } },
                 { "Hand-held Game", { { "bits", 4 }, { "speed", 12000 }, { "drive", 4 } } },
                 { "Telephone Answerer", { { "bits", 6 }, { "speed", 7000 }, { "tone", 2800 }, { "jitter", 0.1f } } },
                 { "Broken Radio", { { "bits", 5 }, { "speed", 3500 }, { "jitter", 0.7f }, { "gate", 1 } } },
                 { "Bells From Nowhere", { { "bits", 12 }, { "speed", 1900 }, { "mix", 0.5f } } },
                 { "One Bit", { { "bits", 1 }, { "speed", 30000 }, { "tone", 4000 }, { "gate", 1 }, { "drive", 6 } } },
                 { "A Little Dust", { { "bits", 9 }, { "speed", 16000 }, { "mix", 0.3f } } } };
    }

    void prepareToPlay (double sr, int) override
    {
        b.prepare (sr, bits->natural()); v.prepare (sr, speed->natural()); j.prepare (sr, jitter->get());
        dr.prepare (sr, juce::Decibels::decibelsToGain (drive->natural())); m.prepare (sr, mix->get());
        reset();
    }
    void reset() override
    {
        turn = 1.0f; next = 1.0f; seed = 9;
        for (auto& s : sides) s = {};
        for (auto& f : filters) f.clear();
        toneWas = -1.0f;
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        const auto sr = (float) getSampleRate();
        b.setTargetValue (bits->natural()); v.setTargetValue (speed->natural()); j.setTargetValue (jitter->get());
        dr.setTargetValue (juce::Decibels::decibelsToGain (drive->natural())); m.setTargetValue (mix->get());
        if (toneWas != tone->natural()) { toneWas = tone->natural(); for (auto& f : filters) f.set (Biquad::lowPass, toneWas, 0.707f, 0.0f, sr); }
        const auto isSmooth = smooth->isOn(), isGated = gate->isOn(), isOpen = toneWas > 19500.0f;
        float* out[] { buffer.getWritePointer (0), buffer.getWritePointer (1) };
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const auto levels = std::exp2 (b.getNextValue() - 1.0f), every = juce::jmin (1.0f, v.getNextValue() / sr), shaky = j.getNextValue(), gain = dr.getNextValue(), w = m.getNextValue();
            turn += every;
            const auto takes = turn >= next;
            if (takes)
            {
                turn -= next;
                seed = seed * 1664525u + 1013904223u;
                next = 1.0f + 0.9f * shaky * ((float) (seed >> 8) / 8388608.0f - 1.0f);
            }
            for (size_t ch = 0; ch < 2; ++ch)
            {
                auto& s = sides[ch];
                const auto x = out[ch][i];
                if (takes) { s.before = s.held; s.held = quantize (gain > 1.001f ? std::tanh (gain * x) : x, levels, isGated); }
                // Smooth joins the samples with lines instead of steps, as a gentler converter would
                auto wet = isSmooth ? s.before + (s.held - s.before) * juce::jmin (1.0f, turn / next) : s.held;
                if (! isOpen) wet = filters[ch].tick (0, wet);
                out[ch][i] = x + w * (wet - x);
            }
        }
    }

private:
    static float quantize (float x, float levels, bool gated)
    {
        x = juce::jlimit (-1.0f, 1.0f, x);
        // Between steps rather than on them there is no silence: with one bit everything is loud. Dropped, the quietest is nothing.
        if (gated && std::abs (x) * levels < 0.5f) return 0.0f;
        if (levels < 2.0f && ! gated) return std::abs (x) < 1.0e-4f ? 0.0f : (x > 0.0f ? 0.5f : -0.5f);
        return std::round (x * levels) / levels;
    }
    float step (float x) const { return quantize (x, std::exp2 (bits->natural() - 1.0f), gate->isOn()); }

    Param *bits, *speed, *jitter, *drive, *gate, *smooth, *tone, *mix;
    Smooth b, v, j, dr, m;
    struct Side { float held = 0.0f, before = 0.0f; };
    std::array<Side, 2> sides;
    Biquad filters[2];
    float turn = 1.0f, next = 1.0f, toneWas = -1.0f;
    juce::uint32 seed = 9;
};

//==============================================================================
/** Two signals from one, a quarter of a turn apart at every pitch, from two rows of allpasses (Olli Niemitalo's numbers). */
struct Quadrature
{
    struct Row
    {
        double x1[4] {}, x2[4] {}, y1[4] {}, y2[4] {};
        double tick (double x, const double* a)
        {
            for (int i = 0; i < 4; ++i)
            {
                const auto y = a[i] * a[i] * (x + y2[i]) - x2[i];
                x2[i] = x1[i]; x1[i] = x; y2[i] = y1[i]; y1[i] = y;
                x = y;
            }
            return x;
        }
    };
    Row one, two;
    double late = 0.0;
    void clear() { *this = {}; }
    std::pair<float, float> tick (float x)
    {
        static constexpr double a[] { 0.6923878, 0.9360654322959, 0.9882295226860, 0.9987488452737 }, b[] { 0.4021921162426, 0.8561710882420, 0.9722909545651, 0.9952884791278 };
        const auto in = std::abs (x) < 1.0e-15f ? 0.0 : (double) x;
        const auto p = one.tick (in, a);
        const std::pair<float, float> both { (float) late, (float) two.tick (in, b) };
        late = p;
        return both;
    }
};

class Shifter final : public Module
{
public:
    enum Mode { up, down, bothWays, ring };
    Shifter() : Module ({ "shifter", "Frequency Shifter", "Moves every overtone by the same amount, or rings it with a tone", 0xffff9b7a, false, "Shift" })
    {
        mode = &add (Param::choice ("mode", "What it does", { "Shift up", "Shift down", "Up left, down right", "Ring modulator" }, up));
        hz = &add (Param::logarithmic ("hz", "Frequency", 0.1f, 5000.0f, 4.0f, "Hz"));
        lfoRate = &add (Param::logarithmic ("lfoRate", "Sweep speed", 0.02f, 12.0f, 0.3f, "Hz"));
        lfoDepth = &add (Param::percent ("lfoDepth", "Sweep", 0.0f));
        square = &add (Param::percent ("square", "Edge", 0.0f));
        delay = &add (Param::logarithmic ("delay", "Echo time", 5.0f, 1000.0f, 120.0f, "ms"));
        follow = &add (Param::choice ("follow", "Follow tempo", noteNames(), 0));
        feedback = &add (Param::percent ("feedback", "Feedback", 0.0f));
        mix = &add (Param::percent ("mix", "Mix", 0.5f));
    }

    std::vector<Page> panel() override
    {
        // Where the first eight overtones of an A go
        Graph g;
        g.type = Graph::Type::picture;
        g.watched = { "mode", "hz", "square" };
        g.live = true;
        g.dragX = "hz"; g.dragY = "mix";
        g.picture = [this] (juce::Graphics& to, juce::Rectangle<float> r)
        {
            r = r.reduced (10.0f, 6.0f);
            const auto x = [&] (float f) { return r.getX() + r.getWidth() * juce::jlimit (0.0f, 1.0f, std::log2 (juce::jmax (20.0f, std::abs (f)) / 20.0f) / 9.0f); };
            const auto line = [&] (float f, float tall, juce::Colour c) { to.setColour (c); to.fillRect (juce::Rectangle<float> (2.5f, r.getHeight() * tall).withPosition (x (f) - 1.0f, r.getBottom() - r.getHeight() * tall)); };
            const auto by = shown.load(); const auto now = mode->choiceIndex();
            for (int n = 1; n <= 8; ++n)
            {
                const auto f = 110.0f * (float) n, tall = 0.9f / std::sqrt ((float) n);
                line (f, tall, juce::Colours::white.withAlpha (0.16f));
                if (now != down) line (f + by, tall * (now >= bothWays ? 0.7f : 1.0f), juce::Colour (info.accent));
                if (now != up) line (f - by, tall * (now >= bothWays ? 0.7f : 1.0f), juce::Colour (info.accent).withAlpha (0.7f));
            }
        };
        return { { "Frequency Shifter", { { { "An A's overtones, and where they go", 1.0f,
            { { { "hz", "Frequency" }, { "lfoRate", "Sweep speed" }, { "lfoDepth", "Sweep" }, { "square", "Edge", {}, "mode", ring }, { "delay", "Echo" }, { "feedback", "Feedback" }, { "mix", "Mix" } },
              { { "mode", "" }, { "follow", "Echo's tempo" } } }, g } } } } };
    }

    std::vector<FactoryPreset> factoryPresets() const override
    {
        return { { "Slow Rotation", { { "mode", bothWays }, { "hz", 0.4f }, { "mix", 0.5f } } },
                 { "Always Rising", { { "hz", 1.2f }, { "feedback", 0.75f }, { "delay", 12 } } },
                 { "Always Falling", { { "mode", down }, { "hz", 1.2f }, { "feedback", 0.75f }, { "delay", 12 } } },
                 { "Echoes That Climb", { { "hz", 35 }, { "feedback", 0.65f }, { "delay", 300 }, { "mix", 0.4f } } },
                 { "Echoes That Sink", { { "mode", down }, { "hz", 22 }, { "feedback", 0.7f }, { "delay", 420 }, { "mix", 0.4f } } },
                 { "Bell Ring", { { "mode", ring }, { "hz", 440 }, { "mix", 0.6f } } },
                 { "Robot Voice", { { "mode", ring }, { "hz", 55 }, { "square", 0.6f }, { "mix", 0.8f } } },
                 { "Out Of Tune World", { { "hz", 80 }, { "mix", 1 } } },
                 { "Alien Sweep", { { "mode", ring }, { "hz", 300 }, { "lfoDepth", 0.7f }, { "lfoRate", 0.15f }, { "mix", 0.7f } } },
                 { "Trembling", { { "mode", ring }, { "hz", 6 }, { "mix", 0.7f } } } };
    }

    void prepareToPlay (double sr, int) override
    {
        for (auto& l : lines) l.prepare ((int) (sr * 2.1));
        f.prepare (sr, std::log2 (hz->natural()), 0.05); fb.prepare (sr, feedback->get()); m.prepare (sr, mix->get()); e.prepare (sr, square->get());
        t.prepare (sr, echoMs(), 0.2);
        for (int i = 0; i < 4; ++i) use[i].prepare (sr, mode->choiceIndex() == i ? 1.0f : 0.0f);
        reset();
    }
    void reset() override { for (auto& l : lines) l.clear(); for (auto& h : halves) h.clear(); turn = lfo = 0.0; back[0] = back[1] = 0.0f; for (auto& o : low) o.z = 0.0f; }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        const auto sr = getSampleRate();
        f.setTargetValue (std::log2 (hz->natural())); fb.setTargetValue (feedback->get()); m.setTargetValue (mix->get()); e.setTargetValue (square->get()); t.setTargetValue (echoMs());
        for (int i = 0; i < 4; ++i) use[i].setTargetValue (mode->choiceIndex() == i ? 1.0f : 0.0f);
        for (auto& o : low) o.setCutoff (30.0f, sr);
        const auto sweep = lfoRate->natural() / sr;
        float* out[] { buffer.getWritePointer (0), buffer.getWritePointer (1) };
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            lfo += sweep; lfo -= std::floor (lfo);
            const auto by = std::exp2 (f.getNextValue() + 3.0f * lfoDepth->get() * (float) std::sin (juce::MathConstants<double>::twoPi * lfo));
            turn += by / sr; turn -= std::floor (turn);
            if ((i & 63) == 0) shown = by;
            const auto c = (float) std::cos (juce::MathConstants<double>::twoPi * turn), s = (float) std::sin (juce::MathConstants<double>::twoPi * turn);
            const auto again = 0.95f * fb.getNextValue(), w = m.getNextValue(), edge = e.getNextValue(), at = t.getNextValue() * 0.001f * (float) sr;
            float share[4]; for (int k = 0; k < 4; ++k) share[k] = use[k].getNextValue();
            const auto hard = 1.0f + 12.0f * edge * edge, tone = std::tanh (hard * c) / std::tanh (hard);
            for (size_t ch = 0; ch < 2; ++ch)
            {
                const auto x = out[ch][i], in = x + back[ch];
                const auto [p, q] = halves[ch].tick (in);
                const auto higher = p * c + q * s, lower = p * c - q * s;
                const auto wet = share[up] * higher + share[down] * lower + share[bothWays] * (ch == 0 ? higher : lower) + share[ring] * 1.3f * in * tone;
                lines[ch].write (wet);
                const auto echo = lines[ch].smoothAt (juce::jmax (1.0f, at));
                back[ch] = std::tanh (again * (echo - low[ch].low (echo)));
                const MixGains g (w);
                out[ch][i] = x * g.dry + wet * g.wet;
            }
        }
    }

private:
    float echoMs() const
    {
        const auto beats = noteBeats (follow->choiceIndex());
        return beats <= 0.0 ? delay->natural() : (float) juce::jlimit (5.0, 2000.0, beats * 60000.0 / juce::jmax (1.0, clock.tempo.load (std::memory_order_relaxed)));
    }

    Param *mode, *hz, *lfoRate, *lfoDepth, *square, *delay, *follow, *feedback, *mix;
    Line lines[2];
    Quadrature halves[2];
    OnePole low[2];
    Smooth f, fb, m, e, t, use[4];
    double turn = 0.0, lfo = 0.0;
    float back[2] {};
    std::atomic<float> shown { 4.0f };
};
} // namespace

std::unique_ptr<Module> createFlanger() { return std::make_unique<Flanger>(); }
std::unique_ptr<Module> createCrusher() { return std::make_unique<Crusher>(); }
std::unique_ptr<Module> createShifter() { return std::make_unique<Shifter>(); }

} // namespace ek
