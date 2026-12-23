#include "Later.h"
#include "PolyModule.h"
#include "../effects/EffectTools.h"

namespace ek
{
namespace
{
using tools::twoPi;

constexpr int steps = 8;
enum Envelope { pitch1, wave1, loud1, pitch2, wave2, loud2, numEnvelopes };

/** The names of the settings of the six envelopes, which have eight steps each. Kept for good, as settings point to them. */
struct EnvelopeIds
{
    std::string rate[numEnvelopes][steps], level[numEnvelopes][steps], sustain[numEnvelopes], end[numEnvelopes];
    EnvelopeIds()
    {
        static const char* const names[] { "p1", "w1", "a1", "p2", "w2", "a2" };
        for (int e = 0; e < numEnvelopes; ++e)
        {
            for (int s = 0; s < steps; ++s) { rate[e][s] = std::string (names[e]) + "r" + std::to_string (s + 1); level[e][s] = std::string (names[e]) + "l" + std::to_string (s + 1); }
            sustain[e] = std::string (names[e]) + "sustain"; end[e] = std::string (names[e]) + "end";
        }
    }
};
const EnvelopeIds& ids() { static const EnvelopeIds all; return all; }

juce::StringArray waveNames() { return { "Saw", "Square", "Pulse", "Double sine", "Saw and pulse", "Resonance, saw", "Resonance, triangle", "Resonance, trapezoid" }; }

/** Seconds that a rate takes from bottom to top. */
float secondsFor (float rate) { return 0.003f * std::exp2 ((99.0f - rate) / 6.6f); }
/** Semitones for a level of the pitch envelope: in sixteenths at first, in whole ones above 63. */
float semitonesFor (float level) { return level < 64.0f ? level / 16.0f : level - 60.0f; }

/** Phase distortion, in the style of the Casio CZ: a cosine that is read at an uneven speed. How uneven is what other
    synths have a filter for, and has an envelope of eight steps, as the pitch and the loudness do. Two lines of these. */
class Phase final : public PolyModule
{
public:
    enum Lines { one, two, oneAndOne, oneAndTwo };
    enum Modulation { none, ringing, noisy };
    Phase() : PolyModule ({ "phase", "Phase Distortion", "Cosines read at an uneven speed, moved by envelopes of eight steps", 0xff62d2c3, true, "Phase" })
    {
        lines = &add (Param::choice ("lines", "Lines", { "1", "2", "1 + 1'", "1 + 2'" }, oneAndOne));
        octave = &add (Param::choice ("octave", "Octave", { "-1", "0", "+1" }, 1));
        detune = &add (Param::linear ("detune", "Second line", -48.0f, 48.0f, 0.0f, "st"));
        fine = &add (Param::linear ("fine", "Second line, fine", -100.0f, 100.0f, 7.0f, "ct"));
        modulation = &add (Param::choice ("modulation", "Second line does", { "Adds", "Rings with the first", "Shakes with noise" }, none));
        for (int l = 0; l < 2; ++l)
        {
            const juce::String n (l + 1), in = "Line " + n + " ";
            waves[l][0] = &add (Param::choice ("wave" + n + "a", in + "wave", waveNames(), 0));
            auto more = waveNames(); more.insert (0, "The same");
            waves[l][1] = &add (Param::choice ("wave" + n + "b", in + "every other turn", more, 0));
            waveFollow[l] = &add (Param::linear ("waveFollow" + n, in + "wave follows keys", 0.0f, 9.0f, 0.0f, ""));
            loudFollow[l] = &add (Param::linear ("loudFollow" + n, in + "loudness follows keys", 0.0f, 9.0f, 0.0f, ""));
        }
        static const char* const what[] { "Pitch 1", "Wave 1", "Loudness 1", "Pitch 2", "Wave 2", "Loudness 2" };
        juce::StringArray places { "None" }, ends; for (int s = 0; s < steps; ++s) { places.add (juce::String (s + 1)); ends.add (juce::String (s + 1)); }
        for (int e = 0; e < numEnvelopes; ++e)
        {
            const auto flat = e % 3 == 0;
            for (int s = 0; s < steps; ++s)
            {
                const auto n = " " + juce::String (s + 1);
                rates[e][s] = &add (Param::linear (ids().rate[e][s], juce::String (what[e]) + " rate" + n, 0, 99, s == 0 ? 95.0f : 50.0f, ""));
                levels[e][s] = &add (Param::linear (ids().level[e][s], juce::String (what[e]) + " level" + n, 0, 99, ! flat && s == 0 ? 99.0f : 0.0f, ""));
            }
            sustains[e] = &add (Param::choice (ids().sustain[e], juce::String (what[e]) + " holds at", places, 1));
            ends_[e] = &add (Param::choice (ids().end[e], juce::String (what[e]) + " ends at", ends, 1));
        }
        vibratoWave = &add (Param::choice ("vibratoWave", "Vibrato wave", { "Triangle", "Saw up", "Saw down", "Square" }, 0));
        vibratoDelay = &add (Param::linear ("vibratoDelay", "Vibrato delay", 0, 99, 0, ""));
        vibratoRate = &add (Param::linear ("vibratoRate", "Vibrato rate", 0, 99, 55, ""));
        vibratoDepth = &add (Param::linear ("vibratoDepth", "Vibrato depth", 0, 99, 0, ""));
        touchLoud = &add (Param::percent ("touchLoud", "Touch to loudness", 0.5f));
        touchWave = &add (Param::percent ("touchWave", "Touch to wave", 0.2f));
        wheelTo = &add (Param::choice ("wheelTo", "Wheel and pressure", { "Vibrato", "Wave", "Both" }, 0));
        playing = &add (Param::choice ("playing", "Keys", { "Many", "One" }, 0));
        glide = &add (Param::linear ("glide", "Glide", 0.0f, 2000.0f, 0.0f, "ms"));
        bendRange = &add (Param::linear ("bendRange", "Bend", 0.0f, 12.0f, 2.0f, "st"));
        clean = &add (Param::toggle ("clean", "Clean", true));
        chorus = &add (Param::percent ("chorus", "Chorus", 0.0f));
        spread = &add (Param::percent ("spread", "Spread", 0.3f));
        volume = &add (Param::linear ("volume", "Volume", -24.0f, 12.0f, 0.0f, "dB", 1));
    }

