#include "Effects.h"
#include "EffectTools.h"
#include "Tint.h"
#include <complex>

// The compressor, wah, phaser and tremolo, with the same rules as the effects in Effects.cpp

namespace ek
{
namespace
{
using namespace tools;

Param::Spec choice (juce::String id, juce::String name, juce::StringArray texts, int def)
{
    Param::Spec s;
    s.id = id; s.name = name;
    s.kind = Param::Kind::choice;
    s.steps = texts.size();
    const auto last = (float) (texts.size() - 1);
    s.defaultValue = (float) def / last;
    s.toNatural = [last] (float n) { return std::round (n * last); };
    s.toText = [texts, last] (float n) { return texts[(int) std::round (n * last)]; };
    return s;
}

/** How far a one-pole smoother goes in each sample to get there in about this time. */
float pace (float seconds, double sr) { return 1.0f - std::exp (-1.0f / (seconds * (float) sr)); }

//==============================================================================
class Compressor final : public Module
{
public:
    Compressor() : Module ({ "compressor", "Compressor", "Evens out loud and soft, cleanly or with some color", 0xfff2c14e, false, "Comp" })
    {
        threshold = &add (Param::linear ("threshold", "Threshold", -50.0f, 0.0f, -26.0f, "dB", 1));
        ratio = &add (Param::logarithmic ("ratio", "Ratio", 1.5f, 20.0f, 4.0f, ": 1"));
        attack = &add (Param::logarithmic ("attack", "Attack", 0.3f, 100.0f, 10.0f, "ms"));
        release = &add (Param::logarithmic ("release", "Release", 30.0f, 1500.0f, 180.0f, "ms"));
        makeup = &add (Param::linear ("makeup", "Make-up", 0.0f, 24.0f, 10.0f, "dB", 1));
        mix = &add (Param::percent ("mix", "Mix", 1.0f));
        // Added later: clean is what it always was, so older saves sound the same
        character = &add (Param::choice ("character", "Character", { "Clean", "Glue", "Smooth", "Tube", "Punch" }, clean));
        color = &add (Param::percent ("color", "Color", 0.5f));
        auto cutSpec = Param::logarithmic ("lowcut", "Ignore lows", lowest, 400.0f, lowest, "Hz");
        cutSpec.toText = [usual = cutSpec.toText] (float n) { return n <= 0.0f ? juce::String ("Off") : usual (n); };
        lowCut = &add (std::move (cutSpec));
    }

    enum Character { clean, glue, smooth, tube, punch };

    std::vector<FactoryPreset> factoryPresets() const override
    {
        return { { "Gentle Leveling", { { "threshold", -26 }, { "ratio", 2.5f }, { "attack", 15 }, { "release", 250 }, { "makeup", 8.5f } } },
                 { "Mix Glue", { { "character", glue }, { "threshold", -20 }, { "ratio", 2 }, { "attack", 30 }, { "release", 150 }, { "makeup", 4.5f }, { "color", 0.5f }, { "lowcut", 90 } } },
                 { "Tight Glue", { { "character", glue }, { "threshold", -26 }, { "ratio", 4 }, { "attack", 10 }, { "release", 100 }, { "makeup", 11 }, { "color", 0.7f }, { "lowcut", 120 } } },
                 { "Smooth and Warm", { { "character", smooth }, { "threshold", -28 }, { "ratio", 3 }, { "attack", 20 }, { "release", 300 }, { "makeup", 11.5f }, { "color", 0.6f } } },
                 { "Bass Anchor", { { "character", smooth }, { "threshold", -30 }, { "ratio", 4 }, { "attack", 12 }, { "release", 200 }, { "makeup", 14.5f }, { "color", 0.8f } } },
                 { "Tube Finish", { { "character", tube }, { "threshold", -26 }, { "ratio", 3 }, { "attack", 25 }, { "release", 300 }, { "makeup", 7 }, { "color", 0.6f }, { "lowcut", 60 } } },
                 { "Thick Tubes", { { "character", tube }, { "threshold", -36 }, { "ratio", 6 }, { "attack", 12 }, { "release", 220 }, { "makeup", 16 }, { "color", 1 } } },
                 { "Punchy Keys", { { "character", punch }, { "threshold", -26 }, { "ratio", 4 }, { "attack", 25 }, { "release", 120 }, { "makeup", 10.5f }, { "color", 0.5f } } },
                 { "Weight Underneath", { { "character", punch }, { "threshold", -38 }, { "ratio", 8 }, { "attack", 4 }, { "release", 120 }, { "makeup", 24 }, { "mix", 0.35f }, { "color", 0.8f } } },
                 { "Only the Color", { { "character", tube }, { "threshold", 0 }, { "ratio", 1.5f }, { "makeup", 0 }, { "color", 1 } } } };
    }

