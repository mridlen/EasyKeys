#pragma once

#include "Controls.h"
#include "../app/AudioHost.h"

namespace ek
{

/** A channel for each sound of the keysplit. They keep their size however many there are, and
    scroll sideways. */
class PartMixer final : public juce::Component, private juce::Timer
{
public:
    PartMixer (Song&, AudioHost&);
    ~PartMixer() override;

    std::function<void (Part&)> onSelect, onEdit, onRemove;

    void update (Part* selected); // after parts were added, removed or renamed
    void resized() override;

private:
    class Strip;
    void timerCallback() override;
    void bringIntoView (const Strip&);

    Song& song;
    AudioHost& host;
    Part* selected = nullptr;
    juce::Component row;
    juce::Viewport view;
    std::vector<std::unique_ptr<Strip>> strips;
};

} // namespace ek
