#include "Effects.h"

#include <complex>
#include <juce_dsp/juce_dsp.h>

// EasyKeys' own effects. All of them are stereo in and out, allocate only in
// prepareToPlay, and smooth every control that could otherwise click.

namespace ek
{
namespace
{
constexpr float twoPi = juce::MathConstants<float>::twoPi;

struct Smooth : juce::SmoothedValue<float>
{
    void prepare (double sr, float start, double seconds = 0.03)
    {
        reset (sr, seconds);
        setCurrentAndTargetValue (start);
    }
};

/** Equal-power balance of dry and wet. */
struct MixGains
{
    float dry, wet;
    explicit MixGains (float mix)
        : dry (std::cos (mix * juce::MathConstants<float>::halfPi)),
          wet (std::sin (mix * juce::MathConstants<float>::halfPi)) {}
};

/** Delay line read at fractional positions. */
class Line
{
public:
    void prepare (int maxSamples)
    {
        buffer.assign ((size_t) juce::nextPowerOfTwo (maxSamples + 4), 0.0f);
        mask = (int) buffer.size() - 1;
        pos = 0;
    }
    void clear()                { std::fill (buffer.begin(), buffer.end(), 0.0f); }
    void write (float x)        { pos = (pos + 1) & mask; buffer[(size_t) pos] = x; }
    float at (int delay) const  { return buffer[(size_t) ((pos - delay) & mask)]; }
    float at (float delay) const
    {
        const auto i = (int) delay;
        const auto f = delay - (float) i;
        return at (i) + f * (at (i + 1) - at (i));
    }

private:
    std::vector<float> buffer;
    int mask = 0, pos = 0;
};

struct OnePole
{
    float z = 0.0f, a = 1.0f;
    void setCutoff (float hz, double sr) { a = 1.0f - std::exp (-twoPi * juce::jmin (hz, (float) sr * 0.49f) / (float) sr); }
    float low (float x)  { return z += a * (x - z); }
    float high (float x) { return x - low (x); }
};

Graph curveGraph (std::function<float (float)> fn, juce::StringArray watched,
                  juce::String dragX = {}, juce::String dragY = {}, bool bipolar = false)
{
    Graph g;
    g.type = Graph::Type::curve;
    g.curve = std::move (fn);
    g.watched = std::move (watched);
    g.dragX = std::move (dragX);
    g.dragY = std::move (dragY);
    g.bipolar = bipolar;
    return g;
}

//==============================================================================
class Drive final : public Module
{
public:
    Drive() : Module ({ "drive", "Drive", "Tube-style saturation", 0xffff6b4a })
    {
        amount = &add (Param::linear ("amount", "Drive", 0.0f, 36.0f, 12.0f, "dB", 1));
        bias = &add (Param::percent ("bias", "Asymmetry", 0.2f));
        tone = &add (Param::logarithmic ("tone", "Tone", 800.0f, 18000.0f, 7000.0f, "Hz"));
        level = &add (Param::linear ("level", "Level", -18.0f, 12.0f, 0.0f, "dB", 1));
        mix = &add (Param::percent ("mix", "Mix", 1.0f));
    }

