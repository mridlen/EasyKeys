#pragma once

#include "../core/Module.h"
#include "DuoSynthModule.h"
#include "Recordings.h"
#include "Wavetables.h"

namespace ek
{

/** Ten voices that are each a pair: one for the left ear and one for the right, with their own oscillators, filters
    and loudness, so that what moves them can be somewhere else in its turn on either side. The first oscillator is a
    stack of seven, spread over both; the second follows, rings or syncs with it. Two envelopes, two LFOs, a matrix
    from eight sources to eight places, unison and a chorus. In the style of the big binaural hybrids of the 2020s.
    Made at twice the sound card's rate. */
class BinauralModule final : public Module, public TakesRecording
{
public:
    static constexpr int numVoices = 10, numSisters = 6, numSources = 8, numTargets = 8;

    BinauralModule();

    std::vector<Page> panel() override;

    void prepareToPlay (double sampleRate, int maxBlock) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    void reset() override; // silence

    // Two waves of the player's own, from a file. Message thread
    void setOwn (const juce::String& file) override;
    juce::String own() const override { return file; }
    juce::String asksFor() const override { return "Choose a wave, a row of waves, or a recording to take them from"; }
    Remedy remedy() const override { return playsOwn() ? Remedy::chooseRecording : Remedy::none; }
    juce::String status() const override;

    static juce::String matrixId (int source, int target) { return "m" + juce::String (source + 1) + juce::String (target + 1); }

private:
    enum Wave1 { sine, saw, square, triangle, noise, digital, numWaves };
    enum Wave2 { pulse = 5 };
    enum Mode { chords, chordsCut, oneNote, joined };
    enum Source { byOsc2, byLfo2, byEnvelope1, byTouch, byPressure, byExpression, byRibbon, byKey };
    enum Target { toLfoSpeed, toCross, toWave, toMix, toHigh, toLow, toResonance, toDecay };

    /** Waits, rises, stays at the top, falls to the sustain, and may go round again. */
    struct Contour
    {
        struct Times { float wait = 0.0f, attack = 0.1f, top = 0.0f, decay = 0.1f, sustain = 1.0f, release = 0.1f; bool loops = false; };
        enum Stage { idle, waiting, rising, staying, falling };
        int stage = idle;
        float level = 0.0f, left = 0.0f;
        void strike (const Times& t) { stage = waiting; left = t.wait; }
        float next (bool gate, const Times&) noexcept;
    };

    struct Side // of a voice: what each ear has of its own
    {
        DuoSynthModule::Oscillator osc2;
        float before = 0.0f, last2 = 0.0f; // where osc 2 was a sample ago, and what it gave
        float high = 0.0f, tint = 0.0f;    // of the high-pass, and of the noise's colour
        std::array<float, 4> stages {};
        float g = 0.1f, k = 0.0f;
    };

    struct Voice
    {
        std::array<float, numSisters + 1> phase {}; // the middle one last
        std::array<float, numSisters + 1> ratio {};
        std::array<Side, 2> sides;
        float subTurn = 0.0f;
        Contour one, two;
        float gateLevel = 0.0f;
        double lfoTurn = 0.0;
        std::array<float, 2> lfoHeld {}, lfo {};
        std::array<double, 2> lfoWas {};
        float lfo2Fade = 0.0f;
        int key = -1;
        juce::uint32 age = 0;
        bool gate = false, sounding = false;
        float note = 60.0f, goal = 60.0f, offset = 0.0f, velocity = 0.8f, since = 0.0f, pressure = 0.0f, squeeze = 0.0f;
        float place = 0.0f, pitchDrift = 0.0f, cutoffDrift = 0.0f, timeDrift = 0.0f; // each its own
        std::array<float, numTargets> moved {};
        int level1 = 0;       // which version of the waves fits
        float decayStep = 0.001f, highStep = 0.001f;
        float base1 = 0.001f; // steps
        std::array<float, 2> base2 { { 0.001f, 0.001f } };
        juce::uint32 tick = 0;
    };
    struct Held { int key = 0, velocity = 0; bool down = false; };

