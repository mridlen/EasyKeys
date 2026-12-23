#include "Later.h"
#include "PolyModule.h"
#include "Recordings.h"
#include "Samples.h"
#include "../effects/EffectTools.h"

namespace ek
{
namespace
{
using tools::twoPi;

/** A cloud of short pieces of a recording: where in it they are from, how long, how many, and how far apart they may be. */
class Granular final : public PolyModule, public TakesRecording, private juce::Timer
{
public:
    enum Wheel { toPlace, toSize, toScatter, toTone, toChords, wheelTargets };
    Granular() : PolyModule ({ "granular", "Granular Synth", "Clouds made of short pieces of a recording: yours, or one of its own", 0xffa5d86e, true, "Granular" })
    {
        juce::StringArray names { "Your own" }; names.addArray (Recording::names());
        source = &add (Param::choice ("source", "Recording", names, 1));
        root = &add (Param::linear ("root", "Its note", 0.0f, 127.0f, 60.0f, ""));
        place = &add (Param::percent ("place", "Place", 0.4f));
        travel = &add (Param::linear ("travel", "Travels", -200.0f, 200.0f, 12.0f, "%"));
        scatter = &add (Param::percent ("scatter", "Scatter", 0.12f));
        size = &add (Param::logarithmic ("size", "Size", 4.0f, 1500.0f, 120.0f, "ms"));
        density = &add (Param::logarithmic ("density", "How many", 0.7f, 150.0f, 28.0f, "/s"));
        uneven = &add (Param::percent ("uneven", "Uneven", 0.5f));
        shape = &add (Param::percent ("shape", "Shape", 0.5f));
        reverse = &add (Param::percent ("reverse", "Backwards", 0.0f));
        pitch = &add (Param::linear ("pitch", "Pitch", -36.0f, 36.0f, 0.0f, "st"));
        loose = &add (Param::linear ("loose", "Out of tune", 0.0f, 100.0f, 5.0f, "ct"));
        interval = &add (Param::choice ("interval", "Some go to", { "Octaves", "Fifths and octaves", "A major chord", "A minor chord", "Fourths", "Pentatonic", "Whole tones", "Anywhere" }, 0));
        others = &add (Param::percent ("others", "How often", 0.0f));
        spread = &add (Param::percent ("spread", "Spread", 0.6f));
        keys = &add (Param::choice ("keys", "Keys choose", { "The pitch", "The place", "Both" }, 0));
        attack = &add (Param::logarithmic ("attack", "Attack", 1.0f, 10000.0f, 60.0f, "ms"));
        decay = &add (Param::logarithmic ("decay", "Decay", 5.0f, 20000.0f, 1500.0f, "ms"));
        sustain = &add (Param::percent ("sustain", "Sustain", 1.0f));
        release = &add (Param::logarithmic ("release", "Release", 5.0f, 15000.0f, 600.0f, "ms"));
        cutoff = &add (Param::logarithmic ("cutoff", "Cutoff", 60.0f, 20000.0f, 20000.0f, "Hz"));
        resonance = &add (Param::percent ("resonance", "Resonance", 0.1f));
        filterBy = &add (Param::linear ("filterBy", "By the envelope", -60.0f, 60.0f, 0.0f, "st"));
        lowCut = &add (Param::logarithmic ("lowCut", "Low cut", 10.0f, 2000.0f, 10.0f, "Hz"));
        lfoRate = &add (Param::logarithmic ("lfoRate", "Speed", 0.02f, 20.0f, 0.3f, "Hz"));
        lfoShape = &add (Param::choice ("lfoShape", "Wave", { "Sine", "Triangle", "Square", "Chance" }, 0));
        lfoPlace = &add (Param::percent ("lfoPlace", "Place", 0.0f));
        lfoPitch = &add (Param::linear ("lfoPitch", "Pitch", 0.0f, 12.0f, 0.0f, "st"));
        lfoTone = &add (Param::linear ("lfoTone", "Cutoff", 0.0f, 48.0f, 0.0f, "st"));
        lfoSize = &add (Param::percent ("lfoSize", "Size", 0.0f));
        wheelTo = &add (Param::choice ("wheelTo", "Wheel", { "Place", "Size", "Scatter", "Cutoff", "Others" }, toPlace));
        touch = &add (Param::percent ("touch", "Touch", 0.5f));
        freeze = &add (Param::toggle ("freeze", "Freeze", false));
        bendRange = &add (Param::linear ("bendRange", "Bend", 0.0f, 24.0f, 2.0f, "st"));
        volume = &add (Param::linear ("volume", "Volume", -24.0f, 24.0f, 0.0f, "dB", 1));
        for (auto& s : shown) s.store (-1.0f);
    }
    ~Granular() override { stopTimer(); }

    void chosen() override { isChosen = true; build(); if (juce::MessageManager::getInstanceWithoutCreating() != nullptr && ! isTimerRunning()) startTimerHz (10); }
    void setOwn (const juce::String& f) override { if (f == file) return; file = f; touched(); built = -1; build(); }
    juce::String own() const override { return file; }
    Remedy remedy() const override { return source->choiceIndex() == 0 ? Remedy::chooseRecording : Remedy::none; }
    juce::String status() const override
    {
        if (source->choiceIndex() != 0) return {};
        if (file.isEmpty()) return "Choose a recording to make grains of";
        if (heard == nullptr) return "\"" + SampleStore::nameOfOwn (file) + "\" is missing from your recordings";
        return "Your own: " + SampleStore::nameOfOwn (file);
    }

