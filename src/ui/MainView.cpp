#include "MainView.h"
#include "../instruments/SoundFont.h"
#include "../core/SavedFormat.h"
#include "../core/Version.h"
#include "../effects/Amplifier.h"
#include "../effects/Capture.h"
#include "../effects/PedalDemo.h"
#include "../instruments/Recordings.h"
#include "../core/Randomizer.h"
#include "PerformanceView.h"
#include "KeyboardNumbers.h"
#include "../instruments/ObxfModule.h"
#include "../instruments/PluginModule.h"
#include "../instruments/Samples.h"
#include "../effects/Arpeggiator.h"
#include "../effects/Sequencer.h"

namespace ek
{

/** The look of windows that have no parent, such as menus: that of the newest view. A DAW can
    have several EasyKeys at once, and closing one leaves the others' look in place. Message thread. */
static std::vector<juce::LookAndFeel*>& looks()
{
    static std::vector<juce::LookAndFeel*> all;
    return all;
}

MainView::MainView (Song& k, AudioHost& h, PatchLibrary& l, SongLibrary& sl, juce::PropertySet* s)
    : song (k), host (h), library (l), songs (sl), settings (s), setLists (sl.where().getSiblingFile ("Set lists")), sets (k, sl),
      topBar (h, k.level, record), browser (l), layouts (k, backStep, nextStep, playSong), tabs (k), keyboard (h, k),
      splitView (k, h, { [this] (int a, int b) { return keyboard.keySpan (a, b) + (float) (keyboard.getX() - splitView.getX()); },
                         [this] (float x) { return keyboard.keyAt (x - (float) (keyboard.getX() - splitView.getX())); } }),
      partMixer (k, h), mixer (k), trackBar (k.track, playTrack), notesView (k),
      learnView (surface, [this] (int code, const Param& except)
      {
          juce::StringArray names;
          const auto look = [&] (const Param& p) { if (&p != &except && p.learned.code == code) names.add (p.spec.name); };
          song.forEachControl (look);
          look (host.mainVolume);
          look (backStep);
          look (nextStep);
          look (tap);
          look (playSong);
          look (record);
          look (playTrack);
          song.forEachModule ([&] (Module& m) { if (&m.onOff != &except && m.onOff.learned.code == code) names.add (m.displayName() + " on or off"); });
          return names;
      })
{
    looks().push_back (&look);
    juce::LookAndFeel::setDefaultLookAndFeel (&look);
    setLookAndFeel (&look);

    addAndMakeVisible (surface);
    surface.setInterceptsMouseClicks (false, true);
    for (auto* child : std::initializer_list<juce::Component*> { &topBar, &layouts, &tabs, &browser, &keyboard })
        surface.addAndMakeVisible (child);
    surface.addChildComponent (splitView);
    surface.addChildComponent (partMixer);
    surface.addChildComponent (mixer);
    surface.addChildComponent (notesView);
    surface.addChildComponent (trackBar);
    surface.addChildComponent (learnView);
    surface.addMouseListener (&rightClicks, true);
    learnView.onClosed = [this] { topBar.showLearning (false); keyboard.takeFocus(); };
    topBar.onLearn = [this] { if (learnView.isOpen()) learnView.close(); else { learnView.open(); topBar.showLearning (true); } };

    browser.onChoose = [this] (int i) { loadSound (i); };
    browser.onInstrument = [this] (const juce::String& name) { playInstrument (name); };
    browser.onDownload = [this] { showSamplePacks(); };
    browser.onPlugins = [this] { pickPlugin (true, [this] (const juce::PluginDescription& d) { playPlugin (d); }); };
    plugins->addChangeListener (this);
    downloads.onInstalled = [this] { samplePacksChanged(); };
    browser.onImport = [this] { chooseWhatToImport(); };
    browser.onBankRemoved = [this] { refreshNames(); keyboard.takeFocus(); };
    browser.onDone = [this] { keyboard.takeFocus(); };
    topBar.onStep = [this] (int d) { step (d); };
    topBar.onSave = [this] { chooseWhatToSave(); };
    topBar.onRecord = [this] { toggleRecording(); };
    topBar.onRecordMenu = [this] { showRecordMenu(); };
    topBar.onCredits = [this] { showCredits(); };
    if (! host.isPlugin()) topBar.onLoad = [this] { PerformanceView::toggle (host, this); };
    topBar.onAudioSettings = [this] { showAudioSettings(); };
    if (! host.isPlugin())
        topBar.onKeyboards = [this] { KeyboardNumbers::open (host, this, [this] { saveSession(); splitView.update (part); }); };
    layouts.onSelect = [this] (Layout& l) { selectLayout (song.indexOf (l)); };
    layouts.onAction = [this] (LayoutBar::Action a) { layoutAction (a); };
    layouts.onMove = [this] (Layout& l, int to) { song.moveLayout (l, to); layouts.update(); };
    layouts.onSongMenu = [this] (juce::Component& b) { showSongMenu (b); };
    layouts.onStep = [this] (int d) { stepThrough (d); };
    layouts.onPlay = [this] { setPlaying (! isPlaying()); };
    layouts.onTempo = [this] (juce::Component& button)
    {
        auto box = std::make_unique<TempoView> (song, host.clock, tap, [this] { tapTempo (pressedAt()); }, [this] { saveSession(); },
                                                 host.isPlugin() ? &host : nullptr);
        box->tapsNow = [this] { return tapsNow(); };
        juce::CallOutBox::launchAsynchronously (std::move (box), surface.getLocalArea (&button, button.getLocalBounds()), &surface);
    };
    layouts.onMixer = [this] { showScreen (screen == Screen::mixer ? Screen::sound : Screen::mixer); };
    layouts.onNotes = [this] { showScreen (screen == Screen::notes ? Screen::sound : Screen::notes); };
    notesView.onEdited = [this] { layouts.setEdited (song.saveState()->toString() != cleanSong); keyboard.takeFocus(); };
    notesView.onSizeChanged = [this] { if (settings != nullptr) settings->setValue ("notesSize", notesView.textSize()); };
    mixer.onAdd = [this] (AudioInput::Kind kind) { if (auto* in = addInput (kind)) edit (*in); };
    mixer.onEdit = [this] (AudioInput& in) { edit (in); };
    mixer.onEffects = [this] { editMix(); };
    mixer.onRemove = [this] (AudioInput& in) { removeInput (in); };
    mixer.onAddTrack = trackBar.onChoose = [this] { chooseTrack(); };
    trackBar.onRemove = [this] { setTrack ({}); };
    topBar.onInputs = [this] { song.inputsLive = ! song.inputsLive; };
    tabs.onSelect = [this] (Part& p) { select (p); if (screen == Screen::mixer || screen == Screen::notes) showSplit (false); };
    tabs.onAdd = [this] (PartTabs::NewPart where) { addPart (where); };
    tabs.onDivide = [this] (int pieces) { dividePart (pieces); };
    tabs.onLink = [this] { linkPart(); };
    tabs.onUnlink = [this]
    {
        keysplit().unlink (*part);
        partsChanged (*part);
    };
    tabs.onMove = [this] (Part& p, int place)
    {
        if (keysplit().movePart (p, place)) partsChanged (*part);
    };
    tabs.onToggleSplit = [this] { showSplit (screen != Screen::keysplit); };
    tabs.onToggleMixer = [this] { showScreen (screen != Screen::parts ? Screen::parts : Screen::sound); };
    splitView.onSelect = partMixer.onSelect = [this] (Part& p) { if (part != &p) select (p); };
    splitView.onShowKeyboard = [this] (int)
    {
        const auto shown = splitView.partsShown();
        if (! shown.empty() && std::find (shown.begin(), shown.end(), part) == shown.end()) select (*shown.front());
    };
    splitView.onEdit = partMixer.onEdit = [this] (Part& p) { select (p); showSplit (false); };
    splitView.onRemove = partMixer.onRemove = tabs.onRemove = [this] (Part& p)
    {
        // Later, because this arrives from a button that is about to be deleted
        juce::Component::SafePointer<MainView> self (this);
        juce::MessageManager::callAsync ([self, gone = &p]
        {
            if (self == nullptr) return;
            self->keysplit().removePart (*gone);
            self->partsChanged (self->part == gone ? *self->keysplit().parts().front() : *self->part);
        });
    };

    layoutsChanged();
    restoreSession();
    if (settings != nullptr && ! host.isPlugin() && settings->getBoolValue ("controlAllowed", false))
        if (const auto r = allowControl (true); r.failed()) topBar.setProblem (r.getErrorMessage());
    setSize (1280, 800);
    startTimer (1500);
    follower = std::make_unique<Follower> ([this]
    {
        if (song.sync()) layoutsChanged();
        layouts.showBeat (song.beatNow());

        // What the sequencers' panels asked for, as only the song can start
        auto records = false;
        for (auto* p : song.current().keysplit.parts())
            if (auto* s = p->sound().sequencer())
            {
                if (const auto w = s->wish.exchange (Sequencer::Wish::none); w != Sequencer::Wish::none) setPlaying (w == Sequencer::Wish::play);
                records = records || s->recording;
            }
        song.clicksForTake = records;
        layouts.showPlaying (isPlaying());
        if (song.current().keysplit.syncLinks()) refreshNames(); // another range of a linked sound takes its name

        // Recording along with the backing track: what it started, it stops
        const auto plays = song.track.isPlaying();
        if (recordWithTrack && plays && ! trackWasPlaying && ! host.recorder.isRecording()) { toggleRecording(); startedByTrack = host.recorder.isRecording(); }
        if (! plays && trackWasPlaying && startedByTrack) { if (host.recorder.isRecording()) toggleRecording(); startedByTrack = false; }
        trackWasPlaying = plays;
        if (const auto p = host.recorder.problem(); p != recordProblem) { recordProblem = p; if (p.isNotEmpty()) topBar.setProblem (p); }
        topBar.showInputs (! song.inputs().empty(), song.inputsLive);
    });
    controllers = std::make_unique<Follower> ([this] { followControllers(); }, 100);
    readier = std::make_unique<Follower> ([this] { sets.work(); }, 40); // a layout at a time, between other things
}

MainView::~MainView()
{
    stageView = nullptr;
    panel = nullptr; // whose pedal picker stops what it plays as it goes
    ++*demoNow;
    demoMaker.removeAllJobs (true, 10000);
    readier = nullptr;
    controllers = nullptr;
    follower = nullptr;
    surface.removeMouseListener (&rightClicks);
    saveSession();
    delete audioDialog.getComponent();
    delete creditsDialog.getComponent();
    delete packsDialog.getComponent();
    delete pluginsDialog.getComponent();
    delete pickerDialog.getComponent();
    delete setsDialog.getComponent();
    delete songsDialog.getComponent();
    plugins->removeChangeListener (this);
    dialog = nullptr;
    setLookAndFeel (nullptr);
    auto& all = looks();
    all.erase (std::remove (all.begin(), all.end(), &look), all.end());
    juce::LookAndFeel::setDefaultLookAndFeel (all.empty() ? nullptr : all.back());
}

void MainView::parentHierarchyChanged() { keyboard.takeFocus(); }

void MainView::resized()
{
    const auto scale = juce::jmin ((float) getWidth() / nominalWidth, (float) getHeight() / nominalHeight);
    if (scale <= 0.0f) return;
    surface.setTransform (juce::AffineTransform::scale (scale));
    surface.setBounds (0, 0, juce::roundToInt ((float) getWidth() / scale), juce::roundToInt ((float) getHeight() / scale));

    auto r = surface.getLocalBounds().reduced (12, 8);
    topBar.setBounds (r.removeFromTop (62));
    r.removeFromTop (6);
    keyboard.setBounds (r.removeFromBottom (128));
    r.removeFromBottom (8);
    learnView.setBounds (surface.getLocalBounds());
    learnView.setBanner (keyboard.getBounds());
    layouts.setBounds (r.removeFromTop (34));
    r.removeFromTop (6);
    if (trackBar.isVisible())
    {
        trackBar.setBounds (r.removeFromTop (34));
        r.removeFromTop (6);
    }
    tabs.setBounds (r.removeFromTop (34));
    r.removeFromTop (8);
    splitView.setBounds (r);
    partMixer.setBounds (r);
    mixer.setBounds (r);
    notesView.setBounds (r);
    browser.setBounds (r.removeFromLeft (240));
    if (inputPanel) inputPanel->setBounds (browser.getBounds());
    if (mixPanel) mixPanel->setBounds (browser.getBounds());
    r.removeFromLeft (10);
    if (strip) strip->setBounds (r.removeFromTop (54));
    r.removeFromTop (8);
    if (panel) panel->setBounds (r);
    if (stageView) stageView->setBounds (surface.getLocalBounds());
}

void MainView::show (Module& m, int page)
{
    strip->select (m);
    if (&m == &song.mix.instrument()) panel = std::make_unique<MixIntro>();
    else if (auto* player = dynamic_cast<PlayerModule*> (&m))
    {
        auto p = std::make_unique<PlayerPanel> (*player);
        p->onDone = [this] { keyboard.takeFocus(); };
        p->onPresets = [this, player] (juce::Component& button) { showPresets (*player, button); };
        panel = std::move (p);
    }
    else if (auto* plugin = dynamic_cast<PluginModule*> (&m))
    {
        auto p = std::make_unique<PluginPanel> (*plugin);
        p->onRemedy = [this] (Module::Remedy r) { putRight (r); };
        p->onDone = [this] { keyboard.takeFocus(); };
        if (input == nullptr) p->setOnPresets ([this, plugin] (juce::Component& button) { showPresets (*plugin, button); });
        panel = std::move (p);
    }
    else if (auto* board = dynamic_cast<Pedalboard*> (&m))
    {
        auto p = std::make_unique<PedalboardPanel> (*board);
        p->onLearn = [this] (juce::Component& c) { learnView.open (&c); topBar.showLearning (true); };
        p->onStage = [this, board] { openStage (*board); };
        p->onTry = [this] (const PedalType* t) { tryPedal (t); };
        p->onRemedy = [this] (Module& pedal, Module::Remedy r) { putRight (pedal, r); };
        p->setOnPresets ([this, board] (juce::Component& button) { showPresets (*board, button); });
        panel = std::move (p);
    }
    else
    {
        if (auto* seq = dynamic_cast<Sequencer*> (&m); seq != nullptr && showsPart())
        {
            // Whether the sound plays from the keyboard is for its part to say, and a linked one has several
            seq->playsFromKeyboard = [this] { return keysplit().playsFromKeyboard (*part); };
            seq->playFromKeyboard = [this] (bool on) { keysplit().playFromKeyboard (*part, on); };
        }
        auto p = std::make_unique<ModulePanel> (m);
        p->onRemedy = [this, module = &m] (Module::Remedy r) { putRight (*module, r); };
        if (input == nullptr || ! m.info.isInstrument) p->setOnPresets ([this, module = &m] (juce::Component& button) { showPresets (*module, button); });
        if (showsPart() && randomizer::canChange (m)) p->setOnSurprise ([this, module = &m] (juce::Component& button) { showSurprise (*module, button); });
        p->showPage (page);
        panel = std::move (p);
    }
    surface.addChildComponent (*panel);
    panel->setVisible (screen == Screen::sound);
    resized();
}

void MainView::select (Part& p)
{
    leaveInput();
    const auto changed = part != &p;
    part = &p;
    if (changed || strip == nullptr || ! strip->isCurrent())
    {
        makeStrip (p.sound());
        show (p.sound().instrument());
    }
    refreshNames();
    checkStage();
}

void MainView::makeStrip (Chain& chain)
{
    strip = std::make_unique<ChainStrip> (chain);
    strip->onLearn = [this] (juce::Component& c) { learnView.open (&c); topBar.showLearning (true); };
    strip->onSelect = [this] (Module& m) { show (m); };
    strip->onPickPlugin = [this] (ChainStrip::PluginChosen c) { pickPlugin (false, std::move (c)); };
    surface.addChildComponent (*strip);
    strip->setVisible (screen == Screen::sound);
}

void MainView::showScreen (Screen s)
{
    screen = s;
    const auto sound = screen == Screen::sound;
    splitView.setVisible (screen == Screen::keysplit);
    partMixer.setVisible (screen == Screen::parts);
    mixer.setVisible (screen == Screen::mixer);
    if (screen != Screen::notes) notesView.setEditing (false);
    notesView.update();
    notesView.setVisible (screen == Screen::notes);
    layouts.setNotesShown (screen == Screen::notes);
    if (screen != Screen::sound && ! showsPart()) select (*part); // which also leaves the input
    if (strip) strip->setVisible (sound);
    if (panel) panel->setVisible (sound);
    if (inputPanel) inputPanel->setVisible (sound);
    if (mixPanel) mixPanel->setVisible (sound);
    browser.setVisible (sound && showsPart());
    layouts.setMixerShown (screen == Screen::mixer);
    refreshNames();
}

//==============================================================================
void MainView::openInputs()
{
    if (! song.inputs().empty()) topBar.setProblem (host.useInputs());
}

void MainView::putRight (Module::Remedy r)
{
    if (r == Module::Remedy::inputsLive) song.inputsLive = true;
    if (r == Module::Remedy::getSamples) return showSamplePacks();
    if (r == Module::Remedy::findPlugin) return showPlugins();
    if (r != Module::Remedy::addVoice) return;
    // Muted, so that only the vocoder is heard. It listens all the same.
    if (auto* in = addInput (AudioInput::Kind::voice)) in->param ("mute").set (1.0f);
}

void MainView::putRight (Module& m, Module::Remedy r)
{
    auto* amp = dynamic_cast<TakesAmpFiles*> (&m);
    const auto cabinet = [this, &m, amp] { chooseRecording (m, "Choose a recording of a cabinet (an impulse response)", 64, [amp] (const juce::String& f) { amp->setCabinet (f); }); };
    if (amp != nullptr && r == Module::Remedy::chooseImpulse) return cabinet();
    if (amp != nullptr && r == Module::Remedy::chooseCapture) return chooseCapture (m);
    if (amp != nullptr && r == Module::Remedy::chooseCaptureOrImpulse)
    {
        juce::PopupMenu menu;
        menu.addItem (1, "An amplifier: a capture of a real one (.nam)...");
        menu.addItem (2, "A cabinet: an impulse response (.wav)...");
        juce::Component::SafePointer<MainView> self (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [self, &m, cabinet] (int chosen)
        {
            if (self == nullptr || chosen == 0 || ! self->isShown (m)) return;
            if (chosen == 1) self->chooseCapture (m); else cabinet();
        });
        return;
    }
    if (auto* c = dynamic_cast<ConvolutionReverb*> (&m); c != nullptr && r == Module::Remedy::chooseImpulse)
        return chooseRecording (m, "Choose a recording of a space (an impulse response)", 64, [c] (const juce::String& f) { c->setOwn (f); });
    if (auto* t = dynamic_cast<TakesRecording*> (&m); t != nullptr && r == Module::Remedy::chooseRecording)
        return chooseRecording (m, t->asksFor(), 256, [t] (const juce::String& f) { t->setOwn (f); });
    if (r == Module::Remedy::chooseSoundFont) return chooseSoundFont (m);
    putRight (r);
}

void MainView::chooseSoundFont (Module& m)
{
    const auto* takes = dynamic_cast<TakesSoundFont*> (&m);
    if (takes == nullptr) return;
    const auto now = takes->font().existsAsFile() ? takes->font() : TakesSoundFont::folder().isDirectory() ? TakesSoundFont::folder()
                         : juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile ("Downloads");
    chooser = std::make_unique<juce::FileChooser> ("Choose a SoundFont (.sf2 or .sf3)", now, "*.sf2;*.sf3");
    juce::Component::SafePointer<MainView> self (this);
    using B = juce::FileBrowserComponent;
    chooser->launchAsync (B::openMode | B::canSelectFiles, [self, &m] (const juce::FileChooser& c)
    {
        if (self == nullptr || c.getResult() == juce::File() || ! self->isShown (m)) return; // by now it may have been taken out
        const auto done = dynamic_cast<TakesSoundFont&> (m).setFont (c.getResult());
        if (juce::String why; done.wasOk() && self->library.addSoundFont (c.getResult(), why) >= 0) // its instruments are in the list from now on
        {
            self->browser.refresh();
            self->refreshNames();
        }
        self->topBar.setProblem (done.failed() ? done.getErrorMessage() : juce::String());
        self->keyboard.takeFocus();
    });
}

bool MainView::isShown (const Module& m) const
{
    if (const auto* p = dynamic_cast<ModulePanel*> (panel.get())) return &p->shows() == &m;
    if (const auto* p = dynamic_cast<PedalboardPanel*> (panel.get())) return p->shows (m);
    return false;
}

void MainView::chooseCapture (Module& m)
{
    chooser = std::make_unique<juce::FileChooser> ("Choose a capture of an amplifier (.nam)", juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile ("Downloads"), "*.nam");
    juce::Component::SafePointer<MainView> self (this);
    using B = juce::FileBrowserComponent;
    chooser->launchAsync (B::openMode | B::canSelectFiles, [self, &m] (const juce::FileChooser& c)
    {
        if (self == nullptr || c.getResult() == juce::File() || ! self->isShown (m)) return; // by now it may have been taken out
        juce::String name;
        if (const auto done = Capture::import (c.getResult(), name); done.failed()) { self->topBar.setProblem (done.getErrorMessage()); return; }
        self->topBar.setProblem ({});
        dynamic_cast<TakesAmpFiles&> (m).setCapture (name);
        self->keyboard.takeFocus();
    });
}

void MainView::openStage (Pedalboard& board)
{
    stageView = std::make_unique<StageView> (board, [this] { later ([] (MainView& v) { v.stageView = nullptr; v.keyboard.takeFocus(); }); });
    surface.addAndMakeVisible (*stageView);
    stageView->setBounds (surface.getLocalBounds());
}

void MainView::checkStage()
{
    if (stageView == nullptr) return;
    auto isThere = false;
    song.forEachModule ([&] (Module& m) { isThere = isThere || stageView->shows (m); });
    if (isThere) return;
    stageView = nullptr;
    if (part == nullptr) return;
    auto& chain = part->sound();
    for (int i = 0; i < chain.numEffects(); ++i)
        if (auto* board = dynamic_cast<Pedalboard*> (&chain.effectAt (i))) return openStage (*board);
}

void MainView::tryPedal (const PedalType* type)
{
    const auto turn = ++*demoNow;
    host.playDemo ({});
    if (type == nullptr) return;
    juce::Component::SafePointer<MainView> self (this);
    demoMaker.addJob ([self, type, turn, now = demoNow, sr = host.demoRate()]
    {
        auto sound = std::make_shared<juce::AudioBuffer<float>> (renderPedalDemo (*type, sr, [&] { return now->load() != turn; }));
        if (sound->getNumSamples() == 0) return;
        juce::MessageManager::callAsync ([self, sound, turn, now] { if (self != nullptr && now->load() == turn) self->host.playDemo (sound); });
    });
}

void MainView::plugIn (AudioInput::Kind kind)
{
    auto* in = addInput (kind);
    if (in == nullptr) return topBar.setProblem ("There is no room for another input");
    edit (*in);
}

AudioInput* MainView::addInput (AudioInput::Kind kind)
{
    auto* in = song.addInput (kind);
    if (in == nullptr) return nullptr;
    mixer.update();
    openInputs();
    return in;
}

void MainView::edit (AudioInput& in)
{
    leaveInput();
    input = &in;
    screen = Screen::sound;
    inputPanel = std::make_unique<InputPanel> (song, in, host);
    inputPanel->onDone = [this] { keyboard.takeFocus(); };
    inputPanel->onRename = [this] { refreshNames(); mixer.update(); };
    inputPanel->onMixer = [this] { later ([] (MainView& v) { v.showScreen (Screen::mixer); }); };
    surface.addAndMakeVisible (*inputPanel);
    makeStrip (in.chain);
    show (in.chain.instrument());
    showScreen (Screen::sound);
}

void MainView::editMix()
{
    leaveInput();
    screen = Screen::sound;
    mixPanel = std::make_unique<MixPanel> (song);
    mixPanel->onMixer = [this] { later ([] (MainView& v) { v.showScreen (Screen::mixer); }); };
    surface.addAndMakeVisible (*mixPanel);
    makeStrip (song.mix);
    show (song.mix.numEffects() > 0 ? song.mix.effectAt (0) : song.mix.instrument());
    showScreen (Screen::sound);
}

void MainView::leaveInput()
{
    if (showsPart()) return;
    input = nullptr;
    inputPanel = nullptr;
    mixPanel = nullptr;
    panel = nullptr;
    strip = nullptr; // so that select() makes the part's
    browser.setVisible (screen == Screen::sound);
}

void MainView::removeInput (AudioInput& in)
{
    later ([gone = &in] (MainView& v)
    {
        if (v.input == gone) v.select (*v.part);
        v.song.removeInput (*gone);
        v.mixer.update();
        v.checkStage();
    });
}

void MainView::later (std::function<void (MainView&)> f)
{
    juce::Component::SafePointer<MainView> self (this);
    juce::MessageManager::callAsync ([self, f] { if (self != nullptr) f (*self); });
}

void MainView::partsChanged (Part& toSelect)
{
    keyboard.updateParts();
    if (showsPart()) return select (toSelect);
    part = &toSelect; // an input, or the whole song, stays on show while the keyboard switches layouts
    refreshNames();
}

void MainView::refreshNames()
{
    browser.setCurrent (library.indexOf (part->soundName, part->soundCategory));
    showName();
    tabs.update (showsPart() ? part : nullptr, screen == Screen::keysplit ? PartTabs::Open::keysplit : screen == Screen::parts ? PartTabs::Open::mixer : PartTabs::Open::neither);
    splitView.update (part);
    partMixer.update (part);
    mixer.update();
    notesView.update();
}

void MainView::showName()
{
    if (input != nullptr) return topBar.setSound (input->name, "Audio input", false);
    if (showsMix()) return topBar.setSound ("Whole song", "Effects on everything", false);
    topBar.setSound (part->soundName, part->soundCategory + (keysplit().name.isEmpty() ? "" : ", in " + keysplit().name), part->isEdited());
}

void MainView::dividePart (int pieces)
{
    const auto k = splitView.shownKeyboard();
    if (part->isDeaf() || (k > 0 && part->keyboard() != k)) return; // not one on show
    if (pieces - 1 > song.room() || ! keysplit().divide (*part, pieces)) return;
    partsChanged (*part);
    showSplit (true);
}

void MainView::linkPart()
{
    const auto k = splitView.shownKeyboard();
    if (song.room() < 1 || part->isDeaf() || (k > 0 && part->keyboard() != k)) return;
    auto* p = keysplit().addLinked (*part);
    if (p == nullptr) return;
    partsChanged (*p);
    showSplit (true);
}

Part* MainView::addPart (PartTabs::NewPart where)
{
    if (song.room() < 1) return nullptr;
    auto* old = part;
    // A layer starts as a copy of the sound it is layered on, to be changed from there
    const auto copiesSound = where == PartTabs::NewPart::layer;
    // It plays from the keyboard on show, or else from where the one it came from does
    const auto shownKeyboard = splitView.shownKeyboard();
    const auto oldIsShown = ! old->isDeaf() && (shownKeyboard == 0 || old->keyboard() == shownKeyboard);
    if (! oldIsShown) where = PartTabs::NewPart::layer; // another keyboard's isn't cut in two, nor is that of a sound without one
    auto* p = where == PartTabs::NewPart::layer ? keysplit().addPart()
                                                : keysplit().split (*old, where == PartTabs::NewPart::left);
    if (p == nullptr) return nullptr;
    if (copiesSound)
    {
        // The sound as it is now, with its effects and its part's settings, but a copy of its own
        // rather than another range of it, and not soloed
        const auto& from = old->soundPart();
        auto state = from.saveState();
        state->removeAttribute ("link");
        if (auto* chain = state->getChildByName ("Chain")) // the pattern stays with the first: twice the same is only louder
            if (auto* pattern = chain->getChildByAttribute ("id", "sequencer")) chain->removeChildElement (pattern, true);
        const auto colour = p->colour;
        p->loadState (*state);
        p->colour = colour;
        p->cleanState = from.cleanState; // so it shows as changed if that one does
        for (auto* id : { "octave", "semitones" }) p->param (id).set (old->param (id).get());
        p->param ("solo").set (0.0f);
    }
    if (where == PartTabs::NewPart::layer && oldIsShown) p->setRange (old->lowKey(), old->highKey());
    else if (where == PartTabs::NewPart::layer)          p->setRange (0, 127);
    for (auto* id : { "keyboard", "channel" }) p->param (id).set (old->param (id).get());
    p->param ("noKeyboard").set (0.0f); // a new sound is to be played, over one that plays by itself too
    if (shownKeyboard > 0) p->param ("keyboard").set ((float) shownKeyboard / (float) keyboards::count);

    partsChanged (*p);
    if (copiesSound) return p;

    // Start from something likely to suit its place; the browser is right there to change it
    const juce::String category = where == PartTabs::NewPart::layer ? "Strings" : where == PartTabs::NewPart::left ? "Basses" : "Leads";
    for (size_t i = 0; i < library.entries().size(); ++i)
        if (library.entries()[i].category == category) { loadSound ((int) i); break; }
    return p;
}

//==============================================================================
void MainView::layoutsChanged()
{
    layouts.update();
    trackChanged();
    partsChanged (*keysplit().parts().front());
}

void MainView::selectLayout (int i)
{
    if (! juce::isPositiveAndBelow (i, (int) song.layouts().size())) return;
    auto& l = *song.layouts()[(size_t) i];
    if (&l == &song.current()) return;
    song.select (l);
    layoutsChanged();
}

Layout* MainView::addLayout (bool copyCurrent)
{
    auto* l = song.addLayout (copyCurrent ? &song.current() : nullptr);
    if (l == nullptr) return nullptr;
    song.select (*l);
    layoutsChanged();
    if (! copyCurrent) soundNewLayout();
    return l;
}

void MainView::soundNewLayout()
{
    for (size_t i = 0; i < library.entries().size(); ++i)
        if (library.entries()[i].category == "Pads") return loadSound ((int) i);
}

void MainView::layoutAction (LayoutBar::Action a)
{
    using Action = LayoutBar::Action;
    auto& l = song.current();
    const auto i = song.indexOf (l);
    switch (a)
    {
        case Action::addNew:    addLayout (false); break;
        case Action::addCopy:   addLayout (true); break;
        case Action::rename:    renameLayout(); break;
        case Action::moveLeft:  song.moveLayout (l, i - 1); layouts.update(); break;
        case Action::moveRight: song.moveLayout (l, i + 1); layouts.update(); break;
        case Action::remove:
        {
            juce::Component::SafePointer<MainView> self (this);
            juce::AlertWindow::showAsync (juce::MessageBoxOptions().withTitle ("Delete \"" + l.name + "\"?")
                                              .withMessage ("Its sounds and their settings will be gone from this song.")
                                              .withButton ("Delete", 1).withButton ("Keep it", 0).withAssociatedComponent (this),
                                          [self, gone = &l] (int choice)
                                          {
                                              if (self == nullptr || choice != 1 || self->song.indexOf (*gone) < 0) return;
                                              self->song.removeLayout (*gone);
                                              self->layoutsChanged();
                                          });
            break;
        }
    }
}

void MainView::closeDialog()
{
    dialog->setVisible (false);
    juce::Component::SafePointer<MainView> self (this);
    juce::MessageManager::callAsync ([self, old = dialog.get()]
    {
        if (self == nullptr || self->dialog.get() != old) return;
        self->dialog = nullptr;
        self->keyboard.takeFocus();
    });
}

void MainView::renameLayout()
{
    dialog = std::make_unique<juce::AlertWindow> ("Rename layout", juce::String(), juce::MessageBoxIconType::NoIcon, this);
    dialog->addTextEditor ("name", song.current().name);
    dialog->addButton ("Rename", 1, juce::KeyPress (juce::KeyPress::returnKey));
    dialog->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<MainView> self (this);
    dialog->enterModalState (true, juce::ModalCallbackFunction::create ([self, target = &song.current()] (int result)
    {
        if (self == nullptr || self->dialog == nullptr) return;
        const auto name = self->dialog->getTextEditorContents ("name").trim();
        self->closeDialog();
        if (result == 0 || name.isEmpty() || self->song.indexOf (*target) < 0) return;
        target->name = name;
        self->layouts.update();
    }), false);
}

//==============================================================================
void MainView::showSongMenu (juce::Component& button)
{
    menuSongs = recentSongs();
    juce::PopupMenu m, open;
    for (int i = 0; i < menuSongs.size(); ++i)
        open.addItem (100 + i, menuSongs[i], true, menuSongs[i] == juce::File::createLegalFileName (song.name));
    if (sets.isRunning())
    {
        const auto& list = sets.list();
        m.addSectionHeader (list.name);
        for (int i = 0; i < list.songs.size(); ++i)
            m.addItem (setItem + i, juce::String (i + 1) + ".  " + list.songs[i], i != sets.position(), i == sets.position());
        m.addItem (5, "Leave the set");
        m.addSeparator();
    }
    m.addItem (1, "New song");
    m.addSubMenu ("Open recent", open, ! menuSongs.isEmpty());
    m.addSeparator();
    m.addItem (2, "Save song...");
    m.addItem (8, "Songs...");
    m.addItem (4, "Set lists...");
    m.addSeparator();
    m.addItem (6, "Export this song...");
    m.addItem (7, "Import songs...");
    m.addSeparator();
    m.addItem (3, song.track.exists() ? "Change backing track..." : "Add backing track...");
    m.addSeparator();
    const auto isRoom = (int) song.inputs().size() < Song::maxInputs;
    m.addItem (9, "Plug in a guitar, with pedals and an amplifier", isRoom);
    m.addItem (10, "Plug in a bass, with pedals and an amplifier", isRoom);
    juce::Component::SafePointer<MainView> self (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (button), [self] (int r)
    {
        if (self == nullptr || r == 0) return;
        if (r == 9) return self->plugIn (AudioInput::Kind::guitar);
        if (r == 10) return self->plugIn (AudioInput::Kind::bass);
        if (r == 2) return self->askToSave (Saving::song);
        if (r == 3) return self->chooseTrack();
        if (r == 4) return self->showSetLists();
        if (r == 5) return self->leaveSet();
        if (r == 6) return self->exportThisSong();
        if (r == 8) return self->showSongs();
        if (r == 7) return self->chooseImport();
        if (r >= setItem) return self->playSet (self->sets.list(), r - setItem);
        const auto name = r >= 100 ? self->menuSongs[r - 100] : juce::String();
        const auto open = [self, name] { if (self != nullptr) self->openSong (name); };
        if (self->sets.isRunning()) self->leaveSet (open); // which asks about this one too
        else                        self->offerToSave (open);
    });
}

//==============================================================================
juce::File MainView::backingTracksFolder() const { return songs.where().getSiblingFile ("Backing tracks"); }

void MainView::exportThisSong()
{
    // As it is now, edits and all
    const auto name = song.name.isEmpty() ? juce::String ("Untitled song") : song.name;
    std::vector<std::pair<juce::String, std::unique_ptr<juce::XmlElement>>> list;
    list.emplace_back (name, song.saveState());
    exportSongs (std::move (list), std::nullopt, name);
}

void MainView::exportSet (const SetList& s)
{
    std::vector<std::pair<juce::String, std::unique_ptr<juce::XmlElement>>> list;
    for (const auto& name : s.songs)
    {
        // A song of the playing set that has been changed goes as it is now
        auto xml = sets.isRunning() && sets.list().name == s.name && name == song.name ? song.saveState() : songs.read (name);
        if (std::none_of (list.begin(), list.end(), [&] (auto& p) { return p.first == name; })) list.emplace_back (name, std::move (xml));
    }
    exportSongs (std::move (list), s, s.name);
}

void MainView::exportSongs (std::vector<std::pair<juce::String, std::unique_ptr<juce::XmlElement>>> list, std::optional<SetList> set, juce::String suggested)
{
    const auto start = juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile (juce::File::createLegalFileName (suggested) + SongPack::extension);
    chooser = std::make_unique<juce::FileChooser> ("Export to", start, juce::String ("*") + SongPack::extension);
    auto shared = std::make_shared<decltype (list)> (std::move (list));
    juce::Component::SafePointer<MainView> self (this);
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                          [self, shared, set] (const juce::FileChooser& c)
    {
        auto to = c.getResult();
        if (self == nullptr || to == juce::File()) return;
        if (! to.hasFileExtension (SongPack::extension)) to = to.withFileExtension (SongPack::extension);
        self->topBar.setProblem ("Exporting...");
        // Backing tracks can be large, so it is written in the background
        juce::Thread::launch ([self, shared, set, to]
        {
            juce::StringArray leftOut;
            const auto r = SongPack::write (to, *shared, set ? &*set : nullptr, leftOut);
            juce::MessageManager::callAsync ([self, r, leftOut, to]
            {
                if (self == nullptr) return;
                self->topBar.setProblem ({});
                if (r.failed()) return juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Can't export", r.getErrorMessage());
                juce::String text = "Saved as " + to.getFileName() + ". Open it with Import songs... in the song menu.";
                if (! leftOut.isEmpty()) text << "\n\nLeft out: " << leftOut.joinIntoString (", ") << ".";
                juce::AlertWindow::showMessageBoxAsync (leftOut.isEmpty() ? juce::MessageBoxIconType::InfoIcon : juce::MessageBoxIconType::WarningIcon, "Exported", text);
            });
        });
    });
}

