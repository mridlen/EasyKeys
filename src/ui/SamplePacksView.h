#pragma once

#include "Theme.h"
#include "../library/SamplePacks.h"

namespace ek
{

/** The recordings that can be downloaded, and how far that is. */
class SamplePacksView final : public juce::Component, private juce::Timer
{
public:
    /** The second is called after one has been removed. */
    SamplePacksView (SampleDownloads&, std::function<void()> onRemoved);
    ~SamplePacksView() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    class Row;
    void timerCallback() override;

    SampleDownloads& downloads;
    std::function<void()> onRemoved;
    std::vector<std::unique_ptr<Row>> rows;
    juce::TextButton all;
};

} // namespace ek
