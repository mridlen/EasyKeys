#include "Later.h"
#include "PolyModule.h"
#include "../effects/EffectTools.h"

namespace ek
{
namespace
{
using tools::twoPi;

/** One way of vibrating: how high against the note, how loud, how many seconds to fall by 60 dB. */
struct Overtone { float ratio, db, seconds; };
struct Bar { int key; Overtone o[6]; };

/*  Measured on recordings with tools/mallets/modes.py, then evened out from key to key: the marimba, vibraphone, xylophone,
    glockenspiel, tubular bells, balafon and kalimbas of VCSL (CC0), and jSteelDrum (public domain). The last five
    were not measured but thought up, from how plates, glasses and bowls are known to vibrate. */
constexpr Bar marimba[] {
    { 41, { { 1, 0, 8.5f }, { 4.02f, -13, 2.6f }, { 9.95f, -8, 0.6f }, { 19.4f, -16, 0.5f }, { 30.6f, -26, 0.4f }, { 0, 0, 0 } } },
    { 55, { { 1, 0, 5.5f }, { 4.0f, -12, 1.5f }, { 10.0f, -9, 0.42f }, { 19.0f, -18, 0.35f }, { 29, -28, 0.3f }, { 0, 0, 0 } } },
    { 65, { { 1, 0, 3.4f }, { 4.0f, -11, 0.65f }, { 9.12f, -13, 0.25f }, { 16.5f, -22, 0.2f }, { 0, 0, 0 }, { 0, 0, 0 } } },
    { 79, { { 1, 0, 1.3f }, { 3.75f, -19, 0.4f }, { 8.2f, -24, 0.18f }, { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 } } },
    { 96, { { 1, 0, 0.5f }, { 3.3f, -30, 0.15f }, { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 } } } };
constexpr Bar vibraphone[] {
    { 53, { { 1, 0, 13 }, { 4.0f, -12, 2.6f }, { 10.9f, -9, 1.0f }, { 20.0f, -20, 0.8f }, { 25.7f, -22, 0.5f }, { 33, -30, 0.4f } } },
    { 64, { { 1, 0, 17 }, { 4.0f, -10, 3.4f }, { 9.85f, -9, 0.6f }, { 19.85f, -18, 0.45f }, { 25, -28, 0.4f }, { 0, 0, 0 } } },
    { 74, { { 1, 0, 13 }, { 4.0f, -15, 1.4f }, { 8.5f, -17, 0.5f }, { 12.5f, -26, 0.5f }, { 16.5f, -32, 0.3f }, { 0, 0, 0 } } },
    { 89, { { 1, 0, 6 }, { 3.7f, -22, 0.7f }, { 6.9f, -32, 0.35f }, { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 } } } };
constexpr Bar xylophone[] {
    { 60, { { 1, 0, 2.9f }, { 3.02f, -8, 1.1f }, { 7.05f, -5, 0.6f }, { 12.9f, -12, 0.35f }, { 20, -22, 0.2f }, { 0, 0, 0 } } },
    { 72, { { 1, 0, 2.2f }, { 3.02f, -9, 0.6f }, { 6.68f, -7, 0.4f }, { 11.5f, -18, 0.25f }, { 0, 0, 0 }, { 0, 0, 0 } } },
    { 84, { { 1, 0, 1.1f }, { 3.0f, -12, 0.35f }, { 5.7f, -16, 0.4f }, { 9.4f, -28, 0.15f }, { 0, 0, 0 }, { 0, 0, 0 } } },
    { 108, { { 1, 0, 0.3f }, { 2.78f, -20, 0.15f }, { 5.0f, -32, 0.08f }, { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 } } } };
constexpr Bar glockenspiel[] {
    { 79, { { 1, 0, 12.5f }, { 3.04f, -12, 1.4f }, { 5.72f, -9, 0.6f }, { 8.98f, -14, 1.6f }, { 9.7f, -13, 0.5f }, { 13.8f, -20, 1.0f } } },
    { 91, { { 1, 0, 6.5f }, { 2.9f, -17, 0.8f }, { 5.42f, -12, 0.45f }, { 9.0f, -26, 0.5f }, { 0, 0, 0 }, { 0, 0, 0 } } },
    { 108, { { 1, 0, 2.0f }, { 2.74f, -15, 0.4f }, { 5.2f, -28, 0.3f }, { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 } } } };
constexpr Bar tubular[] { // the pitch that is heard is an octave under the second, though hardly anything is there
    { 60, { { 1.235f, -20, 40 }, { 2.0f, -6, 25 }, { 2.95f, -4, 12.5f }, { 4.07f, -1, 9 }, { 5.33f, -4, 5.2f }, { 6.7f, -5, 3.4f } } },
    { 72, { { 1.24f, -15, 24 }, { 2.0f, -5, 14 }, { 2.94f, -2, 7 }, { 4.0f, -4, 3.2f }, { 5.2f, -8, 1.8f }, { 6.45f, -10, 1.1f } } },
    { 84, { { 1.24f, -14, 14 }, { 2.0f, -4, 7 }, { 2.9f, -5, 3 }, { 3.95f, -10, 1.3f }, { 5.05f, -15, 0.8f }, { 0, 0, 0 } } } };
constexpr Bar balafon[] {
    { 61, { { 1, 0, 1.3f }, { 3.6f, -15, 0.6f }, { 8.1f, -10, 0.45f }, { 12.3f, -14, 0.5f }, { 0, 0, 0 }, { 0, 0, 0 } } },
    { 72, { { 1, 0, 0.8f }, { 2.95f, -14, 0.6f }, { 5.65f, -10, 0.5f }, { 9.4f, -20, 0.3f }, { 0, 0, 0 }, { 0, 0, 0 } } },
    { 89, { { 1, 0, 0.5f }, { 2.8f, -24, 0.4f }, { 5.2f, -34, 0.3f }, { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 } } } };
constexpr Bar kalimba[] { // the second is a neighbour that sounds along
    { 48, { { 1, 0, 6 }, { 1.335f, -24, 2.0f }, { 3.05f, -28, 2.0f }, { 6.35f, -8, 0.6f }, { 17.5f, -26, 0.2f }, { 0, 0, 0 } } },
    { 60, { { 1, 0, 4 }, { 1.35f, -22, 1.6f }, { 2.9f, -30, 1.2f }, { 6.6f, -8, 0.32f }, { 17.4f, -28, 0.12f }, { 0, 0, 0 } } },
    { 80, { { 1, 0, 2 }, { 1.27f, -28, 1.0f }, { 2.6f, -34, 0.7f }, { 6.5f, -15, 0.2f }, { 0, 0, 0 }, { 0, 0, 0 } } } };
constexpr Bar steelPan[] {
    { 60, { { 1, 0, 1.4f }, { 2.02f, -9, 1.3f }, { 3.02f, -16, 1.1f }, { 4.03f, -13, 1.0f }, { 5.96f, -14, 0.7f }, { 8.05f, -13, 0.6f } } },
    { 72, { { 1, 0, 1.3f }, { 2.01f, -7, 1.0f }, { 3.0f, -16, 1.0f }, { 4.01f, -7, 0.8f }, { 5.03f, -7, 0.6f }, { 6.0f, -16, 0.5f } } },
    { 84, { { 1, 0, 1.0f }, { 1.99f, -4, 0.7f }, { 2.96f, -15, 0.5f }, { 3.97f, -8, 0.4f }, { 5.0f, -20, 0.4f }, { 0, 0, 0 } } } };
constexpr Bar musicBox[] {
    { 60, { { 1, 0, 3.2f }, { 6.27f, -16, 0.8f }, { 17.5f, -24, 0.25f }, { 2.0f, -32, 1.4f }, { 0, 0, 0 }, { 0, 0, 0 } } },
    { 96, { { 1, 0, 1.4f }, { 6.2f, -26, 0.25f }, { 2.0f, -34, 0.6f }, { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 } } } };
constexpr Bar glass[] {
    { 60, { { 1, 0, 3.6f }, { 2.32f, -10, 2.4f }, { 4.25f, -15, 1.4f }, { 6.63f, -20, 0.8f }, { 9.38f, -26, 0.5f }, { 0, 0, 0 } } },
    { 96, { { 1, 0, 1.6f }, { 2.32f, -16, 0.9f }, { 4.25f, -26, 0.4f }, { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 } } } };
constexpr Bar bowl[] { // pairs that lie close together, which beat
    { 48, { { 1, 0, 26 }, { 1.004f, -4, 24 }, { 2.71f, -6, 14 }, { 2.725f, -9, 13 }, { 5.02f, -12, 7 }, { 7.9f, -18, 4 } } },
    { 84, { { 1, 0, 12 }, { 1.003f, -4, 11 }, { 2.76f, -12, 5 }, { 2.77f, -15, 5 }, { 5.1f, -22, 2 }, { 0, 0, 0 } } } };
constexpr Bar stones[] {
    { 60, { { 1, 0, 1.0f }, { 2.76f, -6, 0.5f }, { 5.4f, -9, 0.3f }, { 8.93f, -14, 0.2f }, { 13.3f, -20, 0.12f }, { 0, 0, 0 } } },
    { 96, { { 1, 0, 0.4f }, { 2.76f, -14, 0.2f }, { 5.4f, -22, 0.1f }, { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 } } } };
constexpr Bar gong[] {
    { 36, { { 1, 0, 14 }, { 1.52f, -4, 9 }, { 2.03f, -3, 12 }, { 2.74f, -8, 7 }, { 3.36f, -9, 5 }, { 4.6f, -12, 4 } } },
    { 72, { { 1, 0, 6 }, { 1.52f, -7, 4 }, { 2.03f, -6, 4 }, { 2.74f, -13, 2 }, { 3.36f, -16, 1.6f }, { 4.6f, -22, 1 } } } };

struct Kind { const char* name; const Bar* bars; int many; float hardness, knock, tube, level; bool rings; };
template <size_t N> constexpr Kind kind (const char* name, const Bar (&b)[N], float hardness, float knock, float tube, float level, bool rings) { return { name, b, (int) N, hardness, knock, tube, level, rings }; }
// Whether letting go leaves it ringing; how loud each is so that all are alike
const std::array<Kind, 13> kinds { kind ("Marimba", marimba, 0.4f, 0.5f, 1.0f, 1.0f, true), kind ("Vibraphone", vibraphone, 0.45f, 0.15f, 1.0f, 0.75f, false), kind ("Xylophone", xylophone, 0.7f, 0.7f, 0.7f, 0.95f, true),
    kind ("Glockenspiel", glockenspiel, 0.75f, 0.35f, 0.0f, 0.65f, true), kind ("Tubular bells", tubular, 0.65f, 0.3f, 0.0f, 0.42f, false), kind ("Balafon", balafon, 0.55f, 0.8f, 0.9f, 1.1f, true),
    kind ("Kalimba", kalimba, 0.5f, 0.35f, 0.3f, 0.95f, true), kind ("Steel pan", steelPan, 0.45f, 0.2f, 0.0f, 0.85f, true), kind ("Music box", musicBox, 0.7f, 0.2f, 0.0f, 0.8f, true),
    kind ("Glass", glass, 0.5f, 0.15f, 0.0f, 0.8f, true), kind ("Singing bowl", bowl, 0.35f, 0.1f, 0.0f, 0.55f, true), kind ("Stones", stones, 0.75f, 0.8f, 0.2f, 1.0f, true), kind ("Gong", gong, 0.3f, 0.2f, 0.0f, 0.5f, true) };

juce::StringArray kindNames() { juce::StringArray s; for (const auto& k : kinds) s.add (k.name); return s; }

/** The bar for a key between those that were measured. */
void between (const Kind& k, float key, Overtone* out)
{
    int i = 0;
    while (i + 2 < k.many && key > (float) k.bars[i + 1].key) ++i;
    const auto& a = k.bars[i];
    const auto& b = k.bars[juce::jmin (i + 1, k.many - 1)];
    const auto t = b.key == a.key ? 0.0f : juce::jlimit (-0.6f, 1.6f, (key - (float) a.key) / (float) (b.key - a.key));
    for (int m = 0; m < 6; ++m)
    {
        const auto &p = a.o[m], &q = b.o[m];
        if (p.ratio <= 0.0f) { out[m] = {}; continue; }
        const auto to = q.ratio > 0.0f ? q : Overtone { p.ratio, p.db - 24.0f, p.seconds * 0.4f }; // fades out on the way up
        out[m] = { p.ratio + juce::jlimit (0.0f, 1.0f, t) * (to.ratio - p.ratio), juce::jmin (0.0f, p.db + t * (to.db - p.db)), p.seconds * std::pow (to.seconds / p.seconds, t) };
    }
}

//==============================================================================
/** Struck and plucked bars, tines and pans, by adding up the few ways in which each vibrates. */
class Mallets final : public PolyModule
{
public:
    enum Playing { struck, rolled, bowed };
    Mallets() : PolyModule ({ "mallets", "Modelled Mallets", "Bars, bells, tines and pans that are struck, rolled or bowed, worked out as you play", 0xffe8b45c, true, "Mallets" })
    {
        instrument = &add (Param::choice ("instrument", "Instrument", kindNames(), 0));
        other = &add (Param::choice ("other", "Turning into", kindNames(), 0));
        blend = &add (Param::percent ("blend", "How far", 0.0f));
        playing = &add (Param::choice ("playing", "Played", { "Struck", "Rolled", "Bowed" }, struck));
        rollSpeed = &add (Param::logarithmic ("rollSpeed", "Roll speed", 2.0f, 30.0f, 13.0f, "/s"));
        hardness = &add (Param::percent ("hardness", "Mallet", 0.5f));
        touch = &add (Param::percent ("touch", "Touch", 0.7f));
        place = &add (Param::percent ("place", "Place", 0.58f));
        knock = &add (Param::percent ("knock", "Knock", 0.4f));
        overtones = &add (Param::linear ("overtones", "Overtones", -24.0f, 24.0f, 0.0f, "dB", 1));
        stretch = &add (Param::linear ("stretch", "Stretch", 50.0f, 150.0f, 100.0f, "%"));
        ring = &add (Param::logarithmic ("ring", "Ring", 0.05f, 6.0f, 1.0f, "x"));
        dark = &add (Param::percent ("dark", "Dull", 0.0f));
        tube = &add (Param::percent ("tube", "Tube", 0.5f));
        damper = &add (Param::choice ("damper", "When let go", { "As it does", "Damped", "Rings on" }, 0));
        release = &add (Param::logarithmic ("release", "Damping", 20.0f, 4000.0f, 180.0f, "ms"));
        motor = &add (Param::logarithmic ("motor", "Motor", 0.3f, 12.0f, 5.0f, "Hz"));
        motorDepth = &add (Param::percent ("motorDepth", "Motor depth", 0.0f));
        spread = &add (Param::percent ("spread", "Spread", 0.35f));
        detune = &add (Param::linear ("detune", "Out of tune", 0.0f, 40.0f, 0.0f, "ct", 1));
        bendRange = &add (Param::linear ("bendRange", "Bend", 0.0f, 12.0f, 2.0f, "st"));
        volume = &add (Param::linear ("volume", "Volume", -24.0f, 12.0f, 0.0f, "dB", 1));
        for (auto& s : shown) s = 0.0f;
    }

