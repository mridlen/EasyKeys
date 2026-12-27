#pragma once

#include "Controls.h"

namespace ek
{

/** A small list of the saved songs, to add them to a set list from. It stays open, as a set takes several. */
class SongPicker final : public juce::Component
{
public:
    /** isIn: which are in the set already, to tick them. onAdd: one song, or all of them. */
    SongPicker (juce::StringArray all, std::function<bool (const juce::String&)> isIn, std::function<void (const juce::StringArray&)> onAdd);

    void searchFor (const juce::String& words) { search.setText (words, juce::dontSendNotification); filter(); }
    const juce::StringArray& found() const { return names; }
    void addChosen(); // the one that is chosen, or the only one there is: what Enter does
    void addAll();
    juce::Button& allButton() { return whole; } // for tests

    void paint (juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override { if (isShowing()) search.grabKeyboardFocus(); }
    void parentHierarchyChanged() override { visibilityChanged(); }

private:
    struct Rows final : juce::ListBoxModel
    {
        explicit Rows (SongPicker& p) : picker (p) {}
        int getNumRows() override { return picker.names.size(); }
        void paintListBoxItem (int, juce::Graphics&, int, int, bool) override;
        juce::String getNameForRow (int i) override { return picker.names[i]; }
        void listBoxItemClicked (int, const juce::MouseEvent&) override { picker.addChosen(); }
        void returnKeyPressed (int) override { picker.addChosen(); }
        SongPicker& picker;
    };
    void filter();
    void add (const juce::StringArray&);

    juce::StringArray all, names;
    std::function<bool (const juce::String&)> isIn;
    std::function<void (const juce::StringArray&)> onAdd;
    SearchBox search { "Search songs" };
    Rows rows { *this };
    juce::ListBox box { {}, &rows };
    juce::TextButton whole { "All of them, in this order" };
};

} // namespace ek
