#include "PartTabs.h"

namespace ek
{

PartTabs::PartTabs (Song& k) : song (k)
{
    add.onClick = [this]
    {
        const auto canSplit = selected != nullptr && selected->lowKey() < selected->highKey();
        juce::PopupMenu m;
        m.addItem (1, "Layer on the same keys");
        m.addItem (2, "Split, new sound on the left", canSplit);
        m.addItem (3, "Split, new sound on the right", canSplit);
        juce::Component::SafePointer<PartTabs> self (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (add), [self] (int r)
        {
            if (self != nullptr && r > 0 && self->onAdd) self->onAdd ((NewPart) (r - 1));
        });
    };
    split.onClick = [this] { if (onToggleSplit) onToggleSplit(); };
    for (auto* b : { &add, &split }) { b->setWantsKeyboardFocus (false); addAndMakeVisible (b); }
}

void PartTabs::update (Part* s, bool splitShown)
{
    selected = s;
    split.setButtonText (splitShown ? "Back to sound" : "Keysplit & mixer");
    add.setEnabled ((int) song.current().keysplit.parts().size() < Keysplit::maxParts);
    resized();
    repaint();
}

juce::Rectangle<int> PartTabs::tab (int i) const
{
    const auto n = (int) song.current().keysplit.parts().size();
    const auto w = juce::jmin (190, (getWidth() - 104 - 134) / n);
    return juce::Rectangle<int> (i * w, 0, w, getHeight()).withTrimmedRight (6);
}

void PartTabs::resized()
{
    const auto last = tab ((int) song.current().keysplit.parts().size() - 1);
    add.setBounds (last.getRight() + 6, 0, 98, getHeight());
    split.setBounds (getWidth() - 128, 0, 128, getHeight());
}

void PartTabs::mouseDown (const juce::MouseEvent& e)
{
    const auto& parts = song.current().keysplit.parts();
    for (int i = 0; i < (int) parts.size(); ++i)
        if (tab (i).contains (e.getPosition()) && onSelect) return onSelect (*parts[(size_t) i]);
}

void PartTabs::paint (juce::Graphics& g)
{
    const auto& parts = song.current().keysplit.parts();
    for (int i = 0; i < (int) parts.size(); ++i)
    {
        auto r = tab (i);
        const auto chosen = parts[(size_t) i] == selected;
        g.setColour (chosen ? theme::raised : theme::panel);
        g.fillRoundedRectangle (r.toFloat(), theme::corner);
        g.setColour (theme::part (i).withAlpha (chosen ? 1.0f : 0.6f));
        g.fillRoundedRectangle (r.removeFromLeft (5).toFloat(), 2.0f);
        g.setColour (chosen ? theme::text : theme::dim);
        g.setFont (theme::body (15.0f, chosen));
        g.drawText (parts[(size_t) i]->soundName, r.reduced (8, 0), juce::Justification::centredLeft);
    }
}

} // namespace ek
