#pragma once

#include "Theme.h"
#include "../plugins/PluginList.h"

namespace ek
{

/** Finds one plugin among the many someone may have, by name, maker, kind or format. */
class PluginPicker final : public juce::Component, private juce::ChangeListener, private juce::ListBoxModel
{
public:
    PluginPicker (bool instruments, std::function<void (const juce::PluginDescription&)> chosen, std::function<void()> folders);
    ~PluginPicker() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override { if (isShowing()) search.grabKeyboardFocus(); }

    std::vector<juce::PluginDescription> shown; // as listed

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override { update(); }
    void update();
    void use (int row);
    void close();

    int getNumRows() override { return (int) shown.size(); }
    void paintListBoxItem (int, juce::Graphics&, int, int, bool) override;
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override { use (row); }
    void returnKeyPressed (int row) override { use (row); }
    juce::String getNameForRow (int) override;

    const bool isForInstruments;
    std::function<void (const juce::PluginDescription&)> onChosen;
    std::function<void()> onFolders;
    juce::SharedResourcePointer<PluginList> plugins;
    juce::TextEditor search;
    juce::ListBox list { {}, this };
    juce::TextButton folders { "Plugin folders..." }, cancel { "Cancel" }, choose { "Use it" };
    juce::Label news;
    static inline juce::String lastSearch[2];
};

} // namespace ek
