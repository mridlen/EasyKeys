#pragma once

#include "Theme.h"
#include "../core/Song.h"

namespace ek
{

/** The song and its layouts. The layouts are numbered, as those are the keys and the program
    numbers that pick them. */
class LayoutBar final : public juce::Component
{
public:
    enum class Action { addNew, addCopy, rename, moveLeft, moveRight, remove };

    explicit LayoutBar (Song&);

    std::function<void (Layout&)> onSelect;
    std::function<void (Action)> onAction; // about the current layout
    std::function<void (juce::Component&)> onSongMenu;
    std::function<void()> onMixer;

    void update(); // after anything here has changed
    void setEdited (bool);
    void setMixerShown (bool shown) { mixer.setButtonText (shown ? "Back to sound" : "Song mixer"); }
    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

private:
    juce::Rectangle<int> tab (int i) const;
    int tabAt (juce::Point<int>) const;
    void act (Action a) { if (onAction) onAction (a); }

    Song& song;
    bool edited = false;
    juce::TextButton songButton, add { "+ Layout" }, options { "Options" }, mixer { "Song mixer" };
};

} // namespace ek
