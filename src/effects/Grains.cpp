#include "Effects.h"
#include "Grains.h"

// What is made by reading the sound at another speed: the harmonizer, the shimmer reverb and the granular delay

namespace ek
{
namespace
{
using namespace tools;

float ratioOf (float semitones) { return std::exp2 (semitones / 12.0f); }

//==============================================================================
class Harmonizer final : public Module
{
public:
    Harmonizer() : Module ({ "harmonizer", "Harmonizer", "Two more voices at other pitches", 0xfff29ac0, false, "Harm" })
    {
        for (int v = 0; v < 2; ++v)
        {
            const juce::String n (v + 1);
            semi[v] = &add (Param::linear ("semi" + n, "Voice " + n, -24.0f, 24.0f, v == 0 ? 7.0f : -12.0f, "st"));
            cents[v] = &add (Param::linear ("cents" + n, "Voice " + n + " fine", -50.0f, 50.0f, v == 0 ? 4.0f : -4.0f, "ct"));
            level[v] = &add (Param::percent ("level" + n, "Voice " + n + " level", v == 0 ? 0.7f : 0.0f));
            delay[v] = &add (Param::logarithmic ("delay" + n, "Voice " + n + " delay", 1.0f, 1000.0f, 1.0f, "ms"));
        }
        feedback = &add (Param::percent ("feedback", "Feedback", 0.0f));
        spread = &add (Param::percent ("spread", "Spread", 0.4f));
        tone = &add (Param::logarithmic ("tone", "Tone", 800.0f, 18000.0f, 18000.0f, "Hz"));
        dry = &add (Param::percent ("dry", "Dry", 1.0f));
        whole = &add (Param::toggle ("whole", "In whole steps", true));
    }

    std::vector<Page> panel() override
    {
        Graph g;
        g.type = Graph::Type::picture;
        g.watched = { "semi1", "semi2", "level1", "level2", "whole", "dry" };
        g.dragX = "semi1"; g.dragY = "level1";
        g.picture = [this] (juce::Graphics& to, juce::Rectangle<float> r)
        {
            // Keys around the one that is played, and the voices above and below it
            r = r.reduced (10.0f, 8.0f);
            const auto w = r.getWidth() / 49.0f;
            for (int k = -24; k <= 24; ++k)
            {
                const auto black = juce::MidiMessage::isMidiNoteBlack (60 + k);
                to.setColour (juce::Colours::white.withAlpha (black ? 0.05f : 0.13f));
                to.fillRect (juce::Rectangle<float> (w - 1.0f, r.getHeight() * (black ? 0.6f : 1.0f)).withPosition (r.getX() + w * (float) (k + 24), r.getY()));
            }
            const auto dot = [&] (float at, float loud, juce::Colour c) { const auto d = 5.0f + 11.0f * loud; to.setColour (c.withMultipliedAlpha (0.25f + 0.75f * loud)); to.fillEllipse (juce::Rectangle<float> (d, d).withCentre ({ r.getX() + w * (at + 24.5f), r.getCentreY() })); };
            dot (0.0f, dry->get(), juce::Colours::white);
            for (int v = 0; v < 2; ++v) dot (semitones (v), level[v]->get(), juce::Colour (info.accent).withAlpha (v == 0 ? 1.0f : 0.75f));
        };
        const auto voice = [] (const juce::String& n) { return Section { "Voice " + n, 1.0f, { { { "semi" + n, "Pitch" }, { "cents" + n, "Fine" }, { "delay" + n, "Delay" }, { "level" + n, "Level" } } } }; };
        return { { "Harmonizer", { { { "Around the key that you play", 1.0f, { { { "feedback", "Feedback" }, { "spread", "Spread" }, { "tone", "Tone" }, { "dry", "Dry" }, { "whole", "Whole steps" } } }, g } },
                                   { voice ("1"), voice ("2") } } } };
    }

