#pragma once

#include "../core/Module.h"
#include "HalfBand.h"
#include "../effects/EffectTools.h"
#include "Wavetables.h"

namespace ek
{

/** The big virtual analog of trance and dance music: two oscillators that can each be a classic saw or pulse,
    a stack of up to nine detuned saws, a sweep through a wavetable or a pulse made of two, grains of one that
    sing with a resonance of their own, or vowels; the second can follow the first in sync or be bent by it (FM);
    a third oscillator, a sub oscillator, noise and ring modulation; two filters in a row, side by side, or one
    for each oscillator, with six kinds of saturation; envelopes whose sustain can slope, two more envelopes,
    three LFOs and eighteen free modulation routes, each of which a second source can bring in; unison of up to eight voices to a key; and its own drive,
    EQ, chorus, phaser or flanger, echo and reverb. Made at twice the sound card's rate, with the effects at its own. */
class HyperSynthModule final : public Module
{
public:
    static constexpr int numVoices = 16, numRoutes = 18, numLfos = 3, mostSaws = 9, mostUnison = 8;
    enum Model { classic, hyperSaw, wavetable, grain, wavePulse, grains, vowels };
    enum Mode { chords, oneNote, legato };
    enum Routing { serial, parallel, split };
    enum Source { none, lfo1, lfo2, lfo3, filterEnvelope, loudEnvelope, modWheel, touchSource, pressureSource, keySource, env3Source, env4Source, randomSource, bendSource, lfo1Up, lfo2Up, lfo3Up, numSources };
    enum Target { toPitch, toPitch1, toPitch2, toShape1, toShape2, toLevel2, toCutoffs, toCutoff1, toCutoff2, toResonance, toSaturation, toFormant, toPan, toVolume,
                  toLevel1, toLevel3, toNoise, toFm, toWidth1, toWidth2, toPitch3,
                  toSub, toRing, toOscillators, toFilterEnv, toFilterEnv2,
                  // From here on they are looked at once for each block of sound, and as a note starts
                  toFilterAttack, toFilterDecay, toFilterRelease, toLoudAttack, toLoudDecay, toLoudRelease,
                  // And those from here on are not of one voice: the newest note's touch, key and envelopes count
                  toLfo1Speed, toLfo2Speed, toLfo3Speed, toDetune, toDrive, toChorus, toEcho, toReverb, numTargets };
    static constexpr int firstSlow = toFilterAttack, firstShared = toLfo1Speed;
    enum DriveKind { warmDrive, hardDrive, foldDrive, rectifyDrive, bitsDrive, rateDrive, lowDrive, highDrive };
    enum Third { thirdOff, thirdSaw, thirdPulse, thirdSine, thirdTriangle };
    enum Shaper { softShaper, hardShaper, foldShaper, rectifier, fewerBits, lowerRate };
    enum Lateness { chorusOff, chorusOn, phaserOn, flangerOn };

    HyperSynthModule();

    std::vector<Page> panel() override;

    void prepareToPlay (double sampleRate, int maxBlock) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    void reset() override; // silence
    void chosen() override; // makes the echo, which is too long to keep in every part
    void saveExtra (juce::XmlElement&) const override;
    void loadExtra (const juce::XmlElement&) override;

    /** How long each of the delay's choices is, in beats. */
    static double delayBeats (int choice);

    /** Lists that have grown, and how long they were in the first and the second version of what is saved: a state saved then keeps its choices. */
    struct Grown { juce::String id; int first, second; };
    static const std::vector<Grown>& grownLists();

private:
    struct Contour
    {
        float level = 0.0f;
        bool rising = false;
        float attack = 0.1f, decay = 0.1f, sustain = 1.0f, release = 0.1f; // as steps
        float slope = 0.0f, shift = 0.0f; // how fast the sustain moves, and how far it has
        float next (bool gate);
    };

