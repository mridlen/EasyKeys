#include "ChipParts.h"
#include "Later.h"

namespace ek
{
namespace
{
using namespace chip;

/** What these chips play: a pattern of ones and zeros, out of registers that feed back into themselves. */
struct Tone
{
    const char* name;
    std::vector<juce::int8> bits;
    int perTurn; // how many of them are a turn of the note that is heard
    float middle = 0.0f;
};
const std::vector<Tone>& tones()
{
    static const auto all = []
    {
        const auto run = [] (int size, int other, int count)
        {
            std::vector<juce::int8> v;
            Register r;
            for (int i = 0; i < count; ++i) v.push_back ((juce::int8) r.next (other, size));
            return v;
        };
        const auto four = run (4, 1, 15), five = run (5, 2, 31), many = run (15, 1, 32767);
        std::vector<juce::int8> rumble, gravel, slow, rattle, flat;
        for (int i = 0; i < 31; ++i) rumble.push_back (i < 18 ? 1 : -1);
        for (int i = 0, k = 0; i < 465; ++i) { if (five[(size_t) (i % 31)] > 0) ++k; gravel.push_back (four[(size_t) (k % 15)]); } // moves on only where the other says
        for (int i = 0; i < 465; ++i) slow.push_back (four[(size_t) ((i / 31 * 2 + (i % 31 < 18 ? 0 : 1)) % 15)]);
        for (int i = 0, on = 1; i < 62; ++i) { if (five[(size_t) (i % 31)] > 0) on = -on; rattle.push_back ((juce::int8) on); }
        for (int i = 0; i < 93; ++i) flat.push_back (five[(size_t) (i / 3)]);
        std::vector<juce::int8> crackle;
        for (int i = 0, now = 1; i < 31 * 1057; ++i) { if (five[(size_t) (i % 31)] > 0 && i % 3 == 0) now = many[(size_t) (i % 32767)]; crackle.push_back ((juce::int8) now); }
        std::vector<Tone> v {
            { "Pure", { 1, -1 }, 2 }, { "Buzz", four, 15 }, { "Engine", five, 31 }, { "Hollow", rumble, 31 }, { "Gravel", gravel, 31 },
            { "Slow buzz", slow, 62 }, { "Rattle", rattle, 31 }, { "Low engine", flat, 31 }, { "Crackle", crackle, 8 }, { "Noise", many, 6 } };
        for (auto& t : v) t.middle = (float) std::accumulate (t.bits.begin(), t.bits.end(), 0) / (float) t.bits.size();
        return v;
    }();
    return all;
}

/** Two of the oldest: the console of 1977, whose two voices have 32 pitches each and few of them in tune, and the sound chip of the
    computers that followed it, with four voices and more pitches. */
class EarlyConsole final : public ChipModule
{
public:
    EarlyConsole() : ChipModule ({ "early", "Early Console", "Rough tones made of ones and zeros, in tune or as they were", 0xffc98b4b, true, "Early" }, 8, "One chip")
    {
        tones(); // made here, not while it plays
        juce::StringArray names;
        for (const auto& t : tones()) names.add (t.name);
        model = &add (Param::choice ("model", "Chip", { "Console, two voices", "Computer, four voices" }, 0));
        for (int i = 0; i < 2; ++i)
        {
            const auto n = juce::String (i + 1), name = "Voice " + n + " ";
            kind[i] = &add (Param::choice ("tone" + n, name + "tone", names, i == 0 ? 1 : 0));
            tune[i] = &add (Param::linear ("tune" + n, name + "tune", -36.0f, 36.0f, 0.0f, "st"));
            fine[i] = &add (Param::linear ("fine" + n, name + "fine tune", -50.0f, 50.0f, 0.0f, "ct"));
            level[i] = &add (Param::percent ("level" + n, name + "level", i == 0 ? 0.8f : 0.0f));
        }
        pitches = &add (Param::percent ("ownPitches", "The chip's own pitches", 0.0f));
        cut = &add (Param::toggle ("cut", "Voice 2 cuts into voice 1", false));
        juce::StringArray starts { "Itself" }; starts.addArray (names);
        startTone = &add (Param::choice ("startTone", "Voice 1 starts as", starts, 0));
        startTime = &add (Param::logarithmic ("startTime", "For the first", 8.0f, 400.0f, 33.0f, "ms"));
        adsr[0] = &add (Param::logarithmic ("attack", "Attack", 1.0f, 3000.0f, 1.0f, "ms"));
        adsr[1] = &add (Param::logarithmic ("decay", "Decay", 5.0f, 8000.0f, 500.0f, "ms"));
        adsr[2] = &add (Param::percent ("sustain", "Sustain", 0.6f));
        adsr[3] = &add (Param::logarithmic ("release", "Release", 5.0f, 5000.0f, 50.0f, "ms"));
        stepped = &add (Param::toggle ("stepped", "Volume in sixteen steps", true));
        television = &add (Param::percent ("television", "Through a television", 0.0f));
        addPlaying (6.0f);
    }