    std::vector<Page> panel() override
    {
        return { { "Drive", { { { "Saturation", 1.0f,
            { { { "amount", "Drive" }, { "bias", "Asymmetry" }, { "tone", "Tone" }, { "level", "Level" }, { "mix", "Mix" } } },
            curveGraph ([this] (float x) { return 0.5f + 0.45f * shape (x * 2.0f - 1.0f, gain(), bias->get()) / norm (gain()); },
                        { "amount", "bias" }, {}, "amount", true) } } } } };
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

        juce::dsp::AudioBlock<float> block (buffer.getArrayOfWritePointers(), 2, (size_t) n);
        auto up = oversampler.processSamplesUp (block);
        auto* ul = up.getChannelPointer (0);
        auto* ur = up.getChannelPointer (1);
        for (size_t i = 0; i < up.getNumSamples(); ++i)
        {
            const auto gn = g.getNextValue(), bn = b.getNextValue(), k = 1.0f / norm (gn);
            ul[i] = shape (ul[i], gn, bn) * k;
            ur[i] = shape (ur[i], gn, bn) * k;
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

private:
    static float shape (float x, float g, float bias)
    {
        const auto offset = bias * 0.6f;
        return std::tanh (x * g + offset) - std::tanh (offset);
    }
    /** Keeps loudness roughly level as drive rises. */
    static float norm (float g) { return std::pow (g, 0.6f); }
    float gain() const { return juce::Decibels::decibelsToGain (amount->natural()); }

    Param *amount, *bias, *tone, *level, *mix;
    // Minimum-phase halfband: adds well under a millisecond of delay
    juce::dsp::Oversampling<float> oversampler { 2, 1, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, false };
    juce::AudioBuffer<float> dry;
    Smooth g, b, out, m;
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
    }

    std::vector<Page> panel() override
    {
        auto taps = [this] (float x)
        {
            const auto ms = x * 3000.0f, t = time->natural();
            const auto n = std::floor (ms / t);
            const auto since = ms - n * t;
            const auto level = n < 1.0f ? (ms < 25.0f ? 1.0f : 0.0f) : since < 25.0f ? std::pow (feedback->get(), n - 1.0f) * 0.8f : 0.0f;
            return 0.03f + 0.9f * level;
        };
        return { { "Delay", { { { "Echo", 1.0f,
            { { { "time", "Time" }, { "feedback", "Repeats" }, { "tone", "Tone" }, { "wobble", "Wobble" }, { "mix", "Mix" } },
              { { "pingpong", "Ping-pong" } } },
            curveGraph (taps, { "time", "feedback" }, "time", "feedback") } } } } };
    }

    void prepareToPlay (double sr, int) override
    {
        for (auto& l : lines) l.prepare ((int) (sr * 1.6));
        t.prepare (sr, time->natural(), 0.25); // slow, so moving it bends the pitch like tape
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
        t.setTargetValue (time->natural()); f.setTargetValue (feedback->get());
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
    Param *time, *feedback, *tone, *wobble, *pingpong, *mix;
    Line lines[2];
    OnePole lp[2], hp[2];
    Smooth t, f, m, p;
    float phase = 0.0f;
};

//==============================================================================
/** Eight-line feedback delay network with input diffusion and slow modulation. */
class Reverb final : public Module
{
public:
    Reverb() : Module ({ "reverb", "Reverb", "Smooth hall and plate", 0xfff2a7c3 })
    {
        size = &add (Param::percent ("size", "Size", 0.6f));
        decay = &add (Param::logarithmic ("decay", "Decay", 300.0f, 20000.0f, 2200.0f, "ms"));
        damp = &add (Param::logarithmic ("damp", "Damping", 1000.0f, 16000.0f, 6000.0f, "Hz"));
        predelay = &add (Param::linear ("predelay", "Pre-delay", 0.0f, 150.0f, 12.0f, "ms"));
        lowcut = &add (Param::logarithmic ("lowcut", "Low cut", 20.0f, 600.0f, 140.0f, "Hz"));
        mix = &add (Param::percent ("mix", "Mix", 0.22f));
    }

    std::vector<Page> panel() override
    {
        auto tail = [this] (float x)
        {
            const auto ms = x * 6000.0f, pre = predelay->natural();
            return ms < pre ? 0.02f : 0.02f + 0.9f * std::pow (10.0f, -1.5f * (ms - pre) / decay->natural());
        };
        return { { "Reverb", { { { "Space", 1.0f,
            { { { "size", "Size" }, { "decay", "Decay" }, { "damp", "Damping" }, { "predelay", "Pre-delay" },
                { "lowcut", "Low cut" }, { "mix", "Mix" } } },
            curveGraph (tail, { "decay", "predelay" }, "decay") } } } } };
    }

    void prepareToPlay (double sr, int) override
    {
        for (auto& l : lines) l.prepare ((int) (sr * 0.14));
        for (auto& c : diffusers) for (auto& l : c) l.prepare ((int) (sr * 0.02));
        for (auto& l : pre) l.prepare ((int) (sr * 0.16));
        s.prepare (sr, size->get(), 0.4); pd.prepare (sr, predelay->natural(), 0.2); m.prepare (sr, mix->get());
        reset();
    }

    void reset() override
    {
        for (auto& l : lines) l.clear();
        for (auto& c : diffusers) for (auto& l : c) l.clear();
        for (auto& l : pre) l.clear();
        for (auto& o : lp) o.z = 0.0f;
        for (auto& o : hp) o.z = 0.0f;
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        const auto sr = (float) getSampleRate();
        s.setTargetValue (size->get()); pd.setTargetValue (predelay->natural()); m.setTargetValue (mix->get());
        for (auto& o : lp) o.setCutoff (damp->natural(), sr);
        for (auto& o : hp) o.setCutoff (lowcut->natural(), sr);

        // Loop gain of each line so that all of them fall by 60 dB in the decay time
        const auto target = scaleFor (s.getTargetValue());
        float gains[N];
        for (int k = 0; k < N; ++k)
            gains[k] = std::pow (10.0f, -3.0f * lengthsMs[k] * target / decay->natural());

        auto* l = buffer.getWritePointer (0);
        auto* r = buffer.getWritePointer (1);
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const auto before = pd.getNextValue() * 0.001f * sr;
            pre[0].write (l[i]);
            pre[1].write (r[i]);
            float in[2] { hp[0].high (pre[0].at (before)), hp[1].high (pre[1].at (before)) };
            for (int c = 0; c < 2; ++c)
                for (int k = 0; k < 4; ++k)
                {
                    auto& line = diffusers[c][k];
                    const auto delayed = line.at ((diffuseMs[k] + 0.37f * (float) c) * 0.001f * sr);
                    const auto v = in[c] - 0.62f * delayed;
                    line.write (v);
                    in[c] = delayed + 0.62f * v;
                }

            phase += 0.31f / sr; phase -= std::floor (phase);
            const auto scale = scaleFor (s.getNextValue()) * 0.001f * sr;
            float out[N], sum = 0.0f;
            for (int k = 0; k < N; ++k)
            {
                // Slightly moving line lengths keep the tail from ringing metallically.
                // A parabola is close enough to a sine and costs much less.
                auto ph = phase + (float) k / N; ph -= std::floor (ph);
                const auto q = ph * 2.0f - 1.0f, wave = 4.0f * q * (1.0f - std::abs (q));
                out[k] = lp[k].low (lines[k].at (lengthsMs[k] * scale + (1.0f + wave) * 0.00022f * sr)) * gains[k];
                sum += out[k];
            }
            // Householder mixing: lossless, and every line feeds every other
            sum *= 2.0f / N;
            for (int k = 0; k < N; ++k)
                lines[k].write (in[k & 1] + out[k] - sum);

            const auto wl = 0.42f * (out[0] - out[2] + out[4] - out[6] + 0.5f * (out[1] - out[5]));
            const auto wr = 0.42f * (out[1] - out[3] + out[5] - out[7] + 0.5f * (out[2] - out[6]));
            const MixGains g (m.getNextValue());
            l[i] = l[i] * g.dry + wl * g.wet;
            r[i] = r[i] * g.dry + wr * g.wet;
        }
    }

private:
    static constexpr int N = 8;
    static constexpr float lengthsMs[N] { 31.3f, 36.7f, 41.9f, 47.1f, 53.9f, 61.3f, 69.7f, 79.1f };
    static constexpr float diffuseMs[4] { 2.1f, 3.7f, 7.3f, 11.9f };
    static float scaleFor (float size) { return 0.35f + 1.25f * size; }

    Param *size, *decay, *damp, *predelay, *lowcut, *mix;
    Line lines[N], diffusers[2][4], pre[2];
    OnePole lp[N], hp[2];
    Smooth s, pd, m;
    float phase = 0.0f;
};
} // namespace

std::unique_ptr<Module> createDrive()  { return std::make_unique<Drive>(); }
std::unique_ptr<Module> createEq()     { return std::make_unique<Eq>(); }
std::unique_ptr<Module> createChorus() { return std::make_unique<Chorus>(); }
std::unique_ptr<Module> createDelay()  { return std::make_unique<Delay>(); }
std::unique_ptr<Module> createReverb() { return std::make_unique<Reverb>(); }

} // namespace ek
