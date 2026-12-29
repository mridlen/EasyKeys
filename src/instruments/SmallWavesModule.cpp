#include "ChipParts.h"
#include "Later.h"

namespace ek
{
namespace
{
using namespace chip;

/** The console of 1987 with its card-sized games, a cartridge for a home computer, and the arcade machines of 1980 all played waves of
    32 steps that a game could write itself. Two of them here, of which one can bend the other. */
class SmallWaves final : public ChipModule
{
public:
    SmallWaves() : ChipModule ({ "smallwaves", "Small Waves", "Waves of 32 steps, chosen or drawn: consoles, cartridges and arcades", 0xffe58fb7, true, "Waves" }, 8, {})
    {
        model = &add (Param::choice ("model", "Chip", { "Console, 32 heights", "Cartridge, 256 heights", "Arcade, 16 heights" }, 0));
        for (int i = 0; i < 2; ++i)
        {
            const auto n = juce::String (i + 1), name = "Wave " + n + " ";
            kind[i] = &add (Param::choice ("wave" + n, "Wave " + n, waveNames(), i == 0 ? 10 : 0));
            tune[i] = &add (Param::linear ("tune" + n, name + "tune", -36.0f, 36.0f, 0.0f, "st"));
            fine[i] = &add (Param::linear ("fine" + n, name + "fine tune", -50.0f, 50.0f, i == 0 ? 0.0f : 6.0f, "ct"));
            level[i] = &add (Param::percent ("level" + n, name + "level", i == 0 ? 0.8f : 0.0f));
        }
        bends = &add (Param::percent ("bends", "Wave 2 bends wave 1", 0.0f));
        bendFade = &add (Param::logarithmic ("bendFade", "Bending dies away in", 10.0f, 5000.0f, 5000.0f, "ms"));
        juce::StringArray starts { "Itself" }; starts.addArray (waveNames());
        startWave = &add (Param::choice ("startWave", "Wave 1 starts as", starts, 0));
        startTime = &add (Param::logarithmic ("startTime", "For the first", 8.0f, 2000.0f, 60.0f, "ms"));
        adsr[0] = &add (Param::logarithmic ("attack", "Attack", 1.0f, 3000.0f, 1.0f, "ms"));
        adsr[1] = &add (Param::logarithmic ("decay", "Decay", 5.0f, 8000.0f, 600.0f, "ms"));
        adsr[2] = &add (Param::percent ("sustain", "Sustain", 0.6f));
        adsr[3] = &add (Param::logarithmic ("release", "Release", 5.0f, 5000.0f, 90.0f, "ms"));
        stepped = &add (Param::toggle ("stepped", "Volume in steps", true));
        noiseLevel = &add (Param::percent ("noise", "Noise level", 0.0f));
        noisePitch = &add (Param::logarithmic ("noisePitch", "Noise pitch", 200.0f, 110000.0f, 20000.0f, "Hz"));
        noiseDecay = &add (Param::logarithmic ("noiseDecay", "Noise decay", 10.0f, 3000.0f, 120.0f, "ms"));
        apart = &add (Param::percent ("apart", "The two waves apart, left and right", 0.0f));
        for (int i = 0; i < waveSteps; ++i)
            own[i] = &add (Param::linear ("step" + juce::String (i + 1), "My wave, step " + juce::String (i + 1), 0.0f, 31.0f, std::round (15.5f + 15.5f * std::sin (juce::MathConstants<float>::twoPi * (float) i / (float) waveSteps)), "", 0));
        addPlaying (5.8f);
    }

    std::vector<Page> panel() override
    {
        Section both { "Waves", 460.0f, {} }, envelope { "Their volume", 320.0f, {} };
        both.ruled = true;
        both.columns = { 28, 120, 64, 64, 64, 120, 64 };
        envelope.columns = { 76, 76, 76, 76 };
        both.grid = { { text ("1"), one ({ "wave1", "" }), one ({ "tune1", "Tune" }), one ({ "fine1", "Fine" }), one ({ "level1", "Level" }), one ({ "startWave", "Starts as" }), one ({ "startTime", "At first" }) },
                      { text ("2"), one ({ "wave2", "" }), one ({ "tune2", "Tune" }), one ({ "fine2", "Fine" }), one ({ "level2", "Level" }), one ({ "bends", "Bends 1" }), one ({ "bendFade", "Fades" }) } };
        envelope.grid = { { one ({ "attack", "Attack" }), one ({ "decay", "Decay" }), one ({ "sustain", "Sustain" }), one ({ "release", "Release" }) } };
        envelope.corner = { "stepped", "In steps" };
        Graph drawn;
        drawn.type = Graph::Type::drawing;
        for (auto* p : own) { drawn.bars.add (p->spec.id); drawn.watched.add (p->spec.id); }
        return { { "Chip", {
                     { both, envelope },
                     { { "Noise", 1.0f, { { { "noise", "Level" }, { "noisePitch", "Pitch" }, { "noiseDecay", "Decay" } } } },
                       { "The whole chip", 1.0f, { { { "model", "" }, { "apart", "Apart" } } } } } } },
                 { "My wave", { { { "Draw across it. It is heard where a wave is \"My own\"", 1.0f, { { { "wave1", "Wave 1" }, { "wave2", "Wave 2" } } }, drawn } } } },
                 ornamentPage(), playingPage() };
    }

private:
    struct Voice
    {
        std::array<double, 2> at {};
        std::array<float, 2> volume {};
        Contour contour;
        float bent = 0.0f, fade = 1.0f, hissVolume = 0.0f, noiseLevel = 0.0f;
        Hiss hiss;
    };