    std::vector<Page> panel() override
    {
        const auto envelope = [this] (int e, const juce::String& title)
        {
            Section s { title, 1.0f, {} };
            s.columns.assign (steps + 2, 60.0f); s.columns[0] = 170.0f; s.columns[steps + 1] = 84.0f;
            Graph picture;
            std::vector<Cell> r, l;
            for (int i = 0; i < steps; ++i) { r.push_back ({ { { rates[e][i]->spec.id, "Rate " + juce::String (i + 1) } } }); l.push_back ({ { { levels[e][i]->spec.id, "Level " + juce::String (i + 1) } } }); }
            r.push_back ({ { { sustains[e]->spec.id, "Holds" } } });
            l.push_back ({ { { ends_[e]->spec.id, "Ends" } } });
            picture.type = Graph::Type::picture;
            for (int i = 0; i < steps; ++i) { picture.watched.add (rates[e][i]->spec.id); picture.watched.add (levels[e][i]->spec.id); }
            picture.watched.add (sustains[e]->spec.id); picture.watched.add (ends_[e]->spec.id);
            picture.picture = [this, e] (juce::Graphics& to, juce::Rectangle<float> area) { draw (e, to, area.reduced (8.0f, 5.0f)); };
            r.insert (r.begin(), Cell { {}, title, picture });
            l.insert (l.begin(), Cell {});
            s.title = {};
            s.grid = { r, l };
            return s;
        };
        // One turn of what each line gives with the wave fully bent, and half of it
        Graph g;
        g.type = Graph::Type::picture;
        g.watched = { "wave1a", "wave1b", "wave2a", "wave2b", "lines", "modulation", "detune" };
        g.picture = [this] (juce::Graphics& to, juce::Rectangle<float> r)
        {
            r = r.reduced (10.0f, 6.0f);
            for (int l = 0; l < 2; ++l)
            {
                const auto half = l == 0 ? r.withWidth (r.getWidth() * 0.48f) : r.withTrimmedLeft (r.getWidth() * 0.52f);
                const auto from = l == 0 ? (lines->choiceIndex() == two ? 1 : 0) : (lines->choiceIndex() == oneAndTwo ? 1 : 0);
                if (l == 1 && lines->choiceIndex() < oneAndOne) break;
                for (const auto d : { 0.5f, 1.0f })
                {
                    juce::Path p;
                    for (int i = 0; i <= 240; ++i)
                    {
                        const auto t = (float) i / 120.0f;
                        const auto turn = i >= 120 ? 1 : 0;
                        const juce::Point<float> at { half.getX() + half.getWidth() * t * 0.5f, half.getCentreY() - half.getHeight() * 0.45f * shape (waveOf (from, turn), t - std::floor (t), d, 0.004f) };
                        if (i == 0) p.startNewSubPath (at); else p.lineTo (at);
                    }
                    to.setColour (juce::Colour (info.accent).withAlpha (d < 1.0f ? 0.35f : 1.0f));
                    to.strokePath (p, juce::PathStrokeType (2.0f));
                }
            }
        };
        return { { "Phase", {
                     { { "Lines", 1.4f, { { { "lines", "" }, { "octave", "Octave" }, { "detune", "Second" }, { "fine", "Fine" } }, { { "modulation", "" }, { "clean", "Clean" } } } },
                       { "Waves", 1.6f, { { { "wave1a", "Line 1" }, { "wave1b", "Every other" } }, { { "wave2a", "Line 2" }, { "wave2b", "Every other" } } } } },
                     { { "Two turns, half bent and fully", 1.0f, {}, g } } } },
                 { "Playing", {
                     { { "Follow the keys", 1.0f, { { { "waveFollow1", "Wave 1" }, { "loudFollow1", "Loud 1" }, { "waveFollow2", "Wave 2" }, { "loudFollow2", "Loud 2" } } } },
                       { "Vibrato", 1.0f, { { { "vibratoWave", "" }, { "vibratoDelay", "Delay" }, { "vibratoRate", "Rate" }, { "vibratoDepth", "Depth" } } } } },
                     { { "Playing", 1.4f, { { { "playing", "Keys" }, { "glide", "Glide" }, { "bendRange", "Bend" }, { "wheelTo", "Wheel" }, { "touchLoud", "Touch" }, { "touchWave", "To wave" } } } },
                       { "Output", 0.8f, { { { "chorus", "Chorus" }, { "spread", "Spread" }, { "volume", "Volume" } } } } } } },
                 { "Waves", { { envelope (wave1, "Wave 1: how far it is bent") }, { envelope (wave2, "Wave 2") } } },
                 { "Loudness", { { envelope (loud1, "Loudness 1") }, { envelope (loud2, "Loudness 2") } } },
                 { "Pitch", { { envelope (pitch1, "Pitch 1") }, { envelope (pitch2, "Pitch 2") } } } };
    }

protected:
    void ready() override { for (auto& l : delays) l.prepare ((int) (0.03f * rate)); }
    void silence() override
    {
        for (auto& v : voices) v = {};
        for (auto& l : delays) l.clear();
        clock = 0; seed = 5; turn = 0.0f; numStack = 0; lastNote = -1.0f;
        for (auto& h : halves) h = {};
    }

    void press_ (int key, float velocity) override
    {
        const auto isOne = playing->choiceIndex() == 1;
        Voice* v = nullptr;
        if (isOne)
        {
            for (int i = 0; i < numStack; ++i) if (stack[(size_t) i] == key) { for (int j = i; j + 1 < numStack; ++j) stack[(size_t) j] = stack[(size_t) j + 1]; --numStack; break; }
            if (numStack == (int) stack.size()) { for (int j = 0; j + 1 < numStack; ++j) stack[(size_t) j] = stack[(size_t) j + 1]; --numStack; }
            const auto joins = numStack > 0;
            stack[(size_t) numStack++] = key;
            v = &voices[0];
            for (auto& x : voices) if (&x != v) x.held = false;
            if (joins && v->sounds && v->held) { v->key = key; return; }
        }
        else
        {
            for (auto& x : voices) if (x.sounds && x.key == key) { v = &x; break; }
            if (v == nullptr) for (auto& x : voices) if (! x.sounds) { v = &x; break; }
            if (v == nullptr) { v = &voices[0]; for (auto& x : voices) if (x.held != v->held ? ! x.held : x.since < v->since) v = &x; }
        }
        const auto wasThere = v->sounds;
        const auto at = v->env;
        const auto before = v->note;
        const auto phaseWas = v->phase;
        *v = {};
        v->key = key; v->velocity = velocity; v->since = ++clock;
        v->sounds = v->held = true;
        v->note = glide->natural() > 1.0f ? (isOne && wasThere ? before : lastNote >= 0.0f ? lastNote : (float) key) : (float) key;
        lastNote = (float) key;
        if (wasThere) { v->phase = phaseWas; for (size_t e = 0; e < numEnvelopes; ++e) if (e % 3 == 2) v->env[e].level = at[e].level; } // from where it is, so that it doesn't click
    }
    void letGo (int key) override
    {
        if (playing->choiceIndex() == 1)
        {
            for (int i = 0; i < numStack; ++i) if (stack[(size_t) i] == key) { for (int j = i; j + 1 < numStack; ++j) stack[(size_t) j] = stack[(size_t) j + 1]; --numStack; break; }
            if (numStack > 0) { voices[0].key = stack[(size_t) numStack - 1]; lastNote = (float) voices[0].key; return; }
            voices[0].held = false;
            return;
        }
        for (auto& v : voices) if (v.key == key) v.held = false;
    }

