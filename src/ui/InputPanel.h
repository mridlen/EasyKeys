#pragma once

#include "Controls.h"
#include "../app/AudioHost.h"

namespace ek
{

/** Beside the effects of an audio input: its name, how strong the signal is, and its level. */
class InputPanel final : public juce::Component, private juce::Timer
{
public:
    InputPanel (Song&, AudioInput&, AudioHost&);

    std::function<void()> onDone, onRename, onMixer;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    Song& song;
    AudioInput& input;
    AudioHost& host;
    juce::TextEditor name;
    Fader fader;
    Knob pan;
    Switch mute;
    juce::TextButton back { "Back to song mixer" };
    float level = 0.0f, highest = 0.0f;
    int sinceHighest = 0;
    bool wasLive = false;
    double delay = 0.0;
    juce::Rectangle<int> meter, advice, about;
};

} // namespace ek