    std::vector<Page> panel() override
    {
        Graph g;
        g.type = Graph::Type::picture;
        g.live = true;
        g.dragX = "threshold";
        g.watched = { "threshold", "ratio", "makeup", "character" };
        g.picture = [this] (juce::Graphics& to, juce::Rectangle<float> r) { draw (to, r); };
        return { { "Compressor", { { { "The dot is what you play; the bar shows how far it is turned down", 1.0f,
            { { { "character", "Character" }, { "color", "Color", {}, "character", clean, true }, { "lowcut", "Ignore lows" }, { "mix", "Mix" } },
              { { "threshold", "Threshold" }, { "ratio", "Ratio" }, { "attack", "Attack" }, { "release", "Release" }, { "makeup", "Make-up" } } }, g } } } } };
    }

    void prepareToPlay (double sr, int maxBlock) override
    {
        tint.prepare (sr, maxBlock);
        push.assign ((size_t) maxBlock, 0.0f);
        tinted.prepare (sr, wantedPush());
        t.prepare (sr, threshold->natural());
        slope.prepare (sr, steepness());
        up.prepare (sr, makeup->natural());
        m.prepare (sr, mix->get());
        reset();
    }

    void reset() override { level = quietest; cut = lasting = 0.0f; side.clear(); tint.reset(); }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        const auto sr = getSampleRate();
        t.setTargetValue (threshold->natural());
        slope.setTargetValue (steepness());
        up.setTargetValue (makeup->natural());
        m.setTargetValue (mix->get());
        tinted.setTargetValue (wantedPush());
        const auto how = (Character) character->choiceIndex();
        const auto in = pace (attack->natural() * (how == punch ? 0.0004f : 0.001f), sr), out = pace (release->natural() * 0.001f, sr), fall = pace (0.012f, sr);
        // What has been turned down for a while comes back slowly, and a short peak quickly
        const auto share = how == glue ? 0.5f : how == smooth ? 0.65f : how == tube ? 0.4f : 0.0f;
        const auto lastIn = pace (0.35f, sr), lastOut = pace (release->natural() * 0.005f, sr);
        const auto hears = lowCut->get() > 0.0f; // the lows, which would pull everything down with them, can be left out
        if (hears) side.set (Biquad::highPass, lowCut->natural(), 0.7f, 0.0f, sr);

        auto* l = buffer.getWritePointer (0);
        auto* r = buffer.getWritePointer (1);
        auto loudest = quietest, most = 0.0f;
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            // Both sides are turned down together, or the sound would wander
            const auto heardL = hears ? side.tick (0, l[i]) : l[i], heardR = hears ? side.tick (1, r[i]) : r[i];
            const auto now = juce::Decibels::gainToDecibels (juce::jmax (std::abs (heardL), std::abs (heardR)), quietest);
            level = juce::jmax (now, level + (now - level) * fall); // rides over the waves of low notes
            const auto asked = reduction (how, level, t.getNextValue(), slope.getNextValue());
            lasting += (asked * share - lasting) * (asked * share > lasting ? lastIn : lastOut);
            const auto wanted = juce::jmax (asked, lasting);
            cut += (wanted - cut) * (wanted > cut ? in : out);

            const auto w = m.getNextValue();
            const auto g = 1.0f - w + w * juce::Decibels::decibelsToGain (up.getNextValue() - cut);
            l[i] *= g;
            r[i] *= g;
            // The harder it works, the more it colours
            push[(size_t) i] = tinted.getNextValue() * w * (0.4f + 0.6f * juce::jmin (1.0f, cut / 8.0f));
            loudest = juce::jmax (loudest, level);
            most = juce::jmax (most, cut);
        }
        const auto n = buffer.getNumSamples();
        const auto kind = how == clean ? lastKind : how == smooth ? Tint::transformer : how == tube ? Tint::tube : Tint::console;
        lastKind = kind;
        if (const auto* extra = tint.process (l, r, push.data(), n, kind))
            for (int ch = 0; ch < 2; ++ch) buffer.addFrom (ch, 0, *extra, ch, 0, n);
        shownLevel = loudest;
        shownCut = most;
    }

private:
    static constexpr float quietest = -90.0f;
    float steepness() const { return 1.0f - 1.0f / ratio->natural(); }

