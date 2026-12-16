#pragma once

#include "../core/Module.h"

namespace ek
{

/** A stack of saws, each a little out of tune with the others and placed across the stereo field,
    for the shimmering leads, pads and stabs of trance and dance music. A second oscillator, a sub
    and noise, a filter with its own envelope, and an LFO that can follow the song's tempo, for
    gates. Made at twice the sound card's rate. */
class SupersawModule final : public Module
{
public:
    static constexpr int numVoices = 8, mostSaws = 9;
    enum Mode { chords, oneNote, legato };

    SupersawModule();

    std::vector<Page> panel() override;

    void prepareToPlay (double sampleRate, int maxBlock) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    void reset() override; // silence

    /** How far each saw is from the note, in semitones, with the detune knob at this position. */
    static float detuneOf (float knob, int saw, int count);

private:
    struct Contour
    {
        float level = 0.0f;
        bool rising = false;
        float attack = 0.1f, decay = 0.1f, sustain = 1.0f, release = 0.1f; // as steps
        float next (bool gate);
    };

    /** Low, band and high pass at once; two in a row make the steeper slope. */
    struct Svf
    {
        float s1 = 0.0f, s2 = 0.0f;
        void run (float x, float g, float k, float& low, float& band, float& high);
    };

    struct Voice
    {
        std::array<float, mostSaws> phase {};
        float phase2 = 0.0f, subPhase = 0.0f;
        Contour filterContour, loudContour;
        std::array<std::array<Svf, 2>, 2> filters; // two stages, for each side
        std::array<float, 2> lowCut {};
        int key = -1;
        juce::uint32 age = 0;
        bool gate = false, sounding = false;
        float note = 60.0f, goal = 60.0f, velocity = 0.8f, struck = 0.8f;
    };
    struct Held { int key = 0, velocity = 0; bool down = false; };

    void handle (const juce::MidiMessage&);
    void playKey (int key, int velocity);
    void pickNote (bool pressed);
    void releaseUnheld();
    void start (Voice&, int key, int velocity);
    void rest (Voice&);
    void updateContours();
    double lfoBeats() const; // its length in beats when it follows the tempo, or 0
    float random();

    Param *saws, *sawWave, *detune, *mix, *width, *freeRun, *lowCut;
    Param *wave2, *octave2, *tune2, *level2, *sub, *noise;
    Param *filterType, *cutoff, *resonance, *envelope, *track, *filterAdsr[4], *loudAdsr[4];
    Param *lfoShape, *lfoRate, *lfoFollow, *lfoPitch, *lfoFilter, *lfoVolume, *modBase;
    Param *voiceMode, *glide, *touch, *volume;

    // Audio thread
    float rate = 96000.0f; // twice the sound card's
    std::array<Voice, numVoices> voices;
    int mode = chords;
    juce::uint32 strikes = 0, seed = 1;
    float lastNote = 60.0f;
    std::array<Held, 32> held; // oldest first
    int numHeld = 0;
    bool pedal = false;
    float bend = 0.0f, wheel = 0.0f;
    double lfoTurn = 0.0;
    float lfoHeld = 0.0f, lfoSmooth = 0.0f;
    std::array<float, 16> now {}; // knobs, gliding to where they are set
    bool fresh = true;
    static constexpr int taps = 31;
    std::array<float, taps> kernel {}; // halves the rate again
    std::array<std::array<float, 64>, 2> history {};
    int at = 0, quiet = 0;
    std::array<float, 2> dc {};
};

/** A sound for it, in the units on the panel. Percentages go from 0 to 1 and choices count
    from 0. The rest keep their defaults. */
struct SupersawSound
{
    const char *name, *category;
    Module::Settings settings;
};
const std::vector<SupersawSound>& supersawSounds();

} // namespace ek