    juce::String madeBy() const override { return "measured on VCSL's recordings (CC0) and Jeff Learman's jSteelDrum (public domain)"; }
    bool isBusy() const noexcept override { return false; }

    std::vector<Page> panel() override
    {
        Graph g;
        g.type = Graph::Type::picture;
        g.live = true;
        g.watched = { "instrument" };
        g.picture = [this] (juce::Graphics& to, juce::Rectangle<float> r)
        {
            // The bars, from the lowest to the highest, with those lit that sound
            r = r.reduced (10.0f, 6.0f);
            const auto w = r.getWidth() / 61.0f;
            for (int k = 0; k < 61; ++k)
            {
                const auto lit = juce::jlimit (0.0f, 1.0f, 1.0f + 0.3f * std::log10 (shown[(size_t) (k + 36)].load (std::memory_order_relaxed) + 1.0e-5f));
                const auto tall = r.getHeight() * (1.0f - 0.55f * (float) k / 60.0f);
                to.setColour (juce::Colour (info.accent).withAlpha ((juce::MidiMessage::isMidiNoteBlack (k + 36) ? 0.16f : 0.3f) + 0.7f * lit));
                to.fillRoundedRectangle (juce::Rectangle<float> (w - 1.5f, tall).withCentre ({ r.getX() + w * ((float) k + 0.5f), r.getCentreY() }), 2.0f);
            }
        };
        return { { "Mallets", {
                     { { "Instrument", 1.0f, { { { "instrument", "" }, { "other", "Turning into" }, { "blend", "How far" } } }, g } },
                     { { "Mallet", 1.0f, { { { "playing", "" }, { "rollSpeed", "Roll", {}, "playing", rolled }, { "hardness", "Hardness" }, { "touch", "Touch" }, { "place", "Place" }, { "knock", "Knock" } } } },
                       { "Bars", 1.0f, { { { "overtones", "Overtones" }, { "stretch", "Stretch" }, { "ring", "Ring" }, { "dark", "Dull" }, { "detune", "Out of tune" } } } } },
                     } },
                 { "Tubes and output", {
                     { { "Below them", 1.0f, { { { "tube", "Tubes" }, { "motor", "Motor" }, { "motorDepth", "Depth" }, { "damper", "Let go" }, { "release", "Damping" } } } },
                       { "Output", 0.5f, { { { "spread", "Spread" }, { "bendRange", "Bend" }, { "volume", "Volume" } } } } } } } };
    }

protected:
    void ready() override { drift = 1.0f - std::exp (-1.0f / (0.004f * rate)); }
    void silence() override
    {
        for (auto& v : voices) v = {};
        turn = 0.0f; seed = 5; clock = 0;
        for (auto& s : shown) s = 0.0f;
    }

