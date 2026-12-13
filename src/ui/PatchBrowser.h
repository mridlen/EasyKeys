#pragma once

#include "Theme.h"
#include "../library/PatchLibrary.h"

namespace ek
{

/** Sounds grouped by category. Searching looks through all of them at once. */
class PatchBrowser final : public juce::Component, private juce::ListBoxModel
{
public:
    explicit PatchBrowser (PatchLibrary&);
    ~PatchBrowser() override { list.setModel (nullptr); }

    std::function<void (int)> onChoose;
    std::function<void()> onDone; // typing is finished, keys can play notes again

    void refresh();
    void setCurrent (int entry);
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Row { int entry; juce::String category; int count; }; // entry -1 is a heading

    void rebuild();
    int getNumRows() override { return (int) rows.size(); }
    void paintListBoxItem (int, juce::Graphics&, int, int, bool) override {}
    juce::Component* refreshComponentForRow (int, bool, juce::Component*) override;
    juce::String getNameForRow (int) override;
    void rowClicked (int);
    void scrollToCurrent();

    class RowView;
    PatchLibrary& library;
    juce::TextEditor search;
    juce::ListBox list;
    std::vector<Row> rows;
    juce::String openCategory;
    int current = -1;
};

} // namespace ek
