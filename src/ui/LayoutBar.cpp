#include "LayoutBar.h"

namespace ek
{

LayoutBar::LayoutBar (Song& s, Param& b, Param& n, Param& p) : song (s), back (b, "Back"), next (n, "Next"), play (p, "Play sequencer")
{
    tempo.setTitle ("Tempo and click");
    tempo.setTooltip ("The song's tempo, to type or to tap, and the click");
    tempo.onClick = [this] { if (onTempo) onTempo (tempo); };
    play.setTooltip ("Starts and stops the sequencers of every sound, and what follows the MIDI clock");
    play.setColour (juce::TextButton::buttonOnColourId, theme::amber.withAlpha (0.45f));
    play.onClick = [this] { if (onPlay) onPlay(); };
    songButton.setTitle ("Song");
    back.setTooltip ("The layout before, or the song before in a set");
    next.setTooltip ("The next layout, and after the last one the next song in a set");
    back.onClick = [this] { if (onStep) onStep (-1); };
    next.onClick = [this] { if (onStep) onStep (1); };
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
    menu.show ({}, theme::background); // on a light tab
    menu.onClick = [this] { showLayoutMenu (localAreaToGlobal (tab (song.indexOf (song.current())))); };
    addAndMakeVisible (menu);
    mixer.onClick = [this] { if (onMixer) onMixer(); };
    notes.onClick = [this] { if (onNotes) onNotes(); };
    notes.setTooltip ("The song's notes: lyrics, chords, cues");
    notes.setClickingTogglesState (false);
    notes.setColour (juce::TextButton::buttonOnColourId, theme::amber.withAlpha (0.35f));
    addAndMakeVisible (notes);
    notes.setWantsKeyboardFocus (false);
    for (juce::Button* b : { (juce::Button*) &songButton, (juce::Button*) &back, (juce::Button*) &next, (juce::Button*) &add, (juce::Button*) &tempo, (juce::Button*) &play, (juce::Button*) &mixer })
    {
        b->setWantsKeyboardFocus (false);
        addAndMakeVisible (b);
    }
}

void LayoutBar::update()
{
    const auto name = song.name.isEmpty() ? juce::String ("Untitled song") : song.name;
    songButton.setButtonText (setCount > 0 ? juce::String (setAt + 1) + "/" + juce::String (setCount) + "  " + name : name);
    add.setEnabled ((int) song.layouts().size() < Song::maxLayouts && song.room() > 0);
    tempo.setButtonText (song.tempo.text());
    resized();
    repaint();
}

void LayoutBar::showBeat (double beat)
{
    if (const auto text = song.tempo.text(); text != tempo.getButtonText()) tempo.setButtonText (text);
    const auto whole = (int) std::floor (beat);
    const auto on = beat - whole < 0.12 && song.click.isOn();
    if (on != lit || whole != lastBeat) { lit = on; lastBeat = whole; repaint (tempo.getBounds().expanded (2)); }
}

void LayoutBar::showPlaying (bool on)
{
    if (play.getToggleState() == on) return;
    play.setToggleState (on, juce::dontSendNotification);
    play.setButtonText (on ? "Stop sequencer" : "Play sequencer");
}

void LayoutBar::setEdited (bool e)
{
    if (edited != e) { edited = e; repaint(); }
}

int LayoutBar::tabWidth() const
{
    const auto n = (int) song.layouts().size();
    const auto room = getWidth() - firstTab - 82 - tempoWidth - 76 - 134;
    const auto w = juce::jmin (150, room / n);
    return w >= leastPlayed || n < 2 ? w : (room - leastPlayed) / (n - 1); // the one that is played is wider then
}

juce::Rectangle<int> LayoutBar::tab (int i) const
{
    const auto w = tabWidth();
    const auto played = song.indexOf (song.current());
    const auto extra = drag.isCarrying() ? 0 : juce::jmax (0, leastPlayed - w); // all alike while one is moved
    return juce::Rectangle<int> (firstTab + i * w + (i > played ? extra : 0), 0, w + (i == played ? extra : 0), getHeight()).withTrimmedRight (4);
}

int LayoutBar::tabAt (juce::Point<int> p) const
{
    for (int i = 0; i < (int) song.layouts().size(); ++i)
        if (tab (i).contains (p)) return i;
    return -1;
}

void LayoutBar::resized()
{
    songButton.setBounds (0, 0, songWidth, getHeight());
    back.setBounds (songButton.getRight() + 6, 0, 54, getHeight());
    next.setBounds (back.getRight() + 4, 0, 54, getHeight());
    add.setBounds (tab ((int) song.layouts().size() - 1).getRight() + 4, 0, 78, getHeight());
    mixer.setBounds (getWidth() - 128, 0, 128, getHeight());
    notes.setBounds (mixer.getX() - 76, 0, 70, getHeight());
    tempo.setBounds (notes.getX() - 6 - 84, 0, 84, getHeight());
    play.setBounds (tempo.getX() - 4 - playWidth, 0, playWidth, getHeight());
    placeMenu();
}

void LayoutBar::placeMenu()
{
    menu.setVisible (! drag.isCarrying());
    menu.setBounds (tab (song.indexOf (song.current())).removeFromRight (28));
}

void LayoutBar::showLayoutMenu (juce::Rectangle<int> where)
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
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (where), [self] (int r)
    {
        constexpr Action actions[] { Action::rename, Action::moveLeft, Action::moveRight, Action::remove };
        if (self != nullptr && r > 0) self->act (actions[r - 1]);
    });
}

