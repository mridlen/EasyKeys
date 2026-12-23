#include "Later.h"
#include "VoiceParts.h"

namespace ek
{
namespace
{
using namespace parts;
constexpr int numLayers = 3, numSlots = 5, numFuns = 4;

enum Kind { pass, sineOsc, sawOsc, pulseOsc, morphOsc, syncOsc, bentOsc, noiseOsc, low6, low12, low24, high12, band, notch, bell, phaser, drive_, waves, wrap, stairs, rectify, mix, ring_, gain_, greater, numKinds };
struct KindInfo { const char *name, *main, *second; };
const KindInfo kinds[] {
    { "Nothing", "", "" },
    { "+ Sine", "loud", "pitch" }, { "+ Saw", "loud", "pitch" }, { "+ Pulse", "width", "pitch" }, { "+ Morphing wave", "shape", "pitch" }, { "+ Synced saw", "sync", "pitch" }, { "Bent sine", "bent", "pitch" }, { "+ Noise", "loud", "colour" },
    { "Low 6 dB", "cutoff", "drive" }, { "Low 12 dB", "cutoff", "resonance" }, { "Low 24 dB", "cutoff", "resonance" }, { "High 12 dB", "cutoff", "resonance" }, { "Band", "middle", "resonance" }, { "Notch", "middle", "narrow" }, { "Bell", "middle", "gain" }, { "Phaser", "middle", "round" },
    { "Drive", "much", "lean" }, { "Shaper", "much", "lean" }, { "Wrap", "much", "lean" }, { "Stairs", "much", "blend" }, { "Rectify", "much", "" },
    { "Mix two", "balance", "gain" }, { "Ring two", "much", "gain" }, { "Gain", "gain", "" }, { "Higher of two", "much", "gain" } };
static_assert (std::size (kinds) == (size_t) numKinds);
bool isTone (int k) { return k >= sineOsc && k <= bentOsc; }
bool isFilter (int k) { return k >= low6 && k <= phaser; }

/** Who hears whom: for each block the two it takes in (0: none, 1 to 5: a block), and which go out. */
struct Wiring { const char* name; int in[numSlots][2]; bool out[numSlots]; };
const Wiring wirings[] {
    { "In a row",                 { { 0, 0 }, { 1, 0 }, { 2, 0 }, { 3, 0 }, { 4, 0 } }, { false, false, false, false, true } },
    { "Two meet at the third",    { { 0, 0 }, { 0, 0 }, { 1, 2 }, { 3, 0 }, { 4, 0 } }, { false, false, false, false, true } },
    { "Two meet at the fourth",   { { 0, 0 }, { 1, 0 }, { 0, 0 }, { 2, 3 }, { 4, 0 } }, { false, false, false, false, true } },
    { "Two meet at the last",     { { 0, 0 }, { 1, 0 }, { 0, 0 }, { 3, 0 }, { 2, 4 } }, { false, false, false, false, true } },
    { "Three meet in turn",       { { 0, 0 }, { 0, 0 }, { 1, 2 }, { 0, 0 }, { 3, 4 } }, { false, false, false, false, true } },
    { "One parts into two rows",  { { 0, 0 }, { 1, 0 }, { 2, 0 }, { 1, 0 }, { 4, 0 } }, { false, false, true, false, true } },
    { "Two rows",                 { { 0, 0 }, { 1, 0 }, { 2, 0 }, { 0, 0 }, { 4, 0 } }, { false, false, true, false, true } },
    { "Meets itself later",       { { 0, 0 }, { 1, 0 }, { 2, 0 }, { 3, 1 }, { 4, 0 } }, { false, false, false, false, true } },
    { "Parts and meets",          { { 0, 0 }, { 1, 0 }, { 1, 0 }, { 2, 3 }, { 4, 0 } }, { false, false, false, false, true } },
    { "Two meet, then part",      { { 0, 0 }, { 0, 0 }, { 1, 2 }, { 3, 0 }, { 3, 0 } }, { false, false, false, true, true } },
    { "The long way and the short", { { 0, 0 }, { 1, 0 }, { 2, 0 }, { 3, 0 }, { 4, 1 } }, { false, false, false, false, true } },
    { "Two that share",           { { 0, 0 }, { 0, 0 }, { 1, 2 }, { 1, 0 }, { 3, 4 } }, { false, false, false, false, true } } };
constexpr int numWirings = (int) std::size (wirings);
static_assert (numWirings == 12);

enum Source { never, always, loudness, shapeOne, shapeTwo, slow1, slow2, wheelIs, pressing, velocityIs, keyIs, luckIs, fun1, fun2, fun3, fun4, numSources };
juce::StringArray sourceNames() { return { "Off", "Always", "Loudness", "Shape 1", "Shape 2", "Slow 1", "Slow 2", "Wheel", "Pressure", "Velocity", "Key", "Chance", "Sum 1", "Sum 2", "Sum 3", "Sum 4" }; }
enum Fun { average, difference, times_, higher, lower, distance, sampled, folds, lags };
juce::StringArray funNames() { return { "Halfway", "First less second", "Multiplied", "The higher", "The lower", "How far apart", "First, caught as second rises", "Folded together", "First, slowed by second" }; }

float pitchOf (float second) { return std::round ((second - 0.5f) * 72.0f); }
float cutOf (float main) { return 20.0f * std::pow (1000.0f, main); }

/** In the style of the virtual analog side of the Kurzweils: three layers, each with a wiring that is picked and five blocks
    that are filled with waves, filters, shapers and ways to join two; a layer may go through the next one; and the controls
    may be joined two by two before they move anything. */
class Blocks final : public PolyModule
{
public:
    Blocks() : PolyModule ({ "blocks", "Block Synth", "Layers of waves, filters and shapers in a wiring you pick", 0xff7fc9a0, true, "Blocks" })
    {
        juce::StringArray wires, names; for (const auto& w : wirings) wires.add (w.name); for (const auto& k : kinds) names.add (k.name);
        for (int l = 0; l < numLayers; ++l)
        {
            auto& y = layer[l]; const auto n = "Layer " + juce::String (l + 1) + " ";
            const auto id = [l] (const char* s) { return idOf (s, l + 1); };
            y.wiring = &add (Param::choice (id ("wiring"), n + "wiring", wires, 0));
            y.level = &add (Param::percent (id ("level"), n + "level", l == 0 ? 0.8f : 0.0f));
            y.goes = &add (Param::choice (id ("goes"), n + "goes", l == numLayers - 1 ? juce::StringArray { "Out", "Out, turned over" } : juce::StringArray { "Out", "Into the next" }, 0));
            y.octave = &add (Param::choice (id ("octave"), n + "octave", { "-2", "-1", "0", "+1", "+2" }, 2));
            y.semi = &add (Param::linear (id ("semi"), n + "semitones", -12.0f, 12.0f, 0.0f, "st"));
            y.fine = &add (Param::linear (id ("fine"), n + "fine", -100.0f, 100.0f, 0.0f, "ct"));
            y.pan = &add (Param::linear (id ("pan"), n + "pan", -100.0f, 100.0f, 0.0f, "%"));
            y.touch = &add (Param::linear (id ("touch"), n + "touch", -100.0f, 100.0f, 40.0f, "%")); // below nothing: heard when played softly
            y.follow = &add (Param::percent (id ("follow"), n + "filters follow keys", 0.4f));
            y.pitchFrom = &add (Param::choice (id ("pitchFrom"), n + "pitch from", sourceNames(), never));
            y.pitchBy = &add (Param::linear (id ("pitchBy"), n + "pitch by", -48.0f, 48.0f, 0.0f, "st", 1));
            const float usual[] { 3, 900, 0.8f, 200 };
            y.adsr[0] = &add (Param::logarithmic (id ("attack"), n + "attack", 0.5f, 12000.0f, usual[0], "ms"));
            y.adsr[1] = &add (Param::logarithmic (id ("decay"), n + "decay", 2.0f, 20000.0f, usual[1], "ms"));
            y.adsr[2] = &add (Param::percent (id ("sustain"), n + "sustain", usual[2]));
            y.adsr[3] = &add (Param::logarithmic (id ("release"), n + "release", 2.0f, 20000.0f, usual[3], "ms"));
            for (int b = 0; b < numSlots; ++b)
            {
                auto& s = y.slot[b]; const auto m = n + "block " + juce::String (b + 1) + " ";
                const auto at = [l, b] (const char* t) { return idOf (t, (l + 1) * 10 + b + 1); };
                const auto isWave = l == 0 && b == 0, cuts = l == 0 && b == 1;
                s.kind = &add (Param::choice (at ("kind"), m + "kind", names, isWave ? sawOsc : cuts ? low24 : pass));
                s.main = &add (Param::percent (at ("main"), m + "main", isWave ? 0.8f : 0.5f));
                s.second = &add (Param::percent (at ("second"), m + "second", cuts ? 0.2f : 0.5f));
                s.from = &add (Param::choice (at ("from"), m + "moved by", sourceNames(), cuts ? shapeOne : never));
                s.by = &add (Param::linear (at ("by"), m + "by", -100.0f, 100.0f, cuts ? 25.0f : 0.0f, "%"));
            }
        }
        const char* const names2[] { "one", "two" };
        for (int e = 0; e < 2; ++e)
        {
            const juce::String id (names2[e]), n ("Shape " + juce::String (e + 1));
            shapes[e][0] = &add (Param::logarithmic (id + "A", n + " attack", 0.5f, 12000.0f, 2.0f, "ms"));
            shapes[e][1] = &add (Param::logarithmic (id + "D", n + " decay", 2.0f, 20000.0f, e == 0 ? 500.0f : 150.0f, "ms"));
            shapes[e][2] = &add (Param::percent (id + "S", n + " sustain", e == 0 ? 0.2f : 0.0f));
            shapes[e][3] = &add (Param::logarithmic (id + "R", n + " release", 2.0f, 20000.0f, 250.0f, "ms"));
            shapeRound[e] = &add (Param::toggle (id + "Loop", n + " goes round", false));
            rates[e] = &add (Param::logarithmic (idOf ("rate", e + 1), "Slow " + juce::String (e + 1) + " speed", 0.02f, 60.0f, e == 0 ? 5.0f : 0.4f, "Hz"));
            slowShape[e] = &add (Param::choice (idOf ("slow", e + 1), "Slow " + juce::String (e + 1) + " wave", slowWaves(), 0));
        }
        for (int i = 0; i < numFuns; ++i)
        {
            const auto n = "Sum " + juce::String (i + 1) + " ";
            funs[i].a = &add (Param::choice (idOf ("sumA", i + 1), n + "first", sourceNames(), never));
            funs[i].b = &add (Param::choice (idOf ("sumB", i + 1), n + "second", sourceNames(), never));
            funs[i].how = &add (Param::choice (idOf ("sum", i + 1), n + "how", funNames(), i == 0 ? average : times_));
            funs[i].by = &add (Param::linear (idOf ("sumBy", i + 1), n + "times", -4.0f, 4.0f, 1.0f, "x", 2));
        }
        vibrato = &add (Param::linear ("vibrato", "Vibrato", 0.0f, 100.0f, 0.0f, "ct"));
        wheelVibrato = &add (Param::linear ("wheelVibrato", "By the wheel", 0.0f, 100.0f, 30.0f, "ct"));
        playing = &add (Param::choice ("playing", "Keys", { "Many", "One", "One, smooth" }, 0));
        glide = &add (Param::linear ("glide", "Glide", 0.0f, 3000.0f, 0.0f, "ms"));
        bendRange = &add (Param::linear ("bendRange", "Bend", 0.0f, 24.0f, 2.0f, "st"));
        drift = &add (Param::percent ("drift", "Drift", 0.2f));
        spread = &add (Param::percent ("spread", "Spread", 0.3f));
        volume = &add (Param::linear ("volume", "Volume", -24.0f, 24.0f, 0.0f, "dB", 1));
    }

