#include "ChainStrip.h"
#include "Controls.h"
#include "../instruments/PluginModule.h"
#include "../effects/Arpeggiator.h"
#include "../effects/Sequencer.h"
#include <map>

namespace ek
{

class ChainStrip::Tile final : public juce::Component, public ParamControl, private juce::Timer
{
public:
    // Its lamp can follow a button or pedal, as can the arpeggiator's and the sequencer's; an instrument isn't switched off
    Param& controlled() override { return module.onOff; }
    bool canLearn() override { return ! module.info.isInstrument; }
    bool takesPresses() override { return canLearn(); }
    bool hasMenuOfItsOwn() override { return isEffect(); }

    Tile (ChainStrip& s, Module& m) : module (m), strip (s)
    {
        setRepaintsOnMouseActivity (true);
        setTitle (m.displayName());
    }

    Module& module;
    bool shownEnabled = false;
    bool isEffect() const { return ! module.info.isInstrument && &module != (Module*) strip.chain.arpeggiator() && &module != (Module*) strip.chain.sequencer(); }
    int number = 0; // when there are several of the same kind

    void paint (juce::Graphics& g) override
    {
        const auto on = module.enabled.load();
        const auto chosen = strip.selected == &module;
        const auto accent = juce::Colour (module.info.accent);
        auto r = getLocalBounds().toFloat().reduced (1.0f);

        g.setColour (chosen || isMouseOver() ? theme::raised : theme::panel);
        g.fillRoundedRectangle (r, theme::corner);
        if (chosen)
        {
            g.setColour (accent);
            g.drawRoundedRectangle (r, theme::corner, 2.0f);
        }

        const auto l = lamp().toFloat().withSizeKeepingCentre (13.0f, 13.0f);
        g.setColour (on ? accent : theme::background);
        g.fillEllipse (l);
        if (on) { g.setColour (accent.withAlpha (0.25f)); g.fillEllipse (l.expanded (4.0f)); }
        else    { g.setColour (theme::line); g.drawEllipse (l, 1.5f); }

        g.setColour (on ? theme::text : theme::dim);
        g.setFont (theme::body (17.0f, true));
        auto text = getLocalBounds().withTrimmedLeft (lamp().getRight()).withTrimmedRight (8);
        if (module.info.isInstrument)
        {
            g.drawText (module.info.name, text.removeFromTop (getHeight() / 2 + 5), juce::Justification::bottomLeft);
            g.setColour (theme::dim);
            g.setFont (theme::label (14.5f));
            g.drawText (module.info.id == "input" ? "Audio input" : module.info.id == "mix" ? "Everything, mixed" : "Instrument", text.removeFromTop (19), juce::Justification::topLeft);
        }
        else
        {
            g.setFont (theme::body (15.0f, true));
            const auto room = (float) getWidth() - (number > 0 ? 24.0f : 8.0f);
            const auto isTight = module.info.brief.isNotEmpty() && juce::GlyphArrangement::getStringWidth (theme::body (15.0f, true), module.displayName()) > room;
            g.drawText ((isTight ? module.info.brief : module.displayName()) + (number > 0 ? " " + juce::String (number) : juce::String()),
                        getLocalBounds().withTrimmedTop (lamp().getBottom() - 2).withTrimmedBottom (4), juce::Justification::centred);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
        {
            pressedLamp = dragging = false;
            isForMenu = true;
            if (isEffect()) strip.showMenu (*this);
            return;
        }
        isForMenu = false;
        if (isEffect()) startTimer (600); // as a right click, for fingers
        pressedLamp = lamp().contains (e.getPosition());
        startX = getX();
        dragging = false;
        if (! pressedLamp) { strip.select (module); if (strip.onSelect) strip.onSelect (module); }
        toFront (false);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (e.getDistanceFromDragStart() >= 6) stopTimer();
        if (! isEffect() || isForMenu || pressedLamp || (! dragging && std::abs (e.getDistanceFromDragStartX()) < 6)) return;
        dragging = true;
        strip.dragTile (*this, startX + e.getEventRelativeTo (&strip).getDistanceFromDragStartX());
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        stopTimer();
        if (dragging) strip.layout (true);
        else if (pressedLamp && lamp().contains (e.getPosition())) { module.enabled = ! module.enabled; repaint(); }
        dragging = false;
    }

private:
    void timerCallback() override
    {
        stopTimer();
        if (dragging) return;
        isForMenu = true;
        pressedLamp = false;
        strip.showMenu (*this);
    }

    juce::Rectangle<int> lamp() const // a target big enough for a finger
    {
        if (module.info.isInstrument) return { 0, 0, 40, getHeight() };
        return getLocalBounds().removeFromTop (getHeight() / 2 + 2).withSizeKeepingCentre (juce::jmin (48, getWidth()), getHeight() / 2 + 2);
    }

    ChainStrip& strip;
    int startX = 0;
    bool dragging = false, pressedLamp = false, isForMenu = false;
};

ChainStrip::ChainStrip (Chain& c) : chain (c), selected (&c.instrument())
{
    tiles.push_back (std::make_unique<Tile> (*this, c.instrument()));
    addAndMakeVisible (*tiles.front());
    if (auto* a = c.arpeggiator())
    {
        arpTile = std::make_unique<Tile> (*this, *a);
        addAndMakeVisible (*arpTile);
    }
    if (auto* s = c.sequencer())
    {
        seqTile = std::make_unique<Tile> (*this, *s);
        addAndMakeVisible (*seqTile);
    }
    add.setTitle ("Add an effect");
    add.setWantsKeyboardFocus (false);
    add.onClick = [this] { showAddMenu(); };
    addAndMakeVisible (add);
    update();
    startTimerHz (8); // loading a sound can change any of it
}

ChainStrip::~ChainStrip() = default;

void ChainStrip::select (Module& m) { selected = &m; update(); repaint(); }

bool ChainStrip::isCurrent() const { return &tiles.front()->module == &chain.instrument(); }

void ChainStrip::update()
{
    auto changed = false;
    for (size_t i = tiles.size(); --i > 0;)
        if (chain.positionOf (tiles[i]->module) < 0) { tiles.erase (tiles.begin() + (int) i); changed = true; }

    std::map<juce::String, int> total, soFar;
    for (int i = 0; i < chain.numEffects(); ++i) ++total[chain.effectAt (i).displayName()];
    for (int i = 0; i < chain.numEffects(); ++i)
    {
        auto& m = chain.effectAt (i);
        auto tile = std::find_if (tiles.begin(), tiles.end(), [&m] (auto& t) { return &t->module == &m; });
        if (tile == tiles.end())
        {
            tiles.push_back (std::make_unique<Tile> (*this, m));
            tile = std::prev (tiles.end());
            addAndMakeVisible (**tile);
            (*tile)->setBounds (slotBounds (i + 1));
            changed = true;
        }
        const auto number = total[m.displayName()] > 1 ? ++soFar[m.displayName()] : 0;
        if ((*tile)->number != number) { (*tile)->number = number; (*tile)->repaint(); }
    }
    if (! changed) return;
    add.setVisible (chain.numEffects() < Chain::maxEffects);
    layout (true);
    repaint();
}

void ChainStrip::timerCallback()
{
    if (isMouseButtonDown (true)) return;
    update();
    for (auto& t : tiles)
        if (t->shownEnabled != t->module.enabled.load()) { t->shownEnabled = t->module.enabled; t->repaint(); }
    for (auto* t : { arpTile.get(), seqTile.get() })
        if (t != nullptr && t->shownEnabled != t->module.enabled.load()) { t->shownEnabled = t->module.enabled; t->repaint(); }
    layout (true);
    if (isCurrent() && selected != &chain.instrument() && selected != (Module*) chain.arpeggiator() && selected != (Module*) chain.sequencer() && chain.positionOf (*selected) < 0)
        open (&chain.instrument()); // what was open has gone
}

void ChainStrip::open (Module* m)
{
    if (m == nullptr) return;
    select (*m);
    if (onSelect) onSelect (*m);
}

/** One item for each kind of effect, numbered from here, and then one to find a plugin. */
static constexpr int pluginItem = 99;
static juce::PopupMenu effectMenu (int firstId)
{
    juce::PopupMenu m;
    std::vector<std::pair<juce::String, int>> byName; // the numbers stay those of the list, in whatever order they are shown
    for (const auto& t : Chain::effectTypes()) byName.emplace_back (t.name, firstId + (int) byName.size());
    std::sort (byName.begin(), byName.end(), [] (const auto& a, const auto& b) { return a.first.compareNatural (b.first) < 0; });
    for (const auto& [name, id] : byName) m.addItem (id, name);
    m.addSeparator();
    m.addItem (firstId + pluginItem, "Plugins...");
    return m;
}

void ChainStrip::pickPlugin (int position, bool replaces)
{
    if (! onPickPlugin) return;
    juce::Component::SafePointer<ChainStrip> self (this);
    const auto* was = replaces && juce::isPositiveAndBelow (position, chain.numEffects()) ? &chain.effectAt (position) : nullptr;
    onPickPlugin ([self, position, replaces, was] (const juce::PluginDescription& d)
    {
        if (self == nullptr) return;
        auto& c = self->chain;
        if (replaces && (! juce::isPositiveAndBelow (position, c.numEffects()) || &c.effectAt (position) != was)) return; // it has changed meanwhile
        auto* m = dynamic_cast<PluginModule*> (replaces ? c.swapEffect (position, "plugin-effect") : c.addEffect ("plugin-effect", position));
        if (m == nullptr) return;
        m->choose (d);
        m->openWindow();
        self->update();
        self->open (m);
    });
}

void ChainStrip::showAddMenu()
{
    if (chain.numEffects() >= Chain::maxEffects) return;
    juce::Component::SafePointer<ChainStrip> self (this);
    effectMenu (1).showMenuAsync (juce::PopupMenu::Options().withTargetComponent (add), [self] (int r)
    {
        if (self == nullptr || r <= 0) return;
        if (r == 1 + pluginItem) return self->pickPlugin (self->chain.numEffects(), false);
        self->open (self->chain.addEffect (Chain::effectTypes()[(size_t) r - 1].id, self->chain.numEffects()));
    });
}

void ChainStrip::showMenu (Tile& t)
{
    constexpr int swapFrom = 100, addFrom = 200;
    const auto hasRoom = chain.numEffects() < Chain::maxEffects;
    juce::PopupMenu m;
    m.addSectionHeader (t.module.displayName());
    if (auto* p = dynamic_cast<PluginModule*> (&t.module); p != nullptr && p->hasWindow()) m.addItem (4, "Open its window");
    m.addItem (1, t.module.enabled ? "Switch off" : "Switch on");
    m.addItem (5, "Switch with a button or pedal...");
    if (t.module.onOff.learned.code >= 0) m.addItem (6, "Stop following " + Param::nameOfController (t.module.onOff.learned.code));
    m.addSubMenu ("Swap for", effectMenu (swapFrom));
    m.addSubMenu ("Add after this", effectMenu (addFrom), hasRoom);
    m.addItem (2, "Make a copy", hasRoom);
    m.addSeparator();
    m.addItem (3, "Remove");
    juce::Component::SafePointer<ChainStrip> self (this);
    juce::Component::SafePointer<juce::Component> tile (&t);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (t), [self, tile, module = &t.module] (int r)
    {
        if (self == nullptr || r == 0) return;
        if (r == 5) { if (tile != nullptr && self->onLearn) self->onLearn (*tile); return; }
        if (r == 6) { module->onOff.forget(); return; }
        auto& c = self->chain;
        const auto at = c.positionOf (*module);
        if (at < 0) return; // another sound was loaded in the meantime
        if (r == addFrom + pluginItem)       return self->pickPlugin (at + 1, false);
        if (r == swapFrom + pluginItem)      return self->pickPlugin (at, true);
        if (r == 4)                          return static_cast<PluginModule&> (*module).openWindow();
        if (r >= addFrom)       self->open (c.addEffect (Chain::effectTypes()[(size_t) (r - addFrom)].id, at + 1));
        else if (r >= swapFrom) self->open (c.swapEffect (at, Chain::effectTypes()[(size_t) (r - swapFrom)].id));
        else if (r == 1)        module->enabled = ! module->enabled;
        else if (r == 2)        self->open (c.copyEffect (at));
        else
        {
            c.removeEffect (at);
            if (self->selected == module) self->open (c.numEffects() > 0 ? &c.effectAt (juce::jmin (at, c.numEffects() - 1)) : &c.instrument());
            self->update();
        }
    });
}

void ChainStrip::mouseDown (const juce::MouseEvent& e) { if (e.mods.isPopupMenu()) showAddMenu(); }

juce::Rectangle<int> ChainStrip::slotBounds (int position) const
{
    constexpr int first = 176, plus = 44;
    const auto lead = arpTile != nullptr ? 2 * (arpWidth + gap) : 0;
    if (position == 0) return { lead, 0, first, getHeight() };
    const auto n = chain.numEffects();
    const auto room = getWidth() - lead - first - (n < Chain::maxEffects ? gap + plus : 0);
    const auto w = juce::jmin (112, n > 0 ? room / n - gap : 0);
    return { lead + first + gap + (position - 1) * (w + gap), 0, position > n ? plus : w, getHeight() };
}

void ChainStrip::layout (bool animate, Tile* except)
{
    auto& animator = juce::Desktop::getInstance().getAnimator();
    add.setBounds (slotBounds (chain.numEffects() + 1));
    if (arpTile != nullptr) arpTile->setBounds (0, 0, arpWidth, getHeight());
    if (seqTile != nullptr) seqTile->setBounds (arpWidth + gap, 0, arpWidth, getHeight());
    for (auto& t : tiles)
    {
        const auto target = slotBounds (chain.positionOf (t->module) + 1);
        if (t.get() == except || animator.getComponentDestination (t.get()) == target) continue;
        if (animate) animator.animateComponent (t.get(), target, 1.0f, 140, false, 1.0, 0.0);
        else         { animator.cancelAnimation (t.get(), false); t->setBounds (target); }
    }
}

void ChainStrip::dragTile (Tile& t, int x)
{
    t.setTopLeftPosition (juce::jlimit (slotBounds (1).getX(), slotBounds (chain.numEffects()).getX(), x), 0);
    const auto from = chain.positionOf (t.module);
    int to = 0;
    for (int i = 0; i < chain.numEffects(); ++i)
    {
        const auto distance = [&] (int slot) { return std::abs (slotBounds (slot + 1).getX() - t.getX()); };
        if (distance (i) < distance (to)) to = i;
    }
    if (from >= 0 && from != to) { chain.moveEffect (from, to); layout (true, &t); }
}

void ChainStrip::resized() { layout (false); }

void ChainStrip::paint (juce::Graphics& g)
{
    g.setColour (theme::line);
    for (int i = arpTile != nullptr ? -1 : 1; i <= chain.numEffects(); ++i)
    {
        const auto y = (float) getHeight() * 0.5f, x = (float) (i < 0 ? arpWidth + gap : slotBounds (i).getX()) - 3.0f;
        juce::Path p;
        p.addTriangle (x - 7, y - 5, x - 7, y + 5, x, y);
        g.fillPath (p);
    }
}

} // namespace ek
