#include "PedalboardPanel.h"
#include "../effects/GuitarPedals.h"

namespace ek
{

//==============================================================================
PedalTile::PedalTile (Pedalboard& b, Pedalboard::PedalPtr p, bool isBig) : pedal (std::move (p)), board (b), big (isBig)
{
    setTitle (pedal->type.name);
    setRepaintsOnMouseActivity (true);
    shownOn = pedal->module->enabled;
    startTimerHz (15);
}

void PedalTile::timerCallback()
{
    if (const auto on = pedal->module->enabled.load(); on != shownOn) { shownOn = on; repaint(); }
    // A long press is a right click, for fingers
    if (held > 0 && ++held > 9) { held = 0; if (! dragging && onMenu != nullptr) { forMenu = true; onMenu(); } }
}

void PedalTile::paint (juce::Graphics& g)
{
    const auto colour = juce::Colour (pedal->type.colour);
    const auto on = shownOn;
    auto r = getLocalBounds().toFloat().reduced (2.0f);
    const auto corner = big ? 12.0f : 7.0f;
    const auto body = on ? colour : colour.withMultipliedSaturation (0.55f).withMultipliedBrightness (0.5f);
    g.setGradientFill (juce::ColourGradient::vertical (body.brighter (0.08f), r.getY(), body.darker (0.35f), r.getBottom()));
    g.fillRoundedRectangle (r, corner);
    g.setColour (chosen ? theme::text : isMouseOver() ? theme::text.withAlpha (0.4f) : theme::background.withAlpha (0.6f));
    g.drawRoundedRectangle (r, corner, chosen ? 2.5f : 1.2f);

    // A few knobs, as they are set
    auto below = foot().toFloat();
    auto top = r.withBottom (below.getY());
    const auto lampSize = big ? 20.0f : 10.0f;
    const auto ink = body.getPerceivedBrightness() > 0.55f ? theme::background : theme::text;
    auto dials = top.removeFromTop (top.getHeight() * (big ? 0.42f : 0.4f)).reduced (6.0f, 3.0f);
    juce::Array<Param*> shown;
    for (const auto& k : pedal->type.knobs)
        if (auto* p = pedal->module->findParam (k.param); p != nullptr && ! p->isDiscrete() && shown.size() < 3) shown.add (p);
    const auto size = juce::jmin (dials.getHeight(), dials.getWidth() / (float) juce::jmax (1, shown.size()) - 2.0f);
    dials = dials.withSizeKeepingCentre ((size + 2.0f) * (float) shown.size(), size);
    for (auto* p : shown)
    {
        const auto d = dials.removeFromLeft (size + 2.0f).withSizeKeepingCentre (size, size).reduced (1.0f);
        g.setColour (theme::background.withAlpha (0.85f));
        g.fillEllipse (d);
        const auto a = juce::MathConstants<float>::pi * (1.25f + 1.5f * p->get());
        const auto tip = d.getCentre().getPointOnCircumference (d.getWidth() * 0.42f, a);
        g.setColour (theme::text);
        g.drawLine ({ d.getCentre().getPointOnCircumference (d.getWidth() * 0.12f, a), tip }, big ? 3.0f : 1.6f);
    }

    g.setColour (ink);
    g.setFont (theme::label (big ? 24.0f : 14.0f, true));
    g.drawFittedText (pedal->type.name, top.reduced (4.0f, 0.0f).toNearestInt(), juce::Justification::centred, 2, 0.75f);

    // The lamp and the switch under the foot
    const auto lamp = below.removeFromTop (lampSize + 4.0f).withSizeKeepingCentre (lampSize, lampSize);
    if (on) { g.setColour (theme::danger.withAlpha (0.35f)); g.fillEllipse (lamp.expanded (lampSize * 0.35f)); }
    g.setColour (on ? theme::danger.brighter (0.2f) : theme::background);
    g.fillEllipse (lamp);
    const auto pad = below.withSizeKeepingCentre (juce::jmin (below.getWidth(), below.getHeight()), below.getHeight()).reduced (big ? 14.0f : 5.0f);
    g.setGradientFill (juce::ColourGradient::vertical (juce::Colour (0xffdfe5e8), pad.getY(), juce::Colour (0xff7d878c), pad.getBottom()));
    g.fillEllipse (pad);
    g.setColour (theme::background.withAlpha (0.5f));
    g.drawEllipse (pad.reduced (pad.getWidth() * 0.18f), 1.2f);
}

void PedalTile::mouseDown (const juce::MouseEvent& e)
{
    dragging = false;
    forMenu = e.mods.isPopupMenu();
    if (forMenu) { if (onMenu != nullptr) onMenu(); return; }
    held = onMenu != nullptr ? 1 : 0;
    // On a stage it switches wherever it is hit, and at once
    if (big || foot().contains (e.getPosition())) { if (const auto i = board.indexOf (*pedal->module); i >= 0) board.switchPedal (i, ! pedal->module->enabled); timerCallback(); }
}

void PedalTile::mouseDrag (const juce::MouseEvent& e)
{
    if (forMenu || big || onDrag == nullptr || (! dragging && e.getDistanceFromDragStart() < 8)) return;
    dragging = true;
    held = 0;
    onDrag (e.getEventRelativeTo (getParentComponent()).x);
}

void PedalTile::mouseUp (const juce::MouseEvent& e)
{
    held = 0;
    if (forMenu) return;
    if (dragging) { dragging = false; if (onDrop != nullptr) onDrop(); return; }
    if (! big && ! e.mods.isPopupMenu() && onSelect != nullptr) onSelect();
}

//==============================================================================
SceneButton::SceneButton (Pedalboard& b, int s, bool isBig) : Button (b.sceneName (s)), board (b), scene (s), big (isBig)
{
    setTitle (b.sceneName (s));
    setWantsKeyboardFocus (false);
    setTriggeredOnMouseDown (true); // as a switch under a foot
    onClick = [this] { board.chooseScene (scene); };
}

void SceneButton::mouseDown (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu()) return Button::mouseDown (e);
    if (onMenu != nullptr) onMenu();
}

void SceneButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    const auto now = board.scene() == scene, used = board.isSceneUsed (scene);
    auto r = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (now ? theme::amber : down ? theme::line : over ? theme::raised.brighter (0.1f) : used ? theme::raised : theme::panel);
    g.fillRoundedRectangle (r, big ? 10.0f : theme::corner);
    if (! used) { g.setColour (theme::line); g.drawRoundedRectangle (r, big ? 10.0f : theme::corner, 1.0f); }
    g.setColour (now ? theme::background : used ? theme::text : theme::dim.withAlpha (0.7f));
    g.setFont (theme::label (big ? 26.0f : 15.0f, true));
    g.drawFittedText (used ? board.sceneName (scene) : big ? juce::String (scene + 1) : "+ " + juce::String (scene + 1), getLocalBounds().reduced (6, 2), juce::Justification::centred, big ? 2 : 1, 0.7f);
}

//==============================================================================
class PedalPicker::Card final : public juce::Component
{
public:
    Card (PedalPicker& p, const PedalType& t) : type (t), picker (p)
    {
        setTitle (t.name);
        for (auto* b : { &hear, &use }) { b->setWantsKeyboardFocus (false); addAndMakeVisible (b); }
        hear.setVisible (t.id != "tuner" && t.id != "looper"); // which have no sound to show
        hear.setTooltip ("A short riff, first without it and then with it");
        hear.onClick = [this] { if (picker.onTry != nullptr) picker.onTry (&type); };
        use.onClick = [this] { picker.onChosen (type); };
    }
    void paint (juce::Graphics& g) override
    {
        g.setColour (theme::panel);
        g.fillRoundedRectangle (getLocalBounds().toFloat(), theme::corner);
        auto r = getLocalBounds().reduced (10, 7);
        g.setColour (juce::Colour (type.colour));
        g.fillRoundedRectangle (r.removeFromLeft (8).toFloat(), 3.0f);
        r.removeFromLeft (10);
        r.removeFromRight (84);
        g.setColour (theme::text);
        g.setFont (theme::body (17.0f, true));
        g.drawText (type.name, r.removeFromTop (22), juce::Justification::centredLeft);
        g.setFont (theme::body (14.0f));
        g.drawFittedText (type.blurb, r.removeFromTop (36), juce::Justification::topLeft, 2, 0.9f);
        g.setColour (theme::dim);
        g.setFont (theme::label (13.5f));
        g.drawFittedText ("In the style of: " + type.like.substring (0, 1).toLowerCase() + type.like.substring (1), r, juce::Justification::centredLeft, 1, 0.75f);
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (8, 10).removeFromRight (74);
        use.setBounds (r.removeFromTop (32));
        hear.setBounds (r.removeFromBottom (32));
    }
    const PedalType& type;

private:
    PedalPicker& picker;
    juce::TextButton hear { "Try it" }, use { "Use it" };
};

