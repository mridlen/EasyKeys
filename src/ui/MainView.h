#pragma once

#include "ChainStrip.h"
#include "CreditsView.h"
#include "InputPanel.h"
#include "KeyboardBar.h"
#include "LayoutBar.h"
#include "LearnView.h"
#include "ModulePanel.h"
#include "PlayerPanel.h"
#include "PartMixer.h"
#include "PartTabs.h"
#include "PatchBrowser.h"
#include "SamplePacksView.h"
#include "SongMixer.h"
#include "SplitView.h"
#include "TopBar.h"
#include "TrackBar.h"
#include "../library/SongLibrary.h"

namespace ek
{

/** The whole window. Laid out on a nominal 1280 x 800 and scaled to fit, so the panel keeps
    its proportions on anything from a small laptop to a large touchscreen. */
class MainView final : public juce::Component, private juce::Timer
{
public:
    /** The settings file may be null, in which case nothing is remembered (used by tests). */
    MainView (Song&, AudioHost&, PatchLibrary&, SongLibrary&, juce::PropertiesFile*);
    ~MainView() override;

    void paint (juce::Graphics& g) override { g.fillAll (theme::background); }
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void parentHierarchyChanged() override;

    void loadSound (int entry);
    void playInstrument (const juce::String& name); // with the sound it last had
    void show (Module&, int page = 0);
    void select (Part&);
    enum class Screen { sound, keysplit, parts, mixer }; // the mixer is the whole song's, and parts that of the layout
    void showScreen (Screen);
    void showSplit (bool b) { showScreen (b ? Screen::keysplit : Screen::sound); }
    AudioInput* addInput (AudioInput::Kind);
    void edit (AudioInput&); // shows its effects
    void removeInput (AudioInput&);
    Part* addPart (PartTabs::NewPart);
    void dividePart (int pieces);
    void setTrack (const juce::File&); // none to remove it
    void selectLayout (int index);
    Layout* addLayout (bool copyCurrent);
    Part& selectedPart() const { return *part; }
    void setAudioProblem (juce::String p) { topBar.setProblem (std::move (p)); }
    void saveSession();
    LearnView& learning() { return learnView; }

private:
    void timerCallback() override; // for saving
    struct Follower final : juce::Timer // for what is done on the keyboard
    {
        explicit Follower (std::function<void()> f, int hz = 30) : call (std::move (f)) { startTimerHz (hz); }
        void timerCallback() override { call(); }
        std::function<void()> call;
    };
    void step (int direction);
    void chooseWhatToSave();
    enum class Saving { song, keysplit, sound };
    void askToSave (Saving, std::function<void()> afterwards = {});
    Keysplit& keysplit() const { return song.current().keysplit; }
    void layoutsChanged();
    void layoutAction (LayoutBar::Action);
    void renameLayout();
    void showSongMenu (juce::Component& button);
    void openSong (const juce::String& name); // empty for a new one
    void offerToSave (std::function<void()> then);
    void soundNewLayout();
    void closeDialog();
    void partsChanged (Part& toSelect);
    void refreshNames();
    void showName();
    void leaveInput();
    void openInputs();
    void putRight (Module::Remedy);
    void later (std::function<void (MainView&)>); // for buttons that delete themselves by what they do
    void showAudioSettings();
    void showCredits();
    void showSamplePacks();
    void samplePacksChanged();
    void importCartridges();
    void chooseTrack();
    void trackChanged();
    void restoreSession();
    void followControllers();
    void offerToLearn (juce::Component&);
    struct RightClicks final : juce::MouseListener
    {
        explicit RightClicks (MainView& v) : view (v) {}
        void mouseDown (const juce::MouseEvent&) override;
        MainView& view;
    };

    LookAndFeel look;
    Song& song;
    AudioHost& host;
    PatchLibrary& library;
    SongLibrary& songs;
    juce::PropertiesFile* settings;

    juce::Component surface; // everything, at nominal size, under the scaling transform
    TopBar topBar;
    PatchBrowser browser;
    std::map<juce::String, std::pair<juce::String, juce::String>> lastSounds; // name and category, by instrument
    LayoutBar layouts;
    PartTabs tabs;
    std::unique_ptr<ChainStrip> strip;
    std::unique_ptr<juce::Component> panel;
    KeyboardBar keyboard;
    SplitView splitView;
    PartMixer partMixer;
    SongMixer mixer;
    TrackBar trackBar;
    std::unique_ptr<InputPanel> inputPanel;

    Part* part = nullptr; // the one being worked on
    AudioInput* input = nullptr; // shown in place of the part, if any
    Screen screen = Screen::sound;
    juce::String cleanSong; // as it is in its file
    juce::StringArray menuSongs;
    std::unique_ptr<juce::AlertWindow> dialog;
    std::unique_ptr<juce::FileChooser> chooser;
    SampleDownloads downloads; // they go on when the window is closed
    juce::Component::SafePointer<juce::DialogWindow> audioDialog, creditsDialog, packsDialog;
    LearnView learnView;
    RightClicks rightClicks { *this };
    std::unique_ptr<Follower> follower, controllers;
};

} // namespace ek
