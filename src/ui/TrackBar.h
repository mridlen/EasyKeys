#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "Controls.h"
#include "../core/BackingTrack.h"

namespace ek
{

/** The backing track: play, jump to any place in its picture, repeat. */
class TrackBar final : public juce::Component, private juce::Timer, private juce::ChangeListener
{
public:
    TrackBar (BackingTrack&, Param& play); // the latter for a button or pedal that plays it
    ~TrackBar() override;

    std::function<void()> onChoose, onRemove;

    void update(); // after another file was chosen
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

    static juce::String clock (double seconds);

private:
    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override { repaint(); } // more of the picture is there

    BackingTrack& track;
    juce::AudioThumbnailCache cache { 1 };
    juce::AudioThumbnail picture;
    juce::File shown;
    StepButton play;
    juce::TextButton back { "Start over" }, loop { "Loop" }, options { "Options" };
    LevelSlider volume;
    juce::Rectangle<int> text, wave, time;
    double dragging = -1.0; // where to, or -1
    double place = -1.0;
};

} // namespace ek
