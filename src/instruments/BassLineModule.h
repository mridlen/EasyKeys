#pragma once

#include "../core/Module.h"

namespace ek
{

/** One saw or square through a squelchy, singing four-pole filter, for the acid lines of house
    and techno. It plays one note at a time: a key pressed while another is held slides to it,
    and a key struck hard is accented, louder and brighter, with accents in a row building up
    the way the classic bass line machines do. Made at twice the sound card's rate. */
class BassLineModule final : public Module
{
public:
    BassLineModule();

    std::vector<Page> panel() override;

    void prepareToPlay (double sampleRate, int maxBlock) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    void reset() override; // silence

private:
    struct Held { int key = 0, velocity = 0; bool down = false; };

    void handle (const juce::MidiMessage&);
    void toNewest (bool pressed); // follows the newest key held
    void strike (int key, int velocity, bool slides);

    Param *wave, *tune, *octave, *cutoff, *resonance, *envMod, *decay, *accent, *accentFrom, *slideTime,
          *loudDecay, *drive, *sub, *volume;

    // Audio thread
    float rate = 96000.0f; // twice the sound card's
    std::array<Held, 32> held; // oldest first
    int numHeld = 0;
    bool pedal = false, gate = false, sounding = false, accented = false;
    float note = 36.0f, goal = 36.0f, bend = 0.0f, wheel = 0.0f;
    float phase = 0.0f, subPhase = 0.0f;
    float filterEnv = 0.0f, loud = 0.0f, loudGoal = 0.0f, accentEnv = 0.0f, sweep = 0.0f, accentNow = 0.0f;
    std::array<float, 4> stages {};
    float dc = 0.0f, dcOut = 0.0f;
    std::array<float, 8> now {}; // knobs, gliding to where they are set
    bool fresh = true;
    static constexpr int taps = 31;
    std::array<float, taps> kernel {}; // halves the rate again
    std::array<float, 64> history {};
    int at = 0, quiet = 0;
};

/** A sound for it, in the units on the panel. Percentages go from 0 to 1 and choices count
    from 0. The rest keep their defaults. */
struct BassLineSound
{
    const char *name, *category;
    Module::Settings settings;
};
const std::vector<BassLineSound>& bassLineSounds();

} // namespace ek
