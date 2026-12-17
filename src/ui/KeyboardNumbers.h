#pragma once

#include "Controls.h"
#include "../app/AudioHost.h"

namespace ek
{

/** The number of each keyboard, which parts choose to play from: chosen from a list, or by playing
    a key on each in turn. Each row is a keyboard that is plugged in, or one that has a number and
    isn't. In the Audio settings, and opened from the keysplit page. */
class KeyboardNumbers final : public juce::Component, private juce::Timer
{
public:
    static constexpr int rowHeight = 34, maxRows = keyboards::count;

    explicit KeyboardNumbers (AudioHost&);

    static int heightFor (int count) { return 64 + rowHeight * juce::jmax (1, count); }
    int count() const { return juce::jmax (1, (int) shown.size()); }
    std::function<void()> onCountChanged, onChanged;

    /** In a window of its own. */
    static void open (AudioHost&, juce::Component* around, std::function<void()> onChanged);

    void resized() override;
    void paint (juce::Graphics&) override;

private:
    void timerCallback() override;
    void refresh();
    void ask (int number); // 0 to stop

    struct Row { juce::String keyboard; juce::Label name; juce::ComboBox number; };
    AudioHost& host;
    juce::Label heading, prompt;
    juce::TextButton byPlaying { "Set by playing" };
    std::array<Row, maxRows> rows;
    std::vector<juce::String> shown;
    int asking = 0, keysSeen = 0, ticks = 0;
    juce::StringArray setThisTime;
};

} // namespace ek
