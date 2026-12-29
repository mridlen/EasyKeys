#include "ChipParts.h"
#include "Later.h"

namespace ek
{
namespace
{
using namespace chip;

/** The sound chip of the 16-bit home computer of 1985, and nearly the same one in several 8-bit computers: three squares and noise,
    whose volume goes by decibels, and one envelope that is so quick that it can be heard itself, as a buzz. The music programs
    also switched a square on and off with a timer. */
class Computer16 final : public ChipModule
{
public:
    Computer16() : ChipModule ({ "computer16", "16-Bit Computer", "Three squares, noise and buzzing basses, as home computers had them", 0xff6fc3d8, true, "16-Bit" }, 8, "One chip")
    {
        for (int i = 0; i < 3; ++i)
        {
            const auto n = juce::String (i + 1), name = "Square " + n + " ";
            tune[i] = &add (Param::linear ("tune" + n, name + "tune", -36.0f, 36.0f, i == 2 ? -12.0f : 0.0f, "st"));
            fine[i] = &add (Param::linear ("fine" + n, name + "fine tune", -50.0f, 50.0f, i == 1 ? 6.0f : 0.0f, "ct"));
            level[i] = &add (Param::percent ("level" + n, name + "level", i == 0 ? 0.8f : 0.0f));
        }
        place = &add (Param::choice ("place", "The squares are heard", { "In the middle", "Left, middle and right", "Left, right and middle" }, 0));
        adsr[0] = &add (Param::logarithmic ("attack", "Attack", 1.0f, 3000.0f, 1.0f, "ms"));
        adsr[1] = &add (Param::logarithmic ("decay", "Decay", 5.0f, 8000.0f, 500.0f, "ms"));
        adsr[2] = &add (Param::percent ("sustain", "Sustain", 0.6f));
        adsr[3] = &add (Param::logarithmic ("release", "Release", 5.0f, 5000.0f, 80.0f, "ms"));
        stepped = &add (Param::toggle ("stepped", "Volume in sixteen steps", true));

        buzz = &add (Param::percent ("buzz", "Buzz level", 0.0f));
        buzzShape = &add (Param::choice ("buzzShape", "Buzz", { "Falling", "Rising", "Up and down" }, 0));
        buzzTune = &add (Param::linear ("buzzTune", "Buzz tune", -36.0f, 36.0f, -12.0f, "st"));
        buzzFine = &add (Param::linear ("buzzFine", "Buzz fine tune", -50.0f, 50.0f, 0.0f, "ct"));
        buzzCut = &add (Param::percent ("buzzCut", "Square 1 cuts the buzz", 0.0f));
        auto s = Param::logarithmic ("buzzTime", "Buzz plays for", 20.0f, 3000.0f, 3000.0f, "ms");
        s.toText = [f = s.toText] (float n) { return n >= 1.0f ? juce::String ("Held") : f (n); };
        buzzTime = &add (std::move (s));
        coarse = &add (Param::toggle ("coarse", "Coarse steps, as in the 8-bit computers", false));

        timer = &add (Param::percent ("timer", "Timer on square 1", 0.0f));
        timerTune = &add (Param::linear ("timerTune", "Timer tune", -36.0f, 36.0f, 0.0f, "st"));
        timerFine = &add (Param::linear ("timerFine", "Timer fine tune", -50.0f, 50.0f, 8.0f, "ct"));

        noiseLevel = &add (Param::percent ("noise", "Noise level", 0.0f));
        noisePitch = &add (Param::linear ("noisePitch", "Noise pitch", 0.0f, 31.0f, 24.0f, "", 0));
        noiseDecay = &add (Param::logarithmic ("noiseDecay", "Noise decay", 10.0f, 3000.0f, 120.0f, "ms"));
        chipTuning = &add (Param::toggle ("chipTuning", "The chip's own tuning", false));
        addPlaying (6.0f);
    }

