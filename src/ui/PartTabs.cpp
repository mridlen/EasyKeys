#include "PartTabs.h"

namespace ek
{

class PartTabs::Row final : public juce::Component
{
public:
    explicit Row (PartTabs& t) : tabs (t) {}

    juce::Rectangle<int> tab (int i) const { return juce::Rectangle<int> (i * width, 0, width, getHeight()).withTrimmedRight (6); }

    void mouseUp (const juce::MouseEvent& e) override // not at once, as it may be the start of a scroll
    {
        if (e.mouseWasDraggedSinceMouseDown()) return;
        const auto& parts = tabs.song.current().keysplit.parts();
        for (int i = 0; i < (int) parts.size(); ++i)
            if (tab (i).contains (e.getPosition()) && tabs.onSelect) return tabs.onSelect (*parts[(size_t) i]);
    }

    void paint (juce::Graphics& g) override
    {
        const auto& parts = tabs.song.current().keysplit.parts();
        for (int i = 0; i < (int) parts.size(); ++i)
        {
            auto r = tab (i);
            if (! g.getClipBounds().intersects (r)) continue;
            const auto chosen = parts[(size_t) i] == tabs.selected;
            g.setColour (chosen ? theme::raised : theme::panel);
            g.fillRoundedRectangle (r.toFloat(), theme::corner);
            g.setColour (theme::part (Keysplit::colourOf (parts, *parts[(size_t) i])).withAlpha (chosen ? 1.0f : 0.6f));
            g.fillRoundedRectangle (r.removeFromLeft (5).toFloat(), 2.0f);
            if (parts[(size_t) i]->isLinked())
            {
                // Two links of a chain: it shares its sound with another tab
                auto mark = r.removeFromRight (26).toFloat().withSizeKeepingCentre (18.0f, 10.0f);
                g.setColour (theme::dim);
                g.drawRoundedRectangle (mark.withWidth (11.0f), 4.0f, 1.6f);
                g.drawRoundedRectangle (mark.withTrimmedLeft (7.0f), 4.0f, 1.6f);
            }
            g.setColour (chosen ? theme::text : theme::dim);
            g.setFont (theme::body (15.0f, chosen));
            g.drawText (parts[(size_t) i]->soundName, r.reduced (8, 0), juce::Justification::centredLeft);
        }
    }

    int width = 190;

private:
    PartTabs& tabs;
};

PartTabs::PartTabs (Song& k) : song (k), row (std::make_unique<Row> (*this))
{
    view.setViewedComponent (row.get(), false);
    view.setScrollBarsShown (false, false, false, true);
    view.setScrollOnDragMode (juce::Viewport::ScrollOnDragMode::all);
    view.setWantsKeyboardFocus (false);
    addAndMakeVisible (view);

    add.onClick = [this]
    {
        constexpr int linkItem = 50, unlinkItem = 51;
        const auto canSplit = selected != nullptr && selected->lowKey() < selected->highKey();
        juce::PopupMenu m;
        m.addItem (1, "Layer on the same keys");
        m.addItem (2, "Split, new sound on the left", canSplit);
        m.addItem (3, "Split, new sound on the right", canSplit);
        m.addItem (linkItem, "Add another range for this sound, on the right", canSplit);
        if (selected != nullptr && selected->isLinked()) m.addItem (unlinkItem, "Make this range a sound of its own");
        // Copies of the selected sound, to be swapped for others one by one
        const auto keys = selected == nullptr ? 0 : selected->highKey() - selected->lowKey() + 1;
        const auto most = 1 + juce::jmin (song.room(), Keysplit::maxParts - (int) song.current().keysplit.parts().size());
        juce::PopupMenu zones;
        for (int n : { 2, 3, 4, 6, 8, 12, 16, 24, 32 }) zones.addItem (100 + n, juce::String (n) + " zones", n <= keys && n <= most);
        m.addSeparator();
        m.addSubMenu ("Divide its keys evenly", zones, keys > 1);
        m.addItem (100 + keys, keys <= most ? "One sound for each of its " + juce::String (keys) + " keys" : "One sound for each key (give it " + juce::String (most) + " keys or fewer first)", keys > 1 && keys <= most);
        juce::Component::SafePointer<PartTabs> self (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (add), [self] (int r)
        {
            if (self == nullptr || r <= 0) return;
            if (r == linkItem) { if (self->onLink) self->onLink(); }
            else if (r == unlinkItem) { if (self->onUnlink) self->onUnlink(); }
            else if (r > 100) { if (self->onDivide) self->onDivide (r - 100); }
            else if (self->onAdd) self->onAdd ((NewPart) (r - 1));
        });
    };
    split.onClick = [this] { if (onToggleSplit) onToggleSplit(); };
    mixer.onClick = [this] { if (onToggleMixer) onToggleMixer(); };
    for (auto* b : { &add, &split, &mixer }) { b->setWantsKeyboardFocus (false); addAndMakeVisible (b); }
}

PartTabs::~PartTabs() = default;

void PartTabs::update (Part* s, Open open)
{
    const auto& parts = song.current().keysplit.parts();
    selected = s;
    split.setButtonText (open == Open::keysplit ? "Back to sound" : "Keysplit");
    mixer.setButtonText (open == Open::mixer ? "Back to sound" : "Mixer");
    add.setEnabled ((int) parts.size() < Keysplit::maxParts && song.room() > 0);
    resized();
    row->repaint();
    for (int i = 0; i < (int) parts.size(); ++i)
    {
        if (parts[(size_t) i] != s) continue;
        const auto t = row->tab (i);
        const auto from = view.getViewPositionX(), w = view.getViewWidth();
        if (t.getX() < from)              view.setViewPosition (t.getX(), 0);
        else if (t.getRight() > from + w) view.setViewPosition (t.getRight() - w, 0);
    }
}

void PartTabs::resized()
{
    auto r = getLocalBounds();
    mixer.setBounds (r.removeFromRight (104));
    r.removeFromRight (6);
    split.setBounds (r.removeFromRight (104));
    r.removeFromRight (10);
    const auto n = (int) song.current().keysplit.parts().size();
    const auto space = r.getWidth() - 104;
    if (space <= 0) return;
    row->width = juce::jlimit (112, 190, space / n);
    row->setSize (n * row->width, getHeight());
    view.setBounds (r.removeFromLeft (juce::jmin (space, row->getWidth())));
    add.setBounds (r.removeFromLeft (98));
}

} // namespace ek
