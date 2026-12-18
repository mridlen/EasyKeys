#pragma once

#include "Theme.h"
#include "../library/PatchLibrary.h"

namespace ek
{

/** Sounds of one instrument, or of all, grouped by category. Searching looks through every
    category at once. */
class PatchBrowser final : public juce::Component, private juce::ListBoxModel
{
public:
    explicit PatchBrowser (PatchLibrary&);
    ~PatchBrowser() override { list.setModel (nullptr); }

    std::function<void (int)> onChoose;
    std::function<void (const juce::String&)> onInstrument; // the player wants to play another one
    std::function<void()> onImport; // made for other instruments
    std::function<void()> onPlugins; // to choose one
    std::function<void()> onDownload; // recordings of real instruments
    std::function<void()> onBankRemoved; // an imported bank was deleted, so indexes have moved
    std::function<void()> onDone; // typing is finished, keys can play notes again

    void refresh();
    void setCurrent (int entry);
    bool lists (int entry) const; // whether it belongs to the chosen instrument
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Row { int entry; juce::String category; int count; }; // entry -1 is a heading

    void rebuild();
    void chooseInstrument();
    int getNumRows() override { return (int) rows.size(); }
    void paintListBoxItem (int, juce::Graphics&, int, int, bool) override {}
    juce::Component* refreshComponentForRow (int, bool, juce::Component*) override;
    juce::String getNameForRow (int) override;
    void rowClicked (int);
    void headingMenu (int); // right-click or long press: Delete for an imported bank
    void scrollToCurrent();

    class RowView;
    PatchLibrary& library;
    static constexpr int pluginsId = 999, importId = 1000, downloadId = 1001; // and from there on
    juce::TextButton download { "Download instruments..." }; // while there are any to get
    juce::ComboBox instruments; // "All instruments", then the library's, in order
    int chosenId = 1;
    juce::String shownPlugin; // in the menu, as it is being played
    juce::TextEditor search;
    juce::ListBox list;
    juce::TooltipWindow tooltips { nullptr, 500 };
    std::vector<Row> rows;
    juce::String openCategory;
    int current = -1;
    bool started = false;
};

} // namespace ek
