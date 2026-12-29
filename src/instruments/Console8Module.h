#pragma once

#include "ChipParts.h"
#include "DuoSynthModule.h"

namespace ek
{

/** The sound chip of the 8-bit game console of 1983: two pulses, a triangle made of steps, and noise. One key
    plays them all, each a tune of its own away, or three keys have a channel each. The volume moves in sixteen
    steps, and the second pulse can be an echo of the first, as in the games. */
class Console8Module final : public ChipModule
{
public:
    Console8Module();
    std::vector<Page> panel() override;

private:
    static constexpr int numFrames = 128;
    static constexpr float frameHz = 240.0f; // how often the volume moves; an echo is counted in these
    struct Frame { float pitch = 60.0f, volume = 0.0f; };
    struct Sound
    {
        std::array<DuoSynthModule::Oscillator, 2> pulses;
        std::array<float, 2> volume {};
        Contour contour;
        std::array<Frame, numFrames> frames; // of the pulses, for the echo
        int frame = 0, left = 0;             // and how many are still to be heard once it is silent
        float frameTurn = 1.0f;
        double steps = 0.0;                  // of the triangle, in turns
        float triangle = 0.0f, hiss = 0.0f, noiseLevel = 0.0f, noiseTurn = 0.0f, noiseNow = 0.0f;
        juce::uint32 bits = 1;
        // What cartridges added
        std::array<DuoSynthModule::Oscillator, 2> more;
        std::array<float, 5> moreVolume {}; // those two, the saw, the disk's wave and the short wave
        std::array<double, 3> moreAt {};
        float bend = 0.0f, bendTurn = 0.0f;
    };

    void quieten (int) override;
    void strike (int, bool) override;
    void newBlock() override;
    Sides render (int, float, bool&) override;
    float tuned (float hz, int perTurn) const noexcept; // as near as the chip's own clock gets

    Param *duty[2], *tune[2], *fine[2], *level[2], *startDuty, *startTime, *adsr[4], *stepped, *echo;
    Param *triLevel, *triTune, *triLength, *noiseLevel, *noisePitch, *noiseShort, *noiseFollow, *noiseDecay, *chipTuning;
    Param *moreWidth[2], *moreTune[5], *moreFine[5], *moreLevel[5], *diskWave, *diskBend, *diskBendRate, *diskBendFollow, *shortWave, *shortLength;

    std::array<Sound, mostVoices> sounds;
    struct
    {
        float duty[2], tune[2], level[2], startDuty, startTime, tri, triTune, triTime, noise, noiseHz, noiseFade;
        bool stepped, isShort, follows, chipTuned;
        int echo;
        bool anyMore, bendFollows;
        float moreWidth[2], moreTune[5], moreLevel[5], bend, bendStep;
        chip::Wave disk, small;
        int shortSteps;
    } now {};
};

struct Console8Sound { const char *name, *category; Module::Settings settings; };
const std::vector<Console8Sound>& console8Sounds();

} // namespace ek