    void render (float* l, float* r, int n) override
    {
        const auto seconds = (float) n / rate;
        const auto how = lines->choiceIndex(), does = modulation->choiceIndex();
        const auto hasTwo = how >= oneAndOne;
        const int from[2] { how == two ? 1 : 0, how == oneAndTwo ? 1 : 0 };
        const auto to = wheelTo->choiceIndex();
        const auto hand = juce::jlimit (0.0f, 1.0f, wheel + press);
        const auto second = std::round (detune->natural()) + 0.01f * fine->natural();
        const auto over = clean->isOn() ? 2 : 1;
        const auto glides = glide->natural() > 1.0f ? 1.0f - std::exp (-seconds * 3000.0f / glide->natural()) : 1.0f;
        for (auto& v : voices)
        {
            if (! v.sounds) continue;
            // The envelopes, once for each piece of the sound
            for (int e = 0; e < numEnvelopes; ++e) run (v.env[(size_t) e], e, v.held, seconds);
            v.note += ((float) v.key - v.note) * glides;
            v.age += seconds;
            v.vibrato += (0.08f * std::exp2 (vibratoRate->natural() / 11.0f)) * seconds; v.vibrato -= std::floor (v.vibrato);
            const auto t = v.vibrato;
            static_assert (steps == 8);
            const auto wave = vibratoWave->choiceIndex() == 0 ? 1.0f - 4.0f * std::abs (t - 0.5f) : vibratoWave->choiceIndex() == 1 ? 2.0f * t - 1.0f : vibratoWave->choiceIndex() == 2 ? 1.0f - 2.0f * t : t < 0.5f ? 1.0f : -1.0f;
            const auto wait = 0.0004f * vibratoDelay->natural() * vibratoDelay->natural();
            const auto deep = (v.age >= wait ? 0.0006f * vibratoDepth->natural() * vibratoDepth->natural() : 0.0f) + (to != 1 ? 0.6f * hand : 0.0f);
            const auto moved = deep * wave + bend * bendRange->natural() + 12.0f * (float) (octave->choiceIndex() - 1);

            float inc[2], bent[2], wasBent[2], loud[2], wasLoud[2];
            const auto apart = ((float) v.key - 48.0f) / 48.0f;
            for (int line = 0; line < 2; ++line)
            {
                const auto from_ = from[line];
                const auto e = (size_t) (3 * from_);
                const auto note = v.note + moved + semitonesFor (v.env[e].level) + (line == 1 ? second : 0.0f);
                inc[line] = juce::jmin (0.45f, hertz (note) / (rate * (float) over));
                const auto lower = std::exp2 (-0.35f * waveFollow[from_]->natural() * juce::jmax (0.0f, apart));
                bent[line] = juce::jlimit (0.0f, 1.0f, v.env[e + 1].level / 99.0f * lower * (1.0f - touchWave->get() * (1.0f - v.velocity)) + (to != 0 ? 0.5f * hand : 0.0f));
                const auto a = v.env[e + 2].level / 99.0f;
                loud[line] = a * a * std::exp2 (-0.25f * loudFollow[from_]->natural() * juce::jmax (0.0f, apart)) * std::pow (juce::jmax (0.01f, v.velocity), 1.3f * touchLoud->get());
                wasBent[line] = v.fresh ? bent[line] : v.bent[line];
                wasLoud[line] = v.fresh ? 0.0f : v.loud[line];
                v.bent[line] = bent[line]; v.loud[line] = loud[line];
            }
            v.fresh = false;
            const auto pan = 0.5f * spread->get() * luck ((int) (v.since % 16) + 3), size = hasTwo ? 0.16f : 0.21f;
            const auto left = size * std::sqrt (1.0f - pan), right = size * std::sqrt (1.0f + pan);
            for (int i = 0; i < n * over; ++i)
            {
                const auto f = (float) i / (float) (n * over);
                float y[2] {};
                for (int line = 0; line < (hasTwo ? 2 : 1); ++line)
                {
                    auto by = inc[line];
                    if (line == 1 && does == noisy) { if ((v.count++ & 7) == 0) v.shaken += (random() - v.shaken) * 0.6f; by *= std::exp2 (2.2f * v.shaken); }
                    auto& p = v.phase[(size_t) line];
                    p += by;
                    if (p >= 1.0f) { p -= 1.0f; v.turns[line] ^= 1; }
                    y[line] = shape (waveOf (from[line], v.turns[line]), p, wasBent[line] + f * (bent[line] - wasBent[line]), by);
                }
                const auto a = wasLoud[0] + f * (loud[0] - wasLoud[0]), b = wasLoud[1] + f * (loud[1] - wasLoud[1]);
                const auto out = ! hasTwo ? a * y[0] : does == ringing ? 1.4f * a * y[0] * (0.25f + y[1] * std::sqrt (b)) : a * y[0] + b * y[1];
                mix[0][i] += out * left; mix[1][i] += out * right;
            }
            if (v.env[loud1].done && v.env[loud2].done && loud[0] < 1.0e-5f && (! hasTwo || loud[1] < 1.0e-5f)) v.sounds = false;
        }

        turn += 0.55f * seconds; turn -= std::floor (turn);
        const auto rich = chorus->get();
        const auto swing = std::sin (twoPi * turn);
        for (int i = 0; i < n; ++i)
        {
            float out[2];
            for (size_t ch = 0; ch < 2; ++ch)
            {
                auto& m = mix[ch];
                // Two for one: a short filter, so that what is above hearing doesn't fold back
                if (over == 2) { auto& h = halves[ch]; const auto a = h.tick (m[(size_t) (2 * i)]), b = h.tick (m[(size_t) (2 * i + 1)]); juce::ignoreUnused (a); out[ch] = b; }
                else out[ch] = m[(size_t) i];
            }
            if (rich > 0.0f)
            {
                delays[0].write (out[0]); delays[1].write (out[1]);
                const auto w = lastSwing + (swing - lastSwing) * (float) i / (float) n;
                const auto a = delays[0].smoothAt ((0.0085f + 0.0032f * w) * rate), b = delays[1].smoothAt ((0.0085f - 0.0032f * w) * rate);
                const auto g = 1.0f - 0.3f * rich;
                out[0] = g * (out[0] + rich * a); out[1] = g * (out[1] + rich * b);
            }
            l[i] += out[0]; r[i] += out[1];
        }
        lastSwing = swing;
        for (auto& m : mix) m.fill (0.0f);
    }

private:
    struct Run { int step = 0; float level = 0; bool let = false, done = false; };
    struct Voice
    {
        int key = -1;
        bool sounds = false, held = false, fresh = true;
        float velocity = 0, note = 60, age = 0, vibrato = 0.25f, shaken = 0;
        juce::int64 since = 0;
        std::array<Run, numEnvelopes> env {};
        std::array<float, 2> phase {};
        int turns[2] {}, count = 0;
        float bent[2] {}, loud[2] {};
    };
    /** A half-band filter's last two stages: a fourth-order low-pass at 0.2 of twice the rate. */
    struct Half
    {
        float a1 = 0, a2 = 0, b1 = 0, b2 = 0;
        float tick (float x)
        {
            const auto one = [] (float in, float& z1, float& z2, float q)
            {
                constexpr auto g = 0.7265425f; // tan (pi * 0.2)
                const auto hp = (in - (q + g) * z1 - z2) / (1.0f + g * (g + q)), bp = g * hp + z1, lp = g * bp + z2;
                z1 = g * hp + bp; z2 = g * bp + lp;
                return lp;
            };
            return one (one (x, a1, a2, 1.8478f), b1, b2, 0.7654f);
        }
    };

    int waveOf (int line, int turn) const
    {
        const auto a = waves[line][0]->choiceIndex(), b = waves[line][1]->choiceIndex();
        return turn == 0 || b == 0 ? a : b - 1;
    }

