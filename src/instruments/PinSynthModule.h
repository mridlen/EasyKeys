#pragma once

#include "../core/Module.h"

namespace ek
{

/** A synth patched on a pin board, after the small British studio synths of around 1970: every source down the side,
    every destination across, and a pin with a level wherever one should go into the other. Three oscillators (the
    third slows down to sweep the others), noise that can be darker or brighter, a ring modulator, a filter that
    sings on its own when pushed, a trapezoid envelope that can repeat by itself, a joystick for two hands' worth
    of control in one, and a spring that can be fed back into the board. Made at twice the sound card's rate. */
class PinSynthModule final : public Module
{
public:
    static constexpr int numVoices = 4;
    enum Mode { chords, oneNote, legato };
    enum Row { osc1Sine, osc1Ramp, osc2Square, osc2Triangle, osc3Square, osc3Triangle, noise, ring, filter, trapezoid, envelope,
               spring, stickX, stickY, keys, touch, wheel, numRows };
    enum Column { out1, out2, pitch1, pitch2, pitch3, ringA, ringB, filterIn, cutoffIn, envelopeIn, springIn, level, trigger, numColumns };
    static const juce::StringArray& rowNames();    // as on the board
    static const juce::StringArray& columnNames();
    /** The id of the pin from a row into a column, such as "osc1RampToFilter". */
    static juce::String pinId (int row, int column);

    PinSynthModule();

    std::vector<Page> panel() override;
    bool isBusy() const noexcept override { return busy.load (std::memory_order_relaxed); }

    void prepareToPlay (double sampleRate, int maxBlock) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    void reset() override; // silence

    /** The pins placed, in words, one to a line: "Osc 1 ramp to Filter (80%)". For tests. */
    juce::StringArray pins() const;

private:
    struct Trapezoid
    {
        enum Stage { idle, attack, on, decay, off };
        Stage stage = idle;
        float level = 0.0f, waited = 0.0f;
        void start() { stage = attack; waited = 0.0f; }
    };

    struct Voice
    {
        std::array<float, numRows> out {}; // what each row gives now
        std::array<float, 3> phase {};
        std::array<float, 4> stages {};
        Trapezoid trap;
        float dark = 0.0f, lastTrigger = 0.0f;
        int key = -1;
        juce::uint32 age = 0;
        bool gate = false, sounding = false;
        float note = 60.0f, goal = 60.0f, velocity = 0.8f;
        float fade = 0.0f; // the outputs, opened by the keys
    };
    struct Held { int key = 0, velocity = 0; bool down = false; };
    struct Osc { Param *semi, *fine, *shape, *keys; };

    void handle (const juce::MidiMessage&);
    void playKey (int key, int velocity);
    void toNewest (bool pressed);
    void start (Voice&, int key, int velocity, bool again);
    void releaseUnheld();
    void rest (Voice&);
    float random();
    float springStep (float in);

    std::array<std::array<Param*, numColumns>, numRows> pin {};
    std::array<Osc, 3> osc;
    Param *slow, *noiseColour, *cutoff, *resonance, *keyFollow;
    Param *trapAttack, *trapOn, *trapDecay, *trapOff, *trapHeld;
    Param *stickXParam, *stickYParam, *springTime, *springTone;
    Param *mode, *drone, *glide, *bendRange, *release, *volume;

    // Audio thread
    float rate = 96000.0f; // twice the sound card's
    std::array<Voice, numVoices> voices;
    juce::uint32 strikes = 0, seed = 7;
    std::array<Held, 32> held; // oldest first
    int numHeld = 0, playing = chords;
    bool pedal = false;
    float bend = 0.0f, wheelNow = 0.0f;
    std::array<float, 4> now {}; // cutoff, resonance, stick x and y, gliding to where they are set
    bool fresh = true;
    std::atomic<bool> busy { false };
    static constexpr int taps = 31;
    std::array<float, taps> kernel {}; // halves the rate again
    std::array<std::array<float, 64>, 2> history {};
    int at = 0, quiet = 0;
    std::array<float, 2> dc {};

    // The spring: shared by every voice, its output a row of the board
    std::vector<float> springLine;
    int springAt = 0;
    std::array<float, 6> chirp {}; // allpasses, that make it twang
    float springOut = 0.0f, springDamp = 0.0f, springFeed = 0.0f;
};

/** A sound for it, in the units on the panel. Percentages go from 0 to 1 and choices count
    from 0. The rest keep their defaults, so a sound lists every pin it places and the default
    pins it pulls out (as 0). */
struct PinSynthSound
{
    const char *name, *category;
    Module::Settings settings;
};
const std::vector<PinSynthSound>& pinSynthSounds();

} // namespace ek
