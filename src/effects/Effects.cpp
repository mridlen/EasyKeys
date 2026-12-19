#include "Effects.h"
#include "EffectTools.h"

#include <complex>
#include <juce_dsp/juce_dsp.h>

// EasyKeys' own effects. All of them are stereo in and out, allocate only in
// prepareToPlay, and smooth every control that could otherwise click.

namespace ek
{
namespace
{
using namespace tools;

//==============================================================================
/** Saturation of several kinds. Its id stays "drive", as songs and layouts saved it by that. */
class Drive final : public Module
{
public:
    Drive() : Module ({ "drive", "Distortion", "Tube, overdrive, fuzz and clipping", 0xffff6b4a })
    {
        amount = &add (Param::linear ("amount", "Drive", 0.0f, 36.0f, 12.0f, "dB", 1));
        bias = &add (Param::percent ("bias", "Asymmetry", 0.2f));
        tone = &add (Param::logarithmic ("tone", "Tone", 800.0f, 18000.0f, 7000.0f, "Hz"));
        level = &add (Param::linear ("level", "Level", -18.0f, 12.0f, 0.0f, "dB", 1));
        mix = &add (Param::percent ("mix", "Mix", 1.0f));
        // Added later: the first is what it always was, so older saves sound the same
        model = &add (Param::choice ("model", "Model", models(), tube));
    }

    enum Model { tube, overdrive, fuzz, softClip, hardClip, foldback, modelCount };
    static juce::StringArray models() { return { "Tube", "Overdrive", "Fuzz", "Soft clip", "Hard clip", "Foldback" }; }

    std::vector<Page> panel() override
    {
        return { { "Distortion", { { { "Distortion", 1.0f,
            { { { "model", "Model" }, { "amount", "Drive" }, { "bias", "Asymmetry" }, { "tone", "Tone" }, { "level", "Level" }, { "mix", "Mix" } } },
            curveGraph ([this] (float x)
                        {
                            const auto m = currentModel();
                            return 0.5f + 0.45f * juce::jlimit (-1.0f, 1.0f, shape (m, x * 2.0f - 1.0f, gain(), bias->get()) / norm (m, gain()));
                        },
                        { "amount", "bias", "model" }, {}, "amount", true) } } } } };
    }

    std::vector<FactoryPreset> factoryPresets() const override
    {
        return { { "Warm Tube", { { "model", tube }, { "amount", 9 }, { "bias", 0.3f }, { "tone", 6000 } } },
                 { "Tube Crunch", { { "model", tube }, { "amount", 22 }, { "bias", 0.25f }, { "tone", 5000 }, { "level", -2 } } },
                 { "Light Overdrive", { { "model", overdrive }, { "amount", 10 }, { "bias", 0.15f }, { "tone", 5000 } } },
                 { "Screaming Overdrive", { { "model", overdrive }, { "amount", 26 }, { "bias", 0.3f }, { "tone", 3800 }, { "level", -3 } } },
                 { "Vintage Fuzz", { { "model", fuzz }, { "amount", 24 }, { "bias", 0.6f }, { "tone", 3500 }, { "level", -4 } } },
                 { "Gated Fuzz", { { "model", fuzz }, { "amount", 34 }, { "bias", 0.9f }, { "tone", 2800 }, { "level", -6 } } },
                 { "Gentle Clip", { { "model", softClip }, { "amount", 8 }, { "bias", 0.0f }, { "tone", 12000 } } },
                 { "Hard Clipper", { { "model", hardClip }, { "amount", 18 }, { "bias", 0.0f }, { "tone", 7000 }, { "level", -3 } } },
                 { "Folded Organ", { { "model", foldback }, { "amount", 14 }, { "bias", 0.1f }, { "tone", 5000 }, { "mix", 0.6f } } } };
    }

    void prepareToPlay (double sr, int maxBlock) override
    {
        oversampler.initProcessing ((size_t) maxBlock);
        oversampler.reset();
        dry.setSize (2, maxBlock);
        g.prepare (sr * 2.0, gain());
        b.prepare (sr * 2.0, bias->get());
        out.prepare (sr, level->natural());
        m.prepare (sr, mix->get());
        playing = previous = currentModel();
        fade.prepare (sr * 2.0, 1.0f);
        reset();
    }