    std::vector<Page> panel() override
    {
        std::vector<Page> pages;
        for (int l = 0; l < numLayers; ++l)
        {
            const auto id = [l] (const char* s) { return juce::String (idOf (s, l + 1)); };
            Graph g;
            g.type = Graph::Type::picture;
            g.watched.add (id ("wiring"));
            for (int b = 0; b < numSlots; ++b) for (auto* p : { layer[l].slot[b].kind, layer[l].slot[b].main, layer[l].slot[b].second }) g.watched.add (p->spec.id);
            g.picture = [this, l] (juce::Graphics& to, juce::Rectangle<float> r) { paint (to, r.reduced (6.0f, 4.0f), l); };
            Section grid; grid.title = "What is in each block, under it what moves its main dial, and by how much"; grid.width = 2.1f; grid.ruled = true;
            grid.columns = { 18, 104, 58, 58, 58, 18, 104, 58, 58, 58 };
            const auto cells = [this, l] (std::vector<Cell>& row, int b)
            {
                const auto& s = layer[l].slot[b];
                row.push_back ({ {}, juce::String (b + 1) }); row.push_back ({ { { s.kind->spec.id, "" }, { s.from->spec.id, "" } } });
                row.push_back ({ { { s.main->spec.id, "Main" } } }); row.push_back ({ { { s.second->spec.id, "Second" } } }); row.push_back ({ { { s.by->spec.id, "By" } } });
            };
            for (int b = 0; b < numSlots; b += 2) { auto& row = grid.grid.emplace_back(); cells (row, b); if (b + 1 < numSlots) cells (row, b + 1); }
            for (auto& c : std::vector<Cell> { {}, { { { id ("octave"), "" } } }, { { { id ("semi"), "Semi" } } }, { { { id ("fine"), "Fine" } } }, { { { id ("follow"), "Follow" } } } }) grid.grid.back().push_back (c);
            pages.push_back ({ "Layer " + juce::String (l + 1), { { { "The wiring", 1.0f, { { { id ("wiring"), "" }, { id ("goes"), "" } }, { { id ("level"), "Level" }, { id ("pan"), "Pan" } } }, g }, grid } } });
        }
        std::vector<std::vector<Section>> loud;
        for (int l = 0; l < numLayers; ++l)
        {
            const auto id = [l] (const char* s) { return juce::String (idOf (s, l + 1)); };
            loud.push_back ({ { "Layer " + juce::String (l + 1), 1.0f, { { { id ("attack"), "Attack" }, { id ("decay"), "Decay" }, { id ("sustain"), "Sustain" }, { id ("release"), "Release" }, { id ("touch"), "Touch" }, { id ("pitchFrom"), "Pitch from" }, { id ("pitchBy"), "Pitch by" } } } } });
        }
        pages.push_back ({ "Loudness", loud });
        const auto shape = [] (const char* id, const char* name) { const juce::String s (id); return Section { name, 1.0f, { { { s + "A", "Attack" }, { s + "D", "Decay" }, { s + "S", "Sustain" }, { s + "R", "Release" }, { s + "Loop", "Round" } } } }; };
        pages.push_back ({ "Shapes", { { shape ("one", "Shape 1") }, { shape ("two", "Shape 2") }, { { "Slow waves", 1.0f, { { { "slow1", "" }, { "rate1", "Speed 1" }, { "slow2", "" }, { "rate2", "Speed 2" } } } } } } });
        Section sums; sums.title = "Two controls joined into one"; sums.width = 1.4f; sums.ruled = true; sums.columns = { 26, 100, 100, 150, 66 };
        for (int i = 0; i < numFuns; ++i)
            sums.grid.push_back ({ { {}, juce::String (i + 1) }, { { { funs[i].a->spec.id, "" } } }, { { { funs[i].b->spec.id, "" } } }, { { { funs[i].how->spec.id, "" } } }, { { { funs[i].by->spec.id, "Times" } } } });
        pages.push_back ({ "Sums and keys", { { sums, { "Keys", 1.0f, { { { "playing", "" } }, { { "glide", "Glide" }, { "bendRange", "Bend" }, { "drift", "Drift" } }, { { "vibrato", "Vibrato" }, { "wheelVibrato", "By wheel" } }, { { "spread", "Spread" }, { "volume", "Volume" } } } } } } });
        return pages;
    }

protected:
    void ready() override {}
    void silence() override { pool.clear(); for (auto& h : halvers) h.clear(); seed = 5; wheelNow = 0; dc[0] = dc[1] = 0; quiet = 1000; }
    void press_ (int key, float velocity) override
    {
        auto* v = pool.press (key, velocity, playing->choiceIndex(), glide->natural() > 1.0f);
        if (v == nullptr) return;
        if (v->fresh)
        {
            const auto k = *static_cast<KeyVoice*> (v);
            *v = {}; *static_cast<KeyVoice*> (v) = k;
            for (int l = 0; l < numLayers; ++l) for (int b = 0; b < numSlots; ++b) v->block[l][b].phase = 0.5f + 0.5f * luck ((int) k.since * 3 + l * 5 + b);
            for (auto& s : v->slow) { s.now = random(); s.before = random(); }
        }
        for (auto& e : v->loud) e.strike();
        for (auto& e : v->shape) e.strike();
        v->chance = luck ((int) (v->since * 7 + key));
    }
    void letGo (int key) override { pool.letGo (key, playing->choiceIndex()); }

    void render (float* l, float* r, int n) override
    {
        const auto seconds = (float) n / rate, fast = 2.0f * rate;
        const auto m = 2 * n;
        const auto glides = glide->natural() > 1.0f ? 1.0f - std::exp (-seconds * 3500.0f / glide->natural()) : 1.0f;
        wheelNow += (wheel - wheelNow) * (1.0f - std::exp (-seconds / 0.012f));
        // A layer that isn't heard, itself or through others, isn't worked out
        bool isHeard[numLayers];
        for (int i = numLayers - 1; i >= 0; --i) { const auto into = i + 1 < numLayers && layer[i].goes->choiceIndex() == 1; isHeard[i] = layer[i].level->get() > 0.0f && (! into || isHeard[i + 1]); }
        float sums[2][2 * chunk] {};
        auto any = false;
        for (auto& v : pool.voices)
        {
            if (! v.sounds) continue;
            any = true;
            v.note += (v.goal - v.note) * glides;
            float s[numSources] {};
            s[always] = 1; s[wheelIs] = wheelNow; s[pressing] = press; s[velocityIs] = v.velocity; s[keyIs] = (v.note - 60.0f) / 48.0f; s[luckIs] = v.chance;
            for (int e = 0; e < 2; ++e)
            {
                s[shapeOne + e] = v.shape[(size_t) e].next (shapes[e][0]->natural(), shapes[e][1]->natural(), shapes[e][2]->get(), shapes[e][3]->natural(), v.held, shapeRound[e]->isOn(), seconds);
                s[slow1 + e] = v.slow[(size_t) e].next (slowShape[e]->choiceIndex(), rates[e]->natural() * seconds, [this] { return random(); });
            }
            s[loudness] = v.loud[0].level;
            for (int i = 0; i < numFuns; ++i) s[fun1 + i] = juce::jlimit (-2.0f, 2.0f, join (v, i, s[funs[i].a->choiceIndex()], s[funs[i].b->choiceIndex()], seconds) * funs[i].by->natural());

            float passed[2 * chunk] {}; // from the layer before
            auto isOver = true;
            for (int i = 0; i < numLayers; ++i)
            {
                auto& y = layer[i];
                const auto was = v.lastLoud[i];
                const auto e = v.loud[(size_t) i].next (y.adsr[0]->natural(), y.adsr[1]->natural(), y.adsr[2]->get(), y.adsr[3]->natural(), v.held, false, seconds);
                if (! isHeard[i]) { std::fill (std::begin (passed), std::end (passed), 0.0f); continue; }
                const auto t = 0.01f * y.touch->natural(), hard = v.velocity * v.velocity;
                const auto lv = y.level->get();
                const auto to = e * lv * lv * (t >= 0.0f ? 1.0f - t * (1.0f - hard) : 1.0f + t * hard);
                v.lastLoud[i] = to;
                if (v.loud[(size_t) i].isOver() && was < 1.0e-5f) { std::fill (std::begin (passed), std::end (passed), 0.0f); continue; }
                isOver = false;
                v.wander[i] += (random() - v.wander[i]) * 0.004f;
                const auto shake = 0.01f * (vibrato->natural() + wheelVibrato->natural() * wheelNow) * s[slow1];
                const auto note = v.note + bend * bendRange->natural() + shake + 12.0f * (float) (y.octave->choiceIndex() - 2) + std::round (y.semi->natural()) + 0.01f * y.fine->natural()
                                    + y.pitchBy->natural() * s[y.pitchFrom->choiceIndex()] + drift->get() * (0.05f * luck ((int) (v.since % 97) * 3 + i) + 0.5f * v.wander[i]);
                const auto follows = y.follow->get() * (v.note + bend * bendRange->natural() - 60.0f) / 12.0f;
                float out[numSlots + 1][2 * chunk]; std::fill (std::begin (out[0]), std::end (out[0]), 0.0f);
                float sum[2 * chunk] {};
                const auto& w = wirings[y.wiring->choiceIndex()];
                for (int b = 0; b < numSlots; ++b)
                {
                    auto& p = y.slot[b];
                    const auto main = juce::jlimit (0.0f, 1.0f, p.main->get() + 0.01f * p.by->natural() * s[p.from->choiceIndex()]);
                    const auto* a = b == 0 ? passed : out[w.in[b][0]];
                    run (v.block[i][b], p.kind->choiceIndex(), main, p.second->get(), note, follows, a, out[w.in[b][1]], w.in[b][1] > 0, out[b + 1], m, fast, v.fresh);
                    if (w.out[b]) for (int k = 0; k < m; ++k) sum[k] += out[b + 1][k];
                }
                const auto into = i + 1 < numLayers && y.goes->choiceIndex() == 1;
                const auto over = i + 1 == numLayers && y.goes->choiceIndex() == 1 ? -1.0f : 1.0f;
                const auto step = (to - was) / (float) m;
                const auto pan = juce::jlimit (-1.0f, 1.0f, 0.01f * y.pan->natural() + 0.7f * spread->get() * luck ((int) (v.since % 61) + 9 + 20 * i));
                const auto left = 0.55f * over * std::sqrt (0.5f * (1.0f - pan)), right = 0.55f * over * std::sqrt (0.5f * (1.0f + pan));
                for (int k = 0; k < m; ++k)
                {
                    const auto x = juce::jlimit (-4.0f, 4.0f, sum[k]) * (was + step * (float) (k + 1));
                    if (into) passed[k] = x; else { sums[0][k] += left * x; sums[1][k] += right * x; }
                }
                if (! into) std::fill (std::begin (passed), std::end (passed), 0.0f);
            }
            v.age += seconds; v.fresh = false;
            if (isOver && ! v.held) v.sounds = false;
        }
        quiet = any ? 0 : quiet + n;
        if (quiet > 2000) return;
        for (int i = 0; i < n; ++i)
            for (size_t c = 0; c < 2; ++c)
            {
                auto x = halvers[c].next (sums[c][2 * i], sums[c][2 * i + 1]);
                dc[c] += (x - dc[c]) * 0.0015f; x -= dc[c];
                (c == 0 ? l : r)[i] += x;
            }
    }

private:
    struct Block { float phase = 0, last = 0, main = 0, second = 0, step = 0, cut = 0; Filter one, two; float around[4] {}; int kind = -1; };
    struct Voice : KeyVoice
    {
        std::array<Contour, numLayers> loud;
        std::array<Contour, 2> shape;
        std::array<Slow, 2> slow;
        Block block[numLayers][numSlots];
        float lastLoud[numLayers] {}, wander[numLayers] {}, chance = 0, caught[numFuns] {}, lastB[numFuns] {};
    };

