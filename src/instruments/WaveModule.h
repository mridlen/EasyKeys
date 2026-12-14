#pragma once

#include "../core/Module.h"
#include "Wavetables.h"

namespace ek
{

/** Two oscillators that sweep through rows of waves, a sub and noise, a filter that can also
    form vowels, drive before and after it, and four sources of movement. Made at twice the
    sound card's rate. */
class WaveModule final : public Module
{
public:
    static constexpr int numVoices = 8, mostCopies = 7;
    enum Warp { straight, bend, sync, fm };
    enum FilterType { low24, low12, bandpass, highpass, vowel };
    enum Source { lfo1, lfo2, shaper, wheelSource, numSources };
    enum Target { toWave1, toWave2, toWarp, toFilter, toPitch, numTargets };

    WaveModule();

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
    struct Lfo
    {
        float phase = 0.0f, value = 0.0f, random = 0.0f;
    };
    struct Stage
    {
        float a = 0.0f, b = 0.0f;
        struct Out { float low, band, high; };
        Out next (float x, float g, float k);
    };

    /** What moves smoothly from one update to the next. */
    enum { wave1At, wave2At, warp1At, warp2At, level1At, level2At, subAt, noiseAt, step1At, step2At, g1At, g2At, g3At, part1At, part2At, part3At, resonanceAt, driveAt, biteAt, numMoving };
    using Moving = std::array<float, numMoving>;

    struct Voice
    {
        std::array<std::array<float, mostCopies>, 2> phase {};
        std::array<std::array<float, 16>, 2> last {}; // what each oscillator gave, for the other to be bent by
        float subPhase = 0.0f;
        Contour loudContour, shapeContour;
        std::array<Lfo, 2> lfo;
        std::array<std::array<Stage, 3>, 2> stages;
        Moving now {};
        bool fresh = true;
        int key = -1;
        juce::uint32 age = 0;
        bool gate = false, sounding = false;
        float note = 60.0f, goal = 60.0f, velocity = 0.8f, struck = 0.8f;
    };
    struct Held { int key = 0, velocity = 0; bool down = false; };

    /** Settings that can't glide. The sound dips for a moment while they change. */
    struct Setup
    {
        int table[2] {}, warp[2] {}, copies = 1, filter = 0, mode = 0;
        bool operator== (const Setup&) const = default;
    };

    void handle (const juce::MidiMessage&);
    void playKey (int key, int velocity);
    void pickNote (bool pressed);
    void releaseUnheld();
    void start (Voice&, int key, int velocity);
    void rest (Voice&);
    Setup wantedSetup() const;
    void updateContours();
    Moving aim (Voice&, int samples);
    void play (Voice&, const Moving& goal, float* left, float* right, int n); // n at double rate
    float random();

    Param *table[2], *position[2], *warpType[2], *warp[2], *octave[2], *semitone[2], *fine[2], *level[2];
    Param *copies, *detune, *spread, *sub, *noise, *drive;
    Param *filterType, *cutoff, *resonance, *track, *bite;
    Param *loudAdsr[4], *shapeAdsr[4];
    Param *lfoRate[2], *lfoShape[2], *lfoRestart, *amount[numSources][numTargets];
    Param *voiceMode, *glide, *touch, *volume;
    std::array<std::atomic<float>, 2> shown; // where the waves are, for the panel

    // Audio thread
    const std::vector<Wavetable>& tables;
    float rate = 48000.0f;
    std::array<Voice, numVoices> voices;
    Setup setup;
    float dip = 1.0f;
    juce::uint32 strikes = 0, seed = 1;
    float lastNote = 60.0f;
    std::array<Held, 32> held; // oldest first
    int numHeld = 0;
    bool pedal = false;
    float bendBy = 0.0f, wheel = 0.0f, wheelNow = 0.0f;
    std::array<float, mostCopies> ratios {}, lefts {}, rights {};
    static constexpr int taps = 31;
    std::array<float, taps> kernel {}; // halves the rate again
    std::array<std::array<float, 64>, 2> history {};
    int at = 0, quiet = 0;
    std::array<float, 2> dc {};
    juce::SmoothedValue<float> loud;
};

/** A sound for it, in the units on the panel. Percentages go from 0 to 1 and choices count
    from 0. The rest keep their defaults. */
struct WaveSound
{
    const char *name, *category;
    Module::Settings settings;
};
const std::vector<WaveSound>& waveSounds();

} // namespace ek