PedalPicker::PedalPicker (juce::String t, std::function<void (const PedalType&)> chosen, std::function<void (const PedalType*)> tryIt, std::function<void()> close)
    : title (std::move (t)), onChosen (std::move (chosen)), onTry (std::move (tryIt)), onClose (std::move (close))
{
    juce::StringArray names { "All" };
    for (const auto& p : pedalTypes())
    {
        names.addIfNotAlreadyThere (p.group);
        cards.push_back (std::make_unique<Card> (*this, p));
        list.addChildComponent (*cards.back());
    }
    for (const auto& n : names)
    {
        auto b = std::make_unique<juce::TextButton> (n);
        b->setWantsKeyboardFocus (false);
        b->onClick = [this, n] { showGroup (n == "All" ? juce::String() : n); };
        addAndMakeVisible (*b);
        groups.push_back (std::move (b));
    }
    view.setViewedComponent (&list, false);
    view.setScrollBarsShown (true, false);
    addAndMakeVisible (view);
    cancel.setWantsKeyboardFocus (false);
    cancel.onClick = [this] { onClose(); };
    addAndMakeVisible (cancel);
    showGroup ({});
}

PedalPicker::~PedalPicker() { if (onTry != nullptr) onTry (nullptr); }

void PedalPicker::showGroup (const juce::String& g)
{
    group = g;
    for (auto& b : groups) b->setToggleState (b->getButtonText() == (g.isEmpty() ? "All" : g), juce::dontSendNotification);
    for (auto& c : cards) c->setVisible (g.isEmpty() || c->type.group == g);
    view.setViewPosition (0, 0);
    resized();
}

bool PedalPicker::keyPressed (const juce::KeyPress& k)
{
    if (k != juce::KeyPress::escapeKey) return false;
    onClose();
    return true;
}

void PedalPicker::paint (juce::Graphics& g)
{
    g.fillAll (theme::background);
    g.setColour (theme::text);
    g.setFont (theme::body (21.0f, true));
    g.drawText (title, getLocalBounds().removeFromTop (34), juce::Justification::centredLeft);
}

void PedalPicker::resized()
{
    auto r = getLocalBounds();
    cancel.setBounds (r.removeFromTop (34).removeFromRight (86).reduced (0, 2));
    r.removeFromTop (4);
    auto row = r.removeFromTop (30);
    const auto width = (row.getWidth() + 5) / juce::jmax (1, (int) groups.size());
    for (auto& b : groups) b->setBounds (row.removeFromLeft (width).withTrimmedRight (5));
    r.removeFromTop (6);
    view.setBounds (r);
    const auto w = r.getWidth() - view.getScrollBarThickness() - 4;
    constexpr int columns = 2, height = 92, gap = 6;
    shown = 0;
    for (auto& c : cards)
        if (c->isVisible())
        {
            c->setBounds ((shown % columns) * (w + gap) / columns, (shown / columns) * (height + gap), (w - gap) / columns, height);
            ++shown;
        }
    list.setSize (w, ((shown + columns - 1) / columns) * (height + gap));
}

