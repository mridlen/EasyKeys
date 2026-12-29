#include "Later.h"
#include "VoiceParts.h"
#include "../effects/EffectTools.h"

namespace ek
{
namespace
{
using namespace parts;
constexpr int most = 64, bars = 16, points = 8, spectraDrawn = 0;

/** How loud each partial is, and where: whole multiples of the note, or not. */
struct Spectrum { std::array<float, most> loud {}, up {}; }; // up: octaves above the note

struct Recipe { const char* name; float (*loud) (int n); float (*ratio) (int n); };
float whole (int n) { return (float) n; }
float wobble (int n) { const auto h = ((juce::uint32) n * 2654435761u) >> 8; return (float) (h & 0xffff) / 65535.0f; }
float near (float n, float middle, float wide) { const auto d = (n - middle) / wide; return std::exp (-d * d); }
const Recipe recipes[] {
    { "Drawn by you", nullptr, whole },
    { "Saw", [] (int n) { return 1.0f / (float) n; }, whole },
    { "Square", [] (int n) { return n % 2 == 1 ? 1.0f / (float) n : 0.0f; }, whole },
    { "Triangle", [] (int n) { return n % 2 == 1 ? 1.0f / (float) (n * n) : 0.0f; }, whole },
    { "Sine", [] (int n) { return n == 1 ? 1.0f : 0.0f; }, whole },
    { "Organ", [] (int n) { return n == 1 || n == 2 || n == 3 || n == 4 || n == 6 || n == 8 || n == 12 || n == 16 ? 0.8f / std::sqrt ((float) n) : 0.0f; }, whole },
    { "Reeds", [] (int n) { return 0.3f + 0.7f * near ((float) n, 7, 5) * (n < 40 ? 1.0f : 0.2f) - (n > 24 ? 0.25f : 0.0f); }, whole },
    { "Vowel oo", [] (int n) { return 1.0f * near ((float) n, 1, 1.2f) + 0.35f * near ((float) n, 3.2f, 1) + 0.03f / (float) n; }, whole },
    { "Vowel ah", [] (int n) { return 0.35f / (float) n + 1.0f * near ((float) n, 3, 1.1f) + 0.8f * near ((float) n, 4.6f, 1) + 0.35f * near ((float) n, 10, 1.6f); }, whole },
    { "Vowel ee", [] (int n) { return 1.0f * near ((float) n, 1, 0.9f) + 0.7f * near ((float) n, 9, 1.5f) + 0.6f * near ((float) n, 12, 1.8f); }, whole },
    { "Bell", [] (int n) { return 1.0f / std::pow ((float) n, 0.75f); }, [] (int n) { static constexpr float r[] { 0.5f, 1, 1.19f, 1.56f, 2, 2.51f, 2.66f, 3.01f, 4.17f, 5.43f, 6.79f, 8.21f }; return n <= 12 ? r[n - 1] : 8.21f + 1.37f * (float) (n - 12); } },
    { "Glass bars", [] (int n) { return n < 14 ? 1.0f / (float) n : 0.0f; }, [] (int n) { const auto k = (float) n + 0.5f; return k * k / 2.25f; } },
    { "Drum skins", [] (int n) { return 1.0f / std::sqrt ((float) n) * (n < 40 ? 1.0f : 0.2f); }, [] (int n) { static constexpr float r[] { 1, 1.59f, 2.14f, 2.3f, 2.65f, 2.92f, 3.16f, 3.5f, 3.6f, 3.65f, 4.06f, 4.15f }; return n <= 12 ? r[n - 1] : 4.15f + 0.17f * (float) (n - 12); } },
    { "Gongs", [] (int n) { return 0.4f + 0.6f * wobble (n + 3); }, [] (int n) { return std::pow ((float) n, 0.82f) + 0.13f * wobble (n); } },
    { "Stiff strings", [] (int n) { return 1.0f / std::pow ((float) n, 0.9f); }, [] (int n) { return (float) n * std::sqrt (1.0f + 0.0012f * (float) (n * n)); } },
    { "Octaves", [] (int n) { return n <= 7 ? 0.85f : 0.0f; }, [] (int n) { return std::exp2 ((float) juce::jmin (n, 7) - 1.0f); } },
    { "Fifths upon fifths", [] (int n) { return n <= 9 ? 0.8f / std::pow ((float) n, 0.4f) : 0.0f; }, [] (int n) { return std::pow (1.5f, (float) juce::jmin (n, 9) - 1.0f); } },
    { "Primes", [] (int n) { for (int k = 2; k * k <= n; ++k) if (n % k == 0) return 0.0f; return 1.0f / std::pow ((float) n, 0.6f); }, whole },
    { "Every third", [] (int n) { return n % 3 == 1 ? 1.0f / std::pow ((float) n, 0.7f) : 0.0f; }, whole },
    { "High island", [] (int n) { return (n == 1 ? 0.5f : 0.0f) + near ((float) n, 18, 4); }, whole },
    { "Two islands", [] (int n) { return near ((float) n, 2, 1.2f) + 0.7f * near ((float) n, 22, 3); }, whole },
    { "Comb", [] (int n) { return (n % 8 < 3 ? 1.0f : 0.05f) / std::pow ((float) n, 0.55f); }, whole },
    { "Scattered", [] (int n) { return std::pow (wobble (n + 11), 3.0f) / std::pow ((float) n, 0.25f); }, whole },
    { "Dense cloud", [] (int n) { return n <= 40 ? 0.35f : 0.0f; }, [] (int n) { return 1.0f + 0.021f * (float) (n - 20) + 0.01f * wobble (n); } },
    { "Below the note", [] (int n) { return n <= 12 ? 1.0f / std::sqrt ((float) n) : 0.0f; }, [] (int n) { return 1.0f / (float) juce::jmin (n, 12); } },
    { "Warm pair", [] (int n) { return n <= 16 ? 1.0f / std::pow ((float) ((n + 1) / 2), 1.4f) : 0.0f; }, [] (int n) { return (float) ((n + 1) / 2) * (n % 2 ? 1.0f : 1.004f); } },
};
constexpr int numSpectra = (int) (sizeof (recipes) / sizeof (recipes[0]));

const std::array<Spectrum, numSpectra>& spectra()
{
    static const auto all = []
    {
        std::array<Spectrum, numSpectra> a;
        for (size_t s = 1; s < a.size(); ++s)
        {
            auto sum = 0.0f;
            for (int n = 1; n <= most; ++n)
            {
                auto& l = a[s].loud[(size_t) n - 1];
                l = recipes[s].loud (n); sum += l * l;
                a[s].up[(size_t) n - 1] = std::log2 (recipes[s].ratio (n));
            }
            for (auto& l : a[s].loud) l /= std::sqrt (sum);
        }
        for (int n = 1; n <= most; ++n) a[0].up[(size_t) n - 1] = std::log2 ((float) n);
        return a;
    }();
    return all;
}

/** Sounds as sums of up to 64 partials, which are moved one by one: from one spectrum to another, stretched, shifted, filtered
    and combed, by an envelope of many points. A second oscillator adds to them or rings with them, and there is something odd at the end. */
class Spectral final : public PolyModule
{
public:
    enum Target { toMorph, toCut, toPitch, toRipples, toShift, toStretch, toLoud, toOther, numTargets };
    enum FilterType { lows, highs, middle, notch };
    enum End { nothing, pipe, swarm, echoes };
    Spectral() : PolyModule ({ "spectral", "Spectral Synth", "Sums of partials that drift from one spectrum to another", 0xff8f9bff, true, "Spectral" })
    {
        juce::StringArray names; for (const auto& r : recipes) names.add (r.name);
        const int first[] { 1, 8, 10, 4 };
        for (int i = 0; i < 4; ++i) spectrum[i] = &add (Param::choice (idOf ("spectrum", i + 1), "Spectrum " + juce::String (i + 1), names, first[i]));
        morph = &add (Param::percent ("morph", "Morph", 0.0f));
        for (int i = 0; i < bars; ++i) bar[i] = &add (Param::percent (idOf ("bar", i + 1), "Partial " + juce::String (i + 1), i == 0 ? 1.0f : i < 6 ? 0.5f / (float) i : 0.0f));
        count = &add (Param::linear ("partials", "Partials", 1.0f, (float) most, 48.0f, ""));
        stretch = &add (Param::linear ("stretch", "Stretch", -30.0f, 30.0f, 0.0f, "%", 1));
        shift = &add (Param::linear ("shift", "Shift", -400.0f, 400.0f, 0.0f, "Hz"));
        apart = &add (Param::linear ("apart", "Out of tune", 0.0f, 60.0f, 3.0f, "ct"));
        tilt = &add (Param::linear ("tilt", "Tilt", -18.0f, 9.0f, 0.0f, "dB/oct", 1));
        evens = &add (Param::linear ("evens", "Odd or even", -100.0f, 100.0f, 0.0f, "%"));
        fade = &add (Param::percent ("fade", "High ones die first", 0.0f));
        breath = &add (Param::percent ("breath", "Breath", 0.0f));
        filterType = &add (Param::choice ("filterType", "Filter", { "Lows", "Highs", "Middle", "Notch" }, lows));
        cut = &add (Param::logarithmic ("cut", "Cutoff", 40.0f, 18000.0f, 9000.0f, "Hz"));
        slope = &add (Param::linear ("slope", "Slope", 3.0f, 96.0f, 24.0f, "dB/oct"));
        peak = &add (Param::linear ("peak", "Peak", 0.0f, 24.0f, 0.0f, "dB", 1));
        follow = &add (Param::percent ("follow", "Follows keys", 0.5f));
        ripples = &add (Param::percent ("ripples", "Ripples", 0.0f));
        rippleWidth = &add (Param::linear ("rippleWidth", "Ripple width", 2.0f, 24.0f, 6.0f, ""));
        rippleSpeed = &add (Param::linear ("rippleSpeed", "Ripples travel", -4.0f, 4.0f, 0.3f, "/s", 2));
        other = &add (Param::choice ("other", "Other", { "Off", "Sine", "Triangle", "Saw", "Square", "Noise" }, 0));
        otherDoes = &add (Param::choice ("otherDoes", "It", { "Adds", "Rings" }, 0));
        otherLevel = &add (Param::percent ("otherLevel", "Level", 0.5f));
        otherPitch = &add (Param::linear ("otherPitch", "Pitch", -36.0f, 36.0f, 0.0f, "st"));
        otherFine = &add (Param::linear ("otherFine", "Fine", -100.0f, 100.0f, 4.0f, "ct"));
        otherCut = &add (Param::logarithmic ("otherCut", "Cutoff", 60.0f, 18000.0f, 4000.0f, "Hz"));
        fold = &add (Param::percent ("fold", "Fold", 0.0f));
        attack = &add (Param::logarithmic ("attack", "Attack", 1.0f, 15000.0f, 20.0f, "ms"));
        decay = &add (Param::logarithmic ("decay", "Decay", 5.0f, 20000.0f, 1500.0f, "ms"));
        sustain = &add (Param::percent ("sustain", "Sustain", 0.8f));
        release = &add (Param::logarithmic ("release", "Release", 5.0f, 20000.0f, 400.0f, "ms"));
        for (int i = 0; i < points; ++i)
        {
            time[i] = &add (Param::logarithmic (idOf ("time", i + 1), "Time " + juce::String (i + 1), 1.0f, 20000.0f, i == 0 ? 10.0f : 800.0f, "ms"));
            level[i] = &add (Param::percent (idOf ("level", i + 1), "Level " + juce::String (i + 1), i == 0 ? 1.0f : 0.0f));
        }
        juce::StringArray numbers; for (int i = 1; i <= points; ++i) numbers.add (juce::String (i));
        last = &add (Param::choice ("last", "Ends at", numbers, 1));
        auto loops = numbers; loops.insert (0, "No loop");
        loopTo = &add (Param::choice ("loop", "Goes back to", loops, 0));
        inBeats = &add (Param::toggle ("inBeats", "Follow the tempo", false)); // a second is a beat then
        const juce::StringArray targets { "Morph", "Cutoff", "Pitch", "Ripples", "Shift", "Stretch", "Loudness", "The other" };
        const char* const names2[] { "Morph", "Cutoff", "Pitch", "Ripples", "Shift", "Stretch", "Loudness", "Other" };
        for (int t = 0; t < numTargets; ++t) longTo[t] = &add (Param::linear (idOf ("longTo", t + 1), juce::String ("Envelope to ") + names2[t], -100.0f, 100.0f, 0.0f, "%"));
        for (int i = 0; i < 2; ++i)
        {
            slowRate[i] = &add (Param::logarithmic (idOf ("slowRate", i + 1), "Slow " + juce::String (i + 1) + " speed", 0.01f, 25.0f, i == 0 ? 0.2f : 5.0f, "Hz"));
            slowShape[i] = &add (Param::choice (idOf ("slowShape", i + 1), "Slow " + juce::String (i + 1) + " wave", slowWaves(), 0));
            slowTarget[i] = &add (Param::choice (idOf ("slowTo", i + 1), "Slow " + juce::String (i + 1) + " moves", targets, i == 0 ? toMorph : toPitch));
            slowBy[i] = &add (Param::linear (idOf ("slowBy", i + 1), "Slow " + juce::String (i + 1) + " by", -100.0f, 100.0f, 0.0f, "%"));
        }
        wheelTarget = &add (Param::choice ("wheelTo", "Wheel", targets, toMorph));
        wheelBy = &add (Param::linear ("wheelBy", "Wheel by", -100.0f, 100.0f, 50.0f, "%"));
        touch = &add (Param::percent ("touch", "Touch", 0.5f));
        touchBright = &add (Param::percent ("touchBright", "Touch to cutoff", 0.3f));
        playing = &add (Param::choice ("playing", "Keys", { "Many", "One", "One, smooth" }, 0));
        glide = &add (Param::linear ("glide", "Glide", 0.0f, 3000.0f, 0.0f, "ms"));
        bendRange = &add (Param::linear ("bendRange", "Bend", 0.0f, 24.0f, 2.0f, "st"));
        spread = &add (Param::percent ("spread", "Spread", 0.6f));
        end = &add (Param::choice ("end", "At the end", { "Nothing", "Pipe", "Swarm", "Echoes" }, nothing));
        endMix = &add (Param::percent ("endMix", "How much", 0.4f));
        endTime = &add (Param::percent ("endTime", "Length", 0.5f));
        endMoves = &add (Param::percent ("endMoves", "Moves", 0.3f));
        volume = &add (Param::linear ("volume", "Volume", -24.0f, 24.0f, 0.0f, "dB", 1));
        for (auto& s : shown) s = 0.0f;
    }