void MainView::chooseImport()
{
    chooser = std::make_unique<juce::FileChooser> ("Import songs", juce::File::getSpecialLocation (juce::File::userHomeDirectory), juce::String ("*") + SongPack::extension);
    juce::Component::SafePointer<MainView> self (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [self] (const juce::FileChooser& c)
    {
        if (self != nullptr && c.getResult().existsAsFile()) self->importPack (c.getResult());
    });
}

void MainView::importPack (const juce::File& file, std::function<void (juce::StringArray)> done)
{
    juce::String problem;
    std::shared_ptr<SongPack> pack (SongPack::open (file, problem));
    if (pack == nullptr) return juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Can't import", problem);

    juce::Component::SafePointer<MainView> self (this);
    const auto install = [self, pack, done] (bool replace)
    {
        if (self == nullptr) return;
        juce::StringArray added;
        const auto r = pack->install (self->songs, self->setLists, self->backingTracksFolder(), replace, added);
        if (r.failed()) return juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Can't import", r.getErrorMessage());

        // What it uses that isn't here
        juce::String text = "Added " + added.joinIntoString (", ") + ".";
        const auto packs = pack->missingPacks();
        if (! packs.isEmpty()) text << "\n\nIt uses sample packs that aren't on this computer: " << packs.joinIntoString (", ") << ". They can be downloaded now.";
        juce::StringArray plugins;
        std::vector<juce::PluginDescription> known = self->plugins->instruments();
        for (auto& e : self->plugins->effects()) known.push_back (e);
        for (const auto& p : pack->pluginsUsed())
            if (std::none_of (known.begin(), known.end(), [&] (auto& d) { return d.name == p; })) plugins.add (p);
        if (! plugins.isEmpty()) text << "\n\nIt uses plugins that EasyKeys hasn't found here: " << plugins.joinIntoString (", ") << ".";
        if (done) done (added);
        if (packs.isEmpty())
            return juce::AlertWindow::showMessageBoxAsync (plugins.isEmpty() ? juce::MessageBoxIconType::InfoIcon : juce::MessageBoxIconType::WarningIcon, "Imported", text);
        auto o = juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::WarningIcon).withTitle ("Imported").withMessage (text)
                     .withButton ("Get sample packs", 1).withButton ("Later", 0).withAssociatedComponent (self.getComponent());
        juce::AlertWindow::showAsync (o, [self] (int result) { if (self != nullptr && result == 1) self->showSamplePacks(); });
    };

    const auto clashes = pack->clashes (songs, setLists);
    if (clashes.isEmpty()) return install (false);
    auto options = juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::QuestionIcon).withTitle ("Some names are taken")
                       .withMessage ("You have " + juce::String (clashes.size() == 1 ? "one" : "some") + " with the same name already: " + clashes.joinIntoString (", ")
                                     + ".\n\nReplace yours, or keep both, with a number added to the names of the new ones?")
                       .withButton ("Replace", 1).withButton ("Keep both", 2).withButton ("Cancel", 0).withAssociatedComponent (this);
    juce::AlertWindow::showAsync (options, [install] (int result)
    {
        if (result == 1) install (true);
        else if (result == 2) install (false);
    });
}

