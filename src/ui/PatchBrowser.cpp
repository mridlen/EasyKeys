#include "PatchBrowser.h"
#include "../library/SamplePacks.h"
#include <utility>

namespace ek
{

class PatchBrowser::RowView final : public juce::Component, public juce::TooltipClient, private juce::Timer
{
public:
    explicit RowView (PatchBrowser& b) : owner (b) { setRepaintsOnMouseActivity (true); }
    int index = -1;

    void mouseDown (const juce::MouseEvent& e) override
    {
        held = false;
        if (e.mods.isPopupMenu()) { held = true; owner.headingMenu (index); return; }
        startTimer (600); // held on a touch screen, as for a right-click
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (e.getDistanceFromDragStart() > 6) stopTimer(); // scrolling
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        stopTimer();
        const auto wasHeld = std::exchange (held, false);
        // Last of all: the list may get shorter from it, and this row with it
        if (! wasHeld && e.mouseWasClicked()) owner.rowClicked (index); // dragging scrolls instead
    }

    /** A heading's whole name, when it doesn't fit beside the count. */
    juce::String getTooltip() override
    {
        if (! juce::isPositiveAndBelow (index, (int) owner.rows.size())) return {};
        const auto& row = owner.rows[(size_t) index];
        return row.entry < 0 && nameArea (row).getWidth() < textWidth (theme::body (15.5f, true), row.category) ? row.category : juce::String();
    }

    void paint (juce::Graphics& g) override
    {
        if (! juce::isPositiveAndBelow (index, (int) owner.rows.size())) return;
        const auto& row = owner.rows[(size_t) index];
        auto r = getLocalBounds().reduced (6, 1);

        if (row.entry < 0)
        {
            const auto open = row.category == owner.openCategory;
            g.setColour (isMouseOver() || open ? theme::text : theme::dim);
            juce::Path arrow;
            const auto a = r.removeFromLeft (18).toFloat().getCentre();
            arrow.addTriangle (a.x - 3, a.y - 4, a.x - 3, a.y + 4, a.x + 3, a.y);
            if (open) arrow.applyTransform (juce::AffineTransform::rotation (juce::MathConstants<float>::halfPi, a.x - 1, a.y));
            g.fillPath (arrow);
            // The name stops short of the count, with "..." when it is too long; the tooltip has it all
            g.setFont (theme::body (15.5f, true));
            g.drawText (row.category, nameArea (row), juce::Justification::centredLeft, true);
            g.setColour (theme::dim);
            g.setFont (theme::label (14.0f));
            g.drawText (juce::String (row.count), r.withTrimmedRight (6), juce::Justification::centredRight);
            return;
        }

        const auto chosen = row.entry == owner.current;
        if (chosen || isMouseOver())
        {
            g.setColour (chosen ? theme::amber : theme::raised);
            g.fillRoundedRectangle (r.toFloat(), 4.0f);
        }
        r = r.withTrimmedLeft (18).withTrimmedRight (6);
        if (row.category.isNotEmpty()) // search results say where they come from
        {
            g.setColour (chosen ? theme::background : theme::dim);
            g.setFont (theme::label (13.0f));
            g.drawText (row.category, r.removeFromRight (64), juce::Justification::centredRight);
        }
        g.setColour (chosen ? theme::background : theme::text);
        g.setFont (theme::body (15.0f, chosen));
        g.drawText (owner.library.entries()[(size_t) row.entry].name, r, juce::Justification::centredLeft);
    }

private:
    static int textWidth (const juce::Font& f, const juce::String& t)
    {
        juce::GlyphArrangement glyphs;
        glyphs.addLineOfText (f, t, 0.0f, 0.0f);
        return (int) std::ceil (glyphs.getBoundingBox (0, -1, true).getWidth());
    }

    juce::Rectangle<int> nameArea (const Row& row) const
    {
        const auto countWidth = textWidth (theme::label (14.0f), juce::String (row.count));
        return getLocalBounds().reduced (6, 1).withTrimmedLeft (18).withTrimmedRight (6 + countWidth + 10);
    }

    void timerCallback() override
    {
        stopTimer();
        if (isMouseButtonDown()) { held = true; owner.headingMenu (index); }
    }

