#include "Effects.h"
#include "EffectTools.h"
#include <juce_dsp/juce_dsp.h>

// The tape machine and the amplifier, with the same rules as the effects in Effects.cpp

namespace ek
{
namespace
{
using namespace tools;

//==============================================================================
/** Tape as a magnetic material: the Jiles-Atherton model, in the form that J. Chowdhury gives in "Real-time
    physical modelling for analog tape machines" (DAFx 2019). What is on the tape depends on what was there before,
    so going up and coming down take different ways, which no fixed curve does. The code and the numbers are ours. */
struct Magnet
{
    float shape = 0.3f, width = 0.2f, give = 0.5f; // how soon it is full, how much it holds on, how much springs back
    float field = 0.0f, tape = 0.0f, was = 0.0f;   // the field, what is on the tape, and how fast the field changed

    void clear() { field = tape = was = 0.0f; }

    static void langevin (float q, float& value, float& slope)
    {
        if (std::abs (q) < 0.05f) { value = q / 3.0f; slope = 1.0f / 3.0f - q * q / 15.0f; return; }
        const auto coth = 1.0f / std::tanh (q);
        value = coth - 1.0f / q;
        slope = 1.0f / (q * q) - coth * coth + 1.0f;
    }

    /** How much the tape changes for a change of the field. */
    float follow (float h, float m, float dh) const
    {
        constexpr float pull = 0.0016f; // how much the tape adds to the field
        float value, slope;
        langevin ((h + pull * m) / shape, value, slope);
        const auto apart = value - m;
        const auto way = dh >= 0.0f ? 1.0f : -1.0f;
        const auto stuck = way * apart > 0.0f ? (1.0f - give) * apart / ((1.0f - give) * way * width - pull * apart) : 0.0f;
        return (juce::jmax (0.0f, stuck) + give * slope / shape) * dh / (1.0f - give * pull * slope / shape);
    }

    float next (float h)
    {
        // Heun's method: a step, and then again from halfway between both ends
        const auto dh = h - field;
        const auto a = follow (field, tape, dh), b = follow (h, juce::jlimit (-1.0f, 1.0f, tape + a), dh);
        tape = juce::jlimit (-1.0f, 1.0f, tape + 0.5f * (a + b));
        field = h;
        return tape;
    }

    void set (float bias)
    {
        // Enough bias shakes the tape free, so that it follows; too little leaves it holding on
        width = 0.55f * std::pow (0.06f, bias);
        give = 0.08f + 0.87f * bias;
        shape = 0.32f;
    }

    /** What makes it as loud after the tape as before, from how a tone of a usual loudness comes out. */
    static float makeUp (float gain, float bias)
    {
        Magnet m;
        m.set (bias);
        constexpr int turn = 32;
        double power = 0;
        for (int i = 0; i < turn * 2; ++i)
        {
            const auto y = m.next (0.16f * gain * std::sin (twoPi * (float) i / (float) turn));
            if (i >= turn) power += y * y;
        }
        return juce::jlimit (0.05f, 20.0f, 0.16f / std::sqrt (2.0f * (float) (power / turn) + 1.0e-6f));
    }
};

class Tape final : public Module
{
public:
    Tape() : Module ({ "tape", "Tape", "The warmth and the wobble of a tape machine", 0xffd9a066 })
    {
        drive = &add (Param::linear ("drive", "Drive", -12.0f, 24.0f, 3.0f, "dB", 1));
        bias = &add (Param::percent ("bias", "Bias", 0.65f));
        speed = &add (Param::choice ("speed", "Speed", { "Cassette", "3 3/4 ips", "7 1/2 ips", "15 ips", "30 ips" }, 3));
        wow = &add (Param::percent ("wow", "Wow", 0.12f));
        flutter = &add (Param::percent ("flutter", "Flutter", 0.12f));
        wear = &add (Param::percent ("wear", "Wear", 0.0f));
        hiss = &add (Param::percent ("hiss", "Hiss", 0.0f));
        level = &add (Param::linear ("level", "Level", -18.0f, 12.0f, 0.0f, "dB", 1));
        mix = &add (Param::percent ("mix", "Mix", 1.0f));
    }