    std::vector<FactoryPreset> factoryPresets() const override
    {
        return { { "A Fifth Above", { { "semi1", 7 }, { "level1", 0.6f } } },
                 { "Octaves", { { "semi1", 12 }, { "level1", 0.5f }, { "semi2", -12 }, { "level2", 0.6f } } },
                 { "Wider", { { "semi1", 0 }, { "cents1", 9 }, { "delay1", 12 }, { "level1", 0.7f }, { "semi2", 0 }, { "cents2", -9 }, { "delay2", 19 }, { "level2", 0.7f }, { "spread", 1 } } },
                 { "Bass Below", { { "semi1", -12 }, { "level1", 0.9f }, { "tone", 3000 }, { "spread", 0 } } },
                 { "Fourth And Seventh", { { "semi1", 5 }, { "level1", 0.6f }, { "semi2", 10 }, { "level2", 0.5f } } },
                 { "Climbing Stairs", { { "semi1", 2 }, { "delay1", 220 }, { "feedback", 0.75f }, { "level1", 0.6f }, { "spread", 0.6f } } },
                 { "Falling Stairs", { { "semi1", -1 }, { "delay1", 160 }, { "feedback", 0.8f }, { "level1", 0.6f }, { "semi2", -12 }, { "level2", 0 } } },
                 { "Twelve-string", { { "semi1", 12 }, { "cents1", 6 }, { "delay1", 9 }, { "level1", 0.45f }, { "spread", 0.5f } } },
                 { "Crystals", { { "semi1", 12 }, { "delay1", 330 }, { "level1", 0.5f }, { "semi2", 7 }, { "delay2", 495 }, { "level2", 0.4f }, { "feedback", 0.6f }, { "spread", 1 } } },
                 { "Power", { { "semi1", 7 }, { "cents1", 0 }, { "level1", 0.8f }, { "semi2", -12 }, { "cents2", 0 }, { "level2", 0.8f }, { "spread", 0 } } } };
    }

    void prepareToPlay (double sr, int) override
    {
        for (int v = 0; v < 2; ++v)
        {
            shifters[v].prepare (sr);
            for (auto& l : late[v]) l.prepare ((int) (sr * 1.02));
            lv[v].prepare (sr, level[v]->get()); dl[v].prepare (sr, delay[v]->natural(), 0.2); pi[v].prepare (sr, semitones (v), 0.04);
        }
        fb.prepare (sr, feedback->get()); sp.prepare (sr, spread->get()); d.prepare (sr, dry->get());
        reset();
    }
    void reset() override { for (int v = 0; v < 2; ++v) { shifters[v].clear(); for (auto& l : late[v]) l.clear(); for (auto& o : low[v]) o.z = 0.0f; } back[0] = back[1] = 0.0f; }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        const auto sr = (float) getSampleRate();
        for (int v = 0; v < 2; ++v) { lv[v].setTargetValue (level[v]->get()); dl[v].setTargetValue (delay[v]->natural()); pi[v].setTargetValue (semitones (v)); for (auto& o : low[v]) o.setCutoff (tone->natural(), sr); }
        fb.setTargetValue (feedback->get()); sp.setTargetValue (spread->get()); d.setTargetValue (dry->get());
        auto* l = buffer.getWritePointer (0);
        auto* r = buffer.getWritePointer (1);
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const auto again = 0.92f * fb.getNextValue(), apart = sp.getNextValue(), plain = d.getNextValue();
            const auto inL = l[i] + back[0], inR = r[i] + back[1];
            back[0] = back[1] = 0.0f;
            l[i] *= plain; r[i] *= plain;
            for (int v = 0; v < 2; ++v)
            {
                if ((i & 15) == 0) ratio[v] = ratioOf (pi[v].getCurrentValue());
                pi[v].skip (1);
                const auto loud = lv[v].getNextValue(), ms = dl[v].getNextValue();
                shifters[v].write (inL, inR);
                auto [a, b] = shifters[v].get (ratio[v]);
                late[v][0].write (low[v][0].low (a)); late[v][1].write (low[v][1].low (b));
                const auto at = juce::jmax (1.0f, ms * 0.001f * sr);
                a = late[v][0].smoothAt (at) * loud; b = late[v][1].smoothAt (at) * loud;
                back[0] += again * a; back[1] += again * b;
                const auto here = 1.0f, there = 1.0f - apart; // one voice to each side
                l[i] += a * (v == 0 ? here : there); r[i] += b * (v == 0 ? there : here);
            }
            for (auto& x : back) x = std::tanh (x);
        }
    }

private:
    float semitones (int v) const { return (whole->isOn() ? std::round (semi[v]->natural()) : semi[v]->natural()) + 0.01f * cents[v]->natural(); }

