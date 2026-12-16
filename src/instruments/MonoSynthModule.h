#pragma once

#include "../core/Module.h"

namespace ek
{

/** One oscillator, a sub and noise into a four-pole filter, played one note at a time: the
    small, bright mono synths of the early 1980s, for basses, leads, plucks and zaps. Its one
    envelope can start again with every key, or with every turn of the LFO for trills and
    stutters. Made at twice the sound card's rate. */
class MonoSynthModule final : public Module
{
public:
    MonoSynthModule();

    std::vector<Page> panel() override;

    void prepareToPlay (double sampleRate, int maxBlock) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    void reset() override; // silence

    enum Trigger { newNotes, everyKey, byLfo };
    enum Glide { glideOff, glideOn, glideLegato };

private:
    struct Held { int key = 0, velocity = 0; bool down = false; };

    void handle (const juce::MidiMessage&);
    void toNewest (bool pressed);
    double lfoBeats() const; // its length in beats when it follows the tempo, or 0
    float random();

    Param *octave, *tune, *pulseWidth, *pwmBy, *sawLevel, *pulseLevel, *subLevel, *subType, *noiseLevel;
    Param *cutoff, *resonance, *envelope, *lfoFilter, *keyFollow;
    Param *adsr[4], *trigger, *loudBy, *touch, *volume;
    Param *lfoShape, *lfoRate, *lfoFollow, *lfoPitch, *modBase, *glideMode, *glideTime, *bendRange, *bendFilter;

    // Audio thread
    float rate = 96000.0f; // twice the sound card's
    std::array<Held, 32> held; // oldest first
    int numHeld = 0;
    bool pedal = false, gate = false, sounding = false, rising = false;
    float note = 60.0f, goal = 60.0f, gliding = 0.0f, velocity = 0.8f, struck = 0.8f, bend = 0.0f, wheel = 0.0f;
    float phase = 0.0f, half = 0.0f, quarter = 0.0f;
    float env = 0.0f, gateLevel = 0.0f;
    double lfoTurn = 0.0;
    float lfoHeld = 0.0f, lfoSmooth = 0.0f;
    juce::uint32 seed = 1;
    std::array<float, 4> stages {};
    float dc = 0.0f, dcOut = 0.0f;
    std::array<float, 12> now {}; // knobs, gliding to where they are set
    bool fresh = true;
    static constexpr int taps = 31;
    std::array<float, taps> kernel {}; // halves the rate again
    std::array<float, 64> history {};
    int at = 0, quiet = 0;
};

/** A sound for it, in the units on the panel. Percentages go from 0 to 1 and choices count
    from 0. The rest keep their defaults. */
struct MonoSynthSound
{
    const char *name, *category;
    Module::Settings settings;
};
const std::vector<MonoSynthSound>& monoSynthSounds();

} // namespace ek