    void reset() override
    {
        for (auto& f : lp) f.z = 0.0f;
        for (auto& f : dc) f.z = 0.0f;
        oversampler.reset();
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        const auto n = buffer.getNumSamples();
        for (int ch = 0; ch < 2; ++ch) dry.copyFrom (ch, 0, buffer, ch, 0, n);

        g.setTargetValue (gain());
        b.setTargetValue (bias->get());
        out.setTargetValue (level->natural());
        m.setTargetValue (mix->get());
        for (auto& f : lp) f.setCutoff (tone->natural(), getSampleRate());
        for (auto& f : dc) f.setCutoff (12.0f, getSampleRate());

        // A new model is crossfaded from the old one, so that changing it doesn't click
        if (const auto wanted = currentModel(); wanted != playing && ! fade.isSmoothing())
        {
            previous = playing;
            playing = wanted;
            fade.setCurrentAndTargetValue (0.0f);
            fade.setTargetValue (1.0f);
        }

        juce::dsp::AudioBlock<float> block (buffer.getArrayOfWritePointers(), 2, (size_t) n);
        auto up = oversampler.processSamplesUp (block);
        auto* ul = up.getChannelPointer (0);
        auto* ur = up.getChannelPointer (1);
        for (size_t i = 0; i < up.getNumSamples(); ++i)
        {
            const auto gn = g.getNextValue(), bn = b.getNextValue();
            const auto k = 1.0f / norm (playing, gn);
            const auto x = ul[i], y = ur[i];
            ul[i] = shape (playing, x, gn, bn) * k;
            ur[i] = shape (playing, y, gn, bn) * k;
            if (fade.isSmoothing())
            {
                const auto f = fade.getNextValue(), k0 = (1.0f - f) / norm (previous, gn);
                ul[i] = ul[i] * f + shape (previous, x, gn, bn) * k0;
                ur[i] = ur[i] * f + shape (previous, y, gn, bn) * k0;
            }
        }
        oversampler.processSamplesDown (block);

        auto* l = buffer.getWritePointer (0);
        auto* r = buffer.getWritePointer (1);
        for (int i = 0; i < n; ++i)
        {
            const auto gain2 = juce::Decibels::decibelsToGain (out.getNextValue());
            const auto w = m.getNextValue();
            const auto wl = lp[0].low (dc[0].high (l[i])) * gain2, wr = lp[1].low (dc[1].high (r[i])) * gain2;
            // Linear, because dry and wet are strongly correlated here
            l[i] = dry.getSample (0, i) * (1.0f - w) + wl * w;
            r[i] = dry.getSample (1, i) * (1.0f - w) + wr * w;
        }
    }

    /** The curve of each model, for the tests too. */
    static float shape (int model, float x, float g, float bias)
    {
        const auto offset = bias * 0.6f;
        switch (model)
        {
            case overdrive:
            {
                // Rounder knee than a tube, and the push is mostly on one side
                auto f = [] (float v) { return v / std::sqrt (1.0f + v * v); };
                const auto v = x * g;
                return f (v * (1.0f + 0.5f * bias * (v > 0.0f ? 1.0f : -1.0f)) + offset) - f (offset);
            }
            case fuzz:
            {
                // Very high gain, flat-topped on one side and rounded on the other
                const auto v = x * g * 3.0f + offset * 2.0f;
                const auto shaped = v > 0.0f ? 1.0f - std::exp (-v * 2.0f) : std::tanh (v) * (1.0f - 0.4f * bias);
                const auto at0 = offset > 0.0f ? 1.0f - std::exp (-offset * 4.0f) : 0.0f;
                return shaped - at0;
            }
            case softClip:
            {
                auto f = [] (float v) { v = juce::jlimit (-1.0f, 1.0f, v); return 1.5f * (v - v * v * v / 3.0f); };
                return f (x * g + offset) - f (offset);
            }
            case hardClip:
                return juce::jlimit (-1.0f, 1.0f, x * g + offset) - juce::jlimit (-1.0f, 1.0f, offset);
            case foldback:
                // Loud peaks fold back down instead of flattening
                return std::sin (x * g + offset) - std::sin (offset);
            default:
                return std::tanh (x * g + offset) - std::tanh (offset);
        }
    }

private:
    /** Keeps loudness roughly level as drive rises. */
    static float norm (int model, float g)
    {
        if (model == fuzz) return 1.0f + 0.15f * std::pow (g, 0.3f);
        if (model == foldback) return 1.0f;
        return std::pow (g, 0.6f);
    }
    float gain() const { return juce::Decibels::decibelsToGain (amount->natural()); }
    int currentModel() const { return juce::jlimit (0, modelCount - 1, model->choiceIndex()); }

    Param *amount, *bias, *tone, *level, *mix, *model;
    // Minimum-phase halfband: adds well under a millisecond of delay
    juce::dsp::Oversampling<float> oversampler { 2, 1, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, false };
    juce::AudioBuffer<float> dry;
    Smooth g, b, out, m, fade;
    int playing = tube, previous = tube;
    OnePole lp[2], dc[2];
};

//==============================================================================
/** Biquad with the formulas from Robert Bristow-Johnson's Audio EQ Cookbook. */
struct Biquad
{
    enum Type { lowShelf, peak, highShelf };
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    float z1[2] {}, z2[2] {};

    void set (Type type, float hz, float q, float db, double sr)
    {
        const auto A = std::pow (10.0f, db / 40.0f);
        const auto w = twoPi * juce::jmin (hz, (float) sr * 0.45f) / (float) sr;
        const auto c = std::cos (w), alpha = std::sin (w) / (2.0f * q), k = 2.0f * std::sqrt (A) * alpha;
        float a0;
        if (type == peak)
        {
            a0 = 1 + alpha / A;
            b0 = 1 + alpha * A; b1 = -2 * c; b2 = 1 - alpha * A;
            a1 = -2 * c; a2 = 1 - alpha / A;
        }
        else
        {
            const auto s = type == lowShelf ? 1.0f : -1.0f;
            a0 = (A + 1) + s * (A - 1) * c + k;
            b0 = A * ((A + 1) - s * (A - 1) * c + k);
            b1 = s * 2 * A * ((A - 1) - s * (A + 1) * c);
            b2 = A * ((A + 1) - s * (A - 1) * c - k);
            a1 = -s * 2 * ((A - 1) + s * (A + 1) * c);
            a2 = (A + 1) + s * (A - 1) * c - k;
        }
        b0 /= a0; b1 /= a0; b2 /= a0; a1 /= a0; a2 /= a0;
    }

