#pragma once

#include "Controls.h"
#include "../core/Song.h"

namespace ek
{

/** Beside the effects on the whole song: how loud it is, and what goes through them. */
class MixPanel final : public juce::Component, private juce::Timer
{
public:
    explicit MixPanel (Song&);
    std::function<void()> onMixer;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override { fader.showLevel (song.takePeak()); }

    Song& song;
    Fader fader;
    juce::TextButton back { "Back to song mixer" };
    juce::Rectangle<int> about;
};

/** Where an effect's settings would be, while none is chosen. */
class MixIntro final : public juce::Component
{
public:
    void paint (juce::Graphics&) override;
};

} // namespace ek