    struct Voice
    {
        std::array<float, 2> phase {};
        std::array<std::array<float, mostSaws>, 2> saws {};
        float subPhase = 0.0f;
        std::array<float, 4> filter1 {};
        std::array<float, 2> filter2 {};
        Contour filterEnv, loudEnv, env3, env4;
        float thirdPhase = 0.0f, chance = 0.0f; // the third oscillator; a number for each note
        float heldSample = 0.0f, sinceHeld = 0.0f; // for the saturation that lowers the rate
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
    void applyEffects (juce::AudioBuffer<float>&, const std::array<float, 4>& moved);
    void findRoutes();
    std::array<float, numSources> sourcesOf (const Voice&) const;
    float moved (const Voice&, int slowTarget) const;
    void setTimes (Voice&);
    bool isMoved (int slowTarget) const noexcept;

    std::array<OscParams, 2> osc;
    Param *subLevel, *subWave, *noiseLevel, *ringLevel, *sync, *fm, *thirdWave, *thirdSemi, *thirdFine, *thirdLevel;
    Param *type1, *cutoff1, *res1, *type2, *cutoff2, *res2, *routing, *filterEnvAmount, *env2, *keyTrack, *saturation, *filterTouch;
    Param *filterAdsr[4], *loudAdsr[4], *loudTouch, *shaper, *filterSlope, *loudSlope, *env3Adsr[4], *env4Adsr[4];
    std::array<Param*, numLfos> lfoShape, lfoRate, lfoFollow;
    std::array<Param*, numRoutes> routeFrom, routeVia, routeTo, routeAmount;
    Param *mode, *unisonVoices, *unisonDetune, *unisonWidth, *glide, *bendRange, *volume;
    Param *chorusMode, *chorusRate, *chorusDepth, *chorusMix, *delayTime, *delayFeedback, *delayMix, *pingPong, *reverbSize, *reverbMix;
    Param *drive, *driveType, *eqLow, *eqMid, *eqMidHz, *eqHigh;
    const std::vector<Wavetable>& tables;

    // Audio thread
    float rate = 96000.0f; // twice the sound card's
    double baseRate = 48000.0;
    std::array<Voice, numVoices> voices;
    struct Route { int from, via, to; float amount; };
    std::array<Route, numRoutes> quickRoutes {}, slowRoutes {}; // those in use
    int numQuick = 0, numSlow = 0;
    bool usesEnv3 = false, usesEnv4 = false;
    juce::uint32 strikes = 0, seed = 5, noteSeed = 7;
    std::array<Held, 32> held; // oldest first
    int numHeld = 0, playing = chords;
    bool pedal = false;
    float bend = 0.0f, wheel = 0.0f, channelPressure = 0.0f;
    std::array<double, numLfos> lfoTurn {};
    std::array<float, numLfos> lfoValue {}, lfoHeld {}, lfoFrom {};
    static constexpr int numKnobs = 13;
    std::array<float, numKnobs> now {}; // knobs, gliding to where they are set
    bool fresh = true;
    static constexpr int taps = HalfBand::taps; // halves the rate again
    std::array<HalfBand::History, 2> history {};
    int at = 0;
    Silence quiet;
    std::array<float, 2> dc {};

    // The effects, at the sound card's rate
    std::array<tools::Line, 2> chorusLines;
    struct Echo { std::array<tools::Line, 2> lines; };
    juce::CriticalSection making; // the message thread makes it, as the device thread may prepare it
    std::unique_ptr<Echo> echo;
    std::atomic<Echo*> liveEcho { nullptr }; // what the audio thread uses, once it is made
    double echoRate = 0.0;
    std::array<std::array<float, 4>, 2> allpass {};
    std::array<float, 2> phaserLast {}, flangerLast {};
    std::array<std::array<juce::IIRFilter, 3>, 2> eq; // low shelf, middle, high shelf
    std::array<float, 4> eqSet { -1.0f, -1.0f, -1.0f, -1.0f };
    double eqRate = 0.0;
    std::array<tools::OnePole, 2> delayTone;
    double chorusTurn = 0.0;
    tools::Smooth delaySamples;
    juce::Reverb reverb;
    Silence fxQuiet;
    bool fxClear = true;
    std::array<float, 4> fxMoved {}; // what the routes add to the drive, the chorus, the echo and the reverb
    std::array<float, 2> driveLow {}, driveHeld {};
    float driveSince = 0.0f;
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