    std::vector<Page> panel() override
    {
        Graph g;
        g.type = Graph::Type::picture;
        g.live = true;
        g.dragX = "place"; g.dragY = "scatter";
        g.watched = { "source", "place", "scatter", "freeze" };
        g.picture = [this] (juce::Graphics& to, juce::Rectangle<float> r)
        {
            r = r.reduced (8.0f, 6.0f);
            const auto accent = juce::Colour (info.accent);
            const auto wide = 0.5f * scatter->get() * r.getWidth(), x = r.getX() + place->get() * r.getWidth();
            to.setColour (accent.withAlpha (0.10f));
            to.fillRect (juce::Rectangle<float>::leftTopRightBottom (juce::jmax (r.getX(), x - wide), r.getY(), juce::jmin (r.getRight(), x + wide), r.getBottom()));
            juce::Path p;
            for (size_t i = 0; i < outline.size(); ++i)
            {
                const auto h = juce::jmax (0.5f, 0.42f * r.getHeight() * outline[i]);
                p.addRectangle (r.getX() + r.getWidth() * (float) i / (float) outline.size(), r.getCentreY() - h, juce::jmax (1.0f, r.getWidth() / (float) outline.size() - 1.0f), 2.0f * h);
            }
            to.setColour (accent.withAlpha (0.45f));
            to.fillPath (p);
            to.setColour (juce::Colours::white.withAlpha (0.5f));
            to.fillRect (x - 0.5f, r.getY(), 1.0f, r.getHeight());
            for (size_t i = 0; i < shown.size(); ++i)
                if (const auto s = shown[i].load (std::memory_order_relaxed); s >= 0.0f)
                {
                    to.setColour (juce::Colours::white.withAlpha (0.8f));
                    to.fillEllipse (juce::Rectangle<float> (5, 5).withCentre ({ r.getX() + r.getWidth() * s, r.getY() + r.getHeight() * (0.1f + 0.8f * (float) ((i * 7) % shown.size()) / (float) shown.size()) }));
                }
        };
        return { { "Grains", {
                     { { "The recording, and the grains in it", 1.0f, { { { "source", "" }, { "root", "Its note", {}, "source", 0 }, { "place", "Place" }, { "travel", "Travels" }, { "scatter", "Scatter" }, { "freeze", "Freeze" } } }, g } },
                     { { "Grains", 1.3f, { { { "size", "Size" }, { "density", "How many" }, { "uneven", "Uneven" }, { "shape", "Shape" }, { "reverse", "Backwards" }, { "spread", "Spread" } } } },
                       { "Pitch", 1.2f, { { { "keys", "Keys" }, { "pitch", "Pitch" }, { "loose", "Out of tune" } }, { { "interval", "Some go to" }, { "others", "How often" } } } } } } },
                 { "Shape and movement", {
                     { { "Loudness", 1.0f, { { { "attack", "Attack" }, { "decay", "Decay" }, { "sustain", "Sustain" }, { "release", "Release" } } } },
                       { "Filter", 1.0f, { { { "cutoff", "Cutoff" }, { "resonance", "Resonance" }, { "filterBy", "Envelope" }, { "lowCut", "Low cut" } } } } },
                     { { "Slow wave", 1.3f, { { { "lfoShape", "" }, { "lfoRate", "Speed" }, { "lfoPlace", "Place" }, { "lfoPitch", "Pitch" }, { "lfoTone", "Cutoff" }, { "lfoSize", "Size" } } } },
                       { "Playing", 1.0f, { { { "wheelTo", "Wheel" }, { "touch", "Touch" }, { "bendRange", "Bend" }, { "volume", "Volume" } } } } } } } };
    }

protected:
    void replaced() override { if (isChosen) build(); }
    void saveExtra (juce::XmlElement& xml) const override { if (file.isNotEmpty()) xml.createNewChildElement ("Recording")->setAttribute ("file", file); }
    void loadExtra (const juce::XmlElement& xml) override { const auto* e = xml.getChildByName ("Recording"); setOwn (e != nullptr ? e->getStringAttribute ("file") : juce::String()); }

    void ready() override
    {
        // Half a turn of a cosine, from 0 to 1: how grains rise and fall
        for (size_t i = 0; i < rise.size(); ++i) rise[i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * (float) juce::jmin (i, (size_t) 256) / 256.0f);
    }
    void silence() override
    {
        for (auto& v : voices) v = {};
        for (auto& g : grains) g.voice = -1;
        for (auto& s : shown) s = -1.0f;
        clock = 0; seed = 5; turn = 0.0f; chance = 0.0f; dip = 1.0f;
        playing = wanted.load (std::memory_order_acquire);
    }

    void press_ (int key, float velocity) override
    {
        Voice* v = nullptr;
        for (auto& x : voices) if (x.sounds && x.key == key) { v = &x; break; }
        if (v == nullptr) for (auto& x : voices) if (! x.sounds) { v = &x; break; }
        if (v == nullptr) { v = &voices[0]; for (auto& x : voices) if (x.held != v->held ? ! x.held : x.since < v->since) v = &x; }
        const auto was = v->sounds ? v->level : 0.0f;
        *v = {};
        v->key = key; v->velocity = velocity; v->since = ++clock; v->level = was;
        v->sounds = v->held = v->rising = true;
    }
    void letGo (int key) override { for (auto& v : voices) if (v.key == key) v.held = false; }