//==============================================================================
std::vector<Page> PedalboardPanel::pagesOf (const Pedalboard::Pedal& p)
{
    auto& m = *p.module;
    Section first { p.type.blurb, 1.0f, { p.type.knobs }, {} };
    std::vector<Page> pages;
    if (p.type.id == "tuner" || p.type.id == "looper") // whose picture is what they are for
    {
        first.title = "Settings";
        pages.push_back ({ "Pedal", { { Section { p.type.blurb, 2.5f, {}, m.panel().front().rows.front().front().graph }, std::move (first) } } });
    }
    else pages.push_back ({ "Pedal", { { std::move (first) } } });

    std::vector<Control> rest;
    for (auto* x : m.params())
        if (std::none_of (p.type.knobs.begin(), p.type.knobs.end(), [x] (const auto& k) { return k.param == x->spec.id; })) rest.push_back ({ x->spec.id, x->spec.name });
    constexpr size_t onAPage = 7;
    const auto numPages = (rest.size() + onAPage - 1) / onAPage;
    for (size_t i = 0; i < numPages; ++i)
    {
        const auto from = i * rest.size() / numPages, to = (i + 1) * rest.size() / numPages; // evenly, so that none is left alone
        pages.push_back ({ numPages > 1 ? "More " + juce::String (i + 1) : juce::String ("More"),
                           { { Section { "What else it can do", 1.0f, { { rest.begin() + (std::ptrdiff_t) from, rest.begin() + (std::ptrdiff_t) to } }, {} } } } });
    }
    return pages;
}

PedalboardPanel::PedalboardPanel (Pedalboard& b) : board (b)
{
    for (int i = 0; i < Pedalboard::numScenes; ++i)
    {
        scenes.push_back (std::make_unique<SceneButton> (board, i, false));
        scenes.back()->setTooltip ("A scene is which pedals are on and how they are set, all changed with one press. Right-click to name it or to connect a footswitch.");
        scenes.back()->onMenu = [this, i] { showSceneMenu (i); };
        addAndMakeVisible (*scenes.back());
    }
    for (auto* x : { &add, &stage, &presets }) { x->setWantsKeyboardFocus (false); addAndMakeVisible (x); }
    presets.setVisible (false);
    add.setTooltip ("Every pedal there is, with what it does");
    add.onClick = [this] { openPicker(); };
    stage.setTooltip ("The board over the whole window, large enough to read while standing, with the tuner");
    stage.onClick = [this] { if (onStage != nullptr) onStage(); };
    presets.setTitle ("Presets of Pedalboard");
    presets.setTooltip ("Ready-made boards, and your own");
    presets.onClick = [this] { if (onPresets != nullptr) onPresets (presets); };
    if (! board.pedals().empty())
    {
        // The first that can be heard, rather than the tuner
        pedal = board.pedals().front();
        for (const auto& p : board.pedals()) if (p->module->enabled) { pedal = p; break; }
    }
    choose (pedal);
    update();
    startTimerHz (15);
}

PedalboardPanel::~PedalboardPanel() = default;

void PedalboardPanel::setOnPresets (std::function<void (juce::Component&)> f)
{
    onPresets = std::move (f);
    presets.setVisible (onPresets != nullptr);
}

bool PedalboardPanel::shows (const Module& m) const { return &m == &board || (pedal != nullptr && pedal->module.get() == &m); }

void PedalboardPanel::choose (Pedalboard::PedalPtr p)
{
    knobs = nullptr; // before the pedal that it shows
    pedal = std::move (p);
    if (pedal != nullptr) knobs = std::make_unique<ModulePanel> (*pedal->module, pagesOf (*pedal), ModulePanel::Look { pedal->type.name, "In the style of: " + pedal->type.like, juce::Colour (pedal->type.colour) });
    else                  knobs = std::make_unique<ModulePanel> (board, board.panel(), ModulePanel::Look { "The whole board", "Choose a pedal to turn its knobs. Its silver switch turns it on and off.", juce::Colour (board.info.accent) });
    knobs->onRemedy = [this] (Module::Remedy r) { if (pedal != nullptr && onRemedy != nullptr) onRemedy (*pedal->module, r); };
    addAndMakeVisible (*knobs);
    for (auto& t : tiles) t->setChosen (t->pedal == pedal);
    if (picker != nullptr) picker->toFront (false);
    resized();
}

void PedalboardPanel::timerCallback()
{
    if (seen != board.version()) update();
    if (pedal != nullptr) for (auto& t : tiles) if (t->pedal == pedal) t->repaint(); // its knobs may be turning
}

