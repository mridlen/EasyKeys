#pragma once

#include "Controls.h"
#include "../app/AudioHost.h"
#include "KeyboardNumbers.h"

namespace ek
{

/** Where each part lies on the keyboard, drawn in line with the keys below, and above that the
    settings of the selected one. */
class SplitView final : public juce::Component, private juce::Timer
{
public:
    /** Positions of keys, in this component's coordinates. */
    struct KeyMap
    {
        std::function<juce::Range<float> (int lowKey, int highKey)> span;
        std::function<int (float x)> keyAt;
    };

    SplitView (Song&, AudioHost&, KeyMap);
    ~SplitView() override;

    std::function<void (Part&)> onSelect, onEdit, onRemove;

    /** With several keyboards, a strip to see the parts of one at a time: those set to play from it
        alone. 0 shows every part. */
    int shownKeyboard() const noexcept { return keyboard; }
    void showKeyboard (int);
    std::function<void (int)> onShowKeyboard;
    std::vector<Part*> partsShown() const;

    void update (Part* selected); // after parts were added, removed or renamed
    void resized() override;

private:
    class Map;
    class Details;
    void timerCallback() override;
    void learn (bool);
    void updateStrip();
    bool hasStrip() const { return ! strip.isEmpty(); }

    Song& song;
    AudioHost& host;
    KeyMap keys;
    Part* selected = nullptr;
    bool isLearning = false;
    int learnedFirst = -1;
    std::unique_ptr<Map> map;
    juce::Viewport view;
    std::unique_ptr<Details> details;
    int keyboard = 0, stripTicks = 0;
    juce::StringArray stripNames;
    juce::OwnedArray<juce::TextButton> strip;
    juce::TextButton numberKeyboards { "Number keyboards..." };
};

} // namespace ek
