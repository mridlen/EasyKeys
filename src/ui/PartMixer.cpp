#include "PartMixer.h"
#include "../effects/Sequencer.h"

namespace ek
{

/** The four patterns of a sound's sequencer, so that every sound of a jam can be moved on from one place. A tap chooses one,
    and one on the pattern that is chosen switches the sequencer off or on. */
class PatternButtons final : public juce::Component, public juce::SettableTooltipClient
{
public:
    PatternButtons (Sequencer& s, juce::Colour c) : seq (s), colour (c)
    {
        setTitle ("Patterns");
        setTooltip ("The sequencer's patterns. Another comes in at the next bar; the same again switches it off or on");
    }

    void update()
    {
        const auto now = seq.pattern() | (seq.enabled ? 8 : 0) | (seq.playingStep() >= 0 ? 16 | seq.playingPattern() << 5 : 0) | (int) (seq.changeCount() << 8);
        if (now != last) { last = now; repaint(); }
    }
    void paint (juce::Graphics& g) override
    {
        for (int i = 0; i < Sequencer::numPatterns; ++i)
        {
            const auto r = area (i).toFloat().reduced (1.5f, 0.0f);
            const auto chosen = seq.pattern() == i, on = seq.enabled.load();
            g.setColour (chosen && on ? colour.withAlpha (0.45f) : theme::raised);
            g.fillRoundedRectangle (r, 4.0f);
            if (seq.playingStep() >= 0 && seq.playingPattern() == i) { g.setColour (colour); g.drawRoundedRectangle (r.reduced (1.0f), 4.0f, 2.0f); }
            g.setColour ((chosen && on ? theme::text : theme::dim).withMultipliedAlpha (seq.isEmpty (i) ? 0.5f : 1.0f));
            g.setFont (theme::label (16.0f, true));
            g.drawText (juce::String::charToString ((juce::juce_wchar) ('A' + i)), r, juce::Justification::centred);
        }
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) return;
        const auto i = juce::jlimit (0, Sequencer::numPatterns - 1, e.x * Sequencer::numPatterns / juce::jmax (1, getWidth()));
        if (seq.pattern() == i) seq.enabled = ! seq.enabled;
        else                    { seq.choosePattern (i); seq.enabled = true; }
        repaint();
    }

private:
    juce::Rectangle<int> area (int i) const { const auto w = getWidth() / Sequencer::numPatterns; return { i * w, 0, w, getHeight() }; }
    Sequencer& seq;
    juce::Colour colour;
    int last = -1;
};

class PartMixer::Strip final : public juce::Component
{
public:
    static constexpr int width = 136, gap = 8;

    Strip (PartMixer& m, Part& p, juce::Colour c)
        : part (p), mixer (m), colour (c), fader (p.param ("level"), c), pan (p.param ("pan"), "Pan", c),
          mute (p.param ("mute"), "Mute", theme::danger), solo (p.param ("solo"), "Solo", c),
          patterns (*p.sound().sequencer(), c),
          watcher ({ &p.param ("low"), &p.param ("high"), &p.param ("noKeyboard") }, [this] { repaint(); })
    {
        for (auto* x : std::initializer_list<juce::Component*> { &fader, &pan, &mute, &solo, &patterns, &edit, &remove }) addAndMakeVisible (x);
        for (auto* x : std::initializer_list<juce::Component*> { &fader, &pan }) x->setViewportIgnoreDragFlag (true); // a finger on these moves them, not the page
        for (auto* b : { &edit, &remove }) b->setWantsKeyboardFocus (false);
        edit.onClick = [this] { if (mixer.onEdit) mixer.onEdit (part); };
        remove.onClick = [this] { if (mixer.onRemove) mixer.onRemove (part); };
        remove.setTitle ("Remove " + p.soundName);
        remove.setVisible (m.song.current().keysplit.parts().size() > 1);
    }