    float join (Voice& v, int i, float a, float b, float seconds)
    {
        auto& caught = v.caught[i];
        const auto rises = b > 0.0f && v.lastB[i] <= 0.0f;
        const auto first = v.fresh;
        v.lastB[i] = b;
        switch (funs[i].how->choiceIndex())
        {
            case average: return 0.5f * (a + b);
            case difference: return a - b;
            case times_: return a * b;
            case higher: return juce::jmax (a, b);
            case lower: return juce::jmin (a, b);
            case distance: return std::abs (a - b);
            case sampled: if (rises || first) caught = a; return caught;
            case folds: return std::sin (pi * (a + b));
            default: caught = first ? a : caught + (a - caught) * (1.0f - std::exp (-seconds / (0.002f + 0.8f * std::abs (b)))); return caught;
        }
    }

    /** One block for a piece: `a` and `b` come in, `y` goes out. */
    void run (Block& z, int kind, float main, float second, float note, float follows, const float* a, const float* b, bool hasTwo, float* y, int m, float fast, bool fresh)
    {
        const auto isNew = fresh || z.kind != kind;
        const auto step = isTone (kind) ? juce::jmin (0.45f, hertz (note + pitchOf (second)) / fast) : 0.0f;
        const auto cut = isFilter (kind) ? tuned (cutOf (main) * std::exp2 (follows), fast) : 0.0f;
        if (isNew) { if (! fresh) { const auto phase = z.phase; z = {}; z.phase = phase; } z.kind = kind; z.main = main; z.second = second; z.step = step; z.cut = cut; }
        const auto per = 1.0f / (float) m;
        const auto dMain = (main - z.main) * per, dSecond = (second - z.second) * per, dStep = (step - z.step) * per, dCut = (cut - z.cut) * per;
        auto w = z.main, u = z.second, d = z.step, k = z.cut;
        const auto each = [&] (auto&& f) { for (int i = 0; i < m; ++i) { w += dMain; u += dSecond; d += dStep; k += dCut; y[i] = f (a[i] + b[i], i); } };
        const auto turn = [&] { z.phase += d; if (z.phase >= 1.0f) z.phase -= 1.0f; return z.phase; };
        switch (kind)
        {
            case sineOsc: each ([&] (float x, int) { return x + w * std::sin (twoPi * turn()); }); break;
            case sawOsc: each ([&] (float x, int) { return x + w * saw (turn(), d); }); break;
            case pulseOsc: each ([&] (float x, int) { return x + 0.8f * pulse (turn(), d, juce::jlimit (0.03f, 0.97f, w)); }); break;
            case morphOsc: each ([&] (float x, int)
            {
                const auto t = turn(), at = 3.0f * w;
                const auto si = std::sin (twoPi * t);
                if (at < 1.0f) return x + si + (triangleLike (t) - si) * at;
                if (at < 2.0f) return x + triangleLike (t) + (-saw (t, d) - triangleLike (t)) * (at - 1.0f);
                return x - saw (t, d) + (0.9f * pulse (t, d, 0.5f - 0.38f * (at - 2.0f)) + saw (t, d)) * juce::jmin (1.0f, 3.0f * (at - 2.0f));
            }); break;
            case syncOsc: each ([&] (float x, int)
            {
                const auto t = turn(), pulls = 1.0f + 7.0f * w * w;
                auto p = t * pulls; p -= std::floor (p);
                return x + saw (p, juce::jmin (0.45f, d * pulls)) * juce::jmin (1.0f, (1.0f - t) * 14.0f);
            }); break;
            case bentOsc: each ([&] (float x, int)
            {
                const auto t = turn(), much = 1.3f * w * w;
                const auto o = std::sin (twoPi * (t + much * (x + 0.35f * z.last)));
                z.last = 0.5f * (z.last + o);
                return o;
            }); break;
            case noiseOsc:
            {
                const auto soft = 1.0f - std::exp (-twoPi * 150.0f * std::pow (120.0f, second) / fast), up = 1.0f / std::sqrt (juce::jmax (0.02f, soft));
                each ([&] (float x, int) { z.last += (random() - z.last) * soft; return x + 0.5f * w * up * z.last; });
                break;
            }
            case low6: each ([&] (float x, int) { const auto g = 1.0f + 6.0f * u * u; const auto v = (std::tanh (g * x) / std::pow (g, 0.6f) - z.one.b) * k / (1.0f + k); const auto o = v + z.one.b; z.one.b = o + v; return o; }); break;
            case low12: each ([&] (float x, int) { return soft (z.one.run (x, k, ringing (u)).low); }); break;
            case low24: each ([&] (float x, int) { const auto q = ringing (u); return z.two.run (soft (z.one.run (x, k, q).low), k, juce::jmax (1.2f, q)).low; }); break;
            case high12: each ([&] (float x, int) { return soft (z.one.run (x, k, ringing (u)).high); }); break;
            case band: each ([&] (float x, int) { const auto q = ringing (u); return soft (1.3f * z.one.run (x, k, q).band * juce::jmax (0.4f, q)); }); break;
            case notch: each ([&] (float x, int) { const auto q = 0.2f + 1.8f * (1.0f - u); return x - q * z.one.run (x, k, q).band; }); break;
            case bell: each ([&] (float x, int) { const auto g = std::pow (10.0f, 1.8f * (u - 0.5f)); return x + (g - 1.0f) * 0.9f * z.one.run (x, k, 0.9f).band; }); break;
            case phaser: each ([&] (float x, int)
            {
                const auto c = (k - 1.0f) / (k + 1.0f);
                auto p = x + 0.85f * u * z.last;
                for (auto& s : z.around) { const auto o = c * p + s; s = p - c * o; p = o; }
                z.last = std::tanh (p);
                return 0.6f * (x + p);
            }); break;
            case drive_: each ([&] (float x, int) { const auto g = 1.0f + 20.0f * w * w, lean = 1.4f * (u - 0.5f); return (std::tanh (g * x + lean) - std::tanh (lean)) / std::pow (g, 0.35f); }); break;
            case waves: each ([&] (float x, int) { const auto g = 1.0f + 5.0f * w, lean = 2.0f * (u - 0.5f); return std::sin (g * juce::jlimit (-3.0f, 3.0f, x) + lean) - std::sin (lean); }); break;
            case wrap: each ([&] (float x, int) { auto t = 0.5f * ((1.0f + 5.0f * w) * x + 2.0f * (u - 0.5f)) + 0.5f; t -= std::floor (t); const auto o = 2.0f * t - 1.0f; z.last += (o - z.last) * 0.55f; return z.last; }); break;
            case stairs: each ([&] (float x, int) { const auto n = std::exp2 (6.0f * (1.0f - w)); return x + u * (std::round (x * n) / n - x); }); break;
            case rectify: each ([&] (float x, int) { const auto o = x + w * (2.0f * std::abs (x) - x); z.last += (o - z.last) * 0.001f; return o - z.last; }); break;
            case mix: each ([&] (float x, int i) { const auto g = 2.0f * u; return hasTwo ? g * (a[i] * juce::jmin (1.0f, 2.0f - 2.0f * w) + b[i] * juce::jmin (1.0f, 2.0f * w)) : g * x; }); break;
            case ring_: each ([&] (float x, int i) { const auto other = hasTwo ? b[i] : a[i]; return 2.0f * u * (x * (1.0f - w) + 1.4f * w * a[i] * other); }); break;
            case greater: each ([&] (float x, int i) { return 2.0f * u * (x * 0.6f * (1.0f - w) + w * (hasTwo ? juce::jmax (a[i], b[i]) : juce::jmax (0.0f, a[i]))); }); break;
            case gain_: each ([&] (float x, int) { return 4.0f * w * w * x; }); break;
            default: each ([&] (float x, int) { return x; }); break;
        }
        z.main = main; z.second = second; z.step = step; z.cut = cut;
    }
    static float triangleLike (float t) { return t < 0.25f ? 4.0f * t : t < 0.75f ? 2.0f - 4.0f * t : 4.0f * t - 4.0f; }
    static float ringing (float u) { return 2.0f * (1.0f - 0.985f * std::pow (juce::jlimit (0.0f, 1.0f, u), 0.6f)); }
    static float soft (float x) { return x / (1.0f + 0.12f * std::abs (x)); }

