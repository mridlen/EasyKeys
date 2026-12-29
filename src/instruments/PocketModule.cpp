#include "ChipParts.h"
#include "Later.h"

namespace ek
{
namespace
{
using namespace chip;
constexpr float duties[] { 0.125f, 0.25f, 0.5f, 0.75f };

/** The sound of the pocket console of 1989: two pulses, the first of which can sweep, a short wave that can be drawn, and noise.
    Each of them is heard on the left, on the right or on both sides. The volume moves in sixteen steps, that of the wave in four. */
class Pocket final : public ChipModule
{
public:
    Pocket() : ChipModule ({ "pocket", "Pocket Console", "Two pulses, a wave of 32 steps and noise: game music to carry around", 0xffa8c04a, true, "Pocket" }, 8, "One chip")
    {
        const juce::StringArray sides { "Left", "Middle", "Right" };
        for (int i = 0; i < 2; ++i)
        {
            const auto n = juce::String (i + 1), name = "Pulse " + n + " ";
            duty[i] = &add (Param::choice ("duty" + n, name + "width", { "12.5%", "25%", "50%", "75%" }, i == 0 ? 2 : 1));
            tune[i] = &add (Param::linear ("tune" + n, name + "tune", -36.0f, 36.0f, 0.0f, "st"));
            fine[i] = &add (Param::linear ("fine" + n, name + "fine tune", -50.0f, 50.0f, 0.0f, "ct"));
            level[i] = &add (Param::percent ("level" + n, name + "level", i == 0 ? 0.8f : 0.0f));
            side[i] = &add (Param::choice ("side" + n, name + "is heard", sides, 1));
        }
        sweep = &add (Param::linear ("sweep", "Pulse 1 sweeps", -7.0f, 7.0f, 0.0f, "", 0));
        sweepTime = &add (Param::linear ("sweepTime", "Time for each step of it", 1.0f, 7.0f, 3.0f, "", 0));
        adsr[0] = &add (Param::logarithmic ("attack", "Attack", 1.0f, 3000.0f, 1.0f, "ms"));
        adsr[1] = &add (Param::logarithmic ("decay", "Decay", 5.0f, 8000.0f, 500.0f, "ms"));
        adsr[2] = &add (Param::percent ("sustain", "Sustain", 0.6f));
        adsr[3] = &add (Param::logarithmic ("release", "Release", 5.0f, 5000.0f, 60.0f, "ms"));
        stepped = &add (Param::toggle ("stepped", "Volume in steps", true));

        waveLevel = &add (Param::percent ("wave", "Wave level", 0.0f));
        waveKind = &add (Param::choice ("waveKind", "Wave", waveNames(), 1));
        waveTune = &add (Param::linear ("waveTune", "Wave tune", -36.0f, 36.0f, -12.0f, "st"));
        waveFine = &add (Param::linear ("waveFine", "Wave fine tune", -50.0f, 50.0f, 0.0f, "ct"));
        auto s = Param::logarithmic ("waveTime", "Wave plays for", 20.0f, 3000.0f, 3000.0f, "ms");
        s.toText = [f = s.toText] (float n) { return n >= 1.0f ? juce::String ("Held") : f (n); };
        waveTime = &add (std::move (s));
        waveShaped = &add (Param::toggle ("waveShaped", "Wave follows the volume of the pulses", true));
        waveSide = &add (Param::choice ("waveSide", "Wave is heard", sides, 1));
        for (int i = 0; i < waveSteps; ++i)
            own[i] = &add (Param::linear ("step" + juce::String (i + 1), "My wave, step " + juce::String (i + 1), 0.0f, 15.0f, std::round (7.5f + 7.5f * std::sin (juce::MathConstants<float>::twoPi * (float) i / (float) waveSteps)), "", 0));

        noiseLevel = &add (Param::percent ("noise", "Noise level", 0.0f));
        noisePitch = &add (Param::logarithmic ("noisePitch", "Noise pitch", 60.0f, 520000.0f, 32000.0f, "Hz"));
        noiseShort = &add (Param::toggle ("noiseShort", "Metallic noise", false));
        noiseFollow = &add (Param::toggle ("noiseFollow", "Noise follows the keys", false));
        noiseDecay = &add (Param::logarithmic ("noiseDecay", "Noise decay", 10.0f, 3000.0f, 120.0f, "ms"));
        noiseSide = &add (Param::choice ("noiseSide", "Noise is heard", sides, 1));
        speaker = &add (Param::percent ("speaker", "Through its little speaker", 0.0f));
        chipTuning = &add (Param::toggle ("chipTuning", "The chip's own tuning", false));
        addPlaying (6.0f);
    }

