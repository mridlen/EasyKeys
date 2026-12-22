#pragma once

#include "ChipModule.h"
#include "DuoSynthModule.h"

namespace ek
{

/** The sound chip of a home computer of 1982: three oscillators with an envelope each, that can ring and sync
    one another, and one filter for them all. Every key gets a chip of its own, or three keys share one. */
class ComputerChipModule final : public ChipModule
{
public:
    static constexpr int numOscs = 3;
    enum Wave { triangle, saw, pulse, noise, trianglePulse, sawPulse, triangleSaw };

    ComputerChipModule();
    std::vector<Page> panel() override;

private:
    struct Osc
    {
        DuoSynthModule::Oscillator turning; // its saw and pulse come a sample late, and so the rest does too
        float before = 0.0f;                // where it was a sample ago
        juce::uint32 bits = 0x7ffff8;       // of the noise
        float noiseTurn = 0.0f, noiseNow = 0.0f;
        Contour contour;
    };
    struct Sound
    {
        std::array<Osc, numOscs> osc;
        float sweep = 0.0f, wobble = 0.0f; // of the widths and the filter
        float filterLevel = 0.0f;
        bool filterRising = false;
        float s1 = 0.0f, s2 = 0.0f, g = 0.1f;
        int tick = 0;
    };

    void quieten (int) override;
    void strike (int, bool) override;
    void newBlock() override;
    Sides render (int, float, bool&) override;
    static float waveOf (int wave, Osc&, float width, bool ringing, float other) noexcept;

    struct OscParams { Param *wave, *tune, *fine, *width, *level, *adsr[4], *ring, *sync, *filtered; };
    std::array<OscParams, numOscs> p;
    Param *sweepDepth, *sweepRate, *startWave, *startTime;
    Param *model, *filterType, *cutoff, *resonance, *envelope, *filterAttack, *filterDecay, *keyFollow, *wobbleDepth, *wobbleRate;

    std::array<Sound, mostVoices> sounds;
    struct Setup { int wave; float tune, width, level; bool ring, sync, filtered; };
    std::array<Setup, numOscs> now {};
    struct { float sweepDepth, sweepStep, startTime, cutoff, damping, envelope, rise, fall, follow, wobble, wobbleStep, drive; int startWave, type; } all {};
};

struct ComputerChipSound { const char *name, *category; Module::Settings settings; };
const std::vector<ComputerChipSound>& computerChipSounds();

} // namespace ek
