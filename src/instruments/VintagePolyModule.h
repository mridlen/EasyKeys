#pragma once

#include "../core/Module.h"

namespace ek
{

/** Five voices (or ten) of two oscillators, noise and a four-pole filter: the warm polyphonic
    synths of the late 1970s, for brass, pads, sync leads and keys. Poly mod lets the filter
    envelope and the second oscillator bend the first, sweep its pulse or move the filter, for
    sync sweeps and bells, and each voice drifts a little from the others, as their voice cards
    did. Made at twice the sound card's rate. */
class VintagePolyModule final : public Module
{
public:
    static constexpr int mostVoices = 10;
    enum Voicing { five, ten, unison };

    VintagePolyModule();

    std::vector<Page> panel() override;

    void prepareToPlay (double sampleRate, int maxBlock) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    void reset() override; // silence

private:
    struct Contour
    {
        float level = 0.0f;
        bool rising = false;
        float attack = 0.1f, decay = 0.1f, sustain = 1.0f, release = 0.1f; // as steps
        float next (bool gate);
    };

    struct Voice
    {
        float phaseA = 0.0f, phaseB = 0.0f, previousA = 0.0f; // A is heard a sample late, so that sync can be smoothed on both sides
        std::array<float, 4> stages {};
        Contour filterContour, loudContour;
        int key = -1;
        juce::uint32 age = 0;
        bool gate = false, sounding = false;
        float note = 60.0f, goal = 60.0f, velocity = 0.8f, struck = 0.8f;
        float pitchDrift = 0.0f, cutoffDrift = 0.0f, timeDrift = 0.0f; // each voice's own, from -1 to 1
        float wander = 0.0f, wanderGoal = 0.0f;
        float spread = 0.0f; // its place in a unison, from -1 to 1
    };
    struct Held { int key = 0, velocity = 0; bool down = false; };

    void handle (const juce::MidiMessage&);
    void playKey (int key, int velocity);
    void pickNote (bool pressed);
    void releaseUnheld();
    void start (Voice&, int key, int velocity);
    void rest (Voice&);
    int voiceCount() const noexcept { return mode == ten ? 10 : 5; }
    double lfoBeats() const;
    float random();

    Param *aOctave, *aTune, *aSaw, *aPulse, *aWidth, *aSync;
    Param *bOctave, *bTune, *bSaw, *bTriangle, *bPulse, *bWidth, *bLow, *bKeys;
    Param *aLevel, *bLevel, *noiseLevel;
    Param *cutoff, *resonance, *envAmount, *keyTrack, *filterAdsr[4], *loudAdsr[4];
    Param *pmEnv, *pmB, *pmFreqA, *pmWidthA, *pmFilter;
    Param *lfoShape, *lfoRate, *lfoFollow, *lfoNoise, *lfoAmount, *modBase, *wmFreqA, *wmFreqB, *wmWidthA, *wmWidthB, *wmFilter;
    Param *voicing, *glide, *vintage, *width, *touch, *volume;

    // Audio thread
    float rate = 96000.0f; // twice the sound card's
    std::array<Voice, mostVoices> voices;
    int mode = five;
    juce::uint32 strikes = 0, seed = 7;
    std::array<Held, 32> held; // oldest first
    int numHeld = 0;
    bool pedal = false;
    float bend = 0.0f, wheel = 0.0f;
    double lfoTurn = 0.0;
    float lfoSmooth = 0.0f, noiseSmooth = 0.0f;
    int wanderCount = 0;
    std::array<float, 13> now {}; // knobs, gliding to where they are set
    bool fresh = true;
    static constexpr int taps = 31;
    std::array<float, taps> kernel {}; // halves the rate again
    std::array<std::array<float, 64>, 2> history {};
    int at = 0, quiet = 0;
    std::array<float, 2> dc {};
};

/** A sound for it, in the units on the panel. Percentages go from 0 to 1 and choices count
    from 0. The rest keep their defaults. */
struct VintagePolySound
{
    const char *name, *category;
    Module::Settings settings;
};
const std::vector<VintagePolySound>& vintagePolySounds();

} // namespace ek