    std::vector<Page> panel() override
    {
        Section voicesOf { "Voices", 470.0f, {} }, envelope { "Their volume", 320.0f, {} };
        voicesOf.ruled = true;
        voicesOf.columns = { 28, 110, 64, 64, 64, 110, 64 };
        envelope.columns = { 76, 76, 76, 76 };
        voicesOf.grid = { { text ("1"), one ({ "tone1", "" }), one ({ "tune1", "Tune" }), one ({ "fine1", "Fine" }), one ({ "level1", "Level" }), one ({ "startTone", "Starts as" }), one ({ "startTime", "At first" }) },
                          { text ("2"), one ({ "tone2", "" }), one ({ "tune2", "Tune" }), one ({ "fine2", "Fine" }), one ({ "level2", "Level" }), one ({ "cut", "Cuts into 1" }) } };
        envelope.grid = { { one ({ "attack", "Attack" }), one ({ "decay", "Decay" }), one ({ "sustain", "Sustain" }), one ({ "release", "Release" }) } };
        envelope.corner = { "stepped", "16 steps" };
        Graph g;
        g.type = Graph::Type::picture;
        g.watched = { "tone1" };
        g.picture = [this] (juce::Graphics& to, juce::Rectangle<float> r)
        {
            const auto& t = tones()[(size_t) kind[0]->choiceIndex()];
            const auto count = juce::jmin (62, juce::jmax (30, (int) t.bits.size()));
            const auto w = r.getWidth() / (float) count;
            for (int i = 0; i < count; ++i)
            {
                const auto on = t.bits[(size_t) i % t.bits.size()] > 0;
                to.setColour (juce::Colour (info.accent).withAlpha (on ? 0.9f : 0.25f));
                to.fillRect (r.getX() + w * (float) i, on ? r.getY() : r.getBottom() - 4.0f, w, on ? r.getHeight() : 4.0f);
            }
        };
        return { { "Chip", {
                     { voicesOf, envelope },
                     { { "Voice 1, one by one", 1.0f, { { { "model", "" }, { "ownPitches", "Its own pitches" }, { "television", "Television" } } }, g } } } },
                 ornamentPage(), playingPage() };
    }

private:
    struct Voice
    {
        std::array<double, 2> at {};
        std::array<float, 2> volume {};
        Contour contour;
        float latched = 1.0f, low = 0.0f, high = 0.0f;
    };

    int channels() const noexcept override { return now.isComputer ? 4 : 2; }
    void quieten (int n) override { voices[(size_t) n] = {}; }
    void strike (int n, bool afresh) override { if (afresh) voices[(size_t) n].contour.rising = true; }

