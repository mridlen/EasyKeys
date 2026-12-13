#include "MainView.h"
#include "../instruments/ObxfModule.h"

namespace ek
{

MainView::MainView (Chain& c, AudioHost& h, PatchLibrary& l, juce::PropertiesFile* s)
    : chain (c), host (h), library (l), settings (s), topBar (h), browser (l), strip (c), keyboard (h)
{
    juce::LookAndFeel::setDefaultLookAndFeel (&look);
    setLookAndFeel (&look);

    addAndMakeVisible (surface);
    surface.setInterceptsMouseClicks (false, true);
    for (auto* child : std::initializer_list<juce::Component*> { &topBar, &browser, &strip, &keyboard })
        surface.addAndMakeVisible (child);

    browser.onChoose = [this] (int i) { loadSound (i); };
    browser.onDone = [this] { keyboard.takeFocus(); };
    strip.onSelect = [this] (Module& m) { show (m); };
    topBar.onStep = [this] (int d) { step (d); };
    topBar.onSave = [this] { askToSave(); };
    topBar.onAudioSettings = [this] { showAudioSettings(); };

    restoreSession();
    topBar.showVolume();
    show (chain.instrument());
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
    browser.setBounds (r.removeFromLeft (240));
    r.removeFromLeft (10);
    strip.setBounds (r.removeFromTop (56));
    r.removeFromTop (8);
    if (panel) panel->setBounds (r);
}

void MainView::show (Module& m, int page)
{
    strip.select (m);
    panel = std::make_unique<ModulePanel> (m);
    panel->showPage (page);
    surface.addAndMakeVisible (*panel);
    resized();
}

//==============================================================================
void MainView::nowPlaying (juce::String name, juce::String category)
{
    soundName = std::move (name);
    soundCategory = std::move (category);
    cleanState = stateText();
    browser.setCurrent (library.indexOf (soundName, soundCategory));
    topBar.setSound (soundName, soundCategory, false);
}

void MainView::loadSound (int entry)
{
    if (library.load (entry, chain))
    {
        const auto e = library.entries()[(size_t) entry];
        nowPlaying (e.name, e.category);
        topBar.setProblem ({});
    }
    else
    {
        topBar.setProblem ("That sound could not be read");
    }
}

void MainView::step (int direction)
{
    const auto n = (int) library.entries().size();
    if (n == 0) return;
    const auto current = library.indexOf (soundName, soundCategory);
    loadSound (current < 0 ? 0 : (current + direction + n) % n);
}

bool MainView::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::leftKey)  { step (-1); return true; }
    if (k == juce::KeyPress::rightKey) { step (1); return true; }
    if (k == juce::KeyPress::escapeKey) { host.panic(); return true; }
    if (k == juce::KeyPress ('s', juce::ModifierKeys::commandModifier, 0)) { askToSave(); return true; }
    return false;
}

void MainView::askToSave()
{
    dialog = std::make_unique<juce::AlertWindow> ("Save sound", "The instrument and its effects are saved together.",
                                                  juce::MessageBoxIconType::NoIcon, this);
    dialog->addTextEditor ("name", soundName);
    dialog->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    dialog->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));

    juce::Component::SafePointer<MainView> self (this);
    dialog->enterModalState (true, juce::ModalCallbackFunction::create ([self] (int result)
    {
        if (self == nullptr || self->dialog == nullptr) return;
        auto& v = *self;
        const auto name = v.dialog->getTextEditorContents ("name").trim();
        v.dialog->setVisible (false);
        juce::MessageManager::callAsync ([self] { if (self != nullptr) { self->dialog = nullptr; self->keyboard.takeFocus(); } });
        if (result == 0) return;

        const auto write = [self, name]
        {
            if (const auto r = self->library.save (name, self->chain); r.failed())
                return self->topBar.setProblem (r.getErrorMessage());
            self->topBar.setProblem ({});
            self->browser.refresh();
            self->nowPlaying (name, PatchLibrary::userCategory);
        };

        // Saving over the sound that is open is what Save means. Any other one needs asking.
        const auto isOpen = v.soundCategory == PatchLibrary::userCategory && v.soundName == name;
        if (isOpen || ! v.library.exists (name)) return write();

        juce::AlertWindow::showAsync (juce::MessageBoxOptions().withTitle ("Replace \"" + name + "\"?")
                                          .withMessage ("You already have a sound with this name.")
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
    topBar.setSound (soundName, soundCategory, stateText() != cleanState);
    saveSession();
}

void MainView::saveSession()
{
    if (settings == nullptr) return;
    // The sound itself is stored, not a reference to a preset, so the next start sounds
    // exactly like this one even if the preset has been changed or deleted since.
    settings->setValue ("chain", chain.saveState().get());
    settings->setValue ("soundName", soundName);
    settings->setValue ("soundCategory", soundCategory);
    settings->setValue ("volume", host.masterGain.load());
    if (const auto device = host.devices.createStateXml()) settings->setValue ("audioDevice", device.get());
    settings->saveIfNeeded();
}

void MainView::restoreSession()
{
    if (settings != nullptr)
    {
        host.masterGain = juce::jlimit (0.0f, 1.0f, (float) settings->getDoubleValue ("volume", 0.8));
        if (const auto xml = settings->getXmlValue ("chain"))
        {
            chain.loadState (*xml);
            return nowPlaying (settings->getValue ("soundName"), settings->getValue ("soundCategory"));
        }
    }
    const auto first = library.indexOf ("Gentle Pad", "Pads");
    for (size_t i = 0; i < library.entries().size(); ++i)
        if (first >= 0 || library.entries()[i].category == "Pads")
            return loadSound (first >= 0 ? first : (int) i);
}

} // namespace ek