    std::vector<Page> panel() override
    {
        const juce::StringArray lmr { "L", "Mid", "R" };
        Section pulses { "Pulses", 470.0f, {} }, envelope { "Their volume", 320.0f, {} };
        pulses.ruled = true;
        pulses.columns = { 28, 86, 60, 60, 60, 70, 66, 60 };
        envelope.columns = { 76, 76, 76, 76 };
        pulses.grid = { { text ("1"), one ({ "duty1", "" }), one ({ "tune1", "Tune" }), one ({ "fine1", "Fine" }), one ({ "level1", "Level" }), one ({ "side1", "", lmr }), one ({ "sweep", "Sweep" }), one ({ "sweepTime", "Slower" }) },
                        { text ("2"), one ({ "duty2", "" }), one ({ "tune2", "Tune" }), one ({ "fine2", "Fine" }), one ({ "level2", "Level" }), one ({ "side2", "", lmr }) } };
        envelope.grid = { { one ({ "attack", "Attack" }), one ({ "decay", "Decay" }), one ({ "sustain", "Sustain" }), one ({ "release", "Release" }) } };
        envelope.corner = { "stepped", "In steps" };
        Graph drawn;
        drawn.type = Graph::Type::drawing;
        for (auto* p : own) { drawn.bars.add (p->spec.id); drawn.watched.add (p->spec.id); }
        return { { "Chip", {
                     { pulses, envelope },
                     { { "Wave", 1.2f, { { { "waveKind", "" }, { "waveShaped", "Follows volume" }, { "waveSide", "", lmr } }, { { "wave", "Level" }, { "waveTune", "Tune" }, { "waveFine", "Fine" }, { "waveTime", "Plays for" } } } },
                       { "Noise", 1.0f, { { { "noiseShort", "Metallic" }, { "noiseFollow", "Follows keys" }, { "noiseSide", "", lmr } }, { { "noise", "Level" }, { "noisePitch", "Pitch" }, { "noiseDecay", "Decay" } } } } } } },
                 { "My wave", {
                     { { "Draw across it. It is heard when the wave is \"My own\"", 1.0f, { { { "waveKind", "" } } }, drawn } },
                     { { "The whole chip", 1.0f, { { { "chipTuning", "The chip's own tuning" }, { "speaker", "Little speaker" } } } } } } },
                 ornamentPage(), playingPage() };
    }

private:
    struct Voice
    {
        std::array<DuoSynthModule::Oscillator, 2> pulses;
        std::array<float, 2> volume {};
        Contour contour;
        double at = 0.0; // in the wave
        float waveVolume = 0.0f, hissVolume = 0.0f, noiseLevel = 0.0f, slid = 0.0f, slideTurn = 0.0f;
        Hiss hiss;
        std::array<std::array<float, 2>, 2> small {}; // the speaker's, each side
    };

    void quieten (int n) override { voices[(size_t) n] = {}; }

    void strike (int n, bool afresh) override
    {
        auto& v = voices[(size_t) n];
        v.slid = v.slideTurn = 0.0f;
        if (! afresh) return;
        v.contour.rising = true;
        v.noiseLevel = 1.0f;
    }