    float tick (int ch, float x)
    {
        const auto y = b0 * x + z1[ch];
        z1[ch] = b1 * x - a1 * y + z2[ch];
        z2[ch] = b2 * x - a2 * y;
        return y;
    }

    float magnitude (float hz, double sr) const
    {
        const auto z = std::polar (1.0f, -twoPi * hz / (float) sr);
        return std::abs ((b0 + b1 * z + b2 * z * z) / (1.0f + a1 * z + a2 * z * z));
    }
};

class Eq final : public Module
{
public:
    Eq() : Module ({ "eq", "EQ", "Three-band tone shaping", 0xff7fd1ae })
    {
        low = &add (Param::linear ("low", "Low", -15.0f, 15.0f, 0.0f, "dB", 1));
        mid = &add (Param::linear ("mid", "Mid", -15.0f, 15.0f, 0.0f, "dB", 1));
        midFreq = &add (Param::logarithmic ("midFreq", "Mid frequency", 150.0f, 6000.0f, 1000.0f, "Hz"));
        high = &add (Param::linear ("high", "High", -15.0f, 15.0f, 0.0f, "dB", 1));
        level = &add (Param::linear ("level", "Level", -12.0f, 12.0f, 0.0f, "dB", 1));
    }

    std::vector<Page> panel() override
    {
        auto response = [this] (float x)
        {
            constexpr double sr = 96000.0;
            Biquad f[3];
            configure (f, low->natural(), mid->natural(), midFreq->natural(), high->natural(), sr);
            const auto hz = 20.0f * std::pow (1000.0f, x);
            float db = 0.0f;
            for (auto& q : f) db += juce::Decibels::gainToDecibels (q.magnitude (hz, sr));
            return juce::jlimit (0.0f, 1.0f, 0.5f + db / 40.0f);
        };
        return { { "EQ", { { { "Three-band EQ", 1.0f,
            { { { "low", "Low" }, { "mid", "Mid" }, { "midFreq", "Mid freq" }, { "high", "High" }, { "level", "Level" } } },
            curveGraph (response, { "low", "mid", "midFreq", "high" }, "midFreq", "mid", true) } } } } };
    }

    void prepareToPlay (double sr, int) override
    {
        // Coefficients are refreshed every few samples, so the smoothers run at that rate
        const auto rate = sr / step;
        lo.prepare (rate, low->natural()); mi.prepare (rate, mid->natural());
        mf.prepare (rate, midFreq->get()); hi.prepare (rate, high->natural());
        out.prepare (sr, level->natural());
        reset();
    }

    void reset() override
    {
        for (auto& b : bands) for (int c = 0; c < 2; ++c) b.z1[c] = b.z2[c] = 0.0f;
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        lo.setTargetValue (low->natural()); mi.setTargetValue (mid->natural());
        mf.setTargetValue (midFreq->get()); hi.setTargetValue (high->natural());
        out.setTargetValue (level->natural());

        auto* l = buffer.getWritePointer (0);
        auto* r = buffer.getWritePointer (1);
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            if (i % step == 0)
                configure (bands, lo.getNextValue(), mi.getNextValue(),
                           midFreq->spec.toNatural (mf.getNextValue()), hi.getNextValue(), getSampleRate());
            const auto g = juce::Decibels::decibelsToGain (out.getNextValue());
            auto a = l[i], b = r[i];
            for (auto& q : bands) { a = q.tick (0, a); b = q.tick (1, b); }
            l[i] = a * g;
            r[i] = b * g;
        }
    }

private:
    static constexpr int step = 32;

    static void configure (Biquad* f, float lowDb, float midDb, float midHz, float highDb, double sr)
    {
        f[0].set (Biquad::lowShelf, 160.0f, 0.707f, lowDb, sr);
        f[1].set (Biquad::peak, midHz, 0.9f, midDb, sr);
        f[2].set (Biquad::highShelf, 4500.0f, 0.707f, highDb, sr);
    }

    Param *low, *mid, *midFreq, *high, *level;
    Biquad bands[3];
    Smooth lo, mi, mf, hi, out;
};

//==============================================================================
class Chorus final : public Module
{
public:
    Chorus() : Module ({ "chorus", "Chorus", "Stereo ensemble", 0xff6fb7ff })
    {
        rate = &add (Param::logarithmic ("rate", "Rate", 0.05f, 8.0f, 0.6f, "Hz"));
        depth = &add (Param::percent ("depth", "Depth", 0.45f));
        width = &add (Param::percent ("width", "Width", 1.0f));
        ensemble = &add (Param::toggle ("ensemble", "Ensemble", false));
        mix = &add (Param::percent ("mix", "Mix", 0.5f));
    }

    std::vector<Page> panel() override
    {
        return { { "Chorus", { { { "Chorus", 1.0f,
            { { { "rate", "Rate" }, { "depth", "Depth" }, { "width", "Width" }, { "mix", "Mix" } },
              { { "ensemble", "Ensemble" } } },
            curveGraph ([this] (float x)
                        { return 0.5f + 0.45f * depth->get() * std::sin (twoPi * x * (1.0f + 5.0f * rate->get())); },
                        { "rate", "depth" }, "rate", "depth", true) } } } } };
    }

    void prepareToPlay (double sr, int) override
    {
        for (auto& l : lines) l.prepare ((int) (sr * 0.05));
        d.prepare (sr, depth->get(), 0.1); w.prepare (sr, width->get());
        m.prepare (sr, mix->get()); e.prepare (sr, ensemble->get());
    }