    void render (float* l, float* r, int n) override
    {
        // Another recording comes in from silence, once the old one is no longer needed
        const auto* want = wanted.load (std::memory_order_acquire);
        if (want != playing)
        {
            dip -= (float) n / (0.008f * rate);
            if (dip <= 0.0f) { for (auto& g : grains) g.voice = -1; playing = want; dip = 0.0f; }
        }
        else dip = juce::jmin (1.0f, dip + (float) n / (0.008f * rate));
        inUse.store (playing, std::memory_order_release);

        const auto step = (float) n / rate;
        const auto was = turn;
        turn += lfoRate->natural() * step;
        if (turn >= 1.0f) { turn -= std::floor (turn); chance = random(); }
        const auto wave = lfoShape->choiceIndex() == 0 ? std::sin (twoPi * turn) : lfoShape->choiceIndex() == 1 ? 1.0f - 4.0f * std::abs (turn - 0.5f) : lfoShape->choiceIndex() == 2 ? (turn < 0.5f ? 1.0f : -1.0f) : chance;
        juce::ignoreUnused (was);
        const auto hand = juce::jlimit (0.0f, 1.0f, wheel + press);
        const auto to = wheelTo->choiceIndex();
        const auto up = step * 1000.0f / attack->natural(), down = 1.0f - std::exp (-step * 4000.0f / decay->natural()), away = std::exp (-step * 6900.0f / release->natural());
        const auto length = playing != nullptr ? juce::jmax (64, playing->size()) : 64;
        const auto seconds = playing != nullptr ? (float) length / (float) playing->rate : 1.0f;
        const auto toneNow = toneWas < 0.0f ? cutoff->natural() : toneWas + (cutoff->natural() - toneWas) * (1.0f - std::exp (-step / 0.02f));
        toneWas = toneNow;
        for (size_t vi = 0; vi < voices.size(); ++vi)
        {
            auto& v = voices[vi];
            if (! v.sounds) continue;
            v.before = v.level;
            if (! v.held) v.level *= away;
            else if (v.rising) { v.level += up; if (v.level >= 1.0f) { v.level = 1.0f; v.rising = false; } }
            else v.level += (sustain->get() - v.level) * down;
            if (! v.held && v.level < 2.0e-5f) { v.sounds = false; for (auto& g : grains) if (g.voice == (int) vi) g.voice = -1; continue; }
            if (! freeze->isOn()) { v.moved += 0.01f * travel->natural() * step / seconds; v.moved -= std::floor (v.moved); }
            if (playing == nullptr) continue;
            // As many grains as are due
            v.due -= step * density->natural();
            while (v.due <= 0.0f)
            {
                begin ((int) vi, hand, to, wave, seconds, length);
                v.due += juce::jmax (0.05f, 1.0f + 0.95f * uneven->get() * random());
            }
        }

        for (auto& o : out) for (auto& x : o) x.fill (0.0f);
        for (size_t i = 0; i < grains.size(); ++i)
        {
            auto& g = grains[i];
            if (g.voice < 0) { if (i < shown.size()) shown[i].store (-1.0f, std::memory_order_relaxed); continue; }
            auto& to2 = out[(size_t) g.voice];
            const auto last = (double) (length - 1);
            for (int k = 0; k < n; ++k)
            {
                if (g.age >= 1.0f || g.at < 0.0 || g.at >= last) { g.voice = -1; break; }
                const auto edge = juce::jmin (g.age * g.rises, (1.0f - g.age) * g.falls);
                const auto x = playing->at (g.at) * g.gain * (edge >= 1.0f ? 1.0f : rise[(size_t) (256.0f * edge)]);
                to2[0][(size_t) k] += x * g.left; to2[1][(size_t) k] += x * g.right;
                g.at += g.step; g.age += g.ages;
            }
            if (i < shown.size()) shown[i].store (g.voice < 0 ? -1.0f : (float) (g.at / last), std::memory_order_relaxed);
        }

        const auto high = juce::jmin (0.4f, lowCut->natural() / rate) * twoPi, q = 1.42f - 1.36f * resonance->get();
        for (size_t vi = 0; vi < voices.size(); ++vi)
        {
            auto& v = voices[vi];
            if (! v.sounds) continue;
            const auto loud = 1.0f - touch->get() * (1.0f - v.velocity * v.velocity);
            const auto bright = filterBy->natural() * (filterBy->natural() < 0.0f ? v.level : v.level - 1.0f) + lfoTone->natural() * wave + (to == toTone ? 48.0f * hand : 0.0f);
            const auto hz = juce::jlimit (30.0f, 0.42f * rate, toneNow * std::exp2 (bright / 12.0f));
            const auto isOpen = toneNow > 19500.0f && bright > -0.5f;
            const auto k = std::tan (juce::MathConstants<float>::pi * hz / rate);
            for (int i = 0; i < n; ++i)
            {
                const auto a = (v.before + (v.level - v.before) * (float) i / (float) n) * loud * dip;
                for (size_t ch = 0; ch < 2; ++ch)
                {
                    auto x = out[vi][ch][(size_t) i];
                    auto& f = v.filter[ch];
                    f.dc += (x - f.dc) * high; if (lowCut->natural() > 10.5f) x -= f.dc;
                    if (! isOpen) { const auto hp = (x - (q + k) * f.b - f.l) / (1.0f + k * (k + q)), bp = k * hp + f.b, lp = k * bp + f.l; f.b = k * hp + bp; f.l = k * bp + lp; x = lp; }
                    (ch == 0 ? l : r)[i] += a * x;
                }
            }
        }
    }

private:
    struct Filter { float dc = 0, b = 0, l = 0; };
    struct Voice
    {
        int key = -1;
        bool sounds = false, held = false, rising = false;
        float velocity = 0, level = 0, before = 0, moved = 0, due = 0;
        juce::int64 since = 0;
        Filter filter[2];
    };
    struct Grain { int voice = -1; double at = 0, step = 1; float age = 0, ages = 0.01f, rises = 2, falls = 2, gain = 0, left = 0, right = 0; };

    void begin (int vi, float hand, int to, float wave, float seconds, int length)
    {
        const auto& v = voices[(size_t) vi];
        Grain* g = nullptr;
        for (auto& x : grains) if (x.voice < 0) { g = &x; break; }
        if (g == nullptr) return; // enough is enough
        const auto which = keys->choiceIndex();
        // Which note this one plays
        auto note = (which == 1 ? 60.0f : (float) v.key) + pitch->natural() + bend * bendRange->natural() + lfoPitch->natural() * wave + 0.01f * loose->natural() * random();
        const auto often = juce::jlimit (0.0f, 1.0f, others->get() + (to == toChords ? hand : 0.0f));
        if (often > 0.0f && 0.5f + 0.5f * random() < often)
        {
            static constexpr int steps[8][6] { { 12, -12, 12, 24, -12, 12 }, { 7, 12, -12, 19, 7, 12 }, { 4, 7, 12, 16, 7, -12 }, { 3, 7, 12, 15, 7, -12 }, { 5, 10, -5, 12, 5, 17 }, { 2, 4, 7, 9, 12, 14 }, { 2, 4, 6, 8, 10, 12 }, { 0, 0, 0, 0, 0, 0 } };
            const auto i = interval->choiceIndex();
            note += i == 7 ? 24.0f * random() : (float) steps[juce::jlimit (0, 7, i)][juce::jlimit (0, 5, (int) (3.0f + 3.0f * random()))];
        }
        const auto ratio = std::exp2 (juce::jlimit (-60.0f, 48.0f, note - (source->choiceIndex() == 0 ? std::round (root->natural()) : 60.0f)) / 12.0f);
        const auto long_ = juce::jlimit (0.003f, 3.0f, 0.001f * size->natural() * std::exp2 ((to == toSize ? 3.0f * hand : 0.0f) + 2.0f * lfoSize->get() * wave));
        auto where = place->get() + v.moved + (which >= 1 ? ((float) v.key - 60.0f) / 48.0f : 0.0f) + (to == toPlace ? hand : 0.0f) + 0.5f * lfoPlace->get() * wave + 0.5f * juce::jmin (1.0f, scatter->get() + (to == toScatter ? hand : 0.0f)) * random();
        where -= std::floor (where);
        // It has to fit in what there is
        const auto takes = long_ * (float) playing->rate * ratio;
        const auto back = 0.5f + 0.5f * random() < reverse->get();
        const auto room = juce::jmax (0.0f, (float) length - takes - 4.0f);
        const auto from = juce::jmin (where * (float) length, room);
        *g = {};
        g->voice = vi;
        g->step = (back ? -1.0 : 1.0) * (double) ratio * playing->rate / rate;
        g->at = back ? juce::jmin ((double) (from + takes), (double) length - 2.0) : (double) from;
        g->ages = 1.0f / juce::jmax (64.0f, long_ * rate);
        // From struck, by way of round, to nearly square
        const auto s = shape->get();
        const auto rising = s < 0.5f ? 0.02f + 0.96f * s : 0.5f - 0.9f * (s - 0.5f), falling = s < 0.5f ? 1.0f - rising : rising;
        g->rises = 1.0f / juce::jmax (rising, 0.0015f / long_); g->falls = 1.0f / juce::jmax (falling, 0.0015f / long_);
        // The more there are at once the less each is, so that the cloud stays as loud
        const auto atOnce = juce::jmax (1.0f, density->natural() * long_);
        g->gain = 0.55f * playing->strength / std::sqrt (atOnce) * (1.0f + 0.35f * uneven->get() * random());
        const auto pan = spread->get() * random();
        g->left = std::sqrt (0.5f * (1.0f - pan)); g->right = std::sqrt (0.5f * (1.0f + pan));
        juce::ignoreUnused (seconds);
    }