    /** One turn of a wave, for a phase from 0 to 1, bent by `d`. No corner is sharper than two samples. */
    static float shape (int wave, float p, float d, float step)
    {
        const auto cosine = [] (float t) { return std::cos (twoPi * t); };
        const auto least = juce::jmin (0.4f, 2.0f * step);
        switch (wave)
        {
            case 0: // reaches half way early, and takes its time for the rest
            {
                const auto k = juce::jmax (least, 0.5f - 0.49f * d);
                return -cosine (p < k ? 0.5f * p / k : 0.5f + 0.5f * (p - k) / (1.0f - k));
            }
            case 1: // both halves early, and waits after each
            {
                const auto k = juce::jmax (least, 0.5f * (1.0f - 0.97f * d));
                return -cosine (p < 0.5f ? 0.5f * juce::jmin (1.0f, p / k) : 0.5f + 0.5f * juce::jmin (1.0f, (p - 0.5f) / k));
            }
            case 2: // all of it early, then waits
            {
                const auto k = juce::jmax (2.0f * least, 1.0f - 0.94f * d);
                return -cosine (juce::jmin (1.0f, p / k)) + 0.6f * d * (1.0f - k);
            }
            case 3: // two turns in one, the second quicker
            {
                const auto k = 0.5f, goal = p < k ? p / k : 1.0f + (p - k) / (1.0f - k);
                return -cosine (p + d * (goal - p));
            }
            case 4:
            {
                const auto k = juce::jmax (least, 0.5f - 0.49f * d), w = juce::jmax (2.0f * least, 1.0f - 0.5f * d);
                const auto q = juce::jmin (1.0f, p / w);
                return -cosine (q < k ? 0.5f * q / k : 0.5f + 0.5f * (q - k) / (1.0f - k));
            }
            default: // a cosine many times as high, that starts over with each turn, under a window that hides it
            {
                const auto times = juce::jmin (1.0f + 15.0f * d, 0.4f / juce::jmax (1.0e-5f, step));
                const auto window = wave == 5 ? 1.0f - p : wave == 6 ? 1.0f - std::abs (2.0f * p - 1.0f) : juce::jmin (1.0f, 2.0f - 2.0f * p);
                const auto soft = juce::jmin (1.0f, p / least); // the window's own step
                return 1.15f * (soft * window * (1.0f - cosine (juce::jmax (1.0f, times) * p)) - (wave == 7 ? 0.75f : 0.5f));
            }
        }
    }

    void run (Run& e, int which, bool held, float seconds)
    {
        const auto last = ends_[which]->choiceIndex(), stay = sustains[which]->choiceIndex() - 1;
        if (! held && ! e.let)
        {
            e.let = true;
            if (stay >= 0 && e.step <= stay) { e.step = stay + 1; e.done = false; }
        }
        if (stay >= last && ! held && e.step > last) { e.level = juce::jmax (0.0f, e.level - 99.0f * seconds / 0.02f); if (e.level <= 0.0f) e.done = true; return; } // held at its end: nothing left to say how it goes
        for (int guard = 0; guard < steps && seconds > 0.0f && ! e.done; ++guard)
        {
            if (e.step > last) { e.done = true; break; }
            const auto goal = e.step == last && which % 3 == 2 && stay != last ? 0.0f : levels[which][e.step]->natural();
            const auto speed = 99.0f / secondsFor (rates[which][e.step]->natural());
            const auto need = std::abs (goal - e.level) / speed;
            if (need > seconds) { e.level += (goal > e.level ? 1.0f : -1.0f) * speed * seconds; break; }
            e.level = goal;
            seconds -= need;
            if (e.step == stay && held) break;
            ++e.step;
        }
    }

    void draw (int e, juce::Graphics& to, juce::Rectangle<float> r) const
    {
        const auto last = ends_[e]->choiceIndex(), stay = sustains[e]->choiceIndex() - 1;
        auto total = 0.0f, level = 0.0f;
        const auto long_ = [&] (int s, float from) { return std::pow (std::abs (levelAt (e, s, last, stay) - from) / 99.0f * secondsFor (rates[e][s]->natural()) + 0.004f, 0.35f); }; // not in proportion, or the quick ones couldn't be seen
        for (int s = 0; s <= last; ++s) { total += long_ (s, level) + (s == stay ? 0.3f : 0.0f); level = levelAt (e, s, last, stay); }
        juce::Path p;
        auto x = r.getX();
        level = 0.0f;
        p.startNewSubPath (x, r.getBottom());
        for (int s = 0; s <= last; ++s)
        {
            x += r.getWidth() * long_ (s, level) / total;
            level = levelAt (e, s, last, stay);
            const auto y = r.getBottom() - r.getHeight() * level / 99.0f;
            p.lineTo (x, y);
            if (s == stay)
            {
                const auto w = r.getWidth() * 0.3f / total;
                to.setColour (juce::Colours::white.withAlpha (0.08f));
                to.fillRect (x, r.getY(), w, r.getHeight());
                x += w; p.lineTo (x, y);
            }
        }
        to.setColour (juce::Colour (info.accent));
        to.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved));
    }
    float levelAt (int e, int s, int last, int stay) const { return s == last && e % 3 == 2 && stay != last ? 0.0f : levels[e][s]->natural(); }

    Param *lines, *octave, *detune, *fine, *modulation, *waves[2][2], *waveFollow[2], *loudFollow[2];
    Param *rates[numEnvelopes][steps], *levels[numEnvelopes][steps], *sustains[numEnvelopes], *ends_[numEnvelopes];
    Param *vibratoWave, *vibratoDelay, *vibratoRate, *vibratoDepth, *touchLoud, *touchWave, *wheelTo, *playing, *glide, *bendRange, *clean, *chorus, *spread;
    std::array<Voice, 16> voices;
    std::array<int, 32> stack {};
    int numStack = 0;
    float lastNote = -1.0f, turn = 0, lastSwing = 0;
    juce::int64 clock = 0;
    std::array<std::array<float, 2 * chunk>, 2> mix {};
    std::array<Half, 2> halves;
    tools::Line delays[2];
};

/** Envelopes in words, "wave 95,99 60,40* 45,0; loud ...": each step's rate and level, with a star at the one that
    is held. What is said of the first line goes for the second too, unless "2" follows its name. */
void envelopes (Module::Settings& s, const char* words)
{
    for (auto part : juce::StringArray::fromTokens (words, ";", {}))
    {
        part = part.trim();
        const auto name = part.upToFirstOccurrenceOf (" ", false, false);
        const auto kind = name.startsWith ("pitch") ? 0 : name.startsWith ("wave") ? 1 : 2;
        const auto isSecond = name.endsWithChar ('2');
        const auto all = juce::StringArray::fromTokens (part.fromFirstOccurrenceOf (" ", false, false), " ", {});
        for (int line = isSecond ? 1 : 0; line < 2; ++line)
        {
            if (line == 1 && ! isSecond && juce::String (words).contains (name + "2 ")) continue; // it has its own
            const auto e = 3 * line + kind;
            auto hold = 0;
            for (int i = 0; i < juce::jmin (steps, all.size()); ++i)
            {
                s.push_back ({ ids().rate[e][i].c_str(), all[i].upToFirstOccurrenceOf (",", false, false).getFloatValue() });
                s.push_back ({ ids().level[e][i].c_str(), all[i].fromFirstOccurrenceOf (",", false, false).getFloatValue() });
                if (all[i].endsWithChar ('*')) hold = i + 1;
            }
            s.push_back ({ ids().sustain[e].c_str(), (float) hold });
            s.push_back ({ ids().end[e].c_str(), (float) (juce::jmin (steps, all.size()) - 1) });
        }
    }
}
} // namespace

std::unique_ptr<Module> createPhase() { return std::make_unique<Phase>(); }