void PedalboardPanel::update()
{
    seen = board.version();
    const auto& row = board.pedals();
    if (! std::equal (tiles.begin(), tiles.end(), row.begin(), row.end(), [] (auto& t, auto& p) { return t->pedal == p; }))
    {
        std::vector<std::unique_ptr<PedalTile>> next;
        for (const auto& p : row)
        {
            const auto it = std::find_if (tiles.begin(), tiles.end(), [&] (auto& t) { return t != nullptr && t->pedal == p; });
            if (it != tiles.end()) { next.push_back (std::move (*it)); continue; }
            auto t = std::make_unique<PedalTile> (board, p, false);
            auto* raw = t.get();
            t->onSelect = [this, raw] { choose (raw->pedal); };
            t->onMenu = [this, raw] { showMenu (*raw); };
            t->onDrag = [this, raw] (int x)
            {
                // The others make room as it passes them
                const auto n = (int) board.pedals().size();
                if (n < 1 || rowArea.isEmpty()) return;
                raw->toFront (false);
                raw->setCentrePosition (juce::jlimit (rowArea.getX(), rowArea.getRight(), x), raw->getBounds().getCentreY());
                const auto each = juce::jmax (1, raw->getWidth() + 5);
                const auto to = juce::jlimit (0, n - 1, (x - rowArea.getX()) / each), from = board.indexOf (*raw->pedal->module);
                if (from >= 0 && to != from) { juce::Component::SafePointer<PedalTile> kept (raw); board.movePedal (from, to); }
            };
            t->onDrop = [this] { resized(); };
            addAndMakeVisible (*t);
            next.push_back (std::move (t));
        }
        tiles = std::move (next);
    }
    if (pedal != nullptr && std::find (row.begin(), row.end(), pedal) == row.end()) choose (nullptr);
    for (auto& t : tiles) t->setChosen (t->pedal == pedal);
    add.setEnabled ((int) row.size() < Pedalboard::maxPedals);
    for (size_t i = 0; i < scenes.size(); ++i) { scenes[i]->setTitle (board.sceneName ((int) i)); scenes[i]->repaint(); }
    resized();
    repaint();
}

void PedalboardPanel::openPicker (int swapFor)
{
    juce::Component::SafePointer<PedalboardPanel> self (this);
    const auto close = [self] { juce::MessageManager::callAsync ([self] { if (self != nullptr) self->picker = nullptr; }); };
    const auto isSwap = juce::isPositiveAndBelow (swapFor, (int) board.pedals().size());
    picker = std::make_unique<PedalPicker> (isSwap ? "Instead of " + board.pedals()[(size_t) swapFor]->type.name : juce::String ("Add a pedal"),
        [this, close, swapFor, isSwap] (const PedalType& t)
        {
            // After the one that is chosen, or in front of an amplifier at the end
            auto at = (int) board.pedals().size();
            if (pedal != nullptr) at = board.indexOf (*pedal->module) + 1;
            else if (at > 0 && board.pedals().back()->type.id == "amplifier") --at;
            if (auto p = isSwap ? board.swapPedal (swapFor, t.id) : board.addPedal (t.id, at)) { choose (p); update(); }
            close();
        }, [this] (const PedalType* t) { if (onTry != nullptr) onTry (t); }, close);
    addAndMakeVisible (*picker);
    picker->setBounds (getLocalBounds());
}