    /** Makes or reads what is chosen, if it isn't there yet. Message thread. */
    void timerCallback() override { build(); }
    void build()
    {
        if (! isChosen) return;
        // What the audio thread has let go of may go
        const auto* used = inUse.load (std::memory_order_acquire);
        std::erase_if (kept, [&] (const auto& k) { return k.get() != used && k != heard; });
        const auto which = source->choiceIndex();
        if (which == built) return;
        built = which;
        heard = which == 0 ? Recording::own (file) : Recording::made (which - 1);
        if (heard != nullptr) kept.push_back (heard);
        outline.assign (160, 0.0f);
        if (heard != nullptr)
            for (size_t i = 0; i < outline.size(); ++i)
            {
                const auto per = juce::jmax (1, heard->size() / (int) outline.size());
                for (int k = 0; k < per; k += 7) outline[i] = juce::jmax (outline[i], std::abs ((float) heard->samples[(size_t) juce::jmin (heard->size() - 1, (int) i * per + k)]) / 32000.0f);
            }
        wanted.store (heard.get(), std::memory_order_release);
    }

    Param *source, *root, *place, *travel, *scatter, *size, *density, *uneven, *shape, *reverse, *pitch, *loose, *interval, *others, *spread, *keys, *attack, *decay, *sustain, *release,
          *cutoff, *resonance, *filterBy, *lowCut, *lfoRate, *lfoShape, *lfoPlace, *lfoPitch, *lfoTone, *lfoSize, *wheelTo, *touch, *freeze, *bendRange;

