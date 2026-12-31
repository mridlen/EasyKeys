#include "Filter.h"
#include "EffectTools.h"
#include "FilterModels.h"
#include <juce_dsp/juce_dsp.h>
#include <bitset>

// The Filter: two filters, each of any model in FilterModels.cpp, and what moves them

namespace ek
{
namespace
{
using namespace tools;
using filters::Core;

constexpr float lowest = 20.0f, highest = 20000.0f;
const float width = std::log2 (highest / lowest); // octaves

enum Routing { onlyA, oneAfterOther, sideBySide, leftAndRight, morph };
enum Wave { sine, triangle, up, down, square, steps, wander };

float waveAt (int wave, float t, float held, float next)
{
    switch (wave)
    {
        case triangle: return 1.0f - 4.0f * std::abs (t - 0.5f);
        case up:       return 2.0f * t - 1.0f;
        case down:     return 1.0f - 2.0f * t;
        case square:   return t < 0.5f ? 1.0f : -1.0f;
        case steps:    return held;
        case wander:   return held + (next - held) * (0.5f - 0.5f * std::cos (0.5f * twoPi * t));
        default:       return std::sin (twoPi * t);
    }
}

/** What a filter does to each pitch, for the panel: it is measured on a filter like the one that plays, so that it is always true. Message thread. */
class Response
{
public:
    float at (float x, int model, float hz, float res, float shape)
    {
        const std::array<float, 4> now { (float) model, hz, res, shape };
        if (now != was) { was = now; measure (model, hz, res, shape); }
        const auto place = x * (float) (points - 1);
        const auto i = juce::jmin (points - 2, (int) place);
        return db[(size_t) i] + (place - (float) i) * (db[(size_t) i + 1] - db[(size_t) i]);
    }

private:
    void measure (int model, float hz, float res, float shape)
    {
        constexpr float rate = 48000.0f;
        const auto engine = filters::models()[(size_t) model].engine;
        if (engine == filters::Engine::hold || engine == filters::Engine::ring)
        {
            // These move sounds to other pitches, so that there is no such picture: what a held sample takes away, or where the tone is
            for (int i = 0; i < points; ++i)
            {
                const auto f = lowest * std::exp2 (width * (float) i / (float) (points - 1)) / hz, t = 0.25f * twoPi * f;
                db[(size_t) i] = engine == filters::Engine::hold ? juce::jmax (-60.0f, juce::Decibels::gainToDecibels (std::abs (std::sin (t) / t)))
                                                                 : juce::Decibels::gainToDecibels (1.0f - shape + shape * std::exp (-60.0f * juce::square (std::log2 (f))), -30.0f);
            }
            return;
        }
        if (engine == filters::Engine::gate) model = filters::indexOf ("low12"); // as it is when it is open
        if (core == nullptr) { core = std::make_unique<Core>(); core->prepare (rate); fft = std::make_unique<juce::dsp::FFT> (order); }
        if (core->model() != model) core->choose (model); else core->reset();
        std::fill (data.begin(), data.end(), 0.0f);
        data[0] = 0.02f; // softly, so that nothing overloads
        for (int i = 0; i < size; i += Core::most) { core->tune (hz, juce::jmin (res, 0.97f), shape); core->run (data.data() + i, Core::most); }
        for (int i = size / 2; i < size; ++i) data[(size_t) i] *= 2.0f - 2.0f * (float) i / (float) size;
        fft->performFrequencyOnlyForwardTransform (data.data(), true);
        for (int i = 0; i < points; ++i)
        {
            const auto bin = lowest * std::exp2 (width * (float) i / (float) (points - 1)) / rate * (float) size;
            const auto b = juce::jlimit (0, size / 2 - 1, (int) bin);
            const auto v = data[(size_t) b] + (bin - (float) b) * (data[(size_t) b + 1] - data[(size_t) b]);
            db[(size_t) i] = juce::Decibels::gainToDecibels (v / 0.02f, -80.0f);
        }
    }

