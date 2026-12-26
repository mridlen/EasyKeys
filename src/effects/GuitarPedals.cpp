#include "Effects.h"
#include "Grains.h"
#include "GuitarPedals.h"

#include <juce_dsp/juce_dsp.h>

// Pedals for the pedalboard that aren't effects of their own elsewhere: distortions made the way that guitar pedals are,
// an octaver, a bender, a vibe, filters, and a few tools. All stereo, and nothing is allocated while they play.

namespace ek
{
using namespace tools;

namespace
{
std::vector<Page> onePage (const juce::String& name, std::vector<Control> knobs, Graph g = {})
{
    return { { name, { { { name, 1.0f, { std::move (knobs) }, std::move (g) } } } } };
}

/** Where a pedal under the foot is: what is set on the panel, or the mod wheel or an expression pedal once that moves. The
    volume pedal follows only the volume controller, so that one foot on a wah doesn't also turn everything down. */
struct Foot
{
    float at = 0.0f, set = -1.0f, now = 0.0f;
    float follow (float panel, const juce::MidiBuffer& midi, bool isVolume = false)
    {
        if (panel != set) { set = at = panel; }
        for (const auto e : midi)
            if (const auto m = e.getMessage(); isVolume ? m.isControllerOfType (7) : m.isControllerOfType (1) || m.isControllerOfType (11)) at = (float) m.getControllerValue() / 127.0f;
        return at;
    }
};

/** A filter with a low, a band and a high output that can be swept without a sound of its own. */
struct Sweep
{
    float a = 0, b = 0;
    void clear() { a = b = 0.0f; }
    struct Out { float low, band, high; };
    Out tick (float x, float g, float k)
    {
        const auto h = (x - (g + k) * a - b) / (1.0f + g * (g + k));
        const auto band = g * h + a, low = g * band + b;
        a = g * h + band;
        b = g * band + low;
        return { low, band, h };
    }
    static float slope (float hz, double sr) { return std::tan (juce::MathConstants<float>::pi * juce::jmin (hz, (float) sr * 0.45f) / (float) sr); }
};
} // namespace

//==============================================================================
const juce::StringArray& stompModels()
{
    static const juce::StringArray all { "Green overdrive", "Transparent overdrive", "Orange distortion", "Rodent distortion", "High-gain metal",
                                         "Round fuzz", "Sustaining fuzz", "Octave fuzz", "Bass overdrive", "Bass fuzz" };
    return all;
}

namespace
{
/** What makes one distortion pedal unlike another: what it cuts before it distorts, how it clips, and its tone control. */
struct Circuit
{
    enum Clip { soft, uneven, hard, germanium, twice, octave };
    Clip clip;
    float least, most;       // dB of gain, for the drive at both ends
    float cutHz;             // lows that are kept out of the clipping
    float under;             // how much of the clean sound goes round it, inside the pedal
    float roundHz;           // highs that are lost in the clipping
    float dark, bright;      // the tone control, Hz at both ends
    float humpHz, humpDb;    // a bump or a dip after it
    float scoop;             // how far the tone control is of the kind that has a dip in the middle, 0 to 1
};
const Circuit circuits[] {
    { Circuit::soft,      6.0f, 40.0f, 720.0f, 0.9f, 5500.0f,  700.0f, 5200.0f, 800.0f,  3.0f, 0.0f },  // Green
    { Circuit::hard,      2.0f, 34.0f, 330.0f, 1.0f, 9000.0f, 1500.0f, 9000.0f, 1000.0f, 1.0f, 0.0f },  // Transparent
    { Circuit::hard,     14.0f, 50.0f,  90.0f, 0.0f, 7200.0f,  900.0f, 7500.0f, 500.0f, -4.0f, 0.5f },  // Orange
    { Circuit::hard,     16.0f, 58.0f,  60.0f, 0.0f, 4200.0f,  475.0f, 9000.0f, 1000.0f, 1.5f, 0.0f },  // Rodent
    { Circuit::twice,    22.0f, 60.0f, 180.0f, 0.0f, 6500.0f, 1800.0f, 8000.0f, 650.0f, -9.0f, 0.0f },  // Metal
    { Circuit::germanium, 8.0f, 46.0f,  40.0f, 0.0f, 6000.0f, 1200.0f, 8000.0f, 300.0f,  1.0f, 0.0f },  // Round fuzz
    { Circuit::twice,    18.0f, 54.0f,  70.0f, 0.0f, 3200.0f,  400.0f, 5000.0f, 120.0f,  2.0f, 1.0f },  // Sustaining
    { Circuit::octave,   16.0f, 48.0f, 160.0f, 0.0f, 7000.0f, 1200.0f, 8000.0f, 1000.0f, 0.0f, 0.4f },  // Octave
    { Circuit::uneven,    4.0f, 40.0f, 250.0f, 0.5f, 4500.0f,  600.0f, 5000.0f, 700.0f,  2.0f, 0.0f },  // Bass overdrive
    { Circuit::twice,    12.0f, 50.0f,  35.0f, 0.0f, 3000.0f,  350.0f, 4500.0f, 90.0f,   2.0f, 0.6f }   // Bass fuzz
};
constexpr int numCircuits = (int) std::size (circuits);
} // namespace

/** What a pedal's clipping does to a sample. */
static float clipped (Circuit::Clip clip, float x)
{
    switch (clip)
    {
        case Circuit::soft:   return std::tanh (x);
        case Circuit::uneven: return x > 0.0f ? std::tanh (x) : x / (1.0f - 0.7f * x);
        case Circuit::hard:   { const auto v = x * x; return x / std::sqrt (std::sqrt (1.0f + v * v)); } // two diodes, with only a small bend
        case Circuit::germanium:
        {
            // Off the middle of what it can do, so that one side is flat long before the other
            constexpr auto rest = 0.35f;
            const auto f = [] (float v) { return v > 0.0f ? 1.0f - std::exp (-1.6f * v) : 0.75f * std::tanh (1.6f * v / 0.75f); };
            return f (x + rest) - f (rest);
        }
        case Circuit::octave: { const auto v = std::abs (x); return 1.6f * std::tanh (v); } // both halves upwards: twice as many turns
        case Circuit::twice:  break;
    }
    return std::tanh (2.4f * std::tanh (x));
}

float stompShape (int model, float x) { return clipped (circuits[juce::jlimit (0, numCircuits - 1, model)].clip, x); }

namespace
{
class StompDrive final : public Module
{
public:
    StompDrive() : Module ({ "stomp", "Drive pedal", "Overdrive, distortion and fuzz as guitar pedals make them", 0xffff7a4a })
    {
        model = &add (Param::choice ("model", "Circuit", stompModels(), 0));
        drive = &add (Param::percent ("drive", "Drive", 0.5f));
        tone = &add (Param::percent ("tone", "Tone", 0.5f));
        lows = &add (Param::linear ("lows", "Lows", -12.0f, 12.0f, 0.0f, "dB", 1));
        clean = &add (Param::percent ("clean", "Clean blend", 0.0f));
        level = &add (Param::linear ("level", "Level", -18.0f, 12.0f, 0.0f, "dB", 1));
    }