    std::vector<Page> panel() override
    {
        const auto accent = juce::Colour (info.accent);
        Graph g;
        g.type = Graph::Type::picture; g.live = true;
        g.dragX = "cut"; g.dragY = "morph";
        g.watched = { "partials" };
        g.picture = [this, accent] (juce::Graphics& to, juce::Rectangle<float> r)
        {
            r = r.reduced (8.0f, 5.0f);
            const auto n = juce::jlimit (1, most, (int) count->natural());
            const auto w = r.getWidth() / (float) most;
            for (int i = 0; i < n; ++i)
            {
                const auto h = juce::jlimit (0.0f, 1.0f, 1.0f + juce::Decibels::gainToDecibels (shown[(size_t) i].load (std::memory_order_relaxed), -60.0f) / 60.0f);
                to.setColour (accent.withAlpha (0.15f)); to.fillRect (r.getX() + w * (float) i, r.getBottom() - 1.5f, juce::jmax (1.0f, w - 2.0f), 1.5f);
                to.setColour (accent); to.fillRect (r.getX() + w * (float) i, r.getBottom() - h * r.getHeight(), juce::jmax (1.0f, w - 2.0f), h * r.getHeight());
            }
        };
        Graph e;
        e.type = Graph::Type::picture;
        for (int i = 0; i < points; ++i) { e.watched.add (time[i]->spec.id); e.watched.add (level[i]->spec.id); }
        e.watched.add ("last"); e.watched.add ("loop");
        e.picture = [this, accent] (juce::Graphics& to, juce::Rectangle<float> r)
        {
            r = r.reduced (8.0f, 5.0f);
            const auto lastOne = last->choiceIndex(), back = loopTo->choiceIndex() - 1;
            auto total = 0.0f; for (int i = 0; i <= lastOne; ++i) total += std::pow (time[i]->natural(), 0.5f);
            juce::Path p; p.startNewSubPath (r.getBottomLeft());
            auto x = r.getX(), from = r.getX();
            for (int i = 0; i <= lastOne; ++i)
            {
                if (i == back) from = x;
                x += r.getWidth() * std::pow (time[i]->natural(), 0.5f) / total;
                p.lineTo (x, r.getBottom() - r.getHeight() * level[i]->get());
                to.setColour (accent); to.fillEllipse (juce::Rectangle<float> (7, 7).withCentre ({ x, r.getBottom() - r.getHeight() * level[i]->get() }));
            }
            if (back >= 0 && back < lastOne) { to.setColour (juce::Colours::white.withAlpha (0.07f)); to.fillRect (juce::Rectangle<float>::leftTopRightBottom (from, r.getY(), x, r.getBottom())); }
            to.setColour (accent); to.strokePath (p, juce::PathStrokeType (2.0f));
        };
        std::vector<Control> low, high, times, levels, moves;
        for (int i = 0; i < bars; ++i) (i < 8 ? low : high).push_back ({ bar[i]->spec.id, juce::String (i + 1) });
        for (int i = 0; i < points; ++i) { times.push_back ({ time[i]->spec.id, "Time " + juce::String (i + 1) }); levels.push_back ({ level[i]->spec.id, "Level " + juce::String (i + 1) }); }
        const char* const names[] { "Morph", "Cutoff", "Pitch", "Ripples", "Shift", "Stretch", "Loudness", "Other" };
        for (int t = 0; t < numTargets; ++t) moves.push_back ({ longTo[t]->spec.id, names[t] });
        return { { "Partials", {
                     { { "From one to the next", 1.0f, { { { "spectrum1", "" }, { "spectrum2", "" }, { "spectrum3", "" }, { "spectrum4", "" }, { "morph", "Morph" } } }, g } },
                     { { "All of them", 1.0f, { { { "partials", "How many" }, { "stretch", "Stretch" }, { "shift", "Shift" }, { "apart", "Out of tune" }, { "tilt", "Tilt" }, { "evens", "Odd, even" }, { "fade", "High die" }, { "breath", "Breath" } } } } } } },
                 { "Filter", {
                     { { "Filter", 1.0f, { { { "filterType", "" }, { "cut", "Cutoff" }, { "slope", "Slope" }, { "peak", "Peak" }, { "follow", "Keys" } } } },
                       { "Ripples", 0.6f, { { { "ripples", "Depth" }, { "rippleWidth", "Width" }, { "rippleSpeed", "Travel" } } } } },
                     { { "The spectrum drawn by you: how loud each partial is", 1.0f, { low, high } } } } },
                 { "Movement", {
                     { { "An envelope of many points", 1.0f, { times, levels }, e } },
                     { { "It moves", 1.5f, { moves } }, { "How it goes", 0.8f, { { { "last", "Ends at" }, { "loop", "To" }, { "inBeats", "Tempo" } } } } } } },
                 { "Slow waves", {
                     { { "The first", 1.0f, { { { "slowShape1", "" }, { "slowRate1", "Speed" }, { "slowTo1", "Moves" }, { "slowBy1", "By" } } } } },
                     { { "The second", 1.0f, { { { "slowShape2", "" }, { "slowRate2", "Speed" }, { "slowTo2", "Moves" }, { "slowBy2", "By" } } } } },
                     { { "Wheel", 1.0f, { { { "wheelTo", "Moves" }, { "wheelBy", "By" } } } } } } },
                 { "Sound", {
                     { { "The other oscillator", 1.0f, { { { "other", "" }, { "otherDoes", "" }, { "otherLevel", "Level" }, { "otherPitch", "Pitch" }, { "otherFine", "Fine" }, { "otherCut", "Cutoff" }, { "fold", "Fold all" } } } } },
                     { { "Loudness", 1.0f, { { { "attack", "Attack" }, { "decay", "Decay" }, { "sustain", "Sustain" }, { "release", "Release" }, { "touch", "Touch" }, { "touchBright", "To cutoff" } } } },
                       { "Keys", 0.8f, { { { "playing", "Keys" }, { "glide", "Glide" }, { "bendRange", "Bend" } } } } },
                     { { "At the end", 1.0f, { { { "end", "" }, { "endMix", "How much" }, { "endTime", "Length" }, { "endMoves", "Moves" } } } }, { "Output", 0.6f, { { { "spread", "Spread" }, { "volume", "Volume" } } } } } } } };
    }

protected:
    void ready() override { for (auto& d : delays) d.prepare ((int) (1.05f * rate)); }
    void silence() override
    {
        pool.clear();
        for (auto& s : slow) s = {};
        for (auto& d : delays) d.clear();
        for (auto& s : shown) s = 0.0f;
        seed = 5; ripple = 0; endTurn = 0; tame[0] = tame[1] = 0; tick = 0; lengthNow = -1; quiet = 1 << 20;
    }

