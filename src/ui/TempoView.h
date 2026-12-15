#pragma once

#include "Controls.h"
#include "../core/Song.h"
#include "../core/MidiClock.h"

namespace ek
{

/** The song's tempo, its bars and the click, in a box that opens from the tempo button. And MIDI
    clock: where it is sent, whether one that comes in is followed, and Start and Stop. */
class TempoView final : public juce::Component, private juce::Timer
{
public:
    TempoView (Song&, MidiClock&, std::function<void()> onTap, std::function<void()> onClockChosen);
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void showClockMenu();

    Song& song;
    MidiClock& clock;
    std::function<void()> onClockChosen;
    Knob tempo, volume;
    Selector beats;
    Switch click;
    juce::TextButton tap { "Tap" }, start { "Start" }, clockMenu { "MIDI clock" };
    juce::String clockText;
};

} // namespace ek
