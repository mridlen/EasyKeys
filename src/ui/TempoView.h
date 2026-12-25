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
    std::function<int()> tapsNow; // how many there have been, to show it
    juce::Button& firstBeatButton() { return firstBeat; } // for tests
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void showClockMenu();
    void showFirstBeatMenu();
    void setSteps(); // of the tempo

    Song& song;
    MidiClock& clock;
    AudioHost* daw;
    std::function<void()> onClockChosen;
    Knob tempo, volume;
    Selector beats;
    Switch click, decimal;
    ParamWatcher decimalWatcher;
    juce::TextButton tap { "Tap" }, start { "Start" }, clockMenu { "MIDI clock" }, followDaw { "Follow the DAW" }, firstBeat;
    juce::String clockText;
};

} // namespace ek