    // Message thread
    juce::String file;
    bool isChosen = false;
    int built = -1;
    std::shared_ptr<const Recording> heard;
    std::vector<std::shared_ptr<const Recording>> kept; // until the audio thread no longer uses them
    std::vector<float> outline;
    // Both
    std::atomic<const Recording*> wanted { nullptr }, inUse { nullptr };
    std::array<std::atomic<float>, 48> shown;
    // Audio thread
    const Recording* playing = nullptr;
    std::array<Voice, 10> voices;
    std::array<Grain, 160> grains;
    std::array<std::array<std::array<float, chunk>, 2>, 10> out {};
    std::array<float, 258> rise {};
    float turn = 0, chance = 0, dip = 1, toneWas = -1;
    juce::int64 clock = 0;
};
} // namespace

std::unique_ptr<Module> createGranular() { return std::make_unique<Granular>(); }

const std::vector<LaterSound>& granularSounds()
{
    enum { glass = 1, choir, metal, plucks, bells, breath, rain, surf, machine, saws, talk, record, flute, brass, radio, drops };
    enum { octaves, fifths, major, minor, fourths, penta, whole, anywhere };
    enum { sine, triangle, square, chance };
    enum { thePlace = 1, both };
    static const std::vector<LaterSound> sounds {
        { "Granular Synth", "Pads", {} },
        // Pads
        { "Slow Glass", "Pads", { { "travel", 5 }, { "size", 400 }, { "density", 14 }, { "attack", 1500 }, { "release", 2500 }, { "others", 0.15f } } },
        { "Vowel Cloud", "Pads", { { "source", choir }, { "place", 0.1f }, { "travel", 15 }, { "size", 250 }, { "attack", 800 }, { "release", 1800 }, { "scatter", 0.08f } } },
        { "Frozen Choir", "Pads", { { "source", choir }, { "place", 0.55f }, { "travel", 0 }, { "scatter", 0.03f }, { "size", 500 }, { "density", 12 }, { "attack", 1200 }, { "release", 3000 }, { "loose", 9 } } },
        { "Metal Clouds", "Pads", { { "source", metal }, { "travel", 8 }, { "scatter", 0.4f }, { "size", 600 }, { "density", 10 }, { "attack", 1800 }, { "release", 4000 } } },
        { "Bed of Saws", "Pads", { { "source", saws }, { "place", 0.2f }, { "travel", 6 }, { "size", 300 }, { "loose", 12 }, { "attack", 700 }, { "release", 1500 } } },
        { "Opening Saws", "Pads", { { "source", saws }, { "place", 0.02f }, { "travel", 35 }, { "scatter", 0.05f }, { "size", 220 }, { "attack", 400 }, { "release", 1200 } } },
        { "Breath of the Sea", "Pads", { { "source", surf }, { "travel", 25 }, { "size", 700 }, { "density", 9 }, { "scatter", 0.2f }, { "attack", 2000 }, { "release", 3500 }, { "volume", 2 } } },
        { "Flutes in the Mist", "Pads", { { "source", flute }, { "travel", 4 }, { "scatter", 0.5f }, { "size", 350 }, { "loose", 14 }, { "others", 0.3f }, { "attack", 1000 }, { "release", 2500 } } },
        { "Soft Brass Haze", "Pads", { { "source", brass }, { "place", 0.12f }, { "travel", 3 }, { "size", 320 }, { "attack", 900 }, { "release", 1600 }, { "cutoff", 2600 } } },
        { "Major Mist", "Pads", { { "interval", major }, { "others", 0.55f }, { "size", 450 }, { "density", 16 }, { "attack", 1500 }, { "release", 3500 }, { "travel", 6 } } },
        { "Minor Mist", "Pads", { { "source", metal }, { "interval", minor }, { "others", 0.55f }, { "size", 500 }, { "density", 14 }, { "attack", 1700 }, { "release", 3800 }, { "scatter", 0.25f } } },
        { "Fifths Above the Trees", "Pads", { { "source", choir }, { "place", 0.3f }, { "interval", fifths }, { "others", 0.6f }, { "size", 380 }, { "attack", 1300 }, { "release", 3000 } } },
        { "Tidal Glass", "Pads", { { "lfoPlace", 0.7f }, { "lfoRate", 0.08f }, { "travel", 0 }, { "size", 300 }, { "attack", 1100 }, { "release", 2800 } } },
        { "Old Film", "Pads", { { "source", record }, { "travel", 40 }, { "scatter", 0.1f }, { "size", 260 }, { "attack", 500 }, { "release", 1500 }, { "cutoff", 5000 } } },
        { "Ghost Orchestra", "Pads", { { "source", brass }, { "scatter", 1 }, { "travel", 0 }, { "size", 700 }, { "density", 10 }, { "reverse", 0.5f }, { "attack", 1500 }, { "release", 3500 } } },
        { "Warm Blanket", "Pads", { { "source", saws }, { "place", 0.1f }, { "travel", 0 }, { "scatter", 0.1f }, { "size", 500 }, { "density", 10 }, { "cutoff", 1400 }, { "attack", 600 }, { "release", 1500 }, { "interval", octaves }, { "others", 0.2f } } },
        { "Night Air", "Pads", { { "source", breath }, { "travel", 10 }, { "size", 400 }, { "scatter", 0.3f }, { "attack", 1200 }, { "release", 3000 } } },
        { "Shining Plucks Held", "Pads", { { "source", plucks }, { "place", 0.7f }, { "travel", 0 }, { "scatter", 0.5f }, { "size", 500 }, { "density", 18 }, { "attack", 900 }, { "release", 2500 } } },
        { "Bells Without Strokes", "Pads", { { "source", bells }, { "reverse", 1 }, { "scatter", 0.8f }, { "size", 800 }, { "density", 9 }, { "attack", 1500 }, { "release", 4000 }, { "travel", 0 } } },
        { "Far Radio Choir", "Pads", { { "source", radio }, { "scatter", 0.3f }, { "travel", 12 }, { "size", 300 }, { "cutoff", 2200 }, { "resonance", 0.4f }, { "attack", 1400 }, { "release", 2600 } } },
        { "Cathedral of Grains", "Pads", { { "source", choir }, { "scatter", 0.6f }, { "size", 900 }, { "density", 12 }, { "interval", octaves }, { "others", 0.4f }, { "travel", 0 }, { "attack", 2200 }, { "release", 6000 } } },
        { "Low Fog", "Pads", { { "source", metal }, { "pitch", -12 }, { "size", 800 }, { "density", 9 }, { "cutoff", 900 }, { "attack", 2000 }, { "release", 4500 }, { "scatter", 0.3f } } },
        { "Silver Threads", "Pads", { { "place", 0.9f }, { "travel", 0 }, { "scatter", 0.1f }, { "pitch", 12 }, { "lowCut", 600 }, { "size", 350 }, { "attack", 1300 }, { "release", 3000 } } },
        { "Pentatonic Garden", "Pads", { { "source", flute }, { "interval", penta }, { "others", 0.7f }, { "size", 420 }, { "density", 10 }, { "attack", 1100 }, { "release", 3000 }, { "scatter", 0.6f } } },
        // Textures that sparkle
        { "Falling Glass", "Sparkles", { { "source", bells }, { "size", 90 }, { "density", 9 }, { "uneven", 1 }, { "shape", 0.05f }, { "scatter", 1 }, { "others", 0.6f }, { "spread", 1 }, { "release", 1500 } } },
        { "Rain on Strings", "Sparkles", { { "source", plucks }, { "size", 160 }, { "density", 11 }, { "uneven", 1 }, { "shape", 0.02f }, { "scatter", 1 }, { "interval", penta }, { "others", 0.6f }, { "spread", 0.9f } } },
        { "Fireflies", "Sparkles", { { "place", 0.8f }, { "size", 60 }, { "density", 7 }, { "uneven", 1 }, { "shape", 0.1f }, { "pitch", 12 }, { "interval", penta }, { "others", 0.8f }, { "spread", 1 }, { "scatter", 0.4f } } },
        { "Drops in a Cave", "Sparkles", { { "source", drops }, { "travel", 60 }, { "size", 300 }, { "density", 6 }, { "shape", 0.05f }, { "scatter", 0.8f }, { "spread", 1 }, { "release", 1200 }, { "volume", 3 } } },
        { "Stars Come Out", "Sparkles", { { "source", bells }, { "pitch", 12 }, { "size", 220 }, { "density", 5 }, { "uneven", 1 }, { "shape", 0.03f }, { "scatter", 1 }, { "interval", major }, { "others", 0.7f }, { "spread", 1 }, { "attack", 900 }, { "release", 3000 } } },
        { "Harp in the Wind", "Sparkles", { { "source", plucks }, { "place", 0.3f }, { "size", 280 }, { "density", 8 }, { "uneven", 0.8f }, { "shape", 0 }, { "scatter", 0.6f }, { "interval", fifths }, { "others", 0.6f } } },
        { "Popping Corn", "Sparkles", { { "source", rain }, { "size", 25 }, { "density", 22 }, { "uneven", 1 }, { "shape", 0.05f }, { "pitch", -12 }, { "loose", 100 }, { "scatter", 1 }, { "volume", 4 } } },
        { "Icicles", "Sparkles", { { "place", 0.95f }, { "travel", 0 }, { "size", 40 }, { "density", 14 }, { "uneven", 0.9f }, { "shape", 0 }, { "pitch", 24 }, { "interval", fourths }, { "others", 0.6f }, { "spread", 1 } } },
        { "Tin Birds", "Sparkles", { { "source", radio }, { "size", 45 }, { "density", 12 }, { "uneven", 1 }, { "shape", 0.2f }, { "scatter", 1 }, { "pitch", 12 }, { "interval", penta }, { "others", 0.5f } } },
        { "Clock Shop", "Sparkles", { { "source", machine }, { "size", 50 }, { "density", 12 }, { "uneven", 0 }, { "shape", 0 }, { "scatter", 0.5f }, { "others", 0.4f }, { "travel", 100 } } },
        { "Chimes on a Porch", "Sparkles", { { "source", metal }, { "size", 500 }, { "density", 4 }, { "uneven", 1 }, { "shape", 0 }, { "scatter", 1 }, { "interval", penta }, { "others", 0.8f }, { "pitch", 12 }, { "release", 2500 } } },
        // Keys and plucks
        { "Grain Piano", "Keys", { { "source", plucks }, { "place", 0.5f }, { "travel", 100 }, { "scatter", 0 }, { "size", 90 }, { "density", 40 }, { "uneven", 0.1f }, { "attack", 1 }, { "decay", 1800 }, { "sustain", 0 }, { "loose", 3 }, { "release", 250 } } },
        { "Glass Keys", "Keys", { { "place", 0.7f }, { "travel", 0 }, { "scatter", 0.03f }, { "size", 80 }, { "density", 50 }, { "attack", 2 }, { "decay", 2200 }, { "sustain", 0.05f }, { "release", 300 }, { "loose", 2 } } },
        { "Paper Keys", "Keys", { { "source", breath }, { "place", 0.3f }, { "travel", 0 }, { "size", 35 }, { "density", 70 }, { "attack", 2 }, { "decay", 700 }, { "sustain", 0.1f }, { "release", 150 } } },
        { "Music Box of Bells", "Keys", { { "source", bells }, { "place", 0 }, { "travel", 100 }, { "scatter", 0 }, { "size", 120 }, { "density", 30 }, { "uneven", 0 }, { "attack", 1 }, { "decay", 1500 }, { "sustain", 0 }, { "pitch", 12 }, { "loose", 0 } } },
        { "Broken Piano", "Keys", { { "source", plucks }, { "place", 0.25f }, { "travel", 50 }, { "scatter", 0.15f }, { "size", 60 }, { "density", 20 }, { "uneven", 1 }, { "loose", 22 }, { "attack", 1 }, { "decay", 1600 }, { "sustain", 0 } } },
        { "Muted Machine Keys", "Keys", { { "source", machine }, { "place", 0.02f }, { "travel", 0 }, { "scatter", 0 }, { "size", 45 }, { "density", 45 }, { "attack", 1 }, { "decay", 500 }, { "sustain", 0 }, { "cutoff", 3000 } } },
        { "Harpsichord Dust", "Keys", { { "source", plucks }, { "place", 0.92f }, { "travel", 0 }, { "scatter", 0.02f }, { "size", 30 }, { "density", 70 }, { "uneven", 0.2f }, { "attack", 1 }, { "decay", 900 }, { "sustain", 0.03f }, { "lowCut", 250 } } },
        { "Reversed Keys", "Keys", { { "source", plucks }, { "reverse", 1 }, { "place", 0.6f }, { "travel", -100 }, { "size", 180 }, { "density", 22 }, { "attack", 300 }, { "decay", 1200 }, { "sustain", 0.4f }, { "release", 200 } } },
        { "Bottle Organ", "Keys", { { "source", breath }, { "travel", 0 }, { "scatter", 0.2f }, { "size", 150 }, { "density", 30 }, { "attack", 25 }, { "release", 120 }, { "interval", octaves }, { "others", 0.25f }, { "volume", 2 } } },
        { "Grain Organ", "Keys", { { "place", 0.3f }, { "travel", 0 }, { "scatter", 0.01f }, { "size", 60 }, { "density", 80 }, { "uneven", 0 }, { "attack", 4 }, { "release", 60 }, { "interval", fifths }, { "others", 0.4f }, { "touch", 0 } } },
        // Basses
        { "Grain Bass", "Basses", { { "source", saws }, { "place", 0.5f }, { "travel", 0 }, { "scatter", 0.02f }, { "size", 70 }, { "density", 45 }, { "uneven", 0.1f }, { "cutoff", 900 }, { "filterBy", 30 }, { "attack", 2 }, { "decay", 700 }, { "sustain", 0.6f }, { "release", 90 }, { "spread", 0.1f }, { "loose", 2 } } },
        { "Machine Bass", "Basses", { { "source", machine }, { "travel", 100 }, { "scatter", 0 }, { "size", 100 }, { "density", 32 }, { "uneven", 0 }, { "attack", 2 }, { "release", 120 }, { "cutoff", 1500 }, { "spread", 0 } } },
        { "Growling Grains", "Basses", { { "source", brass }, { "place", 0.5f }, { "travel", 0 }, { "scatter", 0.05f }, { "size", 18 }, { "density", 110 }, { "uneven", 0.3f }, { "attack", 5 }, { "release", 100 }, { "wheelTo", 1 }, { "spread", 0.2f } } },
        { "Talking Bass", "Basses", { { "source", choir }, { "place", 0 }, { "travel", 60 }, { "scatter", 0.01f }, { "size", 50 }, { "density", 60 }, { "attack", 3 }, { "release", 110 }, { "spread", 0.1f } } },
        { "Deep Sea Floor", "Basses", { { "source", metal }, { "pitch", -12 }, { "travel", 5 }, { "size", 300 }, { "density", 14 }, { "cutoff", 500 }, { "attack", 80 }, { "release", 700 }, { "spread", 0.3f } } },
        { "Plucked Grain Bass", "Basses", { { "source", plucks }, { "place", 0.42f }, { "travel", 100 }, { "scatter", 0 }, { "size", 80 }, { "density", 40 }, { "uneven", 0 }, { "attack", 1 }, { "decay", 900 }, { "sustain", 0 }, { "release", 90 }, { "spread", 0 } } },
        // Leads
        { "Flute of Grains", "Leads", { { "source", flute }, { "place", 0.3f }, { "travel", 100 }, { "scatter", 0.02f }, { "size", 80 }, { "density", 45 }, { "attack", 30 }, { "release", 120 }, { "spread", 0.3f } } },
        { "Shredded Voice", "Leads", { { "source", talk }, { "travel", 100 }, { "scatter", 0 }, { "size", 45 }, { "density", 40 }, { "uneven", 0.3f }, { "attack", 5 }, { "release", 150 }, { "pitch", 12 } } },
        { "Buzzing Swarm", "Leads", { { "source", saws }, { "place", 0.9f }, { "travel", 0 }, { "scatter", 0.1f }, { "size", 9 }, { "density", 140 }, { "uneven", 0.8f }, { "loose", 30 }, { "attack", 8 }, { "release", 200 } } },
        { "Bright Trumpet Dust", "Leads", { { "source", brass }, { "place", 0.45f }, { "travel", 0 }, { "scatter", 0.05f }, { "size", 90 }, { "density", 40 }, { "attack", 20 }, { "release", 160 }, { "lfoPitch", 0.12f }, { "lfoRate", 5.2f } } },
        { "Stepping Stones", "Leads", { { "source", choir }, { "travel", 0 }, { "scatter", 0 }, { "size", 60 }, { "density", 50 }, { "lfoShape", chance }, { "lfoRate", 6 }, { "lfoPlace", 0.9f }, { "attack", 5 }, { "release", 200 } } },
        { "Theremin in Pieces", "Leads", { { "source", flute }, { "travel", 0 }, { "size", 200 }, { "density", 25 }, { "attack", 120 }, { "release", 250 }, { "lfoPitch", 0.35f }, { "lfoRate", 5.6f }, { "pitch", 12 }, { "bendRange", 12 } } },
        // Voices
        { "Nobody's Language", "Voices", { { "source", talk }, { "travel", 100 }, { "scatter", 0 }, { "size", 80 }, { "density", 30 }, { "uneven", 0.1f }, { "pitch", 12 }, { "attack", 5 }, { "release", 200 }, { "spread", 0.2f } } },
        { "Slowed Speech", "Voices", { { "source", talk }, { "travel", 30 }, { "scatter", 0.01f }, { "size", 110 }, { "density", 28 }, { "pitch", 12 }, { "attack", 60 }, { "release", 500 } } },
        { "Crowd in a Hall", "Voices", { { "source", talk }, { "travel", 100 }, { "scatter", 1 }, { "size", 350 }, { "density", 14 }, { "interval", anywhere }, { "others", 0.25f }, { "pitch", 7 }, { "attack", 600 }, { "release", 2000 }, { "spread", 1 } } },
        { "Stuck on a Vowel", "Voices", { { "source", choir }, { "place", 0.5f }, { "travel", 0 }, { "scatter", 0 }, { "size", 60 }, { "density", 45 }, { "uneven", 0 }, { "attack", 15 }, { "release", 150 } } },
        { "Oo to Ee", "Voices", { { "source", choir }, { "place", 0 }, { "travel", 90 }, { "scatter", 0.01f }, { "size", 90 }, { "density", 35 }, { "attack", 30 }, { "release", 300 } } },
        { "Monks at Dawn", "Voices", { { "source", choir }, { "place", 0.2f }, { "travel", 4 }, { "pitch", -12 }, { "size", 300 }, { "density", 14 }, { "attack", 500 }, { "release", 1500 }, { "interval", fifths }, { "others", 0.3f } } },
        { "Whispered Notes", "Voices", { { "source", breath }, { "travel", 30 }, { "size", 70 }, { "density", 30 }, { "uneven", 1 }, { "scatter", 0.6f }, { "attack", 40 }, { "release", 400 }, { "volume", 2 } } },
        { "Backwards Talk", "Voices", { { "source", talk }, { "travel", -100 }, { "reverse", 1 }, { "scatter", 0 }, { "size", 90 }, { "density", 28 }, { "pitch", 12 }, { "attack", 10 }, { "release", 300 } } },
        // Keys that choose the place
        { "Keys Are Places: Glass", "Keys choose the place", { { "keys", thePlace }, { "travel", 0 }, { "scatter", 0.01f }, { "size", 150 }, { "attack", 10 }, { "release", 300 } } },
        { "Keys Are Places: Talk", "Keys choose the place", { { "source", talk }, { "keys", thePlace }, { "travel", 100 }, { "scatter", 0 }, { "size", 80 }, { "density", 30 }, { "attack", 3 }, { "release", 80 }, { "uneven", 0 }, { "pitch", 12 } } },
        { "Keys Are Places: Machines", "Keys choose the place", { { "source", machine }, { "keys", thePlace }, { "travel", 100 }, { "scatter", 0 }, { "size", 60 }, { "density", 40 }, { "uneven", 0 }, { "attack", 2 }, { "release", 100 } } },
        { "Higher Is Brighter", "Keys choose the place", { { "source", saws }, { "keys", both }, { "place", 0.5f }, { "travel", 0 }, { "scatter", 0.02f }, { "size", 100 }, { "density", 35 }, { "attack", 5 }, { "release", 250 } } },
        // Rhythm
        { "Engine Idling", "Rhythm", { { "source", machine }, { "travel", 100 }, { "size", 110 }, { "density", 16 }, { "uneven", 0 }, { "scatter", 0 }, { "shape", 0.1f }, { "attack", 5 }, { "release", 150 } } },
        { "Eight to the Second", "Rhythm", { { "source", plucks }, { "place", 0.6f }, { "travel", 0 }, { "scatter", 0 }, { "size", 110 }, { "density", 8 }, { "uneven", 0 }, { "shape", 0 }, { "others", 0.35f }, { "attack", 1 }, { "release", 100 } } },
        { "Stuttering Choir", "Rhythm", { { "source", choir }, { "travel", 20 }, { "scatter", 0.2f }, { "size", 90 }, { "density", 7 }, { "uneven", 0 }, { "shape", 0.9f }, { "attack", 2 }, { "release", 120 } } },
        { "Typewriter", "Rhythm", { { "source", machine }, { "size", 22 }, { "density", 13 }, { "uneven", 0.7f }, { "shape", 0 }, { "scatter", 1 }, { "pitch", 12 }, { "travel", 0 } } },
        { "Square Gate Glass", "Rhythm", { { "lfoShape", square }, { "lfoRate", 4 }, { "lfoSize", 0.8f }, { "size", 70 }, { "density", 20 }, { "travel", 10 }, { "attack", 5 }, { "release", 200 }, { "place", 0.75f } } },
        { "Tremolo of Grains", "Rhythm", { { "source", saws }, { "density", 6 }, { "size", 150 }, { "uneven", 0 }, { "scatter", 0 }, { "travel", 0 }, { "place", 0.6f }, { "spread", 1 }, { "attack", 5 }, { "release", 250 } } },
        // Drones
        { "Endless Metal", "Drones", { { "source", metal }, { "travel", 3 }, { "size", 1300 }, { "density", 6 }, { "scatter", 0.7f }, { "interval", octaves }, { "others", 0.5f }, { "attack", 4000 }, { "release", 8000 } } },
        { "Under the Bridge", "Drones", { { "source", machine }, { "pitch", -12 }, { "size", 900 }, { "density", 8 }, { "scatter", 1 }, { "travel", 0 }, { "cutoff", 1200 }, { "attack", 3000 }, { "release", 5000 } } },
        { "Organ at the Bottom", "Drones", { { "source", saws }, { "pitch", -12 }, { "size", 1000 }, { "density", 8 }, { "interval", fifths }, { "others", 0.5f }, { "scatter", 0.6f }, { "travel", 0 }, { "cutoff", 1800 }, { "attack", 2500 }, { "release", 5000 } } },
        { "Weather Station", "Drones", { { "source", radio }, { "size", 800 }, { "density", 7 }, { "scatter", 0.5f }, { "travel", 15 }, { "lowCut", 200 }, { "attack", 2500 }, { "release", 4000 } } },
        { "Slow Tide", "Drones", { { "source", surf }, { "travel", 60 }, { "scatter", 0.3f }, { "size", 500 }, { "density", 14 }, { "attack", 1500 }, { "release", 4000 }, { "keys", thePlace }, { "volume", 2 } } },
        { "Everything Backwards", "Drones", { { "source", bells }, { "reverse", 1 }, { "travel", -40 }, { "size", 1200 }, { "density", 7 }, { "scatter", 0.2f }, { "attack", 2000 }, { "release", 5000 } } },
        { "The Whole Tone", "Drones", { { "source", flute }, { "interval", whole }, { "others", 0.8f }, { "size", 900 }, { "density", 8 }, { "scatter", 0.8f }, { "attack", 2500 }, { "release", 5000 } } },
        // Effects
        { "Heavy Rain", "Effects", { { "source", rain }, { "size", 400 }, { "density", 25 }, { "scatter", 1 }, { "spread", 1 }, { "attack", 900 }, { "release", 2000 }, { "keys", thePlace }, { "volume", 4 } } },
        { "Tuning In", "Effects", { { "source", radio }, { "travel", 100 }, { "scatter", 0 }, { "size", 100 }, { "density", 30 }, { "attack", 5 }, { "release", 300 } } },
        { "Shattering", "Effects", { { "source", bells }, { "interval", anywhere }, { "others", 1 }, { "size", 60 }, { "density", 60 }, { "uneven", 1 }, { "shape", 0 }, { "scatter", 1 }, { "pitch", 12 }, { "decay", 1500 }, { "sustain", 0 }, { "attack", 1 }, { "spread", 1 } } },
        { "Insects", "Effects", { { "source", rain }, { "size", 8 }, { "density", 90 }, { "uneven", 0.2f }, { "scatter", 0.3f }, { "lfoShape", triangle }, { "lfoRate", 7 }, { "lfoSize", 0.8f }, { "pitch", 7 }, { "volume", 6 } } },
        { "Underwater Drops", "Effects", { { "source", drops }, { "pitch", -12 }, { "size", 500 }, { "density", 9 }, { "scatter", 1 }, { "cutoff", 1500 }, { "resonance", 0.4f }, { "spread", 1 }, { "release", 2000 }, { "volume", 4 } } },
        { "Time Runs Out", "Effects", { { "source", machine }, { "travel", -200 }, { "size", 60 }, { "density", 50 }, { "lfoShape", triangle }, { "lfoRate", 0.15f }, { "lfoPitch", 9 }, { "scatter", 0.02f } } },
        { "Crackle Fire", "Effects", { { "source", record }, { "size", 15 }, { "density", 40 }, { "uneven", 1 }, { "shape", 0 }, { "scatter", 1 }, { "lowCut", 700 }, { "loose", 100 }, { "spread", 1 }, { "volume", 6 } } },
        { "Descent", "Effects", { { "source", metal }, { "lfoShape", triangle }, { "lfoRate", 0.1f }, { "lfoPitch", 12 }, { "size", 200 }, { "density", 30 }, { "attack", 100 }, { "release", 2000 }, { "scatter", 0.2f } } },
        { "Machines Dreaming", "Effects", { { "source", machine }, { "size", 700 }, { "density", 9 }, { "scatter", 1 }, { "reverse", 0.6f }, { "interval", fourths }, { "others", 0.6f }, { "attack", 1500 }, { "release", 3500 }, { "spread", 1 } } },
        { "Flock of Whistles", "Effects", { { "source", radio }, { "interval", anywhere }, { "others", 0.5f }, { "size", 130 }, { "density", 18 }, { "scatter", 1 }, { "pitch", 12 }, { "lowCut", 500 }, { "spread", 1 }, { "attack", 200 }, { "release", 900 } } },
        { "Memory of a Song", "Pads", { { "source", record }, { "travel", 8 }, { "scatter", 0.6f }, { "interval", major }, { "others", 0.3f }, { "size", 600 }, { "density", 11 }, { "attack", 1300 }, { "release", 3200 }, { "lowCut", 120 } } },
        { "Brass Under Glass", "Pads", { { "source", brass }, { "place", 0.5f }, { "travel", 0 }, { "scatter", 0.15f }, { "size", 260 }, { "density", 22 }, { "cutoff", 3500 }, { "filterBy", 24 }, { "attack", 700 }, { "release", 1400 }, { "interval", fifths }, { "others", 0.2f } } },
        { "Kettle and Steam", "Effects", { { "source", breath }, { "pitch", 24 }, { "size", 200 }, { "density", 20 }, { "scatter", 0.6f }, { "lfoRate", 0.2f }, { "lfoPitch", 1 }, { "attack", 1200 }, { "release", 800 }, { "volume", 3 } } },
        { "Bright Wire", "Leads", { { "source", metal }, { "travel", 0 }, { "scatter", 0.02f }, { "place", 0.35f }, { "size", 25 }, { "density", 100 }, { "uneven", 0.1f }, { "pitch", 12 }, { "attack", 4 }, { "release", 220 }, { "cutoff", 7000 } } },
        { "Shellac Keys", "Keys", { { "source", record }, { "place", 0.5f }, { "travel", 100 }, { "scatter", 0.02f }, { "size", 120 }, { "density", 30 }, { "attack", 2 }, { "decay", 1400 }, { "sustain", 0.15f }, { "release", 300 }, { "lfoPitch", 0.12f }, { "lfoRate", 1.1f } } },
        { "Water Marimba", "Keys", { { "source", drops }, { "place", 0.3f }, { "travel", 100 }, { "scatter", 0.5f }, { "size", 200 }, { "density", 26 }, { "shape", 0.05f }, { "attack", 1 }, { "decay", 800 }, { "sustain", 0 }, { "volume", 3 } } },
        { "Wheel Through Vowels", "Voices", { { "source", choir }, { "place", 0 }, { "travel", 0 }, { "scatter", 0.01f }, { "size", 70 }, { "density", 45 }, { "attack", 20 }, { "release", 250 }, { "wheelTo", 0 } } },
    };
    return sounds;
}

} // namespace ek
