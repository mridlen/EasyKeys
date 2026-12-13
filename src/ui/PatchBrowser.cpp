#include "PatchBrowser.h"

namespace ek
{

class PatchBrowser::RowView final : public juce::Component
{
public:
    explicit RowView (PatchBrowser& b) : owner (b) { setRepaintsOnMouseActivity (true); }
    int index = -1;

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.mouseWasClicked()) owner.rowClicked (index); // dragging scrolls instead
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
            g.setFont (theme::body (15.5f, true));
            g.drawText (row.category, r, juce::Justification::centredLeft);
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
    PatchBrowser& owner;
};

PatchBrowser::PatchBrowser (PatchLibrary& l) : library (l)
{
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
    refresh();
}

void PatchBrowser::refresh() { rebuild(); }

void PatchBrowser::rebuild()
{
    rows.clear();
    const auto& all = library.entries();
    const auto words = juce::StringArray::fromTokens (search.getText().trim(), true);

    if (! words.isEmpty())
    {
        for (size_t i = 0; i < all.size(); ++i)
        {
            const auto text = all[i].name + " " + all[i].category;
            if (std::all_of (words.begin(), words.end(), [&] (auto& w) { return text.containsIgnoreCase (w); }))
                rows.push_back ({ (int) i, all[i].category, 0 });
        }
    }
    else
    {
        for (size_t i = 0; i < all.size();)
        {
            const auto category = all[i].category;
            auto end = i;
            while (end < all.size() && all[end].category == category) ++end;
            rows.push_back ({ -1, category, (int) (end - i) });
            if (category == openCategory)
                for (auto k = i; k < end; ++k) rows.push_back ({ (int) k, {}, 0 });
            i = end;
        }
    }
    list.updateContent();
    list.repaint();
    repaint();
}

void PatchBrowser::setCurrent (int entry)
{
    current = entry;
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
        g.drawFittedText ("No sound has that name.\nPress Esc to see them all.", getLocalBounds().withTrimmedTop (60).removeFromTop (60),
                          juce::Justification::centred, 2);
    }
}

void PatchBrowser::resized()
{
    auto r = getLocalBounds().reduced (8);
    search.setBounds (r.removeFromTop (34));
    r.removeFromTop (6);
    list.setBounds (r);
    scrollToCurrent();
}

} // namespace ek