void PedalboardPanel::showMenu (PedalTile& tile)
{
    const auto i = board.indexOf (*tile.pedal->module);
    if (i < 0) return;
    const auto n = (int) board.pedals().size();
    juce::PopupMenu m;
    m.addSectionHeader (tile.pedal->type.name);
    m.addItem (1, tile.pedal->module->enabled ? "Switch off" : "Switch on");
    m.addItem (2, "Connect a footswitch (MIDI learn)...", onLearn != nullptr);
    if (const auto& l = tile.pedal->module->onOff.learned; l.code >= 0) m.addItem (3, "Stop following " + Param::nameOfController (l.code));
    m.addSeparator();
    m.addItem (4, "Use another pedal instead...");
    m.addItem (5, "Copy", n < Pedalboard::maxPedals);
    m.addItem (6, "Move left", i > 0);
    m.addItem (7, "Move right", i < n - 1);
    m.addSeparator();
    m.addItem (8, "Take it off the board");
    juce::Component::SafePointer<PedalboardPanel> self (this);
    juce::Component::SafePointer<PedalTile> safe (&tile);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (tile), [self, safe, p = tile.pedal] (int r)
    {
        if (self == nullptr || r <= 0) return;
        auto& b = self->board;
        const auto at = b.indexOf (*p->module);
        if (at < 0) return;
        if (r == 1) b.switchPedal (at, ! p->module->enabled);
        if (r == 2 && safe != nullptr) self->onLearn (*safe);
        if (r == 3) p->module->onOff.forget();
        if (r == 4) self->openPicker (at);
        if (r == 5) if (auto c = b.copyPedal (at)) self->choose (c);
        if (r == 6) b.movePedal (at, at - 1);
        if (r == 7) b.movePedal (at, at + 1);
        if (r == 8) b.removePedal (at);
        self->update();
    });
}

void PedalboardPanel::showSceneMenu (int scene)
{
    juce::PopupMenu m;
    m.addSectionHeader (board.sceneName (scene));
    m.addItem (1, "Name it...");
    m.addItem (2, "Connect a footswitch (MIDI learn)...", onLearn != nullptr);
    if (const auto& l = board.sceneSwitch (scene).learned; l.code >= 0) m.addItem (3, "Stop following " + Param::nameOfController (l.code));
    m.addItem (4, "Clear it", board.scene() != scene && board.isSceneUsed (scene));
    juce::Component::SafePointer<PedalboardPanel> self (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (*scenes[(size_t) scene]), [self, scene] (int r)
    {
        if (self == nullptr || r <= 0) return;
        if (r == 2) return self->onLearn (*self->scenes[(size_t) scene]);
        if (r == 3) return self->board.sceneSwitch (scene).forget();
        if (r == 4) return self->board.clearScene (scene);
        self->dialog = std::make_unique<juce::AlertWindow> ("Name this scene", "Such as Verse, Solo or Clean", juce::MessageBoxIconType::NoIcon, self);
        self->dialog->addTextEditor ("name", self->board.sceneName (scene));
        self->dialog->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
        self->dialog->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        self->dialog->enterModalState (true, juce::ModalCallbackFunction::create ([self, scene] (int ok)
        {
            if (self == nullptr || self->dialog == nullptr) return;
            const auto name = self->dialog->getTextEditorContents ("name");
            self->dialog = nullptr;
            if (ok == 1) self->board.nameScene (scene, name);
        }), false);
    });
}

void PedalboardPanel::mouseDown (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu() && (knobs == nullptr || e.y < knobs->getY())) choose (nullptr); // beside the pedals: the board itself
}

void PedalboardPanel::paint (juce::Graphics& g)
{
    g.setColour (juce::Colour (board.info.accent));
    const auto font = theme::body (21.0f, true);
    g.setFont (font);
    auto header = getLocalBounds().removeFromTop (34);
    g.drawText (board.info.name, header, juce::Justification::centredLeft);
    header.removeFromLeft ((int) juce::GlyphArrangement::getStringWidth (font, board.info.name) + 12);
    header.setRight ((presets.isVisible() ? presets.getX() : stage.getX()) - 8);
    g.setColour (theme::dim);
    g.setFont (theme::body (14.5f));
    g.drawText ("The guitar comes in on the left. Drag a pedal to move it", header.translated (0, 2), juce::Justification::centredLeft);
    if (! tiles.empty()) return;
    g.setColour (theme::panel);
    g.fillRoundedRectangle (rowArea.toFloat(), theme::corner);
    g.setColour (theme::text);
    g.setFont (theme::body (17.0f));
    g.drawFittedText (presets.isVisible() ? "An empty board. Start from a ready-made one, under Boards, or add a pedal." : "An empty board. Add a pedal to begin.", rowArea.reduced (20), juce::Justification::centred, 2);
}