    /** In decibels. It sets in gently, from four below the threshold to four above when it is clean. */
    static float reduction (Character how, float level, float threshold, float slope)
    {
        const auto over = level - threshold;
        if (how == tube) return over <= 0.0f ? 0.0f : slope * over * over / (over + 8.0f); // the ratio itself grows with the level
        const auto knee = how == glue ? 6.0f : how == smooth ? 9.0f : how == punch ? 1.5f : 4.0f;
        if (over <= -knee) return 0.0f;
        return slope * (over >= knee ? over : (over + knee) * (over + knee) / (4.0f * knee));
    }

    float wantedPush() const
    {
        const auto how = character->choiceIndex();
        return how == clean ? 0.0f : (how == punch ? 6.0f : how == tube ? 2.5f : how == smooth ? 5.0f : 4.0f) * std::pow (color->get(), 1.5f);
    }

    void draw (juce::Graphics& g, juce::Rectangle<float> r)
    {
        const auto accent = juce::Colour (info.accent);
        const auto meter = r.removeFromRight (74.0f).reduced (14.0f, 6.0f);
        const auto x = [r] (float db) { return juce::jmap (juce::jlimit (-60.0f, 0.0f, db), -60.0f, 0.0f, r.getX(), r.getRight()); };
        const auto y = [r] (float db) { return juce::jmap (juce::jlimit (-60.0f, 12.0f, db), -60.0f, 12.0f, r.getBottom(), r.getY()); };
        const auto th = threshold->natural(), sl = steepness(), mu = makeup->natural();
        const auto how = (Character) character->choiceIndex();

        g.setColour (accent.withAlpha (0.25f));
        g.drawLine (x (-60.0f), y (-60.0f), x (0.0f), y (0.0f), 1.0f);
        juce::Path p;
        for (int i = 0; i <= 60; ++i)
        {
            const auto in = (float) i - 60.0f, out = in - reduction (how, in, th, sl) + mu;
            if (i == 0) p.startNewSubPath (x (in), y (out)); else p.lineTo (x (in), y (out));
        }
        g.setColour (accent);
        g.strokePath (p, juce::PathStrokeType (2.0f));
        if (const auto in = shownLevel.load(); enabled && in > -60.0f)
            g.fillEllipse (juce::Rectangle<float> (11.0f, 11.0f).withCentre ({ x (in), y (in - reduction (how, in, th, sl) + mu) }));

        // How much it is turned down, from the top
        g.setColour (accent.withAlpha (0.15f));
        g.fillRoundedRectangle (meter, 3.0f);
        g.setColour (accent);
        g.fillRoundedRectangle (meter.withHeight (meter.getHeight() * juce::jlimit (0.0f, 1.0f, (enabled ? shownCut.load() : 0.0f) / 24.0f)), 3.0f);
    }

    static constexpr float lowest = 20.0f; // where ignoring the lows is off

    Param *threshold, *ratio, *attack, *release, *makeup, *mix, *character, *color, *lowCut;
    Smooth t, slope, up, m, tinted;
    float level = quietest, cut = 0.0f, lasting = 0.0f;
    Biquad side;
    Tint tint;
    Tint::Kind lastKind = Tint::console;
    std::vector<float> push;
    std::atomic<float> shownLevel { quietest }, shownCut { 0.0f };
};

//==============================================================================
class Wah final : public Module
{
public:
    Wah() : Module ({ "wah", "Wah", "A filter that talks: by touch, by pedal or by itself", 0xffff9f6e })
    {
        mode = &add (choice ("mode", "Moved by", { "Touch", "Pedal", "Itself" }, 0));
        position = &add (Param::percent ("position", "Start", 0.15f));
        auto a = Param::linear ("amount", "Amount", -100.0f, 100.0f, 70.0f, "%");
        a.bipolar = true;
        amount = &add (std::move (a));
        peak = &add (Param::percent ("peak", "Peak", 0.5f));
        sensitivity = &add (Param::percent ("sensitivity", "Sensitivity", 0.5f));
        rate = &add (Param::logarithmic ("rate", "Speed", 0.1f, 10.0f, 1.8f, "Hz"));
        mix = &add (Param::percent ("mix", "Mix", 1.0f));
    }

