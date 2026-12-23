#include "Later.h"
#include "VoiceParts.h"
#include "Wavetables.h"
#include "../effects/EffectTools.h"

namespace ek
{
namespace
{
using namespace parts;
constexpr int numRoutes = 16, plainWaves = 4;

enum Source { never, always, shapeOne, shapeTwo, loudness, slow1, slow2, slow3, slow4, wheelIs, pressing, velocityIs, keyIs, luckIs, animate1, animate2, bending, numSources };
enum Target { nowhere, pitchAll, pitch1, pitch2, pitch3, shape1, shape2, shape3, sync1, sync2, sync3, level1, level2, level3, noiseLevel, ringLevel, fm12, fm23, fm31, fmNoise, cutoffTo, resonanceTo, apartTo, driveTo, distortTo, loudTo, panTo, rate1, rate2, numTargets };
juce::StringArray sourceNames() { return { "Off", "Always", "Shape 1", "Shape 2", "Loudness", "Slow 1", "Slow 2", "Slow 3", "Slow 4", "Wheel", "Pressure", "Velocity", "Key", "Chance", "Animate 1", "Animate 2", "Bend" }; }
juce::StringArray targetNames() { return { "Nothing", "Pitch of all", "Pitch 1", "Pitch 2", "Pitch 3", "Wave 1", "Wave 2", "Wave 3", "Sync 1", "Sync 2", "Sync 3", "Level 1", "Level 2", "Level 3", "Noise", "Ring", "FM 1 to 2", "FM 2 to 3", "FM 3 to 1", "FM noise to 1", "Cutoff", "Resonance", "Apart", "Drive", "Distortion", "Loudness", "Pan", "Speed 1", "Speed 2" }; }

/** In the style of the Novation Summit: three oscillators that can each bend the next, all the way round; two filters in
    one, side by side or in a row, that a knob moves apart; shapes that go round; sixteen routes, each of two sources
    multiplied; and two buttons that change the sound while they are down. */
class Hybrid final : public PolyModule
{
public:
    enum FilterType { low24, low12, band24, band12, high24, high12, lowAndLow, lowAndHigh, bandAndBand, highAndHigh, highThenLow, bandThenBand };
    Hybrid() : PolyModule ({ "hybrid", "Hybrid Poly", "Three oscillators that bend each other, two filters in one and sixteen routes", 0xffe88f6a, true, "Hybrid" }), tables (wavetables())
    {
        juce::StringArray waves { "Sine", "Triangle", "Saw", "Pulse" }; for (const auto& n : wavetableNames()) waves.add ("Row: " + n);
        for (int i = 0; i < 3; ++i)
        {
            const auto n = "Oscillator " + juce::String (i + 1) + " ";
            wave[i] = &add (Param::choice (idOf ("wave", i + 1), n + "wave", waves, 2));
            shape[i] = &add (Param::percent (idOf ("shape", i + 1), n + "shape", 0.5f));
            sync[i] = &add (Param::percent (idOf ("sync", i + 1), n + "sync", 0.0f));
            octave[i] = &add (Param::choice (idOf ("octave", i + 1), n + "octave", { "-2", "-1", "0", "+1", "+2" }, 2));
            semi[i] = &add (Param::linear (idOf ("semi", i + 1), n + "semitones", -12.0f, 12.0f, 0.0f, "st"));
            fine[i] = &add (Param::linear (idOf ("fine", i + 1), n + "fine", -100.0f, 100.0f, i == 0 ? 0.0f : i == 1 ? 7.0f : -6.0f, "ct"));
            level[i] = &add (Param::percent (idOf ("level", i + 1), n + "level", i < 2 ? 0.8f : 0.0f));
        }
        noise = &add (Param::percent ("noise", "Noise", 0.0f));
        colour = &add (Param::percent ("colour", "Noise colour", 0.8f));
        ring = &add (Param::percent ("ring", "Ring 1 and 2", 0.0f));
        const char* const fmNames[] { "FM 1 to 2", "FM 2 to 3", "FM 3 to 1", "FM noise to 1" };
        for (int i = 0; i < 4; ++i) fm[i] = &add (Param::percent (idOf ("fm", i + 1), fmNames[i], 0.0f));
        drive = &add (Param::percent ("drive", "Drive", 0.1f));
        type = &add (Param::choice ("type", "Filter", { "Low, 24 dB", "Low, 12 dB", "Band, 24 dB", "Band, 12 dB", "High, 24 dB", "High, 12 dB", "Two lows", "Low and high", "Two bands", "Two highs", "High, then low", "Band, then band" }, low24));
        cutoff = &add (Param::logarithmic ("cutoff", "Cutoff", 20.0f, 20000.0f, 3000.0f, "Hz"));
        resonance = &add (Param::percent ("resonance", "Resonance", 0.15f));
        apart = &add (Param::linear ("apart", "Apart", -48.0f, 48.0f, 0.0f, "st"));
        track = &add (Param::percent ("track", "Follows keys", 0.4f));
        sweepBy = &add (Param::linear ("sweepBy", "Shape 1 to cutoff", -96.0f, 96.0f, 24.0f, "st"));
        touchCut = &add (Param::linear ("touchCut", "Touch to cutoff", 0.0f, 60.0f, 8.0f, "st"));
        distort = &add (Param::percent ("distort", "Distortion", 0.0f));
        const char* const envelopes[] { "loud", "one", "two" }; const char* const names[] { "Loudness", "Shape 1", "Shape 2" };
        const float usual[3][4] { { 3, 800, 0.8f, 250 }, { 2, 500, 0.2f, 250 }, { 2, 700, 0.0f, 300 } };
        for (int e = 0; e < 3; ++e)
        {
            const juce::String id (envelopes[e]), n (names[e]);
            adsr[e][0] = &add (Param::logarithmic (id + "A", n + " attack", 0.5f, 12000.0f, usual[e][0], "ms"));
            adsr[e][1] = &add (Param::logarithmic (id + "D", n + " decay", 2.0f, 20000.0f, usual[e][1], "ms"));
            adsr[e][2] = &add (Param::percent (id + "S", n + " sustain", usual[e][2]));
            adsr[e][3] = &add (Param::logarithmic (id + "R", n + " release", 2.0f, 20000.0f, usual[e][3], "ms"));
            if (e > 0) round[e] = &add (Param::toggle (id + "Loop", n + " goes round", false)); else round[e] = nullptr;
        }
        for (int i = 0; i < 4; ++i)
        {
            const auto n = "Slow " + juce::String (i + 1);
            rates[i] = &add (Param::logarithmic (idOf ("rate", i + 1), n + " speed", 0.02f, 60.0f, i == 0 ? 5.0f : i == 1 ? 0.6f : 0.25f, "Hz"));
            slowShape[i] = &add (Param::choice (idOf ("slow", i + 1), n + " wave", slowWaves(), 0));
        }
        vibrato = &add (Param::linear ("vibrato", "Vibrato", 0.0f, 100.0f, 0.0f, "ct")); // by the first slow wave
        wheelVibrato = &add (Param::linear ("wheelVibrato", "By the wheel", 0.0f, 100.0f, 30.0f, "ct"));
        for (int i = 0; i < numRoutes; ++i)
        {
            const auto n = "Route " + juce::String (i + 1) + " ";
            from[i] = &add (Param::choice (idOf ("from", i + 1), n + "from", sourceNames(), never));
            times[i] = &add (Param::choice (idOf ("times", i + 1), n + "times", sourceNames(), always));
            to[i] = &add (Param::choice (idOf ("to", i + 1), n + "to", targetNames(), nowhere));
            by[i] = &add (Param::linear (idOf ("by", i + 1), n + "by", -100.0f, 100.0f, 0.0f, "%"));
        }
        for (int i = 0; i < 2; ++i) animate[i] = &add (Param::toggle (idOf ("animate", i + 1), "Animate " + juce::String (i + 1), false));
        animateTime = &add (Param::logarithmic ("animateTime", "Animate time", 1.0f, 4000.0f, 120.0f, "ms"));
        playing = &add (Param::choice ("playing", "Keys", { "Many", "One", "One, smooth" }, 0));
        glide = &add (Param::linear ("glide", "Glide", 0.0f, 3000.0f, 0.0f, "ms"));
        bendRange = &add (Param::linear ("bendRange", "Bend", 0.0f, 24.0f, 2.0f, "st"));
        touch = &add (Param::percent ("touch", "Touch", 0.4f));
        drift = &add (Param::percent ("drift", "Drift", 0.2f));
        spread = &add (Param::percent ("spread", "Spread", 0.4f));
        chorus = &add (Param::percent ("chorus", "Chorus", 0.0f));
        volume = &add (Param::linear ("volume", "Volume", -24.0f, 24.0f, 0.0f, "dB", 1));
    }

