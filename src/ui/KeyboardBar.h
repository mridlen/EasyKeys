#pragma once

#include "Theme.h"
#include "../app/AudioHost.h"

namespace ek
{

/** All 88 keys, with pitch and modulation wheels that follow the real ones. */
class KeyboardBar final : public juce::Component, private juce::Timer
{
public:
    explicit KeyboardBar (AudioHost&);
    ~KeyboardBar() override;
    void paint (juce::Graphics&) override;
    void resized() override;

    /** Lets the computer keyboard play notes. */
    void takeFocus();

private:
    class Keys;
    class Wheel;
    void timerCallback() override;

    AudioHost& host;
    std::unique_ptr<Wheel> pitch, mod;
    std::unique_ptr<Keys> keys;
    juce::Rectangle<int> pedal;
    bool shownSustain = false;
};

} // namespace ek
