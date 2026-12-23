#include "Later.h"
#include "PolyModule.h"
#include "../effects/EffectTools.h"

namespace ek
{
namespace
{
using tools::twoPi;

/** Every key at once, from twelve tones divided down by two, as in the string machines of the 1970s: a few registers, one
    way of swelling and dying away for all, and the ensemble of three delays that makes strings of it. */
class StringMachine final : public PolyModule
{
public:
    static constexpr int numRegisters = 6;
    StringMachine() : PolyModule ({ "strings", "String Machine", "Every key at once, through an ensemble of three delays", 0xffc79bff, true, "Strings" })
    {
        static const char* const names[] { "Contrabass", "Cello", "Horn", "Trumpet", "Viola", "Violin" };
        static const char* const ids[] { "contrabass", "cello", "horn", "trumpet", "viola", "violin" };
        for (int i = 0; i < numRegisters; ++i) registers[i] = &add (Param::percent (ids[i], names[i], i == 4 ? 0.8f : i == 5 ? 0.7f : 0.0f));
        split = &add (Param::choice ("split", "Bass registers", { "Below middle C", "Below the C under it", "On every key" }, 0));
        attack = &add (Param::logarithmic ("attack", "Crescendo", 2.0f, 4000.0f, 90.0f, "ms"));
        release = &add (Param::logarithmic ("release", "Sustain", 10.0f, 8000.0f, 450.0f, "ms"));
        swell = &add (Param::choice ("swell", "Swells", { "Each key", "All together" }, 0));
        pluck = &add (Param::percent ("pluck", "Pluck", 0.0f));
        pluckTime = &add (Param::logarithmic ("pluckTime", "Pluck time", 30.0f, 2000.0f, 250.0f, "ms"));
        tone = &add (Param::percent ("tone", "Tone", 0.6f));
        sweep = &add (Param::linear ("sweep", "Tone swells", -100.0f, 100.0f, 0.0f, "%"));
        resonance = &add (Param::percent ("resonance", "Resonance", 0.0f));
        ensemble = &add (Param::choice ("ensemble", "Ensemble", { "Off", "Full", "Light", "Deep" }, 1));
        slow = &add (Param::logarithmic ("slow", "Slow turn", 0.1f, 3.0f, 0.63f, "Hz"));
        fast = &add (Param::logarithmic ("fast", "Quick turn", 2.0f, 12.0f, 6.0f, "Hz"));
        depth = &add (Param::percent ("depth", "Ensemble depth", 0.5f));
        phaser = &add (Param::percent ("phaser", "Phaser", 0.0f));
        phaserSpeed = &add (Param::logarithmic ("phaserSpeed", "Phaser speed", 0.03f, 6.0f, 0.25f, "Hz"));
        detune = &add (Param::linear ("detune", "Second set", 0.0f, 25.0f, 0.0f, "ct", 1));
        vibrato = &add (Param::percent ("vibrato", "Vibrato", 0.0f));
        noise = &add (Param::percent ("noise", "Hiss", 0.08f));
        bendRange = &add (Param::linear ("bendRange", "Bend", 0.0f, 12.0f, 2.0f, "st"));
        volume = &add (Param::linear ("volume", "Volume", -24.0f, 12.0f, 0.0f, "dB", 1));
    }