void MainView::remember (const juce::String& name)
{
    if (name.isEmpty()) return;
    const auto file = juce::File::createLegalFileName (name); // as the library has it
    usedSongs.removeString (file);
    usedSongs.insert (0, file);
    usedSongs.removeRange (mostRecent, usedSongs.size());
}

void MainView::openSong (const juce::String& name)
{
    leaveInput();
    if (name.isEmpty())
    {
        song.clear();
        layoutsChanged();
        soundNewLayout();
        cleanSong = song.saveState()->toString();
    }
    else
    {
        const auto xml = songs.read (name);
        if (xml == nullptr || ! song.loadState (*xml)) return topBar.setProblem (saved::problem (name, xml.get()));
        song.name = name;
        remember (name);
        layoutsChanged();
        cleanSong = song.saveState()->toString();
    }
    topBar.setProblem ({});
    openInputs();
    layouts.setEdited (false);
    keyboard.takeFocus();
}

//==============================================================================
juce::File MainView::recordingsFolder() const { return songs.where().getSiblingFile ("Recordings"); }

juce::File MainView::recordingFile (const juce::String& suffix) const
{
    const auto name = juce::File::createLegalFileName (song.name.isEmpty() ? juce::String ("Untitled song") : song.name);
    const auto when = juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H.%M");
    return recordingsFolder().getChildFile (name + " " + when + suffix + ".flac").getNonexistentSibling (true);
}

