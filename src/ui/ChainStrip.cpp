#include "ChainStrip.h"

namespace ek
{

class ChainStrip::Tile final : public juce::Component
{
public:
    Tile (ChainStrip& s, Module& m) : module (m), strip (s)
    {
        setRepaintsOnMouseActivity (true);
        setTitle (m.info.name);
    }

    Module& module;
    bool shownEnabled = false;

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

        auto text = getLocalBounds().withTrimmedLeft (lamp().getRight()).withTrimmedRight (8);
        g.setColour (on ? theme::text : theme::dim);
        g.setFont (theme::body (17.0f, true));
        if (module.info.isInstrument)
        {
            g.drawText (module.info.name, text.removeFromTop (getHeight() / 2 + 5), juce::Justification::bottomLeft);
            g.setColour (theme::dim);
            g.setFont (theme::label (14.5f));
            g.drawText (module.info.id == "input" ? "Audio input" : "Instrument", text.removeFromTop (19), juce::Justification::topLeft);
        }
        else
        {
            g.drawText (module.info.name, text, juce::Justification::centredLeft);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        pressedLamp = lamp().contains (e.getPosition());
        startX = getX();
        dragging = false;
        if (! pressedLamp) { strip.select (module); if (strip.onSelect) strip.onSelect (module); }
        toFront (false);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (module.info.isInstrument || pressedLamp || (! dragging && std::abs (e.getDistanceFromDragStartX()) < 6)) return;
        dragging = true;
        strip.dragTile (*this, startX + e.getEventRelativeTo (&strip).getDistanceFromDragStartX());
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (dragging) strip.layout (true);
        else if (pressedLamp && lamp().contains (e.getPosition())) { module.enabled = ! module.enabled; repaint(); }
        dragging = false;
    }

private:
    juce::Rectangle<int> lamp() const { return { 0, 0, 40, getHeight() }; } // a target big enough for a finger

    ChainStrip& strip;
    int startX = 0;
    bool dragging = false, pressedLamp = false;
};

ChainStrip::ChainStrip (Chain& c) : chain (c), selected (&c.instrument())
{
    tiles.push_back (std::make_unique<Tile> (*this, c.instrument()));
    for (int i = 0; i < c.numEffects(); ++i) tiles.push_back (std::make_unique<Tile> (*this, c.effectAt (i)));
    for (auto& t : tiles) addAndMakeVisible (*t);
    startTimerHz (8); // loading a sound can change switches and order
}

ChainStrip::~ChainStrip() = default;

void ChainStrip::select (Module& m) { selected = &m; repaint(); }

bool ChainStrip::isCurrent() const { return &tiles.front()->module == &chain.instrument(); }

void ChainStrip::timerCallback()
{
    for (auto& t : tiles)
        if (t->shownEnabled != t->module.enabled.load()) { t->shownEnabled = t->module.enabled; t->repaint(); }
    if (! isMouseButtonDown (true)) layout (true);
}

juce::Rectangle<int> ChainStrip::slotBounds (int position) const
{
    constexpr int gap = 22, first = 190;
    if (position == 0) return { 0, 0, first, getHeight() };
    const auto n = chain.numEffects();
    const auto w = (getWidth() - first - gap * n) / n;
    return { first + gap + (position - 1) * (w + gap), 0, w, getHeight() };
}

void ChainStrip::layout (bool animate, Tile* except)
{
    auto& animator = juce::Desktop::getInstance().getAnimator();
    for (auto& t : tiles)
    {
        int position = 0;
        for (int i = 0; i < chain.numEffects(); ++i) if (&chain.effectAt (i) == &t->module) position = i + 1;
        const auto target = slotBounds (position);
        if (t.get() == except || animator.getComponentDestination (t.get()) == target) continue;
        if (animate) animator.animateComponent (t.get(), target, 1.0f, 140, false, 1.0, 0.0);
        else         { animator.cancelAnimation (t.get(), false); t->setBounds (target); }
    }
}

void ChainStrip::dragTile (Tile& t, int x)
{
    t.setTopLeftPosition (juce::jlimit (slotBounds (1).getX(), slotBounds (chain.numEffects()).getX(), x), 0);
    int from = 0, to = 0;
    for (int i = 0; i < chain.numEffects(); ++i)
    {
        if (&chain.effectAt (i) == &t.module) from = i;
        if (std::abs (slotBounds (i + 1).getX() - t.getX()) < std::abs (slotBounds (to + 1).getX() - t.getX())) to = i;
    }
    if (from != to) { chain.moveEffect (from, to); layout (true, &t); }
}

void ChainStrip::resized() { layout (false); }

void ChainStrip::paint (juce::Graphics& g)
{
    g.setColour (theme::line);
    const auto y = (float) getHeight() * 0.5f;
    for (int i = 1; i <= chain.numEffects(); ++i)
    {
        const auto x1 = (float) slotBounds (i - 1).getRight() + 4.0f, x2 = (float) slotBounds (i).getX() - 4.0f;
        g.drawLine (x1, y, x2 - 3.0f, y, 2.0f);
        juce::Path p;
        p.addTriangle (x2 - 6, y - 5, x2 - 6, y + 5, x2 + 1, y);
        g.fillPath (p);
    }
}

} // namespace ek