void LayoutBar::mouseDown (const juce::MouseEvent& e)
{
    drag.release();
    const auto i = tabAt (e.getPosition());
    if (i < 0) return;
    if (onSelect && song.layouts()[(size_t) i] != &song.current()) onSelect (*song.layouts()[(size_t) i]);
    // Right-click: what the arrow on the tab offers, for the layout clicked on (which is now the one played)
    if (e.mods.isPopupMenu())
    {
        if (i < (int) song.layouts().size() && song.layouts()[(size_t) i] == &song.current()) showLayoutMenu (localAreaToGlobal (tab (i)));
        return;
    }
    if (i < (int) song.layouts().size()) drag.press ({ i }, (int) song.layouts().size(), (float) e.x, firstTab, tabWidth());
}

void LayoutBar::mouseDrag (const juce::MouseEvent& e)
{
    if (! drag.isPressed()) return;
    if (! drag.isCarrying() && std::abs (e.getDistanceFromDragStartX()) > 6) { drag.pickUp(); placeMenu(); }
    if (! drag.isCarrying()) return;
    drag.moveTo ((float) e.x);
    repaint();
}

void LayoutBar::mouseUp (const juce::MouseEvent&)
{
    const auto moved = drag.isCarrying() && drag.place() != drag.startPlace();
    const auto from = drag.startPlace(), to = drag.place();
    drag.release();
    placeMenu();
    repaint();
    if (moved && from < (int) song.layouts().size() && onMove) onMove (*song.layouts()[(size_t) from], to);
}

void LayoutBar::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (tabAt (e.getPosition()) >= 0) act (Action::rename);
}

void LayoutBar::paint (juce::Graphics& g)
{
    // While one is dragged, the others make room, and each shows the number it would have
    const auto n = (int) song.layouts().size();
    for (int i = 0; i < n; ++i)
        if (! drag.carries (i)) paintTab (g, i, tab (drag.slotOf (i)), drag.slotOf (i) + 1, false);
    for (int i = 0; i < n; ++i)
        if (drag.carries (i)) paintTab (g, i, tab (0).withX (juce::roundToInt (drag.carriedX (i))), drag.slotOf (i) + 1, true);
}

void LayoutBar::paintTab (juce::Graphics& g, int i, juce::Rectangle<int> r, int place, bool lifted)
{
    const auto& layouts = song.layouts();
    const auto playing = layouts[(size_t) i] == &song.current();
    g.setColour (playing ? theme::text : theme::panel);
    g.fillRoundedRectangle (r.toFloat(), theme::corner);
    if (lifted)
    {
        g.setColour (theme::amber);
        g.drawRoundedRectangle (r.toFloat().reduced (0.75f), theme::corner, 1.5f);
    }

    if (playing && ! drag.isCarrying()) r.removeFromRight (26); // for the arrow
    auto inner = r.reduced (9, 0);
    if (playing) inner.setRight (r.getRight());
    const auto number = juce::String (place);
    g.setColour (playing ? theme::background.withAlpha (0.65f) : theme::dim);
    g.setFont (theme::label (15.0f, true));
    if (r.getWidth() < 60) // no room for a name
    {
        g.drawText (number, r, juce::Justification::centred);
        return;
    }
    g.drawText (number, inner.removeFromLeft (number.length() > 1 ? 18 : 12), juce::Justification::centredLeft);
    g.setColour (playing ? theme::background : theme::text);
    g.setFont (theme::body (15.5f, true));
    g.drawText (layouts[(size_t) i]->name, inner, juce::Justification::centredLeft);
}

void LayoutBar::paintOverChildren (juce::Graphics& g)
{
    const auto r = songButton.getBounds().toFloat();
    juce::Path p;
    const auto x = r.getRight() - 16.0f, y = r.getCentreY();
    p.startNewSubPath (x - 4, y - 2); p.lineTo (x, y + 2); p.lineTo (x + 4, y - 2);
    g.setColour (theme::dim);
    g.strokePath (p, juce::PathStrokeType (1.6f));
    if (song.click.isOn()) // a lamp on the tempo, that lights on each beat while the click is on
    {
        const auto first = lastBeat % (song.beatsInBar.choiceIndex() + 2) == 0;
        const auto t = tempo.getBounds().toFloat();
        const auto dot = juce::Rectangle<float> (7.0f, 7.0f).withCentre ({ t.getX() + 10.0f, t.getCentreY() });
        g.setColour (lit ? (first ? theme::amber : theme::text) : theme::line);
        g.fillEllipse (dot);
    }
    if (edited) // has changes that are not in the song's file
    {
        g.setColour (theme::amber);
        g.fillEllipse (r.getX() + 12.0f, y - 3.5f, 7.0f, 7.0f);
    }
}

} // namespace ek
