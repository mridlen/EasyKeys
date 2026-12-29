#include "ChipParts.h"
#include "Later.h"

namespace ek
{
namespace
{
using namespace chip;
constexpr int numOps = 4, tableBits = 10, tableSize = 1 << tableBits;

/** The eight waves its operators have: a sine and what is left of one when parts are taken away or folded, a square and a curved saw. */
using Tables = std::array<std::array<float, tableSize>, 8>;
const Tables& tables()
{
    static const auto all = []
    {
        Tables t {};
        for (int i = 0; i < tableSize; ++i)
        {
            const auto at = ((float) i + 0.5f) / (float) tableSize, s = std::sin (juce::MathConstants<float>::twoPi * at), twice = std::sin (2.0f * juce::MathConstants<float>::twoPi * at);
            const auto first = at < 0.5f;
            const auto k = (size_t) i;
            t[0][k] = s;
            t[1][k] = first ? s : 0.0f;
            t[2][k] = std::abs (s);
            t[3][k] = std::fmod (at, 0.5f) < 0.25f ? std::abs (s) : 0.0f;
            t[4][k] = first ? twice : 0.0f;
            t[5][k] = first ? std::abs (twice) : 0.0f;
            t[6][k] = first ? 1.0f : -1.0f;
            t[7][k] = first ? std::exp2 (-16.0f * at) : -std::exp2 (-16.0f * (1.0f - at)); // even in decibels
        }
        return t;
    }();
    return all;
}

/** For each operator, which of those before it bend it, one bit each; and which are heard. */
struct Arrangement { const char* name; int bentBy[numOps]; int heard; };
constexpr Arrangement arrangements[] { { "1 > 2", { 0, 1, 0, 0 }, 2 }, { "1 + 2", { 0, 0, 0, 0 }, 3 }, { "1 > 2 > 3 > 4", { 0, 1, 2, 4 }, 8 }, { "1 + (2 > 3 > 4)", { 0, 0, 2, 4 }, 9 },
                                       { "(1 > 2) + (3 > 4)", { 0, 1, 0, 4 }, 10 }, { "1 + (2 > 3) + 4", { 0, 0, 2, 0 }, 13 } };
constexpr float ratios[] { 0.5f, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 12, 15 }; // it has no 11, 13 or 14

/** The FM of the sound cards that games had around 1990: two or four operators, with waves other than sines, and envelopes that go
    down evenly in decibels. */
class SoundCard final : public ChipModule
{
public:
    SoundCard() : ChipModule ({ "soundcard", "Sound Card", "FM of two or four operators with odd waves: computer games around 1990", 0xff9aa7f0, true, "Card" }, 8, {})
    {
        tables(); // made here, not while it plays
        juce::StringArray names, waves { "Sine", "Half sine", "Folded sine", "Quarter sine", "Sine, then rest", "Folded, then rest", "Square", "Curved saw" }, times;
        for (const auto& a : arrangements) names.add (a.name);
        for (const auto r : ratios) times.add (r < 1.0f ? juce::String ("x 1/2") : "x " + juce::String ((int) r));
        arrangement = &add (Param::choice ("arrangement", "Arrangement", names, 0));
        feedback = &add (Param::linear ("feedback", "Operator 1 into itself", 0.0f, 7.0f, 2.0f, "", 0));
        for (int i = 0; i < numOps; ++i)
        {
            const auto n = juce::String (i + 1), name = "Operator " + n + " ";
            auto& o = p[i];
            o.wave = &add (Param::choice ("wave" + n, name + "wave", waves, 0));
            o.ratio = &add (Param::choice ("ratio" + n, name + "ratio", times, 1));
            o.level = &add (Param::percent ("level" + n, name + "level", i % 2 == 0 ? 0.6f : 0.9f));
            o.attack = &add (Param::logarithmic ("attack" + n, name + "attack", 1.0f, 3000.0f, 1.0f, "ms"));
            o.decay = &add (Param::logarithmic ("decay" + n, name + "decay", 5.0f, 20000.0f, 900.0f, "ms"));
            o.sustain = &add (Param::percent ("sustain" + n, name + "sustain", 0.6f));
            o.release = &add (Param::logarithmic ("release" + n, name + "release", 5.0f, 10000.0f, 150.0f, "ms"));
            o.fades = &add (Param::toggle ("fades" + n, name + "fades while it is held", false));
        }
        tremolo = &add (Param::percent ("tremolo", "Tremolo", 0.0f));
        keyScale = &add (Param::percent ("keyScale", "High keys are shorter", 0.3f));
        touchBright = &add (Param::percent ("touchBright", "Touch to brightness", 0.3f));
        twice = &add (Param::linear ("twice", "Two chips, out of tune", 0.0f, 30.0f, 0.0f, "ct", 1));
        coarse = &add (Param::toggle ("coarse", "Coarse, as it was", true));
        addPlaying (6.1f);
    }

