#pragma once

#include "Controls.h"
#include "../app/AudioHost.h"
#include "../core/SystemUse.h"

namespace ek
{

/** What the computer is doing while EasyKeys plays: each core, the audio's own load and dropouts, and the processes
    EasyKeys has started. Opened by clicking the load figure at the top; it measures only while it is open, four
    times a second, on the message thread, and shows what that costs. */
class PerformanceView final : public juce::Component, private juce::Timer
{
public:
    explicit PerformanceView (AudioHost&);
    ~PerformanceView() override;

    /** Opens it, or closes it when it is open. */
    static void toggle (AudioHost&, juce::Component* around);

    void paint (juce::Graphics&) override;

    static int heightFor (int cores);
    static constexpr int historyLength = 60; // fifteen seconds

    /** For the tests: one more sample, as the timer takes. */
    void sampleNow() { timerCallback(); }
    const SystemUse& use() const noexcept { return system; }

private:
    void timerCallback() override;

    AudioHost& host;
    SystemUse system;
    std::vector<std::vector<float>> history; // a row a core
    float load = 0.0f, loadPeak = 0.0f;
    int dropoutsAtStart = -1, dropoutsNow = -1;
    double costMs = 0.0; // a sample and its painting, smoothed
    double paintMs = 0.0;
};

} // namespace ek
