#pragma once

#include "Controls.h"
#include "../app/AudioHost.h"

namespace ek
{

/** Where each part lies on the keyboard, drawn in line with the keys below, and the mixer. */
class SplitView final : public juce::Component, private juce::Timer
{
public:
    /** Positions of keys, in this component's coordinates. */
    struct KeyMap
    {
        std::function<juce::Range<float> (int lowKey, int highKey)> span;
        std::function<int (float x)> keyAt;
    };

    SplitView (Keysplit&, AudioHost&, KeyMap);
    ~SplitView() override;

    std::function<void (Part&)> onSelect, onEdit, onRemove;

    void update (Part* selected); // after parts were added, removed or renamed
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    class Lane;
    class Strip;
    void timerCallback() override;
    void learn (Part*);

    Keysplit& keysplit;
    AudioHost& host;
    KeyMap keys;
    Part* selected = nullptr;
    Part* learning = nullptr;
    int learnedFirst = -1;
    std::vector<std::unique_ptr<Lane>> lanes;
    std::vector<std::unique_ptr<Strip>> strips;
};

} // namespace ek
