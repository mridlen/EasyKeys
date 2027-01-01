#pragma once

#include "../effects/Convolution.h"
#include "../library/SongPack.h"
#include "ChainStrip.h"
#include "CreditsView.h"
#include "InputPanel.h"
#include "KeyboardBar.h"
#include "LayoutBar.h"
#include "LearnView.h"
#include "MixPanel.h"
#include "ModulePanel.h"
#include "PedalboardPanel.h"
#include "PlayerPanel.h"
#include "PluginPanel.h"
#include "PluginsView.h"
#include "PluginPicker.h"
#include "PartMixer.h"
#include "PartTabs.h"
#include "PatchBrowser.h"
#include "SamplePacksView.h"
#include "SetListsView.h"
#include "SongsView.h"
#include "TempoView.h"
#include "NotesView.h"
#include "SongMixer.h"
#include "SplitView.h"
#include "TopBar.h"
#include "TrackBar.h"
#include "../library/SetPlayer.h"
#include "../core/TapTempo.h"
#include "../app/ControlServer.h"

namespace ek
{

/** The whole window. Laid out on a nominal 1280 x 800 and scaled to fit, so the panel keeps
    its proportions on anything from a small laptop to a large touchscreen. */
class MainView final : public juce::Component, private juce::Timer, private juce::ChangeListener
{
public:
    /** The settings may be null, in which case nothing is remembered (used by tests). A settings
        file is saved as it changes; other settings, such as a plugin's, are only kept up to date. */
    MainView (Song&, AudioHost&, PatchLibrary&, SongLibrary&, juce::PropertySet*);
    ~MainView() override;

    static constexpr float nominalWidth = 1280.0f, nominalHeight = 800.0f;
    void paint (juce::Graphics& g) override { g.fillAll (theme::background); }
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void parentHierarchyChanged() override;

    void loadSound (int entry);
    void playInstrument (const juce::String& name); // with the sound it last had
    void playPlugin (const juce::PluginDescription&); // an instrument
    void show (Module&, int page = 0);
    /** A preset of the instrument or an effect of the part being worked on, as its Presets button does. */
    bool loadPreset (Module&, const juce::String& name);
    juce::Result savePreset (Module&, const juce::String& name);
    void select (Part&);
    juce::Component* shownPanel() const { return panel.get(); }
    void openStage (Pedalboard&); // over everything else
    StageView* stage() const { return stageView.get(); }
    void tryPedal (const PedalType*); // null to stop
    void plugIn (AudioInput::Kind);   // a guitar or a bass, and shows its pedals
    enum class Screen { sound, keysplit, parts, mixer, notes }; // the mixer is the whole song's, and parts that of the layout
    void showScreen (Screen);
    void showSplit (bool b) { showScreen (b ? Screen::keysplit : Screen::sound); }
    AudioInput* addInput (AudioInput::Kind);
    void edit (AudioInput&); // shows its effects
    void editMix();          // shows those on the whole song

    /** How large the window is and how to change that, in a DAW, whose window it is in. Null in the program. */
    std::function<float()> windowScale;
    std::function<void (float)> setWindowScale;
    static constexpr float windowScales[] { 0.75f, 1.0f, 1.25f, 1.5f, 1.75f, 2.0f };
    /** What to choose from, those that don't fit on the screen greyed. */
    juce::PopupMenu windowSizes();
    bool showsMix() const { return mixPanel != nullptr; }
    void removeInput (AudioInput&);
    Part* addPart (PartTabs::NewPart);
    void dividePart (int pieces);
    void linkPart();
    void chooseRecording (Module&, const juce::String& title, int mostMegabytes, std::function<void (const juce::String& file)> give); // a linked copy of the part on its right
    void setTrack (const juce::File&); // none to remove it
    void selectLayout (int index);
    Layout* addLayout (bool copyCurrent);
    Part& selectedPart() const { return *part; }
    void setAudioProblem (juce::String p) { topBar.setProblem (p.isNotEmpty() ? std::move (p) : restoreProblem); }
    void saveSession (bool withSong = true); // without, all but the song, which hasn't changed
    void reloadSession(); // from the settings, which have been replaced: for a DAW opening a project
    LearnView& learning() { return learnView; }