    std::vector<Page> panel() override
    {
        auto g = curveGraph ([this] (float x)
        {
            const auto hz = 80.0f * std::pow (100.0f, x), c = centre (shown), k = damping (peak->get());
            const auto u = hz / c; // the size of what tick() gives
            const auto h = std::sqrt (juce::square (body) + juce::square (u * height (k))) / std::sqrt (juce::square (1.0f - u * u) + juce::square (u * k));
            return juce::jlimit (0.0f, 1.0f, 0.6f + juce::Decibels::gainToDecibels (h, -80.0f) / 50.0f);
        }, { "position", "peak" }, "position", "peak");
        g.live = true;
        return { { "Wah", { { { "Pedal is the mod wheel or an expression pedal", 1.0f,
            { { { "mode", "Moved by" } },
              { { "position", "Start" }, { "amount", "Amount" }, { "peak", "Peak" }, { "sensitivity", "Touch" }, { "rate", "Speed" }, { "mix", "Mix" } } }, g } } } } };
    }

    void prepareToPlay (double sr, int) override
    {
        m.prepare (sr, mix->get());
        pk.prepare (sr, peak->get());
        foot = 0.0f;
        where = position->get();
        reset();
    }

    void reset() override { heard = 0.0f; for (auto& c : z) c[0] = c[1] = 0.0f; }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {
        const auto sr = getSampleRate();
        m.setTargetValue (mix->get());
        pk.setTargetValue (peak->get());
        const auto how = mode->choiceIndex();
        const auto rise = pace (0.004f, sr), fall = pace (0.14f, sr), glide = pace (0.006f, sr);
        const auto keen = 2.0f * std::pow (20.0f, sensitivity->get());
        const auto start = position->get(), range = amount->natural() * 0.01f, step = rate->natural() / (float) sr;

        auto* l = buffer.getWritePointer (0);
        auto* r = buffer.getWritePointer (1);
        auto event = midi.begin();
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            for (; event != midi.end() && (*event).samplePosition <= i; ++event)
                if (const auto e = (*event).getMessage(); e.isControllerOfType (1) || e.isControllerOfType (4) || e.isControllerOfType (11))
                    foot = (float) e.getControllerValue() / 127.0f;

            const auto now = juce::jmax (std::abs (l[i]), std::abs (r[i]));
            heard += (now - heard) * (now > heard ? rise : fall);
            turn += step;
            turn -= std::floor (turn);
            const auto by = how == 0 ? 1.0f - std::exp (-keen * heard) : how == 1 ? foot : 0.5f - 0.5f * std::cos (twoPi * turn);
            where += (juce::jlimit (0.0f, 1.0f, start + range * by) - where) * glide;

            const auto k = damping (pk.getNextValue()), w = m.getNextValue();
            if ((i & 3) == 0) g = std::tan (juce::MathConstants<float>::pi * centre (where) / (float) sr);
            const auto a = 1.0f / (1.0f + g * (g + k));
            l[i] += w * (tick (0, l[i], k, a) - l[i]);
            r[i] += w * (tick (1, r[i], k, a) - r[i]);
        }
        shown = where;
    }

private:
    static constexpr float body = 0.35f; // how much of what is below the peak stays
    static constexpr float loudness = 1.7f;      // makes up for all that it takes away
    static float centre (float at)    { return 330.0f * std::pow (8.0f, at); }   // to 2.6 kHz
    static float damping (float peak) { return 0.75f * std::pow (0.11f, peak); }
    static float height (float k)     { return 1.9f * std::pow (k, 0.55f); }     // a sharp peak isn't much louder than a blunt one

    float tick (size_t ch, float x, float k, float a)
    {
        auto& [band, low] = z[ch];
        const auto b = a * (band + g * (x - low)), lo = low + g * b;
        band = 2.0f * b - band;
        low = 2.0f * lo - low;
        return loudness * (height (k) * b + body * lo);
    }

    Param *mode, *position, *amount, *peak, *sensitivity, *rate, *mix;
    Smooth m, pk;
    std::array<std::array<float, 2>, 2> z {};
    float heard = 0.0f, foot = 0.0f, turn = 0.0f, where = 0.0f, g = 0.1f;
    std::atomic<float> shown { 0.15f };
};

