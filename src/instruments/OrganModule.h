#pragma once

#include "../core/Module.h"
#include "../effects/Rotary.h"

namespace ek
{

/** An electromechanical organ: 91 wheels that never stop turning, nine drawbars that mix them
    for every key, a percussion, a vibrato scanner, a preamp that can be driven, and a rotary
    speaker. */
class OrganModule final : public Module
{
public:
    static constexpr int numWheels = 91, numBars = 9;

    OrganModule();

    std::vector<Page> panel() override;

    void setDrawbars (const juce::String& nineDigits); // as organists write them, such as 888000000
    juce::String drawbars() const;

    void prepareToPlay (double sampleRate, int maxBlock) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    void reset() override; // silence

    static double wheelHz (int wheel);
    static int wheelFor (int key, int bar); // out of range notes come back an octave nearer

private:
    struct Key
    {
        bool down = false, pedalled = false, ringing = false;
        int closed = 0;                        // a bit for each contact
        std::array<juce::int16, numBars> wait {}; // samples until the contact follows the key
    };
    struct Wheel
    {
        double ratio = 0.0;             // turns for each second at normal speed
        float gain = 0.0f, goal = 0.0f;
        float c = 1.0f, s = 0.0f;       // where it is, while it is heard
        bool heard = false;
    };

    void handle (const juce::MidiMessage&);
    void noteOff (Key&);
    void moveContacts (int samples);
    void turnWheels (float* to, int n);

    std::array<Param*, numBars> bars {};
    Param *percussion, *percHarmonic, *percLevel, *percDecay, *vibrato, *click, *leakage, *drive, *volume;
    Param *speaker, *pedalUse, *balance, *width, *inertia;

    // Audio thread
    float rate = 48000.0f;
    std::array<Key, 128> keys;
    std::array<Wheel, numWheels> wheels;
    double seconds = 0.0;          // how long the wheels have turned, at normal speed
    float bend = 1.0f;
    bool pedal = false, pedalFlip = false, wheelUp = false;
    float struck = 0.0f;           // what is left of the percussion
    juce::uint32 seed = 1;
    std::array<float, 1024> line {}; // vibrato
    int at = 0;
    float sway = 0.0f, depth = 0.0f, straight = 1.0f, swayed = 0.0f;
    float push = 1.0f, dc = 0.0f, dcIn = 0.0f, swell = 1.0f, swellGoal = 1.0f;
    juce::SmoothedValue<float> loud, cabinet;
    RotarySpeaker rotary;
    juce::AudioBuffer<float> spun;
};

/** A sound for it. Settings are normalised; the rest keep their defaults. */
struct OrganSound
{
    const char *name, *drawbars;
    std::vector<std::pair<const char*, float>> settings;
};
const std::vector<OrganSound>& organSounds();

} // namespace ek