    void newBlock() override
    {
        const auto placed = [] (const Param* p) { const auto c = p->choiceIndex(); return Sides { c == 2 ? 0.0f : 1.0f, c == 0 ? 0.0f : 1.0f }; };
        for (int i = 0; i < 2; ++i)
        {
            now.duty[i] = duties[juce::jlimit (0, 3, duty[i]->choiceIndex())];
            now.tune[i] = std::round (tune[i]->natural()) + 0.01f * fine[i]->natural();
            now.level[i] = level[i]->get();
            now.sides[i] = placed (side[i]);
        }
        // Each step it goes up or down by a part of itself: a 256th at the least, and half at the most
        const auto s = juce::roundToInt (sweep->natural());
        now.slide = s == 0 ? 0.0f : 12.0f * std::log2 (1.0f + (s > 0 ? 1.0f : -1.0f) * std::exp2 (-(float) (8 - std::abs (s))));
        now.slideStep = 128.0f / std::round (sweepTime->natural()) / rate;
        now.stepped = stepped->isOn();
        now.wave = waveLevel->get();
        now.waveTune = std::round (waveTune->natural()) + 0.01f * waveFine->natural();
        now.waveTime = waveTime->get() >= 1.0f ? 1.0e9f : waveTime->natural() * 0.001f;
        now.shaped = waveShaped->isOn();
        now.sides[2] = placed (waveSide);
        const auto kind = (size_t) waveKind->choiceIndex();
        auto middle = 0.0f;
        for (size_t i = 0; i < waveSteps; ++i)
        {
            now.steps[i] = kind < waves().size() ? rounded (waves()[kind].second[i], 16) : std::round (own[i]->natural()) / 7.5f - 1.0f;
            middle += now.steps[i] / (float) waveSteps;
        }
        for (auto& x : now.steps) x -= middle;
        now.noise = noiseLevel->get();
        now.noiseStep = noisePitch->natural() / rate;
        now.isShort = noiseShort->isOn();
        now.follows = noiseFollow->isOn();
        now.noiseFade = noiseDecay->get() >= 1.0f ? 0.0f : stepOf (noiseDecay->natural() / 3.0f);
        now.sides[3] = placed (noiseSide);
        now.speaker = speaker->get();
        now.low = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 480.0f / rate);
        now.high = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 5200.0f / rate);
        now.chipTuned = chipTuning->isOn();
        for (auto& v : voices) setContour (v.contour, adsr);
    }

    /** As near as the chip's own clock gets: a timer of eleven bits. */
    float tuned (float hz, float clockHz) const noexcept
    {
        return now.chipTuned ? clockHz / juce::jlimit (1.0f, 2048.0f, std::round (clockHz / hz)) : hz;
    }