    std::vector<Page> panel() override
    {
        return onePage ("Drive", { { "model", "Circuit" }, { "drive", "Drive" }, { "tone", "Tone" }, { "lows", "Lows" }, { "clean", "Clean" }, { "level", "Level" } });
    }

    void prepareToPlay (double sr, int maxBlock) override
    {
        oversampler.initProcessing ((size_t) maxBlock);
        dry.setSize (2, maxBlock);
        now = wanted();
        push.prepare (sr * 4.0, gain()); blend.prepare (sr, clean->get()); out.prepare (sr, loudness()); fade.prepare (sr, 1.0f, 0.01);
        toneNow = tone->get(); lowsNow = lows->natural();
        reset();
    }

    void reset() override
    {
        oversampler.reset();
        for (auto* f : { &cut, &hump, &shelf, &body, &air }) f->clear();
        for (int ch = 0; ch < 2; ++ch) for (auto* f : { &dc[ch], &round[ch], &round2[ch], &toneLow[ch], &toneLow2[ch] }) f->z = 0.0f;
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        const auto n = buffer.getNumSamples();
        const auto sr = getSampleRate();
        if (wanted() != now && fade.getTargetValue() == 1.0f) fade.setTargetValue (0.0f);
        if (fade.getTargetValue() == 0.0f && ! fade.isSmoothing()) { now = wanted(); reset(); push.setCurrentAndTargetValue (gain()); fade.setTargetValue (1.0f); }
        const auto& c = circuits[now];
        const auto amount = 1.0f - std::exp (-(float) n / (0.03f * (float) sr));
        toneNow += (tone->get() - toneNow) * amount;
        lowsNow += (lows->natural() - lowsNow) * amount;
        push.setTargetValue (gain()); blend.setTargetValue (clean->get()); out.setTargetValue (loudness());

        cut.set (Biquad::highPass, c.cutHz, 0.6f, 0.0f, sr);
        hump.set (Biquad::peak, c.humpHz, 0.7f, c.humpDb, sr);
        shelf.set (Biquad::lowShelf, 180.0f, 0.7f, std::abs (lowsNow) < 0.05f ? 0.0f : lowsNow, sr);
        const auto hz = c.dark * std::pow (c.bright / c.dark, toneNow);
        // The other kind of tone control turns from a dark sound to a thin one, and in the middle has some of both
        body.set (Biquad::lowPass, 420.0f, 0.6f, 0.0f, sr);
        air.set (Biquad::highPass, 1100.0f, 0.6f, 0.0f, sr);
        for (int ch = 0; ch < 2; ++ch)
        {
            dc[ch].setCutoff (20.0f, sr);
            round[ch].setCutoff (c.roundHz, sr * 4.0); round2[ch].setCutoff (c.roundHz * 1.6f, sr * 4.0);
            toneLow[ch].setCutoff (hz, sr); toneLow2[ch].setCutoff (hz * 1.8f, sr);
        }

        for (int ch = 0; ch < 2; ++ch)
        {
            dry.copyFrom (ch, 0, buffer, ch, 0, n);
            auto* x = buffer.getWritePointer (ch);
            for (int i = 0; i < n; ++i) x[i] = cut.tick (ch, x[i]);
        }
        juce::dsp::AudioBlock<float> block (buffer.getArrayOfWritePointers(), 2, (size_t) n);
        auto big = oversampler.processSamplesUp (block);
        auto *l = big.getChannelPointer (0), *r = big.getChannelPointer (1);
        for (size_t i = 0; i < big.getNumSamples(); ++i)
        {
            const auto g = push.getNextValue();
            l[i] = round2[0].low (round[0].low (clipped (c.clip, l[i] * g)));
            r[i] = round2[1].low (round[1].low (clipped (c.clip, r[i] * g)));
        }
        oversampler.processSamplesDown (block);

        l = buffer.getWritePointer (0); r = buffer.getWritePointer (1);
        for (int i = 0; i < n; ++i)
        {
            const auto g = juce::Decibels::decibelsToGain (out.getNextValue()) * fade.getNextValue(), b = blend.getNextValue();
            for (int ch = 0; ch < 2; ++ch)
            {
                auto* x = ch == 0 ? l : r;
                const auto in = dry.getSample (ch, i);
                auto y = dc[ch].high (x[i]) + c.under * in;
                const auto plain = toneLow2[ch].low (toneLow[ch].low (y));
                const auto dipped = 1.5f * (body.tick (ch, y) * (1.0f - toneNow) + air.tick (ch, y) * toneNow);
                y = shelf.tick (ch, hump.tick (ch, plain + (dipped - plain) * c.scoop));
                x[i] = y * g * (1.0f - b) + in * b * juce::jmin (1.0f, fade.getCurrentValue() + b);
            }
        }
    }

private:
    int wanted() const { return juce::jlimit (0, numCircuits - 1, model->choiceIndex()); }
    float gain() const { const auto& c = circuits[now]; return juce::Decibels::decibelsToGain (c.least + (c.most - c.least) * drive->get()); }
    /** Keeps a guitar about as loud as it came in, whatever the circuit and the drive: measured, at a drive of 0, 50 and 100%. */
    float loudness() const
    {
        const auto d = drive->get();
        const auto& e = stompEven[(size_t) now];
        return level->natural() + (d < 0.5f ? e[0] + (e[1] - e[0]) * 2.0f * d : e[1] + (e[2] - e[1]) * (2.0f * d - 1.0f));
    }

