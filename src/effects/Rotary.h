#pragma once

#include "../core/Module.h"

namespace ek
{

/** A cabinet with a spinning horn for the highs and a spinning drum for the lows, heard by two
    microphones. Both take a while to change speed, the drum much longer than the horn. Used by
    the organ, and on its own as an effect. */
class RotarySpeaker
{
public:
    enum class Speed { stopped, slow, fast };
    struct Settings
    {
        Speed speed = Speed::slow;
        float balance = 0.5f; // 0 is only the drum, 1 only the horn
        float width = 0.7f;   // how far apart the microphones are
        float inertia = 1.0f; // longer to change speed above 1
    };

    /** The other speed, which is what a wheel or pedal switches to. */
    static Speed other (Speed s) { return s == Speed::fast ? Speed::slow : Speed::fast; }

    void prepare (double sampleRate, Speed);
    void reset(); // silence; the rotors spin on
    void process (float* left, float* right, int n, const Settings&); // plays the two together

    /** The rotors as they are now, for a panel. */
    void draw (juce::Graphics&, juce::Rectangle<float>, juce::Colour) const;
    float hornSpeed() const { return shownSpeed; } // turns in a second

private:
    static constexpr int chunk = 16, mask = 2047;

    /** Splits highs from lows. */
    struct Filter
    {
        float s1 = 0, s2 = 0;
        void run (float in, float g, float& low, float& high);
    };
    struct Path { float delay = 0, level = 0, shine = 0, dull = 0; }; // from a rotor to a microphone

    float rate = 48000.0f, cross = 0.1f;
    Filter split, lows, highs;
    std::array<float, 2048> hornLine {}, drumLine {};
    int at = 0;
    std::array<std::array<Path, 2>, 2> horn {}; // by microphone: straight, and off the cabinet's wall
    std::array<Path, 2> drum {};
    float hornTurns = 0.0f, drumTurns = 0.3f, hornHz = 0.0f, drumHz = 0.0f; // where they are and how fast they go
    float hornLevel = 1.0f, drumLevel = 1.0f, top = 0.0f;
    bool fresh = true;
    std::atomic<float> shownHorn { 0.0f }, shownDrum { 0.3f }, shownSpeed { 0.0f };
};

std::unique_ptr<Module> createRotary();

} // namespace ek