    PatchBrowser& owner;
    bool held = false; // the press opened the menu, so letting go doesn't also click
};

PatchBrowser::PatchBrowser (PatchLibrary& l) : library (l)
{
    instruments.setTitle ("Instrument");
    instruments.setWantsKeyboardFocus (false);
    instruments.onChange = [this] { chooseInstrument(); };
    addAndMakeVisible (instruments);

    search.setTextToShowWhenEmpty ("Search sounds", theme::dim);
    search.setFont (theme::body (15.5f));
    search.setIndents (9, 7);
    search.setSelectAllWhenFocused (true);
    search.onTextChange = [this] { rebuild(); };
    search.onEscapeKey = [this] { search.clear(); rebuild(); if (onDone) onDone(); };
    search.onReturnKey = [this] { if (onDone) onDone(); };
    addAndMakeVisible (search);

    list.setModel (this);
    list.setRowHeight (29);
    list.setWantsKeyboardFocus (false);
    list.getViewport()->setScrollBarThickness (9);
    list.getViewport()->setScrollOnDragMode (juce::Viewport::ScrollOnDragMode::nonHover);
    addAndMakeVisible (list);
    download.setWantsKeyboardFocus (false);
    download.onClick = [this] { if (onDownload) onDownload(); };
    addChildComponent (download);
    refresh();
}

void PatchBrowser::refresh()
{
    const auto chosen = instruments.getText();
    instruments.clear (juce::dontSendNotification);
    instruments.addItem ("All instruments", 1);
    // A sub-menu for each group, with what adds to the group at its end. Plugins can be thousands:
    // the one being played is shown, the others are found with "Plugins..."
    const auto& names = library.instruments();
    const auto i = names.indexOf (chosen) >= 0 && (! library.isPlugin (chosen) || chosen == shownPlugin) ? names.indexOf (chosen) : -1;
    auto id = downloadId;
    auto anyMissing = false;
    for (const auto& group : PatchLibrary::groups())
    {
        juce::PopupMenu sub;
        for (int k = 0; k < names.size(); ++k)
            if (library.groupOf (names[k]) == group && (! library.isPlugin (names[k]) || names[k] == shownPlugin)) sub.addItem (k + 2, names[k]);
        if (sub.getNumItems() > 0) sub.addSeparator();
        if (group == "Samplers")
        {
            auto packs = SamplePack::all();
            std::sort (packs.begin(), packs.end(), [] (const auto& a, const auto& b) { return a.name.compareNatural (b.name) < 0; });
            for (const auto& p : packs)
                if (! p.isInstalled()) { sub.addItem (++id, p.name + " (download)"); anyMissing = true; }
            sub.addItem (downloadId, "Downloaded instruments...");
        }
        if (group == PatchLibrary::pluginCategory) sub.addItem (pluginsId, "Plugins...");
        instruments.getRootMenu()->addSubMenu (group, sub);
    }
    instruments.getRootMenu()->addSeparator();
    instruments.getRootMenu()->addItem (importId, "Import Presets..."); // for synths of several groups
    download.setVisible (anyMissing);
    resized();
    chosenId = i >= 0 ? i + 2 : 1;
    instruments.setSelectedId (chosenId, juce::dontSendNotification);
    rebuild();
}

bool PatchBrowser::lists (int entry) const
{
    if (library.entries()[(size_t) entry].plugin.isNotEmpty() && library.entries()[(size_t) entry].instrument != instruments.getText()) return false;
    return instruments.getSelectedId() <= 1 || library.entries()[(size_t) entry].instrument == instruments.getText();
}

bool PatchBrowser::finds (int entry) const
{
    if (! lists (entry)) return false;
    const auto& e = library.entries()[(size_t) entry];
    const auto text = e.name + " " + e.category;
    return std::all_of (searched.begin(), searched.end(), [&] (auto& w) { return text.containsIgnoreCase (w); });
}

void PatchBrowser::chooseInstrument()
{
    if (const auto id = instruments.getSelectedId(); id >= pluginsId) // an action, not a choice
    {
        instruments.setSelectedId (chosenId, juce::dontSendNotification);
        if (auto& act = id == pluginsId ? onPlugins : id == importId ? onImport : onDownload) act();
        return;
    }
    chosenId = instruments.getSelectedId();
    search.clear();
    rebuild();
    const auto here = juce::isPositiveAndBelow (current, (int) library.entries().size()) && lists (current);
    if (here) setCurrent (current);
    else if (instruments.getSelectedId() > 1 && onInstrument) onInstrument (instruments.getText());
    if (onDone) onDone();
}

void PatchBrowser::rebuild()
{
    rows.clear();
    const auto& all = library.entries();
    searched = juce::StringArray::fromTokens (search.getText().trim(), true);

    if (! searched.isEmpty())
    {
        for (size_t i = 0; i < all.size(); ++i)
            if (finds ((int) i)) rows.push_back ({ (int) i, all[i].category, 0 });
    }
    else
    {
        for (size_t i = 0; i < all.size();)
        {
            const auto category = all[i].category;
            auto end = i;
            int count = 0;
            for (; end < all.size() && all[end].category == category; ++end) count += lists ((int) end);
            if (count > 0) rows.push_back ({ -1, category, count });
            if (category == openCategory)
                for (auto k = i; k < end; ++k) if (lists ((int) k)) rows.push_back ({ (int) k, {}, 0 });
            i = end;
        }
    }
    list.updateContent();
    list.repaint();
    repaint();
}

void PatchBrowser::setCurrent (int entry)
{
    const auto changed = current != entry;
    current = entry;
    if (changed && juce::isPositiveAndBelow (entry, (int) library.entries().size()) && (! started || ! lists (entry)))
    {
        // Always show what is being played. "All" stays, once it has been chosen.
        const auto& name = library.entries()[(size_t) entry].instrument;
        if (library.isPlugin (name) && shownPlugin != name) { shownPlugin = name; refresh(); }
        if (const auto i = library.instruments().indexOf (name); i >= 0)
        {
            chosenId = i + 2;
            instruments.setSelectedId (chosenId, juce::dontSendNotification);
            started = true;
            rebuild();
        }
    }
    if (juce::isPositiveAndBelow (entry, (int) library.entries().size()) && search.isEmpty())
    {
        openCategory = library.entries()[(size_t) entry].category;
        rebuild();
    }
    scrollToCurrent();
    list.repaint();
}

void PatchBrowser::scrollToCurrent()
{
    for (size_t i = 0; i < rows.size(); ++i)
        if (rows[i].entry >= 0 && rows[i].entry == current)
        {
            // Include the heading when it is next door
            if (i > 0 && rows[i - 1].entry < 0) list.scrollToEnsureRowIsOnscreen ((int) i - 1);
            list.scrollToEnsureRowIsOnscreen ((int) i);
        }
}

void PatchBrowser::rowClicked (int i)
{
    if (! juce::isPositiveAndBelow (i, (int) rows.size())) return;
    const auto row = rows[(size_t) i];
    if (row.entry >= 0)
    {
        if (onChoose) onChoose (row.entry);
    }
    else
    {
        openCategory = openCategory == row.category ? juce::String() : row.category;
        rebuild();
    }
    if (onDone) onDone();
}

void PatchBrowser::headingMenu (int i)
{
    if (! juce::isPositiveAndBelow (i, (int) rows.size()) || rows[(size_t) i].entry >= 0) return;
    const auto category = rows[(size_t) i].category;
    const auto file = library.bankFile (category);
    if (file == juce::File()) return; // only imported banks can go
    const auto inFont = (int) std::count_if (library.entries().begin(), library.entries().end(), [&] (const auto& e) { return e.soundFont >= 0 && e.file == file; });
    const auto stays = inFont > 0 && file.getParentDirectory() != TakesSoundFont::folder();
    juce::PopupMenu m;
    m.addSectionHeader (category);
    if (inFont > 0) m.addItem (1, "Take " + file.getFileName() + " out of the list (" + juce::String (inFont) + " sounds)...");
    else            m.addItem (1, "Delete this bank (" + juce::String (rows[(size_t) i].count) + " sounds)...");
    juce::Component::SafePointer<PatchBrowser> self (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (list.getComponentForRowNumber (i)), [self, category, title = inFont > 0 ? "Take " + file.getFileName() + " out of the list?" : "Delete the bank \"" + category + "\"?",
                                                                                                                                       message = "All of its sounds leave the list, and its file " + juce::String (stays ? "stays where it is" : "goes to the Trash")
                                                                                                                                                 + ". Parts playing one of them keep their sound" + (inFont > 0 && ! stays ? " until they are opened again." : "."),
                                                                                                                                       yes = juce::String (inFont > 0 ? "Take it out" : "Delete")] (int r)
    {
        if (self == nullptr || r != 1) return;
        juce::AlertWindow::showAsync (juce::MessageBoxOptions().withTitle (title)
                                          .withMessage (message)
                                          .withButton (yes, 1).withButton ("Keep it", 0).withAssociatedComponent (self),
                                      [self, category] (int choice)
        {
            if (self == nullptr || choice != 1) return;
            const auto playing = juce::isPositiveAndBelow (self->current, (int) self->library.entries().size())
                                     ? self->library.entries()[(size_t) self->current] : PatchLibrary::Entry {};
            if (! self->library.removeBank (category)) return;
            if (self->openCategory == category) self->openCategory = {};
            // Indexes have moved: find what is being played again, if it is still there
            self->current = playing.name.isEmpty() ? -1 : self->library.indexOf (playing.name, playing.category);
            self->refresh();
            if (self->onBankRemoved) self->onBankRemoved();
        });
    });
}

juce::Component* PatchBrowser::refreshComponentForRow (int i, bool, juce::Component* existing)
{
    if (i >= (int) rows.size()) { delete existing; return nullptr; }
    auto* view = static_cast<RowView*> (existing);
    if (view == nullptr) view = new RowView (*this);
    view->index = i;
    view->repaint();
    return view;
}

juce::String PatchBrowser::getNameForRow (int i)
{
    const auto& r = rows[(size_t) i];
    return r.entry < 0 ? r.category : library.entries()[(size_t) r.entry].name;
}

void PatchBrowser::paint (juce::Graphics& g)
{
    g.setColour (theme::panel);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), theme::corner);
    if (rows.empty())
    {
        g.setColour (theme::dim);
        g.setFont (theme::body (15.0f));
        g.drawFittedText ("No sound here has that name.\nPress Esc to see them all.", getLocalBounds().withTrimmedTop (100).removeFromTop (60),
                          juce::Justification::centred, 2);
    }
}

void PatchBrowser::resized()
{
    auto r = getLocalBounds().reduced (8);
    instruments.setBounds (r.removeFromTop (36));
    r.removeFromTop (6);
    search.setBounds (r.removeFromTop (34));
    r.removeFromTop (6);
    if (download.isVisible())
    {
        download.setBounds (r.removeFromBottom (34));
        r.removeFromBottom (6);
    }
    list.setBounds (r);
    scrollToCurrent();
}

} // namespace ek