    Param *model, *drive, *tone, *lows, *clean, *level;
    juce::dsp::Oversampling<float> oversampler { 2, 2, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, false };
    juce::AudioBuffer<float> dry;
    Biquad cut, hump, shelf, body, air;
    OnePole dc[2], round[2], round2[2], toneLow[2], toneLow2[2];
    Smooth push, blend, out, fade;
    int now = 0;
    float toneNow = 0.5f, lowsNow = 0.0f;
};

//==============================================================================
/** One and two octaves below, as the old pedals did it: a switch that turns over at every wave, or at every other one. */
class Octaver final : public Module
{
public:
    Octaver() : Module ({ "octaver", "Octaver", "One and two octaves below, for one note at a time", 0xffb58cff })
    {
        one = &add (Param::percent ("one", "One below", 0.7f));
        two = &add (Param::percent ("two", "Two below", 0.0f));
        up = &add (Param::percent ("up", "One above", 0.0f));
        plain = &add (Param::percent ("plain", "Your sound", 0.8f));
        tone = &add (Param::logarithmic ("tone", "Tone", 150.0f, 3000.0f, 700.0f, "Hz"));
    }
    std::vector<Page> panel() override { return onePage ("Octaver", { { "one", "One below" }, { "two", "Two below" }, { "up", "One above" }, { "plain", "Your sound" }, { "tone", "Tone" } }); }

    void prepareToPlay (double sr, int) override
    {
        for (auto [s, p] : { std::pair (&a, one), { &b, two }, { &c, up }, { &d, plain } }) s->prepare (sr, p->get());
        reset();
    }
    void reset() override
    {
        for (auto* f : { &first, &second, &under, &under2, &dc }) f->z = 0.0f;
        high = low = 0.0f; isUp = false; half = quarter = 1.0f; halfNow = quarterNow = 1.0f;
    }
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        const auto sr = getSampleRate();
        for (auto [s, p] : { std::pair (&a, one), { &b, two }, { &c, up }, { &d, plain } }) s->setTargetValue (p->get());
        first.setCutoff (330.0f, sr); second.setCutoff (330.0f, sr); // the wave without its overtones, so that it is counted once
        under.setCutoff (tone->natural(), sr); under2.setCutoff (tone->natural(), sr); dc.setCutoff (30.0f, sr);
        const auto lets = std::exp (-1.0f / (0.06f * (float) sr)), turns = pace (0.0004f, sr);
        auto *l = buffer.getWritePointer (0), *r = buffer.getWritePointer (1);
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const auto in = 0.5f * (l[i] + r[i]);
            const auto x = second.low (first.low (in));
            high = juce::jmax (x, high * lets);
            low = juce::jmin (x, low * lets);
            if (! isUp && x > 0.35f * high && high > 1.0e-4f) { isUp = true; half = -half; if (half > 0.0f) quarter = -quarter; }
            else if (isUp && x < 0.35f * low) isUp = false;
            halfNow += (half - halfNow) * turns; quarterNow += (quarter - quarterNow) * turns; // it turns over near the top of the wave, so softly
            const auto g1 = a.getNextValue(), g2 = b.getNextValue(), g3 = c.getNextValue(), g0 = d.getNextValue();
            const auto below = under2.low (under.low (1.8f * x * (g1 * halfNow + 1.2f * g2 * quarterNow)));
            const auto above = dc.high (2.0f * std::abs (x)) * g3;
            l[i] = l[i] * g0 + below + above;
            r[i] = r[i] * g0 + below + above;
        }
    }
private:
    static float pace (float seconds, double sr) { return 1.0f - std::exp (-1.0f / (seconds * (float) sr)); }
    Param *one, *two, *up, *plain, *tone;
    Smooth a, b, c, d;
    OnePole first, second, under, under2, dc;
    float high = 0, low = 0, half = 1, quarter = 1, halfNow = 1, quarterNow = 1;
    bool isUp = false;
};