//==============================================================================
class Phaser final : public Module
{
public:
    Phaser() : Module ({ "phaser", "Phaser", "Slow, sweeping colour", 0xffc58bff })
    {
        rate = &add (Param::logarithmic ("rate", "Speed", 0.04f, 8.0f, 0.4f, "Hz"));
        depth = &add (Param::percent ("depth", "Depth", 0.7f));
        feedback = &add (Param::percent ("feedback", "Feedback", 0.3f));
        stages = &add (choice ("stages", "Stages", { "4", "6", "8", "12" }, 0));
        spread = &add (Param::percent ("spread", "Spread", 0.3f));
        mix = &add (Param::percent ("mix", "Mix", 0.5f));
    }

    std::vector<Page> panel() override
    {
        auto g = curveGraph ([this] (float x)
        {
            // The notches as they are at this moment
            const auto hz = 60.0f * std::pow (200.0f, x), count = (float) taps[(size_t) stages->choiceIndex()];
            const auto phase = -2.0f * count * std::atan (hz / shown.load()), w = mix->get(), fb = 0.85f * feedback->get();
            const auto all = std::polar (1.0f, phase);
            const auto h = std::abs (1.0f - w + w * all * (1.0f - 0.5f * fb) / (1.0f - fb * all));
            return juce::jlimit (0.0f, 1.0f, 0.75f + juce::Decibels::gainToDecibels (h, -60.0f) / 45.0f);
        }, { "mix", "feedback", "stages" }, "rate", "depth");
        g.live = true;
        return { { "Phaser", { { { "Phaser", 1.0f,
            { { { "stages", "Stages" } },
              { { "rate", "Speed" }, { "depth", "Depth" }, { "feedback", "Feedback" }, { "spread", "Spread" }, { "mix", "Mix" } } }, g } } } } };
    }

    void prepareToPlay (double sr, int) override
    {
        d.prepare (sr, depth->get(), 0.1); fb.prepare (sr, feedback->get());
        sp.prepare (sr, spread->get(), 0.1); m.prepare (sr, mix->get());
        for (int i = 0; i < 4; ++i) use[i].prepare (sr, stages->choiceIndex() == i ? 1.0f : 0.0f);
        turn = 0.0f;
        for (auto& s : sides) s.ready = false;
        reset();
    }

    void reset() override { for (auto& s : sides) { s.z.fill (0.0f); s.back = 0.0f; } }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        const auto sr = (float) getSampleRate();
        d.setTargetValue (depth->get()); fb.setTargetValue (feedback->get());
        sp.setTargetValue (spread->get()); m.setTargetValue (mix->get());
        for (int i = 0; i < 4; ++i) use[i].setTargetValue (stages->choiceIndex() == i ? 1.0f : 0.0f);
        const auto step = rate->natural() / sr;

        float* out[] { buffer.getWritePointer (0), buffer.getWritePointer (1) };
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const auto deep = d.getNextValue(), apart = sp.getNextValue(), again = 0.85f * fb.getNextValue(), w = m.getNextValue();
            const auto lift = 1.4f - 0.8f * std::abs (w - 0.5f); // what the notches take away
            float share[4];
            for (int k = 0; k < 4; ++k) share[k] = use[k].getNextValue();
            turn += step;
            turn -= std::floor (turn);