    std::vector<Page> panel() override
    {
        Graph f;
        f.type = Graph::Type::picture;
        f.dragX = "cutoff"; f.dragY = "resonance";
        f.watched = { "type", "cutoff", "resonance", "apart" };
        f.picture = [this] (juce::Graphics& g, juce::Rectangle<float> r)
        {
            r = r.reduced (8.0f, 5.0f);
            juce::Path p;
            for (int i = 0; i <= 120; ++i)
            {
                const auto hz = 20.0f * std::pow (1000.0f, (float) i / 120.0f);
                const auto dB = juce::Decibels::gainToDecibels (std::abs (answer (hz)), -60.0f);
                const juce::Point<float> at { r.getX() + r.getWidth() * (float) i / 120.0f, r.getBottom() - r.getHeight() * juce::jlimit (0.0f, 1.0f, (dB + 42.0f) / 66.0f) };
                if (i == 0) p.startNewSubPath (at); else p.lineTo (at);
            }
            g.setColour (juce::Colour (info.accent)); g.strokePath (p, juce::PathStrokeType (2.0f));
        };
        Section oscillators; oscillators.title = "Three oscillators, how they bend each other, and what is mixed in";
        oscillators.columns = { 110, 70, 70, 90, 70, 70, 70 };
        for (int i = 0; i < 3; ++i)
            oscillators.grid.push_back ({ { { { wave[i]->spec.id, "" } } }, { { { shape[i]->spec.id, "Shape" } } }, { { { sync[i]->spec.id, "Sync" } } }, { { { octave[i]->spec.id, "Oct" } } }, { { { semi[i]->spec.id, "Semitones" } } }, { { { fine[i]->spec.id, "Fine" } } }, { { { level[i]->spec.id, "Level" } } } });
        oscillators.grid.push_back ({ { { { "fm1", "1 bends 2" } } }, { { { "fm2", "2 bends 3" } } }, { { { "fm3", "3 bends 1" } } }, { { { "fm4", "Noise bends 1" } } }, { { { "ring", "Ring" } } }, { { { "noise", "Noise" } } }, { { { "colour", "Colour" } } } });
        oscillators.ruled = true;
        Section envelopes; envelopes.title = "Shapes: loudness, and two that go where you send them"; envelopes.width = 1.3f; envelopes.columns = { 74, 70, 70, 70, 70, 80 }; envelopes.ruled = true;
        const char* const shapeNames[] { "Loudness", "Shape 1", "Shape 2" };
        for (int e = 0; e < 3; ++e)
            envelopes.grid.push_back ({ { {}, shapeNames[e] }, { { { adsr[e][0]->spec.id, "Attack" } } }, { { { adsr[e][1]->spec.id, "Decay" } } }, { { { adsr[e][2]->spec.id, "Sustain" } } }, { { { adsr[e][3]->spec.id, "Release" } } }, round[e] != nullptr ? Cell { { { round[e]->spec.id, "Round" } } } : Cell {} });
        Section slows; slows.title = "Slow waves: 1, 2 for each key, 3, 4 for all"; slows.columns = { 100, 70, 100, 70 };
        for (int i = 0; i < 4; i += 2)
            slows.grid.push_back ({ { { { slowShape[i]->spec.id, "" } } }, { { { rates[i]->spec.id, "Speed " + juce::String (i + 1) } } }, { { { slowShape[i + 1]->spec.id, "" } } }, { { { rates[i + 1]->spec.id, "Speed " + juce::String (i + 2) } } } });
        const auto routes = [this] (int first)
        {
            std::vector<Section> row;
            for (int side = 0; side < 2; ++side)
            {
                Section s; s.title = "From, times, to"; s.columns = { 26, 100, 100, 120, 66 }; s.ruled = true;
                for (int i = first + 4 * side; i < first + 4 * side + 4; ++i)
                    s.grid.push_back ({ { {}, juce::String (i + 1) }, { { { from[i]->spec.id, "" } } }, { { { times[i]->spec.id, "" } } }, { { { to[i]->spec.id, "" } } }, { { { by[i]->spec.id, "By" } } } });
                row.push_back (s);
            }
            return std::vector<std::vector<Section>> { row };
        };
        return { { "Oscillators", { { oscillators } } },
                 { "Filter", {
                     { { "Two filters in one", 1.0f, { { { "type", "" }, { "cutoff", "Cutoff" }, { "resonance", "Resonance" }, { "apart", "Apart" }, { "track", "Keys" } } }, f } },
                     { { "What moves it", 1.0f, { { { "sweepBy", "Shape 1" }, { "touchCut", "Touch" } } } }, { "Before and after", 1.0f, { { { "drive", "Drive" }, { "distort", "Distortion" } } } } } } },
                 { "Shapes", { { envelopes, slows } } },
                 { "Routes", routes (0) }, { "More routes", routes (8) },
                 { "Playing", {
                     { { "Change it while they are down", 1.0f, { { { "animate1", "Animate 1" }, { "animate2", "Animate 2" }, { "animateTime", "Time" } } } }, { "Vibrato", 0.7f, { { { "vibrato", "Always" }, { "wheelVibrato", "Wheel" } } } } },
                     { { "Keys", 1.0f, { { { "playing", "Keys" }, { "glide", "Glide" }, { "bendRange", "Bend" }, { "touch", "Touch" } } } } },
                     { { "Output", 1.0f, { { { "drift", "Drift" }, { "spread", "Spread" }, { "chorus", "Chorus" }, { "volume", "Volume" } } } } } } } };
    }

protected:
    void ready() override { for (auto& d : delays) d.prepare ((int) (0.03f * rate)); }
    void silence() override
    {
        pool.clear();
        for (auto& s : slowAll) s = {};
        for (auto& d : delays) d.clear();
        for (auto& h : halvers) h.clear();
        seed = 5; chorusTurn = 0; lastSwing = 0; animated[0] = animated[1] = 0; wheelNow = 0; dc[0] = dc[1] = 0; quiet = 1000;
    }
    void press_ (int key, float velocity) override
    {
        auto* v = pool.press (key, velocity, playing->choiceIndex(), glide->natural() > 1.0f);
        if (v == nullptr) return;
        v->chance = luck ((int) (v->since * 7 + key));
        if (v->fresh)
        {
            const auto since = v->since; const auto k = *static_cast<KeyVoice*> (v); const auto c = v->chance;
            *v = {}; *static_cast<KeyVoice*> (v) = k; v->chance = c;
            for (int i = 0; i < 3; ++i) v->phase[i] = 0.5f + 0.5f * luck ((int) since * 3 + i);
            for (auto& s : v->slow) { s.now = random(); s.before = random(); }
        }
        for (auto& e : v->env) e.strike();
    }
    void letGo (int key) override { pool.letGo (key, playing->choiceIndex()); }

    void render (float* l, float* r, int n) override
    {
        const auto seconds = (float) n / rate;
        const auto fast = 2.0f * rate;
        const auto m = 2 * n;
        float everywhere[numSources] {};
        everywhere[always] = 1.0f;
        for (int i = 0; i < 2; ++i) everywhere[slow3 + i] = slowAll[i].next (slowShape[2 + i]->choiceIndex(), rates[2 + i]->natural() * seconds, [this] { return random(); });
        wheelNow += (wheel - wheelNow) * (1.0f - std::exp (-seconds / 0.012f));
        everywhere[wheelIs] = wheelNow; everywhere[pressing] = press; everywhere[bending] = bend;
        for (int i = 0; i < 2; ++i) { animated[i] += ((animate[i]->isOn() ? 1.0f : 0.0f) - animated[i]) * (1.0f - std::exp (-seconds * 3000.0f / animateTime->natural())); everywhere[animate1 + i] = animated[i]; }
        const auto glides = glide->natural() > 1.0f ? 1.0f - std::exp (-seconds * 3500.0f / glide->natural()) : 1.0f;
        struct Route { int a, b, to; float by; };
        std::array<Route, numRoutes> routes; int numUsed = 0;
        for (int i = 0; i < numRoutes; ++i)
            if (const Route q { from[i]->choiceIndex(), times[i]->choiceIndex(), to[i]->choiceIndex(), 0.01f * by[i]->natural() }; q.a != never && q.b != never && q.to != nowhere && q.by != 0.0f) routes[(size_t) numUsed++] = q;

        float sums[2][2 * chunk] {};
        auto any = false;
        for (auto& v : pool.voices)
        {
            if (! v.sounds) continue;
            any = true;
            v.note += (v.goal - v.note) * glides;
            const auto wasLoud = v.env[0].level;
            float s[numSources]; std::copy (std::begin (everywhere), std::end (everywhere), s);
            for (int e = 0; e < 3; ++e) s[e == 0 ? (int) loudness : shapeOne + e - 1] = v.env[(size_t) e].next (adsr[e][0]->natural(), adsr[e][1]->natural(), adsr[e][2]->get(), adsr[e][3]->natural(), v.held, round[e] != nullptr && round[e]->isOn(), seconds);
            for (int i = 0; i < 2; ++i) s[slow1 + i] = v.slow[(size_t) i].next (slowShape[i]->choiceIndex(), rates[i]->natural() * std::exp2 (4.0f * v.speeds[i]) * seconds, [this] { return random(); });
            s[velocityIs] = v.velocity; s[keyIs] = (v.note - 60.0f) / 48.0f; s[luckIs] = v.chance;
            float t[numTargets] {};
            for (int i = 0; i < numUsed; ++i) { const auto& q = routes[(size_t) i]; t[q.to] += q.by * s[q.a] * s[q.b]; }
            v.speeds[0] = t[rate1]; v.speeds[1] = t[rate2];

            // Where everything goes by the end of this piece
            const auto part = [] (float x) { return juce::jlimit (0.0f, 1.0f, x); };
            Now to1;
            const auto shake = 0.01f * (vibrato->natural() + wheelVibrato->natural() * wheelNow) * s[slow1];
            const auto note = v.note + bend * bendRange->natural() + shake + 24.0f * t[pitchAll];
            const auto wanders = drift->get();
            for (int i = 0; i < 3; ++i)
            {
                v.wander[i] += (random() - v.wander[i]) * 0.004f;
                const auto k = note + 12.0f * (float) (octave[i]->choiceIndex() - 2) + std::round (semi[i]->natural()) + 0.01f * fine[i]->natural() + 24.0f * t[pitch1 + i] + wanders * (0.05f * luck ((int) (v.since % 97) * 5 + i) + 0.5f * v.wander[i]);
                to1.step[i] = juce::jmin (0.45f, hertz (k) / fast);
                to1.shape[i] = part (shape[i]->get() + t[shape1 + i]);
                to1.sync[i] = 1.0f + 7.0f * part (sync[i]->get() + t[sync1 + i]);
                to1.level[i] = part (level[i]->get() + t[level1 + i]);
                to1.level[i] *= to1.level[i];
            }
            for (int i = 0; i < 4; ++i) { const auto x = part (fm[i]->get() + t[fm12 + i]); to1.fm[i] = x * x * 1.4f; }
            to1.noise = part (noise->get() + t[noiseLevel]); to1.noise *= to1.noise;
            to1.ring = part (ring->get() + t[ringLevel]); to1.ring *= 1.6f * to1.ring;
            const auto cut = 12.0f * std::log2 (cutoff->natural() / 440.0f) + 69.0f + track->get() * (v.note + bend * bendRange->natural() - 60.0f) + sweepBy->natural() * s[shapeOne] - touchCut->natural() * (1.0f - v.velocity) + 72.0f * t[cutoffTo];
            const auto wide = 0.5f * (apart->natural() + 48.0f * t[apartTo]);
            const auto isPair = type->choiceIndex() >= lowAndLow;
            to1.k[0] = tuned (hertz (juce::jlimit (0.0f, 140.0f, cut - (isPair ? wide : 0.0f))), fast);
            to1.k[1] = tuned (hertz (juce::jlimit (0.0f, 140.0f, cut + (isPair ? wide : 0.0f))), fast);
            to1.q = 1.0f - 0.985f * std::pow (part (resonance->get() + t[resonanceTo]), 0.6f);
            to1.drive = part (drive->get() + t[driveTo]);
            to1.distort = part (distort->get() + t[distortTo]);
            const auto touched = 1.0f - touch->get() * (1.0f - v.velocity * v.velocity);
            to1.loud = v.env[0].level * touched * juce::jlimit (0.0f, 2.0f, 1.0f + t[loudTo]);
            if (v.fresh) { v.now = to1; v.now.loud = wasLoud; }
            play (v, to1, m, sums, juce::jlimit (-1.0f, 1.0f, spread->get() * 0.8f * luck ((int) (v.since % 61) + 9) + t[panTo]), everywhere);
            v.now = to1;
            v.age += seconds; v.fresh = false;
            if (v.env[0].isOver()) v.sounds = false;
        }
        quiet = any ? 0 : quiet + n;
        if (quiet > 2000 && chorus->get() <= 0.0f) return;
        chorusTurn += 0.45f * seconds; chorusTurn -= std::floor (chorusTurn);
        const auto rich = chorus->get(), swing = std::sin (twoPi * chorusTurn);
        for (int i = 0; i < n; ++i)
        {
            float x[2];
            for (size_t c = 0; c < 2; ++c) { x[c] = halvers[c].next (sums[c][2 * i], sums[c][2 * i + 1]); dc[c] += (x[c] - dc[c]) * 0.0015f; x[c] -= dc[c]; }
            if (rich > 0.0f)
            {
                delays[0].write (x[0]); delays[1].write (x[1]);
                const auto w = lastSwing + (swing - lastSwing) * (float) i / (float) n;
                const auto a = delays[0].smoothAt ((0.009f + 0.0035f * w) * rate), b = delays[1].smoothAt ((0.0102f - 0.0035f * w) * rate);
                const auto g = 1.0f - 0.3f * rich;
                x[0] = g * (x[0] + rich * a); x[1] = g * (x[1] + rich * b);
            }
            l[i] += x[0]; r[i] += x[1];
        }
        lastSwing = swing;
    }

private:
    struct Now { float step[3] {}, shape[3] {}, sync[3] {}, level[3] {}, fm[4] {}, k[2] {}, noise = 0, ring = 0, q = 1, drive = 0, distort = 0, loud = 0; };
    struct Voice : KeyVoice
    {
        std::array<Contour, 3> env;
        std::array<Slow, 2> slow;
        Now now;
        float phase[3] {}, out[3] {}, wander[3] {}, speeds[2] {}, chance = 0, dust = 0;
        parts::Filter filter[4];
    };