    Sides render (int n, float pitch, bool& finished) override
    {
        auto& v = voices[(size_t) n];
        const auto& key = keyOf (n);
        const auto isShared = playMode() == shared;
        const auto ease = 1.0f / (0.0007f * rate); // so that steps in volume don't click
        const auto level = v.contour.next (key.gate);
        const auto volume = now.stepped ? std::round (level * 15.0f) / 15.0f : level;

        if (now.slide != 0.0f)
        {
            v.slideTurn += now.slideStep;
            if (v.slideTurn >= 1.0f) { v.slideTurn -= 1.0f; v.slid = juce::jlimit (-120.0f, 120.0f, v.slid + now.slide); }
        }

        Sides out;
        const auto put = [&out] (float x, const Sides& to) { out.left += x * to.left; out.right += x * to.right; };
        for (int i = 0; i < 2; ++i)
        {
            const auto k = (size_t) i;
            const auto hz = hzOf (pitch + now.tune[i] + (i == 0 ? v.slid : 0.0f));
            const auto isOn = ! (isShared && i != n) && hz < 0.24f * rate && hz > 10.0f; // swept beyond what it can play, it stops
            auto& o = v.pulses[k];
            o.next (juce::jlimit (1.0e-6f, 0.25f, tuned (hz, 131072.0f) / rate), now.duty[i], -1.0f);
            v.volume[k] += ((isOn ? volume * now.level[i] : 0.0f) - v.volume[k]) * ease;
            put (0.8f * v.volume[k] * (o.pulse - (2.0f * now.duty[i] - 1.0f)), now.sides[i]);
        }

        if (now.wave > 0.0f || v.waveVolume > 0.0f)
        {
            auto to = key.gate ? 1.0f : 0.0f;
            if (now.shaped) to = now.stepped ? std::array { 0.0f, 0.25f, 0.5f, 1.0f }[(size_t) std::round (level * 3.0f)] : level;
            if (key.since >= now.waveTime || (isShared && n != 2)) to = 0.0f;
            v.waveVolume += (to * now.wave - v.waveVolume) * ease;
            if (to <= 0.0f && v.waveVolume < 1.0e-4f) v.waveVolume = 0.0f;
            const auto step = (double) juce::jlimit (1.0e-6f, 0.25f, tuned (hzOf (pitch + now.waveTune), 65536.0f) / rate) * waveSteps;
            put (1.1f * v.waveVolume * stretch ([this] (int k) { return now.steps[(size_t) (k & (waveSteps - 1))]; }, waveSteps, v.at, step), now.sides[2]);
        }

        if (now.noise > 0.0f || v.hissVolume > 0.0f)
        {
            v.noiseLevel -= v.noiseLevel * now.noiseFade;
            auto to = key.gate && (! isShared || n == 0) ? v.noiseLevel : 0.0f; // sharing, it goes with the first key
            if (now.stepped) to = std::round (to * 15.0f) / 15.0f;
            v.hissVolume += (to * now.noise - v.hissVolume) * ease;
            if (to <= 0.0f && v.hissVolume < 1.0e-4f) v.hissVolume = 0.0f;
            const auto step = juce::jlimit (0.0001f, 6.0f, now.follows ? now.noiseStep * std::exp2 ((pitch - 60.0f) / 12.0f) : now.noiseStep);
            put (0.7f * v.hissVolume * v.hiss.next (step, 1, now.isShort ? 7 : 15), now.sides[3]);
        }

        finished = level < 1.0e-3f && v.volume[0] < 1.0e-4f && v.volume[1] < 1.0e-4f && v.waveVolume <= 0.0f && v.hissVolume <= 0.0f;
        if (now.speaker > 0.0f)
            for (size_t s = 0; s < 2; ++s)
            {
                // Hardly anything below 500 Hz, and little above 5 kHz
                auto& x = s == 0 ? out.left : out.right;
                auto& f = v.small[s];
                f[0] += (x - f[0]) * now.low;
                f[1] += (1.6f * (x - f[0]) - f[1]) * now.high;
                x += now.speaker * (f[1] - x);
            }
        return { 0.28f * out.left, 0.28f * out.right };
    }

    Param *duty[2], *tune[2], *fine[2], *level[2], *side[2], *sweep, *sweepTime, *adsr[4], *stepped;
    Param *waveLevel, *waveKind, *waveTune, *waveFine, *waveTime, *waveShaped, *waveSide, *own[waveSteps];
    Param *noiseLevel, *noisePitch, *noiseShort, *noiseFollow, *noiseDecay, *noiseSide, *speaker, *chipTuning;

    std::array<Voice, mostVoices> voices;
    struct
    {
        float duty[2], tune[2], level[2], slide, slideStep, wave, waveTune, waveTime, noise, noiseStep, noiseFade, speaker, low, high;
        bool stepped, shaped, isShort, follows, chipTuned;
        Sides sides[4];
        Wave steps;
    } now {};
};
} // namespace

std::unique_ptr<Module> createPocket() { return std::make_unique<Pocket>(); }

} // namespace ek