    Param *semi[2], *cents[2], *level[2], *delay[2], *feedback, *spread, *tone, *dry, *whole;
    PitchShifter shifters[2];
    Line late[2][2];
    OnePole low[2][2];
    Smooth lv[2], dl[2], pi[2], fb, sp, d;
    float ratio[2] { 1.0f, 1.0f }, back[2] {};
};

//==============================================================================
class Shimmer final : public Module
{
public:
    Shimmer() : Module ({ "shimmer", "Reverb (Shimmer)", "A great space whose echoes climb by an octave", 0xffa8d8ff, false, "Shimmer" })
    {
        interval = &add (Param::choice ("interval", "It climbs by", { "An octave", "A fifth", "A fourth", "Two octaves", "An octave down" }, 0));
        amount = &add (Param::percent ("amount", "Shimmer", 0.5f));
        size = &add (Param::percent ("size", "Size", 0.7f));
        decay = &add (Param::logarithmic ("decay", "Decay", 0.5f, 30.0f, 6.0f, "s"));
        tone = &add (Param::logarithmic ("tone", "Tone", 800.0f, 16000.0f, 5500.0f, "Hz"));
        lowCut = &add (Param::logarithmic ("lowCut", "Low cut", 20.0f, 1000.0f, 160.0f, "Hz"));
        sway = &add (Param::percent ("sway", "Movement", 0.35f));
        freeze = &add (Param::toggle ("freeze", "Freeze", false));
        mix = &add (Param::percent ("mix", "Mix", 0.4f));
    }

    bool isBusy() const noexcept override { return freeze->isOn(); }

    std::vector<Page> panel() override
    {
        Graph g;
        g.type = Graph::Type::picture;
        g.live = true;
        g.dragX = "decay"; g.dragY = "amount";
        g.watched = { "interval", "freeze" };
        g.picture = [this] (juce::Graphics& to, juce::Rectangle<float> r)
        {
            // What goes in, and it climbing as it fades
            r = r.reduced (10.0f, 6.0f);
            const auto frozen = freeze->isOn();
            const auto lit = juce::jlimit (0.25f, 1.0f, 0.4f + 3.0f * shown.load());
            for (int i = 0; i < 28; ++i)
            {
                const auto t = (float) i / 27.0f, seconds = 8.0f * t, fall = frozen ? 0.8f : std::pow (10.0f, -3.0f * seconds / decay->natural() * 0.6f);
                const auto high = interval->choiceIndex() == 4 ? 0.85f - 0.6f * t * amount->get() : 0.15f + 0.7f * t * amount->get();
                const auto d = 4.0f + 12.0f * fall;
                to.setColour (juce::Colour (info.accent).withAlpha (juce::jlimit (0.03f, 1.0f, fall * lit)));
                to.fillEllipse (juce::Rectangle<float> (d, d).withCentre ({ r.getX() + 8.0f + (r.getWidth() - 16.0f) * t, r.getBottom() - r.getHeight() * high }));
            }
        };
        return { { "Reverb (Shimmer)", { { { "Shimmer", 1.0f,
            { { { "amount", "Shimmer" }, { "size", "Size" }, { "decay", "Decay" }, { "tone", "Tone" }, { "lowCut", "Low cut" }, { "sway", "Movement" }, { "mix", "Mix" } },
              { { "interval", "It climbs by" }, { "freeze", "Freeze" } } }, g } } } } };
    }

    std::vector<FactoryPreset> factoryPresets() const override
    {
        return { { "Heaven's Gate", { { "amount", 0.65f }, { "decay", 9 } } },
                 { "A Touch Of Light", { { "amount", 0.25f }, { "decay", 3.5f }, { "mix", 0.28f } } },
                 { "Endless Choir", { { "amount", 0.8f }, { "decay", 22 }, { "size", 1 }, { "tone", 4000 }, { "mix", 0.55f } } },
                 { "Fifths Upon Fifths", { { "interval", 1 }, { "amount", 0.5f }, { "decay", 8 }, { "tone", 6500 } } },
                 { "Into The Deep", { { "interval", 4 }, { "amount", 0.6f }, { "decay", 10 }, { "tone", 3000 }, { "lowCut", 60 } } },
                 { "Ice", { { "interval", 3 }, { "amount", 0.45f }, { "tone", 12000 }, { "lowCut", 500 }, { "decay", 7 } } },
                 { "Large Plain Hall", { { "amount", 0 }, { "decay", 5 }, { "mix", 0.3f } } },
                 { "Dark Bloom", { { "amount", 0.7f }, { "tone", 1800 }, { "decay", 12 }, { "mix", 0.5f } } } };
    }