            for (size_t ch = 0; ch < 2; ++ch)
            {
                auto& s = sides[ch];
                if (count % 8 == 0)
                {
                    const auto sway = std::sin (twoPi * (turn + (ch == 1 ? 0.5f * apart : 0.0f)));
                    const auto hz = juce::jmin (middle * std::exp2 (1.9f * deep * sway), 0.4f * sr), g = std::tan (juce::MathConstants<float>::pi * hz / sr);
                    const auto to = (g - 1.0f) / (g + 1.0f);
                    if (! s.ready) { s.a = to; s.ready = true; }
                    s.by = (to - s.a) / 8.0f;
                    if (ch == 0) shown = hz;
                }
                s.a += s.by;

                // Every stage is there all the time, so that changing their number can be a fade
                auto x = out[ch][i] + std::tanh (again * s.back); // can't run away
                auto wet = 0.0f;
                size_t tap = 0;
                for (size_t k = 0; k < s.z.size(); ++k)
                {
                    const auto y = s.a * x + s.z[k];
                    s.z[k] = x - s.a * y;
                    x = y;
                    if ((int) k + 1 == taps[tap]) wet += share[tap++] * x;
                }
                s.back = wet;
                out[ch][i] = lift * (out[ch][i] + w * (wet * (1.0f - 0.5f * again) - out[ch][i]));
            }
            ++count;
        }
    }

private:
    static constexpr float middle = 720.0f;
    static constexpr std::array<int, 4> taps { 4, 6, 8, 12 };
    struct Side { std::array<float, 12> z {}; float back = 0.0f, a = 0.0f, by = 0.0f; bool ready = false; };

    Param *rate, *depth, *feedback, *stages, *spread, *mix;
    Smooth d, fb, sp, m, use[4];
    std::array<Side, 2> sides;
    float turn = 0.0f;
    juce::uint32 count = 0;
    std::atomic<float> shown { middle };
};

//==============================================================================
class Tremolo final : public Module
{
public:
    Tremolo() : Module ({ "tremolo", "Tremolo", "Pulsing, in volume, from side to side or in tone", 0xff6fdcc8, false, "Trem" })
    {
        kind = &add (choice ("kind", "What moves", { "Volume", "Side to side", "Tone" }, 0));
        rate = &add (Param::logarithmic ("rate", "Speed", 0.3f, 14.0f, 4.8f, "Hz"));
        depth = &add (Param::percent ("depth", "Depth", 0.55f));
        shape = &add (Param::percent ("shape", "Edge", 0.0f));
        follow = &add (choice ("follow", "Follow tempo", { "Off", "1/2", "1/4", "1/4 triplet", "1/8", "1/8 triplet", "1/16", "1/16 triplet" }, 0));
    }

    /** Beats for one pulse, or 0 when the Speed knob sets it. */
    double pulseBeats() const
    {
        static constexpr double beats[] { 0.0, 2.0, 1.0, 2.0 / 3.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0 };
        return beats[(size_t) juce::jlimit (0, 7, follow->choiceIndex())];
    }

    std::vector<Page> panel() override
    {
        auto g = curveGraph ([this] (float x) { return 0.5f + 0.45f * depth->get() * wave (x * 3.0f, hardness (shape->get())); }, { "depth", "shape" }, "rate", "depth", true);
        return { { "Tremolo", { { { "Tremolo", 1.0f,
            { { { "kind", "" }, { "follow", "Tempo" } }, { { "rate", "Speed" }, { "depth", "Depth" }, { "shape", "Edge" } } }, g } } } } };
    }

    void prepareToPlay (double sr, int) override
    {
        d.prepare (sr, depth->get()); e.prepare (sr, shape->get());
        for (int i = 0; i < 3; ++i) use[i].prepare (sr, kind->choiceIndex() == i ? 1.0f : 0.0f);
        turn = 0.0f;
        reset();
    }

    void reset() override { for (auto& f : split) f.z = 0.0f; }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        d.setTargetValue (depth->get()); e.setTargetValue (shape->get());
        for (int i = 0; i < 3; ++i) use[i].setTargetValue (kind->choiceIndex() == i ? 1.0f : 0.0f);
        for (auto& f : split) f.setCutoff (700.0f, getSampleRate());
        // Following the tempo, each pulse is pulled gently into place on the song's beat, so that
        // the beat starting again moves it without a jump
        const auto sr = getSampleRate();
        const auto pulse = pulseBeats(), tempo = juce::jmax (1.0, clock.tempo.load (std::memory_order_relaxed));
        const auto beat = clock.beat.load (std::memory_order_relaxed);
        const auto step = pulse > 0.0 ? (float) (tempo / 60.0 / pulse / sr) : rate->natural() / (float) sr;
        const auto beatStep = tempo / 60.0 / sr;
        const auto locked = pulse > 0.0 && beat >= 0.0;