    void play (Voice& v, const Now& goal, int m, float (&sums)[2][2 * chunk], float pan, const float*)
    {
        auto now = v.now;
        const auto per = 1.0f / (float) m;
        struct Osc { int kind; const Wavetable* row; Wavetable::Place place; int size; float d; } osc[3];
        for (int i = 0; i < 3; ++i)
        {
            auto& o = osc[i];
            o.kind = wave[i]->choiceIndex();
            o.d = (goal.step[i] - now.step[i]) * per;
            o.row = nullptr;
            if (o.kind >= plainWaves)
            {
                o.row = &tables[(size_t) juce::jmin (o.kind - plainWaves, (int) tables.size() - 1)];
                // One that bends or is synced has more overtones than it seems
                const auto rung = Wavetable::levelFor (juce::jmin (0.4f, goal.step[i] * goal.sync[i]));
                o.place = o.row->find (rung, goal.shape[i]); o.size = Wavetable::size (rung);
            }
        }
        const auto shapeType = type->choiceIndex();
        const auto dusty = 1.0f - std::exp (-twoPi * 200.0f * std::pow (80.0f, colour->get()) / (2.0f * rate));
        const auto left = std::sqrt (0.5f * (1.0f - pan)), right = std::sqrt (0.5f * (1.0f + pan));
        const float bends[] { now.fm[2], now.fm[0], now.fm[1] };
        const float bendsBy[] { (goal.fm[2] - now.fm[2]) * per, (goal.fm[0] - now.fm[0]) * per, (goal.fm[1] - now.fm[1]) * per };
        for (int i = 0; i < m; ++i)
        {
            const auto f = (float) i * per;
            const auto rough = random();
            v.dust += (rough - v.dust) * dusty;
            auto mix = 0.0f;
            for (int o = 0; o < 3; ++o)
            {
                now.step[o] += osc[o].d;
                auto& p = v.phase[o];
                p += now.step[o]; if (p >= 1.0f) p -= 1.0f;
                auto t = p + (bends[o] + bendsBy[o] * (float) i) * v.out[(o + 2) % 3];
                if (o == 0) t += (now.fm[3] + (goal.fm[3] - now.fm[3]) * f) * 0.35f * v.dust;
                t -= std::floor (t); if (t >= 1.0f) t = 0.0f;
                auto window = 1.0f, d = now.step[o];
                const auto pulls = now.sync[o] + (goal.sync[o] - now.sync[o]) * f;
                if (pulls > 1.001f) { window = juce::jmin (1.0f, (1.0f - t) * 12.0f); t *= pulls; t -= std::floor (t); d = juce::jmin (0.45f, d * pulls); }
                auto x = 0.0f;
                switch (osc[o].kind)
                {
                    case 0: x = std::sin (twoPi * t); break;
                    case 1: { const auto s = now.shape[o] + (goal.shape[o] - now.shape[o]) * f, w = juce::jlimit (0.02f, 0.98f, s); x = t < w ? 2.0f * t / w - 1.0f : 1.0f - 2.0f * (t - w) / (1.0f - w); break; } // leaning
                    case 2:
                    {
                        // A second and a third saw beside it, as far as the shape is from the middle
                        x = saw (t, d);
                        const auto s = std::abs (now.shape[o] + (goal.shape[o] - now.shape[o]) * f - 0.5f) * 2.0f;
                        if (s > 0.01f) { auto t2 = t + 0.31f * s; if (t2 >= 1.0f) t2 -= 1.0f; auto t3 = t + 0.62f * s; if (t3 >= 1.0f) t3 -= 1.0f; x = (x + s * (saw (t2, d) + saw (t3, d))) / (1.0f + 0.9f * s); }
                        break;
                    }
                    case 3: x = pulse (t, d, juce::jlimit (0.03f, 0.97f, now.shape[o] + (goal.shape[o] - now.shape[o]) * f)); break;
                    default: x = Wavetable::read (osc[o].place, osc[o].size, t); break;
                }
                x *= window;
                v.out[o] = 0.5f * (v.out[o] + x); // halved, so that going round in a ring stays a tone
                mix += x * (now.level[o] + (goal.level[o] - now.level[o]) * f);
            }
            mix += (now.ring + (goal.ring - now.ring) * f) * v.out[0] * v.out[1] + 1.6f * (now.noise + (goal.noise - now.noise) * f) * v.dust;
            const auto pushed = now.drive + (goal.drive - now.drive) * f;
            auto x = 0.42f * mix;
            { const auto g = 1.0f + 9.0f * pushed * pushed; x = std::tanh (g * x) * (1.0f + 0.25f * pushed) / std::pow (g, 0.55f); }
            const auto a = now.k[0] + (goal.k[0] - now.k[0]) * f, b = now.k[1] + (goal.k[1] - now.k[1]) * f, q = 2.0f * (now.q + (goal.q - now.q) * f), q2 = juce::jmax (1.2f, q);
            auto y = 0.0f;
            auto& F = v.filter;
            switch (shapeType)
            {
                case low24:  y = F[1].run (soft (F[0].run (x, a, q).low), a, q2).low; break;
                case low12:  y = soft (F[0].run (x, a, q).low); break;
                case band24: y = 1.6f * F[1].run (soft (F[0].run (x, a, q).band * q), a, q2).band * q2; break;
                case band12: y = soft (1.3f * F[0].run (x, a, q).band * juce::jmax (0.4f, q)); break;
                case high24: y = F[1].run (soft (F[0].run (x, a, q).high), a, q2).high; break;
                case high12: y = soft (F[0].run (x, a, q).high); break;
                case lowAndLow: y = 0.6f * (soft (F[0].run (x, a, q).low) + soft (F[1].run (x, b, q).low)); break;
                case lowAndHigh: y = 0.8f * (soft (F[0].run (x, a, q).low) + soft (F[1].run (x, b, q).high)); break;
                case bandAndBand: y = 0.9f * (soft (F[0].run (x, a, q).band * juce::jmax (0.4f, q)) + soft (F[1].run (x, b, q).band * juce::jmax (0.4f, q))); break;
                case highAndHigh: y = 0.6f * (soft (F[0].run (x, a, q).high) + soft (F[1].run (x, b, q).high)); break;
                case highThenLow: y = F[1].run (soft (F[0].run (x, a, q).high), b, q).low; break;
                default: y = 1.8f * F[1].run (soft (F[0].run (x, a, q).band * juce::jmax (0.4f, q)), b, q).band * juce::jmax (0.4f, q); break;
            }
            const auto bites = now.distort + (goal.distort - now.distort) * f;
            if (bites > 0.0f) { const auto g = 1.0f + 14.0f * bites * bites; const auto z = std::tanh (g * y + 0.35f * bites) - std::tanh (0.35f * bites); y += juce::jmin (1.0f, 3.0f * bites) * (z / std::pow (g, 0.62f) - y); }
            y *= now.loud + (goal.loud - now.loud) * f;
            sums[0][i] += y * left; sums[1][i] += y * right;
        }
    }
    static float soft (float x) { return x / (1.0f + 0.12f * std::abs (x)); } // so that a filter that rings can't run away

