#include "MainView.h"
#include "../instruments/ObxfModule.h"

namespace ek
{

MainView::MainView (Keysplit& k, AudioHost& h, PatchLibrary& l, juce::PropertiesFile* s)
    : keysplit (k), host (h), library (l), settings (s), topBar (h), browser (l), tabs (k), keyboard (h, k),
      splitView (k, h, { [this] (int a, int b) { return keyboard.keySpan (a, b) + (float) (keyboard.getX() - splitView.getX()); },
                         [this] (float x) { return keyboard.keyAt (x - (float) (keyboard.getX() - splitView.getX())); } })
{
    juce::LookAndFeel::setDefaultLookAndFeel (&look);
    setLookAndFeel (&look);

    addAndMakeVisible (surface);
    surface.setInterceptsMouseClicks (false, true);
    for (auto* child : std::initializer_list<juce::Component*> { &topBar, &tabs, &browser, &keyboard })
        surface.addAndMakeVisible (child);
    surface.addChildComponent (splitView);

    browser.onChoose = [this] (int i) { loadSound (i); };
    browser.onDone = [this] { keyboard.takeFocus(); };
    topBar.onStep = [this] (int d) { step (d); };
    topBar.onSave = [this] { chooseWhatToSave(); };
    topBar.onAudioSettings = [this] { showAudioSettings(); };
    tabs.onSelect = [this] (Part& p) { select (p); };
    tabs.onAdd = [this] (PartTabs::NewPart where) { addPart (where); };
    tabs.onToggleSplit = [this] { showSplit (! splitShown); };
    splitView.onSelect = [this] (Part& p) { if (part != &p) select (p); };
    splitView.onEdit = [this] (Part& p) { select (p); showSplit (false); };
    splitView.onRemove = [this] (Part& p)
    {
        // Later, because this arrives from a button that is about to be deleted
        juce::Component::SafePointer<MainView> self (this);
        juce::MessageManager::callAsync ([self, gone = &p]
        {
            if (self == nullptr) return;
            self->keysplit.removePart (*gone);
            self->partsChanged (self->part == gone ? *self->keysplit.parts().front() : *self->part);
        });
    };

    partsChanged (*keysplit.parts().front());
    restoreSession();
    topBar.showVolume();
    setSize (1280, 800);
    startTimer (1500);
}

MainView::~MainView()
{
    saveSession();
    delete audioDialog.getComponent();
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
    tabs.setBounds (r.removeFromTop (34));
    r.removeFromTop (8);
    splitView.setBounds (r);
    browser.setBounds (r.removeFromLeft (240));
    r.removeFromLeft (10);
    if (strip) strip->setBounds (r.removeFromTop (52));
    r.removeFromTop (8);
    if (panel) panel->setBounds (r);
}

void MainView::show (Module& m, int page)
{
    strip->select (m);
    panel = std::make_unique<ModulePanel> (m);
    panel->showPage (page);
    surface.addChildComponent (*panel);
    panel->setVisible (! splitShown);
    resized();
}

void MainView::select (Part& p)
{
    const auto changed = part != &p;
    part = &p;
    if (changed || strip == nullptr)
    {
        strip = std::make_unique<ChainStrip> (p.chain);
        strip->onSelect = [this] (Module& m) { show (m); };
        surface.addChildComponent (*strip);
        strip->setVisible (! splitShown);
        show (p.chain.instrument());
    }
    refreshNames();
}

void MainView::showSplit (bool shouldShow)
{
    splitShown = shouldShow;
    splitView.setVisible (splitShown);
    for (auto* c : std::initializer_list<juce::Component*> { &browser, strip.get(), panel.get() }) c->setVisible (! splitShown);
    refreshNames();
}

void MainView::partsChanged (Part& toSelect)
{
    keyboard.updateParts();
    select (toSelect);
}

void MainView::refreshNames()
{
    browser.setCurrent (library.indexOf (part->soundName, part->soundCategory));
    topBar.setSound (part->soundName, part->soundCategory + (keysplit.name.isEmpty() ? "" : ", in " + keysplit.name), part->isEdited());
    tabs.update (part, splitShown);
    splitView.update (part);
}

Part* MainView::addPart (PartTabs::NewPart where)
{
    auto* old = part;
    auto* p = where == PartTabs::NewPart::layer ? keysplit.addPart()
                                                : keysplit.split (*old, where == PartTabs::NewPart::left);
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
void MainView::loadSound (int entry)
{
    if (! juce::isPositiveAndBelow (entry, (int) library.entries().size())) return;
    const auto e = library.entries()[(size_t) entry];

    if (e.isKeysplit ? library.load (entry, keysplit) : library.load (entry, part->chain))
    {
        topBar.setProblem ({});
        if (e.isKeysplit) return partsChanged (*keysplit.parts().front());
        part->soundName = e.name;
        part->soundCategory = e.category;
        part->markClean();
        refreshNames();
    }
    else
    {
        topBar.setProblem ("\"" + e.name + "\" could not be read");
    }
}

void MainView::step (int direction)
{
    const auto& all = library.entries();
    const auto n = (int) all.size();
    auto i = library.indexOf (part->soundName, part->soundCategory);
    for (int tries = 0; tries < n; ++tries)
    {
        i = i < 0 ? 0 : (i + direction + n) % n;
        if (! all[(size_t) i].isKeysplit) return loadSound (i);
    }
}

bool MainView::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::leftKey)  { step (-1); return true; }
    if (k == juce::KeyPress::rightKey) { step (1); return true; }
    if (k == juce::KeyPress::escapeKey) { host.panic(); return true; }
    if (k == juce::KeyPress ('s', juce::ModifierKeys::commandModifier, 0)) { chooseWhatToSave(); return true; }
    return false;
}