    void newBlock() override
    {
        now.isComputer = model->choiceIndex() == 1;
        for (int i = 0; i < 2; ++i)
        {
            now.tones[i] = &tones()[(size_t) kind[i]->choiceIndex()];
            now.tune[i] = std::round (tune[i]->natural()) + 0.01f * fine[i]->natural();
            now.level[i] = level[i]->get();
        }
        now.start = startTone->choiceIndex() == 0 ? nullptr : &tones()[(size_t) startTone->choiceIndex() - 1];
        now.startTime = startTime->natural() * 0.001f;
        now.own = pitches->get();
        now.cut = cut->isOn();
        now.stepped = stepped->isOn();
        now.television = television->get();
        now.low = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 3400.0f / rate);
        now.high = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 240.0f / rate);
        for (auto& v : voices) setContour (v.contour, adsr);
    }

    /** How many ones and zeros go by in a second: true to the note, or as near to it as the chip divides its clock. */
    float speedOf (float note, const Tone& t) const noexcept
    {
        const auto wanted = hzOf (note) * (float) t.perTurn;
        if (now.own <= 0.0f) return wanted;
        auto clock = now.isComputer ? 63920.0f : 31400.0f;
        const auto most = now.isComputer ? 256.0f : 32.0f;
        if (! now.isComputer && wanted < clock / most) clock /= 3.0f; // the console can go three times slower
        const auto nearest = clock / juce::jlimit (1.0f, most, std::round (clock / wanted));
        return now.own >= 1.0f ? nearest : wanted * std::pow (nearest / wanted, now.own);
    }

    Sides render (int n, float pitch, bool& finished) override
    {
        auto& v = voices[(size_t) n];
        const auto& key = keyOf (n);
        const auto isShared = playMode() == shared;
        const auto level = v.contour.next (key.gate), volume = now.stepped ? std::round (level * 15.0f) / 15.0f : level;
        const auto ease = 1.0f / (0.0007f * rate);
        std::array<float, 2> x {}, middle {};
        for (int i = 0; i < 2; ++i)
        {
            const auto k = (size_t) i;
            const auto to = isShared && i != n % 2 ? 0.0f : volume * now.level[i];
            v.volume[k] += (to - v.volume[k]) * ease;
            if (v.volume[k] <= 1.0e-6f && ! (i == 1 && now.cut)) continue;
            const auto& t = i == 0 && now.start != nullptr && key.since < now.startTime ? *now.start : *now.tones[i];
            const auto count = (int) t.bits.size();
            if (v.at[k] >= (double) count) v.at[k] = std::fmod (v.at[k], (double) count);
            const auto was = v.at[k];
            x[k] = stretch ([&t] (int b) { return (float) t.bits[(size_t) b]; }, count, v.at[k], (double) juce::jlimit (1.0e-4f, 4.0f, speedOf (pitch + now.tune[i], t) / rate));
            middle[k] = t.middle;
            if (i == 1 && now.cut && std::floor (was) != std::floor (v.at[k])) v.latched = x[0] >= 0.0f ? 1.0f : -1.0f; // what voice 1 was then
        }
        if (now.cut) { x[0] *= v.latched; middle[0] = 0.0f; }
        auto sum = 0.75f * (v.volume[0] * (x[0] - middle[0]) + v.volume[1] * (x[1] - middle[1]));
        if (now.television > 0.0f)
        {
            v.low += (sum - v.low) * now.low;
            v.high += (v.low - v.high) * now.high;
            sum += now.television * (1.5f * (v.low - v.high) - sum);
        }
        finished = level < 1.0e-3f && v.volume[0] < 1.0e-4f && v.volume[1] < 1.0e-4f;
        sum *= 0.28f;
        return { sum, sum };
    }

    Param *model, *kind[2], *tune[2], *fine[2], *level[2], *pitches, *cut, *startTone, *startTime, *adsr[4], *stepped, *television;
    std::array<Voice, mostVoices> voices;
    struct
    {
        const Tone *tones[2], *start;
        float tune[2], level[2], startTime, own, television, low, high;
        bool isComputer, cut, stepped;
    } now {};
};
} // namespace

std::unique_ptr<Module> createEarlyConsole() { return std::make_unique<EarlyConsole>(); }

} // namespace ek