    void saveExtra (juce::XmlElement&) const override;
    void loadExtra (const juce::XmlElement&) override;
    bool playsOwn() const;
    void handle (const juce::MidiMessage&);
    void playKey (int key, int velocity);
    void start (Voice&, int key, int velocity, float offset, bool afresh);
    void playOne (int key, int velocity, bool struck);
    void releaseUnheld();
    void rest (Voice&);
    int stackSize() const noexcept;
    float offsetOf (int which) const noexcept;
    float random() noexcept;
    double lfoBeats() const;
    static float shapeOf (int shape, float turn, float held) noexcept;

    const Wavetable& basic;
    const std::vector<Wavetable>& tables;

    Param *wave1, *range1, *super, *detune, *waveA, *waveB, *morph, *morphBy;
    Param *wave2, *range2, *tune2, *width, *relation, *noiseColour, *subWave, *subLevel, *cross, *mix;
    Param *pitchLfo, *pitchEnv, *pitchTo;
    Param *drive, *highPass, *cutoff, *resonance, *envelope, *envelopeBy, *filterLfo, *filterOsc, *keyFollow;
    Param *ampBy, *ampLfo, *ampOsc, *touch;
    Param *wait1, *attack1, *top1, *decay1, *sustain1, *release1, *mode1, *keys1;
    Param *attack2, *top2, *decay2, *sustain2, *release2;
    Param *lfoShape, *lfoRange, *lfoRate, *lfoFollow, *lfoDelay, *lfoPhase, *lfoMode, *lfoLevel;
    Param *lfo2Shape, *lfo2Rate, *lfo2Delay, *lfo2Pitch, *lfo2Filter, *lfo2Amp, *lfo2Wheel;
    Param *matrix[numSources][numTargets];
    Param *modeParam, *unison, *unisonDetune, *binaural, *spread, *drift, *glide, *bendRange, *ribbon, *ribbonRange, *chorus, *volume;

    // Message thread
    juce::String file;
    std::vector<std::unique_ptr<const Wavetable>> kept; // the last is what is heard; those before it until they are no longer used
    // Both
    std::atomic<const Wavetable*> ownWaves { nullptr }, inUse { nullptr };

    // Audio thread
    float rate = 96000.0f; // twice the sound card's
    std::array<Voice, numVoices> voices;
    int mode = chords;
    juce::uint32 strikes = 0, seed = 3;
    std::array<Held, 32> held; // oldest first
    int numHeld = 0;
    bool pedal = false;
    float bend = 0.0f, wheel = 0.0f, channelPressure = 0.0f, expression = 0.0f, ribbonNow = 0.0f;
    double freeTurn = 0.0, lfo2Turn = 0.0;
    float lfo2Held = 0.0f, lfo2From = 0.0f, lfo2Smooth = 0.0f;
    static constexpr int numKnobs = 12;
    std::array<float, numKnobs> now {}; // knobs, gliding to where they are set
    bool fresh = true;
    static constexpr int taps = 31;
    std::array<float, taps> kernel {}; // halves the rate again
    std::array<std::array<float, 64>, 2> history {};
    int at = 0, quiet = 0;
    std::array<float, 2> dc {};
    static constexpr int chorusSize = 8192;
    std::array<std::vector<float>, 2> chorusLine;
    int chorusAt = 0;
    double chorusTurn = 0.0, chorusFast = 0.0;
    float chorusWet = 0.0f;
    int chorusKind = 1; // the last that was on, so that it fades out as it was
};

/** A sound for it, in the units on the panel. Percentages go from 0 to 1 and choices count from 0. The rest keep
    their defaults. */
struct BinauralSound { const char *name, *category; Module::Settings settings; };
const std::vector<BinauralSound>& binauralSounds();

} // namespace ek