    void press_ (int key, float velocity) override
    {
        auto* v = pool.press (key, velocity, playing->choiceIndex(), glide->natural() > 1.0f);
        if (v == nullptr) return;
        v->loud.strike();
        v->at = 0; v->place = 0; v->from = v->fresh ? 0.0f : v->value; v->over = false;
        if (v->fresh)
        {
            v->from = v->value = 0; v->loud.level = 0; v->fades.fill (1.0f); v->gain.fill (0.0f); v->otherPhase = 0; v->filter = {}; v->breathes.fill (0.0f);
            for (size_t i = 0; i < most; ++i) { const auto t = pi * luck ((int) i + 40); v->x[i] = std::cos (t); v->y[i] = std::sin (t); }
        }
        else v->fades.fill (1.0f);
        tick = 0; // at once
    }
    void letGo (int key) override { pool.letGo (key, playing->choiceIndex()); }

    void render (float* l, float* r, int n) override
    {
        const auto seconds = (float) n / rate;
        float moved[numTargets] {};
        for (size_t i = 0; i < 2; ++i) moved[(size_t) slowTarget[i]->choiceIndex()] += 0.01f * slowBy[i]->natural() * slow[i].next (slowShape[i]->choiceIndex(), slowRate[i]->natural() * seconds, [this] { return random(); });
        moved[(size_t) wheelTarget->choiceIndex()] += 0.01f * wheelBy->natural() * juce::jlimit (0.0f, 1.0f, wheel + press);
        ripple += rippleSpeed->natural() * seconds; ripple -= std::floor (ripple);
        const auto glides = glide->natural() > 1.0f ? 1.0f - std::exp (-seconds * 3500.0f / glide->natural()) : 1.0f;
        const auto n1 = juce::jlimit (1, most, (int) std::round (count->natural()));
        auto any = false;
        for (auto& v : pool.voices)
        {
            if (! v.sounds) continue;
            any = true;
            v.note += (v.goal - v.note) * glides;
            const auto was = v.loud.level;
            v.loud.next (attack->natural(), decay->natural(), sustain->get(), release->natural(), v.held, false, seconds);
            const auto isDue = v.fresh || (tick & 1) == 0; // every 64 samples is often enough for the partials
            if (isDue) aim (v, moved, n1, v.fresh ? seconds : 2.0f * seconds, v.fresh ? n : 2 * n);
            float left[chunk] {}, right[chunk] {};
            for (int i = 0; i < n; ++i)
            {
                auto a = 0.0f, b = 0.0f;
                for (size_t p = 0; p < (size_t) most; ++p) // plain, so that several are done at once
                {
                    const auto nx = v.c[p] * v.x[p] - v.s[p] * v.y[p];
                    v.y[p] = v.s[p] * v.x[p] + v.c[p] * v.y[p];
                    v.x[p] = nx;
                    v.gain[p] += v.step[p];
                    a += nx * v.gain[p] * v.pan[p]; b += nx * v.gain[p] * (1.0f - v.pan[p]);
                }
                left[i] = a; right[i] = b;
            }
            const auto kind = other->choiceIndex(), does = otherDoes->choiceIndex();
            const auto much = juce::jlimit (0.0f, 1.0f, otherLevel->get() + moved[toOther] + 0.01f * longTo[toOther]->natural() * v.value);
            const auto folded = fold->get();
            const auto loud = 0.30f * (1.0f - touch->get() * (1.0f - v.velocity * v.velocity)) * juce::jlimit (0.0f, 2.0f, 1.0f + moved[toLoud] + 0.01f * longTo[toLoud]->natural() * (longTo[toLoud]->natural() < 0.0f ? v.value : v.value - 1.0f));
            const auto to = v.loud.level * loud, from = v.fresh ? was * loud : v.lastLoud;
            const auto d = juce::jmin (0.45f, v.hz * std::exp2 ((otherPitch->natural() + 0.01f * otherFine->natural()) / 12.0f) / rate);
            const auto k = tuned (otherCut->natural(), rate);
            for (int i = 0; i < n; ++i)
            {
                if (kind > 0)
                {
                    v.otherPhase += d; if (v.otherPhase >= 1.0f) v.otherPhase -= 1.0f;
                    const auto t = v.otherPhase;
                    auto x = kind == 1 ? std::sin (twoPi * t) : kind == 2 ? 1.0f - 4.0f * std::abs (t - 0.5f) : kind == 3 ? saw (t, d) : kind == 4 ? pulse (t, d, 0.5f) : 1.4f * random();
                    x = v.filter.run (x, k, 1.41f).low;
                    if (does == 0) { left[i] += 0.5f * much * x; right[i] += 0.5f * much * x; }
                    else { const auto g = 1.0f - much + 1.6f * much * x; left[i] *= g; right[i] *= g; }
                }
                if (folded > 0.0f) { const auto g = 1.0f + 5.0f * folded; left[i] = (1.0f - folded) * left[i] + folded * std::sin (g * left[i] * 1.4f) * 0.7f; right[i] = (1.0f - folded) * right[i] + folded * std::sin (g * right[i] * 1.4f) * 0.7f; }
                const auto a = from + (to - from) * (float) (i + 1) / (float) n;
                l[i] += a * left[i]; r[i] += a * right[i];
            }
            v.lastLoud = to;
            v.age += seconds; v.fresh = false;
            if (v.loud.isOver()) { v.sounds = false; }
        }
        ++tick;
        quiet = any ? 0 : quiet + n;
        finish (l, r, n);
    }

private:
    struct Voice : KeyVoice
    {
        Contour loud;
        std::array<float, most> x {}, y {}, c {}, s {}, gain {}, step {}, pan {}, fades {}, breathes {};
        float hz = 440, value = 0, from = 0, at = 0, lastLoud = 0, otherPhase = 0;
        int place = 0; bool over = false;
        Filter filter;
    };

