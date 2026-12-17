#pragma once

#include "../core/Module.h"

namespace ek
{

/** A semi-modular synth, patched without cables: every input has a switch that picks what feeds it, from any
    output there is, and a knob for how much. Three oscillators that can slow down to sweep the others, noise
    of three colours, a ring modulator, sample and hold with a clock of its own, a lag that slurs whatever
    goes through it, a four-pole filter, an amplifier, two envelopes and a spring-like reverb. Wired from the
    start as a plain synth, so it plays before anything is changed. Made at twice the sound card's rate. */
class PatchSynthModule final : public Module
{
public:
    static constexpr int numVoices = 6, numMixer = 5;
    enum Mode { chords, oneNote, legato };
    enum Source { none, adsr, ar, vco1Saw, vco1Square, vco2Sine, vco2Triangle, vco2Saw, vco2Pulse, vco3Saw, vco3Pulse,
                  noiseOut, ringOut, sampleHold, lagOut, filterOut, modWheel, touch, pressure, keyOut, numSources };
    static const juce::StringArray& sourceNames();

    PatchSynthModule();

    std::vector<Page> panel() override;

    void prepareToPlay (double sampleRate, int maxBlock) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    void reset() override; // silence

    /** The connections made, in words, one to a line: "VCO 2 sine to VCO 1 pitch". For the panel and tests. */
    juce::StringArray connections() const;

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
        std::array<float, numSources> out {}; // what each output gives now, or gave a moment ago
        std::array<float, 3> phase {};
        std::array<float, 4> stages {};
        std::array<float, 3> pink {};
        Contour adsrEnv, arEnv;
        float clockPhase = 0.0f, lagged = 0.0f, red = 0.0f;
        int key = -1;
        juce::uint32 age = 0;
        bool gate = false, sounding = false, struck = false;
        float note = 60.0f, goal = 60.0f, velocity = 0.8f, pressure = 0.0f;
        float fade = 0.0f; // once let go, how much is left of it
    };
    struct Held { int key = 0, velocity = 0; bool down = false; };

    struct Input { Param *from, *amount; };
    struct Vco { Param *low, *keys, *semi, *fine, *width; Input fm[2], pwm; };

    void handle (const juce::MidiMessage&);
    void playKey (int key, int velocity);
    void toNewest (bool pressed);
    void start (Voice&, int key, int velocity, bool again);
    void releaseUnheld();
    void rest (Voice&);
    float random();
    Input input (const juce::String& id, const juce::String& name, int from, float amount, bool percent = false);

    std::array<Vco, 3> vco;
    std::array<Input, numMixer> mixer;
    Input filterMod[2], vcaMod;
    Param *noiseColour, *ringA, *ringB, *shFrom, *shClock, *shRate, *lagFrom, *lagTime;
    Param *cutoff, *resonance, *keyFollow, *vcaInitial;
    Param *adsrParams[4], *arAttack, *arRelease;
    Param *mode, *glide, *bendRange, *width, *reverbMix, *volume;

    // Audio thread
    float rate = 96000.0f; // twice the sound card's
    std::array<Voice, numVoices> voices;
    juce::uint32 strikes = 0, seed = 3;
    std::array<Held, 32> held; // oldest first
    int numHeld = 0, playing = chords;
    bool pedal = false;
    float bend = 0.0f, wheel = 0.0f, channelPressure = 0.0f;
    std::array<float, 3> now {}; // knobs, gliding to where they are set
    bool fresh = true;
    static constexpr int taps = 31;
    std::array<float, taps> kernel {}; // halves the rate again
    std::array<std::array<float, 64>, 2> history {};
    int at = 0, quiet = 0;
    std::array<float, 2> dc {};
    juce::Reverb spring;
    int springQuiet = 0;
};

/** A sound for it, in the units on the panel. Percentages go from 0 to 1 and choices count
    from 0. The rest keep their defaults. */
struct PatchSynthSound
{
    const char *name, *category;
    Module::Settings settings;
};
const std::vector<PatchSynthSound>& patchSynthSounds();

} // namespace ek
