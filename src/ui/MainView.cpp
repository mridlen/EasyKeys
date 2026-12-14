#include "MainView.h"
#include "../instruments/ObxfModule.h"
#include "../instruments/Samples.h"

namespace ek
{

MainView::MainView (Song& k, AudioHost& h, PatchLibrary& l, SongLibrary& sl, juce::PropertiesFile* s)
    : song (k), host (h), library (l), songs (sl), settings (s), topBar (h, k.level), browser (l), layouts (k), tabs (k), keyboard (h, k),
      splitView (k, h, { [this] (int a, int b) { return keyboard.keySpan (a, b) + (float) (keyboard.getX() - splitView.getX()); },
                         [this] (float x) { return keyboard.keyAt (x - (float) (keyboard.getX() - splitView.getX())); } }),
      partMixer (k, h), mixer (k), trackBar (k.track),
      learnView (surface, [this] (int code, const Param& except)
      {
          juce::StringArray names;
          const auto look = [&] (const Param& p) { if (&p != &except && p.learned.code == code) names.add (p.spec.name); };
          song.forEachControl (look);
          look (host.mainVolume);
          return names;
      })
{
    juce::LookAndFeel::setDefaultLookAndFeel (&look);
    setLookAndFeel (&look);

    addAndMakeVisible (surface);
    surface.setInterceptsMouseClicks (false, true);
    for (auto* child : std::initializer_list<juce::Component*> { &topBar, &layouts, &tabs, &browser, &keyboard })
        surface.addAndMakeVisible (child);
    surface.addChildComponent (splitView);
    surface.addChildComponent (partMixer);
    surface.addChildComponent (mixer);
    surface.addChildComponent (trackBar);
    surface.addChildComponent (learnView);
    surface.addMouseListener (&rightClicks, true);
    learnView.onClosed = [this] { topBar.showLearning (false); keyboard.takeFocus(); };
    topBar.onLearn = [this] { if (learnView.isOpen()) learnView.close(); else { learnView.open(); topBar.showLearning (true); } };

    browser.onChoose = [this] (int i) { loadSound (i); };
    browser.onInstrument = [this] (const juce::String& name) { playInstrument (name); };
    browser.onDownload = [this] { showSamplePacks(); };
    downloads.onInstalled = [this] { samplePacksChanged(); };
    browser.onImport = [this] { importCartridges(); };
    browser.onDone = [this] { keyboard.takeFocus(); };
    topBar.onStep = [this] (int d) { step (d); };
    topBar.onSave = [this] { chooseWhatToSave(); };
    topBar.onCredits = [this] { showCredits(); };
    topBar.onAudioSettings = [this] { showAudioSettings(); };
    layouts.onSelect = [this] (Layout& l) { selectLayout (song.indexOf (l)); };
    layouts.onAction = [this] (LayoutBar::Action a) { layoutAction (a); };
    layouts.onSongMenu = [this] (juce::Component& b) { showSongMenu (b); };
    layouts.onMixer = [this] { showScreen (screen == Screen::mixer ? Screen::sound : Screen::mixer); };
    mixer.onAdd = [this] (AudioInput::Kind kind) { if (auto* in = addInput (kind)) edit (*in); };
    mixer.onEdit = [this] (AudioInput& in) { edit (in); };
    mixer.onRemove = [this] (AudioInput& in) { removeInput (in); };
    mixer.onAddTrack = trackBar.onChoose = [this] { chooseTrack(); };
    trackBar.onRemove = [this] { setTrack ({}); };
    topBar.onInputs = [this] { song.inputsLive = ! song.inputsLive; };
    tabs.onSelect = [this] (Part& p) { select (p); if (screen == Screen::mixer) showSplit (false); };
    tabs.onAdd = [this] (PartTabs::NewPart where) { addPart (where); };
    tabs.onDivide = [this] (int pieces) { dividePart (pieces); };
    tabs.onToggleSplit = [this] { showSplit (screen != Screen::keysplit); };
    tabs.onToggleMixer = [this] { showScreen (screen != Screen::parts ? Screen::parts : Screen::sound); };
    splitView.onSelect = partMixer.onSelect = [this] (Part& p) { if (part != &p) select (p); };
    splitView.onEdit = partMixer.onEdit = [this] (Part& p) { select (p); showSplit (false); };
    splitView.onRemove = partMixer.onRemove = [this] (Part& p)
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
    setSize (1280, 800);
    startTimer (1500);
    follower = std::make_unique<Follower> ([this]
    {
        if (song.sync()) layoutsChanged();
        topBar.showInputs (! song.inputs().empty(), song.inputsLive);
    });
    controllers = std::make_unique<Follower> ([this] { followControllers(); }, 100);
}

MainView::~MainView()
{
    controllers = nullptr;
    follower = nullptr;
    surface.removeMouseListener (&rightClicks);
    saveSession();
    delete audioDialog.getComponent();
    delete creditsDialog.getComponent();
    delete packsDialog.getComponent();
    dialog = nullptr;
    setLookAndFeel (nullptr);
    juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
}

void MainView::parentHierarchyChanged() { keyboard.takeFocus(); }

void MainView::resized()
{
    const auto scale = juce::jmin ((float) getWidth() / 1280.0f, (float) getHeight() / 800.0f);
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
    browser.setBounds (r.removeFromLeft (240));
    if (inputPanel) inputPanel->setBounds (browser.getBounds());
    r.removeFromLeft (10);
    if (strip) strip->setBounds (r.removeFromTop (54));
    r.removeFromTop (8);
    if (panel) panel->setBounds (r);
}

void MainView::show (Module& m, int page)
{
    strip->select (m);
    if (auto* player = dynamic_cast<PlayerModule*> (&m))
    {
        auto p = std::make_unique<PlayerPanel> (*player);
        p->onDone = [this] { keyboard.takeFocus(); };
        panel = std::move (p);
    }
    else
    {
        auto p = std::make_unique<ModulePanel> (m);
        p->onRemedy = [this] (Module::Remedy r) { putRight (r); };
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
        strip = std::make_unique<ChainStrip> (p.chain);
        strip->onSelect = [this] (Module& m) { show (m); };
        surface.addChildComponent (*strip);
        strip->setVisible (screen == Screen::sound);
        show (p.chain.instrument());
    }
    refreshNames();
}

void MainView::showScreen (Screen s)
{
    screen = s;
    const auto sound = screen == Screen::sound;
    splitView.setVisible (screen == Screen::keysplit);
    partMixer.setVisible (screen == Screen::parts);
    mixer.setVisible (screen == Screen::mixer);
    if (screen != Screen::sound && input != nullptr) select (*part); // which also leaves the input
    if (strip) strip->setVisible (sound);
    if (panel) panel->setVisible (sound);
    if (inputPanel) inputPanel->setVisible (sound);
    browser.setVisible (sound && input == nullptr);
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
    if (r != Module::Remedy::addVoice) return;
    // Muted, so that only the vocoder is heard. It listens all the same.
    if (auto* in = addInput (AudioInput::Kind::voice)) in->param ("mute").set (1.0f);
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
    input = &in;
    screen = Screen::sound;
    inputPanel = std::make_unique<InputPanel> (song, in, host);
    inputPanel->onDone = [this] { keyboard.takeFocus(); };
    inputPanel->onRename = [this] { refreshNames(); mixer.update(); };
    inputPanel->onMixer = [this] { later ([] (MainView& v) { v.showScreen (Screen::mixer); }); };
    surface.addAndMakeVisible (*inputPanel);
    strip = std::make_unique<ChainStrip> (in.chain);
    strip->onSelect = [this] (Module& m) { show (m); };
    surface.addAndMakeVisible (*strip);
    show (in.chain.instrument());
    showScreen (Screen::sound);
}

void MainView::leaveInput()
{
    if (input == nullptr) return;
    input = nullptr;
    inputPanel = nullptr;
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
    if (input == nullptr) return select (toSelect);
    part = &toSelect; // an input stays on show while the keyboard switches layouts
    refreshNames();
}

void MainView::refreshNames()
{
    browser.setCurrent (library.indexOf (part->soundName, part->soundCategory));
    showName();
    tabs.update (input == nullptr ? part : nullptr, screen == Screen::keysplit ? PartTabs::Open::keysplit : screen == Screen::parts ? PartTabs::Open::mixer : PartTabs::Open::neither);
    splitView.update (part);
    partMixer.update (part);
    mixer.update();
}

void MainView::showName()
{
    if (input != nullptr) return topBar.setSound (input->name, "Audio input", false);
    topBar.setSound (part->soundName, part->soundCategory + (keysplit().name.isEmpty() ? "" : ", in " + keysplit().name), part->isEdited());
}

void MainView::dividePart (int pieces)
{
    if (pieces - 1 > song.room() || ! keysplit().divide (*part, pieces)) return;
    partsChanged (*part);
    showSplit (true);
}

Part* MainView::addPart (PartTabs::NewPart where)
{
    if (song.room() < 1) return nullptr;
    auto* old = part;
    auto* p = where == PartTabs::NewPart::layer ? keysplit().addPart()
                                                : keysplit().split (*old, where == PartTabs::NewPart::left);
    if (p == nullptr) return nullptr;
    if (where == PartTabs::NewPart::layer) p->setRange (old->lowKey(), old->highKey());

    // Start from something likely to suit its place; the browser is right there to change it
    const juce::String category = where == PartTabs::NewPart::layer ? "Strings" : where == PartTabs::NewPart::left ? "Basses" : "Leads";
    partsChanged (*p);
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
    menuSongs = songs.names();
    juce::PopupMenu m, open;
    for (int i = 0; i < menuSongs.size(); ++i)
        open.addItem (100 + i, menuSongs[i], true, menuSongs[i] == juce::File::createLegalFileName (song.name));
    m.addItem (1, "New song");
    m.addSubMenu ("Open", open, ! menuSongs.isEmpty());
    m.addSeparator();
    m.addItem (2, "Save song...");
    m.addSeparator();
    m.addItem (3, song.track.exists() ? "Change backing track..." : "Add backing track...");
    juce::Component::SafePointer<MainView> self (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (button), [self] (int r)
    {
        if (self == nullptr || r == 0) return;
        if (r == 2) return self->askToSave (Saving::song);
        if (r == 3) return self->chooseTrack();
        const auto name = r >= 100 ? self->menuSongs[r - 100] : juce::String();
        self->offerToSave ([self, name] { if (self != nullptr) self->openSong (name); });
    });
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
        if (xml == nullptr || ! song.loadState (*xml)) return topBar.setProblem ("\"" + name + "\" could not be read");
        song.name = name;
        layoutsChanged();
        cleanSong = song.saveState()->toString();
    }
    topBar.setProblem ({});
    openInputs();
    layouts.setEdited (false);
    keyboard.takeFocus();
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
                                      then();
                                  });
}