//==============================================================================
/** Bends everything with the foot. */
class Bender final : public Module
{
public:
    static constexpr float reaches[] { 12, 24, 7, 5, 2, -2, -5, -12, -24, -36 };
    Bender() : Module ({ "bender", "Bender", "Bends every note up or down with your foot", 0xffff5a6e })
    {
        foot = &add (Param::percent ("foot", "Pedal", 0.0f));
        reach = &add (Param::choice ("reach", "As far as", { "An octave up", "Two octaves up", "A fifth up", "A fourth up", "A tone up", "A tone down", "A fourth down", "An octave down", "Two octaves down", "Dive bomb" }, 0));
        plain = &add (Param::percent ("plain", "Your sound", 0.0f));
        level = &add (Param::percent ("level", "Bent sound", 1.0f));
    }
    std::vector<Page> panel() override { return onePage ("Bender", { { "reach", "As far as" }, { "foot", "Pedal" }, { "plain", "Your sound" }, { "level", "Bent" } }); }
    void prepareToPlay (double sr, int) override { shifter.prepare (sr); at.prepare (sr, foot->get(), 0.02); far.prepare (sr, semitones(), 0.02); p.prepare (sr, plain->get()); v.prepare (sr, level->get()); reset(); }
    void reset() override { shifter.clear(); }
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {
        at.setTargetValue (pedal.follow (foot->get(), midi)); far.setTargetValue (semitones());
        p.setTargetValue (plain->get()); v.setTargetValue (level->get());
        auto *l = buffer.getWritePointer (0), *r = buffer.getWritePointer (1);
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const auto st = at.getNextValue() * far.getNextValue(), dry = p.getNextValue(), wet = v.getNextValue();
            if ((i & 7) == 0) ratio = std::exp2 (st / 12.0f);
            shifter.write (l[i], r[i]);
            const auto [a, b] = shifter.get (ratio);
            l[i] = l[i] * dry + a * wet;
            r[i] = r[i] * dry + b * wet;
        }
    }
private:
    float semitones() const { return reaches[(size_t) juce::jlimit (0, 9, reach->choiceIndex())]; }
    Param *foot, *reach, *plain, *level;
    PitchShifter shifter;
    Foot pedal;
    Smooth at, far, p, v;
    float ratio = 1.0f;
};

//==============================================================================
/** Four stages that each turn another part of the sound around, moved by a lamp that lights faster than it goes out. */
class Vibe final : public Module
{
public:
    Vibe() : Module ({ "vibe", "Vibe", "A throbbing swirl, between a chorus and a phaser", 0xff7fd6ff })
    {
        rate = &add (Param::logarithmic ("rate", "Speed", 0.3f, 12.0f, 1.6f, "Hz"));
        depth = &add (Param::percent ("depth", "Depth", 0.7f));
        kind = &add (Param::choice ("kind", "Kind", { "Chorus", "Vibrato" }, 0));
        level = &add (Param::linear ("level", "Level", -12.0f, 12.0f, 0.0f, "dB", 1));
    }
    std::vector<Page> panel() override { return onePage ("Vibe", { { "kind", "" }, { "rate", "Speed" }, { "depth", "Depth" }, { "level", "Level" } }); }
    void prepareToPlay (double sr, int) override { d.prepare (sr, depth->get()); dry.prepare (sr, wantedDry()); out.prepare (sr, level->natural()); reset(); }
    void reset() override { for (auto& ch : z) ch.fill (0.0f); phase = 0.0f; lamp = 0.0f; }
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        const auto sr = (float) getSampleRate();
        d.setTargetValue (depth->get()); dry.setTargetValue (wantedDry()); out.setTargetValue (level->natural());
        static constexpr float corners[] { 95.0f, 640.0f, 2900.0f, 250.0f }; // far apart, which is why it doesn't sound like a phaser
        const auto step = rate->natural() / sr, lights = 1.0f - std::exp (-1.0f / (0.012f * sr)), dies = 1.0f - std::exp (-1.0f / (0.045f * sr));
        float* x[] { buffer.getWritePointer (0), buffer.getWritePointer (1) };
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            phase += step; if (phase >= 1.0f) phase -= 1.0f;
            const auto bulb = juce::square (0.5f - 0.5f * std::cos (twoPi * phase));
            lamp += (bulb - lamp) * (bulb > lamp ? lights : dies);
            const auto deep = d.getNextValue(), plain = dry.getNextValue(), g = juce::Decibels::decibelsToGain (out.getNextValue());
            if ((i & 7) == 0)
                for (size_t s = 0; s < 4; ++s)
                {
                    const auto t = Sweep::slope (corners[s] * std::exp2 (deep * (4.0f * lamp - 1.4f)), sr);
                    turn[s] = (t - 1.0f) / (t + 1.0f);
                }
            for (size_t ch = 0; ch < 2; ++ch)
            {
                auto y = x[ch][i];
                for (size_t s = 0; s < 4; ++s) { const auto v = turn[s] * y + z[ch][s]; z[ch][s] = y - turn[s] * v; y = v; }
                x[ch][i] = (x[ch][i] * plain + y * (1.0f - 0.35f * plain)) * g;
            }
        }
    }
private:
    float wantedDry() const { return kind->choiceIndex() == 0 ? 0.75f : 0.0f; }
    Param *rate, *depth, *kind, *level;
    Smooth d, dry, out;
    std::array<std::array<float, 4>, 2> z {};
    std::array<float, 4> turn {};
    float phase = 0, lamp = 0;
};