    /** What the filter does to a frequency, for the picture. */
    std::complex<float> answer (float hz) const
    {
        using C = std::complex<float>;
        const auto wide = 0.5f * apart->natural(), q = 2.0f * (1.0f - 0.985f * std::pow (resonance->get(), 0.6f)), q2 = juce::jmax (1.2f, q);
        const auto at = [&] (float by, float k, int part) { const C s (0.0f, hz / (cutoff->natural() * std::exp2 (by / 12.0f))); const auto d = s * s + k * s + 1.0f; return (part == 0 ? C (1.0f) : part == 1 ? s : s * s) / d; };
        switch (type->choiceIndex())
        {
            case low24:  return at (0, q, 0) * at (0, q2, 0);
            case low12:  return at (0, q, 0);
            case band24: return 1.6f * at (0, q, 1) * q * at (0, q2, 1) * q2;
            case band12: return 1.3f * at (0, q, 1) * juce::jmax (0.4f, q);
            case high24: return at (0, q, 2) * at (0, q2, 2);
            case high12: return at (0, q, 2);
            case lowAndLow: return 0.6f * (at (-wide, q, 0) + at (wide, q, 0));
            case lowAndHigh: return 0.8f * (at (-wide, q, 0) + at (wide, q, 2));
            case bandAndBand: return 0.9f * juce::jmax (0.4f, q) * (at (-wide, q, 1) + at (wide, q, 1));
            case highAndHigh: return 0.6f * (at (-wide, q, 2) + at (wide, q, 2));
            case highThenLow: return at (-wide, q, 2) * at (wide, q, 0);
            default: return 1.8f * at (-wide, q, 1) * at (wide, q, 1) * juce::jmax (0.4f, q) * juce::jmax (0.4f, q);
        }
    }