    std::vector<Page> panel() override
    {
        Section squares { "Squares", 330.0f, {} }, envelope { "Their volume", 330.0f, {} };
        squares.ruled = true;
        squares.columns = { 28, 66, 66, 66 };
        envelope.columns = { 80, 80, 80, 80 };
        for (int i = 0; i < 3; ++i) { const auto n = juce::String (i + 1); Cell number; number.text = n; squares.grid.push_back ({ number, one ({ "tune" + n, "Tune" }), one ({ "fine" + n, "Fine" }), one ({ "level" + n, "Level" }) }); }
        envelope.grid = { { one ({ "attack", "Attack" }), one ({ "decay", "Decay" }), one ({ "sustain", "Sustain" }), one ({ "release", "Release" }) },
                          { text ("A timer switches square 1"), one ({ "timer", "How far" }), one ({ "timerTune", "Tune" }), one ({ "timerFine", "Fine" }) } };
        envelope.corner = { "stepped", "16 steps" };
        return { { "Chip", { { squares, envelope } } },
                 { "Buzz and noise", {
                     { { "Buzz: the chip's envelope, so quick that it is heard", 1.4f, { { { "buzzShape", "" }, { "coarse", "Coarse" } }, { { "buzz", "Level" }, { "buzzTune", "Tune" }, { "buzzFine", "Fine" }, { "buzzCut", "Cut by 1" }, { "buzzTime", "Plays for" } } } },
                       { "Noise", 1.0f, { {}, { { "noise", "Level" }, { "noisePitch", "Pitch" }, { "noiseDecay", "Decay" } } } } },
                     { { "The whole chip", 1.0f, { { { "place", "" }, { "chipTuning", "The chip's own tuning" } } } } } } },
                 ornamentPage(), playingPage() };
    }

private:
    static constexpr float clockHz = 125000.0f; // two million, over the sixteen of them that a turn takes at the least
    struct Voice
    {
        std::array<DuoSynthModule::Oscillator, 4> squares; // and the timer
        std::array<float, 3> volume {};
        Contour contour;
        double at = 0.0; // in the buzz
        float buzz = 0.0f, hissVolume = 0.0f, noiseLevel = 0.0f;
        Hiss hiss;
    };

    void quieten (int n) override { voices[(size_t) n] = {}; }
    void strike (int n, bool afresh) override
    {
        if (! afresh) return;
        voices[(size_t) n].contour.rising = true;
        voices[(size_t) n].noiseLevel = 1.0f;
    }

    void newBlock() override
    {
        for (int i = 0; i < 3; ++i) { now.tune[i] = std::round (tune[i]->natural()) + 0.01f * fine[i]->natural(); now.level[i] = level[i]->get(); }
        now.place = place->choiceIndex();
        now.stepped = stepped->isOn();
        now.buzz = buzz->get();
        now.buzzTune = std::round (buzzTune->natural()) + 0.01f * buzzFine->natural();
        now.cut = buzzCut->get();
        now.buzzTime = buzzTime->get() >= 1.0f ? 1.0e9f : buzzTime->natural() * 0.001f;
        // Steps of a decibel and a half, or half as many of three. Up and down takes two turns of the counter
        const auto shape = buzzShape->choiceIndex();
        now.isLong = shape == 2;
        auto middle = 0.0f;
        const auto count = now.isLong ? 64 : 32;
        for (int i = 0; i < count; ++i)
        {
            auto k = shape == 0 ? 31 - i : shape == 1 ? i : i < 32 ? i : 63 - i;
            if (coarse->isOn()) k |= 1;
            now.steps[(size_t) i] = k <= 1 ? 0.0f : 2.0f * std::pow (10.0f, -1.5f * (float) (31 - k) / 20.0f);
            middle += now.steps[(size_t) i] / (float) count;
        }
        now.middle = middle;
        now.timer = timer->get();
        now.timerTune = std::round (timerTune->natural()) + 0.01f * timerFine->natural();
        now.noise = noiseLevel->get();
        now.noiseStep = clockHz / juce::jmax (1.0f, 32.0f - std::round (noisePitch->natural())) / rate;
        now.noiseFade = noiseDecay->get() >= 1.0f ? 0.0f : stepOf (noiseDecay->natural() / 3.0f);
        now.chipTuned = chipTuning->isOn();
        for (auto& v : voices) setContour (v.contour, adsr);
    }

    float stepFor (float note) const noexcept
    {
        auto hz = hzOf (note);
        if (now.chipTuned) hz = clockHz / juce::jlimit (1.0f, 4095.0f, std::round (clockHz / hz));
        return juce::jlimit (1.0e-6f, 0.25f, hz / rate);
    }
    /** Three decibels for each of the sixteen steps, and nothing at the lowest. */
    float volumeOf (float level) const noexcept
    {
        if (! now.stepped) return level;
        return level < 0.0056f ? 0.0f : std::exp2 (0.5f * std::round (2.0f * std::log2 (level)));
    }