    static constexpr int order = 12, size = 1 << order, points = 256;
    std::unique_ptr<Core> core;
    std::unique_ptr<juce::dsp::FFT> fft;
    std::array<float, 2 * size> data {};
    std::array<float, points> db {};
    std::array<float, 4> was { -1.0f, 0.0f, 0.0f, 0.0f };
};

//==============================================================================
/** An envelope for the whole sound, as the notes come here together: from the notes played, or from where the sound itself starts. */
class NoteEnvelope
{
public:
    enum Trigger { everyNote, firstNote, bySound };
    struct Settings { int trigger; float attack, decay, sustain, release, velocity, floor; }; // seconds; how much velocity counts; how loud a sound must be

    void reset()
    {
        held.reset();
        isPedalDown = isOpen = isRising = false;
        value = quick = slow = 0.0f;
        since = 1.0f;
    }

    void play (const juce::MidiMessage& e, const Settings& s)
    {
        if (e.isNoteOn())
        {
            const auto isFirst = held.none();
            held.set ((size_t) e.getNoteNumber());
            if (s.trigger == everyNote || (s.trigger == firstNote && isFirst)) start (1.0f - s.velocity * (1.0f - e.getFloatVelocity()));
        }
        else if (e.isNoteOff()) held.reset ((size_t) e.getNoteNumber());
        else if (e.isSustainPedalOn()) isPedalDown = true;
        else if (e.isSustainPedalOff()) isPedalDown = false;
        else if (e.isAllNotesOff() || e.isAllSoundOff()) held.reset();
        else if (e.isResetAllControllers()) isPedalDown = false;
        else return;
        if (s.trigger != bySound && held.none() && ! isPedalDown) isOpen = false;
    }

    /** A moment further, in which the sound was this loud. */
    float next (const Settings& s, float loudest, float seconds)
    {
        const auto towards = [seconds] (float time) { return 1.0f - std::exp (-seconds / time); };
        quick += (loudest - quick) * towards (loudest > quick ? 0.001f : 0.03f);
        since += seconds;
        if (since < 0.04f) slow = juce::jmax (slow, quick); // it is still the same start
        else slow += (quick - slow) * towards (0.06f);
        if (s.trigger == bySound)
        {
            if (since >= 0.04f && quick > s.floor && quick > 1.8f * slow) { start (1.0f); since = 0.0f; slow = quick; }
            else if (quick < 0.5f * s.floor) isOpen = false;
        }

        if (! isOpen) value -= value * towards (s.release / 4.6f); // there but for a hundredth in the time it says
        else if (isRising)
        {
            value += (1.25f * peak - value) * towards (s.attack / 1.6f); // aims above, and so arrives in that time
            if (value >= peak) { value = peak; isRising = false; }
        }
        else value += (s.sustain * peak - value) * towards (s.decay / 4.6f);
        if (value < 1.0e-5f) value = 0.0f;
        return value;
    }

private:
    void start (float to) // from wherever it is, so that nothing jumps
    {
        peak = to;
        isOpen = true;
        isRising = value < peak;
    }