    /** The envelope of many points. */
    void walk (Voice& v, float seconds)
    {
        if (v.over) return;
        const auto lastOne = last->choiceIndex(), back = loopTo->choiceIndex() - 1;
        if (inBeats->isOn()) seconds *= (float) (clock.tempo.load (std::memory_order_relaxed) / 60.0);
        for (int guard = 0; guard < points; ++guard)
        {
            if (v.place > lastOne) v.place = lastOne;
            const auto length = 0.001f * juce::jmax (1.0f, time[v.place]->natural()), goal = level[v.place]->get();
            if (v.at + seconds < length) { v.at += seconds; v.value = v.from + (goal - v.from) * v.at / length; return; }
            seconds -= length - v.at; v.at = 0; v.from = v.value = goal;
            if (v.place >= lastOne) { if (back >= 0 && back < lastOne && v.held) v.place = back; else { v.over = true; return; } }
            else ++v.place;
        }
    }

    /** Where each partial goes: its pitch at once, its loudness over the next `n` samples. */
    void aim (Voice& v, const float* moved, int many, float seconds, int n)
    {
        walk (v, seconds);
        const auto total = [&] (Target t) { return moved[t] + 0.01f * longTo[t]->natural() * v.value; };
        const auto note = v.note + bend * bendRange->natural() + 12.0f * total (toPitch);
        v.hz = hertz (note);
        const auto base = std::log2 (v.hz);
        const auto m = juce::jlimit (0.0f, 1.0f, morph->get() + total (toMorph)) * 3.0f;
        const auto a = juce::jmin (2, (int) m); const auto f = m - (float) a;
        const auto& all = spectra();
        const auto one = spectrum[a]->choiceIndex(), two = spectrum[a + 1]->choiceIndex();
        const auto bent = 1.0f + 0.01f * stretch->natural() + 0.3f * total (toStretch);
        const auto moves = shift->natural() + 400.0f * total (toShift);
        const auto type = filterType->choiceIndex();
        const auto edge = std::log2 (cut->natural()) + follow->get() * (note - 60.0f) / 12.0f + 5.0f * total (toCut) - 3.0f * touchBright->get() * (1.0f - v.velocity);
        const auto steep = slope->natural() / 6.02f, high = peak->natural() / 6.02f, leans = tilt->natural() / 6.02f;
        const auto combs = juce::jlimit (0.0f, 1.0f, ripples->get() + total (toRipples));
        const auto odd = 0.01f * evens->natural();
        const auto airy = breath->get();
        const auto dies = fade->get();
        auto barSize = 0.0f; if (one == spectraDrawn || two == spectraDrawn) { for (auto* b : bar) barSize += b->get() * b->get(); barSize = barSize > 0.0f ? 1.0f / std::sqrt (juce::jmax (0.05f, barSize)) : 0.0f; }
        const auto wide = spread->get();
        const auto isShown = v.since >= newest; if (isShown) newest = v.since;
        for (int i = 0; i < most; ++i)
        {
            const auto p = (size_t) i;
            auto g = 0.0f;
            if (i < many)
            {
                const auto loudOf = [&] (int s) { return s == spectraDrawn ? (i < bars ? bar[i]->get() * barSize : 0.0f) : all[(size_t) s].loud[p]; };
                g = loudOf (one) * (1.0f - f) + loudOf (two) * f;
                const auto up = (all[(size_t) one].up[p] + f * (all[(size_t) two].up[p] - all[(size_t) one].up[p])) * bent;
                auto hz = std::exp2 (base + up + apart->natural() / 1200.0f * luck (i + 1)) + moves;
                if (hz < 0.0f) hz = -hz;
                if (hz < 12.0f || hz > 0.46f * rate) g = 0.0f;
                if (g > 1.0e-5f)
                {
                    const auto octave = std::log2 (hz);
                    const auto x = octave - edge;
                    auto e = leans * juce::jmax (0.0f, up);
                    if (type == lows) e -= steep * juce::jmax (0.0f, x); else if (type == highs) e -= steep * juce::jmax (0.0f, -x); else if (type == middle) e -= steep * std::abs (x);
                    if (type == notch) { const auto q = x * steep * 0.25f; g *= q * q / (1.0f + q * q); }
                    if (high > 0.0f && std::abs (x) < 1.2f) e += high * std::exp (-9.0f * x * x);
                    if (e != 0.0f) g *= std::exp2 (juce::jmax (-20.0f, e));
                    if (combs > 0.0f) g *= 1.0f - combs * (0.5f + 0.5f * std::cos (twoPi * ((float) i / rippleWidth->natural() - ripple)));
                    if (odd != 0.0f && i > 0) g *= (i % 2 == 0) == (odd < 0.0f) ? 1.0f : 1.0f - std::abs (odd);
                    if (dies > 0.0f) { v.fades[p] *= std::exp (-seconds * dies * dies * 9.0f * juce::jmax (0.0f, up)); g *= v.fades[p]; }
                    if (airy > 0.0f) { v.breathes[p] += (random() - v.breathes[p]) * 0.12f; g *= 1.0f - airy + airy * juce::jmin (3.0f, std::abs (v.breathes[p]) * 5.0f); }
                    const auto w = twoPi * hz / rate;
                    v.c[p] = std::cos (w); v.s[p] = std::sin (w);
                    // Rounding would let them grow or shrink over the minutes
                    const auto size = v.x[p] * v.x[p] + v.y[p] * v.y[p], fix = 1.5f - 0.5f * size;
                    v.x[p] *= fix; v.y[p] *= fix;
                }
            }
            v.pan[p] = i == 0 ? 0.5f : 0.5f + 0.45f * wide * luck (i + 60);
            if (v.fresh) v.gain[p] = g;
            v.step[p] = (g - v.gain[p]) / (float) n;
            if (isShown) shown[p].store (g * v.loud.level, std::memory_order_relaxed);
        }
    }

    void finish (float* l, float* r, int n)
    {
        const auto which = end->choiceIndex();
        const auto length = (which == pipe ? 0.002f + 0.03f * endTime->get() * endTime->get() : which == swarm ? 0.004f + 0.03f * endTime->get() : 0.06f + 0.8f * endTime->get()) * rate;
        if (lengthNow < 0.0f || endWas != which) { lengthNow = length; if (endWas != which) for (auto& d : delays) d.clear(); endWas = which; }
        if (which == nothing || quiet > (int) (8.0f * rate)) return;
        const auto much = endMix->get(), moves = endMoves->get();
        for (int i = 0; i < n; ++i)
        {
            lengthNow += (length - lengthNow) * 0.0003f;
            endTurn += (which == swarm ? 0.6f : 0.13f) / rate; if (endTurn >= 1.0f) endTurn -= 1.0f;
            const auto w = std::sin (twoPi * endTurn), u = std::cos (twoPi * endTurn);
            const float in[2] { l[i], r[i] };
            float wet[2];
            if (which == pipe) // a tube that sings along, and is pushed longer and shorter
            {
                wet[0] = delays[0].smoothAt (lengthNow * (1.0f + 0.35f * moves * w)); wet[1] = delays[1].smoothAt (lengthNow * (1.012f + 0.35f * moves * u));
                for (size_t c = 0; c < 2; ++c) { tame[c] += (wet[c] - tame[c]) * 0.55f; delays[c].write (std::tanh (in[c] + 0.86f * tame[c])); wet[c] *= 0.6f; }
            }
            else if (which == swarm)
            {
                delays[0].write (in[0]); delays[1].write (in[1]);
                wet[0] = wet[1] = 0;
                for (int k = 0; k < 4; ++k) { const auto t = endTurn * (float) (k + 1) + 0.23f * (float) k; const auto at = lengthNow * (1.0f + 0.45f * moves * std::sin (twoPi * t)) + 40.0f; wet[k & 1] += 0.75f * delays[(size_t) ((k >> 1) ^ (k & 1))].smoothAt (at); }
            }
            else // each repeat a little off, crossing over
            {
                wet[0] = delays[0].smoothAt (lengthNow * (1.0f + 0.004f * moves * w)); wet[1] = delays[1].smoothAt (lengthNow * (0.75f + 0.004f * moves * u));
                for (size_t c = 0; c < 2; ++c) tame[c] += (wet[c] - tame[c]) * 0.35f;
                delays[0].write (in[0] + 0.62f * tame[1]); delays[1].write (in[1] + 0.62f * tame[0]);
            }
            const tools::MixGains g (much);
            l[i] = in[0] * g.dry + wet[0] * g.wet; r[i] = in[1] * g.dry + wet[1] * g.wet;
        }
    }