    std::vector<Page> panel() override
    {
        // One turn of a tone, up and down again: the way there and the way back are apart
        Graph g;
        g.type = Graph::Type::picture;
        g.watched = { "drive", "bias" };
        g.dragX = "drive"; g.dragY = "bias";
        g.picture = [this] (juce::Graphics& to, juce::Rectangle<float> r)
        {
            r = r.reduced (10.0f, 8.0f);
            to.setColour (juce::Colours::white.withAlpha (0.12f));
            to.drawHorizontalLine ((int) r.getCentreY(), r.getX(), r.getRight());
            to.drawVerticalLine ((int) r.getCentreX(), r.getY(), r.getBottom());
            Magnet m;
            m.set (bias->get());
            const auto gain = juce::Decibels::decibelsToGain (drive->natural());
            juce::Path p;
            for (int i = 0; i <= 600; ++i)
            {
                const auto x = std::sin (twoPi * (float) i / 200.0f), y = m.next (0.6f * gain * x);
                const juce::Point<float> at (r.getCentreX() + 0.48f * r.getWidth() * x, r.getCentreY() - 0.48f * r.getHeight() * y);
                if (i == 200) p.startNewSubPath (at); else if (i > 200) p.lineTo (at);
            }
            to.setColour (juce::Colour (info.accent));
            to.strokePath (p, juce::PathStrokeType (2.0f));
        };
        return { { "Tape", { { { "What goes onto the tape, across, and what stays on it", 1.0f,
            { { { "speed", "Speed" }, { "drive", "Drive" }, { "bias", "Bias" }, { "wear", "Wear" } },
              { { "wow", "Wow" }, { "flutter", "Flutter" }, { "hiss", "Hiss" }, { "level", "Level" }, { "mix", "Mix" } } }, g } } } } };
    }

    std::vector<FactoryPreset> factoryPresets() const override
    {
        return { { "Gentle Glue", { { "drive", 2 }, { "bias", 0.8f }, { "speed", 4 }, { "wow", 0 }, { "flutter", 0.04f } } },
                 { "Warm 15 ips", { { "drive", 7 }, { "bias", 0.65f }, { "speed", 3 }, { "wow", 0.08f }, { "flutter", 0.1f } } },
                 { "Hot Tape", { { "drive", 16 }, { "bias", 0.55f }, { "speed", 3 }, { "wow", 0.05f }, { "flutter", 0.08f }, { "level", -1 } } },
                 { "Crushed", { { "drive", 24 }, { "bias", 0.35f }, { "speed", 2 }, { "wow", 0.05f }, { "flutter", 0.15f }, { "level", -3 } } },
                 { "Old Home Recorder", { { "drive", 8 }, { "bias", 0.4f }, { "speed", 1 }, { "wow", 0.35f }, { "flutter", 0.3f }, { "wear", 0.25f }, { "hiss", 0.25f } } },
                 { "Worn Cassette", { { "drive", 9 }, { "bias", 0.45f }, { "speed", 0 }, { "wow", 0.5f }, { "flutter", 0.45f }, { "wear", 0.6f }, { "hiss", 0.4f } } },
                 { "Seasick", { { "drive", 4 }, { "speed", 2 }, { "wow", 1 }, { "flutter", 0.2f } } },
                 { "Too Little Bias", { { "drive", 5 }, { "bias", 0.0f }, { "speed", 2 }, { "wow", 0.1f }, { "flutter", 0.2f } } },
                 { "Tape Chorus", { { "drive", 3 }, { "speed", 3 }, { "wow", 0.7f }, { "flutter", 0.3f }, { "mix", 0.5f } } } };
    }

    void prepareToPlay (double sr, int maxBlock) override
    {
        oversampler.initProcessing ((size_t) maxBlock);
        dry.setSize (2, maxBlock);
        gain.prepare (sr * 2.0, juce::Decibels::decibelsToGain (drive->natural()));
        up.prepare (sr * 2.0, 1.0f);
        steady = -1.0f;
        settle (true);
        out.prepare (sr, level->natural()); m.prepare (sr, mix->get()); noise.prepare (sr, hissGain());
        wows.prepare (sr, wow->get(), 0.4); flutters.prepare (sr, flutter->get(), 0.4); wears.prepare (sr, wear->get(), 0.2);
        for (auto& l : lines) l.prepare ((int) (sr * 0.03));
        for (auto& l : dryLines) l.prepare ((int) (sr * 0.03));
        tuneHead (1.0f);
        reset();
    }