    Part& part;
    void showLevel() { fader.showLevel (part.takePeak()); patterns.update(); }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! e.mouseWasDraggedSinceMouseDown() && mixer.onSelect) mixer.onSelect (part);
    }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        g.setColour (theme::panel);
        g.fillRoundedRectangle (r, theme::corner);
        g.setColour (colour);
        g.fillRoundedRectangle (r.withHeight (4.0f), 2.0f);
        if (mixer.selected == &part) g.drawRoundedRectangle (r.reduced (1.0f), theme::corner, 1.6f);
        g.setColour (theme::text);
        g.setFont (theme::body (15.0f, true));
        g.drawText (part.soundName, 10, 8, getWidth() - (remove.isVisible() ? 42 : 18), 26, juce::Justification::centredLeft);
        g.setColour (theme::dim);
        g.setFont (theme::label (14.0f));
        const auto low = part.param ("low").text(), high = part.param ("high").text();
        g.drawText (part.isDeaf() ? "No keyboard" : part.lowKey() == 0 && part.highKey() == 127 ? "All keys" : low == high ? low : low + " to " + high,
                    10, 33, getWidth() - 16, 18, juce::Justification::centredLeft);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        remove.setBounds (r.removeFromTop (26).removeFromRight (26));
        r.removeFromTop (20);
        edit.setBounds (r.removeFromBottom (30));
        r.removeFromBottom (8);
        patterns.setBounds (r.removeFromBottom (28));
        r.removeFromBottom (8);
        fader.setBounds (r.removeFromLeft (r.getWidth() / 2 - 4));
        r = r.withSizeKeepingCentre (r.getWidth(), Knob::height + 8 + 30 + 6 + 30);
        pan.setBounds (r.removeFromTop (Knob::height));
        r.removeFromTop (8);
        mute.setBounds (r.removeFromTop (30));
        r.removeFromTop (6);
        solo.setBounds (r.removeFromTop (30));
    }

private:
    PartMixer& mixer;
    juce::Colour colour;
    Fader fader;
    Knob pan;
    Switch mute, solo;
    PatternButtons patterns;
    juce::TextButton edit { "Sound" }, remove { "x" };
    ParamWatcher watcher;
};

//==============================================================================
PartMixer::PartMixer (Song& s, AudioHost& h) : song (s), host (h)
{
    view.setViewedComponent (&row, false);
    view.setScrollBarsShown (false, true);
    view.setScrollBarThickness (10);
    view.setScrollOnDragMode (juce::Viewport::ScrollOnDragMode::nonHover);
    view.setWantsKeyboardFocus (false);
    addAndMakeVisible (view);
    startTimerHz (30);
}

PartMixer::~PartMixer() = default;

void PartMixer::update (Part* s)
{
    const auto& all = song.current().keysplit.parts();
    std::vector<Part*> parts; // a channel for each sound: the other ranges of a linked sound share its level and pan
    for (auto* p : all) if (! p->isRange()) parts.push_back (p);
    const auto isOther = selected != s;
    selected = s;
    if (! std::equal (strips.begin(), strips.end(), parts.begin(), parts.end(), [] (auto& strip, auto* p) { return &strip->part == p; }))
    {
        strips.clear();
        for (size_t i = 0; i < parts.size(); ++i)
        {
            strips.push_back (std::make_unique<Strip> (*this, *parts[i], theme::part (Keysplit::colourOf (all, *parts[i]))));
            row.addAndMakeVisible (*strips.back());
        }
        resized();
    }
    for (auto& x : strips)
    {
        x->repaint();
        if (isOther && &x->part == selected) bringIntoView (*x);
    }
}

void PartMixer::bringIntoView (const Strip& s)
{
    const auto from = view.getViewPositionX(), w = view.getViewWidth();
    if (s.getX() < from)                         view.setViewPosition (s.getX(), 0);
    else if (s.getRight() + Strip::gap > from + w) view.setViewPosition (s.getRight() + Strip::gap - w, 0);
}

void PartMixer::timerCallback()
{
    if (! isVisible()) return;
    for (auto& s : strips) s->showLevel();

    // Playing a key shows the channel it is heard on
    const auto note = host.lastNote.exchange (-1);
    if (note < 0) return;
    const Strip* first = nullptr;
    for (auto& s : strips)
    {
        if (s->part.isDeaf() || ! s->part.covers (note)) continue;
        if (view.getViewArea().contains (s->getBounds())) return;
        if (first == nullptr) first = s.get();
    }
    if (first != nullptr) bringIntoView (*first);
}

void PartMixer::resized()
{
    view.setBounds (getLocalBounds());
    const auto wanted = (int) strips.size() * (Strip::width + Strip::gap);
    const auto isWider = wanted > getWidth();
    const auto height = juce::jmin (400, getHeight() - (isWider ? view.getScrollBarThickness() + 6 : 0));
    row.setSize (wanted, height);
    for (size_t i = 0; i < strips.size(); ++i) strips[i]->setBounds ((int) i * (Strip::width + Strip::gap), 0, Strip::width, height);
}

} // namespace ek