//==============================================================================
void MainView::loadSound (int entry)
{
    if (! juce::isPositiveAndBelow (entry, (int) library.entries().size())) return;
    const auto e = library.entries()[(size_t) entry];

    if (e.isKeysplit ? library.load (entry, keysplit()) : library.load (entry, part->chain))
    {
        topBar.setProblem ({});
        if (e.isKeysplit)
        {
            if (song.room() < 0) topBar.setProblem ("This song has " + juce::String (song.maxSounds - song.room()) + " sounds, which may be too many for this computer");
            return partsChanged (*keysplit().parts().front());
        }
        part->soundName = e.name;
        part->soundCategory = e.category;
        lastSounds[e.instrument] = { e.name, e.category };
        part->markClean();
        select (*part); // the sound may have brought another instrument
    }
    else
    {
        topBar.setProblem ("\"" + e.name + "\" could not be read");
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
    if (input != nullptr) return; // the sounds aren't on show
    const auto& all = library.entries();
    const auto n = (int) all.size();
    auto i = library.indexOf (part->soundName, part->soundCategory);
    for (int tries = 0; tries < n; ++tries)
    {
        i = i < 0 ? 0 : (i + direction + n) % n;
        if (! all[(size_t) i].isKeysplit && browser.lists (i)) return loadSound (i);
    }
}

void MainView::followControllers()
{
    const auto moved = host.takeMoved();
    if (moved.empty()) return;
    song.sync(); // a program change may have come just before
    for (const auto& m : moved)
    {
        if (learnView.take (m.code, m.value)) continue;
        const auto follow = [&] (Param& p) { if (p.learned.code == m.code) p.follow (m.value); };
        song.forEachControl (follow);
        follow (host.mainVolume);
    }
}

void MainView::RightClicks::mouseDown (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu() || view.learnView.isOpen()) return;
    for (auto* c = e.originalComponent; c != nullptr && c != &view; c = c->getParentComponent())
        if (dynamic_cast<ParamControl*> (c) != nullptr) return view.offerToLearn (*c);
}

