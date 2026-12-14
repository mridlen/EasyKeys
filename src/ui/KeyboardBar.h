#pragma once

#include "Controls.h"
#include "../app/AudioHost.h"

namespace ek
{

/** All 88 keys, with pitch and modulation wheels that follow the real ones. */
class KeyboardBar final : public juce::Component, private juce::Timer
{
public:
    KeyboardBar (AudioHost&, Song&);
    ~KeyboardBar() override;
    void paint (juce::Graphics&) override;
    void resized() override;

    /** Lets the computer keyboard play notes. */
    void takeFocus();

    void updateParts(); // after parts were added or removed

    // Key positions, in this component's coordinates
    juce::Range<float> keySpan (int lowKey, int highKey) const;
    int keyAt (float x) const;

private:
    class Keys;
    class Wheel;
    void timerCallback() override;

    AudioHost& host;
    Song& song;
    std::unique_ptr<ParamWatcher> watcher;
    std::unique_ptr<Wheel> pitch, mod;
    std::unique_ptr<Keys> keys;
    juce::Rectangle<int> pedal, zones;
    std::vector<int> rows; // of each part
    int numRows = 0;
    bool shownSustain = false;
};

} // namespace ek