    std::bitset<128> held;
    bool isPedalDown = false, isOpen = false, isRising = false;
    float value = 0.0f, peak = 1.0f, quick = 0.0f, slow = 0.0f, since = 1.0f;
};

class Filter final : public Module
{
public:
    Filter() : Module ({ "filter", "Filter", juce::String ((int) filters::models().size()) + " models, two at a time", 0xff5fd6d0 })
    {
        for (int f = 0; f < 2; ++f)
        {
            auto& k = knobs[(size_t) f];
            const juce::String id (f == 0 ? "A" : "B"), name (f == 0 ? " A" : " B");
            k.model = &add (modelChoice ("model" + id, "Model" + name, filters::indexOf (f == 0 ? "ladder24" : "high12")));
            k.cutoff = &add (Param::logarithmic ("cutoff" + id, "Cutoff" + name, lowest, highest, f == 0 ? 1200.0f : 200.0f, "Hz"));
            k.resonance = &add (Param::percent ("resonance" + id, "Resonance" + name, f == 0 ? 0.3f : 0.0f));
            k.shape = &add (shapeOf ("shape" + id, "Character" + name, *k.model));
        }
        routing = &add (Param::choice ("routing", "Filters", { "Only A", "A into B", "Side by side", "A left, B right", "Morph" }, onlyA));
        blend = &add (Param::percent ("blend", "A to B", 0.5f));
        drive = &add (Param::linear ("drive", "Drive", 0.0f, 36.0f, 0.0f, "dB", 1));
        mix = &add (Param::percent ("mix", "Mix", 1.0f));
        level = &add (Param::linear ("level", "Level", -18.0f, 18.0f, 0.0f, "dB", 1));

        wave = &add (Param::choice ("wave", "LFO shape", { "Sine", "Triangle", "Up", "Down", "Square", "Steps", "Wander" }, sine));
        rate = &add (Param::logarithmic ("rate", "LFO speed", 0.02f, 40.0f, 0.5f, "Hz"));
        follow = &add (Param::choice ("follow", "Follow tempo", noteNames(), 0));
        amount = &add (octaves ("amount", "LFO amount", 5.0f));
        stereo = &add (Param::percent ("stereo", "LFO between the sides", 0.0f));
        morphing = &add (both ("morphing", "LFO to A to B"));

        touch = &add (octaves ("touch", "Touch amount", 6.0f));
        sense = &add (Param::linear ("sense", "Sensitivity", -12.0f, 36.0f, 12.0f, "dB", 0));
        attack = &add (Param::logarithmic ("attack", "Attack", 0.5f, 500.0f, 5.0f, "ms"));
        release = &add (Param::logarithmic ("release", "Release", 10.0f, 3000.0f, 180.0f, "ms"));

        envTrigger = &add (Param::choice ("envTrigger", "Envelope starts with", { "Every note", "The first note", "The sound" }, NoteEnvelope::everyNote));
        envAttack = &add (Param::logarithmic ("envAttack", "Envelope attack", 1.0f, 5000.0f, 5.0f, "ms"));
        envDecay = &add (Param::logarithmic ("envDecay", "Envelope decay", 5.0f, 10000.0f, 400.0f, "ms"));
        envSustain = &add (Param::percent ("envSustain", "Envelope sustain", 0.3f));
        envRelease = &add (Param::logarithmic ("envRelease", "Envelope release", 5.0f, 10000.0f, 300.0f, "ms"));
        envAmount = &add (octaves ("envAmount", "Envelope amount", 7.0f));
        envVelocity = &add (Param::percent ("envVelocity", "Velocity to envelope", 0.5f));
        envMorph = &add (both ("envMorph", "Envelope to A to B"));

        keys = &add (both ("keys", "Follow the keys"));
        spread = &add (octaves ("spread", "Sides apart", 2.0f));
    }

