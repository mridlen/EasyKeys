#pragma once

#include "SongPicker.h"
#include "../library/SetLists.h"
#include "../library/SongLibrary.h"

namespace ek
{

/** Makes set lists: one for each gig, with its songs in the order they are played. */
class SetListsView final : public juce::Component
{
public:
    SetListsView (SetLists&, const SongLibrary&);

    std::function<void (const SetList&, int position)> onPlay;
    std::function<void (const SetList&)> onChanged; // saved; the one playing follows it
    std::function<void (const juce::String& from, const juce::String& to)> onRenamed;
    std::function<void (const SetList&)> onExport; // with its songs, to a file

    void showPlaying (const juce::String& setName, int position); // empty when none plays
    void choose (const juce::String& setName);
    void refresh() { reload (set.name); } // read again, as songs have been renamed
    const juce::ListBox& songList() const { return songBox; }
    std::unique_ptr<SongPicker> makePicker(); // of songs to add to the set that is chosen

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Sets final : juce::ListBoxModel
    {
        explicit Sets (SetListsView& v) : view (v) {}
        int getNumRows() override { return view.setNames.size(); }
        void paintListBoxItem (int, juce::Graphics&, int, int, bool) override;
        juce::String getNameForRow (int i) override { return view.setNames[i]; }
        void selectedRowsChanged (int) override { view.chosenSet(); }
        void listBoxItemDoubleClicked (int, const juce::MouseEvent&) override { view.rename(); }
        void deleteKeyPressed (int) override { view.removeSet(); }
        SetListsView& view;
    };
    struct Songs final : juce::ListBoxModel
    {
        explicit Songs (SetListsView& v) : view (v) {}
        int getNumRows() override { return view.set.songs.size(); }
        void paintListBoxItem (int, juce::Graphics&, int, int, bool) override;
        juce::String getNameForRow (int i) override { return juce::String (i + 1) + ". " + view.set.songs[i]; }
        void selectedRowsChanged (int) override { view.updateButtons(); }
        void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override { view.play (row); }
        void deleteKeyPressed (int) override { view.removeSong(); }
        void returnKeyPressed (int row) override { view.play (row); }
        SetListsView& view;
    };

    void reload (const juce::String& toChoose);
    void chosenSet();
    void updateButtons();
    void store(); // the set as it is now
    void newSet();
    void rename();
    void removeSet();
    void addSongs();
    void insertSongs (const juce::StringArray&);
    void removeSong();
    void moveSong (int by);
    void play (int position);

    SetLists& sets;
    const SongLibrary& songs;
    juce::StringArray setNames;
    SetList set; // the one chosen
    juce::String playingSet;
    int playingAt = -1;
    Sets setModel { *this };
    Songs songModel { *this };
    juce::ListBox setBox { {}, &setModel }, songBox { {}, &songModel };
    juce::TextButton make { "New set list" }, rename_ { "Rename..." }, remove { "Delete" },
                     add { "Add songs..." }, takeOut { "Take out" }, up { "Move up" }, down { "Move down" }, start { "Play the set" }, exportSet { "Export the set..." };
    juce::Label news;
    std::unique_ptr<juce::AlertWindow> dialog;
};

} // namespace ek
