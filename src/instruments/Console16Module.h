#pragma once

#include "ChipModule.h"

namespace ek
{

/** The sound of the 16-bit game console of 1988: six channels of four-operator FM in one of eight arrangements,
    with the rough output of its converter, and the squares and noise of an older chip beside them. */
class Console16Module final : public ChipModule
{
public:
    static constexpr int numOps = 4, numChannels = 6;

    Console16Module();
    std::vector<Page> panel() override;

    /** Which operators bend this one, as bits, and which are heard. */
    struct Arrangement { std::array<int, numOps> bentBy; int heard; };
    static const std::array<Arrangement, 8>& arrangements();

private:
    struct Op
    {
        float phase = 0.0f, out = 0.0f, held = 1.0f; // held: what is left of the sustain
        Contour contour;
    };
    struct Sound
    {
        std::array<Op, numOps> ops;
        float before = 0.0f; // of the first operator, for its feedback
        float square = 0.0f, low = 0.0f;
        std::array<float, 2> squares {}, soft {};
        Contour psg;
        float hiss = 0.0f, hissTurn = 0.0f, hissNow = 0.0f;
        juce::uint32 bits = 0x8000;
        int side = 0;
    };

    void quieten (int) override;
    void strike (int, bool) override;
    void newBlock() override;
    Sides render (int, float, bool&) override;

    struct OpParams { Param *ratio, *detune, *level, *adsr[4], *fade, *touch; };
    std::array<OpParams, numOps> p;
    Param *algorithm, *feedback, *keyScale, *tremolo, *tremoloRate, *tremoloTo, *grit, *soften, *place;
    Param *square, *squareTune, *squareDetune, *squareAdsr[4], *noise, *noisePitch, *noiseDecay;

    std::array<Sound, mostVoices> sounds;
    int nextSide = 0;
    struct Setup { float ratio, detune, level, fade, touch; };
    std::array<Setup, numOps> now {};
    struct
    {
        const Arrangement* arrangement;
        int tremoloTo;          // an operator, or -1 for the sound
        float feedback, keyScale, tremolo, tremoloStep, grit, soften, square, tune, apart, noise, noiseStep, noiseFade, heard;
        int place;
    } all {};
    float tremoloTurn = 0.0f;
    int lastChannel = 0;
};

struct Console16Sound { const char *name, *category; Module::Settings settings; };
const std::vector<Console16Sound>& console16Sounds();

} // namespace ek
