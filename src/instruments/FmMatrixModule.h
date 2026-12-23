#pragma once

#include "../core/Module.h"

namespace ek
{

/** Six operators of many waves, any of which can change any other, itself too, set in a matrix;
    two LFOs, an envelope, the wheel, touch, the key and pressure to move pitch, levels, the depth
    of it all, a filter, place and volume. A modern FM synth. Made at twice the sound card's rate. */
class FmMatrixModule final : public Module
{
public:
    static constexpr int numOps = 6, numVoices = 8, numSlots = 6, tableSize = 2048, numWaves = 8, numLevels = 4;
    enum Mode { chords, oneNote, legato };
    enum Source { none, lfo1, lfo2, modEnvelope, modWheel, touchSource, keySource, pressureSource, numSources };
    enum Target { toPitch, toLevel1, toFm = toLevel1 + numOps, toFilter, toPan, toVolume, numTargets };

    FmMatrixModule();

    std::vector<Page> panel() override;

    void prepareToPlay (double sampleRate, int maxBlock) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    void reset() override; // silence

    /** How far an operator's wave is pushed by another at this setting, in radians. */
    static float depthOf (float amount) { return 12.0f * amount * amount; }
    static float ratioOf (int coarse, float fine);
    static juce::String opName (int op) { return juce::String::charToString ((juce::juce_wchar) ('A' + op)); }

private:
    struct Contour
    {
        float level = 0.0f;
        bool rising = false;
        float attack = 0.1f, decay = 0.1f, sustain = 1.0f, release = 0.1f; // as steps
        float next (bool gate);
    };
    struct Svf
    {
        float s1 = 0.0f, s2 = 0.0f;
        void run (float x, float g, float k, float& low, float& band, float& high);
    };
    struct Voice
    {
        std::array<float, numOps> phase {}, out {}, before {};
        std::array<Contour, numOps> contours;
        Contour modContour, noiseContour;
        Svf noiseFilter;
        float noiseOut = 0.0f;
        std::array<Svf, 2> filters;
        int key = -1;
        juce::uint32 age = 0;
        bool gate = false, sounding = false;
        float note = 60.0f, goal = 60.0f, velocity = 0.8f, pressure = 0.0f;
    };
    struct Held { int key = 0, velocity = 0; bool down = false; };
    struct Op
    {
        Param *wave, *coarse, *fine, *detune, *fixed, *hz, *adsr[4], *touch, *keyScale, *pan;
    };

    void handle (const juce::MidiMessage&);
    void playKey (int key, int velocity);
    void pickNote (bool pressed);
    void releaseUnheld();
    void start (Voice&, int key, int velocity);
    void rest (Voice&);
    float lfoValue (int which, double turn) const;
    double beatsOf (int choice) const;
    float random();
    static const std::vector<float>& tables(); // waves by kind and by how many harmonics, then position

    std::array<Op, numOps> ops;
    std::array<std::array<Param*, numOps>, numOps> mods; // [to][from]
    std::array<Param*, numOps> outs;
    Param *lfoShape[2], *lfoRate[2], *lfoFollow[2], *modAdsr[4];
    Param *slotFrom[numSlots], *slotTo[numSlots], *slotAmount[numSlots];
    Param *filterType, *cutoff, *resonance, *keyTrack, *voiceMode, *glide, *touch, *volume;
    Param *noiseHeard, *noiseCutoff, *noiseResonance, *noiseAdsr[4], *noiseTo[numOps];

    // Audio thread
    float rate = 96000.0f; // twice the sound card's
    std::array<Voice, numVoices> voices;
    int mode = chords;
    juce::uint32 strikes = 0, seed = 1, noiseSeed = 5;
    std::array<Held, 32> held; // oldest first
    int numHeld = 0;
    bool pedal = false;
    float bend = 0.0f, wheel = 0.0f, channelPressure = 0.0f;
    std::array<double, 2> lfoTurn {};
    std::array<float, 2> lfoHeld {};
    std::array<float, numOps * numOps + numOps> now {}; // the matrix, gliding to where it is set
    std::array<float, numOps + 1> noiseNow {}; // to each operator, and heard
    bool fresh = true;
    static constexpr int taps = 31;
    std::array<float, taps> kernel {}; // halves the rate again
    std::array<std::array<float, 64>, 2> history {};
    int at = 0, quiet = 0;
    std::array<float, 2> dc {};
};

/** A sound for it, in the units on the panel. Percentages go from 0 to 1 and choices count
    from 0. The rest keep their defaults. */
struct FmMatrixSound
{
    const char *name, *category;
    Module::Settings settings;
};
const std::vector<FmMatrixSound>& fmMatrixSounds();

} // namespace ek
