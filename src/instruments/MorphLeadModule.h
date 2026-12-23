#pragma once

#include "../core/Module.h"

namespace ek
{

/** A quick virtual analog for leads, basses and stabs: two oscillators, the second of which can follow the first
    (sync), be bent by it or bend it (FM) and be multiplied by it (ring), a short envelope to sweep them, a filter of five kinds with drive, punchy
    envelopes and unison. The morph moves many knobs at once, each as far as it is set, from the mod wheel, how
    hard a key is struck or pressure, so that one gesture turns a sound into another. Made at twice the sound
    card's rate.

    An impulse is another set of places for some of the knobs, there at the press of a button or a pedal and gone
    again when it is let go. There are seven, as three buttons and what they are together would make. */
class MorphLeadModule final : public Module
{
public:
    static constexpr int numVoices = 12, numMorphs = 12;
    enum Mode { poly, oneNote, legato };
    enum FilterType { low12, low24, high, band, notch };

    MorphLeadModule();

    std::vector<Page> panel() override;

    void prepareToPlay (double sampleRate, int maxBlock) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    void reset() override; // silence

    static constexpr int numImpulses = 7;
    /** What each impulse sets, in the units on the panel. After the sound's own settings; message thread. */
    void setImpulses (const std::vector<Settings>&);
    /** Where impulse n, from 0, puts a parameter; below 0 if it leaves it alone. */
    float impulseValue (int n, const Param&) const;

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
        float phase1 = 0.0f, phase2 = 0.0f, previous2 = 0.0f; // 2 is heard a sample late, so that sync can be smoothed on both sides
        std::array<float, 4> stages {};                         // the filter: four poles, or the first two of them
        Contour filterEnv, loudEnv, modEnv;
        int key = -1;
        juce::uint32 age = 0;
        bool gate = false, sounding = false;
        float note = 60.0f, goal = 60.0f, velocity = 0.8f, pressure = 0.0f;
        float detune = 0.0f, place = 0.0f; // in a unison: how far out of tune, and where
        float since = 0.0f;                // seconds since struck, for a vibrato that comes in late
    };
    struct Held { int key = 0, velocity = 0; bool down = false; };

    void handle (const juce::MidiMessage&);
    void playKey (int key, int velocity);
    void toNewest (bool pressed);
    void start (Voice&, int key, int velocity, bool again);
    void releaseUnheld();
    void rest (Voice&);
    int stack() const noexcept { return unison->isOn() ? 3 : 1; }
    double lfoBeats() const;
    float random();

    Param *wave1, *wave2, *semi2, *fine2, *sync, *keys2, *fm, *mix, *pulseWidth, *noise;
    Param *modAttack, *modDecay, *modAmount, *modTo;
    Param *filterType, *cutoff, *resonance, *filterEnvAmount, *keyTrack, *filterTouch, *drive, *filterAdsr[4], *loudAdsr[4], *loudTouch;
    Param *lfoShape, *lfoRate, *lfoFollow, *lfoAmount, *lfoTo, *vibrato, *vibratoRate, *vibratoDelay;
    Param *mode, *unison, *unisonDetune, *glide, *bendRange, *width, *volume;
    Param *morphFrom, *morphs[numMorphs];
    Param *transpose, *ring, *fmBack;
    Param *impulse, *learnImpulse;

    void saveExtra (juce::XmlElement&) const override;
    void loadExtra (const juce::XmlElement&) override;
    void replacing() override;
    void replaced() override;
    void followImpulse(); // audio thread
    static constexpr int mostParams = 96;
    std::array<std::array<float, mostParams>, numImpulses> impulses {}; // below 0 for what one leaves alone
    std::array<float, mostParams> before {}; // the knobs, as they were without
    int pressed = 0;
    bool wasLearning = false, loading = false;
    mutable juce::SpinLock impulseLock; // the audio thread only ever tries it

    // Audio thread
    float rate = 96000.0f; // twice the sound card's
    std::array<Voice, numVoices> voices;
    juce::uint32 strikes = 0, seed = 11;
    std::array<Held, 32> held; // oldest first
    int numHeld = 0, playing = poly;
    bool pedal = false;
    float bend = 0.0f, wheel = 0.0f, channelPressure = 0.0f;
    double lfoTurn = 0.0, vibratoTurn = 0.0;
    float lfoSmooth = 0.0f, lfoHeld = 0.0f, lfoFrom = 0.0f;
    std::array<float, 8> now {}; // knobs, gliding to where they are set
    bool fresh = true;
    static constexpr int taps = 31;
    std::array<float, taps> kernel {}; // halves the rate again
    std::array<std::array<float, 64>, 2> history {};
    int at = 0, quiet = 0;
    std::array<float, 2> dc {};
};

/** A sound for it, in the units on the panel. Percentages go from 0 to 1 and choices count
    from 0. The rest keep their defaults. */
struct MorphLeadSound
{
    const char *name, *category;
    Module::Settings settings;
};
const std::vector<MorphLeadSound>& morphLeadSounds();

} // namespace ek