void MainView::toggleRecording()
{
    auto& r = host.recorder;
    if (r.isRecording()) { r.stop(); startedByTrack = false; return; }
    if (! r.start (recordingFile()))
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Can't record", r.problem());
}

void MainView::showRecordMenu()
{
    auto& r = host.recorder;
    juce::PopupMenu m;
    m.addItem ("Record with the backing track", true, recordWithTrack, [this] { setRecordWithTrack (! recordWithTrack); });
    juce::PopupMenu keep;
    for (const auto minutes : { 0, 1, 2, 5, 10 })
        keep.addItem (minutes == 0 ? juce::String ("Not at all") : juce::String (minutes) + (minutes == 1 ? " minute" : " minutes") + ", using "
                          + juce::String (juce::roundToInt (minutes * 60.0 * 48000.0 * 6.0 / 1.0e6)) + " MB",
                      true, r.keepsMinutes() == minutes, [this, minutes] { host.recorder.keepLast (minutes); saveSession(); });
    m.addSubMenu ("Keep the last minutes", keep);
    const auto kept = (int) r.keptSeconds();
    if (r.keepsMinutes() > 0)
        m.addItem (r.isSaving() ? juce::String ("Saving...")
                                : kept < 1 ? juce::String ("Save the last minutes (nothing yet)")
                                           : "Save the last " + juce::String (kept / 60) + ":" + juce::String (kept % 60).paddedLeft ('0', 2),
                   kept >= 1 && ! r.isSaving(), false, [this]
                   {
                       if (! host.recorder.saveKept (recordingFile (" (kept)")))
                           juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Can't save", "There is nothing kept to save yet.");
                   });
    m.addSeparator();
    m.addItem ("Open the Recordings folder", [this]
    {
        recordingsFolder().createDirectory();
        recordingsFolder().startAsProcess();
    });
    if (const auto p = r.problem(); p.isNotEmpty()) { m.addSeparator(); m.addItem (p, false, false, nullptr); }
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (topBar.recordMenuButton()));
}

double MainView::pressedAt()
{
    const auto since = (juce::Time::getCurrentTime() - juce::Desktop::getInstance().getMainMouseSource().getLastMouseDownTime()).inMilliseconds();
    return juce::Time::getMillisecondCounterHiRes() - (since > 0 && since < 200 ? (double) since : 0.0);
}

void MainView::tapTempo (double when)
{
    if (taps.tap (when) == 1) numPlaces = 0;
    const auto now = juce::Time::getMillisecondCounterHiRes();
    const auto plays = song.track.isPlaying() && host.dawTempo <= 0.0; // a DAW has its own beat
    if (plays)
    {
        // Each reading is as coarse as a block, so all of them count
        const auto ahead = song.track.position() - (now + host.behindMs()) / 1000.0;
        if (numPlaces > 0 && std::abs (ahead - trackAhead) > 0.1) numPlaces = 0; // it has been moved, or gone round
        ++numPlaces;
        trackAhead += (ahead - trackAhead) / numPlaces;
    }
    else numPlaces = 0;

    const auto& found = taps.found();
    if (! found) return;
    song.setTempo (juce::jlimit (40.0, 240.0, found->bpm));
    if (plays && taps.count() >= 4)
    {
        // The first tap was the first of a bar. The bar nearest the middle of the taps is the one to go by, as the tempo that
        // is played may be rounded; from there back to the first one in the recording.
        const auto each = 60.0 / found->bpm;
        const auto inBar = song.beatsInBar.choiceIndex() + 2;
        const auto middle = std::floor ((taps.lastTap() - found->firstBeat) / 2000.0 / each / inBar) * inBar;
        const auto place = trackAhead + found->firstBeat / 1000.0 + middle * each;
        const auto bar = inBar * 60.0 / (double) song.tempo.natural(), first = place - std::floor (place / bar) * bar;
        song.track.firstBeat = bar - first < 0.03 ? 0.0 : first;
    }
    layouts.showBeat (song.beatNow());
}

void MainView::stepThrough (int direction)
{
    if (song.sync()) layoutsChanged(); // a program change may have come just before
    juce::String problem;
    const auto moved = sets.step (direction, problem);
    if (moved == SetPlayer::Step::song)        songSwitched();
    else if (moved == SetPlayer::Step::layout) layoutsChanged();
    showSetPosition();
    if (problem.isNotEmpty()) topBar.setProblem (problem);
}

void MainView::songSwitched()
{
    leaveInput();
    layoutsChanged();
    cleanSong = sets.cleanState();
    remember (song.name);
    layouts.setEdited (song.saveState()->toString() != cleanSong);
    notesView.update();
    showSetPosition();
    topBar.setProblem ({});
    openInputs();
    keyboard.takeFocus();
}

void MainView::showSetPosition()
{
    const auto running = sets.isRunning();
    layouts.showSet (running ? sets.position() : -1, running ? sets.list().songs.size() : 0);
    if (auto* v = setsDialog != nullptr ? dynamic_cast<SetListsView*> (setsDialog->getContentComponent()) : nullptr)
        v->showPlaying (running ? sets.list().name : juce::String(), sets.position());
}

void MainView::playSet (const SetList& list, int position)
{
    if (sets.isRunning() && sets.list().name == list.name)
    {
        sets.update (list);
        if (position == sets.position()) return showSetPosition();
        if (const auto why = sets.jump (position); why.isNotEmpty()) return topBar.setProblem (why);
        return songSwitched();
    }
    juce::Component::SafePointer<MainView> self (this);
    const auto start = [self, list, position]
    {
        if (self == nullptr) return;
        const auto why = self->sets.start (list, position);
        if (self->sets.isRunning()) self->songSwitched();
        else                        self->showSetPosition();
        self->topBar.setProblem (why);
    };
    if (sets.isRunning()) leaveSet (start);
    else                  offerToSave (start);
}

