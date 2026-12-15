#pragma once

#include "Theme.h"
#include "../library/SetLists.h"
#include "../library/SongLibrary.h"

namespace ek
{

/** The saved songs: to open, rename, delete or export. Renaming carries over to the set lists. */
class SongsView final : public juce::Component
{
public:
    SongsView (SongLibrary&, SetLists&);

    std::function<juce::String()> openSong;                  // the one that is open, if it is saved
    std::function<bool (const juce::String&)> isInPlayingSet; // can't be renamed or deleted until the set is left
    std::function<void (const juce::String&)> onOpen;
    std::function<void (const juce::String& from, const juce::String& to)> onRenamed; // done already, set lists too
    std::function<void (const juce::StringArray&)> onDeleted, onExport;

    void reload (const juce::StringArray& toChoose = {});
    void select (const juce::StringArray&);
    juce::StringArray chosen() const;
    void rename (const juce::String& to); // the one chosen; for the dialog, and tests
    void removeChosen();                  // asks first
    void removeNow (const juce::StringArray&);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Rows final : juce::ListBoxModel
    {
        explicit Rows (SongsView& v) : view (v) {}
        int getNumRows() override { return view.names.size(); }
        void paintListBoxItem (int, juce::Graphics&, int, int, bool) override;
        juce::String getNameForRow (int i) override { return view.names[i]; }
        void selectedRowsChanged (int) override { view.updateButtons(); }
        void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override { if (view.onOpen) view.onOpen (view.names[row]); }
        void returnKeyPressed (int row) override { if (view.onOpen) view.onOpen (view.names[row]); }
        void deleteKeyPressed (int) override { view.removeChosen(); }
        SongsView& view;
    };

    void updateButtons();
    void askName();

    SongLibrary& songs;
    SetLists& lists;
    juce::StringArray names;
    std::map<juce::String, int> inSets; // how many set lists each is in
    Rows rows { *this };
    juce::ListBox box { {}, &rows };
    juce::TextButton open { "Open" }, rename_ { "Rename..." }, remove { "Delete..." }, exportSongs { "Export..." };
    juce::Label news;
    std::unique_ptr<juce::AlertWindow> dialog;
};

} // namespace ek
