#pragma once

#include "../core/Module.h"
#include "../effects/EffectTools.h"
#include "Wavetables.h"

namespace ek
{

/** The big virtual analog of trance and dance music: two oscillators that can each be a classic saw or pulse,
    a stack of up to nine detuned saws, a sweep through a wavetable, or grains of one that sing with a
    resonance of their own; a sub oscillator, noise and ring modulation; two filters in a row, side by
    side, or one for each oscillator, with saturation; three LFOs and six free modulation routes; unison of
    up to four voices to a key; and its own chorus or phaser, echo and reverb. Made at twice the sound
    card's rate, with the effects at its own. */
class HyperSynthModule final : public Module
{
public:
    static constexpr int numVoices = 16, numRoutes = 6, numLfos = 3, mostSaws = 9;
    enum Model { classic, hyperSaw, wavetable, grain };
    enum Mode { chords, oneNote, legato };
    enum Routing { serial, parallel, split };
    enum Source { none, lfo1, lfo2, lfo3, filterEnvelope, loudEnvelope, modWheel, touchSource, pressureSource, keySource, numSources };
    enum Target { toPitch, toPitch1, toPitch2, toShape1, toShape2, toLevel2, toCutoffs, toCutoff1, toCutoff2, toResonance, toSaturation, toFormant, toPan, toVolume, numTargets };

    HyperSynthModule();

    std::vector<Page> panel() override;

    void prepareToPlay (double sampleRate, int maxBlock) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    void reset() override; // silence
    void chosen() override; // makes the echo, which is too long to keep in every part

    /** How long each of the delay's choices is, in beats. */
    static double delayBeats (int choice);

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
        std::array<float, 2> phase {};
        std::array<std::array<float, mostSaws>, 2> saws {};
        float subPhase = 0.0f;
        std::array<float, 4> filter1 {};
        std::array<float, 2> filter2 {};
        Contour filterEnv, loudEnv;
        int key = -1;
        juce::uint32 age = 0;
        bool gate = false, sounding = false;
        float note = 60.0f, goal = 60.0f, velocity = 0.8f, pressure = 0.0f;
        float detune = 0.0f, place = 0.0f; // in a unison: how far out of tune, and where
    };
    struct Held { int key = 0, velocity = 0; bool down = false; };

    struct OscParams { Param *model, *semi, *fine, *shape, *width, *saws, *table, *formant, *level; };

    void handle (const juce::MidiMessage&);
    void playKey (int key, int velocity);
    void toNewest (bool pressed);
    void start (Voice&, int key, int velocity, bool again);
    void releaseUnheld();
    void rest (Voice&);
    int stack() const noexcept { return unisonVoices->choiceIndex() + 1; }
    static float offsetOf (int voice, int count) noexcept;
    float random();
    void effects (juce::AudioBuffer<float>&);

    std::array<OscParams, 2> osc;
    Param *subLevel, *subWave, *noiseLevel, *ringLevel;
    Param *type1, *cutoff1, *res1, *type2, *cutoff2, *res2, *routing, *filterEnvAmount, *env2, *keyTrack, *saturation, *filterTouch;
    Param *filterAdsr[4], *loudAdsr[4], *loudTouch;
    std::array<Param*, numLfos> lfoShape, lfoRate, lfoFollow;
    std::array<Param*, numRoutes> routeFrom, routeTo, routeAmount;
    Param *mode, *unisonVoices, *unisonDetune, *unisonWidth, *glide, *bendRange, *volume;
    Param *chorusMode, *chorusRate, *chorusDepth, *chorusMix, *delayTime, *delayFeedback, *delayMix, *pingPong, *reverbSize, *reverbMix;
    const std::vector<Wavetable>& tables;

    // Audio thread
    float rate = 96000.0f; // twice the sound card's
    double baseRate = 48000.0;
    std::array<Voice, numVoices> voices;
    juce::uint32 strikes = 0, seed = 5;
    std::array<Held, 32> held; // oldest first
    int numHeld = 0, playing = chords;
    bool pedal = false;
    float bend = 0.0f, wheel = 0.0f, channelPressure = 0.0f;
    std::array<double, numLfos> lfoTurn {};
    std::array<float, numLfos> lfoValue {}, lfoHeld {}, lfoFrom {};
    static constexpr int numKnobs = 13;
    std::array<float, numKnobs> now {}; // knobs, gliding to where they are set
    bool fresh = true;
    static constexpr int taps = 31;
    std::array<float, taps> kernel {}; // halves the rate again
    std::array<std::array<float, 64>, 2> history {};
    int at = 0, quiet = 0;
    std::array<float, 2> dc {};

    // The effects, at the sound card's rate
    std::array<tools::Line, 2> chorusLines;
    struct Echo { std::array<tools::Line, 2> lines; };
    juce::CriticalSection making; // the message thread makes it, as the device thread may prepare it
    std::unique_ptr<Echo> echo;
    std::atomic<Echo*> liveEcho { nullptr }; // what the audio thread uses, once it is made
    double echoRate = 0.0;
    std::array<std::array<float, 4>, 2> allpass {};
    std::array<float, 2> phaserLast {};
    std::array<tools::OnePole, 2> delayTone;
    double chorusTurn = 0.0;
    tools::Smooth delaySamples;
    juce::Reverb reverb;
    int fxQuiet = 0;
    bool fxClear = true;
};

/** A sound for it, in the units on the panel. Percentages go from 0 to 1 and choices count
    from 0. The rest keep their defaults. */
struct HyperSynthSound
{
    const char *name, *category;
    Module::Settings settings;
};
const std::vector<HyperSynthSound>& hyperSynthSounds();

} // namespace ek