    void prepareToPlay (double sr, int) override
    {
        for (auto& l : lines) l.prepare ((int) (sr * 0.17));
        for (auto& side : diffusers) for (auto& l : side) l.prepare ((int) (sr * 0.03));
        shifter.prepare (sr);
        a.prepare (sr, amount->get()); s.prepare (sr, size->get(), 0.4); m.prepare (sr, mix->get()); w.prepare (sr, sway->get());
        fr.prepare (sr, freeze->isOn() ? 1.0f : 0.0f, 0.08); ra.prepare (sr, ratioOf (steps()), 0.05);
        reset();
    }
    void reset() override
    {
        for (auto& l : lines) l.clear();
        for (auto& side : diffusers) for (auto& l : side) l.clear();
        for (auto& o : damp) o.z = 0.0f;
        for (auto& o : cut) o.z = 0.0f;
        shifter.clear();
        turn = 0.0f; up[0] = up[1] = 0.0f; shown = 0.0f;
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        const auto sr = (float) getSampleRate();
        a.setTargetValue (amount->get()); s.setTargetValue (size->get()); m.setTargetValue (mix->get()); w.setTargetValue (sway->get());
        fr.setTargetValue (freeze->isOn() ? 1.0f : 0.0f); ra.setTargetValue (ratioOf (steps()));
        for (auto& o : damp) o.setCutoff (tone->natural(), sr);
        for (auto& o : cut) o.setCutoff (lowCut->natural(), sr);
        // Primes apart enough that the lines never agree, in seconds at full size
        static constexpr float seconds[] { 0.0431f, 0.0533f, 0.0641f, 0.0739f, 0.0857f, 0.0967f, 0.1093f, 0.1237f };
        static constexpr float allpass[2][4] { { 0.0047f, 0.0083f, 0.0127f, 0.0191f }, { 0.0053f, 0.0079f, 0.0139f, 0.0181f } };
        auto* l = buffer.getWritePointer (0);
        auto* r = buffer.getWritePointer (1);
        const auto fall = -3.0f / decay->natural();
        auto loudest = 0.0f;
        std::array<float, 8> gains {};
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const auto climbs = a.getNextValue(), big = 0.3f + 0.7f * s.getNextValue(), wet = m.getNextValue(), moves = w.getNextValue(), still = fr.getNextValue(), ratio = ra.getNextValue();
            turn += 0.31f / sr; turn -= std::floor (turn);
            // Frozen, nothing more gets in and nothing leaves
            const auto open = 1.0f - still;
            float in[2] { (l[i] + up[0] * climbs) * open, (r[i] + up[1] * climbs) * open };
            for (size_t ch = 0; ch < 2; ++ch)
                for (size_t k = 0; k < 4; ++k)
                {
                    auto& line = diffusers[ch][k];
                    const auto old = line.at ((int) (allpass[ch][k] * sr));
                    const auto x = in[ch] - 0.62f * old;
                    line.write (x);
                    in[ch] = old + 0.62f * x;
                }

            if ((i & 31) == 0) for (size_t k = 0; k < 8; ++k) gains[k] = std::pow (10.0f, fall * seconds[k] * big);
            std::array<float, 8> x;
            auto sum = 0.0f;
            for (size_t k = 0; k < 8; ++k)
            {
                const auto swing = 0.0007f * moves * open * std::sin (twoPi * (turn + 0.125f * (float) k));
                x[k] = lines[k].smoothAt ((seconds[k] * big + 0.0008f + swing) * sr);
                sum += x[k];
            }
            const auto left = 0.4f * (x[0] - x[2] + x[4] - x[6]), right = 0.4f * (x[1] - x[3] + x[5] - x[7]);
            // Each hands the others a part of itself, and keeps as much as there was (a Householder matrix)
            for (size_t k = 0; k < 8; ++k)
            {
                auto y = x[k] - 0.25f * sum;
                auto kept = damp[k].low (y);
                kept -= cut[k].low (kept);
                y = open * gains[k] * kept + still * y;
                lines[k].write (y + 0.5f * in[k & 1]);
            }
            shifter.write (left, right);
            const auto [ul, ur] = shifter.get (ratio);
            // The more it climbs, the more goes round again: held below what the lines lose
            up[0] = std::tanh (0.62f * ul); up[1] = std::tanh (0.62f * ur);
            loudest = juce::jmax (loudest, std::abs (left));
            const MixGains g (wet);
            l[i] = l[i] * g.dry + left * g.wet;
            r[i] = r[i] * g.dry + right * g.wet;
        }
        shown = juce::jmax (loudest, shown.load() * 0.95f);
    }