    void stepThrough (int direction); // the layouts, and in a set its songs
    void playSet (const SetList&, int position);
    void leaveSet (std::function<void()> afterwards = {}); // asks about the songs changed in it
    void showSetLists();
    SetPlayer& setPlayer() { return sets; }
    Param& stepParam (int direction) { return direction < 0 ? backStep : nextStep; }
    /** Taps give the song's tempo, from the third on, and closer the more there are. While the backing track plays, they also
        say where its first beat is, counting the first tap as the first of a bar. */
    void tapTempo (double when = juce::Time::getMillisecondCounterHiRes());
    int tapsNow() const { return taps.goesOn (juce::Time::getMillisecondCounterHiRes()) ? taps.count() : 0; }
    Param& tapParam() { return tap; }
    Param& playParam() { return playSong; }
    bool isPlaying() const { return song.clockRuns || song.track.isPlaying(); }
    void setPlaying (bool); // the sequencers of every sound; stops a backing track too
    void toggleRecording();
    juce::File recordingsFolder() const;
    juce::File recordingFile (const juce::String& suffix = {}) const; // named after the song, the date and the time
    void setRecordWithTrack (bool on) { recordWithTrack = on; saveSession(); }
    void showRecordMenu();

    // Songs and set lists in one file each, for another computer or for safe keeping
    void exportSongs (std::vector<std::pair<juce::String, std::unique_ptr<juce::XmlElement>>>, std::optional<SetList>, juce::String suggestedName);
    void exportThisSong();
    void showSongs();
    void songRenamed (const juce::String& from, const juce::String& to); // in the library
    void songsDeleted (const juce::StringArray&);
    void openSong (const juce::String& name); // empty for a new one
    juce::StringArray recentSongs() const { return songs.recent (usedSongs, mostRecent); }
    bool isEdited() { return song.saveState()->toString() != cleanSong; } // since it was opened or saved
    void exportSet (const SetList&);
    void chooseImport();
    void importPack (const juce::File&, std::function<void (juce::StringArray added)> done = {}); // asks about names that are taken
    juce::File backingTracksFolder() const;

