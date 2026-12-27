#include "SongPicker.h"

namespace ek
{

SongPicker::SongPicker (juce::StringArray a, std::function<bool (const juce::String&)> in, std::function<void (const juce::StringArray&)> add_)
    : all (std::move (a)), isIn (std::move (in)), onAdd (std::move (add_))
{
    search.onTextChange = [this] { filter(); };
    search.onReturnKey = [this] { addChosen(); };
    search.onDown = [this]
    {
        if (names.isEmpty()) return;
        if (box.getSelectedRow() < 0) box.selectRow (0);
        box.grabKeyboardFocus();
    };
    box.setRowHeight (32);
    box.setColour (juce::ListBox::backgroundColourId, theme::background);
    box.setTitle ("Songs to add");
    whole.onClick = [this] { addAll(); };
    whole.setWantsKeyboardFocus (false);
    for (auto* c : std::initializer_list<juce::Component*> { &search, &box, &whole }) addAndMakeVisible (c);
    setSize (320, 380);
    filter();
}

void SongPicker::filter()
{
    const auto words = search.words();
    names.clear();
    for (const auto& n : all) if (SearchBox::finds (n, words)) names.add (n);
    box.deselectAllRows();
    box.updateContent();
    box.repaint();
    whole.setVisible (words.isEmpty() && all.size() > 1);
    resized();
    repaint();
}

void SongPicker::add (const juce::StringArray& which)
{
    if (which.isEmpty()) return;
    if (onAdd) onAdd (which);
    box.repaint(); // ticked now
}

void SongPicker::addChosen()
{
    const auto row = box.getSelectedRow();
    if (juce::isPositiveAndBelow (row, names.size())) add ({ names[row] });
    else if (names.size() == 1)                       add (names);
}

void SongPicker::addAll() { add (all); }

void SongPicker::Rows::paintListBoxItem (int i, juce::Graphics& g, int w, int h, bool selected)
{
    if (! juce::isPositiveAndBelow (i, picker.names.size())) return;
    if (selected) { g.setColour (theme::raised); g.fillRect (0, 0, w, h); }
    const auto name = picker.names[i];
    if (picker.isIn && picker.isIn (name))
    {
        g.setColour (theme::amber);
        const auto tick = juce::Rectangle<float> (12.0f, 10.0f).withCentre ({ 17.0f, (float) h * 0.5f });
        juce::Path p;
        p.startNewSubPath (tick.getX(), tick.getCentreY());
        p.lineTo (tick.getX() + 4.0f, tick.getBottom());
        p.lineTo (tick.getRight(), tick.getY());
        g.strokePath (p, juce::PathStrokeType (2.0f));
    }
    g.setColour (theme::text);
    g.setFont (theme::body (15.5f));
    g.drawText (name, 34, 0, w - 42, h, juce::Justification::centredLeft);
}

void SongPicker::paint (juce::Graphics& g)
{
    if (! names.isEmpty()) return;
    g.setColour (theme::dim);
    g.setFont (theme::body (15.0f));
    g.drawFittedText (all.isEmpty() ? "Save a song first, from the song menu" : "No song has that in its name", getLocalBounds().reduced (20).withTrimmedTop (40), juce::Justification::centredTop, 2);
}

void SongPicker::resized()
{
    auto r = getLocalBounds().reduced (6);
    search.setBounds (r.removeFromTop (34));
    r.removeFromTop (6);
    if (whole.isVisible()) { whole.setBounds (r.removeFromBottom (34)); r.removeFromBottom (6); }
    box.setBounds (r);
    box.setVisible (! names.isEmpty());
}

} // namespace ek