    void reset() override
    {
        for (auto& x : magnets) x.clear();
        for (auto& l : lines) l.clear();
        for (auto& l : dryLines) l.clear();
        for (auto& f : { &bump, &loss, &loss2 }) f->clear();
        for (auto& f : dc) f.z = 0.0f;
        for (auto& f : hissLow) f.z = 0.0f;
        for (auto& f : hissHigh) f.z = 0.0f;
        dip = dipGoal = 0.0f;
        oversampler.reset();
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        const auto n = buffer.getNumSamples();
        const auto sr = (float) getSampleRate();
        for (int ch = 0; ch < 2; ++ch) dry.copyFrom (ch, 0, buffer, ch, 0, n);
        settle (false);
        out.setTargetValue (level->natural()); m.setTargetValue (mix->get()); noise.setTargetValue (hissGain());
        wows.setTargetValue (wow->get()); flutters.setTargetValue (flutter->get()); wears.setTargetValue (wear->get());
        for (auto& f : dc) f.setCutoff (8.0f, sr);
        for (auto& f : hissLow) f.setCutoff (9000.0f, sr);
        for (auto& f : hissHigh) f.setCutoff (900.0f, sr);

        juce::dsp::AudioBlock<float> block (buffer.getArrayOfWritePointers(), 2, (size_t) n);
        auto big = oversampler.processSamplesUp (block);
        float* sides[] { big.getChannelPointer (0), big.getChannelPointer (1) };
        for (size_t i = 0; i < big.getNumSamples(); ++i)
        {
            const auto g = gain.getNextValue(), u = up.getNextValue();
            for (int ch = 0; ch < 2; ++ch) sides[ch][i] = magnets[ch].next (sides[ch][i] * g) * u;
        }
        oversampler.processSamplesDown (block);

        tuneHead (1.0f - std::exp (-(float) n / (0.03f * sr)));
        auto* l = buffer.getWritePointer (0);
        auto* r = buffer.getWritePointer (1);
        for (int i = 0; i < n; ++i)
        {
            const auto worn = wears.getNextValue();
            // Where the tape has lost its coating it is duller and quieter for a moment
            if (--dipLeft <= 0)
            {
                dipLeft = (int) (sr * (0.03f + 0.25f * random()));
                dipGoal = random() < 0.45f ? random() * random() : 0.0f;
            }
            dip += (dipGoal * worn - dip) * 40.0f / sr;

            // The speed drifts slowly (wow) and shakes fast (flutter)
            wowPhase += (0.55f + 0.25f * drift) / sr; wowPhase -= std::floor (wowPhase);
            flutterPhase += 6.3f / sr; flutterPhase -= std::floor (flutterPhase);
            flutterPhase2 += 14.7f / sr; flutterPhase2 -= std::floor (flutterPhase2);
            drift += (random() * 2.0f - 1.0f - drift) * 1.5f / sr;
            const auto deepWow = wows.getNextValue(), deepFlutter = flutters.getNextValue();
            const auto w = deepWow * deepWow * 0.0042f, f = deepFlutter * deepFlutter * 0.00016f;
            const auto usual = (w * 1.1f + f * 1.6f) * sr + 3.0f;
            const auto at = usual + sr * (w * std::sin (twoPi * wowPhase)
                                          + f * (std::sin (twoPi * flutterPhase) + 0.5f * std::sin (twoPi * flutterPhase2)));
            const auto hs = noise.getNextValue();
            const auto loud = juce::Decibels::decibelsToGain (out.getNextValue()) * (1.0f - 0.7f * dip);
            const auto w1 = m.getNextValue();
            for (int ch = 0; ch < 2; ++ch)
            {
                auto* x = ch == 0 ? l : r;
                auto y = dc[ch].high (x[i]);
                if (hs > 0.0f) y += hs * hissHigh[ch].high (hissLow[ch].low (random() * 2.0f - 1.0f));
                lines[ch].write (y);
                y = smoothAt (lines[ch], at + (ch == 1 ? dip * 0.00004f * sr : 0.0f));
                y = loss2.tick (ch, loss.tick (ch, bump.tick (ch, y)));
                // The dry sound waits as long as the tape does, or both together would be hollow
                dryLines[ch].write (dry.getSample (ch, i));
                x[i] = (1.0f - w1) * dryLines[ch].at (usual) + w1 * y * loud;
            }
        }
    }

private:
    float random() { seed = seed * 1664525u + 1013904223u; return (float) (seed >> 8) / 16777216.0f; }
    float hissGain() const { const auto h = hiss->get(); return h <= 0.0f ? 0.0f : juce::Decibels::decibelsToGain (-72.0f + 34.0f * h); }