//==============================================================================
class Gate final : public Module
{
public:
    Gate() : Module ({ "gate", "Noise Gate", "Silence between the notes", 0xff9fb4bd })
    {
        threshold = &add (Param::linear ("threshold", "Threshold", -80.0f, -10.0f, -52.0f, "dB", 1));
        release = &add (Param::logarithmic ("release", "Lets go in", 10.0f, 1000.0f, 120.0f, "ms"));
        depth = &add (Param::linear ("depth", "Turned down by", 6.0f, 80.0f, 80.0f, "dB"));
    }
    std::vector<Page> panel() override { return onePage ("Noise Gate", { { "threshold", "Threshold" }, { "release", "Release" }, { "depth", "Depth" } }); }
    void prepareToPlay (double, int) override { reset(); }
    void reset() override { heard = 0.0f; gain = 0.0f; isOpen = false; }
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        const auto sr = (float) getSampleRate();
        const auto opens = juce::Decibels::decibelsToGain (threshold->natural()), closes = opens * 0.5f; // apart, so that it doesn't chatter
        const auto least = juce::Decibels::decibelsToGain (-depth->natural(), -79.5f);
        const auto fall = std::exp (-1.0f / (0.025f * sr)), attack = 1.0f - std::exp (-1.0f / (0.0008f * sr)), lets = 1.0f - std::exp (-1.0f / (0.001f * release->natural() * sr));
        auto *l = buffer.getWritePointer (0), *r = buffer.getWritePointer (1);
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            heard = juce::jmax (std::abs (l[i]), std::abs (r[i]), heard * fall);
            isOpen = heard > (isOpen ? closes : opens);
            const auto to = isOpen ? 1.0f : least;
            gain += (to - gain) * (isOpen ? attack : lets);
            l[i] *= gain; r[i] *= gain;
        }
    }
private:
    Param *threshold, *release, *depth;
    float heard = 0, gain = 0;
    bool isOpen = false;
};

//==============================================================================
class Boost final : public Module
{
public:
    Boost() : Module ({ "boost", "Boost", "Louder, and nothing else, unless you tilt it", 0xffd8e0e4 })
    {
        amount = &add (Param::linear ("amount", "Boost", 0.0f, 24.0f, 8.0f, "dB", 1));
        lows = &add (Param::linear ("lows", "Lows", -12.0f, 12.0f, 0.0f, "dB", 1));
        highs = &add (Param::linear ("highs", "Highs", -12.0f, 12.0f, 0.0f, "dB", 1));
    }
    std::vector<Page> panel() override { return onePage ("Boost", { { "amount", "Boost" }, { "lows", "Lows" }, { "highs", "Highs" } }); }
    void prepareToPlay (double sr, int) override { g.prepare (sr, amount->natural()); lo = lows->natural(); hi = highs->natural(); reset(); }
    void reset() override { low.clear(); high.clear(); }
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        const auto n = buffer.getNumSamples();
        const auto sr = getSampleRate();
        const auto move = 1.0f - std::exp (-(float) n / (0.03f * (float) sr));
        const auto towards = [&] (float& v, float to) { v += (to - v) * move; if (std::abs (v - to) < 0.01f) v = to; };
        towards (lo, lows->natural()); towards (hi, highs->natural());
        low.set (Biquad::lowShelf, 200.0f, 0.7f, lo, sr); high.set (Biquad::highShelf, 2200.0f, 0.7f, hi, sr);
        g.setTargetValue (amount->natural());
        auto *l = buffer.getWritePointer (0), *r = buffer.getWritePointer (1);
        for (int i = 0; i < n; ++i)
        {
            const auto k = juce::Decibels::decibelsToGain (g.getNextValue());
            l[i] = high.tick (0, low.tick (0, l[i])) * k;
            r[i] = high.tick (1, low.tick (1, r[i])) * k;
        }
    }
private:
    Param *amount, *lows, *highs;
    Smooth g;
    Biquad low, high;
    float lo = 0, hi = 0;
};

//==============================================================================
/** A volume pedal, and one that works itself: each note swells up from nothing, like a bow. */
class VolumePedal final : public Module
{
public:
    VolumePedal() : Module ({ "volume", "Volume", "The loudness under your foot, or a swell on every note", 0xffa9d18e })
    {
        foot = &add (Param::percent ("foot", "Pedal", 1.0f));
        least = &add (Param::percent ("least", "Heel down", 0.0f));
        swell = &add (Param::logarithmic ("swell", "Swell", 1.0f, 3000.0f, 1.0f, "ms"));
        sense = &add (Param::percent ("sense", "Sensitivity", 0.5f));
    }
    std::vector<Page> panel() override { return onePage ("Volume", { { "foot", "Pedal" }, { "least", "Heel down" }, { "swell", "Swell" }, { "sense", "Sensitivity" } }); }
    void prepareToPlay (double sr, int) override { at.prepare (sr, loud (foot->get()), 0.02); reset(); }
    void reset() override { quick = slow = 0.0f; rise = 1.0f; dips = 0; }
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {
        const auto sr = (float) getSampleRate();
        at.setTargetValue (loud (pedal.follow (foot->get(), midi, true)));
        const auto swells = swell->natural() > 2.0f;
        const auto up = 1.0f / (0.001f * swell->natural() * sr), fast = std::exp (-1.0f / (0.012f * sr)), late = 1.0f - std::exp (-1.0f / (0.05f * sr));
        const auto over = 3.0f - 1.8f * sense->get(); // how much louder than just before is a new note
        auto *l = buffer.getWritePointer (0), *r = buffer.getWritePointer (1);
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const auto in = juce::jmax (std::abs (l[i]), std::abs (r[i]));
            quick = juce::jmax (in, quick * fast);
            slow += (quick - slow) * late;
            if (dips > 0) --dips;
            else if (swells && quick > over * slow + 0.003f) dips = (int) (0.12f * sr); // the pick's click is over before it is heard
            if (! swells) rise = juce::jmin (1.0f, rise + 0.002f);
            else if (dips > (int) (0.115f * sr)) rise *= 0.985f;
            else rise = juce::jmin (1.0f, rise + up);
            const auto g = at.getNextValue() * rise * rise;
            l[i] *= g; r[i] *= g;
        }
    }