/** What the 128 bytes of a CZ sound are, as Casio's owners worked them out long ago (casio-cz-sysex-editor's description). */
Module::Settings phaseSettingsFromCz (const juce::uint8* b)
{
    Module::Settings s;
    const auto pflag = b[0];
    s.push_back ({ "lines", (float) (pflag & 3) });
    s.push_back ({ "octave", (pflag >> 2 & 3) == 1 ? 2.0f : (pflag >> 2 & 3) == 2 ? 0.0f : 1.0f });
    const auto sign = (b[1] & 1) != 0 ? -1.0f : 1.0f;
    s.push_back ({ "detune", sign * (float) juce::jmin (47, (int) b[3]) });
    const auto finely = (b[2] & 15) + 15 * (b[2] >> 4 & 3); // 0 to 60
    s.push_back ({ "fine", sign * (float) juce::jmin (60, finely) * 100.0f / 60.0f });
    s.push_back ({ "vibratoWave", b[4] == 0x04 ? 1.0f : b[4] == 0x20 ? 2.0f : b[4] == 0x02 ? 3.0f : 0.0f });
    s.push_back ({ "vibratoDelay", (float) juce::jmin (99, (int) b[5]) });
    s.push_back ({ "vibratoRate", (float) juce::jmin (99, (int) b[8]) });
    s.push_back ({ "vibratoDepth", (float) juce::jmin (99, (int) b[11]) });
    static const char* const first[] { "wave1a", "wave2a" }; static const char* const other[] { "wave1b", "wave2b" };
    static const char* const waveKeys[] { "waveFollow1", "waveFollow2" }; static const char* const loudKeys[] { "loudFollow1", "loudFollow2" };
    for (int l = 0; l < 2; ++l)
    {
        const auto* p = b + (l == 0 ? 14 : 71);
        const auto more = (p[0] & 1) << 1 | p[1] >> 7; // which of the three resonances
        const auto turn = [more] (int v) { return v == 0 ? 0 : v == 1 ? 1 : v == 2 ? 2 : v == 4 ? 3 : v == 5 ? 4 : v == 6 ? 4 + juce::jlimit (1, 3, more) : 0; };
        s.push_back ({ first[l], (float) turn (p[0] >> 5) });
        s.push_back ({ other[l], (p[0] & 2) != 0 ? 1.0f + (float) turn (p[0] >> 2 & 7) : 0.0f });
        if (l == 0) { const auto m = p[1] >> 3 & 7; s.push_back ({ "modulation", m == 4 ? 1.0f : m == 3 ? 2.0f : 0.0f }); }
        s.push_back ({ loudKeys[l], (float) juce::jmin (9, (int) p[2]) });
        s.push_back ({ waveKeys[l], (float) juce::jmin (9, (int) p[4]) });
        const auto* q = p + 6;
        for (int kind = 2; kind >= 0; --kind, q += 17) // loudness, wave, pitch
        {
            const auto e = 3 * l + kind;
            auto hold = 0;
            s.push_back ({ ids().end[e].c_str(), (float) (q[0] & 7) });
            for (int i = 0; i < steps; ++i)
            {
                const auto r = (int) (q[1 + 2 * i] & 0x7f), v = (int) (q[2 + 2 * i] & 0x7f);
                const auto speed = kind == 2 ? (r == 0 ? 0 : 99 * r / 119 + 1) : kind == 1 ? (r <= 8 ? 0 : 99 * (r - 8) / 119 + 1) : r == 0 ? 0 : 99 * r / 127 + 1;
                const auto level = kind == 0 ? (v < 0x40 ? v : v - 4) : v == 0 ? 0 : 99 * v / 127 + 1;
                s.push_back ({ ids().rate[e][i].c_str(), (float) juce::jmin (99, speed) });
                s.push_back ({ ids().level[e][i].c_str(), (float) juce::jlimit (0, 99, level) });
                if ((q[2 + 2 * i] & 0x80) != 0 && hold == 0) hold = i + 1;
            }
            s.push_back ({ ids().sustain[e].c_str(), (float) hold });
        }
    }
    s.push_back ({ "touchLoud", 0.35f });
    s.push_back ({ "touchWave", 0.0f });
    return s;
}