    /** Between four points, so that the highs stay while the speed changes. */
    static float smoothAt (const Line& line, float delay)
    {
        const auto i = (int) delay;
        const auto f = delay - (float) i;
        const auto a = line.at (i - 1), b = line.at (i), c = line.at (i + 1), d = line.at (i + 2);
        return b + 0.5f * f * (c - a + f * (2.0f * a - 5.0f * b + 4.0f * c - d + f * (3.0f * (b - c) + d - a)));
    }

    void settle (bool now)
    {
        const auto g = juce::Decibels::decibelsToGain (drive->natural()), b = bias->get();
        gain.setTargetValue (g);
        if (g * 1000.0f + b != steady)
        {
            steady = g * 1000.0f + b;
            for (auto& x : magnets) x.set (b);
            const auto u = Magnet::makeUp (g, b);
            if (now) { gain.setCurrentAndTargetValue (g); up.setCurrentAndTargetValue (u); } else up.setTargetValue (u);
        }
    }

    /** The head: a bump in the lows and a loss of highs, both lower for a slower tape. */
    void tuneHead (float amount)
    {
        static constexpr float bumps[] { 55.0f, 45.0f, 55.0f, 75.0f, 110.0f }, tops[] { 6500.0f, 8000.0f, 12500.0f, 17500.0f, 21500.0f },
                               lifts[] { 2.5f, 3.0f, 2.8f, 2.2f, 1.5f };
        const auto s = (size_t) juce::jlimit (0, 4, speed->choiceIndex());
        const auto top = tops[s] * std::pow (0.3f, wear->get()) * (1.15f - 0.3f * bias->get());
        bumpHz += (bumps[s] - bumpHz) * amount;
        topHz += (top - topHz) * amount;
        lift += (lifts[s] - lift) * amount;
        const auto sr = getSampleRate();
        bump.set (Biquad::peak, bumpHz, 0.9f, lift, sr);
        loss.set (Biquad::lowPass, juce::jmin (topHz, (float) sr * 0.44f), 0.62f, 0.0f, sr);
        loss2.set (Biquad::highShelf, juce::jmin (topHz * 0.45f, (float) sr * 0.4f), 0.6f, -1.5f, sr);
    }

    Param *drive, *bias, *speed, *wow, *flutter, *wear, *hiss, *level, *mix;
    juce::dsp::Oversampling<float> oversampler { 2, 1, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, false };
    juce::AudioBuffer<float> dry;
    Magnet magnets[2];
    Line lines[2], dryLines[2];
    Biquad bump, loss, loss2;
    OnePole dc[2], hissLow[2], hissHigh[2];
    Smooth gain, up, out, m, noise, wows, flutters, wears;
    float steady = -1.0f, bumpHz = 75.0f, topHz = 17500.0f, lift = 2.0f;
    float wowPhase = 0.0f, flutterPhase = 0.0f, flutterPhase2 = 0.0f, drift = 0.0f, dip = 0.0f, dipGoal = 0.0f;
    int dipLeft = 0;
    juce::uint32 seed = 7;
};

//==============================================================================
/** A guitar or bass amplifier: two tube stages with tone controls between them, a power stage whose supply gives way
    under load, and a loudspeaker in a cabinet. */
class Amplifier final : public Module
{
public:
    Amplifier() : Module ({ "amp", "Amplifier", "Guitar and bass amplifiers with their cabinets", 0xffe0813c, false, "Amp" })
    {
        model = &add (Param::choice ("model", "Amplifier", { "Clean", "Tweed", "British", "Lead", "Bass", "Acoustic" }, 0));
        gain = &add (Param::percent ("gain", "Gain", 0.4f));
        bass = &add (Param::percent ("bass", "Bass", 0.5f));
        middle = &add (Param::percent ("middle", "Middle", 0.5f));
        treble = &add (Param::percent ("treble", "Treble", 0.5f));
        presence = &add (Param::percent ("presence", "Presence", 0.4f));
        power = &add (Param::percent ("power", "Power", 0.35f));
        sag = &add (Param::percent ("sag", "Sag", 0.3f));
        gate = &add (Param::percent ("gate", "Gate", 0.0f));
        cabinet = &add (Param::choice ("cabinet", "Cabinet", { "None", "Small combo", "Open 1x12", "Open 2x12", "Closed 4x12", "Bass 1x15", "Bass 8x10" }, 2));
        place = &add (Param::percent ("place", "Microphone", 0.35f));
        level = &add (Param::linear ("level", "Level", -24.0f, 12.0f, 0.0f, "dB", 1));
    }

