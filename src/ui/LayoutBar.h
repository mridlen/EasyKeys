#pragma once

#include "Controls.h"
#include "TabDrag.h"
#include "../core/Song.h"

namespace ek
{

/** The song and its layouts. The layouts are numbered, as those are the keys and the program
    numbers that pick them. A layout's tab can be dragged to another place, and its number goes
    with the place. */
class LayoutBar final : public juce::Component
{
public:
    enum class Action { addNew, addCopy, rename, moveLeft, moveRight, remove };

    LayoutBar (Song&, Param& back, Param& next, Param& play);

    std::function<void (int)> onStep; // through the layouts, and those of the set's songs
    std::function<void (Layout&)> onSelect;
    std::function<void (Action)> onAction; // about the current layout
    std::function<void (Layout&, int to)> onMove; // dragged to another place, from 0
    std::function<void (juce::Component&)> onSongMenu;
    std::function<void()> onMixer, onNotes;
    std::function<void (juce::Component&)> onTempo;
    std::function<void()> onPlay;
    void showPlaying (bool);
    void showBeat (double beat); // lights on each, and shows the tempo when it has changed

    void update(); // after anything here has changed
    void setEdited (bool);
    void showSet (int position, int count) { setAt = position; setCount = count; update(); } // count 0 when no set plays
    juce::Button& tempoButton() { return tempo; } // for tests
    juce::Button& menuButton() { return menu; }
    juce::Button& playButton() { return play; }
    juce::Component& stepButton (int direction) { return direction < 0 ? back : next; }
    void setMixerShown (bool shown) { mixer.setButtonText (shown ? "Back to sound" : "Song mixer"); }
    void setNotesShown (bool shown) { notes.setToggleState (shown, juce::dontSendNotification); }
    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override; // right-click also offers the layout menu
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    bool isCarrying() const { return drag.isCarrying(); }
    juce::Rectangle<int> tabBounds (int i) const { return tab (i); } // for tests

private:
    static constexpr int songWidth = 200, firstTab = songWidth + 6 + 54 + 4 + 54 + 10, playWidth = 112, tempoWidth = playWidth + 4 + 84 + 6,
                         leastPlayed = 62; // so that the tab of the layout that is played always has room for its menu
    juce::Rectangle<int> tab (int i) const;
    int tabWidth() const;
    void placeMenu(); // on the tab of the layout that is played
    void paintTab (juce::Graphics&, int i, juce::Rectangle<int>, int number, bool lifted);
    int tabAt (juce::Point<int>) const;
    void showLayoutMenu (juce::Rectangle<int> screenArea); // Rename, Move, Delete for the current layout
    void act (Action a) { if (onAction) onAction (a); }

    Song& song;
    bool edited = false;
    int setAt = -1, setCount = 0;
    TabDrag drag;
    StepButton back, next, play;
    juce::TextButton tempo;
    int lastBeat = -1;
    bool lit = false;
    juce::TextButton songButton, add { "+ Layout" }, mixer { "Song mixer" }, notes { "Notes" };
    MenuButton menu { "Rename, move or delete this layout" };
};

} // namespace ek