    void press_ (int key, float velocity) override
    {
        Voice* v = nullptr;
        for (auto& x : voices) if (x.key == key && x.sounds) { v = &x; break; }
        const auto isNew = v == nullptr;
        if (isNew)
        {
            for (auto& x : voices) if (! x.sounds) { v = &x; break; }
            if (v == nullptr) { v = &voices[0]; for (auto& x : voices) if ((x.held ? 1.0e3f : 0.0f) + x.loud < (v->held ? 1.0e3f : 0.0f) + v->loud) v = &x; }
            *v = {};
            v->key = key;
        }
        v->sounds = v->held = true;
        v->since = clock;
        v->velocity = velocity;
        v->next = rate / rollSpeed->natural();
        tune (*v, true);
        if (playing->choiceIndex() != bowed) strike (*v, velocity, hardness->get());
        else if (isNew) for (int m = 0; m < 2; ++m) v->y[m] = 1.0e-4f;
    }
    void letGo (int key) override { for (auto& v : voices) if (v.key == key && v.held) { v.held = false; tune (v, false); } }

    void render (float* l, float* r, int n) override
    {
        const auto how = playing->choiceIndex();
        const auto speed = motor->natural(), depth = juce::jlimit (0.0f, 1.0f, motorDepth->get() + wheel);
        turn += speed * (float) n / rate; turn -= std::floor (turn);
        clock += n;
        const auto apart = spread->get();
        const auto bends = bend * bendRange->natural();
        const auto mark = blend->get() + 3.0f * (float) other->choiceIndex() + 60.0f * (float) instrument->choiceIndex() + 0.37f * stretch->natural() + 11.0f * ring->natural() + 5.3f * dark->get() + 0.011f * release->natural() + 71.0f * (float) damper->choiceIndex() + 1.7f * detune->natural() + 0.71f * bends;
        const auto changed = mark != markWas;
        markWas = mark;
        for (auto& v : voices)
        {
            if (! v.sounds) continue;
            if (changed) tune (v, false);
            if (how == rolled && v.held && (v.next -= (float) n) <= 0.0f)
            {
                // The other hand, which is never quite like the first; pressing makes it louder
                v.next += rate / rollSpeed->natural() * (1.0f + 0.06f * random());
                v.other = ! v.other;
                strike (v, juce::jlimit (0.02f, 1.0f, v.velocity * (v.other ? 0.88f : 1.0f) * (1.0f + 0.07f * random()) * (0.75f + 0.5f * press)), hardness->get() + 0.03f * random() - (v.other ? 0.04f : 0.0f));
            }
            const auto pan = juce::jlimit (-1.0f, 1.0f, apart * ((float) v.key - 66.0f) / 30.0f);
            const auto left = std::sqrt (0.5f * (1.0f - pan)), right = std::sqrt (0.5f * (1.0f + pan));
            // The tubes open and shut: what they add comes and goes, a little differently for each
            const auto shut = depth > 0.0f ? 0.5f + 0.5f * std::sin (twoPi * (turn + 0.02f * (float) (v.key % 5))) : 0.0f;
            const auto isBowed = how == bowed && v.held;
            float sum[chunk] {};
            auto size = 0.0f;
            for (int m = 0; m < modes; ++m)
            {
                if (v.c[m] == 0.0f && v.s[m] == 0.0f) continue;
                auto x = v.x[m], y = v.y[m], due = v.due[m];
                const auto c = v.c[m], s = v.s[m], goes = v.level[m] * (m == 0 ? 1.0f - 0.85f * depth * shut : 1.0f - 0.35f * depth * shut);
                auto was = v.was[m];
                const auto g = v.lags[m] ? was + (goes - was) * (1.0f - std::exp (-(float) n / (0.012f * rate))) : goes;
                const auto step = (g - was) / (float) n;
                if (isBowed && m < 3)
                {
                    // A bow puts back what is lost, up to how hard it is drawn
                    const auto now = std::sqrt (x * x + y * y), goal = (m == 0 ? 0.42f : m == 1 ? 0.05f : 0.02f) * (0.15f + 0.85f * juce::jmax (v.velocity, press));
                    const auto grow = 1.0f + juce::jlimit (-0.002f, 0.004f, 0.0022f * (1.0f - now / goal)) * (float) n * 0.12f + 0.00002f * random();
                    x *= grow; y *= grow;
                    if (now < 1.0e-5f) y += 1.0e-4f;
                }
                for (int i = 0; i < n; ++i)
                {
                    if (due > 1.0e-6f) { const auto d = due * v.rise[m]; due -= d; y += d; }
                    const auto nx = c * x - s * y;
                    y = s * x + c * y;
                    x = nx;
                    was += step;
                    sum[i] += was * x;
                }
                v.x[m] = x; v.y[m] = y; v.due[m] = due; v.was[m] = g;
                size += (std::abs (x) + std::abs (y) + due) * v.level[m];
            }
            // The mallet itself, against wood or metal
            if (v.tap > 1.0e-5f)
                for (int i = 0; i < n; ++i)
                {
                    v.tapLow += (random() - v.tapLow) * v.tapTone;
                    v.tapHigh += (v.tapLow - v.tapHigh) * 0.03f;
                    sum[i] += (v.tapLow - v.tapHigh) * v.tap;
                    v.tap *= v.tapFall;
                }
            for (int i = 0; i < n; ++i) { l[i] += sum[i] * left; r[i] += sum[i] * right; }
            v.loud = size;
            shown[(size_t) v.key].store (size, std::memory_order_relaxed);
            if (size < 1.5e-5f && v.tap <= 1.0e-5f && ! (how != struck && v.held)) { v.sounds = false; shown[(size_t) v.key] = 0.0f; }
        }
    }

private:
    static constexpr int modes = 6;
    struct Voice
    {
        int key = -1;
        bool sounds = false, held = false, other = false;
        float velocity = 0, next = 0, loud = 0;
        juce::int64 since = 0;
        float x[modes] {}, y[modes] {}, c[modes] {}, s[modes] {}, due[modes] {}, rise[modes] {}, level[modes] {}, was[modes] {}, hz[modes] {}, db[modes] {};
        bool lags[modes] {};
        float tap = 0, tapTone = 0, tapFall = 0, tapLow = 0, tapHigh = 0;
    };