    std::vector<Page> panel() override
    {
        const auto picture = [this] (int f)
        {
            const juce::String id (f == 0 ? "A" : "B");
            auto g = curveGraph ([this, f] (float x)
            {
                const auto& k = knobs[(size_t) f];
                const auto db = pictures[(size_t) f].at (x, k.model->choiceIndex(), shown[(size_t) f].load(), k.resonance->get(), k.shape->get());
                return juce::jlimit (0.0f, 1.0f, 0.62f + db / 64.0f);
            }, { "model" + id, "cutoff" + id, "resonance" + id, "shape" + id }, "cutoff" + id, "resonance" + id);
            g.live = true;
            return g;
        };
        const auto onlyWithB = [] (Control c) { c.onlyWhen = "routing"; c.is = onlyA; c.isNot = true; return c; };
        Section a { "Filter A", 1.15f, { { { "modelA", "Model" } }, { { "cutoffA", "Cutoff" }, { "resonanceA", "Resonance" }, { "shapeA", "Character" } } }, picture (0) };
        Section b { "Filter B", 1.15f, { { onlyWithB ({ "modelB", "Model" }) },
                                        { onlyWithB ({ "cutoffB", "Cutoff" }), onlyWithB ({ "resonanceB", "Resonance" }), onlyWithB ({ "shapeB", "Character" }) } }, picture (1) };
        Section all { "Together", 1.3f, { { { "routing", "Filters" } }, { { "drive", "Drive" }, onlyWithB ({ "blend", "A to B" }), { "mix", "Mix" }, { "level", "Level" } } } };
        Section lfo { "LFO", 1.5f, { { { "wave", "Shape" }, { "follow", "Tempo" } },
                                     { { "rate", "Speed" }, { "amount", "Amount" }, { "stereo", "Stereo" }, onlyWithB ({ "morphing", "Morph" }) } } };
        Section played { "How hard you play", 1.4f, { { { "touch", "Amount" }, { "sense", "Sensitivity" }, { "attack", "Attack" }, { "release", "Release" } } } };
        Section where { "Keys and sides", 0.8f, { { { "keys", "Keys" }, { "spread", "Apart" } } } };
        Graph shape;
        shape.type = Graph::Type::envelope;
        shape.adsr = { "envAttack", "envDecay", "envSustain", "envRelease" };
        Control velocity { "envVelocity", "Velocity" };
        velocity.onlyWhen = "envTrigger"; velocity.is = NoteEnvelope::bySound; velocity.isNot = true;
        Section notes { "Envelope, from the notes", 1.0f, { { { "envTrigger", "Starts with" } },
                                                            { { "envAmount", "Amount" }, { "envAttack", "Attack" }, { "envDecay", "Decay" }, { "envSustain", "Sustain" }, { "envRelease", "Release" },
                                                              velocity, onlyWithB ({ "envMorph", "Morph" }) } }, shape };
        return { { "Filters", { { a, b, all } } }, { "Movement", { { notes }, { lfo, played, where } } } };
    }

    std::vector<FactoryPreset> factoryPresets() const override { return filterPresets(); }

    //==============================================================================
    void prepareToPlay (double sr, int block) override
    {
        // Twice as fast inside, for the models that distort
        isTwice = sr < 80000.0;
        inner = (float) (isTwice ? 2.0 * sr : sr);
        oversampler = std::make_unique<juce::dsp::Oversampling<float>> (2, isTwice ? 1 : 0, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, false);
        oversampler->initProcessing ((size_t) block);
        for (auto& pair : cores) for (auto& c : pair) for (auto& core : c) core.prepare (inner);
        const auto slow = sr / step;
        for (size_t f = 0; f < 2; ++f)
        {
            auto& s = smooth[f];
            s.cutoff.prepare (slow, knobs[f].cutoff->get()); s.resonance.prepare (slow, knobs[f].resonance->get()); s.shape.prepare (slow, knobs[f].shape->get());
            chosen[f] = knobs[f].model->choiceIndex();
            for (auto& pair : cores[f]) for (auto& core : pair) core.choose (chosen[f]);
            fade[f] = 1.0f;
        }
        const auto w = waysNow();
        for (size_t i = 0; i < ways.size(); ++i) ways[i].prepare (slow, w[i]);
        dr.prepare (slow, drive->natural()); m.prepare (slow, mix->get()); out.prepare (slow, juce::Decibels::decibelsToGain (level->natural()));
        keyed.prepare (slow, key);
        turn.at = 0.0f;
        wasAside = mix->get() == 0.0f;
        for (size_t ch = 0; ch < 2; ++ch)
        {
            const auto wet = mix->get() * juce::Decibels::decibelsToGain (level->natural());
            lastWays[ch] = { w[ch] * wet, w[wayB + ch] * wet, 1.0f - mix->get(), 0.0f };
            swayed[ch] = 0.0f;
        }
        for (auto& x : original.x) x.resize ((size_t) block);
        reset();
    }