void MainView::offerToLearn (juce::Component& c)
{
    const auto& p = dynamic_cast<ParamControl&> (c).controlled();
    juce::PopupMenu m;
    m.addSectionHeader (p.spec.name);
    m.addItem (1, "MIDI learn...");
    if (p.learned.code >= 0) m.addItem (2, "Stop following " + Param::nameOfController (p.learned.code));
    juce::Component::SafePointer<MainView> self (this);
    juce::Component::SafePointer<juce::Component> control (&c);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (c), [self, control] (int r)
    {
        if (self == nullptr || control == nullptr) return;
        if (r == 2) dynamic_cast<ParamControl&> (*control).controlled().forget();
        if (r != 1) return;
        self->learnView.open (control);
        self->topBar.showLearning (true);
    });
}

bool MainView::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::leftKey)  { step (-1); return true; }
    if (k == juce::KeyPress::rightKey) { step (1); return true; }
    if (k == juce::KeyPress::pageUpKey)   { selectLayout (song.indexOf (song.current()) - 1); return true; }
    if (k == juce::KeyPress::pageDownKey) { selectLayout (song.indexOf (song.current()) + 1); return true; }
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
    if (k == juce::KeyPress::escapeKey && learnView.isOpen()) { learnView.close(); return true; }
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

void MainView::askToSave (Saving what, std::function<void()> afterwards)
{
    static constexpr const char* titles[] { "Save song", "Save keysplit", "Save sound" };
    static constexpr const char* messages[] { "Every layout is saved, with its sounds, the audio inputs and the mixer.",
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
                                                      : view.library.save (name, target->chain);
            if (r.failed()) return view.topBar.setProblem (r.getErrorMessage());
            view.topBar.setProblem ({});
            if (what == Saving::song)
            {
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
                target->soundName = name;
                target->soundCategory = PatchLibrary::userCategory;
                target->markClean();
            }
            if (what != Saving::song) view.browser.refresh();
            view.refreshNames();
            if (afterwards) afterwards();
        };

        // Saving over what is open is what Save means. Anything else needs asking.
        const auto isOpen = what == Saving::song       ? v.song.name == name
                            : what == Saving::keysplit ? layout->keysplit.name == name
                                                       : target->soundCategory == PatchLibrary::userCategory && target->soundName == name;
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
    AudioSettings (juce::AudioDeviceManager& d, std::unique_ptr<juce::Component> c) : devices (d), chooser (std::move (c))
    {
        addAndMakeVisible (*chooser);
        addAndMakeVisible (health);
        health.setFont (theme::body (15.0f));
        health.setColour (juce::Label::textColourId, theme::dim);
        health.setJustificationType (juce::Justification::topLeft);
        health.setMinimumHorizontalScale (1.0f);
        setSize (chooser->getWidth(), chooser->getHeight() + 64);
        timerCallback();
        startTimer (500);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        health.setBounds (r.removeFromBottom (64).reduced (12, 6));
        chooser->setBounds (r);
    }

private:
    void timerCallback() override
    {
        juce::String s;
        if (devices.getCurrentAudioDevice() != nullptr) s << "Dropouts since the sound started: " << juce::jmax (0, devices.getXRunCount());
        if (Urgency::state() == Urgency::State::granted) s << "\nYour sound goes before other programs.";
        if (Urgency::state() == Urgency::State::refused) s << "\nThis system doesn't let sound go before other programs, so close busy ones while you play.";
        health.setText (s, juce::dontSendNotification);
    }

    juce::AudioDeviceManager& devices;
    std::unique_ptr<juce::Component> chooser;
    juce::Label health;
};