    std::vector<Page> panel() override
    {
        Section ops { "Operators", 3.1f, {} };
        ops.ruled = true;
        ops.columns = { 28, 128, 70, 60, 60, 60, 60, 60, 80 };
        for (int i = 0; i < numOps; ++i)
        {
            const auto n = juce::String (i + 1);
            Cell number;
            number.text = n;
            ops.grid.push_back ({ number, one ({ "wave" + n, "" }), one ({ "ratio" + n, "" }), one ({ "level" + n, "Level" }), one ({ "attack" + n, "Attack" }), one ({ "decay" + n, "Decay" }),
                                  one ({ "sustain" + n, "Sustain" }), one ({ "release" + n, "Release" }), one ({ "fades" + n, "Fades" }) });
        }
        Section chip { "Chip", 1.0f, { { { "arrangement", "" } }, { { "feedback", "1 to itself" }, { "keyScale", "Keys" } }, { { "tremolo", "Tremolo" }, { "touchBright", "Touch" } }, { { "twice", "Two chips" }, { "coarse", "Coarse" } } } };
        return { { "FM", { { ops, chip } } }, ornamentPage(), playingPage() };
    }

private:
    struct Op { float phase = 0.0f, dB = -96.0f, out = 0.0f; bool rising = false, settled = false; };
    struct Voice { std::array<Op, numOps> ops, other; float before = 0.0f, beforeOther = 0.0f; };

    void quieten (int n) override { voices[(size_t) n] = {}; }
    void strike (int n, bool afresh) override
    {
        if (! afresh) return;
        for (auto& o : voices[(size_t) n].ops) { o.rising = true; o.settled = false; }
    }

    void newBlock() override
    {
        now.with = &arrangements[(size_t) arrangement->choiceIndex()];
        now.count = arrangement->choiceIndex() < 2 ? 2 : 4;
        const auto fb = std::round (feedback->natural());
        now.feedback = fb < 0.5f ? 0.0f : 0.5f * std::exp2 (fb - 7.0f);
        for (size_t i = 0; i < numOps; ++i)
        {
            auto& o = now.ops[i];
            o.table = tables()[(size_t) p[i].wave->choiceIndex()].data();
            o.ratio = ratios[p[i].ratio->choiceIndex()];
            const auto level = p[i].level->get();
            o.level = level <= 0.0f ? 0.0f : juce::Decibels::decibelsToGain (-47.25f * (1.0f - level)); // 64 steps of three quarters of a decibel
            o.attack = 1.0f - std::exp (-1.0f / (juce::jmax (0.3f, p[i].attack->natural()) * 0.001f * rate / 4.0f));
            o.decay = 48.0f / (p[i].decay->natural() * 0.001f * rate);
            const auto s = p[i].sustain->get();
            o.sustain = s <= 0.0f ? -96.0f : -45.0f * (1.0f - s);
            o.release = 48.0f / (p[i].release->natural() * 0.001f * rate);
            o.fades = p[i].fades->isOn();
        }
        now.tremolo = 6.0f * tremolo->get();
        now.keyScale = keyScale->get();
        now.touch = touchBright->get();
        now.twice = twice->natural();
        now.coarse = coarse->isOn();
        int heard = 0;
        for (int i = 0; i < numOps; ++i) heard += (now.with->heard >> i) & 1;
        now.heard = 1.0f / std::sqrt ((float) heard);
    }

