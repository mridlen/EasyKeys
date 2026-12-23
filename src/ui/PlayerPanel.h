#pragma once

#include "Controls.h"
#include "../instruments/PlayerModule.h"

namespace ek
{

/** Front panel of the Sample Player: which recording is on which key, and how the chosen one plays.
    Files can be dropped on a key. */
class PlayerPanel final : public juce::Component, public juce::FileDragAndDropTarget, private juce::ListBoxModel, private juce::Timer
{
public:
    explicit PlayerPanel (PlayerModule&);
    ~PlayerPanel() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    void choose (int note);
    int chosen() const noexcept { return note; }

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragMove (const juce::StringArray&, int x, int y) override;
    void fileDragExit (const juce::StringArray&) override { aim (-1); }
    void filesDropped (const juce::StringArray&, int x, int y) override;

    // Moving a recording: by dragging it from its key or its line in the list, or with the button, after
    // which the next key that is played or clicked is where it goes
    void beginDrag (int fromNote);
    void dragOver (juce::Point<int>, bool copies); // in this component
    void endDrag (juce::Point<int>, bool copies);
    void startMoving (bool);
    int keyUnder (juce::Point<int>) const; // -1 beside them

    void mouseDown (const juce::MouseEvent&) override; // in the list
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

    std::function<void (juce::Component& button)> onPresets;
    std::function<void()> onDone; // the computer keyboard may play again

private:
    class Map;
    void timerCallback() override;
    int getNumRows() override { return (int) used.size(); }
    void paintListBoxItem (int row, juce::Graphics&, int w, int h, bool selected) override;
    void selectedRowsChanged (int row) override;
    juce::String getNameForRow (int row) override;

    void refresh(); // after something was put on a key or taken away
    void showControls();
    void aim (int noteUnderFiles);
    void chooseFiles();
    void arrive (int note);
    void setHint (juce::String);
    void confirmClear();
    std::vector<std::pair<int, juce::String>> whatIsUsed() const;

    PlayerModule& module;
    const juce::Colour accent;
    int note = 60;
    std::vector<std::pair<int, juce::String>> used;
    juce::uint32 seen = 0;
    juce::String status, hint; // the second while something is being moved
    int dragged = -1;
    bool isMoving = false;

    std::unique_ptr<Map> map;
    juce::ListBox list;
    juce::TextButton files { "Choose files..." }, listen { "Listen" }, remove { "Remove" }, move { "Move" }, clear { "Clear all keys" }, presets { "Presets" };
    std::vector<std::unique_ptr<juce::Component>> knobs, selectors; // of the chosen key
    std::unique_ptr<juce::Component> touch, volume;
    juce::Rectangle<int> listArea, keyArea, allArea;
    std::unique_ptr<juce::FileChooser> chooser;
};

} // namespace ek
