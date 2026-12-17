#pragma once

#include "Controls.h"
#include "../core/Song.h"
#include "../core/MidiClock.h"
#include "../app/AudioHost.h"

namespace ek
{

/** The song's tempo, its bars and the click, in a box that opens from the tempo button. And MIDI
    clock: where it is sent, whether one that comes in is followed, and Start and Stop. */
class TempoView final : public juce::Component, private juce::Timer
{
public:
    /** With a host in a DAW, it offers to follow the DAW's tempo and transport instead. */
    TempoView (Song&, MidiClock&, std::function<void()> onTap, std::function<void()> onClockChosen, AudioHost* inDaw = nullptr);
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void showClockMenu();

    Song& song;
    MidiClock& clock;
    AudioHost* daw;
    std::function<void()> onClockChosen;
    Knob tempo, volume;
    Selector beats;
    Switch click;
    juce::TextButton tap { "Tap" }, start { "Start" }, clockMenu { "MIDI clock" }, followDaw { "Follow the DAW" };
    juce::String clockText;
};

} // namespace ek