private:
    float steps() const { static constexpr float by[] { 12.0f, 7.0f, 5.0f, 24.0f, -12.0f }; return by[(size_t) juce::jlimit (0, 4, interval->choiceIndex())]; }

    Param *interval, *amount, *size, *decay, *tone, *lowCut, *sway, *freeze, *mix;
    std::array<Line, 8> lines;
    std::array<std::array<Line, 4>, 2> diffusers;
    std::array<OnePole, 8> damp, cut;
    PitchShifter shifter;
    Smooth a, s, m, w, fr, ra;
    float turn = 0.0f, up[2] {};
    std::atomic<float> shown { 0.0f };
};

//==============================================================================
class GrainDelay final : public Module
{
public:
    GrainDelay() : Module ({ "graindelay", "Delay (Granular)", "Echoes broken into grains, scattered and turned around", 0xff9be08f, false, "Grains" })
    {
        time = &add (Param::logarithmic ("time", "Time", 20.0f, 2000.0f, 350.0f, "ms"));
        follow = &add (Param::choice ("follow", "Follow tempo", noteNames(), 0));
        length = &add (Param::logarithmic ("length", "Grain size", 10.0f, 500.0f, 110.0f, "ms"));
        density = &add (Param::logarithmic ("density", "Density", 1.0f, 60.0f, 18.0f, "/s"));
        scatter = &add (Param::percent ("scatter", "Scatter", 0.25f));
        pitch = &add (Param::linear ("pitch", "Pitch", -24.0f, 24.0f, 0.0f, "st"));
        chance = &add (Param::choice ("chance", "Pitches by chance", { "None", "A little off", "Octaves", "Fifths and octaves", "Anything" }, 0));
        backwards = &add (Param::percent ("backwards", "Backwards", 0.0f));
        spread = &add (Param::percent ("spread", "Spread", 0.6f));
        feedback = &add (Param::percent ("feedback", "Repeats", 0.35f));
        tone = &add (Param::logarithmic ("tone", "Tone", 600.0f, 18000.0f, 9000.0f, "Hz"));
        freeze = &add (Param::toggle ("freeze", "Freeze", false));
        mix = &add (Param::percent ("mix", "Mix", 0.4f));
        for (auto& s : seen) s = 0.0f;
    }

    bool isBusy() const noexcept override { return freeze->isOn(); }

    std::vector<Page> panel() override
    {
        Graph g;
        g.type = Graph::Type::picture;
        g.live = true;
        g.dragX = "time"; g.dragY = "scatter";
        g.watched = { "pitch", "length" };
        g.picture = [this] (juce::Graphics& to, juce::Rectangle<float> r)
        {
            // The grains that sound now: how long ago they are from, and their pitch
            r = r.reduced (10.0f, 6.0f);
            to.setColour (juce::Colours::white.withAlpha (0.12f));
            to.fillRect (r.getX(), r.getCentreY(), r.getWidth(), 1.0f);
            for (size_t k = 0; k < seen.size(); k += 3)
            {
                const auto loud = seen[k + 2].load (std::memory_order_relaxed);
                if (loud <= 0.0f) continue;
                const auto d = 6.0f + 12.0f * loud;
                to.setColour (juce::Colour (info.accent).withAlpha (0.2f + 0.7f * loud));
                to.fillEllipse (juce::Rectangle<float> (d, d).withCentre ({ r.getRight() - r.getWidth() * juce::jlimit (0.0f, 1.0f, seen[k].load (std::memory_order_relaxed) / longest),
                                                                          r.getCentreY() - r.getHeight() * 0.45f * juce::jlimit (-1.0f, 1.0f, seen[k + 1].load (std::memory_order_relaxed) / 36.0f) }));
            }
        };
        return { { "Delay (Granular)", { { { "The grains that sound: how old, and how high", 1.0f,
            { { { "time", "Time" }, { "length", "Grain size" }, { "density", "Density" }, { "scatter", "Scatter" }, { "pitch", "Pitch" }, { "backwards", "Backwards" } },
              { { "spread", "Spread" }, { "feedback", "Repeats" }, { "tone", "Tone" }, { "mix", "Mix" }, { "follow", "Tempo" }, { "chance", "Pitches" }, { "freeze", "Freeze" } } }, g } } } } };
    }