void MainView::leaveSet (std::function<void()> then)
{
    juce::Component::SafePointer<MainView> self (this);
    const auto finish = [self, then]
    {
        if (self == nullptr) return;
        self->sets.stop();
        self->showSetPosition();
        if (then) then();
    };
    const auto changed = sets.isRunning() ? sets.editedSongs() : juce::StringArray();
    if (changed.isEmpty()) return finish();

    const auto title = changed.size() == 1 ? "Save the changes to \"" + changed[0] + "\"?"
                                           : "Save the changes to " + juce::String (changed.size()) + " songs?";
    const auto message = changed.size() == 1 ? juce::String ("It was changed during the set. Otherwise the changes are lost when the set ends.")
                                             : "They were changed during the set: " + changed.joinIntoString (", ") + ". Otherwise the changes are lost when the set ends.";
    juce::AlertWindow::showAsync (juce::MessageBoxOptions().withTitle (title).withMessage (message)
                                      .withButton ("Save", 1).withButton ("Don't save", 2).withButton ("Cancel", 0)
                                      .withAssociatedComponent (this),
                                  [self, finish] (int choice)
                                  {
                                      if (self == nullptr || choice == 0) return;
                                      if (choice == 1)
                                      {
                                          if (const auto r = self->sets.saveEdits(); r.failed()) return self->topBar.setProblem (r.getErrorMessage());
                                          self->cleanSong = self->song.saveState()->toString();
                                          self->layouts.setEdited (false);
                                      }
                                      finish();
                                  });
}

void MainView::showSetLists()
{
    if (setsDialog != nullptr) { setsDialog->toFront (true); return; }
    auto* v = new SetListsView (setLists, songs);
    v->onPlay = [this] (const SetList& s, int p) { playSet (s, p); };
    v->onChanged = [this] (const SetList& s) { sets.update (s); showSetPosition(); };
    v->onRenamed = [this] (const juce::String& from, const juce::String& to) { sets.renamed (from, to); showSetPosition(); };
    v->onExport = [this] (const SetList& s) { exportSet (s); };
    if (sets.isRunning()) v->choose (sets.list().name);
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (v);
    o.dialogTitle = "Set lists";
    o.dialogBackgroundColour = theme::panel;
    o.componentToCentreAround = this;
    o.useNativeTitleBar = true;
    o.resizable = false;
    setsDialog = o.launchAsync();
    showSetPosition();
}

void MainView::showSongs()
{
    if (songsDialog != nullptr) { songsDialog->toFront (true); return; }
    auto* v = new SongsView (songs, setLists);
    v->openSong = [this] { return song.name; };
    v->isInPlayingSet = [this] (const juce::String& n) { return sets.isRunning() && sets.list().songs.contains (n); };
    v->onOpen = [this] (const juce::String& name)
    {
        const auto open = [self = juce::Component::SafePointer<MainView> (this), name]
        {
            if (self == nullptr) return;
            self->openSong (name);
            if (auto* d = self->songsDialog.getComponent()) d->repaint();
        };
        if (sets.isRunning()) leaveSet (open); // which asks about this one too
        else                  offerToSave (open);
    };
    v->onRenamed = [this] (const juce::String& from, const juce::String& to) { songRenamed (from, to); };
    v->onDeleted = [this] (const juce::StringArray& gone) { songsDeleted (gone); };
    v->onExport = [this] (const juce::StringArray& names)
    {
        std::vector<std::pair<juce::String, std::unique_ptr<juce::XmlElement>>> list;
        for (const auto& n : names) list.emplace_back (n, n == song.name ? song.saveState() : songs.read (n)); // the open one as it is now
        exportSongs (std::move (list), std::nullopt, names.size() == 1 ? names[0] : juce::String ("Songs"));
    };
    if (song.name.isNotEmpty()) v->select ({ song.name });
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (v);
    o.dialogTitle = "Songs";
    o.dialogBackgroundColour = theme::panel;
    o.componentToCentreAround = this;
    o.useNativeTitleBar = true;
    o.resizable = false;
    songsDialog = o.launchAsync();
}

void MainView::songRenamed (const juce::String& from, const juce::String& to)
{
    if (const auto i = usedSongs.indexOf (juce::File::createLegalFileName (from)); i >= 0) usedSongs.set (i, juce::File::createLegalFileName (to));
    if (song.name == from)
    {
        // Renaming isn't a change to save
        song.name = to;
        if (auto clean = juce::parseXML (cleanSong)) { clean->setAttribute ("name", to); cleanSong = clean->toString(); }
        layouts.update();
    }
    if (auto* v = setsDialog != nullptr ? dynamic_cast<SetListsView*> (setsDialog->getContentComponent()) : nullptr) v->refresh(); // its lists have changed
    saveSession();
}

void MainView::songsDeleted (const juce::StringArray& gone)
{
    if (gone.contains (song.name))
    {
        cleanSong = {}; // still open, but no longer saved
        layouts.setEdited (true);
    }
    saveSession();
}

void MainView::offerToSave (std::function<void()> then)
{
    if (song.saveState()->toString() == cleanSong) return then();
    juce::Component::SafePointer<MainView> self (this);
    const auto title = song.name.isEmpty() ? juce::String ("Save this song first?") : "Save the changes to \"" + song.name + "\"?";
    juce::AlertWindow::showAsync (juce::MessageBoxOptions().withTitle (title)
                                      .withMessage ("Otherwise they will be lost when the other song opens.")
                                      .withButton ("Save", 1).withButton ("Don't save", 2).withButton ("Cancel", 0)
                                      .withAssociatedComponent (this),
                                  [self, then] (int choice)
                                  {
                                      if (self == nullptr || choice == 0) return;
                                      if (choice == 2) return then();
                                      if (self->song.name.isEmpty()) return self->askToSave (Saving::song, then);
                                      if (const auto r = self->songs.save (self->song.name, self->song); r.failed())
                                          return self->topBar.setProblem (r.getErrorMessage());
                                      self->remember (self->song.name);
                                      then();
                                  });
}

//==============================================================================
void MainView::loadSound (int entry)
{
    if (! juce::isPositiveAndBelow (entry, (int) library.entries().size())) return;
    const auto e = library.entries()[(size_t) entry];
    auto* arp = e.isKeysplit ? nullptr : part->sound().arpeggiator();
    const auto arpBefore = arp != nullptr ? arp->saveState() : nullptr;
    auto* seq = e.isKeysplit ? nullptr : part->sound().sequencer();
    const auto seqBefore = seq != nullptr && ! seq->isAsBrought() ? seq->saveState() : nullptr; // one that came with a drum machine goes with it

    beforeSurprise.clear(); // "back" goes to before the surprises of this sound, not another
    if (e.isKeysplit ? library.load (entry, keysplit()) : library.load (entry, part->sound()))
    {
        // A sound without an arpeggiator of its own is played with the one there was, so that
        // sounds can be tried out with it
        if (arp != nullptr && arp->isUntouched()) arp->loadState (*arpBefore, true);
        if (seqBefore != nullptr && seq->isUntouched()) seq->loadState (*seqBefore, true); // and the same for the sequencer
        topBar.setProblem ({});
        if (e.isKeysplit)
        {
            if (song.room() < 0) topBar.setProblem ("This song has " + juce::String (song.maxSounds - song.room()) + " sounds, which may be too many for this computer");
            return partsChanged (*keysplit().parts().front());
        }
        part->soundPart().soundName = e.name;
        part->soundPart().soundCategory = e.category;
        lastSounds[e.instrument] = { e.name, e.category };
        part->soundPart().markClean();
        select (*part); // the sound may have brought another instrument
    }
    else
    {
        topBar.setProblem (saved::problem (e.name, e.file.existsAsFile() ? juce::parseXML (e.file).get() : nullptr));
    }
}

void MainView::playInstrument (const juce::String& name)
{
    auto i = library.defaultSound (name);
    if (const auto last = lastSounds.find (name); last != lastSounds.end())
        if (const auto k = library.indexOf (last->second.first, last->second.second); k >= 0) i = k;
    loadSound (i);
}

void MainView::step (int direction)
{
    if (! showsPart()) return; // the sounds aren't on show
    const auto& all = library.entries();
    const auto n = (int) all.size();
    const auto from = library.indexOf (part->soundName, part->soundCategory);
    auto i = from >= 0 ? from : direction > 0 ? n - 1 : 0;
    for (int tries = 0; tries < n; ++tries)
    {
        i = (i + direction + n) % n;
        if (i == from) return; // there is no other, and loading it again would undo what was changed
        if (! all[(size_t) i].isKeysplit && browser.finds (i)) return loadSound (i);
    }
}

void MainView::followControllers()
{
    followPedal();
    if (const auto followed = host.clock.followedTempo(); followed > 0.0)
        if (const auto bpm = juce::jlimit (40.0, 240.0, std::round (followed)); bpm != song.tempo.natural())
            song.tempo.set ((float) ((bpm - 40.0) / 200.0));
    if (const auto daw = host.dawTempo.load(); daw > 0.0) // the song plays at the DAW's exact tempo; its own shows it near enough
    {
        if (const auto bpm = juce::jlimit (40.0, 240.0, std::round (daw)); bpm != song.tempo.natural())
            song.tempo.set ((float) ((bpm - 40.0) / 200.0));
        if (const auto beats = host.dawBeatsInBar.load(); beats >= 2 && beats <= 7 && beats != song.beatsInBar.choiceIndex() + 2)
            song.beatsInBar.set ((float) (beats - 2) / 5.0f);
    }
    song.claimPresses();
    const auto moved = host.takeMoved();
    if (moved.empty()) return;
    song.sync(); // a program change may have come just before
    for (const auto& m : moved)
    {
        if (learnView.take (m.code, m.value)) continue;
        const auto follow = [&] (Param& p) { if (p.learned.code == m.code) p.follow (m.value); };
        song.forEachControl (follow);
        follow (host.mainVolume);
        // Once for each press of a button, and for each change of one that says whether it is down
        const auto pressed = [&] (Param& p)
        {
            if (p.learned.code != m.code) return false;
            const auto before = p.learned.at;
            const auto down = m.value >= 0.5f;
            p.learned.at = m.value;
            return before < 0.0f ? down || p.learned.isLatching : down != (before >= 0.5f) && (down || p.learned.isLatching);
        };
        for (const auto direction : { -1, 1 })
            if (pressed (stepParam (direction))) stepThrough (direction);
        if (pressed (tap)) tapTempo (m.when);
        if (pressed (playSong)) setPlaying (! isPlaying());
        if (pressed (record)) toggleRecording();
        if (pressed (playTrack) && song.track.exists())
        {
            if (song.track.isPlaying()) song.track.pause(); else song.track.play();
        }
        song.forEachModule ([&] (Module& x)
        {
            if (pressed (x.onOff)) x.enabled = ! x.enabled;
            if (auto* board = dynamic_cast<Pedalboard*> (&x); board != nullptr && board->takesPrograms() && Param::isProgram (m.code) && m.value >= 0.5f)
                board->chooseScene (m.code % 256);
        });
    }
}

void MainView::setPlaying (bool plays)
{
    if (plays) return song.startClock();
    song.stopClock();
    song.track.pause(); // which they play along with
}

void MainView::followPedal()
{
    auto isSwitch = false;
    const auto look = [&] (const Param& p) { isSwitch = isSwitch || Param::isSustainPedal (p.learned.code); };
    for (auto* p : { &backStep, &nextStep, &tap, &playSong, &record, &playTrack }) look (*p);
    song.forEachControl (look);
    song.forEachModule ([&] (Module& m) { look (m.onOff); });
    host.usePedalAsSwitch (isSwitch);
}