    /** Works out how each of its overtones turns and dies away. */
    void tune (Voice& v, bool fresh)
    {
        const auto& a = kinds[(size_t) juce::jlimit (0, (int) kinds.size() - 1, instrument->choiceIndex())];
        const auto& b = kinds[(size_t) juce::jlimit (0, (int) kinds.size() - 1, other->choiceIndex())];
        Overtone o[modes], p[modes];
        between (a, (float) v.key, o);
        const auto far = blend->get();
        if (far > 0.0f)
        {
            between (b, (float) v.key, p);
            for (int m = 0; m < modes; ++m)
            {
                if (o[m].ratio <= 0.0f) o[m] = { p[m].ratio, -60.0f, p[m].seconds };
                if (p[m].ratio <= 0.0f) p[m] = { o[m].ratio, -60.0f, o[m].seconds };
                if (o[m].ratio <= 0.0f) continue;
                o[m] = { o[m].ratio * std::pow (p[m].ratio / o[m].ratio, far), o[m].db + far * (p[m].db - o[m].db), o[m].seconds * std::pow (p[m].seconds / o[m].seconds, far) };
            }
        }
        const auto rings = damper->choiceIndex() == 2 || (damper->choiceIndex() == 0 && (far < 0.5f ? a : b).rings);
        const auto f1 = hertz ((float) v.key + 0.01f * detune->natural() * luck (v.key) + bend * bendRange->natural());
        for (int m = 0; m < modes; ++m)
        {
            auto hz = f1 * std::pow (o[m].ratio, 0.01f * stretch->natural());
            if (o[m].ratio <= 0.0f || hz > 0.45f * rate || hz > 18000.0f) { v.c[m] = v.s[m] = 0.0f; v.level[m] = 0.0f; v.x[m] = v.y[m] = v.due[m] = 0.0f; continue; }
            auto seconds = o[m].seconds * ring->natural() / (1.0f + dark->get() * 6.0f * hz / 2000.0f);
            if (! v.held && ! rings) seconds = juce::jmin (seconds, 0.001f * release->natural() * 2.0f);
            const auto fall = std::exp (-6.9078f / (juce::jmax (0.01f, seconds) * rate)), w = twoPi * hz / rate;
            v.hz[m] = hz;
            v.c[m] = fall * std::cos (w); v.s[m] = fall * std::sin (w);
            v.db[m] = o[m].db;
            v.level[m] = 1.0f;
            // A pan's higher parts are fed by its lowest, and come a little after it
            v.lags[m] = instrument->choiceIndex() == 7 && m > 0;
            if (fresh && v.was[m] == 0.0f && ! v.lags[m]) v.was[m] = 1.0f;
            v.rise[m] = 1.0f - std::exp (-1.0f / (juce::jmin (0.0008f, 0.15f / hz) * rate));
        }
    }