private:
    float loud (float p) const { const auto from = least->get(); return juce::square (from + (1.0f - from) * p); }
    Param *foot, *least, *swell, *sense;
    Foot pedal;
    Smooth at;
    float quick = 0, slow = 0, rise = 1;
    int dips = 0;
};

//==============================================================================
class GraphicEq final : public Module
{
public:
    static constexpr int bands = 7;
    static constexpr float places[2][bands] { { 100, 200, 400, 800, 1600, 3200, 6400 }, { 50, 120, 400, 500, 800, 4500, 10000 } };
    GraphicEq() : Module ({ "graphic", "Graphic EQ", "Seven bands to push up or pull down", 0xff7fd1ae })
    {
        kind = &add (Param::choice ("kind", "Made for", { "Guitar", "Bass" }, 0));
        for (int b = 0; b < bands; ++b) band[b] = &add (Param::linear ("band" + juce::String (b + 1), "Band " + juce::String (b + 1), -15.0f, 15.0f, 0.0f, "dB", 1));
        level = &add (Param::linear ("level", "Level", -15.0f, 15.0f, 0.0f, "dB", 1));
    }
    std::vector<Page> panel() override
    {
        std::vector<Control> c { { "kind", "" } };
        for (int b = 1; b <= bands; ++b) c.push_back ({ "band" + juce::String (b), "Band " + juce::String (b) });
        c.push_back ({ "level", "Level" });
        return onePage ("Graphic EQ", c);
    }
    void prepareToPlay (double sr, int) override { for (int b = 0; b < bands; ++b) now[b] = band[b]->natural(); shape = kind->choiceIndex(); g.prepare (sr, level->natural()); reset(); }
    void reset() override { for (auto& f : filters) f.clear(); }
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        const auto n = buffer.getNumSamples();
        const auto sr = getSampleRate();
        const auto move = 1.0f - std::exp (-(float) n / (0.03f * (float) sr));
        const auto row = juce::jlimit (0, 1, kind->choiceIndex());
        auto flat = true;
        if (row != shape) { for (auto v : now) flat = flat && std::abs (v) < 0.05f; if (flat) shape = row; } // through flat, so that it doesn't jump
        for (int b = 0; b < bands; ++b)
        {
            const auto to = row == shape ? band[b]->natural() : 0.0f;
            now[b] += (to - now[b]) * move;
            if (std::abs (now[b] - to) < 0.01f) now[b] = to;
            filters[b].set (Biquad::peak, places[shape][b], 1.2f, now[b], sr);
        }
        g.setTargetValue (level->natural());
        for (int i = 0; i < n; ++i)
        {
            const auto k = juce::Decibels::decibelsToGain (g.getNextValue());
            for (int ch = 0; ch < 2; ++ch)
            {
                auto y = buffer.getSample (ch, i);
                for (auto& f : filters) y = f.tick (ch, y);
                buffer.setSample (ch, i, y * k);
            }
        }
    }
private:
    Param *kind, *band[bands], *level;
    Biquad filters[bands];
    float now[bands] {};
    int shape = 0;
    Smooth g;
};