    std::vector<Page> panel() override
    {
        Graph g;
        g.type = Graph::Type::picture;
        g.live = true;
        g.watched = { "ensemble", "depth" };
        g.dragX = "slow"; g.dragY = "depth";
        g.picture = [this] (juce::Graphics& to, juce::Rectangle<float> r)
        {
            // The three delays, each a third of a turn from the next
            r = r.reduced (10.0f, 6.0f);
            const auto on = ensemble->choiceIndex() > 0;
            for (int line = 0; line < 3; ++line)
            {
                juce::Path p;
                for (int i = 0; i <= 100; ++i)
                {
                    const auto t = 0.02f * (float) i;
                    const auto y = on ? delayAt (line, slowTurn + t * slow->natural(), fastTurn + t * fast->natural()) : 0.5f;
                    const juce::Point<float> at { r.getX() + r.getWidth() * (float) i / 100.0f, r.getCentreY() - r.getHeight() * 0.45f * (y * 2.0f - 1.0f) };
                    if (i == 0) p.startNewSubPath (at); else p.lineTo (at);
                }
                to.setColour (juce::Colour (info.accent).withMultipliedBrightness (1.0f - 0.22f * (float) line).withAlpha (on ? 0.9f : 0.25f));
                to.strokePath (p, juce::PathStrokeType (2.0f));
            }
        };
        return { { "String Machine", {
                     { { "Registers", 1.4f, { { { "contrabass", "Contrabass" }, { "cello", "Cello" }, { "horn", "Horn" }, { "trumpet", "Trumpet" }, { "viola", "Viola" }, { "violin", "Violin" }, { "split", "Bass keys" } } } } },
                     { { "Swell", 1.2f, { { { "attack", "Crescendo" }, { "release", "Sustain" }, { "swell", "" }, { "pluck", "Pluck" }, { "pluckTime", "Time" } } } },
                       { "Tone", 1.0f, { { { "tone", "Tone" }, { "sweep", "Swells" }, { "resonance", "Resonance" }, { "detune", "Second set" } } } } } } },
                 { "Ensemble and output", {
                     { { "Ensemble", 1.2f, { { { "ensemble", "" }, { "slow", "Slow" }, { "fast", "Quick" }, { "depth", "Depth" } } }, g },
                       { "Phaser and output", 1.0f, { { { "phaser", "Phaser" }, { "phaserSpeed", "Speed" }, { "vibrato", "Vibrato" } }, { { "noise", "Hiss" }, { "bendRange", "Bend" }, { "volume", "Volume" } } } } } } } };
    }

protected:
    void ready() override { for (auto& l : lines) l.prepare ((int) (0.03f * rate)); }
    void silence() override
    {
        for (int i = 0; i < 128; ++i) { level[(size_t) i] = 0.0f; plucked[(size_t) i] = 0.0f; }
        for (int c = 0; c < 24; ++c) phase[(size_t) c] = 0.5 + 0.5 * (double) luck (c);
        for (auto& f : form) f = {};
        for (auto& l : lines) l.clear();
        for (auto& a : pass) a = 0.0f;
        whole = low = band = 0.0f; slowTurn = fastTurn = phaserTurn = vibratoTurn = 0.0f; seed = 5; again = 0.0f; hissLow = 0.0f;
        for (int i = 0; i < 3; ++i) at[i] = target[i] = glide[i] = 0.0f;
        for (int i = 0; i < 3; ++i) at[i] = target[i] = glide[i] = 0.0f;
        numDown = 0;
    }
    void press_ (int key, float) override
    {
        plucked[(size_t) key] = 1.0f;
        numDown = 0; for (int k = 0; k < 128; ++k) numDown += isHeld (k) ? 1 : 0;
        if (numDown == 1 && swell->choiceIndex() == 1) { whole = juce::jmin (whole, 0.02f); }
    }
    void letGo (int) override { numDown = 0; for (int k = 0; k < 128; ++k) numDown += isHeld (k) ? 1 : 0; }