    std::vector<FactoryPreset> factoryPresets() const override
    {
        return { { "Cloud", { { "length", 180 }, { "density", 30 }, { "scatter", 0.6f }, { "spread", 1 } } },
                 { "Backwards Echo", { { "backwards", 1 }, { "length", 350 }, { "density", 5 }, { "scatter", 0 }, { "time", 500 } } },
                 { "Glass Rain", { { "chance", 2 }, { "length", 60 }, { "density", 22 }, { "scatter", 0.7f }, { "spread", 1 }, { "pitch", 12 }, { "feedback", 0.5f } } },
                 { "Stutter", { { "length", 45 }, { "density", 16 }, { "scatter", 0 }, { "time", 60 }, { "feedback", 0 }, { "mix", 0.6f } } },
                 { "Eighths In Pieces", { { "follow", 8 }, { "length", 90 }, { "density", 24 }, { "scatter", 0.1f }, { "feedback", 0.55f } } },
                 { "Fifths Adrift", { { "chance", 3 }, { "length", 300 }, { "density", 12 }, { "scatter", 0.8f }, { "feedback", 0.6f }, { "tone", 5000 }, { "spread", 1 } } },
                 { "Low Fog", { { "pitch", -12 }, { "length", 400 }, { "density", 14 }, { "scatter", 0.7f }, { "tone", 2200 }, { "feedback", 0.5f } } },
                 { "Dust", { { "length", 12 }, { "density", 28 }, { "scatter", 1 }, { "spread", 1 }, { "feedback", 0.2f }, { "mix", 0.5f } } },
                 { "Swarm", { { "chance", 1 }, { "length", 220 }, { "density", 45 }, { "scatter", 0.4f }, { "time", 90 }, { "spread", 1 } } } };
    }

    void prepareToPlay (double sr, int) override
    {
        for (auto& l : lines) l.prepare ((int) (sr * longest));
        fb.prepare (sr, feedback->get()); m.prepare (sr, mix->get()); fr.prepare (sr, freeze->isOn() ? 1.0f : 0.0f, 0.03);
        reset();
    }
    void reset() override
    {
        for (auto& l : lines) l.clear();
        for (auto& g : grains) g.left = 0;
        for (auto& o : low) o.z = 0.0f;
        for (auto& s : seen) s = 0.0f;
        for (auto& o : high) o.z = 0.0f;
        until = 0.0f; seed = 77; back[0] = back[1] = 0.0f;
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        const auto sr = (float) getSampleRate();
        fb.setTargetValue (feedback->get()); m.setTargetValue (mix->get()); fr.setTargetValue (freeze->isOn() ? 1.0f : 0.0f);
        for (auto& o : low) o.setCutoff (tone->natural(), sr);
        for (auto& o : high) o.setCutoff (60.0f, sr);
        const auto beats = noteBeats (follow->choiceIndex());
        const auto seconds = beats <= 0.0 ? 0.001f * time->natural() : (float) juce::jlimit (0.02, 2.0, beats * 60.0 / juce::jmax (1.0, clock.tempo.load (std::memory_order_relaxed)));
        const auto isFrozen = freeze->isOn();
        // As loud however many there are at once
        const auto together = juce::jmax (1.0f, 0.001f * length->natural() * density->natural());
        const auto even = 1.25f / std::sqrt (together);
        auto* l = buffer.getWritePointer (0);
        auto* r = buffer.getWritePointer (1);
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const auto again = 0.9f * fb.getNextValue(), w = m.getNextValue(), still = fr.getNextValue();
            // Frozen, the line stands still, and the grains go on picking from it
            if (! isFrozen) { lines[0].write ((l[i] + back[0]) * (1.0f - still)); lines[1].write ((r[i] + back[1]) * (1.0f - still)); }
            if (--until <= 0.0f)
            {
                until += sr / density->natural() * (1.0f + 0.6f * scatter->get() * random());
                start (seconds, sr, isFrozen);
            }
            auto wetL = 0.0f, wetR = 0.0f;
            for (auto& g : grains)
            {
                if (g.left <= 0) continue;
                const auto shape = 0.5f - 0.5f * std::cos (twoPi * (float) g.left / (float) g.length);
                wetL += lines[0].smoothAt (g.delay) * shape * g.gainL;
                wetR += lines[1].smoothAt (g.delay) * shape * g.gainR;
                g.delay = juce::jmax (1.0f, g.delay + (isFrozen ? 0.0f : 1.0f) - g.speed);
                --g.left;
            }
            wetL = low[0].low (wetL * even); wetR = low[1].low (wetR * even);
            back[0] = std::tanh (again * high[0].high (wetL)); back[1] = std::tanh (again * high[1].high (wetR));
            const MixGains g (w);
            l[i] = l[i] * g.dry + wetL * g.wet;
            r[i] = r[i] * g.dry + wetR * g.wet;
        }
        for (size_t k = 0; k < grains.size() && 3 * k + 2 < seen.size(); ++k)
        {
            const auto& g = grains[k];
            seen[3 * k].store (g.delay / sr, std::memory_order_relaxed); seen[3 * k + 1].store (g.semitones, std::memory_order_relaxed);
            seen[3 * k + 2].store (g.left > 0 ? std::sin (juce::MathConstants<float>::pi * (float) g.left / (float) g.length) : 0.0f, std::memory_order_relaxed);
        }
    }