        auto* l = buffer.getWritePointer (0);
        auto* r = buffer.getWritePointer (1);
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            turn += step;
            if (locked)
            {
                const auto target = (float) std::fmod ((beat + i * beatStep) / pulse, 1.0);
                auto off = target - turn;
                off -= std::round (off);
                turn += off * 0.002f;
            }
            turn -= std::floor (turn);
            const auto deep = d.getNextValue(), s = wave (turn, hardness (e.getNextValue()));
            const auto volume = use[0].getNextValue(), sides = use[1].getNextValue(), tone = use[2].getNextValue();
            const auto one = 1.0f - deep * (0.5f - 0.5f * s), other = 1.0f - deep * (0.5f + 0.5f * s);

            // In tone, the lows and the highs take turns
            const auto lowL = split[0].low (l[i]), lowR = split[1].low (r[i]);
            const auto lift = 1.0f + 0.3f * deep; // what the dips take away
            l[i] = lift * (l[i] * (volume * one + sides * one)   + tone * (lowL * one + (l[i] - lowL) * other));
            r[i] = lift * (r[i] * (volume * one + sides * other) + tone * (lowR * one + (r[i] - lowR) * other));
        }
    }

private:
    static float hardness (float edge) { return 0.02f + 8.0f * edge * edge; }
    static float wave (float turn, float hard) { return std::tanh (hard * std::sin (twoPi * turn)) / std::tanh (hard); }

    Param *kind, *rate, *depth, *shape, *follow;
    Smooth d, e, use[3];
    OnePole split[2];
    float turn = 0.0f;
};

//==============================================================================
/** Catches sudden peaks: nothing gets past the ceiling, and everything under it passes untouched. With no
    look-ahead it adds no delay, and a peak is turned down the moment it arrives; looking ahead a millisecond lets it
    turn down smoothly first, for that much delay. Both sides together, so the sound doesn't move. */
class Limiter final : public Module
{
public:
    Limiter() : Module ({ "limiter", "Limiter", "Catches sudden loud peaks", 0xff8fd3e8, false, "Limit" })
    {
        ceiling = &add (Param::linear ("ceiling", "Ceiling", -12.0f, 0.0f, -1.0f, "dB", 1));
        release = &add (Param::logarithmic ("release", "Release", 10.0f, 1000.0f, 120.0f, "ms"));
        lookahead = &add (Param::toggle ("lookahead", "Look ahead 1 ms", false));
    }

    std::vector<Page> panel() override
    {
        Graph g;
        g.type = Graph::Type::picture;
        g.live = true;
        g.watched = { "ceiling" };
        g.picture = [this] (juce::Graphics& to, juce::Rectangle<float> r) { draw (to, r); };
        return { { "Limiter", { { { "The bar shows how far a peak is turned down; under the ceiling nothing changes", 1.0f,
            { { { "ceiling", "Ceiling" }, { "release", "Release" }, { "lookahead", "Look ahead" } } }, g } } } } };
    }

    std::vector<FactoryPreset> factoryPresets() const override
    {
        return { { "Safety", { { "ceiling", -1.0f }, { "release", 120.0f }, { "lookahead", 0.0f } } },
                 { "Smooth Safety", { { "ceiling", -1.0f }, { "release", 120.0f }, { "lookahead", 1.0f } } },
                 { "Tamed Peaks", { { "ceiling", -4.0f }, { "release", 200.0f }, { "lookahead", 1.0f } } },
                 { "Quick Catch", { { "ceiling", -2.0f }, { "release", 40.0f }, { "lookahead", 0.0f } } } };
    }

    void prepareToPlay (double sr, int) override
    {
        most = juce::jmax (1, (int) std::ceil (0.001 * sr));
        for (auto& d : delayed) d.assign ((size_t) most + 1, 0.0f);
        reset();
    }