    const std::vector<Wavetable>& tables;
    Param *wave[3], *shape[3], *sync[3], *octave[3], *semi[3], *fine[3], *level[3], *noise, *colour, *ring, *fm[4], *drive, *type, *cutoff, *resonance, *apart, *track, *sweepBy, *touchCut, *distort,
          *adsr[3][4], *round[3], *rates[4], *slowShape[4], *vibrato, *wheelVibrato, *from[numRoutes], *times[numRoutes], *to[numRoutes], *by[numRoutes], *animate[2], *animateTime,
          *playing, *glide, *bendRange, *touch, *drift, *spread, *chorus;
    Pool<Voice, 10> pool;
    std::array<Slow, 2> slowAll;
    std::array<Halver, 2> halvers;
    std::array<tools::Line, 2> delays;
    float chorusTurn = 0, lastSwing = 0, animated[2] {}, wheelNow = 0, dc[2] {};
    int quiet = 0;
};

struct Route { int from, times, to; float by; };
/** Settings and routes: the first is the first route, and so on. */
Module::Settings with (Module::Settings s, std::initializer_list<Route> routes)
{
    int i = 0;
    for (const auto& q : routes)
    {
        ++i;
        s.push_back ({ idOf ("from", i), (float) q.from }); s.push_back ({ idOf ("times", i), (float) q.times });
        s.push_back ({ idOf ("to", i), (float) q.to }); s.push_back ({ idOf ("by", i), q.by });
    }
    return s;
}
} // namespace

std::unique_ptr<Module> createHybrid() { return std::make_unique<Hybrid>(); }

const std::vector<LaterSound>& hybridSounds()
{
    enum { sine, tri, saw_, pulse_, basic, talker, yoi, growl, fmTalk, throat, machine, sweep, choir, glass, organ, swarm }; // waves
    enum { turnSine, turnTri, up, down, sq, chance, smooth }; // slow waves
    using F = Hybrid::FilterType;
    constexpr auto low12_ = (float) F::low12, band24_ = (float) F::band24, band12_ = (float) F::band12, high24_ = (float) F::high24, high12_ = (float) F::high12,
                   twoLows = (float) F::lowAndLow, lowHigh = (float) F::lowAndHigh, twoBands = (float) F::bandAndBand, twoHighs = (float) F::highAndHigh, highLow = (float) F::highThenLow, bandBand = (float) F::bandThenBand;
    static const std::vector<LaterSound> sounds {
        { "Hybrid Poly", "Keys", { { "chorus", 0.35f } } },
        // Pads
        { "Two Lamps Apart", "Pads", with ({ { "type", twoLows }, { "cutoff", 900 }, { "apart", 24 }, { "resonance", 0.35f }, { "sweepBy", 0 }, { "loudA", 700 }, { "loudR", 1600 }, { "chorus", 0.5f }, { "rate1", 0.13f } }, { { slow1, always, apartTo, 40 } }) },
        { "Between the Bands", "Pads", with ({ { "type", twoBands }, { "cutoff", 1100 }, { "apart", 20 }, { "resonance", 0.45f }, { "sweepBy", 0 }, { "loudA", 900 }, { "loudR", 2000 }, { "chorus", 0.4f }, { "rate2", 0.09f } }, { { slow2, always, apartTo, 60 }, { slow3, always, cutoffTo, 10 } }) },
        { "Slow Copper", "Pads", with ({ { "wave1", pulse_ }, { "shape1", 0.4f }, { "cutoff", 700 }, { "sweepBy", 20 }, { "oneA", 2500 }, { "oneD", 4000 }, { "oneS", 0.4f }, { "loudA", 900 }, { "loudR", 2200 }, { "chorus", 0.5f }, { "rate2", 0.3f } }, { { slow2, always, shape1, 25 } }) },
        { "Glass Row Pad", "Pads", with ({ { "wave1", glass }, { "wave2", glass }, { "fine2", 9 }, { "cutoff", 3500 }, { "sweepBy", 0 }, { "loudA", 1100 }, { "loudR", 2600 }, { "rate2", 0.08f } }, { { slow2, always, shape1, 45 }, { slow2, always, shape2, -45 } }) },
        { "Choir in the Rows", "Pads", with ({ { "wave1", choir }, { "wave2", choir }, { "octave2", 3 }, { "level2", 0.45f }, { "cutoff", 4500 }, { "sweepBy", 0 }, { "loudA", 500 }, { "loudR", 1400 }, { "chorus", 0.6f }, { "rate1", 4.8f }, { "vibrato", 6 } }, { { slow3, always, shape1, 40 } }) },
        { "Wide Morning", "Pads", { { "shape1", 0.85f }, { "shape2", 0.2f }, { "cutoff", 1800 }, { "sweepBy", 10 }, { "oneA", 1500 }, { "oneS", 0.6f }, { "loudA", 650 }, { "loudR", 1800 }, { "spread", 1 }, { "chorus", 0.4f } } },
        { "Hollow Pad With a Hole", "Pads", with ({ { "wave1", pulse_ }, { "wave2", tri }, { "octave2", 3 }, { "type", lowHigh }, { "cutoff", 800 }, { "apart", 36 }, { "sweepBy", 0 }, { "loudA", 800 }, { "loudR", 1900 }, { "rate2", 0.12f } }, { { slow2, always, cutoffTo, 20 } }) },
        { "Breath of Noise", "Pads", with ({ { "level2", 0.3f }, { "noise", 0.55f }, { "type", band24_ }, { "cutoff", 900 }, { "track", 1 }, { "resonance", 0.6f }, { "sweepBy", 0 }, { "loudA", 1300 }, { "loudR", 2600 }, { "chorus", 0.5f } }, { { slow4, always, cutoffTo, 12 }, { slow3, always, noiseLevel, 20 } }) },
        { "Rust and Velvet", "Pads", with ({ { "fm4", 0.35f }, { "cutoff", 1200 }, { "drive", 0.5f }, { "loudA", 700 }, { "loudR", 1700 }, { "sweepBy", 6 } }, { { shapeTwo, always, fmNoise, 40 } }) },
        { "Three in a Ring", "Pads", with ({ { "wave1", sine }, { "wave2", sine }, { "wave3", sine }, { "level3", 0.7f }, { "semi3", 7 }, { "fm1", 0.45f }, { "fm2", 0.35f }, { "fm3", 0.3f }, { "cutoff", 6000 }, { "sweepBy", 0 }, { "loudA", 900 }, { "loudR", 2200 }, { "rate2", 0.17f } }, { { slow2, always, fm12, 25 }, { slow3, always, fm31, 20 } }) },
        { "Endless Eaves", "Pads", with ({ { "type", highLow }, { "cutoff", 700 }, { "apart", 44 }, { "sweepBy", 0 }, { "loudA", 1500 }, { "loudR", 3500 }, { "spread", 0.9f }, { "chorus", 0.5f }, { "oneLoop", 1 }, { "oneA", 3000 }, { "oneD", 4000 }, { "oneS", 0 } }, { { shapeOne, always, apartTo, -60 }, { shapeOne, always, level3, 60 } }) },
        { "Swarm at Dusk", "Pads", with ({ { "wave1", swarm }, { "wave2", swarm }, { "octave2", 1 }, { "cutoff", 1500 }, { "sweepBy", 8 }, { "loudA", 600 }, { "loudR", 1500 }, { "chorus", 0.3f } }, { { slow4, always, shape1, 50 }, { slow3, always, shape2, 50 } }) },
        { "Velvet Fifths", "Pads", { { "semi2", 7 }, { "fine2", 3 }, { "wave3", tri }, { "octave3", 1 }, { "level3", 0.6f }, { "cutoff", 1000 }, { "sweepBy", 12 }, { "oneA", 900 }, { "oneS", 0.5f }, { "loudA", 550 }, { "loudR", 1500 }, { "chorus", 0.55f } } },
        { "Tide Pools", "Pads", with ({ { "wave1", tri }, { "shape1", 0.2f }, { "wave2", organ }, { "type", bandBand }, { "cutoff", 1200 }, { "apart", 14 }, { "resonance", 0.4f }, { "sweepBy", 0 }, { "loudA", 1000 }, { "loudR", 2800 }, { "slow2", smooth }, { "rate2", 0.7f } }, { { slow2, always, cutoffTo, 25 }, { slow2, always, panTo, 40 } }) },
        // Strings and brass
        { "Hybrid Strings", "Strings", { { "shape1", 0.7f }, { "shape2", 0.3f }, { "octave3", 3 }, { "level3", 0.35f }, { "cutoff", 3200 }, { "sweepBy", 6 }, { "loudA", 180 }, { "loudR", 500 }, { "chorus", 0.6f }, { "vibrato", 4 } } },
        { "Dark String Section", "Strings", { { "octave2", 1 }, { "shape1", 0.75f }, { "cutoff", 1000 }, { "sweepBy", 8 }, { "oneA", 300 }, { "oneS", 0.7f }, { "loudA", 260 }, { "loudR", 650 }, { "chorus", 0.5f }, { "vibrato", 5 } } },
        { "Hybrid Brass", "Brass", { { "cutoff", 420 }, { "sweepBy", 44 }, { "oneA", 45 }, { "oneD", 700 }, { "oneS", 0.55f }, { "loudA", 20 }, { "loudR", 220 }, { "touchCut", 18 }, { "resonance", 0.1f }, { "chorus", 0.25f } } },
        { "Proud Brass", "Brass", with ({ { "level3", 0.6f }, { "octave3", 1 }, { "cutoff", 600 }, { "sweepBy", 46 }, { "oneA", 25 }, { "oneD", 450 }, { "oneS", 0.6f }, { "drive", 0.35f }, { "loudA", 8 }, { "loudR", 200 }, { "twoD", 90 }, { "twoS", 0 } }, { { shapeTwo, always, pitch2, -6 } }) },
        { "Soft Horns", "Brass", { { "wave1", tri }, { "shape1", 0.25f }, { "cutoff", 380 }, { "sweepBy", 26 }, { "oneA", 110 }, { "oneD", 900 }, { "oneS", 0.6f }, { "resonance", 0.05f }, { "loudA", 60 }, { "loudR", 300 }, { "level2", 0.5f } } },
        { "Synced Brass", "Brass", with ({ { "sync1", 0.12f }, { "cutoff", 900 }, { "sweepBy", 36 }, { "oneA", 30 }, { "oneD", 380 }, { "oneS", 0.4f }, { "loudA", 6 }, { "loudR", 180 }, { "chorus", 0.2f } }, { { shapeOne, always, sync1, 22 } }) },
        // Keys
        { "Hybrid Electric Keys", "Keys", with ({ { "wave1", sine }, { "wave2", sine }, { "octave1", 3 }, { "level1", 0.1f }, { "level2", 0.9f }, { "fm1", 0.2f }, { "cutoff", 7000 }, { "sweepBy", 0 }, { "loudA", 1 }, { "loudD", 2600 }, { "loudS", 0.1f }, { "loudR", 200 }, { "twoD", 700 }, { "touch", 0.7f }, { "chorus", 0.35f } }, { { shapeTwo, velocityIs, fm12, 45 } }) },
        { "Reedy Electric", "Keys", with ({ { "wave1", tri }, { "shape1", 0.15f }, { "wave2", pulse_ }, { "level2", 0.35f }, { "cutoff", 1500 }, { "sweepBy", 18 }, { "loudA", 1 }, { "loudD", 1900 }, { "loudS", 0.15f }, { "loudR", 130 }, { "drive", 0.4f }, { "rate2", 5.2f } }, { { slow2, always, loudTo, 20 } }) },
        { "Stab for the Small Hours", "Keys", { { "semi2", 7 }, { "semi3", 3 }, { "level3", 0.7f }, { "cutoff", 700 }, { "sweepBy", 40 }, { "oneD", 220 }, { "oneS", 0 }, { "loudD", 420 }, { "loudS", 0 }, { "loudR", 180 }, { "resonance", 0.3f }, { "chorus", 0.4f } } },
        { "Harpsi-Hybrid", "Keys", { { "wave1", pulse_ }, { "shape1", 0.12f }, { "wave2", pulse_ }, { "shape2", 0.2f }, { "octave2", 3 }, { "type", high12_ }, { "cutoff", 500 }, { "sweepBy", 0 }, { "loudA", 1 }, { "loudD", 1100 }, { "loudS", 0 }, { "loudR", 90 }, { "touch", 0.15f } } },
        { "Clav in a Tin", "Keys", { { "wave1", pulse_ }, { "shape1", 0.2f }, { "level2", 0 }, { "type", band12_ }, { "cutoff", 1300 }, { "resonance", 0.4f }, { "sweepBy", 26 }, { "oneD", 140 }, { "oneS", 0 }, { "touchCut", 30 }, { "loudA", 1 }, { "loudD", 900 }, { "loudS", 0.1f }, { "loudR", 60 } } },
        { "Row Organ", "Organs", with ({ { "wave1", organ }, { "wave2", organ }, { "octave2", 3 }, { "level2", 0.4f }, { "cutoff", 7000 }, { "sweepBy", 0 }, { "loudA", 3 }, { "loudS", 1 }, { "loudR", 50 }, { "touch", 0 }, { "touchCut", 0 }, { "chorus", 0.5f }, { "rate3", 0.8f } }, { { slow3, always, shape1, 15 } }) },
        { "Sixties Combo Organ", "Organs", { { "wave1", pulse_ }, { "wave2", pulse_ }, { "octave2", 3 }, { "fine2", 0 }, { "wave3", pulse_ }, { "octave3", 4 }, { "level3", 0.4f }, { "cutoff", 4800 }, { "resonance", 0 }, { "sweepBy", 0 }, { "loudA", 2 }, { "loudS", 1 }, { "loudR", 35 }, { "touch", 0 }, { "touchCut", 0 }, { "vibrato", 14 }, { "rate1", 6.4f }, { "drift", 0 } } },
        { "Glass Row Keys", "Keys", with ({ { "wave1", glass }, { "shape1", 0.2f }, { "wave2", sine }, { "cutoff", 9000 }, { "sweepBy", 0 }, { "loudA", 1 }, { "loudD", 2200 }, { "loudS", 0 }, { "loudR", 500 }, { "twoD", 500 }, { "chorus", 0.3f } }, { { shapeTwo, velocityIs, shape1, 70 } }) },
        // Leads
        { "Hybrid Lead", "Leads", { { "playing", 2 }, { "glide", 60 }, { "cutoff", 2200 }, { "resonance", 0.3f }, { "sweepBy", 20 }, { "loudR", 130 }, { "drive", 0.35f } } },
        { "Sync on a Wheel", "Leads", with ({ { "level2", 0 }, { "sync1", 0.2f }, { "playing", 2 }, { "glide", 40 }, { "cutoff", 8000 }, { "sweepBy", 0 }, { "wheelVibrato", 0 }, { "loudR", 120 }, { "vibrato", 8 } }, { { wheelIs, always, sync1, 70 }, { shapeTwo, always, sync1, 25 } }) },
        { "Screaming Pair", "Leads", { { "type", twoLows }, { "cutoff", 1600 }, { "apart", 19 }, { "resonance", 0.75f }, { "track", 1 }, { "distort", 0.45f }, { "playing", 2 }, { "glide", 70 }, { "sweepBy", 10 }, { "loudR", 140 } } },
        { "Square and Simple", "Leads", { { "wave1", pulse_ }, { "level2", 0 }, { "playing", 2 }, { "glide", 35 }, { "cutoff", 3500 }, { "sweepBy", 0 }, { "resonance", 0.05f }, { "vibrato", 10 }, { "rate1", 5.6f }, { "loudR", 90 } } },
        { "Talker Solo", "Leads", with ({ { "wave1", talker }, { "level2", 0 }, { "playing", 2 }, { "glide", 80 }, { "cutoff", 9000 }, { "sweepBy", 0 }, { "wheelVibrato", 0 }, { "twoA", 90 }, { "twoD", 400 }, { "twoS", 0.4f }, { "shape1", 0.1f } }, { { shapeTwo, always, shape1, 60 }, { wheelIs, always, shape1, 60 } }) },
        { "Bent Triangle Flute", "Leads", with ({ { "wave1", tri }, { "shape1", 0.4f }, { "level2", 0 }, { "noise", 0.25f }, { "colour", 0.5f }, { "cutoff", 1700 }, { "sweepBy", 0 }, { "playing", 2 }, { "glide", 50 }, { "loudA", 45 }, { "loudR", 160 }, { "vibrato", 9 } }, { { loudness, always, level3, 15 } }) },
        { "Detuned Hero", "Leads", { { "shape1", 0.95f }, { "shape2", 0.1f }, { "fine1", -12 }, { "fine2", 13 }, { "level3", 0.7f }, { "octave3", 1 }, { "playing", 1 }, { "cutoff", 6500 }, { "sweepBy", 12 }, { "chorus", 0.35f }, { "loudR", 200 } } },
        { "Ring Around the Solo", "Leads", with ({ { "wave1", sine }, { "wave2", tri }, { "semi2", 5 }, { "level1", 0.3f }, { "level2", 0.2f }, { "ring", 0.8f }, { "playing", 2 }, { "glide", 30 }, { "cutoff", 7000 }, { "sweepBy", 0 } }, { { wheelIs, always, pitch2, 29 } }) },
        { "Fifth-Stacked Lead", "Leads", { { "semi2", 7 }, { "fine2", 2 }, { "octave3", 3 }, { "level3", 0.45f }, { "playing", 2 }, { "glide", 45 }, { "cutoff", 2600 }, { "sweepBy", 24 }, { "oneD", 300 }, { "drive", 0.4f }, { "loudR", 150 } } },
        { "Animated Solo", "Leads", with ({ { "wave1", saw_ }, { "wave2", pulse_ }, { "playing", 2 }, { "glide", 55 }, { "cutoff", 1500 }, { "resonance", 0.4f }, { "sweepBy", 14 }, { "animateTime", 300 } }, { { animate1, always, pitch2, 29 }, { animate1, always, sync1, 30 }, { animate2, always, cutoffTo, 45 }, { animate2, slow1, loudTo, 50 } }) },
        { "Whistler", "Leads", { { "level1", 0 }, { "level2", 0 }, { "noise", 1 }, { "colour", 1 }, { "type", band12_ }, { "cutoff", 523 }, { "track", 1 }, { "resonance", 0.97f }, { "drive", 0.4f }, { "sweepBy", 0 }, { "touchCut", 0 }, { "playing", 2 }, { "glide", 90 }, { "loudA", 40 }, { "loudR", 200 } } },
        // Basses
        { "Hybrid Bass", "Basses", { { "octave1", 1 }, { "octave2", 1 }, { "cutoff", 260 }, { "sweepBy", 38 }, { "oneD", 260 }, { "oneS", 0.1f }, { "loudS", 0.7f }, { "loudR", 80 }, { "resonance", 0.3f }, { "drive", 0.4f }, { "spread", 0 }, { "playing", 1 } } },
        { "Rubber Pair", "Basses", { { "octave1", 1 }, { "wave1", pulse_ }, { "level2", 0 }, { "type", twoLows }, { "cutoff", 240 }, { "apart", 20 }, { "resonance", 0.65f }, { "sweepBy", 34 }, { "oneD", 180 }, { "oneS", 0 }, { "loudR", 70 }, { "spread", 0 }, { "playing", 1 } } },
        { "Growl From the Rows", "Basses", with ({ { "wave1", growl }, { "octave1", 1 }, { "wave2", sine }, { "octave2", 1 }, { "fine2", 0 }, { "cutoff", 2500 }, { "sweepBy", 0 }, { "drive", 0.5f }, { "spread", 0 }, { "playing", 2 }, { "slow2", turnTri }, { "rate2", 2 }, { "loudR", 90 } }, { { slow2, always, shape1, 50 }, { slow2, always, cutoffTo, 20 } }) },
        { "Yoi Yoi Bass", "Basses", with ({ { "wave1", yoi }, { "octave1", 1 }, { "wave2", tri }, { "octave2", 0 }, { "cutoff", 4000 }, { "sweepBy", 0 }, { "distort", 0.35f }, { "spread", 0 }, { "playing", 2 }, { "glide", 40 }, { "twoA", 120 }, { "twoD", 260 }, { "twoLoop", 1 }, { "loudR", 90 } }, { { shapeTwo, always, shape1, 80 } }) },
        { "FM Knock Bass", "Basses", with ({ { "wave1", sine }, { "wave2", sine }, { "octave1", 1 }, { "octave2", 1 }, { "level1", 0 }, { "level2", 1 }, { "fm1", 0.2f }, { "cutoff", 5000 }, { "sweepBy", 0 }, { "twoD", 110 }, { "loudD", 900 }, { "loudS", 0.4f }, { "loudR", 80 }, { "spread", 0 } }, { { shapeTwo, velocityIs, fm12, 65 } }) },
        { "Sub With Manners", "Basses", { { "wave1", sine }, { "octave1", 1 }, { "wave2", tri }, { "octave2", 1 }, { "level2", 0.35f }, { "cutoff", 800 }, { "sweepBy", 0 }, { "loudA", 4 }, { "loudR", 90 }, { "drive", 0.25f }, { "spread", 0 }, { "drift", 0 }, { "playing", 2 } } },
        { "Distorted Basement", "Basses", { { "octave1", 1 }, { "octave2", 0 }, { "cutoff", 500 }, { "sweepBy", 24 }, { "oneD", 400 }, { "resonance", 0.4f }, { "distort", 0.8f }, { "drive", 0.6f }, { "loudR", 90 }, { "spread", 0 }, { "playing", 1 } } },
        { "Acid Cousin", "Basses", { { "octave1", 1 }, { "level2", 0 }, { "cutoff", 220 }, { "resonance", 0.82f }, { "sweepBy", 40 }, { "touchCut", 24 }, { "oneD", 200 }, { "oneS", 0 }, { "loudR", 50 }, { "drive", 0.55f }, { "distort", 0.25f }, { "spread", 0 }, { "playing", 2 }, { "glide", 45 } } },
        { "Hollow Bass", "Basses", { { "wave1", pulse_ }, { "octave1", 1 }, { "wave2", pulse_ }, { "octave2", 2 }, { "level2", 0.4f }, { "type", highLow }, { "cutoff", 200 }, { "apart", 30 }, { "sweepBy", 10 }, { "loudD", 700 }, { "loudS", 0.5f }, { "loudR", 80 }, { "spread", 0 } } },
        { "Synced Slap", "Basses", with ({ { "octave1", 1 }, { "level2", 0 }, { "cutoff", 1200 }, { "sweepBy", 30 }, { "oneD", 120 }, { "oneS", 0 }, { "twoD", 160 }, { "loudD", 700 }, { "loudS", 0.35f }, { "loudR", 60 }, { "spread", 0 } }, { { shapeTwo, velocityIs, sync1, 60 } }) },
        // Plucks
        { "Hybrid Pluck", "Plucks", { { "cutoff", 400 }, { "sweepBy", 50 }, { "oneD", 170 }, { "oneS", 0 }, { "oneR", 170 }, { "loudD", 600 }, { "loudS", 0 }, { "loudR", 350 }, { "chorus", 0.35f } } },
        { "Pair of Tweezers", "Plucks", { { "wave1", pulse_ }, { "shape1", 0.3f }, { "type", twoBands }, { "cutoff", 900 }, { "apart", 26 }, { "resonance", 0.6f }, { "sweepBy", 30 }, { "oneD", 130 }, { "oneS", 0 }, { "loudD", 500 }, { "loudS", 0 }, { "loudR", 300 } } },
        { "Kalimba by Numbers", "Plucks", with ({ { "wave1", sine }, { "octave1", 4 }, { "semi1", 4 }, { "level1", 0 }, { "wave2", sine }, { "level2", 1 }, { "cutoff", 9000 }, { "sweepBy", 0 }, { "twoD", 60 }, { "loudA", 1 }, { "loudD", 800 }, { "loudS", 0 }, { "loudR", 500 }, { "touch", 0.6f } }, { { shapeTwo, velocityIs, fm12, 60 } }) },
        { "Noise-Bitten String", "Plucks", with ({ { "wave1", tri }, { "shape1", 0.05f }, { "level2", 0 }, { "cutoff", 1500 }, { "sweepBy", 24 }, { "oneD", 350 }, { "oneS", 0 }, { "twoD", 30 }, { "loudA", 1 }, { "loudD", 1300 }, { "loudS", 0 }, { "loudR", 400 } }, { { shapeTwo, always, noiseLevel, 80 }, { shapeTwo, always, fmNoise, 80 } }) },
        { "Harp of Rows", "Plucks", with ({ { "wave1", glass }, { "wave2", organ }, { "octave2", 1 }, { "level2", 0.5f }, { "shape1", 0.7f }, { "cutoff", 2400 }, { "sweepBy", 22 }, { "oneD", 500 }, { "oneS", 0 }, { "loudA", 1 }, { "loudD", 1700 }, { "loudS", 0 }, { "loudR", 1200 }, { "spread", 0.8f } }, { { luckIs, always, shape1, 25 }, { luckIs, always, panTo, 50 } }) },
        { "Muted Dots", "Plucks", { { "wave1", pulse_ }, { "level2", 0 }, { "cutoff", 350 }, { "sweepBy", 26 }, { "oneD", 60 }, { "oneS", 0 }, { "loudD", 130 }, { "loudS", 0 }, { "loudR", 90 }, { "resonance", 0.2f }, { "touchCut", 24 } } },
        { "Upside-Down Pluck", "Plucks", { { "type", high24_ }, { "cutoff", 3000 }, { "sweepBy", -60 }, { "oneD", 260 }, { "oneS", 0 }, { "loudD", 700 }, { "loudS", 0 }, { "loudR", 300 }, { "resonance", 0.35f }, { "chorus", 0.3f } } },
        // Bells
        { "Bells That Bend", "Bells", with ({ { "wave1", sine }, { "wave2", sine }, { "semi1", 5 }, { "octave1", 3 }, { "fine1", 37 }, { "level1", 0 }, { "level2", 1 }, { "fm1", 0.35f }, { "cutoff", 12000 }, { "sweepBy", 0 }, { "loudA", 1 }, { "loudD", 3500 }, { "loudS", 0 }, { "loudR", 2500 }, { "twoD", 1800 } }, { { shapeTwo, always, fm12, 30 } }) },
        { "Ring-Struck", "Bells", { { "wave1", sine }, { "wave2", sine }, { "octave1", 3 }, { "semi1", 6 }, { "semi2", 1 }, { "level1", 0 }, { "level2", 0.25f }, { "ring", 0.9f }, { "cutoff", 14000 }, { "sweepBy", 0 }, { "loudA", 1 }, { "loudD", 2400 }, { "loudS", 0 }, { "loudR", 1800 } } },
        { "Music Box of Rows", "Bells", with ({ { "wave1", glass }, { "octave1", 4 }, { "level1", 0.5f }, { "wave2", sine }, { "octave2", 3 }, { "level2", 0.7f }, { "cutoff", 11000 }, { "sweepBy", 0 }, { "loudA", 1 }, { "loudD", 1100 }, { "loudS", 0 }, { "loudR", 900 }, { "twoD", 150 } }, { { shapeTwo, always, shape1, 60 } }) },
        { "Dark Bell Tower", "Bells", { { "wave1", sine }, { "wave2", sine }, { "wave3", sine }, { "octave1", 1 }, { "semi2", 3 }, { "octave3", 3 }, { "semi3", 7 }, { "level1", 0.8f }, { "level2", 0.5f }, { "level3", 0.35f }, { "fm2", 0.4f }, { "fm3", 0.2f }, { "cutoff", 5000 }, { "sweepBy", 0 }, { "loudA", 2 }, { "loudD", 6000 }, { "loudS", 0 }, { "loudR", 4500 } } },
        // Percussion
        { "Hybrid Tom", "Percussion", with ({ { "wave1", sine }, { "level2", 0 }, { "octave1", 1 }, { "twoD", 90 }, { "noise", 0.2f }, { "colour", 0.3f }, { "cutoff", 2500 }, { "sweepBy", 0 }, { "loudA", 1 }, { "loudD", 420 }, { "loudS", 0 }, { "loudR", 300 }, { "drive", 0.4f } }, { { shapeTwo, always, pitchAll, 60 } }) },
        { "Clang of the Anvil", "Percussion", { { "wave1", pulse_ }, { "wave2", pulse_ }, { "semi2", 6 }, { "fine2", 41 }, { "octave2", 3 }, { "level1", 0.2f }, { "level2", 0.2f }, { "ring", 1 }, { "type", high12_ }, { "cutoff", 1500 }, { "sweepBy", 0 }, { "loudA", 1 }, { "loudD", 700 }, { "loudS", 0 }, { "loudR", 600 } } },
        { "Snap and Air", "Percussion", { { "level1", 0.3f }, { "level2", 0 }, { "noise", 1 }, { "colour", 1 }, { "type", band12_ }, { "cutoff", 1800 }, { "resonance", 0.3f }, { "sweepBy", 30 }, { "oneD", 60 }, { "oneS", 0 }, { "loudA", 1 }, { "loudD", 220 }, { "loudS", 0 }, { "loudR", 200 } } },
        { "Tuned Woodblock", "Percussion", { { "level1", 0 }, { "level2", 0 }, { "wave3", tri }, { "level3", 1 }, { "noise", 0.9f }, { "colour", 1 }, { "drive", 0.4f }, { "type", bandBand }, { "cutoff", 1046 }, { "track", 1 }, { "apart", 7 }, { "resonance", 0.85f }, { "sweepBy", 0 }, { "loudA", 0.5f }, { "loudD", 160 }, { "loudS", 0 }, { "loudR", 140 } } },
        // Movement
        { "Marching Filters", "Movement", with ({ { "type", twoLows }, { "resonance", 0.6f }, { "cutoff", 700 }, { "sweepBy", 0 }, { "slow3", sq }, { "rate3", 4 }, { "loudR", 300 } }, { { slow3, always, apartTo, 60 }, { slow3, always, cutoffTo, 12 } }) },
        { "Round and Round", "Movement", with ({ { "oneLoop", 1 }, { "oneA", 2 }, { "oneD", 230 }, { "oneS", 0 }, { "cutoff", 450 }, { "sweepBy", 44 }, { "resonance", 0.35f }, { "loudR", 300 }, { "twoLoop", 1 }, { "twoA", 700 }, { "twoD", 900 } }, { { shapeTwo, always, shape1, 50 } }) },
        { "Chance Stairs", "Movement", with ({ { "slow3", chance }, { "rate3", 8 }, { "cutoff", 900 }, { "resonance", 0.7f }, { "sweepBy", 0 }, { "loudR", 400 }, { "chorus", 0.3f } }, { { slow3, always, cutoffTo, 45 } }) },
        { "Gated by Four", "Movement", with ({ { "shape1", 0.9f }, { "slow3", sq }, { "rate3", 8 }, { "cutoff", 4000 }, { "sweepBy", 0 }, { "loudA", 20 }, { "loudR", 500 }, { "chorus", 0.4f } }, { { slow3, always, loudTo, 100 } }) },
        { "Rows on Rails", "Movement", with ({ { "wave1", machine }, { "wave2", sweep }, { "slow3", up }, { "rate3", 1 }, { "slow4", turnTri }, { "rate4", 0.5f }, { "cutoff", 5000 }, { "sweepBy", 0 }, { "loudA", 30 }, { "loudR", 500 }, { "spread", 0.8f } }, { { slow3, always, shape1, 50 }, { slow4, always, shape2, 50 } }) },
        { "Helicopter Garden", "Movement", with ({ { "wave1", tri }, { "noise", 0.3f }, { "slow3", down }, { "rate3", 11 }, { "slow4", turnSine }, { "rate4", 0.2f }, { "cutoff", 1600 }, { "sweepBy", 0 }, { "loudA", 300 }, { "loudR", 900 } }, { { slow3, always, loudTo, 60 }, { slow4, always, cutoffTo, 25 }, { slow4, always, panTo, 60 } }) },
        { "Push and Pull", "Movement", with ({ { "fm1", 0.2f }, { "wave1", sine }, { "wave2", saw_ }, { "slow3", turnSine }, { "rate3", 0.5f }, { "cutoff", 3000 }, { "sweepBy", 0 }, { "loudA", 100 }, { "loudR", 700 } }, { { slow3, always, fm12, 50 }, { slow3, always, driveTo, 50 }, { slow3, always, cutoffTo, -20 } }) },
        { "Accelerando", "Movement", with ({ { "slow1", down }, { "rate1", 1 }, { "cutoff", 1800 }, { "sweepBy", 0 }, { "twoA", 5000 }, { "twoS", 1 }, { "loudA", 10 }, { "loudR", 600 }, { "wheelVibrato", 0 }, { "resonance", 0.4f } }, { { shapeTwo, always, rate1, 95 }, { slow1, always, cutoffTo, 30 }, { slow1, always, loudTo, 40 } }) },
        // Voices
        { "Throat of the Machine", "Voices", with ({ { "wave1", throat }, { "wave2", throat }, { "octave2", 1 }, { "level2", 0.5f }, { "cutoff", 5000 }, { "sweepBy", 0 }, { "loudA", 70 }, { "loudR", 300 }, { "slow2", smooth }, { "rate2", 1.6f }, { "vibrato", 7 } }, { { slow2, always, shape1, 50 }, { slow2, always, shape2, 35 } }) },
        { "Formant Friends", "Voices", with ({ { "wave1", pulse_ }, { "shape1", 0.15f }, { "level2", 0.4f }, { "type", twoBands }, { "cutoff", 900 }, { "apart", 10 }, { "track", 0 }, { "touchCut", 0 }, { "resonance", 0.75f }, { "sweepBy", 0 }, { "loudA", 80 }, { "loudR", 350 }, { "chorus", 0.4f }, { "vibrato", 10 }, { "rate2", 0.35f } }, { { slow2, always, apartTo, 30 } }) },
        { "Talking Rows", "Voices", with ({ { "wave1", fmTalk }, { "wave2", choir }, { "level2", 0.6f }, { "cutoff", 6000 }, { "sweepBy", 0 }, { "twoLoop", 1 }, { "twoA", 350 }, { "twoD", 500 }, { "loudA", 40 }, { "loudR", 300 } }, { { shapeTwo, always, shape1, 90 }, { shapeTwo, always, shape2, -40 } }) },
        // Reeds, pipes
        { "Reed With a Cold", "Reeds and pipes", with ({ { "wave1", pulse_ }, { "shape1", 0.25f }, { "level2", 0 }, { "noise", 0.15f }, { "type", band12_ }, { "cutoff", 1200 }, { "resonance", 0.25f }, { "sweepBy", 8 }, { "loudA", 35 }, { "loudR", 110 }, { "playing", 2 }, { "vibrato", 8 } }, { { loudness, always, shape1, 10 } }) },
        { "Pan Pipes in Theory", "Reeds and pipes", with ({ { "wave1", sine }, { "level2", 0 }, { "noise", 0.4f }, { "type", band12_ }, { "cutoff", 523 }, { "track", 1 }, { "resonance", 0.7f }, { "sweepBy", 0 }, { "touchCut", 0 }, { "loudA", 25 }, { "loudD", 300 }, { "loudS", 0.6f }, { "loudR", 180 }, { "twoD", 70 } }, { { shapeTwo, always, noiseLevel, 50 } }) },
        // Effects
        { "Alarm in the Rows", "Effects", with ({ { "wave1", sweep }, { "slow3", sq }, { "rate3", 3 }, { "cutoff", 6000 }, { "sweepBy", 0 }, { "loudR", 200 } }, { { slow3, always, pitchAll, 15 }, { slow3, always, shape1, 50 } }) },
        { "Wind Between Buildings", "Effects", with ({ { "level1", 0 }, { "level2", 0 }, { "noise", 1 }, { "colour", 0.7f }, { "type", twoBands }, { "cutoff", 700 }, { "apart", 12 }, { "resonance", 0.85f }, { "sweepBy", 0 }, { "loudA", 1500 }, { "loudR", 2500 }, { "slow3", smooth }, { "rate3", 0.5f }, { "slow4", smooth }, { "rate4", 0.33f } }, { { slow3, always, cutoffTo, 25 }, { slow4, always, apartTo, 60 } }) },
        { "Descending Craft", "Effects", with ({ { "fm3", 0.5f }, { "fm1", 0.4f }, { "level3", 0.5f }, { "twoA", 1 }, { "twoD", 5000 }, { "cutoff", 5000 }, { "sweepBy", 0 }, { "loudR", 1500 }, { "chorus", 0.6f }, { "rate2", 7 } }, { { shapeTwo, always, pitchAll, 90 }, { slow2, always, pitchAll, 6 } }) },
        { "Static Between Stations", "Effects", with ({ { "wave1", sine }, { "level2", 0 }, { "noise", 0.6f }, { "slow3", chance }, { "rate3", 14 }, { "slow4", chance }, { "rate4", 5 }, { "cutoff", 2500 }, { "resonance", 0.6f }, { "sweepBy", 0 }, { "loudR", 300 } }, { { slow3, always, noiseLevel, 80 }, { slow4, always, pitch1, 60 }, { slow3, always, cutoffTo, 40 } }) },
        { "Self-Playing Laser", "Effects", with ({ { "level2", 0 }, { "sync1", 0.4f }, { "twoLoop", 1 }, { "twoA", 1 }, { "twoD", 180 }, { "cutoff", 9000 }, { "sweepBy", 0 }, { "loudR", 400 } }, { { shapeTwo, always, pitchAll, 80 }, { shapeTwo, always, sync1, 50 } }) },
        { "Engine Room", "Effects", with ({ { "octave1", 0 }, { "octave2", 0 }, { "wave2", pulse_ }, { "noise", 0.35f }, { "colour", 0.25f }, { "distort", 0.6f }, { "cutoff", 700 }, { "resonance", 0.5f }, { "sweepBy", 0 }, { "loudA", 500 }, { "loudR", 1200 }, { "slow3", turnTri }, { "rate3", 9 } }, { { slow3, always, loudTo, 35 }, { slow3, always, cutoffTo, 10 } }) },
        // More of what is played most
        { "Morning Commute", "Keys", { { "wave1", pulse_ }, { "shape1", 0.35f }, { "octave2", 3 }, { "level2", 0.35f }, { "cutoff", 1300 }, { "sweepBy", 26 }, { "oneD", 700 }, { "oneS", 0.2f }, { "loudD", 1500 }, { "loudS", 0.45f }, { "loudR", 280 }, { "chorus", 0.6f } } },
        { "Eighties Poly Stab", "Brass", { { "shape1", 0.9f }, { "level3", 0.5f }, { "octave3", 3 }, { "cutoff", 1100 }, { "sweepBy", 34 }, { "oneD", 260 }, { "oneS", 0.25f }, { "loudD", 500 }, { "loudS", 0.5f }, { "loudR", 160 }, { "chorus", 0.55f }, { "spread", 0.8f } } },
        { "Overcast", "Pads", with ({ { "wave1", tri }, { "wave2", tri }, { "octave2", 1 }, { "noise", 0.25f }, { "colour", 0.35f }, { "type", low12_ }, { "cutoff", 900 }, { "sweepBy", 0 }, { "loudA", 1200 }, { "loudR", 2400 }, { "chorus", 0.7f } }, { { slow4, always, cutoffTo, 10 } }) },
        { "Two Highs and a Hope", "Pads", with ({ { "shape1", 0.8f }, { "type", twoHighs }, { "cutoff", 1200 }, { "apart", 30 }, { "resonance", 0.5f }, { "sweepBy", 0 }, { "loudA", 800 }, { "loudR", 2200 }, { "spread", 1 }, { "chorus", 0.4f }, { "rate2", 0.15f } }, { { slow2, always, cutoffTo, 18 }, { slow2, always, panTo, 30 } }) },
        { "Pressure Strings", "Strings", with ({ { "shape1", 0.6f }, { "wave2", pulse_ }, { "shape2", 0.4f }, { "cutoff", 1400 }, { "sweepBy", 10 }, { "oneA", 500 }, { "oneS", 0.7f }, { "loudA", 350 }, { "loudR", 700 }, { "chorus", 0.35f } }, { { pressing, always, cutoffTo, 35 }, { pressing, always, level3, 60 }, { slow2, always, shape2, 20 } }) },
        { "Bowed Metal", "Strings", with ({ { "wave1", sine }, { "wave2", saw_ }, { "semi1", 7 }, { "fine1", 20 }, { "level1", 0.2f }, { "fm1", 0.4f }, { "type", band12_ }, { "cutoff", 1500 }, { "resonance", 0.3f }, { "sweepBy", 0 }, { "loudA", 400 }, { "loudR", 900 }, { "vibrato", 9 }, { "twoA", 900 }, { "twoS", 1 } }, { { shapeTwo, always, fm12, 25 } }) },
        { "Drifting Off", "Pads", { { "drift", 1 }, { "shape1", 0.6f }, { "cutoff", 1300 }, { "resonance", 0.25f }, { "sweepBy", 10 }, { "oneA", 1200 }, { "oneS", 0.3f }, { "loudA", 450 }, { "loudR", 1500 }, { "chorus", 0.3f }, { "spread", 0.8f } } },
        { "Tight Sequence", "Plucks", { { "level2", 0.6f }, { "octave2", 1 }, { "cutoff", 320 }, { "resonance", 0.45f }, { "sweepBy", 36 }, { "oneD", 100 }, { "oneS", 0.05f }, { "loudD", 260 }, { "loudS", 0.1f }, { "loudR", 60 }, { "drive", 0.3f }, { "spread", 0.1f } } },
        { "Sleepwalker's Piano", "Keys", with ({ { "wave1", tri }, { "shape1", 0.12f }, { "wave2", sine }, { "octave2", 3 }, { "level2", 0.35f }, { "cutoff", 1100 }, { "sweepBy", 30 }, { "oneD", 1200 }, { "oneS", 0 }, { "touchCut", 26 }, { "loudA", 1 }, { "loudD", 3200 }, { "loudS", 0 }, { "loudR", 260 }, { "twoD", 25 }, { "touch", 0.7f } }, { { shapeTwo, velocityIs, noiseLevel, 45 } }) },
        { "Cathedral of Triangles", "Organs", { { "wave1", tri }, { "wave2", tri }, { "octave2", 4 }, { "level2", 0.35f }, { "wave3", tri }, { "octave3", 3 }, { "semi3", 7 }, { "level3", 0.4f }, { "cutoff", 9000 }, { "sweepBy", 0 }, { "loudA", 40 }, { "loudS", 1 }, { "loudR", 700 }, { "touch", 0 }, { "touchCut", 0 }, { "chorus", 0.3f } } },
        { "Snarling Fifth", "Leads", { { "wave1", pulse_ }, { "shape1", 0.3f }, { "semi2", -5 }, { "fine2", 0 }, { "fm1", 0.3f }, { "distort", 0.6f }, { "playing", 1 }, { "cutoff", 1900 }, { "sweepBy", 22 }, { "resonance", 0.35f }, { "loudR", 130 } } },
        { "Lead in a Bottle", "Leads", { { "type", bandBand }, { "cutoff", 900 }, { "apart", 5 }, { "track", 0.8f }, { "resonance", 0.6f }, { "sweepBy", 12 }, { "playing", 2 }, { "glide", 65 }, { "loudA", 8 }, { "loudR", 170 }, { "vibrato", 9 } } },
        { "Wobble in Triplets", "Basses", with ({ { "octave1", 1 }, { "octave2", 1 }, { "fine2", 14 }, { "cutoff", 350 }, { "resonance", 0.55f }, { "sweepBy", 0 }, { "drive", 0.55f }, { "slow3", turnSine }, { "rate3", 6 }, { "spread", 0 }, { "playing", 2 }, { "loudR", 100 } }, { { slow3, always, cutoffTo, 32 }, { wheelIs, slow3, cutoffTo, 25 } }) },
        { "Zither Under Glass", "Plucks", with ({ { "wave1", saw_ }, { "octave1", 3 }, { "level1", 0.5f }, { "wave2", glass }, { "type", lowHigh }, { "cutoff", 1500 }, { "apart", 40 }, { "resonance", 0.3f }, { "sweepBy", 18 }, { "oneD", 700 }, { "oneS", 0 }, { "loudA", 1 }, { "loudD", 2000 }, { "loudS", 0 }, { "loudR", 900 } }, { { slow1, loudness, pitchAll, 1 } }) },
        { "Submarine Chimes", "Bells", with ({ { "wave1", tri }, { "octave1", 3 }, { "wave2", sine }, { "octave2", 3 }, { "semi2", 2 }, { "fine2", 45 }, { "level2", 0.4f }, { "fm1", 0.3f }, { "type", twoLows }, { "cutoff", 1400 }, { "apart", 30 }, { "resonance", 0.7f }, { "sweepBy", 0 }, { "loudA", 3 }, { "loudD", 2600 }, { "loudS", 0 }, { "loudR", 2400 }, { "chorus", 0.6f } }, { { slow3, always, apartTo, 40 } }) },
        { "Tape Left in the Sun", "Pads", with ({ { "wave1", organ }, { "wave2", saw_ }, { "level2", 0.4f }, { "cutoff", 1600 }, { "sweepBy", 0 }, { "slow3", smooth }, { "rate3", 0.9f }, { "drift", 0.7f }, { "loudA", 300 }, { "loudR", 900 }, { "drive", 0.4f }, { "chorus", 0.4f } }, { { slow3, always, pitchAll, 2 }, { slow3, always, cutoffTo, 8 }, { slow3, always, loudTo, 15 } }) },
        { "Twelve Ways to Say Ah", "Voices", with ({ { "wave1", choir }, { "wave2", talker }, { "level2", 0.5f }, { "fine2", 11 }, { "type", low12_ }, { "cutoff", 2600 }, { "sweepBy", 0 }, { "loudA", 160 }, { "loudR", 600 }, { "chorus", 0.7f }, { "spread", 0.9f }, { "vibrato", 11 } }, { { luckIs, always, shape1, 45 }, { luckIs, always, shape2, -45 }, { luckIs, always, pitch2, 0.4f } }) },
    };
    return sounds;
}

} // namespace ek