const std::vector<LaterSound>& phaseSounds()
{
    enum { l1, l2, l11, l12 };
    enum { saw, sqr, pul, dbl, sap, rsa, rtr, rtz };
    enum { ring = 1, noise = 2 };
    struct Draft { const char *name, *category; Module::Settings s; const char* e; };
    static const std::vector<LaterSound> sounds = []
    {
        const std::vector<Draft> drafts {
            { "Phase Distortion", "Keys", { { "wave1b", 0 }, { "chorus", 0.3f } }, "wave 99,90 45,35* 40,0; loud 99,99 40,70* 55,0" },
            // Basses
            { "Rubber Bass", "Basses", { { "wave1a", rsa }, { "octave", 0 }, { "fine", 4 } }, "wave 99,60 58,8* 50,0; loud 99,99 45,75* 70,0" },
            { "Synth Bass One", "Basses", { { "octave", 0 }, { "fine", 9 } }, "wave 99,80 60,25* 50,0; loud 99,99 50,80* 72,0" },
            { "Square Bass", "Basses", { { "wave1a", sqr }, { "octave", 0 }, { "fine", 5 } }, "wave 99,75 55,20* 50,0; loud 99,99 45,80* 72,0" },
            { "Picked Bass", "Basses", { { "wave1a", sap }, { "octave", 0 }, { "lines", l1 }, { "touchWave", 0.5f } }, "wave 99,95 70,30 40,10* 50,0; loud 99,99 38,55* 70,0" },
            { "Resonant Bass", "Basses", { { "wave1a", rtz }, { "octave", 0 }, { "lines", l1 } }, "wave 99,45 62,4* 50,0; loud 99,99 50,85* 74,0" },
            { "Fretless Wire", "Basses", { { "wave1a", dbl }, { "wave1b", 1 + saw }, { "octave", 0 }, { "glide", 60 }, { "playing", 1 }, { "vibratoDelay", 60 }, { "vibratoDepth", 12 } }, "wave 88,40 48,14* 50,0; loud 90,99 45,80* 65,0" },
            { "Sub and Click", "Basses", { { "wave1a", pul }, { "octave", 0 }, { "lines", l12 }, { "wave2a", saw }, { "detune", -12 } }, "wave 99,70 75,0* 50,0; loud 99,99 60,45* 72,0; wave2 99,0* 50,0; loud2 99,99* 70,0" },
            { "Growl Down Low", "Basses", { { "wave1a", rsa }, { "wave1b", 1 + sqr }, { "octave", 0 }, { "fine", 11 }, { "wheelTo", 1 } }, "wave 70,55 50,30* 50,0; loud 96,99* 68,0" },
            { "Slapped Phase", "Basses", { { "wave1a", sap }, { "octave", 0 }, { "touchWave", 0.8f }, { "lines", l12 }, { "wave2a", rtr }, { "detune", 12 } }, "wave 99,99 72,25* 50,0; loud 99,99 45,60* 72,0; wave2 99,50 70,0* 50,0; loud2 99,80 66,0* 70,0" },
            { "Bass With a Fifth", "Basses", { { "wave1a", sqr }, { "octave", 0 }, { "detune", 7 }, { "fine", 0 } }, "wave 99,65 52,25* 50,0; loud 99,99 48,75* 72,0" },
            { "Pedal Tones", "Basses", { { "octave", 0 }, { "detune", -12 }, { "fine", 3 }, { "wave1a", saw } }, "wave 60,28* 45,0; loud 80,99* 50,0" },
            { "Noise in the Bass", "Basses", { { "octave", 0 }, { "modulation", noise }, { "lines", l12 }, { "wave2a", sqr } }, "wave 99,70 56,15* 50,0; loud 99,99 46,80* 72,0; wave2 99,80* 50,0; loud2 99,60 74,0* 72,0" },
            { "Sequencer Bass", "Basses", { { "wave1a", rtr }, { "octave", 0 }, { "touchWave", 0.6f } }, "wave 99,38 66,0* 60,0; loud 99,99 58,30* 76,0" },
            // Leads
            { "Saw Solo", "Leads", { { "playing", 1 }, { "glide", 45 }, { "fine", 8 }, { "vibratoDelay", 45 }, { "vibratoDepth", 16 } }, "wave 90,85* 50,0; loud 95,99* 66,0" },
            { "Square Solo", "Leads", { { "wave1a", sqr }, { "playing", 1 }, { "glide", 35 }, { "vibratoDelay", 40 }, { "vibratoDepth", 14 }, { "lines", l1 } }, "wave 95,70* 50,0; loud 95,99* 66,0" },
            { "Whistler", "Leads", { { "lines", l1 }, { "wave1a", saw }, { "playing", 1 }, { "glide", 80 }, { "octave", 2 }, { "vibratoDelay", 35 }, { "vibratoDepth", 20 }, { "volume", 3 } }, "wave 99,4* 50,0; loud 72,99* 60,0" },
            { "Resonance Lead", "Leads", { { "wave1a", rsa }, { "playing", 1 }, { "glide", 40 }, { "wheelTo", 2 }, { "fine", 6 } }, "wave 85,55 40,30* 50,0; loud 95,99* 66,0" },
            { "Two Turns", "Leads", { { "wave1a", saw }, { "wave1b", 1 + pul }, { "playing", 1 }, { "vibratoDelay", 50 }, { "vibratoDepth", 15 } }, "wave 92,80* 50,0; loud 95,99* 64,0" },
            { "Sync-like Sweep", "Leads", { { "wave1a", rsa }, { "lines", l1 }, { "playing", 1 } }, "wave 60,75 38,15* 50,0; loud 99,99* 66,0" },
            { "Fifth Lead", "Leads", { { "detune", 7 }, { "fine", 2 }, { "wave1a", sap }, { "playing", 1 }, { "glide", 30 } }, "wave 92,70* 50,0; loud 95,99* 64,0" },
            { "Hollow Pipe Lead", "Leads", { { "wave1a", sqr }, { "wave1b", 1 + dbl }, { "vibratoDelay", 40 }, { "vibratoDepth", 18 }, { "playing", 1 } }, "wave 75,45* 50,0; loud 80,99* 60,0" },
            { "Biting Pulse", "Leads", { { "wave1a", pul }, { "fine", 13 }, { "chorus", 0.4f } }, "wave 95,92 45,70* 50,0; loud 97,99* 66,0" },
            { "Slow Mouth", "Leads", { { "wave1a", rtz }, { "playing", 1 }, { "wheelTo", 1 }, { "glide", 70 } }, "wave 52,38 45,12* 50,0; loud 88,99* 62,0" },
            { "Pitch Dive", "Leads", { { "playing", 1 }, { "fine", 10 } }, "pitch 99,40 60,0* 50,0; wave 95,80* 50,0; loud 97,99* 66,0" },
            { "Brass Solo", "Leads", { { "playing", 1 }, { "glide", 20 }, { "vibratoDelay", 55 }, { "vibratoDepth", 14 }, { "touchWave", 0.5f } }, "wave 74,88 48,60* 55,0; loud 84,99* 62,0" },
            // Brass
            { "Phase Brass", "Brass", { { "fine", 8 }, { "chorus", 0.3f } }, "wave 70,82 45,58* 55,0; loud 82,99 45,85* 60,0" },
            { "Soft Horns", "Brass", { { "fine", 5 }, { "chorus", 0.2f }, { "volume", 2 } }, "wave 62,42 40,30* 50,0; loud 70,99* 56,0" },
            { "Fanfare Stab", "Brass", { { "wave1a", sap }, { "fine", 12 } }, "wave 82,99 58,40* 60,0; loud 92,99 50,70* 66,0" },
            { "Swelling Brass", "Brass", { { "fine", 9 }, { "chorus", 0.4f } }, "wave 44,85* 48,0; loud 55,99* 52,0" },
            { "Falling Off", "Brass", { { "fine", 7 } }, "pitch 99,0* 42,24; wave 76,80* 46,0; loud 88,99* 48,0" },
            { "Brass in Octaves", "Brass", { { "detune", -12 }, { "fine", 4 }, { "wave1b", 1 + sqr } }, "wave 72,75 46,55* 55,0; loud 84,99* 60,0" },
            { "Mutes", "Brass", { { "wave1a", rtr }, { "wave1b", 1 + saw }, { "fine", 6 } }, "wave 74,40 50,22* 55,0; loud 85,99* 62,0" },
            // Strings and pads
            { "Phase Strings", "Pads", { { "fine", 9 }, { "chorus", 0.7f } }, "wave 60,62* 45,0; loud 58,95* 48,0" },
            { "Slow Strings", "Pads", { { "fine", 11 }, { "chorus", 0.8f }, { "vibratoDepth", 5 }, { "vibratoRate", 60 } }, "wave 42,58* 40,0; loud 46,95* 40,0" },
            { "Glass Pad", "Pads", { { "wave1a", rtr }, { "chorus", 0.6f }, { "fine", 6 } }, "wave 40,40 32,12* 40,0; loud 52,90* 38,0" },
            { "Hollow Pad", "Pads", { { "wave1a", sqr }, { "fine", 8 }, { "chorus", 0.6f } }, "wave 38,45* 40,0; loud 48,95* 40,0" },
            { "Double Sine Choir", "Pads", { { "wave1a", dbl }, { "fine", 12 }, { "vibratoDepth", 9 }, { "chorus", 0.5f } }, "wave 45,60* 40,0; loud 52,95* 42,0" },
            { "Opening Slowly", "Pads", { { "wave1a", rsa }, { "fine", 7 }, { "chorus", 0.5f } }, "wave 22,70* 36,0; loud 50,95* 36,0" },
            { "Closing Slowly", "Pads", { { "wave1a", rsa }, { "fine", -7 }, { "chorus", 0.5f } }, "wave 80,75 20,8* 36,0; loud 55,95* 36,0" },
            { "Waves Upon Waves", "Pads", { { "fine", 5 }, { "chorus", 0.4f } }, "wave 34,60 34,15 30,75 30,10 26,60 26,20* 36,0; loud 50,95* 36,0" },
            { "Octave Halo", "Pads", { { "lines", l12 }, { "wave2a", rtz }, { "detune", 12 }, { "chorus", 0.7f } }, "wave 40,40* 40,0; loud 48,95* 40,0; wave2 30,45 28,10* 40,0; loud2 36,55* 36,0" },
            { "Dark Water", "Pads", { { "octave", 0 }, { "wave1a", saw }, { "fine", 14 }, { "chorus", 0.6f } }, "wave 36,26* 36,0; loud 44,99* 36,0" },
            { "Fifths in Fog", "Pads", { { "detune", 7 }, { "fine", 3 }, { "wave1a", sqr }, { "chorus", 0.7f } }, "wave 36,32* 36,0; loud 42,95* 36,0" },
            { "Breathing", "Pads", { { "lines", l12 }, { "modulation", noise }, { "wave2a", saw }, { "chorus", 0.5f } }, "wave 40,35* 40,0; loud 48,95* 40,0; wave2 50,30* 40,0; loud2 40,40 34,12* 40,0" },
            { "Morning Bells Pad", "Pads", { { "lines", l12 }, { "wave2a", dbl }, { "detune", 19 }, { "fine", 0 }, { "chorus", 0.5f } }, "wave 42,45* 40,0; loud 48,95* 40,0; wave2 99,80 40,0* 40,0; loud2 99,80 34,0* 40,0" },
            // Keys
            { "Electric Phase Piano", "Keys", { { "wave1a", dbl }, { "fine", 3 }, { "touchWave", 0.6f }, { "chorus", 0.4f } }, "wave 99,55 48,12* 45,0; loud 99,99 28,0* 56,0" },
            { "Hard Clavinet", "Keys", { { "wave1a", pul }, { "lines", l1 }, { "touchWave", 0.5f } }, "wave 99,96 50,70* 50,0; loud 99,99 40,45* 76,0" },
            { "Harpsichord Trick", "Keys", { { "wave1a", sap }, { "wave1b", 1 + pul }, { "detune", 12 }, { "fine", 2 } }, "wave 99,95 32,70* 50,0; loud 99,99 34,0* 66,0" },
            { "Toy Piano", "Keys", { { "wave1a", dbl }, { "octave", 2 }, { "lines", l1 } }, "wave 99,75 62,10* 50,0; loud 99,99 42,0* 60,0" },
            { "Phase Organ", "Organs", { { "wave1a", dbl }, { "lines", l12 }, { "wave2a", sqr }, { "detune", 12 }, { "fine", 0 } }, "wave 99,60* 50,0; loud 97,90* 75,0; wave2 99,25* 50,0; loud2 97,60* 75,0" },
            { "Church in a Box", "Organs", { { "wave1a", sqr }, { "detune", 12 }, { "fine", 4 }, { "chorus", 0.6f } }, "wave 99,38* 50,0; loud 85,95* 58,0" },
            { "Percussive Organ", "Organs", { { "lines", l12 }, { "wave2a", dbl }, { "detune", 19 }, { "fine", 0 } }, "wave 99,10* 50,0; loud 97,90* 75,0; wave2 99,10* 50,0; loud2 99,90 58,0* 75,0" },
            { "Reed Organ", "Organs", { { "wave1a", pul }, { "fine", 6 }, { "vibratoDepth", 5 } }, "wave 80,60* 50,0; loud 78,95* 66,0" },
            { "Drawbar Phase", "Organs", { { "wave1a", dbl }, { "wave1b", 1 + sqr }, { "chorus", 0.7f }, { "fine", 0 }, { "detune", -12 } }, "wave 99,40* 50,0; loud 97,95* 75,0" },
            { "Accordion", "Organs", { { "wave1a", sap }, { "wave1b", 1 + sqr }, { "fine", 16 } }, "wave 82,62* 50,0; loud 76,95* 66,0" },
            { "Funk Keys", "Keys", { { "wave1a", rtz }, { "touchWave", 0.7f }, { "fine", 4 } }, "wave 99,40 60,6* 50,0; loud 99,99 42,30* 72,0" },
            { "Night Keys", "Keys", { { "fine", 5 }, { "wave1a", saw }, { "chorus", 0.7f }, { "touchWave", 0.5f } }, "wave 99,45 36,8* 45,0; loud 99,99 26,25* 52,0" },
            { "Struck Glass Keys", "Keys", { { "lines", l12 }, { "wave2a", saw }, { "detune", 31 }, { "fine", 20 }, { "touchWave", 0.6f } }, "wave 99,20 40,2* 45,0; loud 99,99 28,0* 56,0; wave2 99,0* 50,0; loud2 99,70 50,0* 56,0" },
            { "Muted Keys", "Keys", { { "wave1a", sqr }, { "fine", 3 } }, "wave 99,40 62,0* 50,0; loud 99,99 50,0* 72,0" },
            // Bells and mallets
            { "Phase Bells", "Bells", { { "modulation", ring }, { "detune", 17 }, { "fine", 30 } }, "wave 99,30 30,0* 40,0; loud 99,99 24,0* 30,0" },
            { "Tubular Phase", "Bells", { { "modulation", ring }, { "detune", 9 }, { "fine", -40 }, { "wave1a", saw } }, "wave 99,45 26,5* 36,0; loud 99,99 20,0* 28,0" },
            { "Ice Bells", "Bells", { { "lines", l12 }, { "wave2a", dbl }, { "octave", 2 }, { "detune", 19 }, { "fine", 8 }, { "chorus", 0.6f } }, "wave 99,15 40,0* 40,0; loud 99,90 26,0* 34,0; wave2 99,60 50,0* 40,0; loud2 99,85 38,0* 40,0" },
            { "Gong of Phase", "Bells", { { "modulation", ring }, { "octave", 0 }, { "detune", 6 }, { "fine", 45 }, { "wave1a", sqr } }, "wave 80,60 22,0* 30,0; loud 92,99 16,0* 24,0" },
            { "Vibes by Phase", "Bells", { { "wave1a", dbl }, { "lines", l1 }, { "vibratoDepth", 6 }, { "vibratoRate", 58 }, { "chorus", 0.4f } }, "wave 99,30 55,0* 45,0; loud 99,99 26,0* 44,0" },
            { "Marimba by Phase", "Bells", { { "lines", l12 }, { "wave2a", saw }, { "detune", 24 }, { "fine", 0 } }, "wave 99,12 70,0* 50,0; loud 99,99 46,0* 50,0; wave2 99,20 80,0* 50,0; loud2 99,70 66,0* 60,0" },
            { "Music Box Phase", "Bells", { { "octave", 2 }, { "lines", l12 }, { "wave2a", sqr }, { "detune", 28 }, { "fine", 15 } }, "wave 99,5 50,0* 50,0; loud 99,99 36,0* 44,0; wave2 99,10 60,0* 50,0; loud2 99,45 60,0* 60,0" },
            { "Clangour", "Bells", { { "modulation", ring }, { "detune", 13 }, { "fine", 60 }, { "wave1a", rsa }, { "volume", 2 } }, "wave 99,50 40,10* 40,0; loud 99,99 30,0* 40,0" },
            { "Wood Block Choir", "Bells", { { "wave1a", rtr }, { "lines", l1 } }, "wave 99,30 78,0* 60,0; loud 99,99 60,0* 62,0" },
            { "Temple Bowl", "Bells", { { "lines", l12 }, { "wave2a", saw }, { "detune", 17 }, { "fine", 24 }, { "chorus", 0.5f } }, "wave 70,10 30,0* 30,0; loud 70,99 18,0* 24,0; wave2 60,8* 30,0; loud2 55,65 22,0* 26,0" },
            // Plucks
            { "Phase Harp", "Plucks", { { "wave1a", saw }, { "fine", 4 }, { "chorus", 0.4f } }, "wave 99,45 52,0* 45,0; loud 99,99 34,0* 42,0" },
            { "Koto Wire", "Plucks", { { "wave1a", sap }, { "lines", l1 }, { "touchWave", 0.5f } }, "pitch 99,6 70,0* 50,0; wave 99,90 55,10* 50,0; loud 99,99 36,0* 50,0" },
            { "Resonant Pluck", "Plucks", { { "wave1a", rsa }, { "fine", 7 }, { "touchWave", 0.6f } }, "wave 99,60 60,0* 50,0; loud 99,99 42,0* 56,0" },
            { "Rubber Band", "Plucks", { { "wave1a", rtz }, { "lines", l1 } }, "pitch 99,14 72,0* 50,0; wave 99,30 66,0* 50,0; loud 99,99 50,0* 60,0" },
            { "Pizzicato Phase", "Plucks", { { "fine", 8 }, { "chorus", 0.5f } }, "wave 99,60 70,0* 50,0; loud 99,99 56,0* 60,0" },
            { "Banjo in Space", "Plucks", { { "wave1a", pul }, { "wave1b", 1 + rsa }, { "chorus", 0.3f } }, "wave 99,85 62,20* 50,0; loud 99,99 48,0* 62,0" },
            { "Echo of a Pluck", "Plucks", { { "wave1a", saw }, { "fine", 5 }, { "chorus", 0.4f } }, "wave 99,55 60,0* 50,0; loud 99,99 66,0 60,60 62,0 58,35 60,0 56,18 50,0" },
            { "Muted Wire", "Plucks", { { "wave1a", sqr }, { "wave1b", 1 + sap } }, "wave 99,80 74,0* 50,0; loud 99,99 60,0* 70,0" },
            // Voices
            { "Phase Voices", "Voices", { { "wave1a", rtr }, { "wave1b", 1 + dbl }, { "fine", 10 }, { "vibratoDepth", 10 }, { "vibratoDelay", 25 }, { "chorus", 0.6f } }, "wave 55,18* 45,0; loud 60,95* 50,0" },
            { "Robot Vowels", "Voices", { { "wave1a", rtz }, { "lines", l1 } }, "wave 70,35 55,8 60,28 55,12* 50,0; loud 90,99* 66,0" },
            { "Humming", "Voices", { { "wave1a", saw }, { "fine", 9 }, { "vibratoDepth", 12 }, { "vibratoDelay", 30 }, { "volume", 2 } }, "wave 58,14* 45,0; loud 62,95* 52,0" },
            { "Choir at Sea", "Voices", { { "wave1a", rtr }, { "fine", 14 }, { "octave", 0 }, { "chorus", 0.8f }, { "vibratoDepth", 8 } }, "wave 40,24* 38,0; loud 46,95* 40,0" },
            // Movement and effects
            { "Cyber Steps", "Movement", { { "wave1a", rsa } }, "wave 99,80 99,20 40,20 99,60 99,10 40,10 99,45* 50,0; loud 99,99* 60,0" },
            { "Tremble", "Movement", { { "vibratoWave", 3 }, { "vibratoRate", 62 }, { "vibratoDepth", 40 } }, "wave 80,60* 50,0; loud 90,95* 56,0" },
            { "Falling Stairs", "Movement", { { "wave1a", sqr } }, "pitch 99,72 50,72 99,67 50,67 99,64 50,64 99,0* 50,0; wave 99,60* 50,0; loud 99,95* 60,0" },
            { "Wobble by Hand", "Movement", { { "wave1a", rtz }, { "wheelTo", 1 }, { "octave", 0 }, { "fine", 6 } }, "wave 80,20* 50,0; loud 95,99* 64,0" },
            { "Rise and Shine", "Movement", { { "wave1a", rsa }, { "fine", 12 }, { "chorus", 0.6f } }, "pitch 30,72 99,72* 50,0; wave 26,80* 50,0; loud 60,95* 48,0" },
            { "Siren Phase", "Effects", { { "vibratoRate", 22 }, { "vibratoDepth", 99 }, { "wave1a", sqr } }, "wave 80,50* 50,0; loud 80,95* 50,0" },
            { "Laser", "Effects", { { "lines", l1 }, { "octave", 2 } }, "pitch 99,99 62,0* 50,0; wave 99,70* 50,0; loud 99,99 56,0* 60,0" },
            { "Helicopter Dream", "Effects", { { "lines", l12 }, { "modulation", noise }, { "vibratoWave", 1 }, { "vibratoRate", 66 }, { "vibratoDepth", 70 }, { "octave", 0 } }, "wave 60,60* 50,0; loud 60,90* 46,0; wave2 60,99* 50,0; loud2 60,90* 46,0" },
            { "Noise Wind", "Effects", { { "modulation", noise }, { "wave2a", rsa }, { "octave", 2 }, { "lines", l12 } }, "wave 30,10* 40,0; loud 30,25* 36,0; wave2 24,80 24,20 24,70* 40,0; loud2 34,95* 34,0" },
            { "Zap", "Effects", { { "wave1a", rsa } }, "pitch 99,90 72,0* 50,0; wave 99,99 66,0* 50,0; loud 99,99 60,0* 66,0" },
            { "Broken Robot", "Effects", { { "modulation", ring }, { "detune", 5 }, { "fine", 50 }, { "wave1a", pul }, { "vibratoWave", 3 }, { "vibratoRate", 70 }, { "vibratoDepth", 45 } }, "wave 99,80 70,20 72,70* 50,0; loud 99,95* 64,0" },
            { "Deep Machine", "Effects", { { "octave", 0 }, { "detune", -17 }, { "modulation", ring }, { "wave1a", rtz }, { "volume", 2 } }, "wave 30,50 28,10* 36,0; loud 50,99* 38,0" },
            { "Rain on a Wire", "Effects", { { "octave", 2 }, { "wave1a", rtr }, { "chorus", 0.6f } }, "wave 99,60 70,0* 50,0; loud 99,70 72,0 82,45 74,0 80,60 70,0 78,30 58,0" },
            { "Sleeping Giant", "Pads", { { "octave", 0 }, { "wave1a", rsa }, { "wave1b", 1 + saw }, { "fine", 18 }, { "chorus", 0.5f } }, "wave 26,30 24,8* 34,0; loud 40,99* 34,0" },
            { "Sunday Reeds", "Leads", { { "wave1a", pul }, { "wave1b", 1 + sqr }, { "vibratoDelay", 45 }, { "vibratoDepth", 13 }, { "lines", l1 } }, "wave 78,50* 50,0; loud 80,99* 62,0" },
            { "Steel Phase", "Bells", { { "wave1a", dbl }, { "detune", 12 }, { "fine", 9 }, { "touchWave", 0.6f } }, "wave 99,65 56,5* 50,0; loud 99,99 40,0* 52,0" },
            { "Pulse Choir", "Pads", { { "wave1a", pul }, { "fine", 15 }, { "chorus", 0.8f } }, "wave 42,48* 40,0; loud 48,92* 42,0" },
            { "Two Hands", "Keys", { { "lines", l12 }, { "wave2a", sqr }, { "detune", -12 }, { "fine", 5 }, { "chorus", 0.3f } }, "wave 99,60 46,20* 45,0; loud 99,99 34,40* 58,0; wave2 60,35* 45,0; loud2 62,75* 52,0" },
        };
        std::vector<LaterSound> all;
        for (const auto& d : drafts)
        {
            all.push_back ({ d.name, d.category, d.s });
            envelopes (all.back().settings, d.e);
        }
        return all;
    }();
    return sounds;
}

} // namespace ek
