#include "PartTabs.h"
#include "TabDrag.h"

namespace ek
{

/** The tabs themselves. A tab is picked by a click or a tap. Dragged sideways it moves among the
    others; while there are more than fit, a drag scrolls them instead, unless the tab is held still
    a moment first. Right-click, or holding a finger on it, offers what can be done with that sound. */
class PartTabs::Row final : public juce::Component,
                            private juce::Timer
{
public:
    explicit Row (PartTabs& t) : tabs (t) {}

    static constexpr int hold = 400; // ms, before a held tab is picked up when the row scrolls

    juce::Rectangle<int> tab (int i) const { return juce::Rectangle<int> (i * width, 0, width, getHeight()).withTrimmedRight (6); }
    int tabAt (juce::Point<int> p) const
    {
        const auto& parts = tabs.song.current().keysplit.parts();
        for (int i = 0; i < (int) parts.size(); ++i) if (tab (i).contains (p)) return i;
        return -1;
    }
    bool fits() const { return getWidth() <= tabs.view.getViewWidth(); }
    bool isCarrying() const { return drag.isCarrying(); }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const auto i = tabAt (e.getPosition());
        drag.release();
        heldStill = false;
        if (i < 0) return;
        auto& split = tabs.song.current().keysplit;
        auto& part = *split.parts()[(size_t) i];
        if (e.mods.isPopupMenu()) return showMenu (part);

        std::vector<int> carried;
        for (auto* p : split.movesWith (part))
            carried.push_back ((int) (std::find (split.parts().begin(), split.parts().end(), p) - split.parts().begin()));
        drag.press (carried, (int) split.parts().size(), (float) e.x, 0, width);
        pressed = &part;
        lastScreen = e.getScreenPosition().toFloat();
        // While they all fit there is nothing to scroll, so a drag moves the tab at once
        setViewportIgnoreDragFlag (fits());
        startTimer (hold);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! drag.isPressed()) return;
        lastScreen = e.getScreenPosition().toFloat();
        if (! drag.isCarrying())
        {
            const auto moved = e.getDistanceFromDragStart();
            if (fits() && std::abs (e.getDistanceFromDragStartX()) > 6) drag.pickUp();
            else if (! fits() && moved > 8) { drag.release(); stopTimer(); return; } // a scroll
            else return;
            stopTimer();
            startTimer (30); // to scroll along when held near an end
        }
        drag.moveTo ((float) e.x);
        repaint();
    }

    void mouseUp (const juce::MouseEvent& e) override // not at once, as it may be the start of a scroll
    {
        stopTimer();
        const auto wasCarrying = drag.isCarrying(), still = heldStill && e.getDistanceFromDragStart() < 8;
        const auto from = drag.startPlace(), to = drag.place();
        auto* part = pressed;
        drag.release();
        heldStill = false;
        pressed = nullptr;
        setViewportIgnoreDragFlag (false);
        repaint();
        if (part == nullptr || ! isStillThere (part)) return;

        if (wasCarrying && to != from) { if (tabs.onMove) tabs.onMove (*part, to); return; }
        if (still && e.source.isTouch()) return showMenu (*part); // a long press
        if (wasCarrying ? e.getDistanceFromDragStart() > 6 : e.mouseWasDraggedSinceMouseDown()) return;
        if (tabs.onSelect) tabs.onSelect (*part);
    }

    void paint (juce::Graphics& g) override
    {
        const auto& parts = tabs.song.current().keysplit.parts();
        for (int i = 0; i < (int) parts.size(); ++i)
            if (! drag.carries (i)) paintTab (g, i, tab (drag.slotOf (i)), false);
        for (int i = 0; i < (int) parts.size(); ++i) // on top, under the pointer
            if (drag.carries (i)) paintTab (g, i, tab (0).withX (juce::roundToInt (drag.carriedX (i))), true);
    }

    int width = 190;

private:
    PartTabs& tabs;
    TabDrag drag;
    Part* pressed = nullptr;
    bool heldStill = false;
    juce::Point<float> lastScreen;

    bool isStillThere (const Part* p) const
    {
        const auto& parts = tabs.song.current().keysplit.parts();
        return std::find (parts.begin(), parts.end(), p) != parts.end();
    }

    void timerCallback() override
    {
        if (! drag.isPressed()) return stopTimer();
        if (! drag.isCarrying())
        {
            // Held still long enough: picked up, and the row no longer scrolls under it
            heldStill = true;
            drag.pickUp();
            setViewportIgnoreDragFlag (true);
            startTimer (30);
            return repaint();
        }
        const auto inView = tabs.view.getLocalPoint (nullptr, lastScreen).roundToInt();
        if (tabs.view.autoScroll (inView.x, tabs.view.getHeight() / 2, 40, 12))
        {
            drag.moveTo (getLocalPoint (nullptr, lastScreen).x);
            repaint();
        }
    }

    void showMenu (Part& part)
    {
        if (tabs.onSelect && &part != tabs.selected) tabs.onSelect (part);
        const auto& parts = tabs.song.current().keysplit.parts();
        juce::PopupMenu m;
        m.addSectionHeader (part.soundName.isEmpty() ? juce::String ("Sound") : part.soundName);
        m.addItem (1, "Delete", parts.size() > 1);
        juce::Component::SafePointer<PartTabs> self (&tabs);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (localAreaToGlobal (tab ((int) (std::find (parts.begin(), parts.end(), &part) - parts.begin())))),
                         [self, p = &part] (int r)
        {
            if (self == nullptr || r != 1 || self->onRemove == nullptr) return;
            const auto& now = self->song.current().keysplit.parts();
            if (now.size() > 1 && std::find (now.begin(), now.end(), p) != now.end()) self->onRemove (*p);
        });
    }

    void paintTab (juce::Graphics& g, int i, juce::Rectangle<int> r, bool lifted)
    {
        if (! lifted && ! g.getClipBounds().intersects (r)) return;
        const auto& parts = tabs.song.current().keysplit.parts();
        const auto chosen = parts[(size_t) i] == tabs.selected;
        g.setColour (chosen || lifted ? theme::raised : theme::panel);
        g.fillRoundedRectangle (r.toFloat(), theme::corner);
        if (lifted)
        {
            g.setColour (theme::text.withAlpha (0.7f));
            g.drawRoundedRectangle (r.toFloat().reduced (0.5f), theme::corner, 1.5f);
        }
        g.setColour (theme::part (Keysplit::colourOf (parts, *parts[(size_t) i])).withAlpha (chosen || lifted ? 1.0f : 0.6f));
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
        const auto canSplit = selected != nullptr && ! selected->isDeaf() && selected->lowKey() < selected->highKey();
        juce::PopupMenu m;
        m.addItem (1, "Layer on the same keys");
        m.addItem (2, "Split, new sound on the left", canSplit);
        m.addItem (3, "Split, new sound on the right", canSplit);
        m.addItem (linkItem, "Add another range for this sound, on the right", canSplit);
        if (selected != nullptr && selected->isLinked()) m.addItem (unlinkItem, "Make this range a sound of its own");
        // Copies of the selected sound, to be swapped for others one by one
        const auto keys = selected == nullptr ? 0 : selected->isDeaf() ? 1 : selected->highKey() - selected->lowKey() + 1;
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

bool PartTabs::isCarrying() const { return row->isCarrying(); }
juce::Component& PartTabs::tabRow() { return *row; }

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