    std::vector<Page> panel() override
    {
        auto response = [this] (float x)
        {
            constexpr double sr = 96000.0;
            Filters f;
            f.set (values(), sr);
            const auto db = juce::Decibels::gainToDecibels (f.magnitude (30.0f * std::pow (400.0f, x), sr), -60.0f);
            return juce::jlimit (0.0f, 1.0f, 0.62f + db / 60.0f);
        };
        return { { "Amplifier", {
            { { "Amplifier", 1.0f, { { { "model", "" }, { "gain", "Gain" }, { "bass", "Bass" }, { "middle", "Middle" }, { "treble", "Treble" }, { "presence", "Presence" } } },
                curveGraph (response, { "model", "bass", "middle", "treble", "presence", "cabinet", "place" }) } },
            { { "Power", 1.0f, { { { "power", "Power" }, { "sag", "Sag" }, { "gate", "Gate" } } } },
              { "Loudspeaker", 1.0f, { { { "cabinet", "" }, { "place", "Mic to edge" }, { "level", "Level" } } } } } } } };
    }

    std::vector<FactoryPreset> factoryPresets() const override
    {
        enum { clean, tweed, british, lead, bassAmp, acoustic };
        enum { none, small, open1, open2, closed4, fifteen, eightTen };
        return { { "Sparkling Clean", { { "model", clean }, { "gain", 0.25f }, { "middle", 0.4f }, { "treble", 0.65f }, { "power", 0.2f }, { "cabinet", open2 } } },
                 { "Warm Jazz", { { "model", clean }, { "gain", 0.3f }, { "bass", 0.6f }, { "treble", 0.2f }, { "presence", 0.1f }, { "cabinet", open1 }, { "place", 0.7f } } },
                 { "Edge of Breakup", { { "model", tweed }, { "gain", 0.45f }, { "power", 0.45f }, { "sag", 0.5f }, { "cabinet", open1 } } },
                 { "Cranked Tweed", { { "model", tweed }, { "gain", 0.85f }, { "power", 0.7f }, { "sag", 0.7f }, { "cabinet", open1 }, { "level", -3 } } },
                 { "British Crunch", { { "model", british }, { "gain", 0.5f }, { "middle", 0.65f }, { "treble", 0.6f }, { "power", 0.5f }, { "cabinet", closed4 } } },
                 { "Classic Rock Lead", { { "model", british }, { "gain", 0.8f }, { "middle", 0.75f }, { "power", 0.6f }, { "cabinet", closed4 }, { "level", -2 } } },
                 { "Singing Lead", { { "model", lead }, { "gain", 0.65f }, { "middle", 0.7f }, { "treble", 0.45f }, { "power", 0.4f }, { "gate", 0.2f }, { "cabinet", closed4 }, { "place", 0.5f }, { "level", -3 } } },
                 { "Tight Metal", { { "model", lead }, { "gain", 0.85f }, { "bass", 0.65f }, { "middle", 0.25f }, { "treble", 0.65f }, { "presence", 0.6f }, { "power", 0.25f }, { "sag", 0.05f }, { "gate", 0.45f }, { "cabinet", closed4 }, { "level", -4 } } },
                 { "Bedroom Practice", { { "model", british }, { "gain", 0.55f }, { "bass", 0.35f }, { "cabinet", small }, { "place", 0.2f } } },
                 { "Round Bass", { { "model", bassAmp }, { "gain", 0.3f }, { "bass", 0.6f }, { "treble", 0.35f }, { "cabinet", fifteen } } },
                 { "Driven Bass", { { "model", bassAmp }, { "gain", 0.75f }, { "middle", 0.65f }, { "power", 0.55f }, { "cabinet", eightTen }, { "level", -2 } } },
                 { "Studio Acoustic", { { "model", acoustic }, { "gain", 0.2f }, { "power", 0.0f }, { "sag", 0.0f }, { "cabinet", none } } },
                 { "Driven Organ", { { "model", tweed }, { "gain", 0.6f }, { "treble", 0.4f }, { "power", 0.5f }, { "cabinet", open2 }, { "place", 0.6f }, { "level", -2 } } } };
    }