//==============================================================================
/** Turns from one vowel to another. */
class Talker final : public Module
{
public:
    Talker() : Module ({ "talker", "Talking Filter", "Makes the sound say vowels", 0xffffc46b })
    {
        const juce::StringArray vowels { "Ah", "Eh", "Ee", "Oh", "Oo" };
        from = &add (Param::choice ("from", "From", vowels, 4));
        to = &add (Param::choice ("to", "To", vowels, 0));
        mode = &add (Param::choice ("mode", "Moved by", { "Touch", "Pedal", "Itself" }, 0));
        foot = &add (Param::percent ("foot", "Pedal", 0.0f));
        sense = &add (Param::percent ("sense", "Touch", 0.5f));
        rate = &add (Param::logarithmic ("rate", "Speed", 0.1f, 8.0f, 1.5f, "Hz"));
        mix = &add (Param::percent ("mix", "Mix", 0.9f));
    }
    std::vector<Page> panel() override { return onePage ("Talking Filter", { { "from", "From" }, { "to", "To" }, { "mode", "Moved by" }, { "foot", "Pedal" }, { "sense", "Touch" }, { "rate", "Speed" }, { "mix", "Mix" } }); }
    void prepareToPlay (double sr, int) override { m.prepare (sr, mix->get()); f = hzOf (from->choiceIndex()); t = hzOf (to->choiceIndex()); reset(); }
    void reset() override { for (auto& ch : filters) for (auto& s : ch) s.clear(); heard = at = 0.0f; phase = 0.0f; }
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {
        const auto sr = (float) getSampleRate();
        const auto n = buffer.getNumSamples();
        m.setTargetValue (mix->get());
        const auto pedalAt = pedal.follow (foot->get(), midi);
        const auto how = mode->choiceIndex();
        const auto rises = 1.0f - std::exp (-1.0f / (0.008f * sr)), falls = 1.0f - std::exp (-1.0f / (0.16f * sr)), glides = 1.0f - std::exp (-1.0f / (0.012f * sr));
        const auto gain = 2.0f * std::pow (20.0f, sense->get());
        const auto a = hzOf (from->choiceIndex()), b = hzOf (to->choiceIndex());
        const auto move = 1.0f - std::exp (-(float) n / (0.03f * sr));
        for (size_t i = 0; i < 3; ++i) { f[i] += (a[i] - f[i]) * move; t[i] += (b[i] - t[i]) * move; }
        float* x[] { buffer.getWritePointer (0), buffer.getWritePointer (1) };
        static constexpr float loud[] { 1.0f, 0.7f, 0.35f };
        for (int i = 0; i < n; ++i)
        {
            const auto in = juce::jmax (std::abs (x[0][i]), std::abs (x[1][i]));
            heard += (in - heard) * (in > heard ? rises : falls);
            phase += rate->natural() / sr; if (phase >= 1.0f) phase -= 1.0f;
            const auto goal = how == 0 ? juce::jmin (1.0f, heard * gain) : how == 1 ? pedalAt : 0.5f - 0.5f * std::cos (twoPi * phase);
            at += (goal - at) * glides;
            if ((i & 7) == 0) for (size_t k = 0; k < 3; ++k) g[k] = Sweep::slope (f[k] * std::pow (t[k] / f[k], at), sr);
            const auto wet = m.getNextValue();
            for (size_t ch = 0; ch < 2; ++ch)
            {
                auto y = 0.0f;
                for (size_t k = 0; k < 3; ++k) y += loud[k] * filters[ch][k].tick (x[ch][i], g[k], 0.16f).band;
                x[ch][i] = x[ch][i] * (1.0f - wet) + 0.42f * y * wet;
            }
        }
    }
private:
    using Vowel = std::array<float, 3>;
    static Vowel hzOf (int v)
    {
        static constexpr Vowel all[] { { 730, 1090, 2440 }, { 530, 1840, 2480 }, { 270, 2290, 3010 }, { 570, 840, 2410 }, { 300, 870, 2240 } };
        return all[(size_t) juce::jlimit (0, 4, v)];
    }
    Param *from, *to, *mode, *foot, *sense, *rate, *mix;
    std::array<std::array<Sweep, 3>, 2> filters;
    Vowel f {}, t {};
    std::array<float, 3> g {};
    Foot pedal;
    Smooth m;
    float heard = 0, at = 0, phase = 0;
};

//==============================================================================
/** A filter that opens or shuts with how hard you play; with some of the clean sound for a bass's lows. */
class TouchFilter final : public Module
{
public:
    TouchFilter() : Module ({ "touchfilter", "Envelope Filter", "Quacks with how hard you play", 0xff9be08f })
    {
        kind = &add (Param::choice ("kind", "Filter", { "Low-pass", "Band-pass", "High-pass" }, 0));
        start = &add (Param::logarithmic ("start", "Start", 60.0f, 3000.0f, 180.0f, "Hz"));
        auto r = Param::linear ("range", "Range", -5.0f, 5.0f, 3.2f, "oct", 1); r.bipolar = true;
        range = &add (std::move (r));
        peak = &add (Param::percent ("peak", "Peak", 0.65f));
        sense = &add (Param::percent ("sense", "Touch", 0.5f));
        fall = &add (Param::logarithmic ("fall", "Falls in", 30.0f, 1000.0f, 180.0f, "ms"));
        clean = &add (Param::percent ("clean", "Clean", 0.0f));
    }
    std::vector<Page> panel() override { return onePage ("Envelope Filter", { { "kind", "" }, { "start", "Start" }, { "range", "Range" }, { "peak", "Peak" }, { "sense", "Touch" }, { "fall", "Fall" }, { "clean", "Clean" } }); }
    void prepareToPlay (double sr, int) override { c.prepare (sr, clean->get()); mixes = goalMix(); reset(); }
    void reset() override { for (auto& s : filters) s.clear(); heard = 0.0f; }
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        const auto sr = (float) getSampleRate();
        const auto n = buffer.getNumSamples();
        c.setTargetValue (clean->get());
        const auto k = 1.6f * std::pow (0.06f, peak->get()), gain = 2.0f * std::pow (20.0f, sense->get()), trim = 1.0f / (1.0f + 0.5f * peak->get());
        const auto rises = 1.0f - std::exp (-1.0f / (0.006f * sr)), falls = 1.0f - std::exp (-1.0f / (0.001f * fall->natural() * sr));
        const auto to = goalMix();
        const auto move = 1.0f - std::exp (-(float) n / (0.02f * sr));
        for (size_t i = 0; i < 3; ++i) mixes[i] += (to[i] - mixes[i]) * move;
        float* x[] { buffer.getWritePointer (0), buffer.getWritePointer (1) };
        for (int i = 0; i < n; ++i)
        {
            const auto in = juce::jmax (std::abs (x[0][i]), std::abs (x[1][i]));
            heard += (in - heard) * (in > heard ? rises : falls);
            if ((i & 7) == 0) g = Sweep::slope (juce::jlimit (40.0f, 9000.0f, start->natural() * std::exp2 (range->natural() * juce::jmin (1.0f, heard * gain))), sr);
            const auto plain = c.getNextValue();
            for (size_t ch = 0; ch < 2; ++ch)
            {
                const auto o = filters[ch].tick (x[ch][i], g, k);
                x[ch][i] = x[ch][i] * plain + trim * (o.low * mixes[0] + o.band * mixes[1] + o.high * mixes[2]);
            }
        }
    }