    void reset() override { for (auto& l : lines) l.clear(); }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        d.setTargetValue (depth->get()); w.setTargetValue (width->get());
        m.setTargetValue (mix->get()); e.setTargetValue (ensemble->isOn() ? 1.0f : 0.0f);

        const auto sr = (float) getSampleRate();
        const auto inc = rate->natural() / sr;
        auto* l = buffer.getWritePointer (0);
        auto* r = buffer.getWritePointer (1);

        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            lines[0].write (l[i]);
            lines[1].write (r[i]);
            phase += inc;       phase -= std::floor (phase);
            fast += 5.7f / sr;  fast -= std::floor (fast);

            const auto dep = d.getNextValue(), ens = e.getNextValue();
            // Three voices a third of a cycle apart. Ensemble brings in the third voice
            // and the fast shimmer of a string machine.
            const auto voice = [&] (Line& line, float offset)
            {
                const auto slow = std::sin (twoPi * (phase + offset));
                const auto quick = std::sin (twoPi * (fast + offset)) * 0.12f * ens;
                return line.at ((0.012f + 0.006f * dep * (slow + quick)) * sr);
            };
            const auto a = voice (lines[0], 0.0f), b = voice (lines[1], 1.0f / 3.0f);
            const auto c = 0.5f * (voice (lines[0], 2.0f / 3.0f) + voice (lines[1], 2.0f / 3.0f)) * ens;
            const auto norm = 1.0f - 0.25f * ens;
            const auto wl = (a + c) * norm, wr = (b + c) * norm;

            const auto wid = w.getNextValue();
            const auto centre = 0.5f * (wl + wr), side = 0.5f * (wl - wr) * wid;
            const MixGains g (m.getNextValue());
            l[i] = l[i] * g.dry + (centre + side) * g.wet;
            r[i] = r[i] * g.dry + (centre - side) * g.wet;
        }
    }

private:
    Param *rate, *depth, *width, *ensemble, *mix;
    Line lines[2];
    Smooth d, w, m, e;
    float phase = 0.0f, fast = 0.0f;
};

//==============================================================================
class Delay final : public Module
{
public:
    Delay() : Module ({ "delay", "Delay", "Tape-flavoured echo", 0xffc79bff })
    {
        time = &add (Param::logarithmic ("time", "Time", 30.0f, 1500.0f, 375.0f, "ms"));
        feedback = &add (Param::percent ("feedback", "Repeats", 0.35f));
        tone = &add (Param::logarithmic ("tone", "Tone", 600.0f, 16000.0f, 4500.0f, "Hz"));
        wobble = &add (Param::percent ("wobble", "Wobble", 0.15f));
        pingpong = &add (Param::toggle ("pingpong", "Ping-pong", true));
        mix = &add (Param::percent ("mix", "Mix", 0.25f));
        follow = &add (Param::choice ("follow", "Follow tempo", { "Off", "1/4", "1/4 dotted", "1/8", "1/8 dotted", "1/8 triplet", "1/16" }, 0));
    }

    /** How long the echo takes: the Time knob, or a note at the song's tempo. Shorter than the line. */
    float echoMs() const
    {
        static constexpr double beats[] { 0.0, 1.0, 1.5, 0.5, 0.75, 1.0 / 3.0, 0.25 };
        const auto i = juce::jlimit (0, 6, follow->choiceIndex());
        if (i == 0) return time->natural();
        return (float) juce::jlimit (30.0, 1500.0, beats[i] * 60000.0 / juce::jmax (1.0, clock.tempo.load (std::memory_order_relaxed)));
    }

    std::vector<Page> panel() override
    {
        auto taps = [this] (float x)
        {
            const auto ms = x * 3000.0f, t = echoMs();
            const auto n = std::floor (ms / t);
            const auto since = ms - n * t;
            const auto level = n < 1.0f ? (ms < 25.0f ? 1.0f : 0.0f) : since < 25.0f ? std::pow (feedback->get(), n - 1.0f) * 0.8f : 0.0f;
            return 0.03f + 0.9f * level;
        };
        return { { "Delay", { { { "Echo", 1.0f,
            { { { "time", "Time" }, { "feedback", "Repeats" }, { "tone", "Tone" }, { "wobble", "Wobble" }, { "mix", "Mix" } },
              { { "follow", "Tempo" }, { "pingpong", "Ping-pong" } } },
            curveGraph (taps, { "time", "feedback", "follow" }, "time", "feedback") } } } } };
    }

    void prepareToPlay (double sr, int) override
    {
        for (auto& l : lines) l.prepare ((int) (sr * 1.6));
        t.prepare (sr, echoMs(), 0.25); // slow, so moving it bends the pitch like tape
        f.prepare (sr, feedback->get()); m.prepare (sr, mix->get()); p.prepare (sr, pingpong->get());
        reset();
    }