    void reset() override
    {
        for (auto& d : delayed) std::fill (d.begin(), d.end(), 0.0f);
        at = 0; gain = held = 1.0f; holding = 0; wasAhead = -1;
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        const auto sr = getSampleRate();
        if (sr <= 0.0 || delayed[0].empty()) return;
        const auto c = juce::Decibels::decibelsToGain (ceiling->natural());
        const auto back = pace (release->natural() * 0.001f, sr);
        const auto ahead = lookahead->isOn() ? most : 0;
        if (ahead != wasAhead) { for (auto& d : delayed) std::fill (d.begin(), d.end(), 0.0f); holding = 0; held = gain; wasAhead = ahead; }
        const auto down = ahead > 0 ? 1.0f - std::exp (-5.0f / (float) ahead) : 1.0f;
        const auto size = (int) delayed[0].size();

        auto* l = buffer.getWritePointer (0);
        auto* r = buffer.getWritePointer (1);
        float least = 1.0f;
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            if (! std::isfinite (l[i])) l[i] = 0.0f; // the chain drops such a block anyway; this keeps the gain whole
            if (! std::isfinite (r[i])) r[i] = 0.0f;
            const auto peak = juce::jmax (std::abs (l[i]), std::abs (r[i]));
            const auto need = peak > c ? c / peak : 1.0f;
            float inL = l[i], inR = r[i];
            if (ahead > 0)
            {
                // What comes out is what went in a millisecond ago; the gain gets ready for it meanwhile
                delayed[0][(size_t) at] = inL;
                delayed[1][(size_t) at] = inR;
                const auto from = (at - ahead + size) % size;
                inL = delayed[0][(size_t) from];
                inR = delayed[1][(size_t) from];
                at = (at + 1) % size;
                if (need <= held) { held = need; holding = ahead; }
                else if (holding > 0) --holding;
                else held = need;
                gain += (held - gain) * (held < gain ? down : back);
            }
            else
            {
                gain = juce::jmin (need, gain + (1.0f - gain) * back);
            }
            if (! std::isfinite (gain)) gain = 1.0f;
            auto outL = inL * gain, outR = inR * gain;
            outL = juce::jlimit (-c, c, outL); // what the look-ahead missed, by a hair
            outR = juce::jlimit (-c, c, outR);
            l[i] = outL;
            r[i] = outR;
            least = juce::jmin (least, gain);
        }
        shownCut = -juce::Decibels::gainToDecibels (least, -40.0f);
    }

private:
    void draw (juce::Graphics& g, juce::Rectangle<float> r)
    {
        // How far it is turning the sound down now, up to 12 dB, as a meter across the middle
        const auto accent = juce::Colour (info.accent);
        auto band = r.reduced (24.0f, 0.0f).withSizeKeepingCentre (r.getWidth() - 48.0f, 64.0f);
        g.setFont (juce::FontOptions (15.0f));
        g.setColour (accent.withAlpha (0.8f));
        const auto cut = enabled ? shownCut.load() : 0.0f;
        auto words = band.removeFromTop (24.0f);
        g.drawText ("Turned down", words, juce::Justification::centredLeft);
        g.drawText (cut < 0.05f ? juce::String ("not at all") : "by " + juce::String (cut, 1) + " dB", words, juce::Justification::centredRight);
        const auto meter = band.removeFromTop (24.0f);
        g.setColour (accent.withAlpha (0.15f));
        g.fillRoundedRectangle (meter, 4.0f);
        g.setColour (accent);
        g.fillRoundedRectangle (meter.withWidth (meter.getWidth() * juce::jlimit (0.0f, 1.0f, cut / 12.0f)), 4.0f);
        g.setColour (accent.withAlpha (0.5f));
        g.setFont (juce::FontOptions (12.0f));
        for (int db = 0; db <= 12; db += 3)
            g.drawText (juce::String (db), juce::Rectangle<float> (meter.getX() + meter.getWidth() * (float) db / 12.0f - 15.0f, meter.getBottom() + 2.0f, 30.0f, 14.0f),
                        juce::Justification::centred);
    }

    Param *ceiling, *release, *lookahead;
    std::array<std::vector<float>, 2> delayed;
    int most = 1, at = 0, holding = 0, wasAhead = -1;
    float gain = 1.0f, held = 1.0f;
    std::atomic<float> shownCut { 0.0f };
};
}

std::unique_ptr<Module> createCompressor() { return std::make_unique<Compressor>(); }
std::unique_ptr<Module> createLimiter()    { return std::make_unique<Limiter>(); }
std::unique_ptr<Module> createWah()        { return std::make_unique<Wah>(); }
std::unique_ptr<Module> createPhaser()     { return std::make_unique<Phaser>(); }
std::unique_ptr<Module> createTremolo()    { return std::make_unique<Tremolo>(); }

} // namespace ek