    void prepareToPlay (double sr, int maxBlock) override
    {
        oversampler.initProcessing ((size_t) maxBlock);
        now = values();
        filters.set (now, sr);
        first.prepare (sr, now.gain); second.prepare (sr, power->get()); sags.prepare (sr, sag->get());
        gates.prepare (sr, gate->get()); out.prepare (sr, loudness()); fade.prepare (sr, 1.0f, 0.012);
        reset();
    }

    void reset() override
    {
        filters.clear();
        for (auto& f : dcA) f.z = 0.0f;
        for (auto& f : dcB) f.z = 0.0f;
        for (auto& f : grid) f = 0.0f;
        oversampler.reset();
        load = heard = 0.0f;
        open = 1.0f;
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        const auto n = buffer.getNumSamples();
        const auto sr = getSampleRate();
        // Another amplifier or cabinet is another circuit: it is quiet for a moment while they are swapped
        const auto wanted = values();
        if ((wanted.model != now.model || wanted.cabinet != now.cabinet) && fade.getTargetValue() == 1.0f) fade.setTargetValue (0.0f);
        if (fade.getTargetValue() == 0.0f && ! fade.isSmoothing())
        {
            now.model = wanted.model; now.cabinet = wanted.cabinet;
            filters.clear();
            fade.setTargetValue (1.0f);
        }
        const auto amount = 1.0f - std::exp (-(float) n / (0.03f * (float) sr));
        for (auto [a, b] : { std::pair (&now.bass, wanted.bass), { &now.middle, wanted.middle }, { &now.treble, wanted.treble }, { &now.presence, wanted.presence }, { &now.place, wanted.place } })
            *a += (b - *a) * amount;
        filters.set (now, sr);
        const auto& c = circuits[(size_t) now.model];
        first.setTargetValue (gain->get()); second.setTargetValue (power->get()); sags.setTargetValue (sag->get());
        gates.setTargetValue (gate->get()); out.setTargetValue (loudness());
        for (auto& f : dcA) f.setCutoff (18.0f, sr);
        for (auto& f : dcB) f.setCutoff (12.0f, sr);

        const auto fall = 1.0f - std::exp (-1.0f / (0.03f * (float) sr)), closing = 1.0f - std::exp (-1.0f / (0.06f * (float) sr)), opening = 1.0f - std::exp (-1.0f / (0.001f * (float) sr));
        auto* l = buffer.getWritePointer (0);
        auto* r = buffer.getWritePointer (1);
        // The gate, and the highs that a pick-up's cable keeps, before any gain
        for (int i = 0; i < n; ++i)
        {
            const auto peak = juce::jmax (std::abs (l[i]), std::abs (r[i]));
            heard = peak > heard ? peak : heard + (peak - heard) * fall;
            const auto g = gates.getNextValue();
            const auto from = g <= 0.0f ? 0.0f : 0.0004f * std::pow (60.0f, g);
            const auto goal = heard >= from ? 1.0f : juce::square (heard / from);
            open += (goal - open) * (goal > open ? opening : closing);
            const auto push = std::pow (10.0f, (c.least + (c.most - c.least) * first.getNextValue()) * 0.05f) * open;
            l[i] = filters.input.tick (0, l[i]) * push;
            r[i] = filters.input.tick (1, r[i]) * push;
        }

        juce::dsp::AudioBlock<float> block (buffer.getArrayOfWritePointers(), 2, (size_t) n);
        auto big = oversampler.processSamplesUp (block);
        for (int ch = 0; ch < 2; ++ch)
        {
            auto* x = big.getChannelPointer ((size_t) ch);
            for (size_t i = 0; i < big.getNumSamples(); ++i)
            {
                // Driven hard, a tube's grid charges up and moves where it rests, so the sound blooms and then cleans up
                const auto in = x[i] - grid[ch];
                grid[ch] += (juce::jmax (0.0f, in - 1.0f) * 0.22f - grid[ch]) * 0.0006f;
                auto y = tube (in, c.lean);
                if (c.stages > 1) y = tube (-y * c.more, c.lean * 0.7f) * 0.9f;
                x[i] = y;
            }
        }
        oversampler.processSamplesDown (block);

        for (int i = 0; i < n; ++i)
        {
            l[i] = filters.tone (0, dcA[0].high (l[i]));
            r[i] = filters.tone (1, dcA[1].high (r[i]));
            // A loud note pulls the supply down, and it takes a moment to come back
            const auto work = 0.5f * (std::abs (l[i]) + std::abs (r[i]));
            load += (work - load) * (work > load ? 0.004f : 0.0003f) * 48000.0f / (float) sr;
            const auto give = 1.0f / (1.0f + 2.2f * sags.getNextValue() * load);
            const auto p = second.getNextValue();
            const auto push = std::pow (10.0f, (c.powerLeast + 22.0f * p) * 0.05f) * give, back = std::pow (push, -0.72f);
            for (auto* x : { l, r })
            {
                const auto v = x[i] * push;
                x[i] = v / std::sqrt (1.0f + v * v) * back; // a pair pushing and pulling: even on both sides
            }
        }
        for (int i = 0; i < n; ++i)
        {
            const auto g = juce::Decibels::decibelsToGain (out.getNextValue()) * fade.getNextValue();
            l[i] = filters.speaker (0, dcB[0].high (l[i])) * g;
            r[i] = filters.speaker (1, dcB[1].high (r[i])) * g;
        }
    }

private:
    struct Values { int model, cabinet; float gain, bass, middle, treble, presence, place; };
    Values values() const { return { juce::jlimit (0, 5, model->choiceIndex()), juce::jlimit (0, 6, cabinet->choiceIndex()), gain->get(), bass->get(), middle->get(), treble->get(), presence->get(), place->get() }; }

