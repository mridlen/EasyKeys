#pragma once

#include "PitchTracker.h"

namespace ek
{

/** The distortion pedals' circuits. Only ever added to at the end. */
const juce::StringArray& stompModels();
/** What a circuit's clipping does to a sample, for the tests. */
float stompShape (int model, float x);

/** dB that bring a guitar back to how loud it came in, for each circuit at a drive of 0, 50 and 100%: measured. */
inline std::array<std::array<float, 3>, 10> stompEven { {
    { -0.3f, -7.3f, -11.5f },
    { -1.9f, -9.2f, -13.1f },
    { -4.6f, -9.3f, -9.5f },
    { -11.5f, -14.7f, -14.8f },
    { -9.5f, -11.0f, -11.2f },
    { -6.1f, -13.8f, -14.2f },
    { -9.8f, -10.7f, -10.8f },
    { -2.4f, -3.5f, 3.2f },
    { 5.6f, -3.4f, -10.1f },
    { -10.9f, -13.6f, -13.7f } } };

/** Shows the note that is played, and how far off it is. */
class Tuner final : public Module
{
public:
    Tuner();
    std::vector<Page> panel() override;
    void prepareToPlay (double, int) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    PitchTracker::Heard hear() const { return tracker.hear(); }
    float reference() const { return a4->natural(); }

private:
    Param *mute, *a4;
    PitchTracker tracker;
    tools::Smooth quiet;
};

void drawTuner (juce::Graphics&, juce::Rectangle<float>, PitchTracker::Heard, float a4, bool isOn);

} // namespace ek