    void reset() override
    {
        for (auto& l : lines) l.clear();
        for (auto& o : lp) o.z = 0.0f;
        for (auto& o : hp) o.z = 0.0f;
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        t.setTargetValue (echoMs()); f.setTargetValue (feedback->get());
        m.setTargetValue (mix->get()); p.setTargetValue (pingpong->isOn() ? 1.0f : 0.0f);
        const auto sr = (float) getSampleRate();
        for (auto& o : lp) o.setCutoff (tone->natural(), sr);
        for (auto& o : hp) o.setCutoff (90.0f, sr);
        const auto wob = wobble->get() * 0.0012f;

        auto* l = buffer.getWritePointer (0);
        auto* r = buffer.getWritePointer (1);
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            phase += 0.7f / sr; phase -= std::floor (phase);
            const auto ms = t.getNextValue();
            const auto at = juce::jmax (1.0f, (ms * 0.001f + wob * (1.0f + std::sin (twoPi * phase))) * sr);
            const auto a = lines[0].at (at), b = lines[1].at (at);

            const auto fb = f.getNextValue() * 0.98f, pp = p.getNextValue();
            const auto mono = 0.5f * (l[i] + r[i]);
            // Straight: each side repeats itself. Ping-pong: mono goes in left, sides swap.
            const auto inL = l[i] + pp * (mono - l[i]), inR = r[i] * (1.0f - pp);
            const auto backL = a + pp * (b - a), backR = b + pp * (a - b);
            lines[0].write (std::tanh (inL + hp[0].high (lp[0].low (backL)) * fb));
            // The first bounce to the right must not be reduced by feedback, or it would
            // vanish at zero repeats and sound lopsided.
            lines[1].write (std::tanh (inR + hp[1].high (lp[1].low (backR)) * (fb + pp * (1.0f - fb))));

            const MixGains g (m.getNextValue());
            l[i] = l[i] * g.dry + a * g.wet;
            r[i] = r[i] * g.dry + b * g.wet;
        }
    }

private:
    Param *time, *feedback, *tone, *wobble, *pingpong, *mix, *follow;
    Line lines[2];
    OnePole lp[2], hp[2];
    Smooth t, f, m, p;
    float phase = 0.0f;
};

//==============================================================================
/** Eight-line feedback delay network with input diffusion and slow modulation, early reflections,
    and tone shaping on what it adds. Everything added after the first version starts where it
    changes nothing, so older saves sound the same. */
class Reverb final : public Module
{
public:
    Reverb() : Module ({ "reverb", "Reverb", "Hall, room, plate and spring", 0xfff2a7c3 })
    {
        size = &add (Param::percent ("size", "Size", 0.6f));
        decay = &add (Param::logarithmic ("decay", "Decay", 300.0f, 20000.0f, 2200.0f, "ms"));
        damp = &add (Param::logarithmic ("damp", "Damping", 1000.0f, 16000.0f, 6000.0f, "Hz"));
        predelay = &add (Param::linear ("predelay", "Pre-delay", 0.0f, 150.0f, 12.0f, "ms"));
        lowcut = &add (Param::logarithmic ("lowcut", "High-pass", 20.0f, 600.0f, 140.0f, "Hz"));
        mix = &add (Param::percent ("mix", "Mix", 0.22f));
        // Added later
        type = &add (Param::choice ("type", "Type", { "Hall", "Room", "Plate", "Spring" }, hall));
        highcut = &add (Param::logarithmic ("highcut", "Low-pass", 1000.0f, 20000.0f, 20000.0f, "Hz"));
        color = &add (Param::linear ("color", "Color", -100.0f, 100.0f, 0.0f, "%"));
        bellFreq = &add (Param::logarithmic ("bellFreq", "Bell frequency", 100.0f, 10000.0f, 1000.0f, "Hz"));
        bellWidth = &add (Param::linear ("bellWidth", "Bell width", 0.2f, 4.0f, 1.0f, "oct", 1));
        bellGain = &add (Param::linear ("bellGain", "Bell gain", -15.0f, 15.0f, 0.0f, "dB", 1));
        width = &add (Param::linear ("width", "Width", 0.0f, 150.0f, 100.0f, "%"));
        modulation = &add (Param::percent ("modulation", "Modulation", usualModulation));
        early = &add (Param::percent ("early", "Early / late", 0.0f));
        ducking = &add (Param::percent ("ducking", "Ducking", 0.0f));
        follow = &add (Param::choice ("follow", "Pre-delay tempo", { "Off", "1/64", "1/32", "1/16", "1/16 dotted", "1/8" }, 0));
    }

    enum Type { hall, room, plate, spring };

    std::vector<Page> panel() override
    {
        auto tail = [this] (float x)
        {
            const auto ms = x * 6000.0f, pre = predelayMs();
            return ms < pre ? 0.02f : 0.02f + 0.9f * std::pow (10.0f, -1.5f * (ms - pre) / decay->natural());
        };
        auto response = [this] (float x)
        {
            constexpr double sr = 96000.0;
            Biquad f[3];
            configure (f, color->natural(), bellFreq->natural(), bellWidth->natural(), bellGain->natural(), sr);
            const auto hz = 20.0f * std::pow (1000.0f, x);
            float db = 0.0f;
            for (auto& q : f) db += juce::Decibels::gainToDecibels (q.magnitude (hz, sr));
            // The two filters, as one-poles (a pair for the low-pass)
            auto onePole = [] (float f, float fc) { return 1.0f / std::sqrt (1.0f + (f / fc) * (f / fc)); };
            if (highcut->natural() < 19900.0f) db += 2.0f * juce::Decibels::gainToDecibels (onePole (hz, highcut->natural()));
            db += juce::Decibels::gainToDecibels (onePole (lowcut->natural(), hz));
            return juce::jlimit (0.0f, 1.0f, 0.5f + db / 40.0f);
        };
        return { { "Reverb", { { { "Space", 1.0f,
                                   { { { "type", "Type" }, { "size", "Size" }, { "decay", "Decay" }, { "predelay", "Pre-delay" },
                                       { "follow", "Tempo" }, { "mix", "Mix" } },
                                     { { "early", "Early/late" }, { "width", "Width" }, { "modulation", "Modulation" },
                                       { "damp", "Damping" }, { "ducking", "Ducking" } } },
                                   curveGraph (tail, { "decay", "predelay", "follow" }, "decay") } } } },
                 { "Tone", { { { "Tone of the reverb", 1.0f,
                                 { { { "lowcut", "High-pass" }, { "highcut", "Low-pass" }, { "color", "Color" } },
                                   { { "bellFreq", "Bell freq" }, { "bellWidth", "Bell width" }, { "bellGain", "Bell gain" } } },
                                 curveGraph (response, { "lowcut", "highcut", "color", "bellFreq", "bellWidth", "bellGain" },
                                             "bellFreq", "bellGain", true) } } } } };
    }

