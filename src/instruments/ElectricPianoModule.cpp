#include "Later.h"
#include "PolyModule.h"
#include "../effects/EffectTools.h"

namespace ek
{
namespace
{
using tools::twoPi;

struct Point { float key, value; };
template <size_t N> float along (const Point (&p)[N], float key)
{
    size_t i = 0;
    while (i + 2 < N && key > p[i + 1].key) ++i;
    const auto t = juce::jlimit (-0.5f, 1.5f, (key - p[i].key) / (p[i + 1].key - p[i].key));
    return p[i].value * std::pow (p[i + 1].value / p[i].value, t);
}

/** Tines and reeds: each swings by itself, almost as pure as a tuning fork, and what it sounds like is made by the pickup
    that it swings past. How far each swings, where it rests and how long it goes on were measured on recordings with
    tools/epiano/pickup.py and tools/mallets/modes.py: a tine piano (jRhodes3d), a reed piano and one with plucked reeds. */
class ElectricPiano final : public PolyModule
{
public:
    enum Model { tines, reeds, pads };
    ElectricPiano() : PolyModule ({ "tines", "Modelled Electric Piano", "Tines and reeds that swing past a pickup, worked out as you play", 0xffff8f6b, true, "E-piano" })
    {
        model = &add (Param::choice ("model", "Kind", { "Tines", "Reeds", "Plucked reeds" }, tines));
        bark = &add (Param::percent ("bark", "Bark", 0.5f));
        voicing = &add (Param::percent ("voicing", "Pickup place", 0.5f));
        bell = &add (Param::percent ("bell", "Bell", 0.4f));
        hammer = &add (Param::percent ("hammer", "Hammer", 0.5f));
        touch = &add (Param::percent ("touch", "Touch", 0.7f));
        ring = &add (Param::logarithmic ("ring", "Ring", 0.1f, 4.0f, 1.0f, "x"));
        release = &add (Param::logarithmic ("release", "Release", 20.0f, 3000.0f, 120.0f, "ms"));
        noise = &add (Param::percent ("noise", "Key noise", 0.3f));
        wear = &add (Param::percent ("wear", "Uneven", 0.2f));
        bass = &add (Param::linear ("bass", "Bass", -15.0f, 15.0f, 0.0f, "dB", 1));
        treble = &add (Param::linear ("treble", "Treble", -15.0f, 15.0f, 0.0f, "dB", 1));
        drive = &add (Param::percent ("drive", "Drive", 0.0f));
        tremolo = &add (Param::choice ("tremolo", "Tremolo", { "From side to side", "Up and down" }, 0));
        speed = &add (Param::logarithmic ("speed", "Tremolo speed", 0.3f, 12.0f, 5.0f, "Hz"));
        depth = &add (Param::percent ("depth", "Tremolo depth", 0.0f));
        spread = &add (Param::percent ("spread", "Spread", 0.2f));
        bendRange = &add (Param::linear ("bendRange", "Bend", 0.0f, 12.0f, 2.0f, "st"));
        volume = &add (Param::linear ("volume", "Volume", -24.0f, 12.0f, 0.0f, "dB", 1));
    }

    juce::String madeBy() const override { return "measured on Jeff Learman's jRhodes3d (CC BY 4.0) and Greg Sullivan's E-Pianos (CC BY 3.0)"; }