    /** Other programs on this computer, such as scripts or assistants, may change what the player can: off until the
        player allows it (in the Settings window), and only in the program, not the plugin. See ControlServer. */
    juce::Result allowControl (bool);
    bool controlAllowed() const { return controlServer != nullptr; }
    const ControlServer* controller() const { return controlServer.get(); }
    juce::var control (const juce::var& request); // one request, as the control server passes it on. Message thread.

private:
    void timerCallback() override; // for saving
    juce::uint64 savedEdits = 0;
    int timesSkipped = 0;
    struct Follower final : juce::Timer // for what is done on the keyboard
    {
        explicit Follower (std::function<void()> f, int hz = 30) : call (std::move (f)) { startTimerHz (hz); }
        void timerCallback() override { call(); }
        std::function<void()> call;
    };
    void step (int direction);
    void chooseWhatToSave();
    void showPresets (Module&, juce::Component& button);
    void showSurprise (Module&, juce::Component& button);
    std::map<const Module*, std::unique_ptr<juce::XmlElement>> beforeSurprise; // what "back" goes to
    juce::Random surpriseRandom;
    void askPresetName (Module&);
    bool isInPart (const Module&) const;
    enum class Saving { song, keysplit, sound };
    void askToSave (Saving, std::function<void()> afterwards = {});
    Keysplit& keysplit() const { return song.current().keysplit; }
    void layoutsChanged();
    void layoutAction (LayoutBar::Action);
    void renameLayout();
    void showSongMenu (juce::Component& button);
    static constexpr int setItem = 1000; // menu items for the songs of the set
    void offerToSave (std::function<void()> then);
    void soundNewLayout();
    void closeDialog();
    void partsChanged (Part& toSelect);
    void refreshNames();
    void showName();
    void leaveInput(); // or the whole song's effects
    bool showsPart() const { return input == nullptr && ! showsMix(); } // and not one of those in its place
    void makeStrip (Chain&);
    void remember (const juce::String& songName); // as opened or saved last
    void openInputs();
    void putRight (Module::Remedy);
    void chooseSoundFont (Module&);
    void putRight (Module&, Module::Remedy); // where it depends on what needs it
    bool isShown (const Module&) const;      // its panel is, or the pedalboard's with it on
    void chooseCapture (Module&);
    void checkStage(); // another layout may have another board, or none
    std::unique_ptr<StageView> stageView;
    std::shared_ptr<std::atomic<int>> demoNow = std::make_shared<std::atomic<int>> (0); // goes up with each, so that one that is still being made knows
    juce::ThreadPool demoMaker { juce::ThreadPoolOptions {}.withNumberOfThreads (1).withThreadName ("Pedal demo") };
    void later (std::function<void (MainView&)>); // for buttons that delete themselves by what they do
    void showAudioSettings();
    void showCredits();
    void showSamplePacks();
    void samplePacksChanged();
    void showPlugins();
    void pickPlugin (bool instrument, std::function<void (const juce::PluginDescription&)>);
    void changeListenerCallback (juce::ChangeBroadcaster*) override; // the list of plugins
    void chooseWhatToImport();
    void importPresets (preset::Kind);
    void importSoundFont();
    void chooseTrack();
    void trackChanged();
    void restoreSession();
    void keepNewer (const juce::XmlElement& song);
    juce::String restoreProblem; // why what was open last isn't
    void songSwitched(); // by the set
    void showSetPosition();
    void followControllers();
    void offerToLearn (const std::vector<juce::Component*>&, juce::Component& near);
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
    juce::PropertySet* settings;
    Param backStep { Param::toggle ("back", "Back", false) }, nextStep { Param::toggle ("next", "Next", false) }; // for a pedal
    Param tap { Param::toggle ("tap", "Tap tempo", false) };
    Param record { Param::toggle ("record", "Record", false) };
    Param playSong { Param::toggle ("playSong", "Play the sequencers", false) };
    Param playTrack { Param::toggle ("playTrack", "Play the backing track", false) };
    void followPedal(); // whether the sustain pedal works a button or switch, and so doesn't sustain
    bool recordWithTrack = false, startedByTrack = false, trackWasPlaying = false;
    juce::String recordProblem;
    TapTempo taps;
    static double pressedAt(); // when the button that was just pressed was, however long the screen took to notice
    double trackAhead = 0.0;   // the place in the backing track that is heard, less the time, in seconds: the mean of numPlaces
    int numPlaces = 0;
    SetLists setLists;
    SetPlayer sets;

    juce::Component surface; // everything, at nominal size, under the scaling transform
    juce::TooltipWindow tooltips { &surface, 500 }; // for all of it, as it keeps them inside what it belongs to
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
    NotesView notesView;
    std::unique_ptr<InputPanel> inputPanel;
    std::unique_ptr<MixPanel> mixPanel; // while the whole song's effects are shown in place of the part

    Part* part = nullptr; // the one being worked on
    AudioInput* input = nullptr; // shown in place of the part, if any
    Screen screen = Screen::sound;
    juce::String cleanSong; // as it is in its file
    juce::StringArray menuSongs, usedSongs; // usedSongs: opened or saved last, the latest first
    static constexpr int mostRecent = 10;
    std::unique_ptr<juce::AlertWindow> dialog;
    std::unique_ptr<juce::FileChooser> chooser;
    SampleDownloads downloads; // they go on when the window is closed
    juce::Component::SafePointer<juce::DialogWindow> audioDialog, creditsDialog, packsDialog, pluginsDialog, pickerDialog, setsDialog, songsDialog;
    juce::SharedResourcePointer<PluginList> plugins;
    LearnView learnView;
    RightClicks rightClicks { *this };
    std::unique_ptr<Follower> follower, controllers, readier;
    std::unique_ptr<ControlServer> controlServer; // last, so that it stops first
};

} // namespace ek
