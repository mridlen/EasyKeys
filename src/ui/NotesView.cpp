#include "NotesView.h"

namespace ek
{

// Every letter as wide as the others, so that chords written above the words stay above them
static juce::Font notesFont (float size)
{
    return juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), size * 0.8f, juce::Font::plain));
}

NotesView::NotesView (Song& s) : song (s)
{
    view.setViewedComponent (&page, false);
    view.setScrollBarsShown (true, false);
    view.setScrollOnDragMode (juce::Viewport::ScrollOnDragMode::all); // a finger moves the page, as on a phone
    addAndMakeVisible (view);

    editor.setMultiLine (true, true);
    editor.setReturnKeyStartsNewLine (true);
    editor.setTabKeyUsedAsCharacter (false);
    editor.setFont (notesFont (size));
    editor.setTextToShowWhenEmpty ("Lyrics, chords, cues: anything to read while playing", theme::dim);
    editor.onTextChange = [this] { song.notes = editor.getText(); };
    editor.onEscapeKey = [this] { setEditing (false); };
    addChildComponent (editor);

    edit.onClick = [this] { setEditing (! isEditing()); };
    smaller.onClick = [this] { setTextSize (size - 4.0f); };
    larger.onClick = [this] { setTextSize (size + 4.0f); };
    smaller.setTooltip ("Smaller text");
    larger.setTooltip ("Larger text");
    for (auto* b : { &edit, &smaller, &larger })
    {
        b->setWantsKeyboardFocus (false);
        addAndMakeVisible (b);
    }
    setTextSize (size);
}

NotesView::~NotesView() { view.setViewedComponent (nullptr, false); }

void NotesView::update()
{
    if (isEditing() && song.notes == editor.getText()) return;
    if (isEditing()) setEditing (false); // another song: the notes being typed were already kept in the one before
    if (page.text == song.notes) return;
    page.text = song.notes;
    view.setViewPosition (0, 0);
    resized();
    repaint();
}

void NotesView::setEditing (bool on)
{
    if (on == isEditing()) return;
    if (on)
    {
        shownFor = song.notes;
        editor.setText (song.notes, false);
        editor.setVisible (true);
        view.setVisible (false);
        editor.grabKeyboardFocus();
    }
    else
    {
        song.notes = editor.getText();
        editor.setVisible (false);
        view.setVisible (true);
        page.text = song.notes;
        if (song.notes != shownFor && onEdited) onEdited();
    }
    edit.setButtonText (on ? "Done" : "Edit");
    resized();
    repaint();
}

void NotesView::setTextSize (float s)
{
    size = juce::jlimit (16.0f, 72.0f, s);
    page.size = size;
    editor.applyFontToAllText (notesFont (size));
    smaller.setEnabled (size > 16.0f);
    larger.setEnabled (size < 72.0f);
    resized();
    if (onSizeChanged) onSizeChanged();
}

void NotesView::paint (juce::Graphics& g)
{
    g.setColour (theme::panel);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 8.0f);
    if (page.text.isEmpty() && ! isEditing())
    {
        g.setColour (theme::dim);
        g.setFont (theme::label (18.0f));
        g.drawFittedText ("No notes for this song yet. Press Edit to write lyrics, chords or cues: they are saved with the song,\n"
                          "and show here as you step through a set.",
                          getLocalBounds().reduced (24), juce::Justification::centred, 3);
    }
}

void NotesView::resized()
{
    auto r = getLocalBounds().reduced (10);
    auto buttons = r.removeFromRight (64);
    edit.setBounds (buttons.removeFromTop (40));
    buttons.removeFromTop (8);
    larger.setBounds (buttons.removeFromTop (40));
    buttons.removeFromTop (4);
    smaller.setBounds (buttons.removeFromTop (40));
    r.removeFromRight (10);
    editor.setBounds (r);
    view.setBounds (r);
    const auto width = r.getWidth() - view.getScrollBarThickness();
    page.setSize (width, juce::jmax (r.getHeight(), page.heightFor (width)));
}

juce::TextLayout NotesView::Page::layoutFor (int width) const
{
    juce::AttributedString a;
    a.append (text, notesFont (size), theme::text);
    a.setWordWrap (juce::AttributedString::byWord);
    juce::TextLayout l;
    l.createLayout (a, (float) juce::jmax (1, width - 16));
    return l;
}

int NotesView::Page::heightFor (int width) const
{
    return text.isEmpty() ? 0 : (int) std::ceil (layoutFor (width).getHeight()) + 16;
}

void NotesView::Page::paint (juce::Graphics& g)
{
    if (text.isNotEmpty()) layoutFor (getWidth()).draw (g, getLocalBounds().reduced (8).toFloat());
}

} // namespace ek