    std::vector<Page> panel() override
    {
        Graph g;
        g.type = Graph::Type::picture;
        g.live = true;
        g.watched = { "model", "bark", "voicing" };
        g.dragX = "voicing"; g.dragY = "bark";
        g.picture = [this] (juce::Graphics& to, juce::Rectangle<float> r)
        {
            // What the pickup hears of a tine at each place, and how far this one swings through it
            r = r.reduced (12.0f, 8.0f);
            const auto how = model->choiceIndex();
            const auto rest = restOf (how, 60), swing = juce::jmax (0.02f, shown.load (std::memory_order_relaxed));
            const auto x = [&] (float y) { return r.getCentreX() + r.getWidth() * 0.5f * juce::jlimit (-1.0f, 1.0f, y / 4.0f); };
            const auto y = [&] (float v) { return r.getBottom() - r.getHeight() * (how == tines ? 0.9f * v : 0.5f + 0.85f * v); };
            juce::Path p, lit;
            for (int i = 0; i <= 120; ++i)
            {
                const auto at = -4.0f + 8.0f * (float) i / 120.0f;
                const juce::Point<float> to_ { x (at), y (field (how, at)) };
                if (i == 0) p.startNewSubPath (to_); else p.lineTo (to_);
                const auto here = rest - swing + 2.0f * swing * (float) i / 120.0f;
                const juce::Point<float> on { x (here), y (field (how, juce::jlimit (-4.0f, 4.0f, here))) };
                if (i == 0) lit.startNewSubPath (on); else lit.lineTo (on);
            }
            to.setColour (juce::Colours::white.withAlpha (0.25f));
            to.strokePath (p, juce::PathStrokeType (1.5f));
            to.setColour (juce::Colour (info.accent));
            to.strokePath (lit, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            to.fillEllipse (juce::Rectangle<float> (9, 9).withCentre ({ x (rest), y (field (how, rest)) }));
        };
        return { { "Electric Piano", {
                     { { "What the pickup hears, and how far the tine swings in it", 1.0f, { { { "model", "" }, { "bark", "Bark" }, { "voicing", "Place" }, { "bell", "Bell" }, { "hammer", "Hammer" }, { "touch", "Touch" } } }, g } },
                     { { "Keys", 1.0f, { { { "ring", "Ring" }, { "release", "Release" }, { "noise", "Noise" }, { "wear", "Uneven" }, { "bendRange", "Bend" } } } },
                       { "Amplifier", 1.0f, { { { "bass", "Bass" }, { "treble", "Treble" }, { "drive", "Drive" }, { "spread", "Spread" }, { "volume", "Volume" } } } } },
                     } },
                 { "Tremolo", {
                     { { "Tremolo", 1.0f, { { { "tremolo", "" }, { "speed", "Speed" }, { "depth", "Depth" } } } } } } } };
    }

protected:
    void ready() override { toneFor = -1000.0f; }
    void silence() override
    {
        for (auto& v : voices) v = {};
        turn = 0.0f; seed = 5; shown = 0.0f;
        for (auto& e : eq) e.clear();
        for (auto& b : dc) b = 0.0f;
    }

    void press_ (int key, float velocity) override
    {
        Voice* v = nullptr;
        for (auto& x : voices) if (x.key == key && x.sounds) { v = &x; break; }
        if (v == nullptr)
        {
            for (auto& x : voices) if (! x.sounds) { v = &x; break; }
            if (v == nullptr) { v = &voices[0]; for (auto& x : voices) if ((x.held ? 100.0f : 0.0f) + x.size < (v->held ? 100.0f : 0.0f) + v->size) v = &x; }
            *v = {};
            v->key = key;
        }
        v->sounds = v->held = true;
        const auto how = model->choiceIndex();
        const auto k = (float) key;
        static constexpr Point tineSwing[] { { 29, 3.0f }, { 40, 3.0f }, { 50, 2.2f }, { 59, 1.85f }, { 65, 0.95f }, { 76, 0.48f }, { 86, 0.35f }, { 96, 0.13f } };
        static constexpr Point reedSwing[] { { 33, 5.0f }, { 50, 4.6f }, { 61, 3.0f }, { 67, 2.0f }, { 79, 0.85f }, { 92, 0.12f } };
        static constexpr Point padSwing[] { { 29, 5.0f }, { 41, 3.4f }, { 49, 1.7f }, { 57, 1.06f }, { 69, 0.44f }, { 81, 0.23f }, { 88, 0.13f } };
        // From the softest to the hardest is about one to five for the hammers, and hardly anything for the pads
        const auto force = std::pow (juce::jmax (0.02f, velocity), (how == pads ? 0.35f : 1.45f) * (0.3f + touch->get()));
        const auto swing = (how == tines ? along (tineSwing, k) : how == reeds ? along (reedSwing, k) : along (padSwing, k)) * force * std::pow (6.0f, bark->get() - 0.5f) * (1.0f + 0.35f * wear->get() * luck (key + 300));
        const auto hard = hammer->get() + 0.35f * (velocity - 0.7f);
        // The swing was measured after the blow, which takes longer than a turn of a high note: that much more goes in
        const auto lasts = twoPi * hertz (k) * (how == pads ? 0.0004f : 0.0016f - 0.0012f * hammer->get());
        v->due[0] += swing * std::sqrt (1.0f + lasts * lasts);
        const auto bright = bell->get() * std::pow (8.0f, juce::jlimit (-0.4f, 1.0f, hard) - 0.5f) * (1.0f + 0.5f * wear->get() * luck (key + 500));
        v->due[1] += 0.10f * swing * bright * (how == tines ? 1.0f : 0.35f);
        v->due[2] += 0.035f * swing * bright * bright * (how == tines ? 1.0f : 0.3f);
        // What the pickup gives for an ordinary stroke is very different from key to key; most of that is evened out, as makers did
        // by setting each pickup, and the preamplifier with it. What a harder or softer stroke does to it is left alone.
        const auto usual = (how == tines ? along (tineSwing, k) : how == reeds ? along (reedSwing, k) : along (padSwing, k)) * std::pow (0.8f, (how == pads ? 0.35f : 1.45f) * (0.3f + touch->get())) * std::pow (6.0f, bark->get() - 0.5f);
        const auto rest = restOf (how, key);
        float sum = 0.0f, squares = 0.0f, last = field (how, rest + usual);
        constexpr int points = 32;
        for (int i = 1; i <= points; ++i)
        {
            const auto now = field (how, rest + usual * std::cos (twoPi * (float) i / (float) points));
            const auto y = how == tines ? (now - last) * (float) points / twoPi * hertz (k) / 330.0f : now;
            last = now; sum += y; squares += y * y;
        }
        const auto gives = std::sqrt (juce::jmax (1.0e-8f, squares / (float) points - sum * sum / (float) (points * points)));
        v->gain = (how == tines ? 0.20f : how == reeds ? 0.21f : 0.19f) * std::pow (gives, -0.85f) * std::pow (2.0f, -juce::jmax (0.0f, k - 60.0f) / 36.0f);
        v->loudness = std::pow (velocity, how == pads ? 0.15f : 0.35f * touch->get());
        v->thump += 0.05f * noise->get() * (0.3f + velocity) * (how == pads ? 0.5f : 1.0f);
        v->thumpTone = 0.06f + 0.10f * hammer->get();
        tune (*v);
    }

    void letGo (int key) override
    {
        for (auto& v : voices)
            if (v.sounds && v.held && v.key == key)
            {
                v.held = false;
                v.thump += (model->choiceIndex() == pads ? 0.03f : 0.012f) * noise->get();
                v.thumpTone = 0.05f;
                tune (v);
            }
    }

    void render (float* l, float* r, int n) override
    {
        const auto how = model->choiceIndex();
        const auto bends = bend * bendRange->natural();
        const auto mark = bends + 100.0f * ring->natural() + 0.013f * release->natural() + 7.7f * wear->get() + 1000.0f * (float) how;
        const auto changed = mark != markWas;
        markWas = mark;
        const auto perHz = rate / (twoPi * 330.0f);
        auto widest = 0.0f;
        for (auto& v : voices)
        {
            if (! v.sounds) continue;
            if (changed) tune (v);
            // The pickup may be moved while it sounds, but not at once; another kind of piano begins anew
            const auto goal = restOf (how, v.key);
            if (v.fresh || v.how != how) { v.rest = goal; v.how = how; v.before = field (how, goal + (v.fresh ? 0.0f : v.x[0] + v.x[1] + v.x[2])); v.fresh = false; }
            const auto rest = v.rest, moves = (goal - rest) * (1.0f - std::exp (-(float) n / (0.02f * rate))) / (float) n;
            v.rest += moves * (float) n;
            const auto pan = juce::jlimit (-1.0f, 1.0f, spread->get() * ((float) v.key - 62.0f) / 28.0f);
            const auto left = std::sqrt (0.5f * (1.0f - pan)), right = std::sqrt (0.5f * (1.0f + pan));
            const auto still = field (how, rest), g = v.gain * v.loudness;
            for (int i = 0; i < n; ++i)
            {
                auto at = rest + moves * (float) i;
                for (int m = 0; m < 3; ++m)
                {
                    const auto d = v.due[m] * v.rise[m];
                    v.due[m] -= d;
                    const auto y = v.y[m] + d, x = v.x[m];
                    v.x[m] = v.c[m] * x - v.s[m] * y;
                    v.y[m] = v.s[m] * x + v.c[m] * y;
                    at += v.x[m];
                }
                const auto now = field (how, at);
                auto out = how == tines ? (now - v.before) * perHz : now - still;
                v.before = now;
                out *= g;
                if (v.thump > 1.0e-5f)
                {
                    v.thumpLow += (random() - v.thumpLow) * v.thumpTone;
                    v.thumpLower += (v.thumpLow - v.thumpLower) * v.thumpTone;
                    out += v.thumpLower * v.thump * 3.0f;
                    v.thump *= thumpFall();
                }
                l[i] += out * left; r[i] += out * right;
            }
            v.size = std::abs (v.x[0]) + std::abs (v.y[0]) + v.due[0];
            widest = juce::jmax (widest, v.size);
            if (v.size * g < 2.0e-5f && v.thump <= 1.0e-5f) v.sounds = false;
        }
        shown = juce::jmax (widest, shown.load (std::memory_order_relaxed) * 0.99f);

        if (const auto t = bass->natural() + 40.0f * treble->natural(); t != toneFor)
        {
            toneFor = t;
            eq[0].set (tools::Biquad::lowShelf, 180.0f, 0.7f, bass->natural(), rate);
            eq[1].set (tools::Biquad::highShelf, 1800.0f, 0.7f, treble->natural(), rate);
        }
        turn += speed->natural() * (float) n / rate; turn -= std::floor (turn);
        const auto deep = juce::jlimit (0.0f, 1.0f, depth->get() + wheel), sway = std::sin (twoPi * turn);
        const auto goalL = 1.0f - deep * (0.5f + 0.5f * sway), goalR = 1.0f - deep * (0.5f + (tremolo->choiceIndex() == 0 ? -0.5f : 0.5f) * sway);
        const auto more = 1.0f + 14.0f * drive->get() * drive->get(), less = std::pow (more, -0.62f);
        const auto stepL = (goalL - tremL) / (float) n, stepR = (goalR - tremR) / (float) n;
        for (int i = 0; i < n; ++i)
        {
            tremL += stepL; tremR += stepR;
            for (int ch = 0; ch < 2; ++ch)
            {
                auto& x = ch == 0 ? l[i] : r[i];
                x -= dc[ch] += (x - dc[ch]) * 0.002f;
                x = eq[1].tick (ch, eq[0].tick (ch, x));
                if (more > 1.001f) x = less * std::tanh (more * x + 0.12f * drive->get()) - less * std::tanh (0.12f * drive->get());
                x *= ch == 0 ? tremL : tremR;
            }
        }
    }

private:
    struct Voice
    {
        int key = -1;
        bool sounds = false, held = false, fresh = true;
        float x[3] {}, y[3] {}, c[3] {}, s[3] {}, due[3] {}, rise[3] {};
        float before = 0, gain = 0, loudness = 1, size = 0, thump = 0, thumpTone = 0.1f, thumpLow = 0, thumpLower = 0, rest = 0;
        int how = -1;
    };

    static float field (int how, float y) { return how == tines ? 1.0f / (1.0f + y * y) : y / (1.0f + y * y); }
    float thumpFall() const { return 1.0f - 1.0f / (0.012f * rate); }
    float restOf (int how, int key) const
    {
        const auto usual = how == tines ? 0.62f : how == reeds ? 0.2f : 0.75f;
        return usual * 2.0f * voicing->get() + 0.5f * wear->get() * luck (key + 40) * (how == tines ? 1.0f : 0.5f);
    }
    void tune (Voice& v)
    {
        const auto how = model->choiceIndex();
        static constexpr Point tineRing[] { { 29, 31 }, { 40, 40 }, { 50, 25 }, { 65, 17 }, { 76, 6.5f }, { 86, 6 }, { 96, 1.8f } };
        static constexpr Point reedRing[] { { 33, 20 }, { 51, 11 }, { 61, 7.8f }, { 73, 3.6f }, { 86, 1.3f }, { 96, 0.6f } };
        static constexpr Point padRing[] { { 29, 45 }, { 45, 16 }, { 57, 10.5f }, { 73, 5.3f }, { 88, 1.6f } };
        const auto k = (float) v.key;
        const auto seconds = (how == tines ? along (tineRing, k) : how == reeds ? along (reedRing, k) : along (padRing, k)) * ring->natural();
        const auto f1 = hertz (k + bend * bendRange->natural() + 0.05f * wear->get() * luck (v.key));
        for (int m = 0; m < 3; ++m)
        {
            // The tine's own overtones, which are those of a bar held at one end, moved by its tuning spring
            const auto hz = f1 * (m == 0 ? 1.0f : (m == 1 ? 6.3f : 17.0f) * (1.0f + 0.10f * luck (v.key + 100 * m)));
            if (hz > 0.42f * rate) { v.c[m] = v.s[m] = 0.0f; v.x[m] = v.y[m] = v.due[m] = 0.0f; continue; }
            auto t = m == 0 ? seconds : (m == 1 ? 0.55f : 0.16f) * std::pow (2.0f, -(k - 60.0f) / 24.0f) * juce::jmin (1.0f, ring->natural());
            if (! v.held) t = juce::jmin (t, 0.002f * release->natural());
            const auto fall = std::exp (-6.9078f / (juce::jmax (0.01f, t) * rate)), w = twoPi * hz / rate;
            v.c[m] = fall * std::cos (w); v.s[m] = fall * std::sin (w);
            v.rise[m] = 1.0f - std::exp (-1.0f / (juce::jmax (0.00015f, (how == pads ? 0.0004f : 0.0016f - 0.0012f * hammer->get()) * (m == 0 ? 1.0f : 0.3f)) * rate));
        }
    }

    Param *model, *bark, *voicing, *bell, *hammer, *touch, *ring, *release, *noise, *wear, *bass, *treble, *drive, *tremolo, *speed, *depth, *spread, *bendRange;
    std::array<Voice, 24> voices;
    tools::Biquad eq[2];
    float turn = 0, markWas = 0, toneFor = -1000, dc[2] {}, tremL = 1, tremR = 1;
    std::atomic<float> shown { 0.0f };
};
} // namespace

std::unique_ptr<Module> createElectricPiano() { return std::make_unique<ElectricPiano>(); }

const std::vector<LaterSound>& electricPianoSounds()
{
    enum { reeds = 1, pads = 2, upDown = 1 };
    static const std::vector<LaterSound> sounds {
        { "Modelled Electric Piano", "Tine pianos", {} },
        { "Stage Tines", "Tine pianos", { { "bell", 0.55f }, { "treble", 4 }, { "bass", -2 } } },
        { "Suitcase Tines", "Tine pianos", { { "depth", 0.6f }, { "speed", 5.2f }, { "bass", 3 }, { "bell", 0.35f }, { "volume", 1 } } },
        { "Mellow Tines", "Tine pianos", { { "bark", 0.3f }, { "bell", 0.15f }, { "hammer", 0.25f }, { "treble", -5 }, { "volume", 3 } } },
        { "Bell Tines", "Tine pianos", { { "bell", 0.95f }, { "hammer", 0.8f }, { "bark", 0.35f }, { "treble", 5 }, { "volume", 1 } } },
        { "Barking Tines", "Tine pianos", { { "bark", 0.85f }, { "hammer", 0.65f }, { "voicing", 0.42f }, { "drive", 0.25f } } },
        { "Octave Tines", "Tine pianos", { { "voicing", 0.03f }, { "bark", 0.6f }, { "bell", 0.5f } } },
        { "Far Off the Pickup", "Tine pianos", { { "voicing", 1 }, { "bark", 0.45f }, { "treble", -2 }, { "volume", 2 } } },
        { "Electronic Eighties Tines", "Tine pianos", { { "bell", 1 }, { "hammer", 0.95f }, { "bark", 0.25f }, { "bass", -5 }, { "treble", 9 }, { "spread", 0.7f }, { "wear", 0 }, { "volume", 2 } } },
        { "Worn Tines", "Tine pianos", { { "wear", 1 }, { "noise", 0.8f }, { "drive", 0.3f }, { "bell", 0.5f } } },
        { "Muted Funk Tines", "Tine pianos", { { "ring", 0.12f }, { "release", 40 }, { "bark", 0.7f }, { "noise", 0.6f }, { "volume", 2 } } },
        { "Lullaby Tines", "Tine pianos", { { "touch", 0.35f }, { "bark", 0.12f }, { "bell", 0.6f }, { "release", 700 }, { "treble", -3 }, { "volume", 6 } } },
        { "Fuzzed Tines", "Tine pianos", { { "drive", 0.9f }, { "bark", 0.7f }, { "treble", -4 }, { "voicing", 0.35f }, { "volume", -2 } } },
        { "Tines Underwater", "Tine pianos", { { "treble", -14 }, { "depth", 0.8f }, { "speed", 0.8f }, { "release", 1200 }, { "bell", 0.7f }, { "volume", 4 } } },
        { "Reed Piano", "Reed pianos", { { "model", reeds } } },
        { "Reeds with Tremolo", "Reed pianos", { { "model", reeds }, { "tremolo", upDown }, { "speed", 5.8f }, { "depth", 0.45f } } },
        { "Soft Reeds", "Reed pianos", { { "model", reeds }, { "bark", 0.2f }, { "treble", -4 }, { "volume", 3 } } },
        { "Growling Reeds", "Reed pianos", { { "model", reeds }, { "bark", 0.8f }, { "drive", 0.4f }, { "voicing", 0.8f }, { "volume", -1 } } },
        { "Reeds Through a Small Speaker", "Reed pianos", { { "model", reeds }, { "bass", -12 }, { "treble", -5 }, { "drive", 0.55f }, { "tremolo", upDown }, { "depth", 0.3f }, { "speed", 6.5f }, { "volume", 2 } } },
        { "Lopsided Reeds", "Reed pianos", { { "model", reeds }, { "voicing", 1 }, { "wear", 0.9f }, { "bark", 0.55f } } },
        { "Short Reeds", "Reed pianos", { { "model", reeds }, { "ring", 0.15f }, { "release", 35 }, { "noise", 0.7f }, { "volume", 2 } } },
        { "Even Reeds", "Reed pianos", { { "model", reeds }, { "touch", 0 }, { "bark", 0.4f }, { "spread", 0.6f } } },
        { "Plucked Reeds", "Plucked reeds", { { "model", pads } } },
        { "Bright Plucked Reeds", "Plucked reeds", { { "model", pads }, { "treble", 8 }, { "bark", 0.65f }, { "noise", 0.6f }, { "volume", -2 } } },
        { "Round Plucked Reeds", "Plucked reeds", { { "model", pads }, { "bark", 0.25f }, { "treble", -7 }, { "bass", 3 }, { "volume", 2 } } },
        { "Plucked Bass Reeds", "Plucked reeds", { { "model", pads }, { "bass", 8 }, { "treble", -9 }, { "bark", 0.6f }, { "release", 60 } } },
        { "Overdriven Pads", "Plucked reeds", { { "model", pads }, { "drive", 0.75f }, { "voicing", 0.2f }, { "bark", 0.7f }, { "volume", -2 } } },
        { "Swaying Pads", "Plucked reeds", { { "model", pads }, { "depth", 0.7f }, { "speed", 3.6f }, { "release", 500 }, { "voicing", 0.85f } } },
        { "Glass Forks", "Beyond", { { "bell", 0 }, { "bark", 0.05f }, { "hammer", 0.1f }, { "ring", 3 }, { "release", 2500 }, { "volume", 10 } } },
        { "Rubber Tines", "Beyond", { { "bark", 1 }, { "voicing", 0.9f }, { "ring", 0.2f }, { "bell", 0 }, { "treble", -3 } } },
        { "Hammered Wires", "Beyond", { { "model", reeds }, { "bark", 1 }, { "treble", 10 }, { "bass", -8 }, { "hammer", 1 }, { "ring", 2 }, { "release", 1500 }, { "spread", 1 }, { "volume", -5 } } },
        { "Slow Pan", "Beyond", { { "depth", 1 }, { "speed", 0.4f }, { "bell", 0.6f }, { "release", 1500 }, { "ring", 1.5f }, { "spread", 0 }, { "volume", 2 } } },
    };
    return sounds;
}

} // namespace ek