    struct Circuit
    {
        float least, most; // dB before the tubes, for the gain at both ends
        float lean, more; int stages;
        float powerLeast;
        float lowCut;                    // before the gain, which keeps it from turning to mud
        float bassHz, midHz, trebleHz;   // where the tone controls are
        float scoop;                     // dB that the middle is down with everything at noon
        float loud;                      // dB to be as loud as the others
    };
    static constexpr std::array<Circuit, 6> circuits { {
        { -6.0f, 24.0f, 0.12f, 1.0f, 1, -6.0f, 40.0f, 110.0f, 520.0f, 2800.0f, -7.0f, 5.0f },   // Clean
        { 2.0f, 34.0f, 0.3f, 1.0f, 1, -2.0f, 60.0f, 130.0f, 700.0f, 2600.0f, -1.5f, 0.0f },     // Tweed
        { 6.0f, 42.0f, 0.22f, 2.2f, 2, -2.0f, 120.0f, 120.0f, 750.0f, 3000.0f, -3.0f, -3.0f },  // British
        { 16.0f, 58.0f, 0.16f, 4.0f, 2, -4.0f, 160.0f, 110.0f, 620.0f, 3200.0f, -5.0f, -4.0f }, // Lead
        { -4.0f, 32.0f, 0.2f, 1.0f, 1, -4.0f, 22.0f, 75.0f, 450.0f, 2200.0f, -3.0f, 1.0f },     // Bass
        { -10.0f, 8.0f, 0.02f, 1.0f, 1, -12.0f, 30.0f, 120.0f, 900.0f, 5000.0f, 0.0f, 6.0f } } }; // Acoustic

    static float tube (float x, float lean)
    {
        // Rounder on one side than on the other, which gives it even harmonics
        const auto v = x + lean;
        const auto f = [] (float y) { return y > 0.0f ? std::tanh (y) : y / (1.0f - 0.6f * y); };
        return f (v) - f (lean);
    }

    struct Filters
    {
        Biquad input, low, mid, high, air, cut, thump, honk, bite, top, top2;
        bool hasBox = true;

        void clear() { for (auto* f : { &input, &low, &mid, &high, &air, &cut, &thump, &honk, &bite, &top, &top2 }) f->clear(); }