    Sides render (int n, float pitch, bool& finished) override
    {
        auto& v = voices[(size_t) n];
        const auto& key = keyOf (n);
        const auto isShared = playMode() == shared;
        const auto ease = 1.0f / (0.0007f * rate);
        const auto level = v.contour.next (key.gate), volume = volumeOf (level);
        Sides out;
        const auto put = [&] (float x, int channel)
        {
            const auto where = now.place == 0 ? 1 : now.place == 1 ? channel : channel == 0 ? 0 : 3 - channel;
            out.left += x * (where == 2 ? 0.2f : where == 1 ? 0.8f : 1.0f);
            out.right += x * (where == 0 ? 0.2f : where == 1 ? 0.8f : 1.0f);
        };
        auto square1 = 0.0f;
        for (int i = 0; i < 3; ++i)
        {
            const auto k = (size_t) i;
            auto& o = v.squares[k];
            o.next (stepFor (pitch + now.tune[i]), 0.5f, -1.0f);
            if (i == 0) square1 = 0.5f + 0.5f * o.pulse;
            v.volume[k] += ((isShared && i != n ? 0.0f : volume * now.level[i]) - v.volume[k]) * ease;
            auto x = o.pulse;
            if (i == 0 && now.timer > 0.0f)
            {
                // The timer turns its volume down and up again, which makes a pulse that changes its width as the two drift apart
                auto& t = v.squares[3];
                t.next (stepFor (pitch + now.timerTune), 0.5f, -1.0f);
                x = 2.0f * square1 * (1.0f - now.timer * (0.5f - 0.5f * t.pulse)) - (1.0f - 0.5f * now.timer);
            }
            put (0.75f * v.volume[k] * x, i);
        }
        if (now.buzz > 0.0f || v.buzz > 0.0f)
        {
            const auto on = key.gate && key.since < now.buzzTime && (! isShared || n == 0);
            v.buzz += ((on ? now.buzz : 0.0f) - v.buzz) * ease;
            if (! on && v.buzz < 1.0e-4f) v.buzz = 0.0f;
            const auto count = now.isLong ? 64 : 32;
            const auto x = stretch ([this] (int k) { return now.steps[(size_t) (k & 63)]; }, count, v.at, (double) stepFor (pitch + now.buzzTune) * count);
            put (0.9f * v.buzz * (x * (1.0f - now.cut * (1.0f - square1)) - now.middle * (1.0f - 0.5f * now.cut)), 0);
        }
        if (now.noise > 0.0f || v.hissVolume > 0.0f)
        {
            v.noiseLevel -= v.noiseLevel * now.noiseFade;
            const auto to = key.gate && (! isShared || n == 0) ? volumeOf (v.noiseLevel) : 0.0f;
            v.hissVolume += (to * now.noise - v.hissVolume) * ease;
            if (to <= 0.0f && v.hissVolume < 1.0e-4f) v.hissVolume = 0.0f;
            put (0.7f * v.hissVolume * v.hiss.next (now.noiseStep, 3, 17), 1);
        }
        finished = level < 1.0e-3f && v.volume[0] < 1.0e-4f && v.volume[1] < 1.0e-4f && v.volume[2] < 1.0e-4f && v.buzz <= 0.0f && v.hissVolume <= 0.0f;
        return { 0.32f * out.left, 0.32f * out.right };
    }

    Param *tune[3], *fine[3], *level[3], *place, *adsr[4], *stepped;
    Param *buzz, *buzzShape, *buzzTune, *buzzFine, *buzzCut, *buzzTime, *coarse, *timer, *timerTune, *timerFine;
    Param *noiseLevel, *noisePitch, *noiseDecay, *chipTuning;

    std::array<Voice, mostVoices> voices;
    struct
    {
        float tune[3], level[3], buzz, buzzTune, cut, buzzTime, middle, timer, timerTune, noise, noiseStep, noiseFade;
        int place;
        bool stepped, isLong, chipTuned;
        std::array<float, 64> steps;
    } now {};
};
} // namespace

std::unique_ptr<Module> createComputer16() { return std::make_unique<Computer16>(); }

} // namespace ek
