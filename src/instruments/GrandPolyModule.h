#pragma once

#include "../core/Module.h"

namespace ek
{

/** Eight voices, each of two layers that sound together: every layer has its own oscillator, a
    high-pass and a low-pass filter in a row, an envelope that sweeps them both and one for its
    loudness. How hard a key is struck brightens each layer or makes it louder, and pressing into it after
    brightens, swells, bends and shakes it, note by note where the keyboard tells. A ring modulator
    with its own envelope adds bells and clangs, and a ribbon bends every note from wherever it is
    touched. The big polyphonic synths of the late 1970s. Made at twice the sound card's rate. */
class GrandPolyModule final : public Module
{
public:
    static constexpr int numVoices = 8, numLayers = 2;

    GrandPolyModule();

    std::vector<Page> panel() override;

    void prepareToPlay (double sampleRate, int maxBlock) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    void reset() override; // silence

    /** The filters' envelope: it starts where it is set, goes to its attack level, falls back to
        nothing and, when let go, returns to where it started. In octaves of 0 to 1. */
    struct Sweep
    {
        float level = 0.0f, start = 0.0f, peak = 0.0f;
        float rise = 0.01f, fall = 0.01f, back = 0.01f; // as steps
        int stage = 2; // attacking, falling, let go
        void strike() { level = start; stage = 0; }
        float next (bool gate);
    };

private:
    struct Contour
    {
        float level = 0.0f;
        bool rising = false;
        float attack = 0.1f, decay = 0.1f, sustain = 1.0f, release = 0.1f; // as steps
        float next (bool gate);
    };

    /** Two poles, solved together so that it stays in tune and stable however it is set. */
    struct Filter
    {
        float s1 = 0.0f, s2 = 0.0f, k = 2.0f, a1 = 1.0f, a2 = 0.0f, a3 = 0.0f;
        void tune (float g, float damping) noexcept;
        float run (float x, bool high) noexcept;
    };

    struct Layer
    {
        float phase = 0.0f, sweepPhase = 0.0f; // sweepPhase moves the pulse width
        Filter high, low;
        Sweep sweep;
        Contour loud;
        float pitchDrift = 0.0f, cutoffDrift = 0.0f; // each its own, from -1 to 1
    };

    struct Voice
    {
        std::array<Layer, numLayers> layers;
        Contour ring;
        float ringPhase = 0.0f;
        int key = -1;
        juce::uint32 age = 0;
        bool gate = false, sounding = false;
        float note = 60.0f, goal = 60.0f, velocity = 0.8f;
        float pressure = 0.0f, squeeze = 0.0f; // what the keyboard says of this key, and that smoothed
        float since = 0.0f;                    // seconds sounding, for a vibrato that comes in late
    };
    struct Held { int key = 0; bool down = false; };

    struct LayerParams
    {
        Param *octave, *tune, *saw, *pulse, *width, *pwm, *pwmRate, *sine, *noise;
        Param *high, *highRes, *low, *lowRes;
        Param *start, *peak, *attack, *decay, *release;
        Param *loud[4];
        Param *level, *touchBright, *touchLevel;
    };

    void handle (const juce::MidiMessage&);
    void playKey (int key, int velocity);
    void releaseUnheld();
    void rest (Voice&);
    double lfoBeats() const;
    float random();
    Graph filterGraph (int layer);
    Graph sweepGraph (int layer);
    std::vector<std::vector<Section>> layerPage (int layer);

    std::array<LayerParams, numLayers> layerParams;
    Param *ringDepth, *ringSpeed, *ringKeys, *ringAttack, *ringDecay;
    Param *lfoShape, *lfoRate, *lfoFollow, *lfoDelay, *lfoPitch, *lfoFilter, *lfoLevel, *wheelVibrato;
    Param *pressBright, *pressLevel, *pressVibrato, *pressPitch, *wheelPressure;
    Param *ribbon, *ribbonRange, *bendRange;
    Param *brilliance, *glide, *drift, *width, *volume;

    // Audio thread
    float rate = 96000.0f; // twice the sound card's
    std::array<Voice, numVoices> voices;
    juce::uint32 strikes = 0, seed = 7;
    std::array<Held, 32> held; // oldest first
    int numHeld = 0;
    bool pedal = false;
    float bend = 0.0f, wheel = 0.0f, channelPressure = 0.0f;
    double lfoTurn = 0.0;
    float lfoSmooth = 0.0f, lfoHeld = 0.0f;
    juce::uint32 tick = 0;
    static constexpr int numKnobs = 2 + 6 * numLayers;
    std::array<float, numKnobs> now {}; // knobs, gliding to where they are set
    bool fresh = true;
    static constexpr int taps = 31;
    std::array<float, taps> kernel {}; // halves the rate again
    std::array<std::array<float, 64>, 2> history {};
    int at = 0, quiet = 0;
    std::array<float, 2> dc {};
};

/** A sound for it, in the units on the panel. Percentages go from 0 to 1 and choices count
    from 0. The rest keep their defaults. */
struct GrandPolySound
{
    const char *name, *category;
    Module::Settings settings;
};
const std::vector<GrandPolySound>& grandPolySounds();

} // namespace ek