void MainView::showAudioSettings()
{
    if (audioDialog != nullptr) { audioDialog->toFront (true); return; }
    auto selector = std::make_unique<juce::AudioDeviceSelectorComponent> (host.devices, 0, song.inputs().empty() ? 0 : AudioHost::maxChannelsIn, 2, 2,
                                                                          false, false, true, false);
    selector->setSize (480, song.inputs().empty() ? 300 : 460);
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (new AudioSettings (host.devices, std::move (selector)));
    o.dialogTitle = "Audio";
    o.dialogBackgroundColour = theme::panel;
    o.componentToCentreAround = this;
    o.useNativeTitleBar = true;
    o.resizable = false;
    audioDialog = o.launchAsync();
}

void MainView::importCartridges()
{
    chooser = std::make_unique<juce::FileChooser> ("Choose DX7 cartridges", juce::File::getSpecialLocation (juce::File::userHomeDirectory), "*.syx;*.SYX");
    juce::Component::SafePointer<MainView> self (this);
    using B = juce::FileBrowserComponent;
    chooser->launchAsync (B::openMode | B::canSelectFiles | B::canSelectMultipleItems, [self] (const juce::FileChooser& c)
    {
        if (self == nullptr || c.getResults().isEmpty()) return;
        const auto first = self->library.importCartridges (c.getResults());
        self->browser.refresh();
        if (first >= 0) self->loadSound (first);
        else            self->topBar.setProblem ("There are no DX7 sounds in that file");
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
    saveSession();
}

void MainView::saveSession()
{
    const auto state = song.saveState();
    layouts.setEdited (state->toString() != cleanSong);
    if (settings == nullptr) return;

    // The song itself is stored, not a reference to its file, so the next start sounds
    // exactly like this one even if nothing was saved or the file has been changed since.
    settings->setValue ("song", state.get());
    settings->setValue ("layout", song.indexOf (song.current()));
    settings->setValue ("volume", host.mainVolume.natural());
    juce::XmlElement learned ("Learned");
    host.mainVolume.saveLearned (learned, "volume");
    settings->setValue ("learned", &learned);
    if (const auto device = host.devices.createStateXml()) settings->setValue ("audioDevice", device.get());
    for (auto* old : { "keysplit", "chain", "soundName", "soundCategory" }) settings->removeValue (old); // now in the song
    settings->saveIfNeeded();
}

void MainView::restoreSession()
{
    if (settings != nullptr)
    {
        host.mainVolume.set (AudioHost::positionOf (juce::jlimit (0.0f, 1.0f, (float) settings->getDoubleValue ("volume", 0.8))));
        if (const auto learned = settings->getXmlValue ("learned")) host.mainVolume.loadLearned (*learned, "volume");
        for (auto* key : { "song", "keysplit", "chain" }) // the last two as saved by earlier versions
        {
            const auto xml = settings->getXmlValue (key);
            if (xml == nullptr || ! song.loadState (*xml, settings->getIntValue ("layout"))) continue;
            layoutsChanged();
            if (juce::String (key) == "chain")
            {
                part->soundName = settings->getValue ("soundName");
                part->soundCategory = settings->getValue ("soundCategory");
                refreshNames();
            }
            if (song.name.isNotEmpty())
                if (const auto file = songs.read (song.name)) cleanSong = file->toString();
            return;
        }
    }
    soundNewLayout();
    cleanSong = song.saveState()->toString();
}

} // namespace ek