private:
    std::array<float, 3> goalMix() const { std::array<float, 3> a {}; a[(size_t) juce::jlimit (0, 2, kind->choiceIndex())] = 1.0f; return a; }
    Param *kind, *start, *range, *peak, *sense, *fall, *clean;
    Sweep filters[2];
    std::array<float, 3> mixes {};
    Smooth c;
    float heard = 0, g = 0.05f;
};
} // namespace

//==============================================================================
Tuner::Tuner() : Module ({ "tuner", "Tuner", "Shows the note, and mutes you while you tune", 0xff8fe0c0 })
{
    mute = &add (Param::toggle ("mute", "Mute while it is on", true));
    a4 = &add (Param::linear ("a4", "A is", 430.0f, 450.0f, 440.0f, "Hz"));
}

std::vector<Page> Tuner::panel()
{
    Graph g;
    g.type = Graph::Type::picture;
    g.live = true;
    g.picture = [this] (juce::Graphics& to, juce::Rectangle<float> r) { drawTuner (to, r, tracker.hear(), a4->natural(), enabled.load()); };
    return onePage ("Tuner", { { "mute", "Mute" }, { "a4", "A is" } }, g);
}

void Tuner::prepareToPlay (double sr, int) { tracker.prepare (sr); quiet.prepare (sr, mute->isOn() ? 0.0f : 1.0f, 0.01); }

void Tuner::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    const auto n = buffer.getNumSamples();
    tracker.write (buffer.getReadPointer (0), buffer.getReadPointer (1), n);
    quiet.setTargetValue (mute->isOn() ? 0.0f : 1.0f);
    quiet.applyGain (buffer, n);
}

void drawTuner (juce::Graphics& g, juce::Rectangle<float> r, PitchTracker::Heard heard, float a4, bool isOn)
{
    const auto white = juce::Colours::white;
    r = r.reduced (12.0f, 4.0f);
    auto left = r.removeFromLeft (juce::jmin (r.getWidth() * 0.28f, r.getHeight() * 2.6f));
    const auto [key, cents] = heard.hz > 0.0f ? PitchTracker::nearest (heard.hz, a4) : std::pair (0, 0.0f);
    const auto has = isOn && heard.hz > 0.0f;
    const auto inTune = has && std::abs (cents) < 3.0f;
    const auto colour = ! has ? white.withAlpha (0.3f) : inTune ? juce::Colour (0xff7fe08a) : juce::Colour (0xffffb547);
    g.setColour (colour);
    g.setFont (juce::FontOptions (juce::jmin (left.getHeight(), left.getWidth() * 0.6f)));
    g.drawText (has ? juce::MidiMessage::getMidiNoteName (key, true, true, 4) : juce::String ("-"), left, juce::Justification::centred);
    auto words = r.removeFromBottom (juce::jmin (26.0f, r.getHeight() * 0.35f));
    const auto scale = r.withSizeKeepingCentre (r.getWidth() - 20.0f, r.getHeight() * 0.8f);
    for (int c = -50; c <= 50; c += 5)
    {
        const auto x = scale.getCentreX() + scale.getWidth() * (float) c / 100.0f, h = scale.getHeight() * (c == 0 ? 1.0f : c % 25 == 0 ? 0.6f : 0.3f);
        g.setColour (white.withAlpha (c == 0 ? 0.7f : 0.25f));
        g.fillRect (x - 0.75f, scale.getCentreY() - h * 0.5f, 1.5f, h);
    }
    if (has)
    {
        g.setColour (colour);
        g.fillRoundedRectangle (scale.getCentreX() + scale.getWidth() * juce::jlimit (-50.0f, 50.0f, cents) / 100.0f - 4.0f, scale.getY(), 8.0f, scale.getHeight(), 3.0f);
    }
    g.setColour (white.withAlpha (0.75f));
    g.setFont (juce::FontOptions (juce::jlimit (12.0f, 22.0f, words.getHeight() * 0.75f)));
    g.drawText (! isOn ? juce::String ("Switch it on to tune") : ! has ? juce::String ("Play one string") : inTune ? juce::String ("In tune")
                       : juce::String (std::abs (cents), 0) + (cents < 0.0f ? " cents flat: tune up" : " cents sharp: tune down"), words, juce::Justification::centred);
}

std::unique_ptr<Module> createStompDrive()   { return std::make_unique<StompDrive>(); }
std::unique_ptr<Module> createOctaver()      { return std::make_unique<Octaver>(); }
std::unique_ptr<Module> createBender()       { return std::make_unique<Bender>(); }
std::unique_ptr<Module> createVibe()         { return std::make_unique<Vibe>(); }
std::unique_ptr<Module> createGate()         { return std::make_unique<Gate>(); }
std::unique_ptr<Module> createBoost()        { return std::make_unique<Boost>(); }
std::unique_ptr<Module> createVolumePedal()  { return std::make_unique<VolumePedal>(); }
std::unique_ptr<Module> createGraphicEq()    { return std::make_unique<GraphicEq>(); }
std::unique_ptr<Module> createTalker()       { return std::make_unique<Talker>(); }
std::unique_ptr<Module> createTouchFilter()  { return std::make_unique<TouchFilter>(); }
std::unique_ptr<Module> createTuner()        { return std::make_unique<Tuner>(); }

} // namespace ek
