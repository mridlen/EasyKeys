#pragma once

#include "Theme.h"
#include "../plugins/PluginList.h"

namespace ek
{

/** The folders to look for plugins in, and what is there. */
class PluginsView final : public juce::Component, private juce::ChangeListener
{
public:
    PluginsView();
    ~PluginsView() override;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Folders final : juce::ListBoxModel
    {
        explicit Folders (PluginsView& v) : view (v) {}
        int getNumRows() override { return view.plugins->folders().size(); }
        void paintListBoxItem (int, juce::Graphics&, int, int, bool) override;
        juce::String getNameForRow (int i) override { return view.plugins->folders()[i]; }
        void selectedRowsChanged (int) override { view.update(); }
        void deleteKeyPressed (int) override { view.removeFolder(); }
        PluginsView& view;
    };
    struct Files final : juce::ListBoxModel
    {
        explicit Files (PluginsView& v) : view (v) {}
        int getNumRows() override { return (int) view.lines.size(); }
        void paintListBoxItem (int, juce::Graphics&, int, int, bool) override;
        juce::String getNameForRow (int i) override { return juce::isPositiveAndBelow (i, (int) view.lines.size()) ? view.lines[(size_t) i].name + ", " + view.lines[(size_t) i].about : juce::String(); }
        PluginsView& view;
    };
    struct Line { juce::String name, about; bool isFaulty; };

    void changeListenerCallback (juce::ChangeBroadcaster*) override { update(); }
    void update();
    void addFolder();
    void removeFolder();
    void moveUp();

    juce::SharedResourcePointer<PluginList> plugins;
    std::vector<Line> lines;
    Folders folderModel { *this };
    Files fileModel { *this };
    juce::ListBox folders { {}, &folderModel }, files { {}, &fileModel };
    juce::TextButton add { "Add folder..." }, remove { "Remove" }, up { "Move up" }, scan { "Scan again" };
    juce::Label news;
    std::unique_ptr<juce::FileChooser> chooser;
};

} // namespace ek