        void set (const Values& v, double sr)
        {
            const auto& c = circuits[(size_t) v.model];
            const auto turn = [] (float x) { return 24.0f * (x - 0.5f); };
            input.set (Biquad::highPass, c.lowCut, 0.6f, 0.0f, sr);
            low.set (Biquad::lowShelf, c.bassHz, 0.7f, turn (v.bass), sr);
            mid.set (Biquad::peak, c.midHz, 0.6f, c.scoop + turn (v.middle) * 0.8f, sr);
            high.set (Biquad::highShelf, c.trebleHz, 0.7f, turn (v.treble), sr);
            air.set (Biquad::highShelf, 3600.0f, 0.8f, 10.0f * v.presence - 2.0f, sr);

            // How each box sounds: where it starts, its thump, its honk, its bite and where it ends
            struct Box { float from, thumpHz, thumpDb, honkHz, honkDb, biteHz, biteDb, to; };
            static constexpr Box boxes[] { {}, { 130, 190, 4, 900, 4, 3000, 4, 4800 }, { 75, 115, 3.5f, 450, -3, 2700, 5, 5200 }, { 70, 105, 3, 420, -3, 3000, 6, 5600 },
                                           { 65, 110, 5, 380, -4, 2400, 5, 4700 }, { 38, 65, 4, 500, -3, 1600, 2, 3200 }, { 45, 80, 3, 350, -2, 2300, 4, 4500 } };
            hasBox = v.cabinet > 0;
            if (! hasBox) return;
            const auto& b = boxes[(size_t) v.cabinet];
            const auto edge = v.place; // away from the middle of the cone it is darker and softer
            cut.set (Biquad::highPass, b.from, 0.8f, 0.0f, sr);
            thump.set (Biquad::peak, b.thumpHz, 1.4f, b.thumpDb, sr);
            honk.set (Biquad::peak, b.honkHz, 0.9f, b.honkDb + 2.0f * edge, sr);
            bite.set (Biquad::peak, b.biteHz * (1.0f - 0.2f * edge), 1.2f, b.biteDb + 3.0f - 9.0f * edge, sr);
            const auto to = b.to * (1.25f - 0.6f * edge);
            top.set (Biquad::lowPass, to, 1.1f, 0.0f, sr);
            top2.set (Biquad::lowPass, to * 1.15f, 0.6f, 0.0f, sr);
        }

        float tone (int ch, float x) { return high.tick (ch, mid.tick (ch, low.tick (ch, x))); }
        float speaker (int ch, float x)
        {
            x = air.tick (ch, x);
            return hasBox ? top2.tick (ch, top.tick (ch, bite.tick (ch, honk.tick (ch, thump.tick (ch, cut.tick (ch, x)))))) : x;
        }
        float magnitude (float hz, double sr) const
        {
            auto m = 1.0f;
            for (auto* f : { &low, &mid, &high, &air }) m *= f->magnitude (hz, sr);
            if (hasBox) for (auto* f : { &cut, &thump, &honk, &bite, &top, &top2 }) m *= f->magnitude (hz, sr);
            return m;
        }
    };

    /** Keeps it about as loud whatever the gain. */
    float loudness() const
    {
        // What it takes, in dB, for a guitar to come out about as loud as it went in, at a gain of 0, 25, 50, 75 and 100%
        static constexpr float even[6][5] { { 3.3f, -1.9f, -4.6f, -5.7f, -5.2f }, { 0.0f, -2.5f, -2.8f, -1.5f, 0.7f }, { -1.2f, -0.7f, 1.6f, 4.9f, 8.7f },
                                            { -0.5f, 2.8f, 7.1f, 11.7f, 16.4f }, { 3.3f, -1.7f, -3.6f, -3.3f, -1.2f }, { 3.5f, 0.0f, -3.2f, -5.5f, -7.1f } };
        const auto which = (size_t) juce::jlimit (0, 5, model->choiceIndex());
        const auto& c = circuits[which];
        const auto pushed = c.least + (c.most - c.least) * gain->get();
        const auto at = juce::jlimit (0.0f, 3.999f, 4.0f * gain->get());
        const auto from = (size_t) at;
        const auto more = even[which][from] + (even[which][from + 1] - even[which][from]) * (at - (float) from);
        return level->natural() + c.loud + more - 0.45f * juce::jmax (0.0f, pushed) - 0.2f * juce::jmin (0.0f, pushed);
    }

    Param *model, *gain, *bass, *middle, *treble, *presence, *power, *sag, *gate, *cabinet, *place, *level;
    juce::dsp::Oversampling<float> oversampler { 2, 2, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, false };
    Values now {};
    Filters filters;
    OnePole dcA[2], dcB[2];
    Smooth first, second, sags, gates, out, fade;
    float grid[2] {}, load = 0.0f, heard = 0.0f, open = 1.0f;
};
} // namespace

std::unique_ptr<Module> createTape()      { return std::make_unique<Tape>(); }
std::unique_ptr<Module> createAmplifier() { return std::make_unique<Amplifier>(); }

} // namespace ek
