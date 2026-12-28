#include "SetListsView.h"

namespace ek
{

SetListsView::SetListsView (SetLists& s, const SongLibrary& l) : sets (s), songs (l)
{
    for (auto* b : { &setBox, &songBox })
    {
        b->setRowHeight (34);
        b->setColour (juce::ListBox::backgroundColourId, theme::background);
        addAndMakeVisible (b);
    }
    setBox.setTitle ("Set lists");
    songBox.setTitle ("Songs of the set list");
    for (auto* b : { &make, &rename_, &remove, &add, &takeOut, &up, &down, &start, &exportSet }) addAndMakeVisible (b);
    exportSet.onClick = [this] { if (onExport) onExport (set); };
    exportSet.setTooltip ("One file with its songs, their recordings and backing tracks, for another computer or for safe keeping");
    make.onClick = [this] { newSet(); };
    rename_.onClick = [this] { rename(); };
    remove.onClick = [this] { removeSet(); };
    add.onClick = [this] { addSongs(); };
    takeOut.onClick = [this] { removeSong(); };
    up.onClick = [this] { moveSong (-1); };
    down.onClick = [this] { moveSong (1); };
    start.onClick = [this] { play (juce::jmax (0, songBox.getSelectedRow())); };
    news.setFont (theme::body (14.5f));
    news.setColour (juce::Label::textColourId, theme::dim);
    news.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (news);
    setSize (760, 560);
    reload ({});
}

void SetListsView::reload (const juce::String& toChoose)
{
    setNames = sets.names();
    setBox.updateContent();
    const auto i = setNames.indexOf (toChoose);
    if (i >= 0) setBox.selectRow (i);
    else if (setNames.isEmpty()) chosenSet();
    else if (! juce::isPositiveAndBelow (setBox.getSelectedRow(), setNames.size())) setBox.selectRow (0);
    else chosenSet();
    setBox.repaint();
}

void SetListsView::choose (const juce::String& name) { reload (name); }

void SetListsView::showPlaying (const juce::String& name, int position)
{
    playingSet = name;
    playingAt = position;
    setBox.repaint();
    songBox.repaint();
}

void SetListsView::chosenSet()
{
    const auto i = setBox.getSelectedRow();
    const auto read = juce::isPositiveAndBelow (i, setNames.size()) ? sets.read (setNames[i]) : std::nullopt;
    set = read ? *read : SetList {};
    songBox.deselectAllRows();
    songBox.updateContent();
    songBox.repaint();
    updateButtons();
    if (! read && juce::isPositiveAndBelow (i, setNames.size()))
        news.setText ("This set list could not be read. It may be from a newer EasyKeys: update this one to open it.", juce::dontSendNotification);
}

void SetListsView::updateButtons()
{
    const auto hasSet = set.name.isNotEmpty();
    const auto row = songBox.getSelectedRow();
    for (auto* b : { &rename_, &remove, &add }) b->setEnabled (hasSet);
    takeOut.setEnabled (row >= 0);
    up.setEnabled (row > 0);
    down.setEnabled (row >= 0 && row < set.songs.size() - 1);
    start.setEnabled (! set.songs.isEmpty());
    exportSet.setEnabled (! set.songs.isEmpty());
    start.setButtonText (row > 0 ? "Play from here" : "Play the set");

    int missing = 0;
    for (const auto& s : set.songs) if (! songs.exists (s)) ++missing;
    juce::String text;
    if (setNames.isEmpty())                text = "A set list is the songs of a gig, in the order you play them. Start with \"New set list\".";
    else if (! hasSet)                     text = {};
    else if (set.songs.isEmpty())          text = "Add the songs you will play, in order. A song can be in it more than once.";
    else
    {
        text = juce::String (set.songs.size()) + (set.songs.size() == 1 ? " song." : " songs.");
        if (missing > 0) text << " " << missing << (missing == 1 ? " of them is" : " of them are") << " no longer saved, and will be passed over.";
        text << "\nWhile it plays, Next and Back beside the song's name step through each layout, and after the last one on to the next song,"
                " which is made ready while you play. Right-click them, or use MIDI learn, to connect a pedal or a button of your keyboard.";
    }
    news.setText (text, juce::dontSendNotification);
}

void SetListsView::store()
{
    if (set.name.isEmpty()) return;
    if (const auto r = sets.save (set); r.failed()) { news.setText (r.getErrorMessage(), juce::dontSendNotification); return; }
    songBox.updateContent();
    songBox.repaint();
    updateButtons();
    if (onChanged) onChanged (set);
}

//==============================================================================
void SetListsView::newSet()
{
    SetList s;
    s.name = sets.unusedName();
    if (const auto r = sets.save (s); r.failed()) { news.setText (r.getErrorMessage(), juce::dontSendNotification); return; }
    reload (s.name);
    rename();
}

void SetListsView::rename()
{
    if (set.name.isEmpty()) return;
    dialog = std::make_unique<juce::AlertWindow> ("Name the set list", juce::String(), juce::MessageBoxIconType::NoIcon, this);
    dialog->addTextEditor ("name", set.name);
    dialog->addButton ("Rename", 1, juce::KeyPress (juce::KeyPress::returnKey));
    dialog->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<SetListsView> self (this);
    dialog->enterModalState (true, juce::ModalCallbackFunction::create ([self, from = set.name] (int result)
    {
        if (self == nullptr || self->dialog == nullptr) return;
        const auto to = self->dialog->getTextEditorContents ("name").trim();
        self->dialog = nullptr;
        if (result == 0 || to.isEmpty() || to == from) return;
        if (const auto r = self->sets.rename (from, to); r.failed())
            return self->news.setText (r.getErrorMessage(), juce::dontSendNotification);
        if (self->playingSet == from) self->playingSet = to;
        self->reload (to);
        if (self->onRenamed) self->onRenamed (from, to);
    }));
}

void SetListsView::removeSet()
{
    if (set.name.isEmpty()) return;
    juce::Component::SafePointer<SetListsView> self (this);
    juce::AlertWindow::showAsync (juce::MessageBoxOptions().withTitle ("Delete \"" + set.name + "\"?")
                                      .withMessage ("It goes to the Trash. Its songs stay as they are.")
                                      .withButton ("Delete", 1).withButton ("Cancel", 0)
                                      .withAssociatedComponent (this),
                                  [self, name = set.name] (int choice)
                                  {
                                      if (self == nullptr || choice != 1) return;
                                      self->sets.remove (name);
                                      self->reload ({});
                                  });
}

std::unique_ptr<SongPicker> SetListsView::makePicker()
{
    juce::Component::SafePointer<SetListsView> self (this);
    return std::make_unique<SongPicker> (songs.names(), [self] (const juce::String& n) { return self != nullptr && self->set.songs.contains (n); },
                                         [self] (const juce::StringArray& added) { if (self != nullptr) self->insertSongs (added); });
}

void SetListsView::addSongs()
{
    juce::CallOutBox::launchAsynchronously (makePicker(), add.getBounds(), this);
}

void SetListsView::insertSongs (const juce::StringArray& added)
{
    const auto at = songBox.getSelectedRow() >= 0 ? songBox.getSelectedRow() + 1 : set.songs.size(); // after the one chosen
    for (int i = 0; i < added.size(); ++i) set.songs.insert (at + i, added[i]);
    store();
    songBox.selectRow (at + added.size() - 1);
}

void SetListsView::removeSong()
{
    const auto row = songBox.getSelectedRow();
    if (! juce::isPositiveAndBelow (row, set.songs.size())) return;
    set.songs.remove (row);
    store();
    if (! set.songs.isEmpty()) songBox.selectRow (juce::jmin (row, set.songs.size() - 1));
}

void SetListsView::moveSong (int by)
{
    const auto row = songBox.getSelectedRow();
    if (! juce::isPositiveAndBelow (row, set.songs.size()) || ! juce::isPositiveAndBelow (row + by, set.songs.size())) return;
    set.songs.move (row, row + by);
    store();
    songBox.selectRow (row + by);
}

void SetListsView::play (int position)
{
    if (set.songs.isEmpty() || onPlay == nullptr) return;
    onPlay (set, juce::jlimit (0, set.songs.size() - 1, position));
}

//==============================================================================
void SetListsView::Sets::paintListBoxItem (int i, juce::Graphics& g, int w, int h, bool selected)
{
    if (selected) { g.setColour (theme::raised); g.fillRect (0, 0, w, h); }
    const auto name = view.setNames[i];
    const auto isPlaying = name == view.playingSet;
    g.setColour (isPlaying ? theme::amber : theme::text);
    g.setFont (theme::body (15.5f, isPlaying));
    g.drawText (name, 10, 0, w - 20, h, juce::Justification::centredLeft);
    if (isPlaying)
    {
        g.setFont (theme::body (13.5f));
        g.drawText ("playing", 10, 0, w - 20, h, juce::Justification::centredRight);
    }
}

void SetListsView::Songs::paintListBoxItem (int i, juce::Graphics& g, int w, int h, bool selected)
{
    if (selected) { g.setColour (theme::raised); g.fillRect (0, 0, w, h); }
    const auto name = view.set.songs[i];
    const auto isThere = view.songs.exists (name);
    const auto isPlaying = view.set.name == view.playingSet && i == view.playingAt;
    g.setColour (theme::dim);
    g.setFont (theme::body (14.5f));
    g.drawText (juce::String (i + 1), 0, 0, 34, h, juce::Justification::centredRight);
    g.setColour (! isThere ? theme::danger : isPlaying ? theme::amber : theme::text);
    g.setFont (theme::body (15.5f, isPlaying));
    g.drawText (name + (isThere ? "" : "  (not saved any more)"), 46, 0, w - 56, h, juce::Justification::centredLeft);
    if (isPlaying)
    {
        g.setFont (theme::body (13.5f));
        g.drawText ("playing", 46, 0, w - 56, h, juce::Justification::centredRight);
    }
}

void SetListsView::paint (juce::Graphics& g)
{
    g.fillAll (theme::panel);
    g.setColour (theme::text);
    g.setFont (theme::body (17.0f, true));
    g.drawText ("Set lists", setBox.getX(), 10, setBox.getWidth(), 30, juce::Justification::centredLeft);
    g.drawText (set.name.isEmpty() ? juce::String ("Songs") : "Songs of " + set.name, songBox.getX(), 10, songBox.getWidth(), 30, juce::Justification::centredLeft);
}

void SetListsView::resized()
{
    auto r = getLocalBounds().reduced (16, 10);
    r.removeFromTop (34);
    auto bottom = r.removeFromBottom (84);
    auto left = r.removeFromLeft (230);
    r.removeFromLeft (16);
    auto setButtons = left.removeFromBottom (34);
    left.removeFromBottom (8);
    setBox.setBounds (left);
    const auto third = (setButtons.getWidth() - 12) / 3;
    make.setBounds (setButtons.removeFromLeft (third + 20));
    setButtons.removeFromLeft (6);
    remove.setBounds (setButtons.removeFromRight (third - 20));
    setButtons.removeFromRight (6);
    rename_.setBounds (setButtons);

    auto buttons = r.removeFromRight (130);
    r.removeFromRight (10);
    songBox.setBounds (r);
    for (auto* b : { &add, &takeOut, &up, &down }) { b->setBounds (buttons.removeFromTop (34)); buttons.removeFromTop (8); }
    start.setBounds (buttons.removeFromBottom (44));
    buttons.removeFromBottom (8);
    exportSet.setBounds (buttons.removeFromBottom (34));

    bottom.removeFromTop (10);
    news.setBounds (bottom);
}

} // namespace ek
