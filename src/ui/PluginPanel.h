#pragma once

#include "Controls.h"
#include "../instruments/PluginModule.h"

namespace ek
{

/** Front panel of a plugin. Its own window is where it is played with; here are only the controls
    that were moved there or that the keyboard moves, so that they can be connected. All the others
    are a button or a search away. */
class PluginPanel final : public juce::Component, private juce::Timer
{
public:
    explicit PluginPanel (PluginModule&);
    ~PluginPanel() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    std::function<void (Module::Remedy)> onRemedy;
    /** Its Presets button, which isn't there without this. */
    void setOnPresets (std::function<void (juce::Component& button)>);
    std::function<void()> onDone; // the computer keyboard may play again

private:
    void timerCallback() override;
    void rebuild();

    PluginModule& module;
    juce::TextEditor search;
    juce::TextButton fix, open { "Open window" }, every { "All controls" }, presets { "Presets" };
    std::function<void (juce::Component&)> onPresets;
    static inline bool showsAll = false; // for as long as the program runs
    juce::Viewport view;
    juce::Component grid;
    std::vector<std::unique_ptr<juce::Label>> headings; // and where they go
    std::vector<int> headingRows;
    int columns = 1;
    std::vector<std::unique_ptr<juce::Component>> controls;
    juce::String status, name;
    int seen = -1, seenRecent = -1, seenLearned = -1;
    bool hadWindow = false;
};

} // namespace ek