    std::vector<FactoryPreset> factoryPresets() const override
    {
        return { { "Concert Hall", { { "type", hall }, { "size", 0.75f }, { "decay", 2800 }, { "predelay", 25 }, { "early", 0.25f }, { "mix", 0.25f } } },
                 { "Cathedral", { { "type", hall }, { "size", 1.0f }, { "decay", 8000 }, { "predelay", 40 }, { "damp", 4000 }, { "modulation", 0.35f }, { "mix", 0.35f } } },
                 { "Small Room", { { "type", room }, { "size", 0.35f }, { "decay", 600 }, { "predelay", 4 }, { "early", 0.55f }, { "mix", 0.2f } } },
                 { "Studio Room", { { "type", room }, { "size", 0.55f }, { "decay", 1100 }, { "predelay", 8 }, { "early", 0.4f }, { "color", -20 }, { "mix", 0.2f } } },
                 { "Bright Plate", { { "type", plate }, { "size", 0.6f }, { "decay", 2200 }, { "predelay", 15 }, { "color", 35 }, { "lowcut", 250 }, { "mix", 0.25f } } },
                 { "Vocal Plate", { { "type", plate }, { "size", 0.5f }, { "decay", 1600 }, { "follow", 2 }, { "ducking", 0.4f }, { "bellFreq", 3000 }, { "bellGain", -3 }, { "mix", 0.25f } } },
                 { "Surf Spring", { { "type", spring }, { "size", 0.5f }, { "decay", 2500 }, { "predelay", 0 }, { "mix", 0.35f } } },
                 { "Organ Spring", { { "type", spring }, { "size", 0.4f }, { "decay", 1800 }, { "predelay", 0 }, { "highcut", 5000 }, { "mix", 0.25f } } },
                 { "Lush Pad Space", { { "type", hall }, { "size", 0.9f }, { "decay", 6000 }, { "modulation", 0.7f }, { "width", 140 }, { "color", -25 }, { "mix", 0.4f } } },
                 { "Clear Piano", { { "type", hall }, { "size", 0.6f }, { "decay", 2000 }, { "follow", 3 }, { "ducking", 0.5f }, { "lowcut", 200 }, { "mix", 0.25f } } } };
    }

    void prepareToPlay (double sr, int) override
    {
        // Longest line times the largest size, plus the most the modulation moves it
        for (auto& l : lines) l.prepare ((int) (sr * 0.15));
        for (auto& c : diffusers) for (auto& l : c) l.prepare ((int) (sr * 0.02));
        // The longest pre-delay (an eighth at 60 bpm) and the early reflections after it
        for (auto& l : pre) l.prepare ((int) (sr * (maxPredelayMs + 160.0f) * 0.001f));
        s.prepare (sr, size->get(), 0.4); pd.prepare (sr, predelayMs(), 0.2); m.prepare (sr, mix->get());
        const auto t = currentType();
        ts.prepare (sr, typeScale[t], 0.4); dif.prepare (sr, typeDiffusion[t], 0.4); spr.prepare (sr, t == spring ? 1.0f : 0.0f, 0.1);
        md.prepare (sr, modulation->get(), 0.2); w.prepare (sr, width->natural() * 0.01f); er.prepare (sr, early->get());
        du.prepare (sr, ducking->get());
        const auto rate = sr / step;
        co.prepare (rate, color->natural()); bf.prepare (rate, bellFreq->get()); bw.prepare (rate, bellWidth->natural()); bg.prepare (rate, bellGain->natural());
        duckAttack = 1.0f - std::exp (-1.0f / (0.01f * (float) sr));
        duckRelease = 1.0f - std::exp (-1.0f / (0.3f * (float) sr));
        reset();
    }