    void strike (Voice& v, float velocity, float hard)
    {
        const auto& a = kinds[(size_t) juce::jlimit (0, (int) kinds.size() - 1, instrument->choiceIndex())];
        const auto soft = touch->get();
        // How long the mallet stays: a soft one, or a gentle stroke, lets fewer of the overtones through
        const auto held = [] (float h) { return 0.0016f * std::pow (0.09f, h); };
        const auto usual = held (a.hardness), now = held (juce::jlimit (0.0f, 1.1f, a.hardness + (hard - 0.5f) * 1.1f + (velocity - 0.75f) * 0.75f * soft));
        const auto through = [] (float hz, float seconds) { const auto q = hz * seconds * 2.2f; return 1.0f / (1.0f + q * q); };
        const auto loud = a.level * 0.4f * std::pow (velocity, 0.4f + 1.4f * soft) * std::pow (2.0f, -((float) v.key - 66.0f) / 60.0f);
        const auto at = 0.5f * place->get(); // from the end to the middle
        const auto base = through (v.hz[0], now) / through (v.hz[0], usual);
        float blows[modes] {}, sum = 0.0f;
        for (int m = 0; m < modes; ++m)
        {
            if (v.c[m] == 0.0f && v.s[m] == 0.0f) continue;
            const auto shape = [m] (float x)
            {
                const auto k = ((float) m + 1.5f) * juce::MathConstants<float>::pi, d = k * (x - 0.5f);
                return 0.08f + std::abs (m % 2 == 0 ? std::cos (d) : std::sin (d));
            };
            const auto where = juce::jlimit (0.05f, 1.7f, shape (at) / shape (0.29f));
            const auto bright = juce::jmin (4.0f, through (v.hz[m], now) / through (v.hz[m], usual) / juce::jmax (0.4f, base));
            auto g = loud * juce::Decibels::decibelsToGain (v.db[m] + (m > 0 ? overtones->natural() * juce::jmin (1.0f, 0.5f + 0.25f * (float) m) : 0.0f)) * where * bright;
            if (m == 0) g *= 1.0f + a.tube * (tube->get() - 0.5f);
            blows[m] = g; sum += g;
        }
        // No blow is harder than a hand can give; and what swings already takes up less of each, or a fast roll on long bars would grow without end
        const auto fair = juce::jmin (1.0f, 1.6f / juce::jmax (1.0e-6f, sum));
        for (int m = 0; m < modes; ++m)
        {
            const auto g = blows[m] * fair, there = std::sqrt (v.x[m] * v.x[m] + v.y[m] * v.y[m]) + v.due[m], full = there / (2.0f * g + 1.0e-6f);
            v.due[m] += g / (1.0f + full * full);
        }
        v.tap += 0.55f * loud * knock->get() * (0.25f + a.knock) * (0.4f + velocity * 0.6f);
        const auto tone = 500.0f * std::pow (14.0f, juce::jlimit (0.0f, 1.0f, a.hardness + 0.8f * (hard - 0.5f)));
        v.tapTone = 1.0f - std::exp (-twoPi * juce::jmin (tone, 0.4f * rate) / rate);
        v.tapFall = std::exp (-1.0f / ((0.0035f + 0.006f * (1.0f - hard)) * rate));
    }