void MainView::RightClicks::mouseDown (const juce::MouseEvent& e)
{
    if (view.learnView.isOpen())
    {
        // What it outlines it takes clicks for itself, but a box such as the tempo's is in front of it
        for (auto* c = e.originalComponent; c != nullptr && c != &view; c = c->getParentComponent())
            if (auto* p = dynamic_cast<ParamControl*> (c); p != nullptr && p->canLearn() && c->findParentComponentOfClass<juce::CallOutBox>() != nullptr) return view.learnView.choose (c);
        return;
    }
    if (! e.mods.isPopupMenu()) return;
    for (auto* c = e.originalComponent; c != nullptr && c != &view; c = c->getParentComponent())
        if (auto* p = dynamic_cast<ParamControl*> (c))
        {
            if (p->canLearn() && ! p->hasMenuOfItsOwn()) view.offerToLearn ({ c }, *c);
            return;
        }
        else if (auto* graph = dynamic_cast<GraphView*> (c); graph != nullptr && ! graph->learnable().empty())
        {
            // Such as a joystick: each way it is dragged can follow a controller of its own
            view.offerToLearn (graph->learnable(), *c);
            return;
        }
}

void MainView::offerToLearn (const std::vector<juce::Component*>& controls, juce::Component& near)
{
    juce::PopupMenu m;
    std::vector<juce::Component::SafePointer<juce::Component>> safe;
    for (size_t i = 0; i < controls.size(); ++i)
    {
        const auto& p = dynamic_cast<ParamControl&> (*controls[i]).controlled();
        const auto base = (int) i * 2 + 1;
        m.addSectionHeader (p.spec.name);
        m.addItem (base, "MIDI learn...");
        if (p.learned.code >= 0) m.addItem (base + 1, "Stop following " + Param::nameOfController (p.learned.code));
        safe.emplace_back (controls[i]);
    }
    juce::Component::SafePointer<MainView> self (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (near), [self, safe] (int r)
    {
        if (self == nullptr || r <= 0) return;
        const auto i = (size_t) (r - 1) / 2;
        if (i >= safe.size() || safe[i] == nullptr) return;
        auto* control = safe[i].getComponent();
        if (r % 2 == 0) return dynamic_cast<ParamControl&> (*control).controlled().forget();
        self->learnView.open (control);
        self->topBar.showLearning (true);
    });
}

bool MainView::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::leftKey)  { step (-1); return true; }
    if (k == juce::KeyPress::rightKey) { step (1); return true; }
    if (k == juce::KeyPress::pageUpKey)   { stepThrough (-1); return true; }
    if (k == juce::KeyPress::pageDownKey) { stepThrough (1); return true; }
    if (const auto digit = k.getTextCharacter(); digit >= '1' && digit <= '9' && ! k.getModifiers().isAnyModifierKeyDown())
    {
        selectLayout (digit - '1');
        return true;
    }
    if (k == juce::KeyPress::spaceKey && song.track.exists())
    {
        if (song.track.isPlaying()) song.track.pause(); else song.track.play();
        return true;
    }
    if (k == juce::KeyPress::spaceKey) { setPlaying (! isPlaying()); return true; }
    if (k == juce::KeyPress::escapeKey && learnView.isOpen()) { learnView.close(); return true; }
    if (k == juce::KeyPress::escapeKey && stageView != nullptr) { stageView = nullptr; return true; }
    if (k == juce::KeyPress::escapeKey) { host.panic(); return true; }
    if (k == juce::KeyPress ('s', juce::ModifierKeys::commandModifier, 0)) { chooseWhatToSave(); return true; }
    return false;
}

void MainView::chooseWhatToSave()
{
    juce::PopupMenu m;
    m.addItem (1, "Save the song, with every layout");
    m.addItem (2, "Save this layout's keysplit", keysplit().parts().size() > 1 || keysplit().name.isNotEmpty());
    m.addItem (3, "Save only " + part->soundName);
    juce::Component::SafePointer<MainView> self (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (topBar.saveButton()),
                     [self] (int r) { if (self != nullptr && r > 0) self->askToSave ((Saving) (r - 1)); });
}

bool MainView::isInPart (const Module& m) const
{
    if (input != nullptr && input->chain.positionOf (m) >= 0) return true; // or in the input that is on show
    if (showsMix() && song.mix.positionOf (m) >= 0) return true;
    const auto& chain = part->sound();
    return &m == &chain.instrument() || chain.positionOf (m) >= 0 || static_cast<const Module*> (chain.arpeggiator()) == &m || static_cast<const Module*> (chain.sequencer()) == &m;
}

bool MainView::loadPreset (Module& m, const juce::String& name)
{
    if (! isInPart (m)) return false;
    beforeSurprise.erase (&m);
    if (&m == &part->sound().instrument())
    {
        // As if it were chosen in the list, which it is in too
        const auto i = library.indexOf (name, PatchLibrary::presetCategory (PatchLibrary::instrumentOf (*m.saveState())));
        if (i >= 0 && library.entries()[(size_t) i].isPreset) { loadSound (i); return &part->sound().instrument() == &m; }
    }
    if (! library.loadPreset (name, m)) { topBar.setProblem ("\"" + name + "\" could not be read. It may be from a newer EasyKeys"); return false; }
    topBar.setProblem ({});
    const auto* shown = dynamic_cast<ModulePanel*> (panel.get());
    show (m, shown != nullptr && &shown->shows() == &m ? shown->currentPage() : 0);
    showName();
    return true;
}

juce::Result MainView::savePreset (Module& m, const juce::String& name)
{
    if (! isInPart (m)) return juce::Result::fail ("It is no longer there");
    const auto r = library.savePreset (name, m);
    if (r.failed()) { topBar.setProblem (r.getErrorMessage()); return r; }
    topBar.setProblem ({});
    if (&m == &part->sound().instrument())
    {
        const auto instrument = PatchLibrary::instrumentOf (*m.saveState());
        part->soundPart().soundName = name;
        part->soundPart().soundCategory = PatchLibrary::presetCategory (instrument);
        lastSounds[instrument] = { part->soundName, part->soundCategory };
        part->soundPart().markClean();
    }
    browser.refresh();
    refreshNames();
    return r;
}

void MainView::showSurprise (Module& m, juce::Component& button)
{
    if (! isInPart (m)) return;
    const auto undo = beforeSurprise.find (&m);
    juce::PopupMenu menu;
    menu.addSectionHeader ("Changes only what can't spoil the sound");
    menu.addItem (1, "A new sound");
    menu.addItem (2, "A little different");
    menu.addItem (3, "Very different");
    menu.addSeparator();
    menu.addItem (4, "Back to how it was", undo != beforeSurprise.end() && undo->second != nullptr);
    juce::Component::SafePointer<MainView> self (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (button), [self, target = part, module = &m] (int r)
    {
        if (self == nullptr || r <= 0 || self->part != target || ! self->isInPart (*module)) return;
        if (r == 4)
        {
            if (auto it = self->beforeSurprise.find (module); it != self->beforeSurprise.end() && it->second != nullptr)
            {
                module->loadState (*it->second, true);
                self->beforeSurprise.erase (it);
            }
        }
        else
        {
            juce::MouseCursor::showWaitCursor();
            const auto result = randomizer::make (*module, r == 1 ? randomizer::How::fresh : r == 2 ? randomizer::How::little : randomizer::How::lot, self->surpriseRandom);
            juce::MouseCursor::hideWaitCursor();
            if (! result.found)
            {
                juce::AlertWindow::showAsync (juce::MessageBoxOptions().withTitle ("No new sound this time").withMessage ("Every one tried was silent or too loud. Try again?")
                                                  .withButton ("OK", 0).withAssociatedComponent (self), nullptr);
                return;
            }
            // Only the first change is kept to go back to, so that "back" is to the sound before the surprises
            if (self->beforeSurprise.find (module) == self->beforeSurprise.end()) self->beforeSurprise[module] = module->saveState();
            for (const auto& [p, v] : result.values) p->set (v);
        }
        const auto* shown = dynamic_cast<ModulePanel*> (self->panel.get());
        if (shown != nullptr && &shown->shows() == module) self->show (*module, shown->currentPage());
        self->showName();
    });
}

void MainView::showPresets (Module& m, juce::Component& button)
{
    if (! isInPart (m)) return;
    constexpr int saveItem = 1, startItem = 2, importFrom = 10, loadFrom = 100, deleteFrom = 10000, readyFrom = 20000;
    const auto names = library.presetsOf (PatchLibrary::presetKey (m));
    const auto ready = m.factoryPresets();
    juce::PopupMenu menu, remove;
    if (! ready.empty())
    {
        menu.addSectionHeader ("Ready-made");
        for (int i = 0; i < (int) ready.size();)
        {
            if (ready[(size_t) i].group.isEmpty()) { menu.addItem (readyFrom + i, ready[(size_t) i].name); ++i; continue; }
            juce::PopupMenu group;
            const auto name = ready[(size_t) i].group;
            for (; i < (int) ready.size() && ready[(size_t) i].group == name; ++i) group.addItem (readyFrom + i, ready[(size_t) i].name);
            menu.addSubMenu (name, group);
        }
    }
    menu.addSectionHeader ((ready.empty() ? "Presets of " : "Your presets of ") + m.displayName());
    for (int i = 0; i < names.size(); ++i) menu.addItem (loadFrom + i, names[i]);
    if (names.isEmpty()) menu.addItem (-1, "None saved yet", false);
    menu.addSeparator();
    menu.addItem (saveItem, "Save these settings as a preset...");
    for (int i = 0; i < names.size(); ++i) remove.addItem (deleteFrom + i, names[i]);
    menu.addSubMenu ("Delete a preset", remove, ! names.isEmpty());
    if (dynamic_cast<PluginModule*> (&m) == nullptr && dynamic_cast<PlayerModule*> (&m) == nullptr) // they have more than settings
        menu.addItem (startItem, "Start again from its plain settings");
    const auto instrument = PatchLibrary::instrumentOf (*m.saveState());
    for (const auto& f : preset::formats())
        if (instrument == f.instrument) menu.addItem (importFrom + (int) f.kind, juce::String ("Import Presets made for ") + f.madeFor + "...");

    juce::Component::SafePointer<MainView> self (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (button), [self, target = part, module = &m, names, ready] (int r)
    {
        if (self == nullptr || r <= 0 || self->part != target || ! self->isInPart (*module)) return; // something else is being worked on now
        if (r == saveItem) return self->askPresetName (*module);
        if (r == startItem || r >= readyFrom)
        {
            if (r >= readyFrom) module->applyPreset (ready[(size_t) (r - readyFrom)]); else module->apply ({});
            const auto* shown = dynamic_cast<ModulePanel*> (self->panel.get());
            if (shown != nullptr && &shown->shows() == module) self->show (*module, shown->currentPage());
            return self->showName();
        }
        if (r >= importFrom && r < loadFrom) return self->importPresets ((preset::Kind) (r - importFrom));
        if (r >= deleteFrom && r < readyFrom)
        {
            const auto name = names[r - deleteFrom];
            juce::AlertWindow::showAsync (juce::MessageBoxOptions().withTitle ("Delete \"" + name + "\"?").withMessage ("It goes to the Trash.")
                                              .withButton ("Delete", 1).withButton ("Keep it", 0).withAssociatedComponent (self),
                                          [self, name, id = PatchLibrary::presetKey (*module)] (int choice)
            {
                if (self == nullptr || choice != 1) return;
                self->library.removePreset (name, id);
                self->browser.refresh();
                self->refreshNames();
            });
            return;
        }
        self->loadPreset (*module, names[r - loadFrom]);
    });
}

void MainView::askPresetName (Module& m)
{
    const auto isInstrument = &m == &part->sound().instrument();
    dialog = std::make_unique<juce::AlertWindow> ("Save a preset of " + m.displayName(),
                                                  "Only its settings are saved, so that it can be used with any sound. "
                                                  + juce::String (isInstrument ? "It is in the list of sounds too." : "Its Presets button brings it back."),
                                                  juce::MessageBoxIconType::NoIcon, this);
    dialog->addTextEditor ("name", isInstrument ? part->soundName : juce::String());
    dialog->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    dialog->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<MainView> self (this);
    dialog->enterModalState (true, juce::ModalCallbackFunction::create ([self, target = part, module = &m] (int result)
    {
        if (self == nullptr || self->dialog == nullptr) return;
        const auto name = self->dialog->getTextEditorContents ("name").trim();
        self->closeDialog();
        if (result == 0 || self->part != target || ! self->isInPart (*module)) return;
        if (! self->library.presetExists (name, PatchLibrary::presetKey (*module))) { self->savePreset (*module, name); return; }
        juce::AlertWindow::showAsync (juce::MessageBoxOptions().withTitle ("Replace \"" + name + "\"?")
                                          .withMessage ("You already have a preset of " + module->displayName() + " with this name.")
                                          .withButton ("Replace", 1).withButton ("Keep it", 0).withAssociatedComponent (self),
                                      [self, target, module, name] (int choice)
        {
            if (self != nullptr && choice == 1 && self->part == target && self->isInPart (*module)) self->savePreset (*module, name);
        });
    }), false);
}