    void reset() override
    {
        if (oversampler != nullptr) oversampler->reset();
        for (auto& f : cores) for (auto& pair : f) for (auto& core : pair) core.reset();
        heard = 0.0f;
        silence = 0;
        envelope.reset(); // keys let go of while this was off were not heard of
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {
        const auto sr = (float) getSampleRate();
        const auto n = buffer.getNumSamples();
        if (n == 0) return;
        for (size_t f = 0; f < 2; ++f)
        {
            smooth[f].cutoff.setTargetValue (knobs[f].cutoff->get());
            smooth[f].resonance.setTargetValue (knobs[f].resonance->get());
            smooth[f].shape.setTargetValue (knobs[f].shape->get());
        }
        const auto w = waysNow();
        for (size_t i = 0; i < ways.size(); ++i) ways[i].setTargetValue (w[i]);
        dr.setTargetValue (drive->natural()); m.setTargetValue (mix->get()); out.setTargetValue (juce::Decibels::decibelsToGain (level->natural()));

        const auto rises = 1.0f - std::exp (-1000.0f / (attack->natural() * sr)), falls = 1.0f - std::exp (-1000.0f / (release->natural() * sr));
        const auto sensitive = juce::Decibels::decibelsToGain (sense->natural());
        const auto beats = noteBeats (follow->choiceIndex());
        const NoteEnvelope::Settings env { envTrigger->choiceIndex(), 0.001f * envAttack->natural(), 0.001f * envDecay->natural(), envSustain->get(), 0.001f * envRelease->natural(),
                                           envVelocity->get(), 0.01f * juce::Decibels::decibelsToGain (12.0f - sense->natural()) };
        const auto envOctaves = envAmount->natural(), envMorphs = 0.01f * envMorph->natural();
        const auto isB = routing->choiceIndex() != onlyA || ways[wayB].isSmoothing() || ways[wayB].getCurrentValue() > 0.0f || ways[wayB + 1].getCurrentValue() > 0.0f;
        if (isB && ! wasB) for (auto& pair : cores[1]) for (auto& core : pair) core.reset();
        wasB = isB;

        // What was heard is needed as it is, and as it comes out of the oversampling, which turns the phase of the highest sounds
        juce::dsp::AudioBlock<float> whole (buffer);
        const float* plain[] { buffer.getReadPointer (0), buffer.getReadPointer (1) };
        auto fast = oversampler->processSamplesUp (whole);
        float* x[] { fast.getChannelPointer (0), fast.getChannelPointer (1) };
        const auto per = isTwice ? 2 : 1;

        auto event = midi.begin();
        for (int at = 0; at < n; at += step)
        {
            const auto count = juce::jmin (step, n - at);
            for (; event != midi.end() && (*event).samplePosition < at + count; ++event)
                if ((*event).numBytes <= 3)
                {
                    const auto e = (*event).getMessage();
                    if (e.isNoteOn()) key = (float) (e.getNoteNumber() - 60) / 12.0f;
                    envelope.play (e, env);
                }

            auto loudest = 0.0f;
            for (int i = at; i < at + count; ++i)
            {
                const auto now = juce::jmax (std::abs (plain[0][i]), std::abs (plain[1][i]));
                loudest = juce::jmax (loudest, now);
                heard += (now - heard) * (now > heard ? rises : falls);
            }
            silence = loudest > 1.0e-4f ? 0 : juce::jmin (silence + count, (int) (2.0f * sr));
            const auto calm = juce::jlimit (0.0f, 1.0f, ((float) silence / sr - 0.3f) * 2.0f); // what rings by itself goes when the playing does

            // The LFO, and what else moves the cutoffs, in octaves
            const auto before = turn.at;
            turn.go (clock, beats, rate->natural(), sr, count);
            if (turn.at < before - 0.5f) for (auto& h : held) { h.now = h.next; h.next = random(); }
            const auto apart = 0.5f * stereo->get();
            float sway[2];
            for (size_t ch = 0; ch < 2; ++ch)
            {
                auto t = turn.at + (ch == 1 ? apart : 0.0f);
                if (t >= 1.0f) t -= 1.0f;
                // Chance has a line of its own for each side, which comes nearer the other's with less Stereo
                const auto mixOf = [&] (float a, float b) { return ch == 0 ? a : a + (b - a) * stereo->get(); };
                sway[ch] = wave->choiceIndex() >= steps ? waveAt (wave->choiceIndex(), turn.at, mixOf (held[0].now, held[1].now), mixOf (held[0].next, held[1].next))
                                                         : waveAt (wave->choiceIndex(), t, 0.0f, 0.0f);
                swayed[ch] += (sway[ch] - swayed[ch]) * juce::jmin (1.0f, 400.0f * (float) count / sr); // edges take a moment, so that they don't click
            }
            keyed.setTargetValue (key);
            const auto pressed = 1.0f - std::exp (-1.6f * sensitive * heard);
            const auto opened = envelope.next (env, loudest, (float) count / sr);
            const auto together = envOctaves * opened + touch->natural() * pressed + 0.01f * keys->natural() * keyed.getNextValue();
            const auto sides = 0.5f * spread->natural();

            const auto db = dr.getNextValue();
            const auto push = juce::Decibels::decibelsToGain (db), ease = std::pow (push, -0.6f), dirt = juce::jmin (1.0f, db / 6.0f);
            const auto w1 = m.getNextValue(), g1 = out.getNextValue();
            std::array<float, numWays> way;
            for (size_t i = 0; i < ways.size(); ++i) way[i] = ways[i].getNextValue();
            for (size_t f = 0; f < 2; ++f) if (fade[f] >= 1.0f && chosen[f] != knobs[f].model->choiceIndex() && (f == 0 || isB)) change (f);

            const auto many = count * per;
            for (size_t ch = 0; ch < 2; ++ch)
            {
                float a[Core::most], b[Core::most], dry[Core::most];
                auto* y = x[ch] + at * per;
                std::copy (y, y + many, dry);
                for (int i = 0; i < many; ++i) { const auto v = push * y[i]; a[i] = b[i] = ease * (v + dirt * (std::tanh (v) - v)); }

                const auto by = together + amount->natural() * swayed[ch] + (ch == 0 ? -sides : sides);
                run (0, ch, a, many, by, calm, count);
                if (isB)
                {
                    const auto into = way[wayInto];
                    for (int i = 0; i < many; ++i) b[i] += into * (a[i] - b[i]);
                    run (1, ch, b, many, by, calm, count);
                }
                auto toA = way[ch], toB = way[wayB + ch];
                if (const auto move = (0.005f * morphing->natural() * swayed[ch] + envMorphs * opened) * way[wayMorph]; move != 0.0f)
                {
                    toB = juce::jlimit (0.0f, 1.0f, toB + move);
                    toA = 1.0f - toB;
                }
                auto& last = lastWays[ch];
                const std::array<float, 4> next { toA * g1 * w1, isB ? toB * g1 * w1 : 0.0f, 1.0f - w1, 0.0f };
                for (int i = 0; i < many; ++i)
                {
                    const auto f = (float) (i + 1) / (float) many;
                    const auto of = [&] (size_t k) { return last[k] + f * (next[k] - last[k]); };
                    y[i] = of (0) * a[i] + (isB ? of (1) * b[i] : 0.0f) + of (2) * dry[i];
                }
                last = next;
            }
            for (auto& f : fade) f = juce::jmin (1.0f, f + (float) count / (0.02f * sr));
            for (auto& s : smooth) { s.cutoff.getNextValue(); s.resonance.getNextValue(); s.shape.getNextValue(); }
        }

        // With nothing of the filter, what came in goes out exactly as it was
        const auto isAside = mix->get() == 0.0f && ! m.isSmoothing();
        if (isAside && wasAside) return;
        const float* from[] { plain[0], plain[1] };
        for (int ch = 0; ch < 2; ++ch) original.copyFromIfRoom (ch, from[ch], n);
        oversampler->processSamplesDown (whole);
        if (isAside != wasAside && original.has (n))
            for (int ch = 0; ch < 2; ++ch)
            {
                auto* y = buffer.getWritePointer (ch);
                for (int i = 0; i < n; ++i) { const auto f = (float) (i + 1) / (float) n, o = isAside ? f : 1.0f - f; y[i] += o * (original.at (ch, i) - y[i]); }
            }
        wasAside = isAside;
    }

protected:
    // The models by name, so that the list can grow in any order
    juce::String madeBy() const override { return "FSM's are by Krzysztof Foltman (LGPL), changed for EasyKeys"; }

    void saveExtra (juce::XmlElement& xml) const override
    {
        for (size_t f = 0; f < 2; ++f)
        {
            const auto* name = f == 0 ? "modelA" : "modelB";
            xml.setAttribute (name, filters::models()[(size_t) knobs[f].model->choiceIndex()].id);
            if (auto* p = xml.getChildByAttribute ("id", name)) p->removeAttribute ("value"); // where it is in the list may change
        }
    }
    void loadExtra (const juce::XmlElement& xml) override
    {
        for (size_t f = 0; f < 2; ++f)
            if (const auto i = filters::indexOf (xml.getStringAttribute (f == 0 ? "modelA" : "modelB").toRawUTF8()); i >= 0)
                knobs[f].model->set (positionOf (*knobs[f].model, (float) i));
    }

private:
    static constexpr int step = 8; // samples from one setting of the filters to the next
    enum { wayA = 0, wayB = 2, wayInto = 4, wayMorph = 5, numWays = 6 }; // A and B to the left and the right; A into B; whether the LFO may morph

    static Param::Spec modelChoice (const juce::String& id, const juce::String& name, int usual)
    {
        juce::StringArray names;
        for (const auto& x : filters::models()) names.add (x.name);
        auto spec = Param::choice (id, name, names, usual);
        for (int i = 0; i < (int) filters::models().size(); ++i)
        {
            const auto& x = filters::models()[(size_t) i];
            const auto family = juce::String (filters::nameOf (x.family));
            if (spec.groups.empty() || spec.groups.back().name != family) spec.groups.push_back ({ family, i });
            spec.about.add (x.about);
        }
        return spec;
    }
    static Param::Spec shapeOf (const juce::String& id, const juce::String& name, Param& model)
    {
        auto spec = Param::percent (id, name, 0.5f);
        spec.calledNow = [&model] { return juce::String (filters::models()[(size_t) model.choiceIndex()].shape); };
        spec.callers.push_back (&model);
        spec.toText = [&model] (float v) { return juce::String (filters::models()[(size_t) model.choiceIndex()].shape) + " " + juce::String (juce::roundToInt (100.0f * v)) + "%"; };
        return spec;
    }
    static Param::Spec octaves (const juce::String& id, const juce::String& name, float most)
    {
        auto spec = Param::linear (id, name, -most, most, 0.0f, "oct", 2);
        spec.bipolar = true;
        return spec;
    }
    static Param::Spec both (const juce::String& id, const juce::String& name)
    {
        auto spec = Param::linear (id, name, -100.0f, 100.0f, 0.0f, "%");
        spec.bipolar = true;
        return spec;
    }

    std::array<float, numWays> waysNow() const
    {
        const auto b = blend->get();
        switch (routing->choiceIndex())
        {
            case oneAfterOther: return { 0, 0, 1, 1, 1, 0 };
            case sideBySide:    { const auto a = 0.7f * juce::jmin (1.0f, 2.0f - 2.0f * b), c = 0.7f * juce::jmin (1.0f, 2.0f * b); return { a, a, c, c, 0, 0 }; }
            case leftAndRight:  return { 1, 0, 0, 1, 0, 0 };
            case morph:         return { 1.0f - b, 1.0f - b, b, b, 0, 1 };
            default:            return { 1, 1, 0, 0, 0, 0 };
        }
    }

    float random() { seed = seed * 1664525u + 1013904223u; return (float) (seed >> 8) / 8388608.0f - 1.0f; }

    /** Another model: the one that played fades out while the new one starts. */
    void change (size_t f)
    {
        chosen[f] = knobs[f].model->choiceIndex();
        for (auto& pair : cores[f]) { std::swap (pair[0], pair[1]); pair[0].choose (chosen[f]); }
        fade[f] = 0.0f;
    }

    void run (size_t f, size_t ch, float* x, int many, float by, float calm, int count)
    {
        auto& s = smooth[f];
        const auto hz = juce::jlimit (lowest, highest, lowest * std::exp2 (width * s.cutoff.getCurrentValue() + by));
        if (ch == 0) shown[f] = hz;
        auto& pair = cores[f][ch];
        const auto from = fade[f];
        float old[Core::most];
        if (from < 1.0f) std::copy (x, x + many, old);
        pair[0].tune (hz, s.resonance.getCurrentValue(), s.shape.getCurrentValue(), calm);
        pair[0].run (x, many);
        if (from >= 1.0f) return;
        pair[1].tune (hz, s.resonance.getCurrentValue(), s.shape.getCurrentValue(), calm);
        pair[1].run (old, many);
        const auto to = juce::jmin (1.0f, from + (float) count / (0.02f * (float) getSampleRate()));
        for (int i = 0; i < many; ++i) { const auto g = from + (to - from) * (float) (i + 1) / (float) many; x[i] = old[i] + g * (x[i] - old[i]); }
    }

    /** What came in, kept for a moment. */
    struct Original
    {
        std::array<std::vector<float>, 2> x;
        void copyFromIfRoom (int ch, const float* from, int n) { if (has (n)) std::copy (from, from + n, x[(size_t) ch].begin()); }
        bool has (int n) const { return n <= (int) x[0].size(); }
        float at (int ch, int i) const { return x[(size_t) ch][(size_t) i]; }
    };

    struct Knobs { Param *model, *cutoff, *resonance, *shape; };
    std::array<Knobs, 2> knobs;
    Param *routing, *blend, *drive, *mix, *level, *wave, *rate, *follow, *amount, *stereo, *morphing, *touch, *sense, *attack, *release, *keys, *spread;
    Param *envTrigger, *envAttack, *envDecay, *envSustain, *envRelease, *envAmount, *envVelocity, *envMorph;

    std::unique_ptr<juce::dsp::Oversampling<float>> oversampler;
    bool isTwice = true, wasB = false, wasAside = false;
    float inner = 96000.0f;
    std::array<std::array<std::array<Core, 2>, 2>, 2> cores; // of a filter, of a side: the one that plays, and the one before it
    std::array<int, 2> chosen {};
    std::array<float, 2> fade { 1.0f, 1.0f };
    struct Moving { Smooth cutoff, resonance, shape; };
    std::array<Moving, 2> smooth;
    std::array<Smooth, numWays> ways;
    std::array<std::array<float, 4>, 2> lastWays {};
    Smooth dr, m, out, keyed;
    Turn turn;
    NoteEnvelope envelope;
    struct Held { float now = 0.3f, next = -0.4f; };
    std::array<Held, 2> held;
    float swayed[2] {}, heard = 0.0f, key = 0.0f;
    int silence = 0;
    juce::uint32 seed = 11;
    Original original;

    std::array<std::atomic<float>, 2> shown { 1200.0f, 200.0f };
    std::array<Response, 2> pictures;
};
} // namespace

std::unique_ptr<Module> createFilter() { return std::make_unique<Filter>(); }

} // namespace ek