    float wave (const float* table, float phase) const noexcept
    {
        const auto at = (phase - std::floor (phase)) * (float) tableSize;
        const auto i = (int) at;
        const auto a = table[i & (tableSize - 1)];
        return now.coarse ? a : a + (at - (float) i) * (table[(i + 1) & (tableSize - 1)] - a);
    }

    Sides render (int n, float pitch, bool& finished) override
    {
        auto& v = voices[(size_t) n];
        const auto& key = keyOf (n);
        const auto faster = now.keyScale > 0.0f ? std::exp2 (now.keyScale * (key.goal - 60.0f) / 12.0f) : 1.0f;
        const auto dip = now.tremolo > 0.0f ? juce::Decibels::decibelsToGain (-now.tremolo * std::abs (2.0f * std::fmod (key.since * 3.7f, 1.0f) - 1.0f)) : 1.0f;
        const auto hz = hzOf (pitch);
        const auto isTwice = now.twice > 0.05f;
        const auto shift = isTwice ? std::exp2 (now.twice / 2400.0f) : 1.0f;

        finished = true;
        std::array<float, numOps> loud {};
        for (int i = 0; i < now.count; ++i)
        {
            const auto k = (size_t) i;
            auto& o = v.ops[k];
            const auto& q = now.ops[k];
            if (! key.gate) { o.rising = false; o.dB -= q.release * faster; }
            else if (o.rising) { o.dB -= (o.dB - 0.3f) * q.attack; if (o.dB >= 0.0f) { o.dB = 0.0f; o.rising = false; } } // quick at first, as its counter is
            else if (! o.settled) { o.dB -= q.decay * faster; if (o.dB <= q.sustain) { o.dB = q.sustain; o.settled = true; } }
            else if (q.fades) o.dB -= q.release * faster;
            o.dB = juce::jmax (-96.0f, o.dB);
            const auto isHeard = (now.with->heard & (1 << i)) != 0;
            const auto steps = now.coarse ? 0.1875f * std::round (o.dB / 0.1875f) : o.dB;
            loud[k] = o.dB <= -95.9f ? 0.0f : std::exp2 (steps * 0.16609640f) * q.level * (isHeard ? dip : 1.0f - now.touch * (1.0f - key.velocity));
            if (isHeard && q.level > 0.0f && o.dB > -80.0f) finished = false;
        }
        const auto play = [&] (std::array<Op, numOps>& ops, float& before, float f)
        {
            std::array<float, numOps> out {};
            auto sum = 0.0f;
            for (int i = 0; i < now.count; ++i)
            {
                const auto k = (size_t) i;
                auto& o = ops[k];
                o.phase += juce::jlimit (1.0e-7f, 0.45f, f * now.ops[k].ratio / rate);
                o.phase -= std::floor (o.phase);
                auto bent = i == 0 ? now.feedback * (o.out + before) : 0.0f;
                for (int from = 0; from < i; ++from) if ((now.with->bentBy[i] & (1 << from)) != 0) bent += 2.0f * out[(size_t) from];
                if (i == 0) before = o.out;
                out[k] = o.out = loud[k] > 0.0f ? wave (now.ops[k].table, o.phase + bent) * loud[k] : 0.0f;
                if ((now.with->heard & (1 << i)) != 0) sum += o.out;
            }
            return sum;
        };
        const auto a = play (v.ops, v.before, hz / shift);
        const auto b = isTwice ? play (v.other, v.beforeOther, hz * shift) : a;
        const auto size = 0.3f * now.heard;
        return isTwice ? Sides { size * (0.8f * a + 0.25f * b), size * (0.25f * a + 0.8f * b) } : Sides { size * a, size * a };
    }

    struct { Param *wave, *ratio, *level, *attack, *decay, *sustain, *release, *fades; } p[numOps];
    Param *arrangement, *feedback, *tremolo, *keyScale, *touchBright, *twice, *coarse;
    std::array<Voice, mostVoices> voices;
    struct Set { const float* table; float ratio, level, attack, decay, sustain, release; bool fades; };
    struct
    {
        const Arrangement* with;
        int count;
        float feedback, tremolo, keyScale, touch, twice, heard;
        bool coarse;
        std::array<Set, numOps> ops;
    } now {};
};
} // namespace

std::unique_ptr<Module> createSoundCard() { return std::make_unique<SoundCard>(); }

} // namespace ek
