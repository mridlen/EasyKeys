#include "LearnView.h"

namespace ek
{

LearnView::LearnView (juce::Component& s, std::function<juce::StringArray (int, const Param&)> o) : surface (s), others (std::move (o))
{
    for (auto* b : { &forget, &latching, &done }) { b->setWantsKeyboardFocus (false); addAndMakeVisible (b); }
    done.onClick = [this] { close(); };
    forget.onClick = [this] { if (auto* p = chosenParam()) { p->forget(); isListening = true; before.clear(); } refresh(); };
    latching.onClick = [this] { if (auto* p = chosenParam()) p->learned.isLatching = ! p->learned.isLatching; refresh(); };
    setVisible (false);
}

void LearnView::open (juce::Component* c)
{
    lastMoved = -1;
    setVisible (true);
    toFront (false);
    choose (c);
    startTimerHz (15);
}

void LearnView::close()
{
    stopTimer();
    chosen = nullptr;
    isListening = false;
    setVisible (false);
    if (onClosed) onClosed();
}

void LearnView::choose (juce::Component* c)
{
    chosen = c;
    isListening = c != nullptr;
    before.clear();
    refresh();
}

Param* LearnView::chosenParam() const
{
    auto* c = dynamic_cast<ParamControl*> (chosen.getComponent());
    return c != nullptr ? &c->controlled() : nullptr;
}

bool LearnView::take (int code, float value)
{
    if (! isOpen()) return false;
    if (Param::isPress (code))
    {
        // Notes and program changes, from a foot controller's switches: only for what is a switch itself
        auto* c = dynamic_cast<ParamControl*> (chosen.getComponent());
        if (c == nullptr || ! c->takesPresses() || value < 0.5f) return false;
    }
    lastMoved = code;
    auto* p = chosenParam();
    if (p == nullptr || ! isListening) return false;
    if (Param::isSustainPedal (code) && p->spec.kind != Param::Kind::toggle) return true; // it can only press buttons and switch things

    // Worn sliders send a little by themselves, so it has to be a real movement. A button goes all the way at once.
    const auto first = before.emplace (code, value).first->second;
    if (value > 0.0f && value < 1.0f && std::abs (value - first) < 0.02f) return true;
    if (p->learned.code != code) p->learn (code);
    p->learned.at = value;
    isListening = false;
    refresh();
    return true;
}

//==============================================================================
void LearnView::collect (juce::Component& c, juce::Rectangle<int> visible, std::vector<Spot>& to) const
{
    for (auto* child : c.getChildren())
    {
        if (child == this || ! child->isVisible()) continue;
        const auto area = surface.getLocalArea (child, child->getLocalBounds()).getIntersection (visible);
        if (area.getWidth() < 10 || area.getHeight() < 10) continue;
        if (auto* control = dynamic_cast<ParamControl*> (child)) { if (control->canLearn()) to.push_back ({ child, area, control->controlled().learned.code }); }
        else                                                     collect (*child, area, to);
    }
}

void LearnView::refresh()
{
    if (! isOpen()) return;
    std::vector<Spot> now;
    collect (surface, surface.getLocalBounds(), now);
    if (chosen != nullptr && std::none_of (now.begin(), now.end(), [this] (auto& s) { return s.component == chosen; })) chosen = nullptr; // another page is on show
    spots = std::move (now);

    auto* p = chosenParam();
    forget.setVisible (p != nullptr && p->learned.code >= 0);
    latching.setVisible (forget.isVisible() && p->spec.kind == Param::Kind::toggle && ! Param::isProgram (p->learned.code));
    if (latching.isVisible()) latching.setButtonText (p->learned.isLatching ? "On while down" : "Each press switches");
    repaint();
}

bool LearnView::hitTest (int x, int y)
{
    return banner.contains (x, y) || std::any_of (spots.begin(), spots.end(), [&] (auto& s) { return s.area.contains (x, y); });
}

void LearnView::mouseDown (const juce::MouseEvent& e)
{
    if (banner.contains (e.getPosition())) return;
    for (auto& s : spots) if (s.area.contains (e.getPosition())) return choose (s.component);
}

juce::String LearnView::message() const
{
    const auto* p = chosenParam();
    const juce::String moved = lastMoved >= 0 ? " Last moved: " + Param::nameOfController (lastMoved) + "." : juce::String();
    if (p == nullptr) return "Tap anything outlined, then move a slider, knob or button on your keyboard." + moved;
    if (auto* c = dynamic_cast<ParamControl*> (chosen.getComponent()); c->takesPresses() && p->learned.code < 0)
        return "Now press a switch on your foot controller, or a button on your keyboard. A note or a program change will do." + moved;
    if (p->learned.code < 0) return "Now move a slider, knob or button on your keyboard." + moved;

    auto s = "Follows " + Param::nameOfController (p->learned.code) + ".";
    if (const auto also = others (p->learned.code, *p); ! also.isEmpty())
        s << " That also moves " << also.joinIntoString (", ", 0, 3) << (also.size() > 3 ? " and " + juce::String (also.size() - 3) + " more" : juce::String()) << ".";
    if (isListening)                                s << " Move another to change it.";
    else if (p->spec.kind != Param::Kind::toggle)   s << " It takes over when it passes where this is set.";
    return s;
}

void LearnView::paint (juce::Graphics& g)
{
    for (const auto& s : spots)
    {
        const auto isChosen = s.component == chosen;
        const auto r = s.area.toFloat().reduced (1.0f);
        g.setColour (theme::amber.withAlpha (isChosen ? 0.28f : s.code >= 0 ? 0.12f : 0.04f));
        g.fillRoundedRectangle (r, theme::corner);
        g.setColour (theme::amber.withAlpha (isChosen || s.code >= 0 ? 1.0f : 0.4f));
        g.drawRoundedRectangle (r, theme::corner, isChosen ? 2.5f : 1.2f);
        if (s.code < 0) continue;
        const auto font = theme::label (12.5f, true);
        const auto text = Param::nameOfController (s.code).upToFirstOccurrenceOf (" (", false, false);
        const auto tag = r.withHeight (15.0f).withWidth (juce::jmin (r.getWidth(), juce::GlyphArrangement::getStringWidth (font, text) + 8.0f));
        g.fillRoundedRectangle (tag, 3.0f);
        g.setColour (theme::background);
        g.setFont (font);
        g.drawText (text, tag, juce::Justification::centred);
    }

    g.setColour (theme::panel);
    g.fillRoundedRectangle (banner.toFloat(), theme::corner);
    g.setColour (theme::amber);
    g.drawRoundedRectangle (banner.toFloat().reduced (1.0f), theme::corner, 2.0f);
    auto r = banner.reduced (20, 16).withTrimmedRight (350);
    const auto* p = chosenParam();
    g.setFont (theme::body (21.0f, true));
    g.drawText (p != nullptr ? p->spec.name : juce::String ("MIDI learn"), r.removeFromTop (32), juce::Justification::centredLeft);
    g.setColour (theme::text);
    g.setFont (theme::body (16.5f));
    g.drawFittedText (message(), r, juce::Justification::topLeft, 3);
}

void LearnView::resized()
{
    auto r = banner.reduced (20, 0).withSizeKeepingCentre (banner.getWidth() - 40, 40);
    done.setBounds (r.removeFromRight (90));
    r.removeFromRight (8);
    forget.setBounds (r.removeFromRight (100));
    r.removeFromRight (8);
    latching.setBounds (r.removeFromRight (140));
}

} // namespace ek