    void quieten (int n) override { voices[(size_t) n] = {}; }
    void strike (int n, bool afresh) override
    {
        if (! afresh) return;
        auto& v = voices[(size_t) n];
        v.contour.rising = true;
        v.noiseLevel = v.fade = 1.0f;
    }

    void newBlock() override
    {
        const int heights = std::array { 32, 256, 16 }[(size_t) model->choiceIndex()];
        const auto fill = [&] (Wave& to, size_t which)
        {
            auto middle = 0.0f;
            for (size_t i = 0; i < waveSteps; ++i)
            {
                to[i] = rounded (which < waves().size() ? waves()[which].second[i] : std::round (own[i]->natural()) / 15.5f - 1.0f, heights);
                middle += to[i] / (float) waveSteps;
            }
            for (auto& x : to) x -= middle;
        };
        for (int i = 0; i < 2; ++i)
        {
            fill (now.waves[(size_t) i], (size_t) kind[i]->choiceIndex());
            now.tune[i] = std::round (tune[i]->natural()) + 0.01f * fine[i]->natural();
            now.level[i] = level[i]->get();
        }
        now.starts = startWave->choiceIndex() > 0;
        if (now.starts) fill (now.waves[2], (size_t) startWave->choiceIndex() - 1);
        now.startTime = startTime->natural() * 0.001f;
        now.bends = 2.0f * bends->get() * bends->get();
        now.bendFade = bendFade->get() >= 1.0f ? 0.0f : stepOf (bendFade->natural() / 3.0f);
        now.steps = ! stepped->isOn() ? 0.0f : model->choiceIndex() == 0 ? 31.0f : 15.0f;
        now.noise = noiseLevel->get();
        now.noiseStep = noisePitch->natural() / rate;
        now.noiseFade = noiseDecay->get() >= 1.0f ? 0.0f : stepOf (noiseDecay->natural() / 3.0f);
        now.apart = apart->get();
        for (auto& v : voices) setContour (v.contour, adsr);
    }

    Sides render (int n, float pitch, bool& finished) override
    {
        auto& v = voices[(size_t) n];
        const auto& key = keyOf (n);
        const auto level = v.contour.next (key.gate), volume = now.steps > 0.0f ? std::round (level * now.steps) / now.steps : level;
        const auto ease = 1.0f / (0.0007f * rate);
        std::array<float, 2> x {};
        for (int i = 1; i >= 0; --i) // the second first, as it bends the other
        {
            const auto k = (size_t) i;
            v.volume[k] += (volume * now.level[i] - v.volume[k]) * ease;
            if (v.volume[k] <= 1.0e-6f && ! (i == 1 && now.bends > 0.0f)) continue;
            const auto& w = i == 0 && now.starts && key.since < now.startTime ? now.waves[2] : now.waves[k];
            auto hz = hzOf (pitch + now.tune[i]);
            if (i == 0) hz *= 1.0f + v.bent;
            x[k] = stretch ([&w] (int s) { return w[(size_t) (s & (waveSteps - 1))]; }, waveSteps, v.at[k], (double) juce::jlimit (1.0e-6f, 0.25f, hz / rate) * waveSteps);
            if (i == 1)
            {
                v.fade -= v.fade * now.bendFade;
                v.bent = juce::jmax (-0.98f, now.bends * v.fade * x[1]);
            }
        }
        const auto a = 0.9f * v.volume[0] * x[0], b = 0.9f * v.volume[1] * x[1];
        auto hiss = 0.0f;
        if (now.noise > 0.0f || v.hissVolume > 0.0f)
        {
            v.noiseLevel -= v.noiseLevel * now.noiseFade;
            const auto to = key.gate ? v.noiseLevel : 0.0f;
            v.hissVolume += (to * now.noise - v.hissVolume) * ease;
            if (to <= 0.0f && v.hissVolume < 1.0e-4f) v.hissVolume = 0.0f;
            hiss = 0.7f * v.hissVolume * v.hiss.next (now.noiseStep, 1, 15);
        }
        finished = level < 1.0e-3f && v.volume[0] < 1.0e-4f && v.volume[1] < 1.0e-4f && v.hissVolume <= 0.0f;
        const auto less = 1.0f - 0.9f * now.apart;
        return { 0.32f * (a + less * b + hiss), 0.32f * (less * a + b + hiss) };
    }

    Param *model, *kind[2], *tune[2], *fine[2], *level[2], *bends, *bendFade, *startWave, *startTime, *adsr[4], *stepped;
    Param *noiseLevel, *noisePitch, *noiseDecay, *apart, *own[waveSteps];
    std::array<Voice, mostVoices> voices;
    struct
    {
        std::array<Wave, 3> waves;
        float tune[2], level[2], startTime, bends, bendFade, steps, noise, noiseStep, noiseFade, apart;
        bool starts;
    } now {};
};
} // namespace

std::unique_ptr<Module> createSmallWaves() { return std::make_unique<SmallWaves>(); }

} // namespace ek
