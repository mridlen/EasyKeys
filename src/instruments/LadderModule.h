#pragma once

#include "../core/Module.h"

namespace ek
{

/** Three oscillators into a mixer that can be pushed, a ladder filter, two contours and glide.
    It plays one note at a time, one note with four voices on it, or chords. Made at twice the sound card's rate, so that the
    filter can bend the signal without harshness. */
class LadderModule final : public Module
{
public:
    static constexpr int numVoices = 8, unisonVoices = 4;
    enum Mode { oneNote, unison, chords };

    LadderModule();

    std::vector<Page> panel() override;

    void prepareToPlay (double sampleRate, int maxBlock) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    void reset() override; // silence

private:
    struct Oscillator
    {
        float phase = 0.0f, last = 0.0f, drift = 0.0f;
        float sweep = 0.5f; // where the variable wave is, from triangle to a narrow pulse
        int wave = 2, before = 2;
        float changed = 1.0f; // from 0 to 1 while one wave gives way to another
        float next (float step, float fadeStep);
    };

    /** Attack, decay, sustain and release, with the curves of a charging capacitor. */
    struct Contour
    {
        float level = 0.0f;
        bool rising = false;
        float attack = 0.1f, decay = 0.1f, sustain = 1.0f, release = 0.1f; // as steps
        float next (bool gate);
    };

    /** Four stages in a row, with the end fed back to the start. Heard after as many stages as there are poles. */
    struct Ladder
    {
        std::array<float, 4> s {};
        float next (float in, float g, float resonance, int poles = 4);
    };

    /** Two poles of high-pass, ahead of the ladder when they are a pair. */
    struct HighPass
    {
        float a = 0.0f, b = 0.0f;
        float next (float in, float g);
    };

    /** Everything that one note needs. */
    struct Voice
    {
        std::array<Oscillator, 3> oscillators;
        Contour filterContour, loudContour;
        Ladder ladder, second; // the second is heard on the right when the two are side by side
        HighPass highPass;
        int key = -1;
        juce::uint32 age = 0;
        bool gate = false, sounding = false;
        float note = 60.0f, goal = 60.0f, velocity = 0.8f, struck = 0.8f, fedBack = 0.0f;
        float detune = 0.0f, left = 0.7071f, right = 0.7071f;
    };

    struct Held { int key = 0, velocity = 0; bool down = false; };

    void handle (const juce::MidiMessage&);
    void pickNote (bool pressed);     // one note and unison
    void playKey (int key, int velocity); // chords
    void releaseUnheld();
    void start (Voice&, int key, int velocity);
    void rest (Voice&);
    void updateContours();
    void clean();
    float response (float x) const; // of the filter, for the panel

    Param *range[3], *wave[3], *level[3], *tune[3] {}, *follow3;
    Param *noise, *noiseColour, *feedback;
    Param *cutoff, *resonance, *contour, *track, *filterAdsr[4], *loudAdsr[4];
    Param *voiceMode, *spread, *glide, *priority, *retrigger;
    Param *modSource, *lfoRate, *lfoShape, *modPitch, *modFilter, *modBase;
    Param *touch, *drift, *volume;
    // Grown toward the Voyager, at the end so that sounds from before stay as they were
    Param *sync, *fm, *sweep[3], *filterMode, *spacing, *slope, *bus2Source, *bus2To, *bus2Amount;
    enum FilterMode { oneLowPass, twoLowPass, highAndLow };

    // Audio thread
    float rate = 96000.0f; // twice the sound card's
    std::array<Voice, numVoices> voices;
    int mode = oneNote;
    juce::uint32 strikes = 0;
    float lastNote = 60.0f; // where a glide starts
    std::array<Held, 32> held; // oldest first
    int numHeld = 0;
    bool pedal = false;
    float bend = 0.0f, wheel = 0.0f, lfo = 0.0f;
    std::array<float, 3> pink {};
    juce::uint32 seed = 1;
    float held3 = 0.0f; // sample and hold: noise, caught each time the LFO comes round
    std::array<float, 20> now {}; // knobs, gliding to where they are set
    bool fresh = true;
    static constexpr int taps = 31;
    std::array<float, taps> kernel {};   // halves the rate again
    std::array<std::array<float, 64>, 2> history {};
    int at = 0, quiet = 0;
    std::array<float, 2> dc {};
};

/** A sound for it, in the units on the panel. Percentages go from 0 to 1 and choices count
    from 0. The rest keep their defaults. */
struct LadderSound
{
    const char *name, *category;
    std::vector<std::pair<const char*, float>> settings;
};
const std::vector<LadderSound>& ladderSounds();

} // namespace ek