void MainView::askToSave (Saving what, std::function<void()> afterwards)
{
    static constexpr const char* titles[] { "Save song", "Save keysplit", "Save sound" };
    static constexpr const char* messages[] { "Every layout is saved, with its sounds, the audio inputs, the mixer and the effects on the whole song.",
                                              "Every sound, its keys and its mixer settings are saved together.",
                                              "The instrument and its effects are saved together." };
    static constexpr const char* clashes[] { "You already have a song with this name.", "You already have a keysplit with this name.",
                                             "You already have a sound with this name." };
    dialog = std::make_unique<juce::AlertWindow> (titles[(int) what], messages[(int) what], juce::MessageBoxIconType::NoIcon, this);
    dialog->addTextEditor ("name", what == Saving::song ? song.name : what == Saving::keysplit ? keysplit().name : part->soundName);
    dialog->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    dialog->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));

    juce::Component::SafePointer<MainView> self (this);
    dialog->enterModalState (true, juce::ModalCallbackFunction::create (
        [self, what, afterwards, layout = &song.current(), target = part] (int result)
    {
        if (self == nullptr || self->dialog == nullptr) return;
        auto& v = *self;
        const auto name = v.dialog->getTextEditorContents ("name").trim();
        v.closeDialog();
        if (result == 0) return;

        // The keyboard can switch layouts while the question is open, so go by what it was about
        const auto stillThere = [self, layout, target]
        {
            if (self == nullptr || self->song.indexOf (*layout) < 0) return false;
            const auto& parts = layout->keysplit.parts();
            return std::find (parts.begin(), parts.end(), target) != parts.end();
        };
        if (! stillThere()) return;

        const auto write = [self, name, what, layout, target, afterwards, stillThere]
        {
            if (! stillThere()) return;
            auto& view = *self;
            const auto r = what == Saving::song       ? view.songs.save (name, view.song)
                           : what == Saving::keysplit ? view.library.save (name, layout->keysplit)
                                                      : view.library.save (name, target->sound());
            if (r.failed()) return view.topBar.setProblem (r.getErrorMessage());
            view.topBar.setProblem ({});
            if (what == Saving::song)
            {
                view.remember (name);
                view.cleanSong = view.song.saveState()->toString();
                view.layouts.setEdited (false);
                view.layouts.update();
            }
            else if (what == Saving::keysplit)
            {
                layout->keysplit.name = name;
            }
            else
            {
                target->soundPart().soundName = name;
                target->soundPart().soundCategory = PatchLibrary::userCategory;
                target->soundPart().markClean();
            }
            if (what != Saving::song) view.browser.refresh();
            view.refreshNames();
            if (afterwards) afterwards();
        };

        // Saving over what is open is what Save means. Anything else needs asking.
        const auto isOpen = what == Saving::song       ? v.song.name == name
                            : what == Saving::keysplit ? layout->keysplit.name == name
                                                       : target->soundPart().soundCategory == PatchLibrary::userCategory && target->soundPart().soundName == name;
        const auto taken = what == Saving::song ? v.songs.exists (name) : v.library.exists (name, what == Saving::keysplit);
        if (isOpen || ! taken) return write();

        juce::AlertWindow::showAsync (juce::MessageBoxOptions().withTitle ("Replace \"" + name + "\"?")
                                          .withMessage (clashes[(int) what])
                                          .withButton ("Replace", 1).withButton ("Keep it", 0).withAssociatedComponent (self),
                                      [write] (int choice) { if (choice == 1) write(); });
    }), false);
}

/** JUCE's own page, and under it how well the sound is keeping up. */
struct AudioSettings final : juce::Component, private juce::Timer
{
    AudioSettings (AudioHost& h, std::unique_ptr<juce::Component> c, MainView& v) : devices (h.devices), chooser (std::move (c)), keyboards (h), view (v)
    {
        addAndMakeVisible (*chooser);
        // Other programs: off unless the player says so here
        control.setButtonText ("Let other programs on this computer control EasyKeys");
        control.setToggleState (view.controlAllowed(), juce::dontSendNotification);
        control.onClick = [this]
        {
            const auto r = view.allowControl (control.getToggleState());
            control.setToggleState (view.controlAllowed(), juce::dontSendNotification);
            showControl (r.failed() ? r.getErrorMessage() : juce::String());
        };
        addAndMakeVisible (control);
        controlInfo.setFont (theme::body (14.0f));
        controlInfo.setColour (juce::Label::textColourId, theme::dim);
        controlInfo.setJustificationType (juce::Justification::topLeft);
        controlInfo.setMinimumHorizontalScale (1.0f);
        addAndMakeVisible (controlInfo);
        showControl ({});
        addAndMakeVisible (keyboards);
        addAndMakeVisible (health);
        health.setFont (theme::body (15.0f));
        health.setColour (juce::Label::textColourId, theme::dim);
        health.setJustificationType (juce::Justification::topLeft);
        health.setMinimumHorizontalScale (1.0f);
        keyboards.onCountChanged = [this] { fit(); };
        fit();
        timerCallback();
        startTimer (500);
    }

    void fit() { setSize (chooser->getWidth(), chooser->getHeight() + KeyboardNumbers::heightFor (keyboards.count()) + healthHeight + controlHeight); }

    void showControl (const juce::String& problem)
    {
        const auto* c = view.controller();
        controlInfo.setText (problem.isNotEmpty() ? problem
                             : c != nullptr ? "On, at port " + juce::String (c->port()) + " of this computer only. Programs need the key in "
                                              + c->infoFile().getFullPathName() + ", which only you can read; it is new each time this starts."
                                            : juce::String ("Scripts and assistants (such as Claude Code) could then change sounds, settings, layouts and "
                                                            "songs, as you can. See tools/easykeys-control."),
                             juce::dontSendNotification);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        auto other = r.removeFromBottom (controlHeight).reduced (12, 4);
        control.setBounds (other.removeFromTop (28));
        controlInfo.setBounds (other);
        health.setBounds (r.removeFromBottom (healthHeight).reduced (12, 6));
        keyboards.setBounds (r.removeFromBottom (KeyboardNumbers::heightFor (keyboards.count())));
        chooser->setBounds (r);
    }

private:
    void timerCallback() override
    {
        juce::String s = "EasyKeys " + juce::String (version()) + "\n";
        if (devices.getCurrentAudioDevice() != nullptr) s << "Dropouts since the sound started: " << juce::jmax (0, devices.getXRunCount());
        if (Urgency::state() == Urgency::State::granted) s << "\nYour sound goes before other programs.";
        if (Urgency::state() == Urgency::State::refused) s << "\nThis system doesn't let sound go before other programs, so close busy ones while you play.";
        health.setText (s, juce::dontSendNotification);
    }

    juce::AudioDeviceManager& devices;
    std::unique_ptr<juce::Component> chooser;
    KeyboardNumbers keyboards;
    juce::Label health;
    MainView& view;
    juce::ToggleButton control;
    juce::Label controlInfo;
    static constexpr int controlHeight = 92, healthHeight = 84;
};

juce::PopupMenu MainView::windowSizes()
{
    juce::PopupMenu m;
    if (! windowScale || ! setWindowScale) return m;
    m.addSectionHeader ("Size of this window");
    const auto* screenHere = juce::Desktop::getInstance().getDisplays().getDisplayForRect (getScreenBounds());
    const auto now = windowScale();
    for (const auto scale : windowScales)
    {
        const auto fits = screenHere == nullptr || (nominalWidth * scale <= (float) screenHere->userBounds.getWidth() && nominalHeight * scale <= (float) screenHere->userBounds.getHeight());
        m.addItem (juce::String (scale, 2).trimCharactersAtEnd ("0").trimCharactersAtEnd (".") + "x" + (fits ? "" : " (larger than the screen)"), fits, std::abs (scale - now) < 0.01f,
                   [self = juce::Component::SafePointer<MainView> (this), scale] { if (self != nullptr && self->setWindowScale) self->setWindowScale (scale); });
    }
    m.addSeparator();
    m.addItem ("If the DAW's window stays as it was, close it and open it again", false, false, {});
    return m;
}

void MainView::showAudioSettings()
{
    if (host.isPlugin()) // the DAW's, all but this
        return windowSizes().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (topBar.settingsButton()));
    if (audioDialog != nullptr) { audioDialog->toFront (true); return; }
    auto selector = std::make_unique<juce::AudioDeviceSelectorComponent> (host.devices, 0, song.inputs().empty() ? 0 : AudioHost::maxChannelsIn, 2, 2,
                                                                          false, false, true, false);
    selector->setSize (480, song.inputs().empty() ? 300 : 460);
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (new AudioSettings (host, std::move (selector), *this));
    o.dialogTitle = "Settings";
    o.dialogBackgroundColour = theme::panel;
    o.componentToCentreAround = this;
    o.useNativeTitleBar = true;
    o.resizable = false;
    audioDialog = o.launchAsync();
}

void MainView::chooseWhatToImport()
{
    juce::PopupMenu menu;
    menu.addSectionHeader ("Which synth were they made for?");
    std::vector<std::pair<juce::String, int>> byName;
    for (const auto& f : preset::formats()) byName.emplace_back (juce::String (f.madeFor) + "  (for " + f.instrument + ")", 1 + (int) f.kind);
    std::sort (byName.begin(), byName.end(), [] (const auto& a, const auto& b) { return a.first.compareNatural (b.first) < 0; });
    for (const auto& [name, id] : byName) menu.addItem (id, name);
    constexpr int soundFont = 1000;
    menu.addSectionHeader ("Or General MIDI and other sets of instruments");
    menu.addItem (soundFont, "A SoundFont (.sf2 or .sf3)");
    juce::Component::SafePointer<MainView> self (this);
    const auto where = browser.localAreaToGlobal (browser.getLocalBounds().removeFromTop (44));
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (browser).withTargetScreenArea (where), [self] (int r)
    {
        if (self == nullptr) return;
        if (r == soundFont) self->importSoundFont();
        else if (r > 0) self->importPresets ((preset::Kind) (r - 1));
        else       self->keyboard.takeFocus();
    });
}

void MainView::importSoundFont()
{
    chooser = std::make_unique<juce::FileChooser> ("Choose a SoundFont (.sf2 or .sf3)", juce::File::getSpecialLocation (juce::File::userHomeDirectory), "*.sf2;*.sf3;*.SF2;*.SF3");
    juce::Component::SafePointer<MainView> self (this);
    using B = juce::FileBrowserComponent;
    chooser->launchAsync (B::openMode | B::canSelectFiles, [self] (const juce::FileChooser& c)
    {
        if (self == nullptr || c.getResult() == juce::File()) return;
        juce::String why;
        const auto first = self->library.addSoundFont (c.getResult(), why);
        self->browser.refresh();
        self->refreshNames();
        if (first >= 0) self->loadSound (first);
        else            self->topBar.setProblem (why);
        self->keyboard.takeFocus();
    });
}

void MainView::importPresets (preset::Kind kind)
{
    const auto& format = preset::formatOf (kind);
    const auto files = juce::String (format.files) + ";*.zip";
    chooser = std::make_unique<juce::FileChooser> (juce::String ("Choose presets for ") + format.madeFor, juce::File::getSpecialLocation (juce::File::userHomeDirectory),
                                                   files + ";" + files.toUpperCase());
    juce::Component::SafePointer<MainView> self (this);
    using B = juce::FileBrowserComponent;
    chooser->launchAsync (B::openMode | B::canSelectFiles | B::canSelectMultipleItems, [self, kind] (const juce::FileChooser& c)
    {
        if (self == nullptr || c.getResults().isEmpty()) return;
        const auto first = self->library.importPresets (kind, c.getResults());
        self->browser.refresh();
        if (first >= 0) self->loadSound (first);
        else            self->topBar.setProblem (juce::String ("There are no presets for ") + preset::formatOf (kind).madeFor + " in that file");
        self->keyboard.takeFocus();
    });
}

