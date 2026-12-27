#include "SongsView.h"

namespace ek
{

SongsView::SongsView (SongLibrary& s, SetLists& l) : songs (s), lists (l)
{
    box.setRowHeight (34);
    box.setColour (juce::ListBox::backgroundColourId, theme::background);
    box.setMultipleSelectionEnabled (true);
    box.setTitle ("Songs");
    addAndMakeVisible (search);
    addAndMakeVisible (box);
    search.onTextChange = [this] { searched(); };
    search.onReturnKey = [this] { openChosen(); };
    search.onDown = [this]
    {
        if (names.isEmpty()) return;
        if (box.getNumSelectedRows() == 0) box.selectRow (0);
        box.grabKeyboardFocus();
    };
    for (auto* b : { &open, &rename_, &remove, &exportSongs }) addAndMakeVisible (b);
    open.onClick = [this] { if (const auto c = chosen(); c.size() == 1 && onOpen) onOpen (c[0]); };
    rename_.onClick = [this] { askName(); };
    remove.onClick = [this] { removeChosen(); };
    exportSongs.onClick = [this] { if (const auto c = chosen(); ! c.isEmpty() && onExport) onExport (c); };
    exportSongs.setTooltip ("One file with the songs, their recordings and backing tracks, for another computer or for safe keeping");
    news.setFont (theme::body (14.5f));
    news.setColour (juce::Label::textColourId, theme::dim);
    news.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (news);
    setSize (620, 520);
    reload();
}

void SongsView::reload (const juce::StringArray& toChoose)
{
    all = songs.names();
    regardless = toChoose;
    filter();
    inSets.clear();
    for (const auto& n : lists.names())
        if (const auto s = lists.read (n))
        {
            juce::StringArray once;
            for (const auto& song : s->songs) once.addIfNotAlreadyThere (song);
            for (const auto& song : once) ++inSets[song];
        }
    box.updateContent();
    box.repaint();
    select (toChoose);
    showAdvice();
}

void SongsView::filter()
{
    const auto words = search.words();
    names.clear();
    for (const auto& n : all) if (SearchBox::finds (n, words) || regardless.contains (n)) names.add (n);
}

void SongsView::showAdvice()
{
    news.setText (all.isEmpty()     ? "No songs are saved yet. Save one from the song menu."
                  : names.isEmpty() ? "No song has \"" + search.getText().trim() + "\" in its name."
                                    : juce::String ("Choose several with Ctrl or Shift to delete or export them together. Deleted songs go to the Trash."),
                  juce::dontSendNotification);
}

void SongsView::searched()
{
    // What can't be seen isn't chosen either, or it would be deleted or exported along with the rest
    const auto before = chosen();
    regardless.clear();
    filter();
    box.deselectAllRows();
    box.updateContent();
    box.repaint();
    showAdvice();
    select (before);
}

void SongsView::openChosen()
{
    const auto c = chosen();
    const auto& which = c.isEmpty() ? names : c;
    if (which.size() == 1 && onOpen) onOpen (juce::String (which[0]));
}

void SongsView::select (const juce::StringArray& which)
{
    box.deselectAllRows();
    for (const auto& n : which)
        if (const auto i = names.indexOf (n); i >= 0) box.selectRow (i, false, false);
    updateButtons();
}

juce::StringArray SongsView::chosen() const
{
    juce::StringArray result;
    for (int i = 0; i < box.getNumSelectedRows(); ++i)
        if (const auto row = box.getSelectedRow (i); juce::isPositiveAndBelow (row, names.size())) result.add (names[row]);
    return result;
}

void SongsView::updateButtons()
{
    const auto c = chosen();
    const auto locked = std::any_of (c.begin(), c.end(), [this] (const juce::String& n) { return isInPlayingSet && isInPlayingSet (n); });
    open.setEnabled (c.size() == 1);
    rename_.setEnabled (c.size() == 1 && ! locked);
    remove.setEnabled (! c.isEmpty() && ! locked);
    exportSongs.setEnabled (! c.isEmpty());
    if (locked) news.setText ("The set that is playing has this song. Leave the set to rename or delete it.", juce::dontSendNotification);
}

void SongsView::askName()
{
    const auto c = chosen();
    if (c.size() != 1) return;
    dialog = std::make_unique<juce::AlertWindow> ("Rename the song", juce::String(), juce::MessageBoxIconType::NoIcon, this);
    dialog->addTextEditor ("name", c[0]);
    dialog->addButton ("Rename", 1, juce::KeyPress (juce::KeyPress::returnKey));
    dialog->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<SongsView> self (this);
    dialog->enterModalState (true, juce::ModalCallbackFunction::create ([self] (int result)
    {
        if (self == nullptr || self->dialog == nullptr) return;
        const auto to = self->dialog->getTextEditorContents ("name").trim();
        self->dialog = nullptr;
        if (result != 0) self->rename (to);
    }));
}

void SongsView::rename (const juce::String& to)
{
    const auto c = chosen();
    if (c.size() != 1 || to.isEmpty() || to == c[0]) return;
    const auto from = c[0];
    if (isInPlayingSet && isInPlayingSet (from)) return;
    if (const auto r = songs.rename (from, to); r.failed())
        return news.setText (r.getErrorMessage(), juce::dontSendNotification);
    const auto changed = lists.renameSong (from, to);
    reload ({ to });
    if (! changed.isEmpty())
        news.setText ("Renamed in " + juce::String (changed.size() == 1 ? "the set list " : "the set lists ") + changed.joinIntoString (", ") + " too.", juce::dontSendNotification);
    if (onRenamed) onRenamed (from, to);
}

void SongsView::removeChosen()
{
    const auto c = chosen();
    if (c.isEmpty() || ! remove.isEnabled()) return;
    juce::StringArray usedIn;
    for (const auto& n : c) for (const auto& l : lists.containing (n)) usedIn.addIfNotAlreadyThere (l);
    auto text = juce::String (c.size() == 1 ? "It goes" : "They go") + " to the Trash, from where " + (c.size() == 1 ? "it" : "they") + " can be got back.";
    if (! usedIn.isEmpty())
        text << "\n\n" << (usedIn.size() == 1 ? "The set list " : "The set lists ") << usedIn.joinIntoString (", ")
             << " will pass over " << (c.size() == 1 ? "it." : "them.");
    if (openSong && c.contains (openSong()))
        text << "\n\nThe song that is open stays open until another is, and can be saved again.";
    juce::Component::SafePointer<SongsView> self (this);
    juce::AlertWindow::showAsync (juce::MessageBoxOptions().withTitle (c.size() == 1 ? "Delete \"" + c[0] + "\"?" : "Delete " + juce::String (c.size()) + " songs?")
                                      .withMessage (text).withButton ("Delete", 1).withButton ("Cancel", 0).withAssociatedComponent (this),
                                  [self, c] (int choice) { if (self != nullptr && choice == 1) self->removeNow (c); });
}

void SongsView::removeNow (const juce::StringArray& which)
{
    juce::StringArray gone, stuck;
    for (const auto& n : which)
    {
        if (isInPlayingSet && isInPlayingSet (n)) { stuck.add (n); continue; }
        (songs.remove (n) ? gone : stuck).add (n);
    }
    const auto row = box.getSelectedRow();
    reload();
    if (! names.isEmpty()) box.selectRow (juce::jlimit (0, names.size() - 1, row));
    if (! stuck.isEmpty()) news.setText ("Couldn't delete " + stuck.joinIntoString (", ") + ".", juce::dontSendNotification);
    if (! gone.isEmpty() && onDeleted) onDeleted (gone);
}

void SongsView::Rows::paintListBoxItem (int i, juce::Graphics& g, int w, int h, bool selected)
{
    if (selected) { g.setColour (theme::raised); g.fillRect (0, 0, w, h); }
    const auto name = view.names[i];
    const auto isOpen = view.openSong && view.openSong() == name;
    g.setColour (isOpen ? theme::amber : theme::text);
    g.setFont (theme::body (15.5f, isOpen));
    g.drawText (name, 10, 0, w - 160, h, juce::Justification::centredLeft);
    juce::String note;
    if (const auto it = view.inSets.find (name); it != view.inSets.end())
        note = it->second == 1 ? "in 1 set list" : "in " + juce::String (it->second) + " set lists";
    if (isOpen) note = note.isEmpty() ? "open" : "open, " + note;
    g.setColour (isOpen ? theme::amber : theme::dim);
    g.setFont (theme::body (13.5f));
    g.drawText (note, 10, 0, w - 20, h, juce::Justification::centredRight);
}

void SongsView::paint (juce::Graphics& g)
{
    g.fillAll (theme::panel);
    g.setColour (theme::text);
    g.setFont (theme::body (17.0f, true));
    g.drawText ("Songs", box.getX(), 10, box.getWidth(), 30, juce::Justification::centredLeft);
}

void SongsView::resized()
{
    auto r = getLocalBounds().reduced (16, 10);
    search.setBounds (r.removeFromTop (34).removeFromRight (300).withTrimmedBottom (2));
    r.removeFromTop (6);
    news.setBounds (r.removeFromBottom (54).withTrimmedTop (10));
    auto buttons = r.removeFromRight (130);
    r.removeFromRight (10);
    box.setBounds (r);
    for (auto* b : { &open, &rename_, &remove }) { b->setBounds (buttons.removeFromTop (34)); buttons.removeFromTop (8); }
    exportSongs.setBounds (buttons.removeFromBottom (34));
}

} // namespace ek