    /** What a block's two dials stand for depends on what is in it, so the picture says so. */
    static juce::String words (int kind, float main, float second)
    {
        const auto percent = [] (float x) { return juce::String (juce::roundToInt (100.0f * x)) + "%"; };
        const auto& k = kinds[kind];
        if (kind == pass) return {};
        const juce::String one (k.main), two (k.second);
        const auto hz = [] (float x) { return x < 1000.0f ? juce::String (juce::roundToInt (x)) + " Hz" : juce::String (x / 1000.0f, 1) + " kHz"; };
        auto s = one + " " + (isFilter (kind) ? hz (cutOf (main)) : percent (main));
        if (two.isNotEmpty()) s += ", " + two + " " + (isTone (kind) ? (pitchOf (second) > 0 ? "+" : "") + juce::String ((int) pitchOf (second)) + " st" : percent (second));
        return s;
    }
    void paint (juce::Graphics& g, juce::Rectangle<float> r, int l) const
    {
        const auto& w = wirings[layer[l].wiring->choiceIndex()];
        // As far to the right as the longest way to it, those that share a column one below another
        int column[numSlots] {}, row[numSlots] {}, used[numSlots] {}, columns = 0, rows = 1;
        for (int b = 0; b < numSlots; ++b)
        {
            for (auto i : w.in[b]) if (i > 0) column[b] = juce::jmax (column[b], column[i - 1] + 1);
            row[b] = used[column[b]]++;
            columns = juce::jmax (columns, column[b] + 1); rows = juce::jmax (rows, row[b] + 1);
        }
        const auto cw = r.getWidth() / (float) rows, ch = (r.getHeight() - 8.0f) / (float) columns;
        const auto box = [&] (int b) { return juce::Rectangle<float> (r.getX() + cw * ((float) row[b] + 0.5f * (float) (rows - used[column[b]])), r.getY() + ch * (float) column[b], cw, ch).reduced (4.0f, juce::jmin (5.0f, ch * 0.14f)); };
        const auto accent = juce::Colour (info.accent);
        g.setColour (accent.withAlpha (0.8f));
        const auto line = [&] (juce::Point<float> a, juce::Point<float> b) { juce::Path p; p.startNewSubPath (a); const auto y = 0.5f * (a.y + b.y); p.cubicTo (a.x, y, b.x, y, b.x, b.y); g.strokePath (p, juce::PathStrokeType (1.5f)); };
        for (int b = 0; b < numSlots; ++b)
        {
            const auto at = box (b);
            for (int i = 0; i < 2; ++i) if (w.in[b][i] > 0) { const auto from = box (w.in[b][i] - 1); line ({ from.getCentreX(), from.getBottom() }, { at.getCentreX() + (w.in[b][1] > 0 ? (i == 0 ? -8.0f : 8.0f) : 0.0f), at.getY() }); }
            if (w.out[b]) line ({ at.getCentreX(), at.getBottom() }, { r.getCentreX(), r.getBottom() });
        }
        for (int b = 0; b < numSlots; ++b)
        {
            const auto& s = layer[l].slot[b];
            const auto kind = s.kind->choiceIndex();
            const auto at = box (b);
            g.setColour (juce::Colour (0xff20242b)); g.fillRoundedRectangle (at, 4.0f);
            g.setColour (kind == pass ? accent.withAlpha (0.3f) : accent); g.drawRoundedRectangle (at, 4.0f, 1.0f);
            g.setColour (juce::Colours::white.withAlpha (kind == pass ? 0.4f : 0.9f));
            g.setFont (juce::FontOptions (juce::jlimit (9.0f, 13.0f, at.getHeight() * 0.36f)));
            const auto told = words (kind, s.main->get(), s.second->get());
            g.drawFittedText (juce::String (b + 1) + "  " + kinds[kind].name + (told.isNotEmpty() && at.getHeight() > 24.0f ? "\n" + told : juce::String()), at.reduced (3.0f, 1.0f).toNearestInt(), juce::Justification::centred, 2, 0.6f);
        }
    }

