#pragma once

#include "Controls.h"
#include "../app/AudioHost.h"

namespace ek
{

/** What is playing, large enough to read from a standing position, and the master section. */
class TopBar final : public juce::Component, private juce::Timer
{
public:
    TopBar (AudioHost&, Param& songVolume, Param& record);

    std::function<void (int)> onStep; // -1 previous, +1 next
    std::function<void()> onInputs; // switch them on or off
    std::function<void()> onSave, onAudioSettings, onCredits, onLearn, onRecord, onRecordMenu;
    std::function<void()> onKeyboards; // the keyboards' names, clicked: their list
    std::function<void()> onLoad; // the latency and load figure, clicked: what the computer is doing
    juce::Component& recordMenuButton() { return recordMenu; }

    void setSound (juce::String name, juce::String category, bool edited);
    juce::Component& saveButton() { return save; }
    juce::Component& settingsButton() { return settings; } // in a DAW, for the size of the window
    void showInputs (bool any, bool live);
    void setProblem (juce::String); // shown in place of the status; empty clears it
    void showLearning (bool on) { learn.setToggleState (on, juce::dontSendNotification); }
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    juce::Rectangle<int> keyboardsButton() const; // empty when it can't be clicked
    juce::Rectangle<int> loadButton() const; // likewise

private:
    void timerCallback() override;

    AudioHost& host;
    StepButton record;
    juce::TextButton recordMenu { juce::String::fromUTF8 ("\xe2\x96\xbe") };
    int savedShown = 0, lastFinished = 0; // ticks the button still says "Saved"
    juce::TextButton previous { "<" }, next { ">" }, save { "Save" }, settings { "Settings" }, panic { "Panic" }, credits { "Credits" }, learn { "MIDI learn" }, inputs;
    LevelSlider volume, songVolume;
    juce::String name, category, problem, keyboards;
    bool edited = false, activity = false, inputsLive = false, overKeyboards = false, overLoad = false;
    float levels[2] {};
    double cpu = 0.0;
    int lastMidi = 0, ticks = 0;
    juce::Rectangle<int> nameArea, statusArea, meterArea;
};

} // namespace ek