    void reset() override
    {
        for (auto& l : lines) l.clear();
        for (auto& c : diffusers) for (auto& l : c) l.clear();
        for (auto& l : pre) l.clear();
        for (auto& o : lp) o.z = 0.0f;
        for (auto& o : hp) o.z = 0.0f;
        for (auto& o : top) o.z = 0.0f;
        for (auto& o : earlyHp) o.z = 0.0f;
        for (auto& o : springBand) o.z = 0.0f;
        for (auto& c : chirp) for (auto& a : c) a = {};
        for (auto& b : tone) for (int c = 0; c < 2; ++c) b.z1[c] = b.z2[c] = 0.0f;
        envelope = 0.0f;
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        const auto sr = (float) getSampleRate();
        const auto t = currentType();
        s.setTargetValue (size->get()); pd.setTargetValue (predelayMs()); m.setTargetValue (mix->get());
        ts.setTargetValue (typeScale[t]); dif.setTargetValue (typeDiffusion[t]); spr.setTargetValue (t == spring ? 1.0f : 0.0f);
        md.setTargetValue (modulation->get()); w.setTargetValue (width->natural() * 0.01f); er.setTargetValue (early->get());
        du.setTargetValue (ducking->get());
        co.setTargetValue (color->natural()); bf.setTargetValue (bellFreq->get()); bw.setTargetValue (bellWidth->natural()); bg.setTargetValue (bellGain->natural());
        for (auto& o : lp) o.setCutoff (damp->natural() * (t == plate ? 1.4f : 1.0f), sr);
        for (auto& o : hp) o.setCutoff (lowcut->natural(), sr);
        for (auto& o : earlyHp) o.setCutoff (lowcut->natural(), sr);
        const auto lowPass = highcut->natural();
        const auto isLowPassed = lowPass < 19900.0f;
        for (auto& o : top) o.setCutoff (lowPass, sr);
        springBand[0].setCutoff (4200.0f, sr); springBand[1].setCutoff (4200.0f, sr);
        springBand[2].setCutoff (180.0f, sr); springBand[3].setCutoff (180.0f, sr);

        // Loop gain of each line so that all of them fall by 60 dB in the decay time
        const auto target = scaleFor (s.getTargetValue()) * ts.getTargetValue();
        float gains[N];
        for (int k = 0; k < N; ++k)
            gains[k] = std::pow (10.0f, -3.0f * lengthsMs[k] * target / decay->natural());

        const auto toneIsFlat = std::abs (co.getTargetValue()) < 0.01f && std::abs (bg.getTargetValue()) < 0.01f
                                && ! co.isSmoothing() && ! bg.isSmoothing();

        auto* l = buffer.getWritePointer (0);
        auto* r = buffer.getWritePointer (1);
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            if (i % step == 0)
                configure (tone, co.getNextValue(), bellFreq->spec.toNatural (bf.getNextValue()), bw.getNextValue(), bg.getNextValue(), sr);

            // How loud the playing is, for ducking
            const auto level = juce::jmax (std::abs (l[i]), std::abs (r[i]));
            envelope += (level > envelope ? duckAttack : duckRelease) * (level - envelope);

            const auto before = pd.getNextValue() * 0.001f * sr;
            pre[0].write (l[i]);
            pre[1].write (r[i]);
            float in[2] { hp[0].high (pre[0].at (before)), hp[1].high (pre[1].at (before)) };

            // A spring's chirp: a chain of all-passes that delays high notes less than low ones
            const auto sp = spr.getNextValue();
            if (sp > 0.0001f)
                for (int c = 0; c < 2; ++c)
                {
                    auto v = in[c];
                    for (auto& a : chirp[c]) v = a.tick (v, 0.65f);
                    in[c] += sp * (v - in[c]);
                }

            const auto g = dif.getNextValue();
            for (int c = 0; c < 2; ++c)
                for (int k = 0; k < 4; ++k)
                {
                    auto& line = diffusers[c][k];
                    const auto delayed = line.at ((diffuseMs[k] + 0.37f * (float) c) * 0.001f * sr);
                    const auto v = in[c] - g * delayed;
                    line.write (v);
                    in[c] = delayed + g * v;
                }

            phase += 0.31f / sr; phase -= std::floor (phase);
            const auto scale = scaleFor (s.getNextValue()) * ts.getNextValue() * 0.001f * sr;
            // Depth in ms: 0.22 at the usual setting, as it always was
            const auto mo = md.getNextValue();
            const auto depth = mo * mo * (0.22f / (usualModulation * usualModulation)) * 0.001f * sr;
            float out[N], sum = 0.0f;
            for (int k = 0; k < N; ++k)
            {
                // Slightly moving line lengths keep the tail from ringing metallically.
                // A parabola is close enough to a sine and costs much less.
                auto ph = phase + (float) k / N; ph -= std::floor (ph);
                const auto q = ph * 2.0f - 1.0f, wave = 4.0f * q * (1.0f - std::abs (q));
                out[k] = lp[k].low (lines[k].at (lengthsMs[k] * scale + (1.0f + wave) * depth)) * gains[k];
                sum += out[k];
            }
            // Householder mixing: lossless, and every line feeds every other
            sum *= 2.0f / N;
            for (int k = 0; k < N; ++k)
                lines[k].write (in[k & 1] + out[k] - sum);

            auto wl = 0.42f * (out[0] - out[2] + out[4] - out[6] + 0.5f * (out[1] - out[5]));
            auto wr = 0.42f * (out[1] - out[3] + out[5] - out[7] + 0.5f * (out[2] - out[6]));

            // Early reflections: taps on the pre-delay line, spread by the size of the space
            const auto e = er.getNextValue();
            if (e > 0.0001f)
            {
                const auto spread = scaleFor (s.getCurrentValue()) * ts.getCurrentValue() * 0.001f * sr;
                float el = 0.0f, eR = 0.0f;
                for (int k = 0; k < taps; ++k)
                {
                    el += tapGains[k] * pre[0].at (before + tapMs[k] * spread);
                    eR += tapGains[k] * pre[1].at (before + tapMs[(k + 3) % taps] * spread);
                }
                el = earlyHp[0].high (el);
                eR = earlyHp[1].high (eR);
                // Equal power between the tail and the reflections
                const auto late = std::cos (e * juce::MathConstants<float>::halfPi), first = std::sin (e * juce::MathConstants<float>::halfPi);
                wl = wl * late + el * first * 0.55f;
                wr = wr * late + eR * first * 0.55f;
            }

            const auto wid = w.getNextValue();
            if (std::abs (wid - 1.0f) > 0.0001f)
            {
                const auto centre = 0.5f * (wl + wr), side = 0.5f * (wl - wr) * wid;
                wl = centre + side;
                wr = centre - side;
            }

            if (isLowPassed)
            {
                wl = top[1].low (top[0].low (wl));
                wr = top[3].low (top[2].low (wr));
            }
            if (sp > 0.0001f)
            {
                // A spring tank is narrow-band
                const auto bl = springBand[2].high (springBand[0].low (wl)), br = springBand[3].high (springBand[1].low (wr));
                wl += sp * (bl * 1.6f - wl);
                wr += sp * (br * 1.6f - wr);
            }
            if (! toneIsFlat)
                for (auto& q : tone) { wl = q.tick (0, wl); wr = q.tick (1, wr); }

            const auto d = du.getNextValue();
            if (d > 0.0001f)
            {
                // Up to 24 dB quieter while playing, swelling back as notes stop
                const auto duck = std::pow (10.0f, -1.2f * d * juce::jmin (1.0f, envelope * 4.0f));
                wl *= duck;
                wr *= duck;
            }

            const MixGains gm (m.getNextValue());
            l[i] = l[i] * gm.dry + wl * gm.wet;
            r[i] = r[i] * gm.dry + wr * gm.wet;
        }
    }

    /** The pre-delay: the knob, or a note at the song's tempo. */
    float predelayMs() const
    {
        static constexpr double beats[] { 0.0, 1.0 / 16.0, 1.0 / 8.0, 0.25, 0.375, 0.5 };
        const auto i = juce::jlimit (0, 5, follow->choiceIndex());
        if (i == 0) return predelay->natural();
        return (float) juce::jlimit (0.0, (double) maxPredelayMs, beats[i] * 60000.0 / juce::jmax (1.0, clock.tempo.load (std::memory_order_relaxed)));
    }

