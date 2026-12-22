#pragma once

#include "../core/Module.h"

namespace ek
{

/** Two oscillators through one filter, played with one key or two: with two held, the first oscillator takes
    the lowest and the second the highest. In the style of the small performance synths of the 1970s, with sync,
    a ring modulator, sample and hold with a mixer of its own, a choice of the three filters they had over the
    years, and two envelopes that the LFO can start. Made at twice the sound card's rate. */
class DuoSynthModule final : public Module
{
public:
    DuoSynthModule();

    std::vector<Page> panel() override;

    void prepareToPlay (double sampleRate, int maxBlock) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    void reset() override; // silence

    enum FilterType { twoPole, ladder, late };
    enum Starts { newNotes, everyKey, byLfo };

private:
    struct Held { int key = 0, velocity = 0; bool down = false; };

    /** A saw and a pulse from one phase. Their steps are rounded over the sample before and the one after, so
        both come out a sample late, and so that sync, which makes steps of any height anywhere, doesn't whistle. */
    struct Oscillator
    {
        float phase = 0.0f, saw = 0.0f, pulse = 0.0f;
        float sawNext = 0.0f, pulseNext = 0.0f;
        float turned = -1.0f; // how long ago it started another turn, in samples, or below 0

        /** `sync`: how long ago it was made to start again, or below 0. */
        void next (float step, float width, float sync);
    };

    void handle (const juce::MidiMessage&);
    void follow (bool pressed);
    double lfoBeats() const;
    float random();
    float filterOnce (int type, float x, float g, float resonance);

    Param *octave[2], *wave[2], *width[2], *tune, *sync, *level[2];
    Param *pitchA[2], *pitchABy[2], *pitchB[2], *pitchBBy[2], *widthMod[2], *widthBy[2];
    Param *ring, *noise, *noiseColour;
    Param *sampleA, *sampleABy, *sampleB, *sampleBBy, *sampleOn, *lag, *lfoRate, *lfoFollow, *wheelPitch;
    Param *filterType, *cutoff, *resonance, *highPass, *keyFollow, *filterMod, *filterModBy, *envelope, *envelopeBy;
    Param *adsr[4], *adsrStarts, *ar[2], *arStarts, *loudBy, *touch, *volume, *twoNotes, *glide, *bendRange;

    // Audio thread
    float rate = 96000.0f; // twice the sound card's
    std::array<Held, 32> held; // oldest first
    int numHeld = 0;
    bool pedal = false, gate = false, sounding = false, adsrRising = false, arRising = false, sampleNow = false;
    std::array<float, 2> note { 60.0f, 60.0f }, goal { 60.0f, 60.0f };
    float velocity = 0.8f, struck = 0.8f, bend = 0.0f, wheel = 0.0f;
    std::array<Oscillator, 2> osc;
    std::array<float, 2> offsetNext {}; // of each pulse, which goes with what the oscillator gives next
    float adsrLevel = 0.0f, arLevel = 0.0f;
    double lfoTurn = 0.0;
    float squareNow = 0.0f, sampled = 0.0f, lagged = 0.0f, mixed = 0.0f;
    std::array<float, 3> pink {};
    juce::uint32 seed = 1;
    std::array<float, 4> stages {};
    float high = 0.0f, dc = 0.0f, dcOut = 0.0f;
    std::array<float, 25> now {}; // knobs, gliding to where they are set
    bool fresh = true;
    static constexpr int taps = 31;
    std::array<float, taps> kernel {}; // halves the rate again
    std::array<float, 64> history {};
    int at = 0, quiet = 0;
};

/** A sound for it, in the units on the panel. Percentages go from 0 to 1 and choices count from 0. The rest keep
    their defaults. */
struct DuoSynthSound
{
    const char *name, *category;
    Module::Settings settings;
};
const std::vector<DuoSynthSound>& duoSynthSounds();

} // namespace ek