    Param *spectrum[4], *morph, *bar[bars], *count, *stretch, *shift, *apart, *tilt, *evens, *fade, *breath, *filterType, *cut, *slope, *peak, *follow, *ripples, *rippleWidth, *rippleSpeed,
          *other, *otherDoes, *otherLevel, *otherPitch, *otherFine, *otherCut, *fold, *attack, *decay, *sustain, *release, *time[points], *level[points], *last, *loopTo, *inBeats, *longTo[numTargets],
          *slowRate[2], *slowShape[2], *slowTarget[2], *slowBy[2], *wheelTarget, *wheelBy, *touch, *touchBright, *playing, *glide, *bendRange, *spread, *end, *endMix, *endTime, *endMoves;
    Pool<Voice, 10> pool;
    std::array<Slow, 2> slow;
    std::array<tools::Line, 2> delays;
    float ripple = 0, endTurn = 0, lengthNow = -1, tame[2] {};
    int tick = 0, endWas = 0;
    Silence quiet;
    juce::int64 newest = 0;
    std::array<std::atomic<float>, most> shown;
};

/** The envelope of many points, in words: "10>1 800>0.3 ..." and what it moves by. */
Module::Settings with (Module::Settings s, const char* shape, int loop, std::initializer_list<std::pair<int, float>> moves)
{
    const auto all = juce::StringArray::fromTokens (juce::String (shape), " ", {});
    for (int i = 0; i < all.size(); ++i)
    {
        s.push_back ({ idOf ("time", i + 1), all[i].upToFirstOccurrenceOf (">", false, false).getFloatValue() });
        s.push_back ({ idOf ("level", i + 1), all[i].fromFirstOccurrenceOf (">", false, false).getFloatValue() });
    }
    s.push_back ({ "last", (float) (all.size() - 1) });
    if (loop > 0) s.push_back ({ "loop", (float) loop });
    for (const auto& [target, by] : moves) s.push_back ({ idOf ("longTo", target + 1), by });
    return s;
}
} // namespace

std::unique_ptr<Module> createSpectral() { return std::make_unique<Spectral>(); }

const std::vector<LaterSound>& spectralSounds()
{
    enum { drawn, saw_, square, triangle, sine, organ, reeds, oo, ah, ee, bell, glass, drums, gongs, stiff, octaves, fifths, primes, third, island, islands, comb, scattered, cloud, below, pair };
    enum { mo, cu, pi_, ri, sh, st, lo, ot }; // what is moved
    enum { sine_, tri, up, down, sq, chance, smooth };
    enum { pipe = 1, swarm, echoes };
    static const std::vector<LaterSound> sounds {
        { "Spectral Synth", "Pads", with ({ { "attack", 300 }, { "release", 900 }, { "cut", 6000 }, { "ripples", 0.4f } }, "10>0 4000>0.6 6000>0.2", 1, { { mo, 60 } }) },
        // Pads
        { "Drifting Spectra", "Pads", { { "spectrum1", saw_ }, { "spectrum2", ee }, { "spectrum3", glass }, { "spectrum4", organ }, { "slowRate1", 0.05f }, { "slowBy1", 50 }, { "morph", 0.5f }, { "attack", 1500 }, { "release", 2500 } } },
        { "Vowels Walking", "Pads", { { "spectrum1", oo }, { "spectrum2", ah }, { "spectrum3", ee }, { "spectrum4", oo }, { "slowRate1", 0.09f }, { "slowShape1", tri }, { "slowBy1", 50 }, { "morph", 0.5f }, { "apart", 9 }, { "attack", 700 }, { "release", 1500 } } },
        { "Combed Air", "Pads", { { "ripples", 0.95f }, { "rippleWidth", 9 }, { "rippleSpeed", 0.25f }, { "cut", 5000 }, { "attack", 1200 }, { "release", 2000 }, { "apart", 7 } } },
        { "Sun on Water", "Pads", { { "spectrum1", scattered }, { "breath", 0.7f }, { "cut", 7000 }, { "attack", 1500 }, { "release", 3000 }, { "end", swarm }, { "endMix", 0.4f } } },
        { "Fifths Without End", "Pads", { { "spectrum1", fifths }, { "spectrum2", pair }, { "slowRate1", 0.07f }, { "slowBy1", 30 }, { "attack", 1800 }, { "release", 3500 }, { "end", echoes }, { "endMix", 0.3f } } },
        { "Dark Gongs Rising", "Pads", with ({ { "spectrum1", gongs }, { "cut", 700 }, { "slope", 18 }, { "attack", 2500 }, { "release", 5000 }, { "breath", 0.3f } }, "6000>1 5000>0.2", 0, { { cu, 45 } }) },
        { "Warm Pairs", "Pads", { { "spectrum1", pair }, { "cut", 3000 }, { "attack", 500 }, { "release", 1200 }, { "apart", 6 }, { "end", swarm }, { "endMix", 0.35f } } },
        { "Hollow Hills", "Pads", { { "spectrum1", square }, { "spectrum2", triangle }, { "ripples", 0.5f }, { "rippleWidth", 14 }, { "cut", 2600 }, { "attack", 1000 }, { "release", 2200 }, { "slowRate1", 0.11f }, { "slowBy1", 30 } } },
        { "Breathing Glass", "Pads", with ({ { "spectrum1", glass }, { "spectrum2", organ }, { "attack", 900 }, { "release", 2500 }, { "breath", 0.4f } }, "2500>1 2500>0", 1, { { mo, 33 }, { lo, 40 } }) },
        { "Slow Eclipse", "Pads", with ({ { "spectrum1", saw_ }, { "filterType", 3 }, { "slope", 30 }, { "cut", 400 }, { "attack", 1500 }, { "release", 3000 } }, "9000>1 9000>0", 1, { { cu, 80 } }) },
        { "Choir of Sines", "Pads", { { "spectrum1", octaves }, { "apart", 14 }, { "breath", 0.5f }, { "attack", 1100 }, { "release", 2600 }, { "spread", 1 } } },
        { "Stretched Sky", "Pads", { { "spectrum1", saw_ }, { "stretch", 4 }, { "cut", 4000 }, { "slowTo1", st }, { "slowRate1", 0.06f }, { "slowBy1", 12 }, { "attack", 2000 }, { "release", 4000 } } },
        { "Under the Note", "Pads", { { "spectrum1", below }, { "spectrum2", triangle }, { "morph", 0.1f }, { "attack", 1200 }, { "release", 2500 }, { "end", swarm }, { "endMix", 0.3f } } },
        { "Cloud Chamber", "Pads", { { "spectrum1", cloud }, { "spectrum2", saw_ }, { "slowRate1", 0.08f }, { "slowBy1", 33 }, { "attack", 1500 }, { "release", 3500 }, { "cut", 4000 } } },
        { "Every Third Star", "Pads", { { "spectrum1", third }, { "tilt", -2 }, { "ripples", 0.6f }, { "rippleSpeed", -0.4f }, { "attack", 900 }, { "release", 2600 }, { "end", echoes }, { "endMix", 0.25f } } },
        { "Violet Strings", "Pads", { { "spectrum1", saw_ }, { "tilt", -2.5f }, { "apart", 11 }, { "attack", 350 }, { "release", 800 }, { "end", swarm }, { "endMix", 0.5f }, { "endMoves", 0.5f }, { "slowBy2", 1.2f } } },
        { "Soft Primes", "Pads", { { "spectrum1", primes }, { "tilt", -5 }, { "attack", 800 }, { "release", 1800 }, { "breath", 0.25f }, { "peak", 9 }, { "cut", 1800 }, { "slowTo1", cu }, { "slowBy1", 25 } } },
        { "Night Train Far Away", "Pads", { { "spectrum1", islands }, { "cut", 2200 }, { "attack", 2200 }, { "release", 4000 }, { "slowTo1", sh }, { "slowRate1", 0.05f }, { "slowBy1", 6 }, { "end", echoes } } },
        { "Aurora", "Pads", with ({ { "spectrum1", island }, { "spectrum2", ee }, { "spectrum3", scattered }, { "spectrum4", island }, { "attack", 1800 }, { "release", 4500 }, { "spread", 1 }, { "end", swarm } }, "3000>0.4 5000>1 4000>0.1", 1, { { mo, 100 } }) },
        { "Harmonium in Heaven", "Pads", { { "spectrum1", reeds }, { "tilt", -4 }, { "attack", 400 }, { "release", 900 }, { "slowBy2", 1 }, { "slowRate2", 5.6f }, { "end", echoes }, { "endMix", 0.2f } } },
        { "Ice Shelf", "Pads", { { "spectrum1", stiff }, { "filterType", 1 }, { "cut", 1200 }, { "slope", 12 }, { "attack", 1700 }, { "release", 4000 }, { "breath", 0.5f }, { "spread", 1 } } },
        { "Dream Organ", "Pads", { { "spectrum1", organ }, { "spectrum2", octaves }, { "slowRate1", 0.15f }, { "slowBy1", 33 }, { "attack", 250 }, { "release", 1500 }, { "end", swarm }, { "endMix", 0.45f } } },
        // Leads
        { "Additive Lead", "Leads", { { "playing", 2 }, { "glide", 60 }, { "cut", 5000 }, { "peak", 9 }, { "slowTo2", pi_ }, { "slowBy2", 1.5f }, { "attack", 5 }, { "release", 150 } } },
        { "Peak That Follows", "Leads", { { "playing", 2 }, { "glide", 45 }, { "peak", 22 }, { "cut", 1500 }, { "follow", 1 }, { "slope", 20 }, { "wheelTo", cu }, { "wheelBy", 60 }, { "attack", 5 }, { "release", 150 } } },
        { "Vowel Solo", "Leads", with ({ { "spectrum1", oo }, { "spectrum2", ah }, { "spectrum3", ee }, { "playing", 1 }, { "glide", 70 }, { "attack", 15 }, { "release", 180 }, { "slowBy2", 1.6f } }, "20>0.1 180>0.9 500>0.4", 0, { { mo, 66 } }) },
        { "Whistle of Glass", "Leads", { { "spectrum1", sine }, { "spectrum2", glass }, { "morph", 0.08f }, { "playing", 2 }, { "glide", 90 }, { "slowBy2", 2 }, { "breath", 0.3f }, { "attack", 40 }, { "release", 250 } } },
        { "Shifted Metal Solo", "Leads", { { "spectrum1", saw_ }, { "shift", 37 }, { "playing", 2 }, { "glide", 30 }, { "tilt", -2 }, { "attack", 4 }, { "release", 140 }, { "wheelTo", sh }, { "wheelBy", 40 } } },
        { "Square With Teeth", "Leads", { { "spectrum1", square }, { "tilt", 2 }, { "ripples", 0.6f }, { "rippleSpeed", 1.4f }, { "playing", 2 }, { "glide", 40 }, { "attack", 3 }, { "release", 130 } } },
        { "Fold and Cry", "Leads", { { "spectrum1", triangle }, { "fold", 0.6f }, { "playing", 2 }, { "glide", 80 }, { "slowBy2", 1.7f }, { "attack", 10 }, { "release", 200 } } },
        { "Odd to Even", "Leads", { { "evens", -90 }, { "slowRate1", 0.6f }, { "spectrum2", square }, { "slowBy1", 33 }, { "playing", 2 }, { "glide", 25 }, { "cut", 6500 }, { "attack", 6 }, { "release", 160 } } },
        { "Ringing Solo", "Leads", { { "spectrum1", square }, { "other", 1 }, { "otherDoes", 1 }, { "otherPitch", 7 }, { "otherLevel", 0.6f }, { "playing", 1 }, { "attack", 4 }, { "release", 160 }, { "tilt", -3 } } },
        { "Piercing Island", "Leads", { { "spectrum1", island }, { "other", 3 }, { "otherLevel", 0.6f }, { "otherCut", 1500 }, { "playing", 2 }, { "glide", 50 }, { "attack", 5 }, { "release", 150 } } },
        // Basses
        { "Spectral Bass", "Basses", with ({ { "attack", 2 }, { "decay", 900 }, { "sustain", 0.6f }, { "release", 90 }, { "cut", 350 }, { "slope", 30 }, { "spread", 0.1f }, { "peak", 6 } }, "3>1 350>0.2", 0, { { cu, 60 } }) },
        { "Below the Bass", "Basses", { { "spectrum1", below }, { "partials", 6 }, { "attack", 5 }, { "release", 120 }, { "spread", 0 }, { "other", 3 }, { "otherLevel", 0.6f }, { "otherCut", 700 } } },
        { "Vowel Bass", "Basses", with ({ { "spectrum1", oo }, { "spectrum2", ah }, { "spectrum3", ee }, { "attack", 3 }, { "release", 100 }, { "spread", 0.1f }, { "tilt", 1 } }, "5>0 120>1 250>0.3", 0, { { mo, 66 } }) },
        { "Bell Bass", "Basses", { { "spectrum1", bell }, { "fade", 0.6f }, { "attack", 1 }, { "decay", 1400 }, { "sustain", 0.2f }, { "release", 150 }, { "spread", 0.2f }, { "other", 1 }, { "otherLevel", 0.7f } } },
        { "Teeth of the Comb", "Basses", { { "spectrum1", comb }, { "cut", 2500 }, { "ripples", 0.8f }, { "rippleWidth", 4 }, { "rippleSpeed", 2 }, { "attack", 3 }, { "release", 110 }, { "spread", 0.2f } } },
        { "Folded Sub", "Basses", with ({ { "spectrum1", sine }, { "fold", 0.45f }, { "attack", 3 }, { "release", 110 }, { "spread", 0 } }, "3>1 400>0.3", 0, { { lo, 60 } }) },
        { "Slack Rubber", "Basses", with ({ { "spectrum1", square }, { "cut", 900 }, { "attack", 2 }, { "decay", 500 }, { "sustain", 0.3f }, { "release", 90 }, { "spread", 0 }, { "playing", 2 }, { "glide", 50 } }, "2>1 60>0", 0, { { pi_, 25 }, { cu, 30 } }) },
        { "Pipe Bass", "Basses", { { "spectrum1", saw_ }, { "tilt", -4 }, { "end", pipe }, { "endMix", 0.5f }, { "endTime", 0.6f }, { "endMoves", 0 }, { "attack", 3 }, { "release", 120 }, { "spread", 0.1f } } },
        // Keys
        { "Partials Piano", "Keys", { { "spectrum1", stiff }, { "fade", 0.55f }, { "attack", 1 }, { "decay", 3500 }, { "sustain", 0 }, { "release", 200 }, { "touchBright", 0.8f }, { "cut", 7000 }, { "slope", 12 } } },
        { "Glass Bars", "Keys", { { "spectrum1", glass }, { "fade", 0.45f }, { "attack", 1 }, { "decay", 2500 }, { "sustain", 0 }, { "release", 400 }, { "touchBright", 0.6f } } },
        { "Drawn Organ", "Organs", { { "spectrum1", drawn }, { "bar1", 0.8f }, { "bar2", 0.6f }, { "bar3", 0.7f }, { "bar4", 0.4f }, { "bar5", 0.1f }, { "bar6", 0.4f }, { "bar8", 0.35f }, { "bar12", 0.2f }, { "attack", 6 }, { "release", 60 }, { "sustain", 1 }, { "touch", 0 }, { "touchBright", 0 }, { "end", swarm }, { "endMix", 0.35f } } },
        { "Organ With a Sixth Sense", "Organs", { { "spectrum1", organ }, { "spectrum2", primes }, { "slowRate1", 0.3f }, { "slowBy1", 25 }, { "attack", 8 }, { "release", 80 }, { "sustain", 1 }, { "touch", 0.1f } } },
        { "Old Reeds", "Organs", { { "spectrum1", reeds }, { "tilt", -3 }, { "apart", 13 }, { "attack", 45 }, { "release", 120 }, { "sustain", 1 }, { "slowBy2", 0.7f } } },
        { "Toy Celesta", "Keys", { { "spectrum1", drawn }, { "bar1", 1 }, { "bar4", 0.4f }, { "bar10", 0.25f }, { "fade", 0.7f }, { "attack", 1 }, { "decay", 1400 }, { "sustain", 0 }, { "release", 300 } } },
        { "Electric Dust", "Keys", { { "spectrum1", drawn }, { "bar1", 1 }, { "bar2", 0.35f }, { "bar3", 0.15f }, { "bar7", 0.2f }, { "bar14", 0.18f }, { "fade", 0.5f }, { "attack", 1 }, { "decay", 2200 }, { "sustain", 0.1f }, { "release", 200 }, { "touchBright", 0.7f }, { "end", swarm }, { "endMix", 0.3f } } },
        { "Harpsichord of Threes", "Keys", { { "spectrum1", third }, { "tilt", 1 }, { "fade", 0.35f }, { "attack", 1 }, { "decay", 1600 }, { "sustain", 0 }, { "release", 120 }, { "touch", 0.2f } } },
        { "Clouded Keys", "Keys", { { "spectrum1", pair }, { "fade", 0.4f }, { "breath", 0.5f }, { "attack", 2 }, { "decay", 2600 }, { "sustain", 0.15f }, { "release", 500 }, { "end", echoes }, { "endMix", 0.25f } } },
        { "Wound Clavinet", "Keys", { { "spectrum1", comb }, { "fade", 0.3f }, { "filterType", 2 }, { "cut", 1800 }, { "slope", 10 }, { "attack", 1 }, { "decay", 900 }, { "sustain", 0.1f }, { "release", 70 }, { "touchBright", 0.6f } } },
        // Bells
        { "Church of Partials", "Bells", { { "spectrum1", bell }, { "fade", 0.35f }, { "attack", 1 }, { "decay", 6000 }, { "sustain", 0 }, { "release", 5000 }, { "apart", 5 } } },
        { "Singing Bowls", "Bells", { { "spectrum1", bell }, { "spectrum2", glass }, { "morph", 0.15f }, { "partials", 7 }, { "apart", 9 }, { "breath", 0.3f }, { "attack", 250 }, { "decay", 9000 }, { "sustain", 0 }, { "release", 6000 }, { "end", swarm } } },
        { "Gong in Fog", "Bells", { { "spectrum1", gongs }, { "fade", 0.5f }, { "attack", 30 }, { "decay", 8000 }, { "sustain", 0 }, { "release", 6000 }, { "tilt", -3 } } },
        { "Tin Bells", "Bells", { { "spectrum1", bell }, { "stretch", 12 }, { "fade", 0.55f }, { "filterType", 1 }, { "cut", 700 }, { "attack", 1 }, { "decay", 2200 }, { "sustain", 0 }, { "release", 1500 } } },
        { "Crystal Rain", "Bells", { { "spectrum1", glass }, { "shift", 60 }, { "fade", 0.5f }, { "attack", 1 }, { "decay", 1800 }, { "sustain", 0 }, { "release", 1200 }, { "end", echoes }, { "endMix", 0.4f } } },
        { "Struck Fifths", "Bells", { { "spectrum1", fifths }, { "fade", 0.4f }, { "attack", 1 }, { "decay", 3500 }, { "sustain", 0 }, { "release", 2500 }, { "apart", 6 } } },
        { "Bent Chimes", "Bells", with ({ { "spectrum1", bell }, { "fade", 0.4f }, { "attack", 1 }, { "decay", 4000 }, { "sustain", 0 }, { "release", 3000 } }, "2>1 700>0", 0, { { st, 25 } }) },
        { "Ringing Bronze", "Bells", { { "spectrum1", drawn }, { "bar1", 0.8f }, { "bar3", 0.6f }, { "bar5", 0.5f }, { "other", 1 }, { "otherDoes", 1 }, { "otherPitch", 6 }, { "otherFine", 35 }, { "otherLevel", 1 }, { "fade", 0.4f }, { "attack", 1 }, { "decay", 4500 }, { "sustain", 0 }, { "release", 3500 } } },
        // Drums and hits
        { "Skins", "Percussion", with ({ { "spectrum1", drums }, { "fade", 0.7f }, { "attack", 1 }, { "decay", 500 }, { "sustain", 0 }, { "release", 300 } }, "1>1 70>0", 0, { { pi_, 40 } }) },
        { "Log Drums", "Percussion", { { "spectrum1", glass }, { "partials", 4 }, { "fade", 0.9f }, { "attack", 1 }, { "decay", 450 }, { "sustain", 0 }, { "release", 250 }, { "tilt", -4 } } },
        { "Metal Sheet", "Percussion", { { "spectrum1", gongs }, { "tilt", 3 }, { "fade", 0.55f }, { "attack", 1 }, { "decay", 1200 }, { "sustain", 0 }, { "release", 800 }, { "shift", 90 } } },
        { "Orchestra Hit From Mars", "Percussion", with ({ { "spectrum1", saw_ }, { "spectrum2", cloud }, { "spectrum3", gongs }, { "attack", 2 }, { "decay", 900 }, { "sustain", 0 }, { "release", 300 }, { "spread", 1 } }, "3>0 250>1", 0, { { mo, 66 } }) },
        // Plucks
        { "Plucked Spectrum", "Plucks", { { "fade", 0.65f }, { "attack", 1 }, { "decay", 1100 }, { "sustain", 0 }, { "release", 300 }, { "touchBright", 0.6f } } },
        { "Harp of Primes", "Plucks", { { "spectrum1", primes }, { "fade", 0.5f }, { "attack", 1 }, { "decay", 1700 }, { "sustain", 0 }, { "release", 600 } } },
        { "Echoing Pluck", "Plucks", { { "spectrum1", square }, { "fade", 0.7f }, { "attack", 1 }, { "decay", 700 }, { "sustain", 0 }, { "release", 200 }, { "end", echoes }, { "endMix", 0.45f }, { "endTime", 0.35f } } },
        { "Koto Shimmer", "Plucks", { { "spectrum1", stiff }, { "tilt", 2 }, { "fade", 0.5f }, { "stretch", 1.5f }, { "attack", 1 }, { "decay", 1500 }, { "sustain", 0 }, { "release", 400 }, { "slowTo2", pi_ }, { "slowBy2", 1.2f }, { "slowRate2", 6.5f } } },
        { "Pipe Struck", "Plucks", { { "spectrum1", scattered }, { "fade", 0.7f }, { "attack", 1 }, { "decay", 300 }, { "sustain", 0 }, { "release", 250 }, { "end", pipe }, { "endMix", 0.6f }, { "endTime", 0.5f }, { "endMoves", 0.1f } } },
        // Movement
        { "Steps of Light", "Movement", with ({ { "spectrum1", saw_ }, { "attack", 5 }, { "release", 250 }, { "inBeats", 1 }, { "slope", 40 }, { "cut", 500 } }, "1>1 249>1 1>0.2 249>0.2 1>0.7 249>0.7 1>0.4 249>0.4", 1, { { cu, 75 } }) },
        { "Morse to the Stars", "Movement", with ({ { "spectrum1", islands }, { "attack", 2 }, { "release", 150 }, { "inBeats", 1 } }, "1>1 120>1 1>0 129>0 1>1 370>1 1>0 127>0", 1, { { lo, 100 } }) },
        { "Spectra in Four", "Movement", with ({ { "spectrum1", organ }, { "spectrum2", ee }, { "spectrum3", glass }, { "spectrum4", comb }, { "attack", 5 }, { "release", 400 }, { "inBeats", 1 } }, "1>0 499>0 1>0.34 499>0.34 1>0.67 499>0.67 1>1 499>1", 1, { { mo, 100 } }) },
        { "Rolling Ripples", "Movement", { { "ripples", 1 }, { "rippleWidth", 5 }, { "rippleSpeed", 3 }, { "attack", 20 }, { "release", 500 }, { "cut", 7000 } } },
        { "Chance of Bells", "Movement", { { "spectrum1", bell }, { "slowTo1", cu }, { "slowShape1", chance }, { "slowRate1", 7 }, { "slowBy1", 45 }, { "cut", 1500 }, { "attack", 10 }, { "release", 1200 }, { "end", echoes } } },
        { "Tilting Table", "Movement", { { "spectrum1", primes }, { "spectrum2", organ }, { "spectrum3", reeds }, { "spectrum4", oo }, { "morph", 0.5f }, { "slowShape1", smooth }, { "slowRate1", 1.5f }, { "slowBy1", 50 }, { "attack", 60 }, { "release", 600 } } },
        { "Wheels Within", "Movement", { { "spectrum1", fifths }, { "ripples", 0.9f }, { "rippleWidth", 3 }, { "rippleSpeed", -1.2f }, { "slowTo2", lo }, { "slowRate2", 4 }, { "slowBy2", 35 }, { "attack", 200 }, { "release", 900 } } },
        { "Slow Siren of Glass", "Movement", { { "spectrum1", glass }, { "slowTo1", sh }, { "slowRate1", 0.25f }, { "slowBy1", 40 }, { "attack", 400 }, { "release", 1500 } } },
        // Voices
        { "One of the Vowels", "Voices", { { "spectrum1", ah }, { "apart", 5 }, { "breath", 0.15f }, { "slowBy2", 1.3f }, { "attack", 90 }, { "release", 300 }, { "end", swarm }, { "endMix", 0.4f } } },
        { "Oo-Ah Machine", "Voices", with ({ { "spectrum1", oo }, { "spectrum2", ah }, { "attack", 20 }, { "release", 250 } }, "300>1 300>0", 1, { { mo, 33 } }) },
        { "Angels Out of Breath", "Voices", { { "spectrum1", ee }, { "spectrum2", ah }, { "morph", 0.12f }, { "breath", 0.9f }, { "attack", 900 }, { "release", 2200 }, { "spread", 1 }, { "end", swarm } } },
        { "Throat Song", "Voices", { { "spectrum1", saw_ }, { "tilt", -4 }, { "peak", 24 }, { "cut", 1500 }, { "follow", 0 }, { "slope", 6 }, { "slowTo1", cu }, { "slowShape1", smooth }, { "slowRate1", 1.1f }, { "slowBy1", 18 }, { "attack", 120 }, { "release", 400 } } },
        // Brass and reeds
        { "Additive Brass", "Brass", with ({ { "tilt", 1 }, { "cut", 500 }, { "slope", 14 }, { "attack", 25 }, { "release", 200 }, { "follow", 0.8f } }, "90>1 500>0.75", 0, { { cu, 55 } }) },
        { "Clarinet in Theory", "Reeds and pipes", { { "spectrum1", square }, { "tilt", -1.5f }, { "attack", 35 }, { "release", 120 }, { "sustain", 1 }, { "breath", 0.08f }, { "slowBy2", 0.7f }, { "playing", 2 } } },
        { "Oboe in Theory", "Reeds and pipes", { { "spectrum1", drawn }, { "bar1", 0.35f }, { "bar2", 0.55f }, { "bar3", 0.9f }, { "bar4", 1 }, { "bar5", 0.7f }, { "bar6", 0.3f }, { "bar7", 0.2f }, { "bar8", 0.18f }, { "bar9", 0.1f }, { "attack", 30 }, { "release", 110 }, { "sustain", 1 }, { "slowBy2", 1.2f }, { "playing", 2 } } },
        { "Blown Pipes", "Reeds and pipes", { { "spectrum1", drawn }, { "bar1", 1 }, { "bar2", 0.25f }, { "bar3", 0.1f }, { "other", 5 }, { "otherLevel", 0.25f }, { "otherCut", 2500 }, { "attack", 60 }, { "release", 160 }, { "sustain", 1 }, { "end", pipe }, { "endMix", 0.25f }, { "endMoves", 0 } } },
        { "Horn Across a Lake", "Brass", { { "spectrum1", pair }, { "spectrum2", saw_ }, { "tilt", -3 }, { "attack", 120 }, { "release", 500 }, { "end", echoes }, { "endMix", 0.35f }, { "endTime", 0.7f }, { "wheelBy", 33 } } },
        // Effects
        { "Falling Through the Floor", "Effects", with ({ { "spectrum1", saw_ }, { "attack", 5 }, { "release", 1500 }, { "end", echoes } }, "1>1 6000>0", 0, { { pi_, 100 }, { sh, 30 } }) },
        { "Unscrewing the Sky", "Effects", with ({ { "spectrum1", fifths }, { "attack", 300 }, { "release", 2000 }, { "spread", 1 } }, "5000>1 5000>0", 1, { { st, 100 } }) },
        { "Radio Partials", "Effects", { { "spectrum1", scattered }, { "slowTo1", sh }, { "slowShape1", chance }, { "slowRate1", 9 }, { "slowBy1", 70 }, { "attack", 5 }, { "release", 300 } } },
        { "The Pipe Speaks", "Effects", { { "spectrum1", cloud }, { "end", pipe }, { "endMix", 0.8f }, { "endMoves", 1 }, { "endTime", 0.7f }, { "attack", 100 }, { "release", 1000 } } },
        { "Insect Parliament", "Effects", { { "spectrum1", island }, { "breath", 1 }, { "slowTo1", lo }, { "slowShape1", sq }, { "slowRate1", 13 }, { "slowBy1", 60 }, { "attack", 50 }, { "release", 500 }, { "shift", 200 } } },
        { "Magnetic Storm", "Effects", with ({ { "spectrum1", gongs }, { "spectrum2", cloud }, { "spectrum3", drums }, { "other", 5 }, { "otherDoes", 1 }, { "otherLevel", 0.5f }, { "otherCut", 300 }, { "attack", 1500 }, { "release", 3000 } }, "2500>1 1800>0.2 3000>0.7", 1, { { mo, 66 }, { cu, 20 } }) },
        { "Upward Glass Lift", "Effects", with ({ { "spectrum1", glass }, { "attack", 200 }, { "release", 1500 }, { "end", swarm } }, "8000>1", 0, { { pi_, 100 }, { ri, 80 } }) },
        { "Deep Space Relay", "Effects", { { "spectrum1", octaves }, { "slowTo1", mo }, { "slowShape1", chance }, { "slowRate1", 3 }, { "slowBy1", 100 }, { "spectrum2", bell }, { "spectrum3", island }, { "spectrum4", sine }, { "attack", 5 }, { "release", 700 }, { "end", echoes }, { "endMix", 0.5f } } },
        { "Partials for a Lullaby", "Keys", { { "spectrum1", sine }, { "spectrum2", organ }, { "morph", 0.1f }, { "fade", 0.5f }, { "attack", 2 }, { "decay", 2400 }, { "sustain", 0 }, { "release", 500 }, { "ripples", 0.3f }, { "slowTo2", lo }, { "slowBy2", 15 } } },
        { "Tilted Strings", "Strings", { { "spectrum1", stiff }, { "tilt", -3.5f }, { "apart", 8 }, { "attack", 180 }, { "release", 450 }, { "sustain", 1 }, { "slowBy2", 1.1f }, { "slowRate2", 5.4f }, { "spread", 0.9f }, { "end", swarm }, { "endMix", 0.3f } } },
        { "Hundred Small Bows", "Strings", { { "spectrum1", saw_ }, { "breath", 0.55f }, { "apart", 24 }, { "tilt", -2 }, { "attack", 420 }, { "release", 900 }, { "spread", 1 }, { "cut", 5500 } } },
        { "Bowed Comb", "Strings", with ({ { "spectrum1", comb }, { "spectrum2", stiff }, { "attack", 250 }, { "release", 600 }, { "tilt", -2 }, { "slowBy2", 1.4f } }, "900>1 1500>0.4", 0, { { mo, 30 } }) },
        { "Primes in Brass", "Brass", with ({ { "spectrum1", primes }, { "cut", 700 }, { "slope", 16 }, { "attack", 18 }, { "release", 180 }, { "peak", 6 } }, "60>1 300>0.6", 0, { { cu, 60 } }) },
        { "Sixteen Drawn at Random", "Organs", { { "spectrum1", drawn }, { "bar1", 0.7f }, { "bar2", 0.1f }, { "bar3", 0.9f }, { "bar4", 0 }, { "bar5", 0.3f }, { "bar7", 0.6f }, { "bar9", 0.4f }, { "bar13", 0.5f }, { "attack", 10 }, { "release", 90 }, { "sustain", 1 }, { "touch", 0.2f }, { "end", swarm }, { "endMix", 0.5f }, { "endMoves", 0.8f } } },
        { "Pluck of the Fifths", "Plucks", { { "spectrum1", fifths }, { "spectrum2", stiff }, { "morph", 0.15f }, { "fade", 0.75f }, { "attack", 1 }, { "decay", 1300 }, { "sustain", 0 }, { "release", 450 }, { "end", pipe }, { "endMix", 0.25f }, { "endTime", 0.35f } } },
        { "Notch in the Ice", "Pads", with ({ { "spectrum1", glass }, { "spectrum2", stiff }, { "morph", 0.2f }, { "filterType", 3 }, { "slope", 45 }, { "cut", 600 }, { "attack", 1400 }, { "release", 3200 } }, "5000>1 7000>0", 1, { { cu, 70 }, { ri, 40 } }) },
        { "Cartoon Spring", "Effects", with ({ { "spectrum1", glass }, { "attack", 1 }, { "decay", 900 }, { "sustain", 0 }, { "release", 500 } }, "1>1 60>0 60>0.7 60>0 60>0.45 70>0 70>0.2 80>0", 0, { { pi_, 90 }, { st, 30 } }) },
    };
    return sounds;
}

} // namespace ek