void MainView::chooseRecording (Module& takes, const juce::String& title, int mostMegabytes, std::function<void (const juce::String&)> give)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    chooser = std::make_unique<juce::FileChooser> (title,
                                                   juce::File::getSpecialLocation (juce::File::userMusicDirectory), formats.getWildcardForAllFormats());
    juce::Component::SafePointer<MainView> self (this);
    using B = juce::FileBrowserComponent;
    chooser->launchAsync (B::openMode | B::canSelectFiles, [self, &takes, mostMegabytes, give = std::move (give)] (const juce::FileChooser& c)
    {
        if (self == nullptr || c.getResult() == juce::File()) return;
        // Only while it is still on show: by now it may have been taken out
        if (! self->isShown (takes)) return;
        if ((double) c.getResult().getSize() > (double) mostMegabytes * 1024 * 1024) { self->topBar.setProblem ("That file is too big"); return; }
        juce::String name;
        const auto done = SampleStore::import (c.getResult(), name, [] { return false; }); // a few seconds of sound, copied at once
        if (done.failed()) { self->topBar.setProblem (done.getErrorMessage()); return; }
        give (name);
        self->keyboard.takeFocus();
    });
}

void MainView::chooseTrack()
{
    const auto folder = song.track.exists() && song.track.file().getParentDirectory().isDirectory()
                            ? song.track.file().getParentDirectory() : juce::File::getSpecialLocation (juce::File::userMusicDirectory);
    chooser = std::make_unique<juce::FileChooser> ("Choose a backing track", folder, song.track.formats.getWildcardForAllFormats());
    juce::Component::SafePointer<MainView> self (this);
    using B = juce::FileBrowserComponent;
    chooser->launchAsync (B::openMode | B::canSelectFiles, [self] (const juce::FileChooser& c)
    {
        if (self == nullptr) return;
        if (c.getResult() != juce::File()) self->setTrack (c.getResult());
        self->keyboard.takeFocus();
    });
}

void MainView::setTrack (const juce::File& f)
{
    if (f == juce::File()) song.track.close(); else song.track.open (f);
    trackChanged();
}

void MainView::trackChanged()
{
    trackBar.update();
    mixer.update();
    if (trackBar.isVisible() == song.track.exists()) return;
    trackBar.setVisible (song.track.exists());
    resized();
}

void MainView::showSamplePacks()
{
    if (packsDialog != nullptr) { packsDialog->toFront (true); return; }
    juce::Component::SafePointer<MainView> self (this);
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (new SamplePacksView (downloads, [self] { if (self != nullptr) self->samplePacksChanged(); }));
    o.dialogTitle = "Downloaded instruments";
    o.dialogBackgroundColour = theme::panel;
    o.componentToCentreAround = this;
    o.useNativeTitleBar = true;
    o.resizable = false;
    packsDialog = o.launchAsync();
}

void MainView::showPlugins()
{
    if (pluginsDialog != nullptr) { pluginsDialog->toFront (true); return; }
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (new PluginsView());
    o.dialogTitle = "Plugins";
    o.dialogBackgroundColour = theme::panel;
    o.componentToCentreAround = this;
    o.useNativeTitleBar = true;
    o.resizable = false;
    pluginsDialog = o.launchAsync();
}

void MainView::pickPlugin (bool instrument, std::function<void (const juce::PluginDescription&)> chosen)
{
    delete pickerDialog.getComponent(); // one at a time, for what it was opened for
    juce::Component::SafePointer<MainView> self (this);
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (new PluginPicker (instrument, std::move (chosen), [self] { if (self != nullptr) self->showPlugins(); }));
    o.dialogTitle = instrument ? "Plugin instruments" : "Plugin effects";
    o.dialogBackgroundColour = theme::panel;
    o.componentToCentreAround = this;
    o.useNativeTitleBar = true;
    o.resizable = true;
    pickerDialog = o.launchAsync();
}

void MainView::playPlugin (const juce::PluginDescription& d)
{
    if (! showsPart()) return;
    if (const auto i = library.indexOfPlugin (d); i >= 0) loadSound (i);
}

void MainView::changeListenerCallback (juce::ChangeBroadcaster*)
{
    if (plugins->isScanning()) return;
    library.rescan();
    browser.refresh();
    const auto retry = [] (const Chain& c) // it may be there now
    {
        const auto look = [] (Module& m) { if (auto* x = dynamic_cast<PluginModule*> (&m); x != nullptr && x->remedy() == Module::Remedy::findPlugin) x->restart(); };
        look (c.instrument());
        for (int i = 0; i < c.numEffects(); ++i) look (c.effectAt (i));
    };
    for (auto* l : song.layouts()) for (auto* p : l->keysplit.parts()) retry (p->chain);
    for (auto* in : song.inputs()) retry (in->chain);
    retry (song.mix);
}

void MainView::samplePacksChanged()
{
    juce::SharedResourcePointer<SampleStore>()->lookAgain(); // for sounds that were waiting for them
    library.rescan();
    browser.refresh();
    refreshNames();
}

void MainView::showCredits()
{
    if (creditsDialog != nullptr) { creditsDialog->toFront (true); return; }
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (new CreditsView());
    o.dialogTitle = "Credits";
    o.dialogBackgroundColour = theme::panel;
    o.componentToCentreAround = this;
    o.useNativeTitleBar = true;
    o.resizable = true;
    creditsDialog = o.launchAsync();
}

//==============================================================================
void MainView::timerCallback()
{
    showName();
    // Writing out a large song takes a while, on the thread that draws, so only if something seems to have changed. Every
    // fifteen seconds it is done regardless, for what can't be seen that way.
    const auto isDue = song.edits() != savedEdits || ++timesSkipped >= 10;
    saveSession (isDue);
}

void MainView::saveSession (bool withSong)
{
    if (withSong)
    {
        savedEdits = song.edits(); // before the state, so that a change in between is seen the next time
        timesSkipped = 0;
        const auto state = song.saveState();
        layouts.setEdited (state->toString() != cleanSong);
        // The song itself is stored, not a reference to its file, so the next start sounds
        // exactly like this one even if nothing was saved or the file has been changed since.
        if (settings != nullptr) settings->setValue ("song", state.get());
    }
    if (settings == nullptr) return;
    settings->setValue ("layout", song.indexOf (song.current()));
    if (const auto set = sets.saveState()) settings->setValue ("set", set.get());
    else                                   settings->removeValue ("set");
    settings->setValue ("volume", host.mainVolume.natural());
    juce::XmlElement learned ("Learned");
    host.mainVolume.saveLearned (learned, "volume");
    backStep.saveLearned (learned, "back");
    nextStep.saveLearned (learned, "next");
    tap.saveLearned (learned, "tap");
    playSong.saveLearned (learned, "play");
    record.saveLearned (learned, "record");
    playTrack.saveLearned (learned, "playTrack");
    settings->setValue ("recordWithTrack", recordWithTrack);
    settings->setValue ("recentSongs", usedSongs.joinIntoString ("\n"));
    settings->setValue ("clockTo", host.clock.sendsTo().joinIntoString ("\n"));
    settings->setValue ("clockFollows", host.clock.follows.load());
    if (host.isPlugin()) settings->setValue ("followsDaw", host.followsDaw.load());
    if (! host.isPlugin()) settings->setValue ("keyboards", host.keyboardNumbers().joinIntoString ("\n")); // a DAW has none
    settings->setValue ("keepMinutes", host.recorder.keepsMinutes());
    settings->setValue ("learned", &learned);
    if (const auto device = host.devices.createStateXml()) settings->setValue ("audioDevice", device.get());
    for (auto* old : { "keysplit", "chain", "soundName", "soundCategory" }) settings->removeValue (old); // now in the song
    if (auto* file = dynamic_cast<juce::PropertiesFile*> (settings)) file->saveIfNeeded();
}

void MainView::reloadSession()
{
    leaveInput();
    restoreSession();
    notesView.update();
    layouts.setEdited (song.saveState()->toString() != cleanSong);
    showSetPosition();
    topBar.setProblem (restoreProblem);
    openInputs();
}

/** What was open when a newer EasyKeys was last used can't be opened here, and this session is about to be saved over it: so
    it goes with the songs, where the newer one finds it. The songs changed in a set that was playing do too. */
void MainView::keepNewer (const juce::XmlElement& open)
{
    juce::StringArray kept;
    const auto keep = [&] (const juce::XmlElement& xml, const juce::String& name)
    {
        const auto first = (name.isEmpty() ? juce::String ("Untitled song") : name) + " (from a newer EasyKeys)";
        auto n = first;
        for (int i = 2; songs.exists (n); ++i) n = first + " " + juce::String (i);
        if (songs.write (n, xml).wasOk()) kept.add (n);
    };
    keep (open, open.getStringAttribute ("name"));
    if (const auto set = settings->getXmlValue ("set"))
        for (auto* e : set->getChildWithTagNameIterator ("Changed"))
            if (auto* changed = e->getChildByName ("Song")) keep (*changed, e->getStringAttribute ("name"));
    restoreProblem = kept.isEmpty() ? juce::String ("The song that was open is from a newer EasyKeys, and could not be kept")
                                    : "The song that was open is from a newer EasyKeys: update this one to open it. It is kept as \"" + kept[0] + "\"";
}

void MainView::restoreSession()
{
    restoreProblem = {};
    if (settings != nullptr)
    {
        recordWithTrack = settings->getBoolValue ("recordWithTrack", false);
        usedSongs = juce::StringArray::fromLines (settings->getValue ("recentSongs"));
        usedSongs.removeEmptyStrings();
        notesView.setTextSize ((float) settings->getDoubleValue ("notesSize", notesView.textSize()));
        host.clock.sendTo ([&] { auto a = juce::StringArray::fromLines (settings->getValue ("clockTo")); a.removeEmptyStrings(); return a; }());
        host.clock.follows = settings->getBoolValue ("clockFollows", false);
        if (host.isPlugin()) host.followsDaw = settings->getBoolValue ("followsDaw", true);
        if (! host.isPlugin()) host.setKeyboardNumbers (juce::StringArray::fromLines (settings->getValue ("keyboards")));
        host.recorder.keepLast (settings->getIntValue ("keepMinutes", 0));
        host.mainVolume.set (AudioHost::positionOf (juce::jlimit (0.0f, 1.0f, (float) settings->getDoubleValue ("volume", 0.8))));
        if (const auto learned = settings->getXmlValue ("learned"))
        {
            host.mainVolume.loadLearned (*learned, "volume");
            backStep.loadLearned (*learned, "back");
            nextStep.loadLearned (*learned, "next");
            tap.loadLearned (*learned, "tap");
            playSong.loadLearned (*learned, "play");
            record.loadLearned (*learned, "record");
            playTrack.loadLearned (*learned, "playTrack");
        }
        for (auto* key : { "song", "keysplit", "chain" }) // the last two as saved by earlier versions
        {
            const auto xml = settings->getXmlValue (key);
            if (xml != nullptr && saved::isNewer (*xml)) { keepNewer (*xml); break; }
            if (xml == nullptr || ! song.loadState (*xml, settings->getIntValue ("layout"))) continue;
            layoutsChanged();
            if (juce::String (key) == "chain")
            {
                part->soundPart().soundName = settings->getValue ("soundName");
                part->soundPart().soundCategory = settings->getValue ("soundCategory");
                refreshNames();
            }
            if (song.name.isNotEmpty())
                if (const auto file = songs.read (song.name)) cleanSong = file->toString();
            if (const auto set = settings->getXmlValue ("set")) sets.restoreState (*set); // with the changes made in it
            showSetPosition();
            return;
        }
    }
    soundNewLayout();
    cleanSong = song.saveState()->toString();
}

} // namespace ek