private:
    static constexpr int N = 8, taps = 6, step = 32;
    static constexpr float maxPredelayMs = 500.0f, usualModulation = 0.2f;
    static constexpr float lengthsMs[N] { 31.3f, 36.7f, 41.9f, 47.1f, 53.9f, 61.3f, 69.7f, 79.1f };
    static constexpr float diffuseMs[4] { 2.1f, 3.7f, 7.3f, 11.9f };
    static constexpr float tapMs[taps] { 4.3f, 9.7f, 14.1f, 21.3f, 29.9f, 41.7f };
    static constexpr float tapGains[taps] { 0.9f, 0.75f, -0.62f, 0.5f, -0.4f, 0.3f };
    // Hall is as it always was; a room is smaller, a plate denser, a spring short and springy
    static constexpr float typeScale[4] { 1.0f, 0.5f, 0.75f, 0.6f };
    static constexpr float typeDiffusion[4] { 0.62f, 0.55f, 0.72f, 0.45f };
    static float scaleFor (float size) { return 0.35f + 1.25f * size; }
    int currentType() const { return juce::jlimit (0, 3, type->choiceIndex()); }

    /** Color tilts around 800 Hz: below 0 darker, above it brighter; then the bell. */
    static void configure (Biquad* f, float colorPercent, float bellHz, float octaves, float bellDb, double sr)
    {
        const auto tilt = colorPercent * 0.06f; // up to 6 dB each way
        f[0].set (Biquad::lowShelf, 800.0f, 0.5f, -tilt, sr);
        f[1].set (Biquad::highShelf, 800.0f, 0.5f, tilt, sr);
        const auto q = 1.0f / (2.0f * std::sinh (std::log (2.0f) / 2.0f * octaves));
        f[2].set (Biquad::peak, bellHz, q, bellDb, sr);
    }

    struct AllPass
    {
        float x1 = 0.0f, y1 = 0.0f;
        float tick (float x, float a) { const auto y = -a * x + x1 + a * y1; x1 = x; y1 = y; return y; }
    };

    Param *size, *decay, *damp, *predelay, *lowcut, *mix;
    Param *type, *highcut, *color, *bellFreq, *bellWidth, *bellGain, *width, *modulation, *early, *ducking, *follow;
    Line lines[N], diffusers[2][4], pre[2];
    OnePole lp[N], hp[2], earlyHp[2], top[4], springBand[4];
    AllPass chirp[2][12];
    Biquad tone[3];
    Smooth s, pd, m, ts, dif, spr, md, w, er, du, co, bf, bw, bg;
    float phase = 0.0f, envelope = 0.0f, duckAttack = 0.0f, duckRelease = 0.0f;
};
} // namespace

std::unique_ptr<Module> createDrive()  { return std::make_unique<Drive>(); }
std::unique_ptr<Module> createEq()     { return std::make_unique<Eq>(); }
std::unique_ptr<Module> createChorus() { return std::make_unique<Chorus>(); }
std::unique_ptr<Module> createDelay()  { return std::make_unique<Delay>(); }
std::unique_ptr<Module> createReverb() { return std::make_unique<Reverb>(); }

float distortionShape (int model, float x, float gain, float bias) { return Drive::shape (model, x, gain, bias); }

} // namespace ek