    Param *instrument, *other, *blend, *playing, *rollSpeed, *hardness, *touch, *place, *knock, *overtones, *stretch, *ring, *dark, *tube, *damper, *release, *motor, *motorDepth, *spread, *detune, *bendRange;
    std::array<Voice, 28> voices;
    float turn = 0, drift = 0, markWas = 0;
    juce::int64 clock = 0;
    std::array<std::atomic<float>, 128> shown;
};
} // namespace

std::unique_ptr<Module> createMallets() { return std::make_unique<Mallets>(); }

const std::vector<LaterSound>& malletSounds()
{
    enum { mar, vib, xyl, glo, tub, bal, kal, pan, box, gla, bow, sto, gon };
    enum { rolled = 1, bowed = 2 };
    enum { damped = 1, ringsOn = 2 };
    static const std::vector<LaterSound> sounds {
        { "Modelled Mallets", "Marimbas", {} },
        { "Soft Marimba", "Marimbas", { { "hardness", 0.22f }, { "knock", 0.15f }, { "tube", 0.8f }, { "volume", 2 } } },
        { "Hard Marimba", "Marimbas", { { "hardness", 0.8f }, { "knock", 0.6f } } },
        { "Marimba Roll", "Marimbas", { { "playing", rolled }, { "hardness", 0.3f }, { "rollSpeed", 14 }, { "knock", 0.15f }, { "volume", -2 } } },
        { "Bass Marimba", "Marimbas", { { "hardness", 0.12f }, { "tube", 1 }, { "place", 1 }, { "knock", 0.3f }, { "volume", 3 } } },
        { "Marimba at the Edge", "Marimbas", { { "place", 0.08f }, { "hardness", 0.6f }, { "overtones", 4 }, { "volume", 2 } } },
        { "Damped Marimba", "Marimbas", { { "ring", 0.3f }, { "damper", damped }, { "release", 60 }, { "hardness", 0.6f }, { "volume", 2 } } },
        { "Vibraphone", "Vibraphones", { { "instrument", vib } } },
        { "Vibraphone, Motor On", "Vibraphones", { { "instrument", vib }, { "motor", 5.2f }, { "motorDepth", 0.6f } } },
        { "Slow Motor", "Vibraphones", { { "instrument", vib }, { "motor", 1.6f }, { "motorDepth", 0.8f }, { "hardness", 0.35f }, { "volume", 1 } } },
        { "Bowed Vibraphone", "Vibraphones", { { "instrument", vib }, { "playing", bowed }, { "release", 900 } } },
        { "Bright Jazz Vibes", "Vibraphones", { { "instrument", vib }, { "hardness", 0.75f }, { "place", 0.35f }, { "motorDepth", 0.25f }, { "motor", 6.5f } } },
        { "Cool Jazz Vibes", "Vibraphones", { { "instrument", vib }, { "hardness", 0.2f }, { "place", 0.8f }, { "motor", 3.4f }, { "motorDepth", 0.45f }, { "volume", 2 } } },
        { "Vibes in a Dream", "Vibraphones", { { "instrument", vib }, { "damper", ringsOn }, { "motor", 0.7f }, { "motorDepth", 0.7f }, { "ring", 1.6f }, { "hardness", 0.3f }, { "spread", 0.9f } } },
        { "Xylophone", "Xylophones", { { "instrument", xyl } } },
        { "Rubber on Xylophone", "Xylophones", { { "instrument", xyl }, { "hardness", 0.25f }, { "volume", 2 } } },
        { "Dancing Bones", "Xylophones", { { "instrument", xyl }, { "hardness", 0.9f }, { "ring", 0.4f }, { "knock", 0.8f }, { "stretch", 106 } } },
        { "Xylophone Roll", "Xylophones", { { "instrument", xyl }, { "playing", rolled }, { "rollSpeed", 18 }, { "hardness", 0.55f }, { "volume", -2 } } },
        { "Balafon", "Xylophones", { { "instrument", bal }, { "detune", 12 } } },
        { "Village Balafon", "Xylophones", { { "instrument", bal }, { "detune", 26 }, { "hardness", 0.75f }, { "overtones", 6 }, { "knock", 0.7f } } },
        { "Stone Chimes", "Xylophones", { { "instrument", sto }, { "ring", 1.6f } } },
        { "Tuned Pebbles", "Xylophones", { { "instrument", sto }, { "ring", 0.25f }, { "knock", 0.9f }, { "volume", 3 } } },
        { "Glockenspiel", "Bells", { { "instrument", glo } } },
        { "Soft Glockenspiel", "Bells", { { "instrument", glo }, { "hardness", 0.2f }, { "knock", 0.05f }, { "volume", 2 } } },
        { "Celesta-like", "Bells", { { "instrument", glo }, { "hardness", 0.12f }, { "tube", 1 }, { "damper", damped }, { "release", 350 }, { "ring", 0.45f }, { "overtones", -8 }, { "knock", 0.2f }, { "volume", 3 } } },
        { "Tubular Bells", "Bells", { { "instrument", tub }, { "release", 600 } } },
        { "Church in the Valley", "Bells", { { "instrument", tub }, { "damper", ringsOn }, { "hardness", 0.35f }, { "ring", 1.5f }, { "volume", -1 } } },
        { "Hammered Tubes", "Bells", { { "instrument", tub }, { "hardness", 0.85f }, { "knock", 0.7f }, { "ring", 0.4f } } },
        { "Singing Bowl", "Bells", { { "instrument", bow } } },
        { "Bowed Bowl", "Bells", { { "instrument", bow }, { "playing", bowed }, { "damper", ringsOn }, { "volume", 2 } } },
        { "Temple Gong", "Bells", { { "instrument", gon } } },
        { "Little Gongs", "Bells", { { "instrument", gon }, { "ring", 0.3f }, { "hardness", 0.75f }, { "detune", 15 }, { "volume", 1 } } },
        { "Struck Glasses", "Bells", { { "instrument", gla } } },
        { "Glass Harp", "Bells", { { "instrument", gla }, { "playing", bowed }, { "release", 700 }, { "volume", 1 } } },
        { "Kalimba", "Plucked tines", { { "instrument", kal } } },
        { "Kalimba by the Fire", "Plucked tines", { { "instrument", kal }, { "hardness", 0.3f }, { "tube", 0.9f }, { "detune", 8 }, { "volume", 1 } } },
        { "Buzzing Mbira", "Plucked tines", { { "instrument", kal }, { "hardness", 0.85f }, { "overtones", 12 }, { "detune", 18 }, { "knock", 0.7f } } },
        { "Music Box", "Plucked tines", { { "instrument", box } } },
        { "Old Music Box", "Plucked tines", { { "instrument", box }, { "detune", 22 }, { "knock", 0.7f }, { "ring", 0.6f }, { "hardness", 0.65f } } },
        { "Steel Pan", "Pans", { { "instrument", pan } } },
        { "Soft Steel Pan", "Pans", { { "instrument", pan }, { "hardness", 0.25f }, { "volume", 2 } } },
        { "Steel Pan Roll", "Pans", { { "instrument", pan }, { "playing", rolled }, { "rollSpeed", 16 }, { "hardness", 0.4f }, { "volume", -3 } } },
        { "Hand Pan", "Pans", { { "instrument", pan }, { "other", bow }, { "blend", 0.4f }, { "hardness", 0.2f }, { "overtones", -4 }, { "volume", 3 } } },
        { "Marimba into Glass", "Impossible", { { "other", gla }, { "blend", 0.5f }, { "ring", 1.8f } } },
        { "Vibes of Stone", "Impossible", { { "instrument", vib }, { "other", sto }, { "blend", 0.6f }, { "damper", ringsOn }, { "ring", 2 } } },
        { "Squashed Bells", "Impossible", { { "instrument", tub }, { "stretch", 72 }, { "damper", ringsOn }, { "volume", 1 } } },
        { "Stretched Tines", "Impossible", { { "instrument", kal }, { "stretch", 128 }, { "overtones", 10 }, { "ring", 2.5f } } },
        { "Endless Bars", "Impossible", { { "instrument", vib }, { "ring", 6 }, { "damper", ringsOn }, { "hardness", 0.3f }, { "motor", 0.4f }, { "motorDepth", 0.5f }, { "spread", 1 } } },
        { "Clockwork Forest", "Impossible", { { "instrument", box }, { "other", bal }, { "blend", 0.45f }, { "detune", 14 }, { "spread", 1 }, { "knock", 0.8f } } },
        { "Bowed Marimba", "Impossible", { { "playing", bowed }, { "release", 500 }, { "tube", 1 }, { "volume", 2 } } },
        { "Hail on Glass", "Impossible", { { "instrument", gla }, { "other", xyl }, { "blend", 0.3f }, { "playing", rolled }, { "rollSpeed", 9 }, { "hardness", 0.8f }, { "ring", 0.5f }, { "volume", -2 } } },
        { "Moon Gongs", "Impossible", { { "instrument", gon }, { "other", bow }, { "blend", 0.5f }, { "stretch", 118 }, { "ring", 2.5f }, { "motorDepth", 0.4f }, { "motor", 0.8f }, { "volume", 2 } } },
    };
    return sounds;
}

} // namespace ek