void PedalboardPanel::resized()
{
    auto r = getLocalBounds();
    if (picker != nullptr) picker->setBounds (r);
    auto header = r.removeFromTop (34).reduced (0, 3);
    stage.setBounds (header.removeFromRight (96));
    header.removeFromRight (8);
    presets.setBounds (header.removeFromRight (86));
    r.removeFromTop (3);
    auto row = r.removeFromTop (30);
    for (auto& s : scenes) s->setBounds (row.removeFromLeft ((getWidth() + 5) / (int) scenes.size()).withTrimmedRight (5));
    r.removeFromTop (6);
    auto pedalRow = r.removeFromTop (juce::jlimit (104, 170, r.getHeight() - 206));
    add.setBounds (pedalRow.removeFromRight (62).withSizeKeepingCentre (62, juce::jmin (80, pedalRow.getHeight())));
    pedalRow.removeFromRight (6);
    rowArea = pedalRow;
    const auto each = juce::jmin (100, (pedalRow.getWidth() + 5) / juce::jmax (1, (int) tiles.size()));
    for (auto& t : tiles)
    {
        const auto place = pedalRow.removeFromLeft (each).withTrimmedRight (5);
        if (! (t->isMouseButtonDown() && t->getHeight() == place.getHeight() && t->getY() == place.getY() && t->getX() != place.getX())) t->setBounds (place);
    }
    r.removeFromTop (8);
    if (knobs != nullptr) knobs->setBounds (r);
}

//==============================================================================
StageView::StageView (Pedalboard& b, std::function<void()> close) : board (b), onClose (std::move (close))
{
    setOpaque (true);
    for (int i = 0; i < Pedalboard::numScenes; ++i)
    {
        scenes.push_back (std::make_unique<SceneButton> (board, i, true));
        addAndMakeVisible (*scenes.back());
    }
    done.setWantsKeyboardFocus (false);
    done.onClick = [this] { onClose(); };
    addAndMakeVisible (done);
    update();
    startTimerHz (20);
}

Module* StageView::tuner() const
{
    for (const auto& p : board.pedals()) if (p->type.id == "tuner") return p->module.get();
    return nullptr;
}

void StageView::timerCallback()
{
    if (seen != board.version()) update();
    repaint (tunerArea);
}

void StageView::update()
{
    seen = board.version();
    tiles.clear();
    for (const auto& p : board.pedals())
    {
        tiles.push_back (std::make_unique<PedalTile> (board, p, true));
        addAndMakeVisible (*tiles.back());
    }
    for (auto& s : scenes) s->repaint();
    resized();
}

void StageView::paint (juce::Graphics& g)
{
    g.fillAll (theme::background);
    g.setColour (theme::panel);
    g.fillRoundedRectangle (tunerArea.toFloat(), 10.0f);
    if (auto* t = dynamic_cast<Tuner*> (tuner())) return drawTuner (g, tunerArea.toFloat().reduced (10.0f), t->hear(), t->reference(), t->enabled);
    g.setColour (theme::text);
    g.setFont (theme::body (54.0f, true));
    g.drawFittedText (board.sceneName (board.scene()), tunerArea.reduced (20), juce::Justification::centred, 1);
}

void StageView::resized()
{
    auto r = getLocalBounds().reduced (16);
    auto top = r.removeFromTop (r.getHeight() / 4);
    done.setBounds (top.removeFromRight (110).withHeight (50));
    top.removeFromRight (12);
    tunerArea = top;
    r.removeFromTop (12);
    auto row = r.removeFromTop (juce::jmin (100, r.getHeight() / 5));
    const auto width = (row.getWidth() + 8) / (int) scenes.size();
    for (auto& s : scenes) s->setBounds (row.removeFromLeft (width).withTrimmedRight (8));
    r.removeFromTop (12);
    const auto n = (int) tiles.size();
    const auto rows = n > 7 ? 2 : 1, columns = juce::jmax (1, (n + rows - 1) / rows);
    const auto w = juce::jmin (220, (r.getWidth() + 10) / columns), h = juce::jmin (440, (r.getHeight() + 10) / rows);
    for (int i = 0; i < n; ++i) tiles[(size_t) i]->setBounds (r.getX() + (r.getWidth() - columns * w + 10) / 2 + (i % columns) * w, r.getY() + (i / columns) * h, w - 10, h - 10);
}

} // namespace ek
