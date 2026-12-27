#pragma once

#include "Controls.h"
#include "../core/Song.h"
#include "../core/MidiClock.h"
#include "../app/AudioHost.h"

namespace ek
{

/** The song's tempo, its bars and the click, in a box that opens from the tempo button. And MIDI
    clock: where it is sent, and whether one that comes in is followed. */
class TempoView final : public juce::Component, private juce::Timer
{
public:
    /** tap: for a pedal that taps, or a button of the keyboard. With a host in a DAW, it offers to follow the DAW's tempo and transport instead. */
    TempoView (Song&, MidiClock&, Param& tap, std::function<void()> onTap, std::function<void()> onClockChosen, AudioHost* inDaw = nullptr);
    std::function<int()> tapsNow; // how many there have been, to show it
    void type (const juce::String&); // a tempo, as in the field; tenths switch "Decimal BPM" on
    juce::Button& firstBeatButton() { return firstBeat; } // for tests
    juce::Button& tapButton() { return tap; }
    juce::Label& field() { return bpm; }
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
    juce::Label bpm; // the tempo, to type over
    StepButton tap;
    juce::TextButton clockMenu { "MIDI clock" }, followDaw { "Follow the DAW" }, firstBeat;
    juce::String clockText;
};

} // namespace ek