    void render (float* l, float* r, int n) override
    {
        const auto step = (float) n / rate;
        const auto up = 1.0f - std::exp (-step * 2300.0f / attack->natural()), off = 1.0f - std::exp (-step * 2300.0f / release->natural()), drops = std::exp (-step * 2300.0f / pluckTime->natural());
        const auto together = swell->choiceIndex() == 1;
        whole += ((numDown > 0 ? 1.0f : 0.0f) - whole) * (numDown > 0 ? up : off);
        vibratoTurn += 5.6f * step; vibratoTurn -= std::floor (vibratoTurn);
        const auto shake = 0.35f * juce::jmin (1.0f, vibrato->get() + wheel) * std::sin (twoPi * vibratoTurn) + bend * bendRange->natural();
        const auto apart = detune->natural();

        // Twelve tones, from which all the others are divided: so octaves stand still against each other
        double inc[24];
        for (int c = 0; c < 24; ++c) inc[c] = (double) hertz (12.0f + (float) (c % 12) + shake + (c < 12 ? -0.5f : 0.5f) * 0.01f * apart + 0.004f * luck (c)) / rate; // the lowest octave: the others are multiples
        float raw[numRegisters][chunk] {};
        const auto split_ = split->choiceIndex(), bassTop = split_ == 0 ? 60 : split_ == 1 ? 48 : 128;
        // Contrabass 16', cello 8' for the low keys; horn and trumpet 8'; viola 8', violin 4' (an octave up)
        static constexpr int octave[] { -1, 0, 0, 0, 0, 1 };
        const auto sets = apart > 0.01f ? 2 : 1;
        auto any = 0.0f;
        for (int key = 0; key < 128; ++key)
        {
            auto& e = level[(size_t) key];
            const auto held = isHeld (key);
            const auto was = e;
            e += ((held ? 1.0f : 0.0f) - e) * (held ? (together ? 1.0f - std::exp (-step / 0.004f) : up) : off);
            auto& p = plucked[(size_t) key];
            const auto pWas = p;
            p *= held ? drops : drops * (1.0f - off);
            if (e < 2.0e-5f) { e = 0.0f; continue; }
            const auto dips = pluck->get();
            const auto from = was * (1.0f - dips + dips * 1.6f * pWas), to = e * (1.0f - dips + dips * 1.6f * p);
            any = juce::jmax (any, to);
            const auto isLow = key < bassTop;
            for (int s = 0; s < sets; ++s)
            {
                const auto c = key % 12 + 12 * s;
                const auto oct = key / 12 - 1;
                float saws[3][chunk]; // an octave below, itself, and an octave above
                const auto needs = [&] (int o) { return (o == -1 && isLow && registers[0]->get() > 0.0f) || (o == 0 && ((isLow && registers[1]->get() > 0.0f) || registers[2]->get() + registers[3]->get() + registers[4]->get() > 0.0f)) || (o == 1 && registers[5]->get() > 0.0f); };
                for (int o = -1; o <= 1; ++o)
                {
                    if (! needs (o)) continue;
                    const auto times = std::exp2 ((double) (oct + o));
                    auto at = phase[(size_t) c] * times;
                    at -= std::floor (at);
                    const auto by = inc[c] * times;
                    auto* out = saws[o + 1];
                    if (by > 0.4) { std::fill (out, out + n, 0.0f); continue; }
                    const auto d = (float) by;
                    auto t = (float) at;
                    for (int i = 0; i < n; ++i)
                    {
                        auto x = 2.0f * t - 1.0f;
                        if (t < d) { const auto q = t / d; x -= q + q - q * q - 1.0f; }
                        else if (t > 1.0f - d) { const auto q = (t - 1.0f) / d; x -= q * q + q + q + 1.0f; }
                        out[i] = x;
                        t += d; if (t >= 1.0f) t -= 1.0f;
                    }
                }
                for (int g = 0; g < numRegisters; ++g)
                {
                    if (registers[g]->get() <= 0.0f || (g < 2 && ! isLow)) continue;
                    const auto* in = saws[octave[g] + 1];
                    const auto slope = (to - from) / (float) n;
                    for (int i = 0; i < n; ++i) raw[g][i] += (from + slope * (float) i) * in[i];
                }
            }
        }
        for (int c = 0; c < 24; ++c) { phase[(size_t) c] += inc[c] * n; if (phase[(size_t) c] >= 1048576.0) phase[(size_t) c] -= 1048576.0; }

        // Each register is the same saw through filters of its own
        struct Shape { float low, high, peak, sharp, size; };
        static constexpr Shape shapes[] { { 40, 420, 180, 0.4f, 1.5f }, { 70, 1100, 420, 0.5f, 1.2f }, { 90, 700, 480, 1.2f, 1.3f }, { 250, 2600, 1300, 1.4f, 0.8f }, { 160, 4200, 1100, 0.35f, 0.9f }, { 320, 7000, 2300, 0.3f, 0.75f } };
        float mono[chunk] {};
        for (int g = 0; g < numRegisters; ++g)
        {
            auto& f = form[(size_t) g];
            const auto& s = shapes[g];
            const auto much = registers[g]->get() * s.size * 0.105f / std::sqrt ((float) sets);
            if (much <= 0.0f && f.quiet) continue;
            const auto a = 1.0f - std::exp (-twoPi * s.high / rate), h = 1.0f - std::exp (-twoPi * s.low / rate), k = std::tan (juce::MathConstants<float>::pi * s.peak / rate), q = 1.0f / (0.7f + 2.0f * s.sharp);
            for (int i = 0; i < n; ++i)
            {
                f.smooth += (raw[g][i] - f.smooth) * a;
                f.base += (f.smooth - f.base) * h;
                const auto x = f.smooth - f.base;
                const auto hp = (x - (q + k) * f.b - f.l) / (1.0f + k * (k + q)), bp = k * hp + f.b, lp = k * bp + f.l;
                f.b = k * hp + bp; f.l = k * bp + lp;
                f.gain += (much - f.gain) * 0.002f;
                mono[i] += f.gain * (x + s.sharp * 1.5f * bp);
            }
            f.quiet = much <= 0.0f && f.gain < 1.0e-5f;
        }

        const auto open = juce::jlimit (0.0f, 1.0f, tone->get() + 0.01f * sweep->natural() * (whole - (sweep->natural() > 0.0f ? 1.0f : 0.0f)) + 0.3f * press);
        const auto cut = juce::jmin (0.42f * rate, 180.0f * std::pow (90.0f, open)), k = std::tan (juce::MathConstants<float>::pi * cut / rate), q = 1.4f - 1.32f * resonance->get();
        phaserTurn += phaserSpeed->natural() * step; phaserTurn -= std::floor (phaserTurn);
        const auto sweepHz = 350.0f * std::exp2 (3.2f * (0.5f + 0.5f * std::sin (twoPi * phaserTurn))), ap = (1.0f - std::tan (juce::MathConstants<float>::pi * sweepHz / rate)) / (1.0f + std::tan (juce::MathConstants<float>::pi * sweepHz / rate));
        const auto phased = phaser->get(), hiss = 0.0035f * noise->get() * noise->get();
        const auto kind = ensemble->choiceIndex();
        const auto slowStep = slow->natural() / rate, fastStep = fast->natural() / rate;
        for (int i = 0; i < n; ++i)
        {
            auto x = mono[i] * (together ? whole : 1.0f);
            const auto hp = (x - (q + k) * band - low) / (1.0f + k * (k + q)), bp = k * hp + band, lp = k * bp + low;
            band = k * hp + bp; low = k * bp + lp;
            x = lp * (1.0f - 0.35f * resonance->get());
            if (phased > 0.0f)
            {
                auto y = x + 0.6f * phased * again;
                for (auto& z : pass) { const auto o = z - ap * y; z = y + ap * o; y = o; }
                again = std::tanh (y);
                x += phased * (0.5f * (x + y) * 1.2f - x);
            }
            hissLow += (random() - hissLow) * 0.5f;
            slowTurn += slowStep; if (slowTurn >= 1.0f) slowTurn -= 1.0f;
            fastTurn += fastStep; if (fastTurn >= 1.0f) fastTurn -= 1.0f;
            if (kind == 0) { l[i] += x; r[i] += x; continue; }
            x += hiss * hissLow * (0.2f + any);
            float w[3];
            for (int line = 0; line < 3; ++line)
            {
                lines[line].write (x);
                if ((i & 7) == 0) { target[line] = (0.0015f + 0.009f * delayAt (line, slowTurn, fastTurn)) * rate; if (at[line] <= 0.0f) at[line] = target[line]; glide[line] = (target[line] - at[line]) / 8.0f; }
                at[line] += glide[line];
                w[line] = lines[line].smoothAt (at[line]);
            }
            const auto wet = kind == 2 ? 0.5f : 0.72f, dry = kind == 2 ? 0.6f : 0.0f;
            l[i] += dry * x + wet * (w[0] + 0.6f * w[1] - (kind == 3 ? 0.5f : 0.0f) * w[2]);
            r[i] += dry * x + wet * (w[2] + 0.6f * w[1] - (kind == 3 ? 0.5f : 0.0f) * w[0]);
        }
    }

private:
    /** From 0 to 1: two sines on top of each other, as the originals had. */
    float delayAt (int line, float slowly, float quickly) const
    {
        const auto third = (float) line / 3.0f, much = depth->get() * (ensemble->choiceIndex() == 3 ? 1.3f : ensemble->choiceIndex() == 2 ? 0.55f : 1.0f);
        return juce::jlimit (0.0f, 1.0f, 0.5f + 0.42f * much * std::sin (twoPi * (slowly + third)) + 0.10f * much * std::sin (twoPi * (quickly + third)));
    }

