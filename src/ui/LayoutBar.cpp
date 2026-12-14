#include "LayoutBar.h"

namespace ek
{

LayoutBar::LayoutBar (Song& s) : song (s)
{
    songButton.setTitle ("Song");
    options.setTitle ("Layout options");
    songButton.onClick = [this] { if (onSongMenu) onSongMenu (songButton); };
    add.onClick = [this]
    {
        juce::PopupMenu m;
        m.addItem (1, "Copy of " + song.current().name, song.room() >= (int) song.current().keysplit.parts().size());
        m.addItem (2, "Start from one sound");
        juce::Component::SafePointer<LayoutBar> self (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (add), [self] (int r)
        {
            if (self != nullptr && r > 0) self->act (r == 1 ? Action::addCopy : Action::addNew);
        });
    };
    options.onClick = [this]
    {
        const auto i = song.indexOf (song.current()), n = (int) song.layouts().size();
        juce::PopupMenu m;
        m.addSectionHeader (song.current().name);
        m.addItem (1, "Rename...");
        m.addItem (2, "Move left", i > 0);
        m.addItem (3, "Move right", i < n - 1);
        m.addSeparator();
        m.addItem (4, "Delete...", n > 1);
        juce::Component::SafePointer<LayoutBar> self (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (options), [self] (int r)
        {
            constexpr Action actions[] { Action::rename, Action::moveLeft, Action::moveRight, Action::remove };
            if (self != nullptr && r > 0) self->act (actions[r - 1]);
        });
    };
    mixer.onClick = [this] { if (onMixer) onMixer(); };
    for (auto* b : { &songButton, &add, &options, &mixer }) { b->setWantsKeyboardFocus (false); addAndMakeVisible (b); }
}

void LayoutBar::update()
{
    songButton.setButtonText (song.name.isEmpty() ? "Untitled song" : song.name);
    add.setEnabled ((int) song.layouts().size() < Song::maxLayouts && song.room() > 0);
    resized();
    repaint();
}

void LayoutBar::setEdited (bool e)
{
    if (edited != e) { edited = e; repaint(); }
}

juce::Rectangle<int> LayoutBar::tab (int i) const
{
    const auto n = (int) song.layouts().size();
    const auto w = juce::jmin (150, (getWidth() - 250 - 82 - 76 - 134) / n);
    return juce::Rectangle<int> (250 + i * w, 0, w, getHeight()).withTrimmedRight (4);
}

int LayoutBar::tabAt (juce::Point<int> p) const
{
    for (int i = 0; i < (int) song.layouts().size(); ++i)
        if (tab (i).contains (p)) return i;
    return -1;
}

void LayoutBar::resized()
{
    songButton.setBounds (0, 0, 240, getHeight());
    add.setBounds (tab ((int) song.layouts().size() - 1).getRight() + 4, 0, 78, getHeight());
    mixer.setBounds (getWidth() - 128, 0, 128, getHeight());
    options.setBounds (mixer.getX() - 76, 0, 70, getHeight());
}

void LayoutBar::mouseDown (const juce::MouseEvent& e)
{
    if (const auto i = tabAt (e.getPosition()); i >= 0 && onSelect) onSelect (*song.layouts()[(size_t) i]);
}

void LayoutBar::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (tabAt (e.getPosition()) >= 0) act (Action::rename);
}

void LayoutBar::paint (juce::Graphics& g)
{
    const auto& layouts = song.layouts();
    for (int i = 0; i < (int) layouts.size(); ++i)
    {
        const auto r = tab (i);
        const auto playing = layouts[(size_t) i] == &song.current();
        g.setColour (playing ? theme::text : theme::panel);
        g.fillRoundedRectangle (r.toFloat(), theme::corner);

        auto inner = r.reduced (9, 0);
        const auto number = juce::String (i + 1);
        g.setColour (playing ? theme::background.withAlpha (0.65f) : theme::dim);
        g.setFont (theme::label (15.0f, true));
        if (r.getWidth() < 60) // no room for a name
        {
            g.drawText (number, r, juce::Justification::centred);
            continue;
        }
        g.drawText (number, inner.removeFromLeft (number.length() > 1 ? 18 : 12), juce::Justification::centredLeft);
        g.setColour (playing ? theme::background : theme::text);
        g.setFont (theme::body (15.5f, true));
        g.drawText (layouts[(size_t) i]->name, inner, juce::Justification::centredLeft);
    }
}

void LayoutBar::paintOverChildren (juce::Graphics& g)
{
    const auto r = songButton.getBounds().toFloat();
    juce::Path p;
    const auto x = r.getRight() - 16.0f, y = r.getCentreY();
    p.startNewSubPath (x - 4, y - 2); p.lineTo (x, y + 2); p.lineTo (x + 4, y - 2);
    g.setColour (theme::dim);
    g.strokePath (p, juce::PathStrokeType (1.6f));
    if (edited) // has changes that are not in the song's file
    {
        g.setColour (theme::amber);
        g.fillEllipse (r.getX() + 12.0f, y - 3.5f, 7.0f, 7.0f);
    }
}

} // namespace ek