void MainView::chooseWhatToSave()
{
    if (keysplit.parts().size() == 1 && keysplit.name.isEmpty()) return askToSave (false);

    juce::PopupMenu m;
    m.addItem (1, "Save the whole keysplit");
    m.addItem (2, "Save only " + part->soundName);
    juce::Component::SafePointer<MainView> self (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (topBar.saveButton()),
                     [self] (int r) { if (self != nullptr && r > 0) self->askToSave (r == 1); });
}

void MainView::askToSave (bool whole)
{
    dialog = whole ? std::make_unique<juce::AlertWindow> ("Save keysplit", "Every sound, its keys and its mixer settings are saved together.",
                                                          juce::MessageBoxIconType::NoIcon, this)
                   : std::make_unique<juce::AlertWindow> ("Save sound", "The instrument and its effects are saved together.",
                                                          juce::MessageBoxIconType::NoIcon, this);
    dialog->addTextEditor ("name", whole ? keysplit.name : part->soundName);
    dialog->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    dialog->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));

    juce::Component::SafePointer<MainView> self (this);
    dialog->enterModalState (true, juce::ModalCallbackFunction::create ([self, whole, target = part] (int result)
    {
        if (self == nullptr || self->dialog == nullptr) return;
        auto& v = *self;
        const auto name = v.dialog->getTextEditorContents ("name").trim();
        v.dialog->setVisible (false);
        juce::MessageManager::callAsync ([self] { if (self != nullptr) { self->dialog = nullptr; self->keyboard.takeFocus(); } });
        if (result == 0) return;

        const auto write = [self, name, whole, target]
        {
            auto& view = *self;
            const auto r = whole ? view.library.save (name, view.keysplit) : view.library.save (name, target->chain);
            if (r.failed()) return view.topBar.setProblem (r.getErrorMessage());
            view.topBar.setProblem ({});
            if (whole)
            {
                view.keysplit.name = name;
            }
            else
            {
                target->soundName = name;
                target->soundCategory = PatchLibrary::userCategory;
                target->markClean();
            }
            view.browser.refresh();
            view.refreshNames();
        };

        // Saving over what is open is what Save means. Anything else needs asking.
        const auto isOpen = whole ? v.keysplit.name == name
                                  : target->soundCategory == PatchLibrary::userCategory && target->soundName == name;
        if (isOpen || ! v.library.exists (name, whole)) return write();

        juce::AlertWindow::showAsync (juce::MessageBoxOptions().withTitle ("Replace \"" + name + "\"?")
                                          .withMessage (whole ? "You already have a keysplit with this name." : "You already have a sound with this name.")
                                          .withButton ("Replace", 1).withButton ("Keep it", 0).withAssociatedComponent (self),
                                      [self, write] (int choice) { if (self != nullptr && choice == 1) write(); });
    }), false);
}

void MainView::showAudioSettings()
{
    if (audioDialog != nullptr) { audioDialog->toFront (true); return; }
    auto selector = std::make_unique<juce::AudioDeviceSelectorComponent> (host.devices, 0, 0, 2, 2, false, false, true, false);
    selector->setSize (480, 300);
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (selector.release());
    o.dialogTitle = "Audio output";
    o.dialogBackgroundColour = theme::panel;
    o.componentToCentreAround = this;
    o.useNativeTitleBar = true;
    o.resizable = false;
    audioDialog = o.launchAsync();
}

//==============================================================================
void MainView::timerCallback()
{
    topBar.setSound (part->soundName, part->soundCategory + (keysplit.name.isEmpty() ? "" : ", in " + keysplit.name), part->isEdited());
    saveSession();
}

void MainView::saveSession()
{
    if (settings == nullptr) return;
    // The sound itself is stored, not a reference to a preset, so the next start sounds
    // exactly like this one even if the preset has been changed or deleted since.
    settings->setValue ("keysplit", keysplit.saveState().get());
    settings->setValue ("volume", host.masterGain.load());
    if (const auto device = host.devices.createStateXml()) settings->setValue ("audioDevice", device.get());
    settings->saveIfNeeded();
}

void MainView::restoreSession()
{
    if (settings != nullptr)
    {
        host.masterGain = juce::jlimit (0.0f, 1.0f, (float) settings->getDoubleValue ("volume", 0.8));
        if (const auto xml = settings->getXmlValue ("keysplit"))
            if (keysplit.loadState (*xml)) return partsChanged (*keysplit.parts().front());

        if (const auto xml = settings->getXmlValue ("chain")) // as saved by 0.1
        {
            keysplit.loadState (*xml);
            part->soundName = settings->getValue ("soundName");
            part->soundCategory = settings->getValue ("soundCategory");
            return refreshNames();
        }
    }
    for (size_t i = 0; i < library.entries().size(); ++i)
        if (library.entries()[i].category == "Pads") return loadSound ((int) i);
}

} // namespace ek