private:
    struct Grain { int left = 0, length = 1; float delay = 0, speed = 1, gainL = 0, gainR = 0, semitones = 0; };
    static constexpr float longest = 3.4f; // seconds that it remembers

    float random() { seed = seed * 1664525u + 1013904223u; return (float) (seed >> 8) / 8388608.0f - 1.0f; } // -1 to 1
    void start (float seconds, float sr, bool isFrozen)
    {
        auto* g = std::find_if (grains.data(), grains.data() + grains.size(), [] (const Grain& x) { return x.left <= 0; });
        if (g == grains.data() + grains.size()) return;
        auto semis = pitch->natural();
        const auto luck = random();
        switch (chance->choiceIndex())
        {
            case 1: semis += 0.18f * luck; break;
            case 2: semis += luck < -0.4f ? -12.0f : luck > 0.4f ? 12.0f : 0.0f; break;
            case 3: semis += luck < -0.6f ? -12.0f : luck < -0.2f ? 0.0f : luck < 0.2f ? 7.0f : luck < 0.6f ? 12.0f : 19.0f; break;
            case 4: semis += 12.0f * luck; break;
            default: break;
        }
        semis = juce::jlimit (-36.0f, 36.0f, semis);
        const auto turned = 0.5f + 0.5f * random() < backwards->get();
        const auto speed = ratioOf (semis) * (turned ? -1.0f : 1.0f);
        g->length = juce::jmax (32, (int) (0.001f * length->natural() * sr));
        g->left = g->length;
        g->speed = speed;
        g->semitones = semis;
        // It must have room: a fast one starts further back, one going backwards nearer
        const auto travel = (speed - (isFrozen ? 0.0f : 1.0f)) * (float) g->length, most = longest * sr - 8.0f;
        const auto at = (seconds + scatter->get() * (isFrozen ? 1.0f : 0.5f) * random() * juce::jmax (0.15f, seconds)) * sr;
        g->delay = juce::jlimit (juce::jmax (2.0f, travel + 2.0f), juce::jmax (juce::jmax (2.0f, travel + 2.0f), juce::jmin (most, most + travel)), at + juce::jmax (0.0f, travel) * 0.5f);
        const auto pan = 0.5f * juce::MathConstants<float>::halfPi * (1.0f + spread->get() * random());
        g->gainL = 1.41f * std::cos (pan); g->gainR = 1.41f * std::sin (pan);
    }

    Param *time, *follow, *length, *density, *scatter, *pitch, *chance, *backwards, *spread, *feedback, *tone, *freeze, *mix;
    Line lines[2];
    std::array<Grain, 40> grains;
    OnePole low[2], high[2];
    Smooth fb, m, fr;
    float until = 0.0f, back[2] {};
    juce::uint32 seed = 77;
    std::array<std::atomic<float>, 120> seen;
};
} // namespace

std::unique_ptr<Module> createHarmonizer() { return std::make_unique<Harmonizer>(); }
std::unique_ptr<Module> createShimmer()    { return std::make_unique<Shimmer>(); }
std::unique_ptr<Module> createGrainDelay() { return std::make_unique<GrainDelay>(); }

} // namespace ek
