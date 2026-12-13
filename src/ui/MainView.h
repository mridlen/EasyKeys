#pragma once

#include "ChainStrip.h"
#include "KeyboardBar.h"
#include "ModulePanel.h"
#include "PartTabs.h"
#include "PatchBrowser.h"
#include "SplitView.h"
#include "TopBar.h"

namespace ek
{

/** The whole window. Laid out on a nominal 1280 x 800 and scaled to fit, so the panel keeps
    its proportions on anything from a small laptop to a large touchscreen. */
class MainView final : public juce::Component, private juce::Timer
{
public:
    /** The settings file may be null, in which case nothing is remembered (used by tests). */
    MainView (Keysplit&, AudioHost&, PatchLibrary&, juce::PropertiesFile*);
    ~MainView() override;

    void paint (juce::Graphics& g) override { g.fillAll (theme::background); }
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void parentHierarchyChanged() override;

    void loadSound (int entry);
    void show (Module&, int page = 0);
    void select (Part&);
    void showSplit (bool);
    Part* addPart (PartTabs::NewPart);
    Part& selectedPart() const { return *part; }
    void setAudioProblem (juce::String p) { topBar.setProblem (std::move (p)); }
    void saveSession();

private:
    void timerCallback() override;
    void step (int direction);
    void chooseWhatToSave();
    void askToSave (bool wholeKeysplit);
    void partsChanged (Part& toSelect);
    void refreshNames();
    void showAudioSettings();
    void restoreSession();

    LookAndFeel look;
    Keysplit& keysplit;
    AudioHost& host;
    PatchLibrary& library;
    juce::PropertiesFile* settings;

    juce::Component surface; // everything, at nominal size, under the scaling transform
    TopBar topBar;
    PatchBrowser browser;
    PartTabs tabs;
    std::unique_ptr<ChainStrip> strip;
    std::unique_ptr<ModulePanel> panel;
    KeyboardBar keyboard;
    SplitView splitView;

    Part* part = nullptr; // the one being worked on
    bool splitShown = false;
    std::unique_ptr<juce::AlertWindow> dialog;
    juce::Component::SafePointer<juce::DialogWindow> audioDialog;
};

} // namespace ek
