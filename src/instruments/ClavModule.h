#pragma once

#include "../core/Module.h"

namespace ek
{

/** A keyboard of struck steel strings with pickups, as in a clavinet. Each key has a string of
    its own: the hammer presses it against an anvil, and it sounds for as long as it is held
    there. Two pickups hear it at different places, and switches choose what is let through. */
class ClavModule final : public Module
{
public:
    static constexpr int lowest = 21, numStrings = 88, numTones = 4;

    ClavModule();

    std::vector<Page> panel() override;

    void prepareToPlay (double sampleRate, int maxBlock) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    void reset() override; // silence

private:
    /** One wave that travels to the bridge and back. What a pickup hears is the wave passing on
        its way there, less the same wave on its way back. */
    struct String
    {
        std::vector<float> wave;
        int mask = 0, at = 0;
        float period = 100.0f;          // in samples, without the pitch wheel
        float level = 1.0f;
        float neck = 0.3f, bridge = 0.1f; // where the pickups are, from the bridge
        bool sounding = false, down = false, pedalled = false;
        float damped = 1.0f;            // 0 while the key is held, 1 once the yarn has stopped it
        float delay = 0.0f, dull = 0.0f, keep = 0.0f, delayGoal = 0.0f; // for how it is damped at the moment
        float smooth = 0.0f, stiff[4] {};
        float hit = 0.0f, hitStep = 0.0f, hitSize = 0.0f; // the hammer, from 1 to 0
        float struck = 0.0f;
        int quiet = 0;
    };

    /** A filter with low, band and high outputs. */
    struct Filter
    {
        float g = 0.1f, k = 1.4f, a = 0.0f, b = 0.0f;
        struct Out { float low, band, high; };
        Out next (float x);
    };

    void handle (const juce::MidiMessage&);
    void strike (String&, float velocity);
    void letGo (String&);
    void tune (String&, bool jump);
    void play (String&, float* neck, float* bridge, int n);
    float noise();
    float response (float hz) const; // for the panel

    Param *pickups, *tones[numTones], *mute, *decay, *hammer, *touch, *keyNoise, *growl, *age, *volume;

    // Audio thread
    float rate = 48000.0f;
    std::array<String, numStrings> strings;
    std::array<Filter, numTones> filters;
    std::array<float, numTones + 1> toneGain {}; // the last is for all switches off
    float neckGain = 0.0f, bridgeGain = 0.0f, bend = 1.0f, muting = 0.0f, length = 1.0f, worn = 0.0f, push = 1.0f;
    bool bent = false; // the pitch wheel has moved, which every string has to follow
    float dc = 0.0f;
    bool pedal = false;
    juce::uint32 seed = 1;
    juce::SmoothedValue<float> loud;
};

/** A sound for it. Settings are normalised; the rest keep their defaults. */
struct ClavSound
{
    const char* name;
    std::vector<std::pair<const char*, float>> settings;
};
const std::vector<ClavSound>& clavSounds();

} // namespace ek