    struct Form { float smooth = 0, base = 0, b = 0, l = 0, gain = 0; bool quiet = true; };
    Param *registers[numRegisters], *split, *attack, *release, *swell, *pluck, *pluckTime, *tone, *sweep, *resonance, *ensemble, *slow, *fast, *depth, *phaser, *phaserSpeed, *detune, *vibrato, *noise, *bendRange;
    std::array<float, 128> level {}, plucked {};
    std::array<double, 24> phase {};
    std::array<Form, numRegisters> form;
    tools::Line lines[3];
    float at[3] {}, target[3] {}, glide[3] {}, pass[6] {};
    float whole = 0, low = 0, band = 0, slowTurn = 0, fastTurn = 0, phaserTurn = 0, vibratoTurn = 0, again = 0, hissLow = 0;
    int numDown = 0;
};
} // namespace

std::unique_ptr<Module> createStringMachine() { return std::make_unique<StringMachine>(); }

const std::vector<LaterSound>& stringMachineSounds()
{
    enum { off, full, light, deep };
    static const std::vector<LaterSound> sounds {
        { "String Machine", "Ensembles", {} },
        { "Violins Only", "Ensembles", { { "viola", 0 }, { "violin", 1 }, { "volume", 2 } } },
        { "Dark Violas", "Ensembles", { { "viola", 1 }, { "violin", 0 }, { "tone", 0.38f }, { "volume", 3 } } },
        { "Full Orchestra", "Ensembles", { { "contrabass", 0.6f }, { "cello", 0.8f }, { "horn", 0.3f }, { "viola", 0.8f }, { "violin", 0.8f }, { "volume", -2 } } },
        { "Space Strings", "Ensembles", { { "phaser", 0.8f }, { "phaserSpeed", 0.12f }, { "attack", 700 }, { "release", 2500 } } },
        { "Midnight Disco", "Ensembles", { { "viola", 0.4f }, { "violin", 1 }, { "attack", 12 }, { "release", 160 }, { "tone", 0.8f } } },
        { "French Summer", "Ensembles", { { "phaser", 0.6f }, { "phaserSpeed", 0.35f }, { "viola", 1 }, { "violin", 0.35f }, { "attack", 250 }, { "release", 1100 }, { "tone", 0.5f } } },
        { "Frozen Lake", "Ensembles", { { "attack", 2200 }, { "release", 5000 }, { "tone", 0.45f }, { "ensemble", deep }, { "slow", 0.2f }, { "depth", 0.8f }, { "violin", 0.9f } } },
        { "Light Chorus Strings", "Ensembles", { { "ensemble", light }, { "detune", 7 }, { "violin", 0.4f }, { "volume", -2 } } },
        { "Two Machines", "Ensembles", { { "detune", 14 }, { "attack", 160 }, { "release", 900 }, { "violin", 0.8f } } },
        { "Tone That Opens", "Ensembles", { { "swell", 1 }, { "sweep", 60 }, { "tone", 0.85f }, { "attack", 1300 }, { "release", 1200 }, { "volume", 1 } } },
        { "Old and Noisy", "Ensembles", { { "noise", 0.8f }, { "ensemble", deep }, { "fast", 7.5f }, { "depth", 0.9f }, { "tone", 0.48f }, { "volume", 2 } } },
        { "Synth Brass Section", "Brass", { { "viola", 0 }, { "violin", 0 }, { "horn", 0.7f }, { "trumpet", 1 }, { "attack", 45 }, { "release", 160 }, { "volume", 2 } } },
        { "Soft Horns", "Brass", { { "viola", 0 }, { "violin", 0 }, { "horn", 1 }, { "ensemble", light }, { "attack", 120 }, { "tone", 0.5f }, { "volume", 4 } } },
        { "Trumpets over Violas", "Brass", { { "viola", 0.7f }, { "violin", 0 }, { "trumpet", 0.7f }, { "attack", 60 }, { "volume", 1 } } },
        { "Resonant Fanfare", "Brass", { { "viola", 0 }, { "violin", 0 }, { "trumpet", 1 }, { "horn", 0.5f }, { "resonance", 0.7f }, { "swell", 1 }, { "sweep", 50 }, { "tone", 0.65f }, { "attack", 140 }, { "volume", 2 } } },
        { "Contrabass and Cello", "Basses", { { "contrabass", 1 }, { "cello", 0.7f }, { "viola", 0 }, { "violin", 0 }, { "split", 2 }, { "attack", 30 }, { "volume", 2 } } },
        { "Bass Pedal", "Basses", { { "contrabass", 1 }, { "cello", 0 }, { "viola", 0 }, { "violin", 0 }, { "split", 2 }, { "ensemble", off }, { "attack", 8 }, { "release", 700 }, { "tone", 0.4f }, { "volume", 6 } } },
        { "Bass Left, Strings Right", "Basses", { { "contrabass", 1 }, { "cello", 0.6f }, { "violin", 0.6f }, { "viola", 0.35f }, { "split", 0 }, { "attack", 70 } } },
        { "Plucked Machine", "Plucks", { { "pluck", 1 }, { "pluckTime", 220 }, { "attack", 2 }, { "release", 220 }, { "volume", 2 } } },
        { "Pizzicato Disco", "Plucks", { { "pluck", 1 }, { "pluckTime", 90 }, { "attack", 2 }, { "release", 90 }, { "viola", 0.3f }, { "violin", 1 }, { "volume", 4 } } },
        { "Harpsichord on Strings", "Plucks", { { "pluck", 0.75f }, { "pluckTime", 500 }, { "attack", 2 }, { "release", 350 }, { "trumpet", 0.5f }, { "ensemble", light }, { "tone", 0.9f } } },
        { "Struck, Then Held", "Plucks", { { "pluck", 0.55f }, { "pluckTime", 700 }, { "attack", 3 }, { "release", 900 }, { "phaser", 0.5f } } },
        { "Dry Organ", "Organs", { { "ensemble", off }, { "horn", 0.8f }, { "viola", 0.5f }, { "violin", 0.5f }, { "attack", 4 }, { "release", 40 }, { "tone", 0.5f } } },
        { "Phased Organ", "Organs", { { "ensemble", off }, { "phaser", 1 }, { "phaserSpeed", 0.6f }, { "attack", 4 }, { "release", 80 }, { "horn", 0.6f }, { "volume", 1 } } },
        { "Quick Vibrato Organ", "Organs", { { "slow", 3 }, { "fast", 7 }, { "depth", 0.35f }, { "horn", 0.7f }, { "attack", 5 }, { "release", 70 }, { "tone", 0.55f } } },
        { "Choir of Wires", "Voices", { { "horn", 0.9f }, { "violin", 0.25f }, { "viola", 0.3f }, { "resonance", 0.5f }, { "tone", 0.42f }, { "attack", 400 }, { "release", 1300 }, { "vibrato", 0.12f }, { "volume", 2 } } },
        { "Distant Voices", "Voices", { { "horn", 1 }, { "viola", 0 }, { "violin", 0.12f }, { "attack", 1000 }, { "release", 3200 }, { "tone", 0.34f }, { "phaser", 0.35f }, { "ensemble", deep }, { "volume", 5 } } },
        { "Seasick", "Effects", { { "slow", 0.35f }, { "depth", 1 }, { "ensemble", deep }, { "vibrato", 0.4f }, { "detune", 20 } } },
        { "Machine Room", "Effects", { { "fast", 12 }, { "depth", 1 }, { "resonance", 0.85f }, { "tone", 0.3f }, { "contrabass", 0.8f }, { "split", 2 }, { "noise", 0.7f }, { "volume", 1 } } },
        { "Winding Down", "Effects", { { "swell", 1 }, { "sweep", -70 }, { "tone", 0.9f }, { "attack", 2500 }, { "release", 4000 }, { "phaser", 0.7f }, { "resonance", 0.4f } } },
    };
    return sounds;
}

} // namespace ek