    struct Slot { Param *kind, *main, *second, *from, *by; };
    struct Layer { Param *wiring, *level, *goes, *octave, *semi, *fine, *pan, *touch, *follow, *pitchFrom, *pitchBy, *adsr[4]; Slot slot[numSlots]; } layer[numLayers];
    struct Sum { Param *a, *b, *how, *by; } funs[numFuns];
    Param *shapes[2][4], *shapeRound[2], *rates[2], *slowShape[2], *vibrato, *wheelVibrato, *playing, *glide, *bendRange, *drift, *spread;
    Pool<Voice, 10> pool;
    std::array<Halver, 2> halvers;
    float wheelNow = 0, dc[2] {};
    int quiet = 0;
};
} // namespace

std::unique_ptr<Module> createBlocks() { return std::make_unique<Blocks>(); }

namespace
{
struct B { int kind; float main = 0.5f, second = 0.5f; int from = never; float by = 0.0f; };
struct Loud { float attack, decay, sustain, release; };
struct Lay { int wiring; std::vector<B> blocks; Loud loud; Module::Settings more {}; };
/** A sound: its layers, and what belongs to all of them. */
Module::Settings made (std::vector<Lay> layers, Module::Settings all = {})
{
    for (int l = 0; l < (int) layers.size(); ++l)
    {
        const auto& y = layers[(size_t) l];
        auto hasLevel = false;
        all.push_back ({ idOf ("wiring", l + 1), (float) y.wiring });
        all.push_back ({ idOf ("attack", l + 1), y.loud.attack }); all.push_back ({ idOf ("decay", l + 1), y.loud.decay });
        all.push_back ({ idOf ("sustain", l + 1), y.loud.sustain }); all.push_back ({ idOf ("release", l + 1), y.loud.release });
        for (const auto& [name, x] : y.more) { all.push_back ({ idOf (name, l + 1), x }); hasLevel = hasLevel || juce::String (name) == "level"; }
        if (! hasLevel) all.push_back ({ idOf ("level", l + 1), 0.8f });
        for (int b = 0; b < numSlots; ++b)
        {
            const auto n = (l + 1) * 10 + b + 1; const auto s = b < (int) y.blocks.size() ? y.blocks[(size_t) b] : B { pass };
            all.push_back ({ idOf ("kind", n), (float) s.kind }); all.push_back ({ idOf ("main", n), s.main }); all.push_back ({ idOf ("second", n), s.second });
            all.push_back ({ idOf ("from", n), (float) s.from }); all.push_back ({ idOf ("by", n), s.by });
        }
    }
    return all;
}
float st (int semitones) { return ((float) semitones + 36.0f) / 72.0f; }
float hz (float f) { return std::log (f / 20.0f) / std::log (1000.0f); }
} // namespace

const std::vector<LaterSound>& blockSounds()
{
    enum { row, meet3, meet4, meet5, three, parts_, rows, later, partMeet, meetPart, longShort, share }; // wirings
    enum { turnSine, turnTri, up, down, sq, chance, smooth };
    const Loud pad { 800, 2000, 0.85f, 1800 }, slow { 1600, 3000, 0.85f, 3200 }, lead { 5, 800, 0.85f, 140 }, bass { 3, 700, 0.6f, 80 }, keys { 1, 2400, 0.1f, 220 }, pluck { 1, 700, 0, 350 }, bells { 1, 3500, 0, 2600 }, hit { 1, 350, 0, 250 }, organ { 4, 500, 1, 60 }, brass { 25, 700, 0.8f, 200 }, strings { 220, 1000, 0.9f, 500 };
    const Module::Settings solo { { "playing", 2 }, { "glide", 50 }, { "vibrato", 6 }, { "spread", 0 } }, low { { "playing", 2 }, { "spread", 0 }, { "drift", 0.1f } };
    static const std::vector<LaterSound> sounds {
        { "Block Synth", "Keys" },
        // Leads
        { "Sine Into Shaper", "Leads", made ({ { row, { { sineOsc, 0.8f }, { waves, 0.35f, 0.5f, shapeOne, 40 }, { low12, hz (6000), 0.1f } }, lead } }, solo) },
        { "Sync Then Wrap", "Leads", made ({ { row, { { syncOsc, 0.3f, 0.5f, shapeOne, 40 }, { wrap, 0.15f, 0.5f, wheelIs, 50 }, { low24, hz (5000), 0.2f } }, lead } }, solo) },
        { "Two Saws Through a Bell", "Leads", made ({ { meet3, { { sawOsc, 0.7f }, { sawOsc, 0.7f, st (12) }, { mix, 0.45f, 0.5f }, { bell, hz (1400), 0.9f, slow2, 12 }, { drive_, 0.3f, 0.6f } }, lead } }, solo) },
        { "Ring Solo", "Leads", made ({ { meet3, { { sawOsc, 0.7f }, { sineOsc, 1, st (7) }, { ring_, 0.6f, 0.5f, wheelIs, 40 }, { low12, hz (4500), 0.3f } }, lead } }, solo) },
        { "Phased Square", "Leads", made ({ { row, { { pulseOsc, 0.5f, 0.5f, slow2, 25 }, { phaser, hz (900), 0.7f, slow2, 25 }, { low12, hz (7000), 0.1f } }, lead } }, solo) },
        { "Stairs to the Solo", "Leads", made ({ { row, { { morphOsc, 0.3f }, { stairs, 0.75f, 1, shapeOne, 20 }, { low24, hz (4000), 0.35f } }, lead } }, solo) },
        { "Higher of Two Saws", "Leads", made ({ { meet3, { { sawOsc, 0.8f }, { sawOsc, 0.8f, st (5) }, { greater, 1, 0.6f }, { low24, hz (3500), 0.25f, shapeOne, 20 }, { drive_, 0.2f } }, lead } }, solo) },
        { "Bent by Itself", "Leads", made ({ { row, { { sineOsc, 0.9f, st (12) }, { bentOsc, 0.45f, 0.5f, shapeTwo, 40 }, { bentOsc, 0.3f, st (12), wheelIs, 50 }, { low6, hz (6000), 0.2f } }, lead } }, solo) },
        { "Screamer in Series", "Leads", made ({ { row, { { sawOsc, 0.9f }, { drive_, 0.6f, 0.6f }, { band, hz (1300), 0.6f, shapeOne, 20 }, { drive_, 0.5f }, { low12, hz (5000), 0.2f } }, lead } }, solo) },
        { "Fifth Under Glass", "Leads", made ({ { meet3, { { pulseOsc, 0.3f }, { sineOsc, 0.8f, st (19) }, { mix, 0.35f, 0.5f }, { notch, hz (1200), 0.6f, slow2, 30 } }, lead } }, solo) },
        // Basses
        { "Block Bass", "Basses", made ({ { row, { { sawOsc, 0.9f, st (-12) }, { low24, hz (250), 0.35f, shapeOne, 40 }, { drive_, 0.25f, 0.6f } }, bass } }, low) },
        { "Wrapped Bass", "Basses", made ({ { row, { { sineOsc, 1, st (-12) }, { wrap, 0.1f, 0.5f, shapeOne, 50 }, { low24, hz (1200), 0.2f } }, bass } }, low) },
        { "Shaped Sub", "Basses", made ({ { parts_, { { sineOsc, 1, st (-12) }, { waves, 0.5f, 0.6f, shapeOne, 40 }, { low24, hz (900), 0.2f }, { low6, hz (200), 0 } }, bass } }, low) },
        { "Slap of the Sync", "Basses", made ({ { row, { { syncOsc, 0.15f, st (-12), shapeTwo, 70 }, { low24, hz (900), 0.3f, shapeTwo, 35 }, { bell, hz (100), 0.7f } }, bass, { { "touch", 60 } } } }, low) },
        { "Rectified Growl", "Basses", made ({ { row, { { sawOsc, 0.9f, st (-12) }, { rectify, 0.8f, 0.5f, slow1, 40 }, { low24, hz (600), 0.5f, slow1, 18 }, { drive_, 0.5f } }, bass } }, { { "playing", 2 }, { "spread", 0 }, { "rate1", 3 }, { "wheelVibrato", 0 } }) },
        { "Two Rows of Bass", "Basses", made ({ { rows, { { sawOsc, 0.7f, st (-12) }, { high12, hz (400), 0.3f }, { drive_, 0.4f }, { sineOsc, 1, st (-12) }, { drive_, 0.15f } }, bass } }, low) },
        { "Knock and Hum", "Basses", made ({ { row, { { sineOsc, 1, st (-12) }, { drive_, 0.3f } }, bass }, { row, { { sineOsc, 0.7f, st (12) }, { bentOsc, 0.6f }, { band, hz (1200), 0.3f } }, { 1, 60, 0, 50 }, { { "level", 0.6f }, { "touch", 90 } } } }, low) },
        { "Cascade Bass", "Basses", made ({ { row, { { pulseOsc, 0.4f, st (-12) }, { low12, hz (500), 0.4f, shapeOne, 30 } }, bass, { { "goes", 1 } } }, { row, { { waves, 0.4f, 0.4f, shapeOne, 40 }, { low24, hz (1500), 0.2f } }, { 1, 1000, 1, 90 }, { { "touch", 0 } } } }, low) },
        { "Notched Reese", "Basses", made ({ { meet3, { { sawOsc, 0.8f, st (-12) }, { sawOsc, 0.8f, st (-12) }, { mix, 0.5f, 0.6f }, { notch, hz (500), 0.3f, slow2, 40 }, { low24, hz (1300), 0.2f } }, { 5, 800, 1, 110 } }, { row, { { sawOsc, 0.8f, st (-12) }, { notch, hz (800), 0.3f, slow2, -40 }, { low24, hz (1100), 0.2f } }, { 5, 800, 1, 110 }, { { "fine", 21 }, { "level", 0.7f } } } }, low) },
        { "Stepping Stone Bass", "Basses", made ({ { row, { { morphOsc, 0.7f, st (-12) }, { stairs, 0.85f, 0.8f }, { low24, hz (350), 0.55f, shapeTwo, 40 } }, bass } }, low) },
        // Pads
        { "Three Layers of Evening", "Pads", made ({ { row, { { sawOsc, 0.7f }, { low24, hz (900), 0.2f, slow2, 10 } }, pad, { { "pan", -50 } } }, { row, { { pulseOsc, 0.4f, 0.5f, slow2, 25 }, { low24, hz (1200), 0.2f, slow2, -10 } }, pad, { { "fine", 9 }, { "pan", 50 } } }, { row, { { noiseOsc, 0.5f, 0.6f }, { band, hz (1500), 0.6f, slow2, 15 } }, slow, { { "level", 0.4f }, { "follow", 1 } } } }) },
        { "Morphing Mist", "Pads", made ({ { row, { { morphOsc, 0.3f, 0.5f, slow2, 30 }, { low12, hz (1800), 0.1f }, { phaser, hz (700), 0.5f, slow2, 20 } }, pad }, { row, { { morphOsc, 0.5f, st (12), slow2, -40 }, { low12, hz (1500), 0.1f } }, slow, { { "fine", -8 }, { "level", 0.5f } } } }, { { "rate2", 0.11f }, { "spread", 0.9f } }) },
        { "Phaser Meadow", "Pads", made ({ { meet3, { { sawOsc, 0.7f }, { sawOsc, 0.6f, st (12) }, { mix, 0.4f, 0.5f }, { phaser, hz (600), 0.85f, slow2, 35 }, { low12, hz (4000), 0.1f } }, pad } }, { { "rate2", 0.16f }, { "spread", 0.8f } }) },
        { "Wrapped in Wool", "Pads", made ({ { row, { { sineOsc, 0.7f }, { wrap, 0.05f, 0.5f, slow2, 12 }, { low24, hz (1500), 0.2f } }, slow }, { row, { { sineOsc, 0.7f, st (7) }, { waves, 0.2f, 0.5f, slow2, 20 }, { low24, hz (1200), 0.2f } }, slow, { { "fine", 5 }, { "level", 0.55f } } } }, { { "rate2", 0.2f }, { "spread", 0.9f } }) },
        { "Fifths in Cascade", "Pads", made ({ { meet3, { { sawOsc, 0.6f }, { sawOsc, 0.6f, st (7) }, { mix, 0.5f, 0.5f } }, pad, { { "goes", 1 } } }, { row, { { phaser, hz (900), 0.6f, slow2, 25 }, { low24, hz (1100), 0.3f, slow2, 15 } }, { 5, 100, 1, 3000 }, { { "touch", 0 } } } }, { { "rate2", 0.13f } }) },
        { "Ringing Fog", "Pads", made ({ { three, { { sineOsc, 0.9f }, { sineOsc, 0.9f, st (17) }, { ring_, 0.5f, 0.5f, slow2, 40 }, { noiseOsc, 0.15f, 0.3f }, { mix, 0.3f, 0.6f } }, slow } }, { { "rate2", 0.18f }, { "spread", 0.8f } }) },
        { "Dawn in Two Filters", "Pads", made ({ { parts_, { { sawOsc, 0.8f }, { low24, hz (500), 0.3f, shapeOne, 25 }, { pass }, { high12, hz (3000), 0.4f, shapeOne, -20 }, { gain_, 0.6f } }, pad } }, { { "oneA", 4000 }, { "oneD", 5000 }, { "oneS", 0.4f }, { "spread", 0.6f } }) },
        { "Soft Stairs", "Pads", made ({ { row, { { morphOsc, 0.25f }, { stairs, 0.6f, 0.4f }, { low24, hz (1300), 0.15f } }, pad }, { row, { { sawOsc, 0.6f, st (-12) }, { low24, hz (600), 0.1f } }, pad, { { "level", 0.6f }, { "fine", 6 } } } }) },
        { "Chance Clouds", "Pads", made ({ { row, { { sawOsc, 0.7f }, { band, hz (1000), 0.6f, luckIs, 25 }, { low12, hz (5000), 0 } }, slow }, { row, { { pulseOsc, 0.3f, st (12) }, { band, hz (1600), 0.7f, luckIs, -25 } }, slow, { { "level", 0.6f } } } }, { { "spread", 1 }, { "drift", 0.6f } }) },
        { "Slow Notches", "Pads", made ({ { row, { { sawOsc, 0.8f }, { notch, hz (500), 0.3f, slow2, 25 }, { notch, hz (2000), 0.3f, slow2, -25 }, { low12, hz (4500), 0.1f } }, pad }, { row, { { sawOsc, 0.7f }, { notch, hz (900), 0.2f, slow2, -25 }, { low12, hz (3000), 0.1f } }, pad, { { "fine", 12 } } } }, { { "rate2", 0.08f }, { "spread", 0.8f } }) },
        { "Bent Horizon", "Pads", made ({ { row, { { sineOsc, 0.7f, st (7) }, { bentOsc, 0.35f, 0.5f, slow2, 20 }, { low6, hz (3000), 0.1f } }, slow }, { row, { { sineOsc, 0.7f }, { bentOsc, 0.3f, st (12), slow2, -20 }, { low6, hz (2500), 0.1f } }, slow, { { "level", 0.5f }, { "fine", 7 } } } }, { { "rate2", 0.12f }, { "spread", 0.9f } }) },
        // Strings
        { "Block Strings", "Strings", made ({ { row, { { sawOsc, 0.7f }, { bell, hz (2500), 0.65f }, { low12, hz (5000), 0 } }, strings, { { "pan", -40 } } }, { row, { { sawOsc, 0.7f }, { bell, hz (1200), 0.65f }, { low12, hz (4000), 0 } }, strings, { { "fine", 11 }, { "pan", 40 } } }, { row, { { sawOsc, 0.7f, st (-12) }, { low12, hz (2500), 0 } }, strings, { { "fine", -8 }, { "level", 0.6f } } } }, { { "vibrato", 5 }, { "drift", 0.5f } }) },
        { "Bow and Rosin", "Strings", made ({ { later, { { sawOsc, 0.8f }, { band, hz (500), 0.4f }, { bell, hz (900), 0.8f }, { mix, 0.4f, 0.6f }, { low12, hz (4500), 0.1f } }, { 90, 1000, 0.9f, 250 } }, { row, { { noiseOsc, 0.4f, 0.8f }, { band, hz (3000), 0.3f } }, { 40, 250, 0.15f, 120 }, { { "level", 0.35f } } } }, { { "playing", 2 }, { "glide", 40 }, { "vibrato", 14 }, { "rate1", 5.6f }, { "spread", 0 } }) },
        { "Plucked by Committee", "Strings", made ({ { row, { { sawOsc, 0.8f }, { low24, hz (700), 0.15f, shapeTwo, 40 }, { bell, hz (400), 0.7f } }, { 1, 420, 0, 260 }, { { "pan", -40 } } }, { row, { { pulseOsc, 0.3f }, { low24, hz (900), 0.15f, shapeTwo, 40 } }, { 6, 380, 0, 260 }, { { "pan", 40 }, { "fine", 9 }, { "level", 0.65f } } } }, { { "spread", 0.6f } }) },
        // Brass
        { "Block Brass", "Brass", made ({ { meet3, { { sawOsc, 0.7f }, { sawOsc, 0.7f }, { mix, 0.5f, 0.55f }, { low24, hz (450), 0.15f, shapeOne, 40 }, { drive_, 0.15f, 0.6f } }, brass }, { row, { { sawOsc, 0.7f }, { low24, hz (500), 0.15f, shapeOne, 38 } }, brass, { { "fine", 10 }, { "level", 0.7f } } } }, { { "oneA", 40 }, { "oneD", 600 }, { "oneS", 0.6f } }) },
        { "Soft When Soft", "Brass", made ({ { row, { { morphOsc, 0.45f }, { low24, hz (600), 0.1f, shapeOne, 18 } }, brass, { { "touch", -70 } } }, { row, { { sawOsc, 0.9f }, { low24, hz (700), 0.15f, shapeOne, 48 }, { drive_, 0.35f, 0.6f } }, brass, { { "touch", 100 }, { "fine", 6 } } } }, { { "oneA", 35 }, { "oneD", 700 }, { "oneS", 0.6f } }) },
        { "Shaped Horn", "Brass", made ({ { row, { { sineOsc, 0.7f }, { waves, 0.1f, 0.62f, shapeOne, 45 }, { low12, hz (3500), 0.1f } }, brass } }, { { "oneA", 60 }, { "oneD", 800 }, { "oneS", 0.6f }, { "vibrato", 4 } }) },
        { "Fanfare in Fourths", "Brass", made ({ { meet3, { { sawOsc, 0.8f }, { sawOsc, 0.7f, st (-5) }, { mix, 0.45f, 0.55f }, { low24, hz (550), 0.2f, shapeOne, 42 } }, brass }, { row, { { pulseOsc, 0.35f, st (12) }, { low24, hz (600), 0.2f, shapeOne, 40 } }, brass, { { "level", 0.5f } } } }, { { "oneA", 20 }, { "oneD", 350 }, { "oneS", 0.5f } }) },
        // Keys
        { "Bent Electric Piano", "Keys", made ({ { row, { { sineOsc, 0.8f }, { bentOsc, 0.2f, 0.5f, fun1, 45 }, { low6, hz (7000), 0.1f } }, keys, { { "touch", 70 } } }, { row, { { sineOsc, 0.7f, st (36) }, { bentOsc, 0.25f, 0.5f } }, { 1, 250, 0, 120 }, { { "level", 0.35f }, { "touch", 90 } } } }, { { "sumA1", (float) shapeOne }, { "sumB1", (float) velocityIs }, { "sum1", (float) times_ }, { "oneD", 900 }, { "oneS", 0.1f } }) },
        { "Rectified Reed", "Keys", made ({ { row, { { sineOsc, 0.8f }, { rectify, 0.5f, 0.5f, velocityIs, 40 }, { drive_, 0.25f, 0.65f }, { low12, hz (2500), 0.1f } }, keys, { { "touch", 60 } } } }) },
        { "Velocity Clav", "Keys", made ({ { row, { { pulseOsc, 0.2f }, { band, hz (900), 0.4f, fun1, 45 }, { high12, hz (200), 0 }, { drive_, 0.2f } }, { 1, 1000, 0, 60 }, { { "touch", 50 } } } }, { { "sumA1", (float) shapeTwo }, { "sumB1", (float) velocityIs }, { "sum1", (float) times_ } }) },
        { "Organ of Blocks", "Organs", made ({ { row, { { sineOsc, 0.6f }, { sineOsc, 0.5f, st (12) }, { sineOsc, 0.35f, st (19) }, { sineOsc, 0.25f, st (24) }, { drive_, 0.15f } }, organ, { { "touch", 0 } } }, { row, { { sineOsc, 0.4f, st (-12) }, { sineOsc, 0.3f, st (36) } }, organ, { { "touch", 0 }, { "level", 0.6f } } }, { row, { { sineOsc, 0.8f, st (31) } }, { 1, 160, 0, 40 }, { { "touch", 0 }, { "level", 0.5f } } } }, { { "drift", 0 } }) },
        { "Transistor Organ", "Organs", made ({ { row, { { pulseOsc, 0.5f }, { pulseOsc, 0.5f, st (12) }, { pulseOsc, 0.5f, st (24) }, { low12, hz (3000), 0 }, { gain_, 0.35f } }, organ, { { "touch", 0 } } } }, { { "vibrato", 16 }, { "rate1", 6.6f }, { "drift", 0 } }) },
        { "Overdriven Pipes", "Organs", made ({ { row, { { sineOsc, 0.7f }, { sineOsc, 0.6f, st (7) }, { sineOsc, 0.5f, st (12) }, { drive_, 0.65f, 0.6f }, { low12, hz (3500), 0.1f } }, organ, { { "touch", 0 } } } }, { { "vibrato", 7 }, { "rate1", 6 } }) },
        { "Mallets in a Row", "Keys", made ({ { row, { { sineOsc, 0.9f }, { sineOsc, 0.25f, st (24), shapeTwo, 40 }, { drive_, 0.1f } }, { 1, 900, 0, 400 }, { { "touch", 60 } } }, { row, { { noiseOsc, 0.7f, 0.3f }, { band, hz (700), 0.5f } }, { 1, 40, 0, 40 }, { { "level", 0.5f }, { "touch", 90 } } } }) },
        { "Two Pianos Disagree", "Keys", made ({ { meet3, { { morphOsc, 0.4f }, { morphOsc, 0.5f, st (12) }, { mix, 0.3f, 0.6f }, { low24, hz (900), 0.05f, fun1, 45 } }, { 1, 2800, 0, 240 }, { { "touch", 70 }, { "pan", -30 } } }, { row, { { sawOsc, 0.5f }, { low24, hz (700), 0.05f, fun1, 45 } }, { 1, 2200, 0, 240 }, { { "touch", 70 }, { "pan", 30 }, { "fine", 8 }, { "level", 0.6f } } } }, { { "sumA1", (float) shapeOne }, { "sumB1", (float) velocityIs }, { "sum1", (float) times_ }, { "oneD", 1400 }, { "oneS", 0 } }) },
        { "Toy With Steps", "Keys", made ({ { row, { { sineOsc, 0.8f, st (12) }, { stairs, 0.9f, 1 }, { low12, hz (5000), 0.1f } }, { 1, 600, 0, 200 } } }) },
        // Plucks
        { "Blocks Plucked", "Plucks", made ({ { row, { { sawOsc, 0.8f }, { low24, hz (400), 0.3f, shapeTwo, 50 } }, pluck }, { row, { { pulseOsc, 0.3f, st (12) }, { low24, hz (500), 0.3f, shapeTwo, 45 } }, pluck, { { "level", 0.5f }, { "fine", 7 } } } }) },
        { "Wrap and Release", "Plucks", made ({ { row, { { sineOsc, 0.9f }, { wrap, 0.05f, 0.5f, shapeTwo, 70 }, { low24, hz (2500), 0.2f } }, pluck } }) },
        { "Nylon Blocks", "Plucks", made ({ { row, { { morphOsc, 0.5f }, { low24, hz (600), 0, shapeTwo, 35 }, { bell, hz (220), 0.75f }, { bell, hz (1100), 0.6f } }, { 1, 1300, 0, 300 }, { { "touch", 60 } } } }, { { "twoD", 260 } }) },
        { "Synced Harp", "Plucks", made ({ { row, { { syncOsc, 0.1f, 0.5f, shapeTwo, 60 }, { low12, hz (3500), 0.1f }, { phaser, hz (1200), 0.4f, luckIs, 20 } }, { 1, 1600, 0, 900 } } }, { { "spread", 0.9f }, { "twoD", 350 } }) },
        { "Kick at the Notch", "Plucks", made ({ { row, { { pulseOsc, 0.5f, 0.5f, shapeTwo, -35 }, { notch, hz (400), 0.1f, shapeTwo, 50 }, { low24, hz (2800), 0.3f } }, pluck } }) },
        { "Ring-Pull", "Plucks", made ({ { meet3, { { morphOsc, 0.3f }, { sineOsc, 1, st (15) }, { ring_, 0.2f, 0.5f, shapeTwo, 70 }, { low12, hz (4000), 0.2f } }, pluck } }) },
        { "Echo of Itself", "Plucks", made ({ { row, { { sawOsc, 0.8f }, { low24, hz (600), 0.4f, shapeTwo, 40 } }, { 1, 260, 0, 200 } }, { row, { { sawOsc, 0.8f, st (12) }, { low24, hz (500), 0.4f, shapeOne, 35 } }, { 260, 400, 0, 500 }, { { "level", 0.5f } } } }, { { "oneA", 260 }, { "oneD", 300 }, { "oneS", 0 }, { "spread", 0.7f } }) },
        // Bells
        { "Bells From Rings", "Bells", made ({ { three, { { sineOsc, 1, st (12) }, { sineOsc, 1, st (18) }, { ring_, 0.9f, 0.45f }, { sineOsc, 0.7f }, { mix, 0.45f, 0.6f } }, bells }, { row, { { sineOsc, 0.8f, st (31) } }, { 1, 900, 0, 700 }, { { "level", 0.4f }, { "fine", 30 } } } }) },
        { "Bent Bronze", "Bells", made ({ { row, { { sineOsc, 0.8f, st (17) }, { bentOsc, 0.4f, 0.5f, loudness, 30 }, { high12, hz (200), 0 } }, bells }, { row, { { sineOsc, 0.8f, st (27) }, { bentOsc, 0.35f, st (12) } }, bells, { { "level", 0.4f }, { "fine", 35 } } } }) },
        { "Glass Ladder", "Bells", made ({ { row, { { sineOsc, 0.6f, st (12) }, { sineOsc, 0.35f, st (28) }, { sineOsc, 0.25f, st (35), shapeTwo, 40 } }, { 1, 1800, 0, 1300 } } }, { { "spread", 0.8f } }) },
        { "Wrapped Chime", "Bells", made ({ { row, { { sineOsc, 0.8f, st (12) }, { wrap, 0.1f, 0.6f, loudness, 30 }, { high12, hz (900), 0.1f }, { low12, hz (7000), 0 } }, bells } }) },
        { "Heavy Handbells", "Bells", made ({ { meet4, { { sineOsc, 0.8f, st (4) }, { bentOsc, 0.35f, 0.5f }, { sineOsc, 0.7f, st (24) }, { mix, 0.35f, 0.6f }, { low6, hz (5000), 0.1f } }, { 1, 2600, 0, 1600 }, { { "touch", 60 } } } }) },
        // Percussion
        { "Falling Tom", "Percussion", made ({ { row, { { sineOsc, 1, st (-12) }, { drive_, 0.3f } }, hit, { { "pitchFrom", (float) shapeTwo }, { "pitchBy", 14 } } }, { row, { { noiseOsc, 0.8f, 0.6f }, { band, hz (1200), 0.2f } }, { 1, 60, 0, 50 }, { { "level", 0.5f } } } }, { { "twoD", 80 } }) },
        { "Tuned Tin", "Percussion", made ({ { three, { { pulseOsc, 0.5f }, { pulseOsc, 0.5f, st (6) }, { ring_, 1, 0.4f }, { noiseOsc, 0.4f, 0.9f }, { mix, 0.3f, 0.6f } }, hit } }) },
        { "Zap Block", "Percussion", made ({ { row, { { morphOsc, 0.4f }, { low12, hz (6000), 0.3f } }, { 1, 280, 0, 200 }, { { "pitchFrom", (float) shapeTwo }, { "pitchBy", 48 } } } }, { { "twoD", 120 } }) },
        { "Dry Sticks", "Percussion", made ({ { row, { { noiseOsc, 1, 1 }, { band, hz (1500), 0.6f }, { gain_, 1 }, { band, hz (2200), 0.5f }, { gain_, 0.9f } }, { 0.5f, 110, 0, 90 }, { { "follow", 1 } } } }) },
        { "Gravel Hit", "Percussion", made ({ { row, { { noiseOsc, 1, 0.8f }, { sawOsc, 0.5f, st (-12) }, { stairs, 0.95f, 1 }, { low24, hz (800), 0.4f, shapeTwo, 40 } }, hit } }) },
        // Movement
        { "Caught by the Clock", "Movement", made ({ { row, { { sawOsc, 0.8f }, { low24, hz (900), 0.7f, fun1, 40 }, { drive_, 0.15f } }, pad } }, { { "sumA1", (float) slow1 }, { "sumB1", (float) slow2 }, { "sum1", (float) sampled }, { "rate1", 1.37f }, { "slow2", (float) sq }, { "rate2", 6 }, { "wheelVibrato", 0 } }) },
        { "Folded Together", "Movement", made ({ { row, { { morphOsc, 0.5f, 0.5f, fun1, 40 }, { band, hz (1200), 0.5f, fun2, 30 } }, pad } }, { { "sumA1", (float) slow1 }, { "sumB1", (float) slow2 }, { "sum1", (float) folds }, { "sumA2", (float) slow2 }, { "sumB2", (float) slow1 }, { "sum2", (float) distance }, { "rate1", 1.1f }, { "rate2", 0.7f }, { "wheelVibrato", 0 } }) },
        { "Gate Between Layers", "Movement", made ({ { row, { { sawOsc, 0.8f }, { low24, hz (1800), 0.2f }, { gain_, 0.25f, 0.5f, slow2, 25 } }, { 20, 800, 1, 400 }, { { "pan", -60 } } }, { row, { { pulseOsc, 0.3f, st (12) }, { low24, hz (2000), 0.2f }, { gain_, 0.25f, 0.5f, slow2, -25 } }, { 20, 800, 1, 400 }, { { "pan", 60 }, { "level", 0.65f } } } }, { { "slow2", (float) sq }, { "rate2", 4 } }) },
        { "Rolling Phasers", "Movement", made ({ { row, { { sawOsc, 0.7f }, { phaser, hz (500), 0.8f, slow2, 40 }, { phaser, hz (1500), 0.8f, slow2, -40 }, { low12, hz (6000), 0 } }, pad } }, { { "slow2", (float) turnTri }, { "rate2", 0.5f }, { "spread", 0.7f } }) },
        { "Wheel of Shapes", "Movement", made ({ { row, { { sineOsc, 0.8f }, { waves, 0.4f, 0.5f, slow2, 40 }, { low12, hz (4500), 0.2f, slow1, 8 } }, { 60, 900, 0.9f, 500 } }, { row, { { sineOsc, 0.7f, st (12) }, { waves, 0.4f, 0.5f, slow2, -40 } }, { 60, 900, 0.9f, 500 }, { { "level", 0.4f } } } }, { { "slow2", (float) up }, { "rate2", 2 }, { "wheelVibrato", 0 } }) },
        { "Round the Shapes", "Movement", made ({ { row, { { pulseOsc, 0.4f }, { low24, hz (350), 0.4f, shapeOne, 45 } }, { 5, 900, 1, 300 } }, { row, { { pulseOsc, 0.3f, st (7) }, { low24, hz (350), 0.4f, shapeTwo, 45 } }, { 5, 900, 1, 300 }, { { "level", 0.6f } } } }, { { "oneLoop", 1 }, { "oneA", 2 }, { "oneD", 375 }, { "oneS", 0 }, { "twoLoop", 1 }, { "twoA", 2 }, { "twoD", 250 } }) },
        { "Chance in the Wiring", "Movement", made ({ { longShort, { { morphOsc, 0.6f }, { stairs, 0.6f, 0.7f, slow2, 40 }, { phaser, hz (900), 0.7f, slow2, 30 }, { gain_, 0.6f }, { mix, 0.4f, 0.6f, slow2, 40 } }, pad } }, { { "slow2", (float) smooth }, { "rate2", 3 } }) },
        { "Tremolo Trio", "Movement", made ({ { row, { { sawOsc, 0.7f }, { low24, hz (1500), 0.2f }, { gain_, 0.4f, 0.5f, slow1, 18 } }, strings }, { row, { { sawOsc, 0.7f, st (12) }, { low24, hz (1800), 0.2f }, { gain_, 0.4f, 0.5f, slow1, -18 } }, strings, { { "level", 0.5f } } }, { row, { { sineOsc, 0.8f, st (-12) } }, strings, { { "level", 0.6f } } } }, { { "wheelVibrato", 0 }, { "rate1", 5.8f } }) },
        // Voices
        { "Vowels From Bands", "Voices", made ({ { partMeet, { { pulseOsc, 0.15f }, { band, hz (700), 0.75f, slow2, -12 }, { band, hz (1150), 0.8f, slow2, 14 }, { mix, 0.5f, 0.8f }, { low12, hz (4000), 0 } }, strings, { { "follow", 0 } } } }, { { "rate2", 0.4f }, { "vibrato", 11 }, { "rate1", 5.3f }, { "spread", 0.5f } }) },
        { "Oh From the Machine", "Voices", made ({ { partMeet, { { sawOsc, 0.8f }, { band, hz (420), 0.8f, shapeOne, 12 }, { band, hz (850), 0.8f, shapeOne, 20 }, { mix, 0.45f, 0.8f }, { drive_, 0.15f } }, { 30, 800, 0.9f, 220 }, { { "follow", 0 } } } }, { { "oneA", 220 }, { "oneD", 500 }, { "oneS", 0.3f }, { "vibrato", 8 }, { "playing", 2 }, { "glide", 70 } }) },
        { "Breathy Ones", "Voices", made ({ { partMeet, { { noiseOsc, 0.8f, 0.7f }, { band, hz (650), 0.8f }, { band, hz (1080), 0.8f }, { mix, 0.5f, 0.9f } }, pad, { { "follow", 0 }, { "level", 0.5f } } }, { partMeet, { { sawOsc, 0.7f }, { band, hz (650), 0.75f }, { band, hz (1080), 0.8f }, { mix, 0.5f, 0.8f }, { low12, hz (3500), 0 } }, pad, { { "follow", 0 } } } }, { { "vibrato", 8 }, { "spread", 0.9f } }) },
        // Reeds and pipes
        { "Reed Made of Blocks", "Reeds and pipes", made ({ { row, { { pulseOsc, 0.5f }, { low24, hz (1300), 0.1f, loudness, 12 }, { bell, hz (1500), 0.7f }, { high12, hz (150), 0 } }, { 35, 500, 0.9f, 100 } }, { row, { { noiseOsc, 0.5f, 0.6f }, { band, hz (1600), 0.4f } }, { 15, 120, 0.12f, 80 }, { { "level", 0.3f } } } }, solo) },
        { "Overblown", "Reeds and pipes", made ({ { row, { { sineOsc, 0.8f }, { noiseOsc, 0.25f, 0.5f, shapeTwo, 50 }, { waves, 0.15f, 0.55f, wheelIs, 60 }, { low12, hz (3000), 0.1f } }, { 40, 400, 0.9f, 140 }, { { "pitchFrom", (float) shapeTwo }, { "pitchBy", 0.6f } } } }, solo) },
        { "Bagpipe Theory", "Reeds and pipes", made ({ { row, { { pulseOsc, 0.12f }, { bell, hz (1700), 0.85f }, { high12, hz (400), 0.1f } }, organ, { { "touch", 0 } } }, { row, { { sawOsc, 0.7f, st (-12) }, { band, hz (700), 0.3f } }, { 60, 500, 1, 200 }, { { "touch", 0 }, { "level", 0.7f }, { "fine", 4 } } }, { row, { { sawOsc, 0.7f, st (-17) }, { band, hz (600), 0.3f } }, { 90, 500, 1, 200 }, { { "touch", 0 }, { "level", 0.55f } } } }, { { "drift", 0.3f } }) },
        // Effects
        { "Dial-Up", "Effects", made ({ { meet3, { { sineOsc, 1, st (19) }, { pulseOsc, 0.5f, st (31) }, { ring_, 0.8f, 0.4f, slow2, 50 }, { stairs, 0.8f, 1 }, { band, hz (1700), 0.2f } }, { 5, 800, 1, 150 }, { { "pitchFrom", (float) slow1 }, { "pitchBy", 7 } } } }, { { "slow1", (float) chance }, { "rate1", 11 }, { "slow2", (float) sq }, { "rate2", 17 }, { "wheelVibrato", 0 } }) },
        { "Whale Through a Wall", "Effects", made ({ { row, { { morphOsc, 0.3f }, { low24, hz (500), 0.7f, slow2, 15 }, { phaser, hz (400), 0.8f, slow2, 30 } }, slow, { { "pitchFrom", (float) slow2 }, { "pitchBy", 9 } } } }, { { "slow2", (float) smooth }, { "rate2", 0.35f } }) },
        { "Falling Elevator", "Effects", made ({ { row, { { sawOsc, 0.8f }, { drive_, 0.4f }, { low24, hz (1200), 0.4f } }, { 5, 6000, 0.6f, 1500 }, { { "pitchFrom", (float) shapeOne }, { "pitchBy", 36 } } }, { row, { { noiseOsc, 0.7f, 0.3f }, { low24, hz (300), 0.3f, shapeOne, 40 } }, { 5, 6000, 0.6f, 1500 }, { { "level", 0.5f } } } }, { { "oneA", 1 }, { "oneD", 7000 }, { "oneS", 0 } }) },
        { "Bees and Transformers", "Effects", made ({ { meet3, { { sawOsc, 0.8f, st (-12) }, { sawOsc, 0.8f, st (-11) }, { ring_, 0.7f, 0.5f }, { band, hz (1800), 0.6f, slow2, 15 }, { drive_, 0.4f } }, pad } }, { { "slow2", (float) smooth }, { "rate2", 2 }, { "drift", 1 } }) },
        { "Surf at Night", "Effects", made ({ { row, { { noiseOsc, 1, 0.8f }, { low24, hz (500), 0.1f, slow2, 25 }, { gain_, 0.35f, 0.5f, slow2, 20 } }, slow, { { "pan", -60 }, { "follow", 0 } } }, { row, { { noiseOsc, 1, 0.8f }, { low24, hz (700), 0.1f, slow1, 25 }, { gain_, 0.35f, 0.5f, slow1, 20 } }, slow, { { "pan", 60 }, { "follow", 0 } } } }, { { "rate1", 0.11f }, { "rate2", 0.14f }, { "wheelVibrato", 0 } }) },
        { "Robot at Rest", "Effects", made ({ { row, { { syncOsc, 0.3f, st (-12), fun1, 50 }, { band, hz (900), 0.7f, fun1, 20 }, { stairs, 0.7f, 0.8f } }, { 10, 800, 1, 200 } } }, { { "sumA1", (float) slow1 }, { "sumB1", (float) slow2 }, { "sum1", (float) sampled }, { "slow1", (float) chance }, { "rate1", 9 }, { "slow2", (float) sq }, { "rate2", 5 }, { "wheelVibrato", 0 } }) },
        // More for every day
        { "Wide Everyday Poly", "Keys", made ({ { row, { { sawOsc, 0.8f }, { low24, hz (900), 0.15f, shapeOne, 25 } }, { 3, 1200, 0.6f, 260 }, { { "pan", -60 } } }, { row, { { pulseOsc, 0.35f }, { low24, hz (1000), 0.15f, shapeOne, 22 } }, { 3, 1200, 0.6f, 260 }, { { "pan", 60 }, { "fine", 8 } } } }, { { "spread", 0.6f } }) },
        { "Half-Asleep Keys", "Keys", made ({ { row, { { morphOsc, 0.2f }, { drive_, 0.2f, 0.62f }, { low24, hz (1100), 0 } }, { 2, 2600, 0.2f, 350 }, { { "touch", 60 } } } }, { { "vibrato", 5 }, { "rate1", 0.8f }, { "drift", 0.8f } }) },
        { "Octave Stab", "Keys", made ({ { meet3, { { sawOsc, 0.8f }, { sawOsc, 0.7f, st (12) }, { mix, 0.45f, 0.6f }, { low24, hz (600), 0.35f, shapeTwo, 45 }, { drive_, 0.2f } }, { 1, 450, 0, 180 } }, { row, { { pulseOsc, 0.5f, st (-12) }, { low24, hz (500), 0.2f, shapeTwo, 40 } }, { 1, 350, 0, 150 }, { { "level", 0.6f } } } }, { { "twoD", 220 } }) },
        { "Share and Share Alike", "Leads", made ({ { share, { { sawOsc, 0.8f }, { sineOsc, 0.9f, st (12) }, { ring_, 0.4f, 0.5f }, { band, hz (1500), 0.5f, shapeOne, 20 }, { mix, 0.45f, 0.7f } }, lead } }, solo) },
        { "Part of a Pair", "Leads", made ({ { meetPart, { { sawOsc, 0.7f }, { pulseOsc, 0.3f, st (-12) }, { mix, 0.4f, 0.5f }, { low24, hz (700), 0.5f, shapeOne, 30 }, { band, hz (2800), 0.6f, wheelIs, 20 } }, lead } }, solo) },
        { "Down the Long Way", "Basses", made ({ { longShort, { { sawOsc, 0.9f, st (-12) }, { high12, hz (700), 0.3f }, { waves, 0.6f, 0.5f, shapeOne, 30 }, { low12, hz (2500), 0.1f }, { mix, 0.65f, 0.55f } }, bass } }, low) },
        { "Meets at the End", "Plucks", made ({ { meet5, { { pulseOsc, 0.4f }, { low24, hz (500), 0.4f, shapeTwo, 45 }, { sineOsc, 0.9f, st (12) }, { waves, 0.1f, 0.5f, shapeTwo, 60 }, { mix, 0.4f, 0.6f } }, pluck } }) },
        { "Choir Behind a Door", "Voices", made ({ { partMeet, { { morphOsc, 0.7f }, { band, hz (380), 0.7f }, { band, hz (2200), 0.7f }, { mix, 0.25f, 0.8f }, { low24, hz (1800), 0 } }, pad, { { "follow", 0 }, { "pan", -40 } } }, { partMeet, { { morphOsc, 0.7f }, { band, hz (450), 0.7f }, { band, hz (1900), 0.7f }, { mix, 0.25f, 0.8f }, { low24, hz (1600), 0 } }, pad, { { "follow", 0 }, { "pan", 40 }, { "fine", 13 } } } }, { { "vibrato", 9 }, { "drift", 0.7f } }) },
        { "Three-Deep Cascade", "Leads", made ({ { row, { { sawOsc, 0.8f }, { sawOsc, 0.6f, st (7) } }, lead, { { "goes", 1 } } }, { row, { { drive_, 0.4f, 0.6f }, { phaser, hz (1100), 0.6f, slow2, 20 } }, { 1, 100, 1, 200 }, { { "goes", 1 }, { "touch", 0 } } }, { row, { { low24, hz (1500), 0.4f, shapeOne, 25 }, { bell, hz (2400), 0.7f } }, { 1, 100, 1, 200 }, { { "touch", 0 } } } }, solo) },
        { "Hollow Log Marimba", "Percussion", made ({ { row, { { sineOsc, 0.9f }, { sineOsc, 0.35f, st (24), shapeTwo, 50 }, { rectify, 0.2f } }, { 1, 420, 0, 260 }, { { "touch", 60 } } } }, { { "twoD", 60 } }) },
        { "Slow Rain on Wires", "Movement", made ({ { row, { { sineOsc, 0.8f, st (12) }, { wrap, 0.1f, 0.5f, fun1, 40 }, { band, hz (2000), 0.6f, fun1, 25 } }, { 5, 1500, 0.7f, 1500 } } }, { { "sumA1", (float) slow1 }, { "sumB1", (float) slow2 }, { "sum1", (float) lags }, { "slow1", (float) chance }, { "rate1", 6 }, { "rate2", 0.3f }, { "wheelVibrato", 0 }, { "spread", 1 } }) },
        { "Sitar by Wire", "Plucks", made ({ { later, { { sawOsc, 0.8f }, { greater, 0.7f, 0.6f }, { phaser, hz (1600), 0.8f, loudness, 30 }, { mix, 0.6f, 0.6f }, { high12, hz (300), 0.2f } }, { 1, 2400, 0, 500 }, { { "pitchFrom", (float) shapeTwo }, { "pitchBy", 0.5f } } } }) },
        { "Radio Strings", "Strings", made ({ { row, { { sawOsc, 0.7f }, { sawOsc, 0.6f, st (12) }, { high12, hz (700), 0.2f }, { low12, hz (2600), 0.2f }, { stairs, 0.5f, 0.4f } }, strings }, { row, { { sawOsc, 0.7f }, { high12, hz (600), 0.2f }, { low12, hz (3000), 0.2f } }, strings, { { "fine", 14 }, { "level", 0.7f } } } }, { { "vibrato", 8 }, { "drift", 0.6f } }) },
        { "Tin Trumpet", "Brass", made ({ { row, { { sawOsc, 1 }, { band, hz (1100), 0.15f, shapeOne, 12 }, { rectify, 0.3f }, { gain_, 0.85f }, { low12, hz (4200), 0.2f } }, { 30, 500, 0.9f, 120 }, { { "pitchFrom", (float) shapeTwo }, { "pitchBy", -0.8f } } } }, solo) },
        { "Low Mass", "Pads", made ({ { row, { { sawOsc, 0.8f, st (-12) }, { low24, hz (350), 0.2f, slow2, 10 }, { drive_, 0.3f } }, slow }, { row, { { sineOsc, 0.8f, st (-24) }, { waves, 0.3f, 0.6f, slow2, 25 } }, slow, { { "level", 0.7f } } }, { row, { { sawOsc, 0.5f }, { high12, hz (900), 0.3f }, { low12, hz (2500), 0 } }, slow, { { "level", 0.4f }, { "fine", 9 } } } }, { { "rate2", 0.1f } }) },
    };
    return sounds;
}

} // namespace ek
