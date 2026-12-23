#include "PlayerPanel.h"
#include <bitset>

namespace ek
{

static juce::String nameOfKey (int note) { return juce::MidiMessage::getMidiNoteName (note, true, true, 4); }

/** The keys, lit where there is something on them. */
class PlayerPanel::Map final : public juce::Component
{
public:
    explicit Map (PlayerPanel& p) : panel (p) { setTitle ("Keys"); }

    static constexpr int lowest = 21, highest = 108, whites = 52;

    int keyAt (juce::Point<float> p) const
    {
        for (const auto black : { true, false })
            for (int n = lowest; n <= highest; ++n)
                if (juce::MidiMessage::isMidiNoteBlack (n) == black && area (n).contains (p)) return n;
        return -1;
    }

    void setTarget (int n) { if (target != n) { target = n; repaint(); } }

    /** Repaints when other keys sound than before. */
    void follow()
    {
        std::bitset<128> now;
        for (int n = 0; n < 128; ++n) now[(size_t) n] = panel.module.isLit (n);
        if (now != lit) { lit = now; repaint(); }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const auto n = keyAt (e.position);
        if (n < 0) return;
        if (panel.isMoving) return panel.arrive (n);
        panel.choose (n);
        pressed = n;
        if (panel.module.isUsed (n)) panel.module.strike (n);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (pressed < 0 || ! e.mouseWasDraggedSinceMouseDown()) return;
        if (panel.dragged < 0) panel.beginDrag (pressed);
        panel.dragOver (e.getEventRelativeTo (&panel).getPosition(), e.mods.isCommandDown());
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        pressed = -1;
        panel.endDrag (e.getEventRelativeTo (&panel).getPosition(), e.mods.isCommandDown());
    }

    void paint (juce::Graphics& g) override
    {
        for (const auto black : { false, true })
            for (int n = lowest; n <= highest; ++n)
            {
                if (juce::MidiMessage::isMidiNoteBlack (n) != black) continue;
                const auto r = area (n).reduced (0.75f, 0.0f);
                auto c = black ? theme::background : theme::text.withMultipliedBrightness (0.82f);
                if (panel.module.isUsed (n)) c = panel.accent.withMultipliedBrightness (black ? 0.62f : 0.85f);
                if (lit[(size_t) n]) c = theme::amber;
                if (n == target) c = juce::Colours::white;
                g.setColour (c);
                g.fillRoundedRectangle (r, 2.5f);
                if (n == panel.note)
                {
                    g.setColour (theme::danger);
                    g.drawRoundedRectangle (r.reduced (1.0f), 2.5f, 2.5f);
                }
                if (n % 12 == 0)
                {
                    g.setColour (theme::background);
                    g.setFont (theme::label (12.5f));
                    g.drawText (nameOfKey (n), r.withTrimmedTop (r.getHeight() - 17.0f), juce::Justification::centred);
                }
            }
    }

private:
    juce::Rectangle<float> area (int n) const
    {
        const auto w = (float) getWidth() / (float) whites, h = (float) getHeight();
        int before = 0; // white keys to the left
        for (int i = lowest; i < n; ++i) before += ! juce::MidiMessage::isMidiNoteBlack (i);
        if (! juce::MidiMessage::isMidiNoteBlack (n)) return { (float) before * w, 0.0f, w, h };
        return { (float) before * w - w * 0.32f, 0.0f, w * 0.64f, h * 0.6f };
    }

    PlayerPanel& panel;
    std::bitset<128> lit;
    int target = -1, pressed = -1;
};

//==============================================================================
PlayerPanel::PlayerPanel (PlayerModule& m) : module (m), accent (m.info.accent), map (std::make_unique<Map> (*this))
{
    addAndMakeVisible (*map);
    list.setModel (this);
    list.setRowHeight (26);
    list.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
    list.setWantsKeyboardFocus (false);
    list.setTitle ("Recordings");
    addAndMakeVisible (list);
    for (auto* b : { &files, &listen, &move, &remove, &clear, &presets }) { b->setWantsKeyboardFocus (false); addAndMakeVisible (b); }
    files.onClick = [this] { chooseFiles(); };
    listen.onClick = [this] { if (module.isLit (note)) module.hush (note); else module.strike (note); };
    remove.onClick = [this] { module.remove (note); refresh(); };
    move.onClick = [this] { startMoving (! isMoving); };
    clear.onClick = [this] { confirmClear(); };
    presets.onClick = [this] { if (onPresets) onPresets (presets); };
    list.addMouseListener (this, true);
    touch = makeControl (module.param ("touch"), "Touch", accent);
    volume = makeControl (module.param ("volume"), "Volume", accent);
    addAndMakeVisible (*touch);
    addAndMakeVisible (*volume);

    module.takeLastPlayed(); // from before it was shown
    used = whatIsUsed();
    if (! used.empty()) note = used.front().first;
    refresh();
    startTimerHz (25);
}

PlayerPanel::~PlayerPanel() { list.removeMouseListener (this); list.setModel (nullptr); }

//==============================================================================
int PlayerPanel::keyUnder (juce::Point<int> p) const { return map->keyAt (map->getLocalPoint (this, p).toFloat()); }

void PlayerPanel::setHint (juce::String s) { if (s != hint) { hint = std::move (s); repaint(); } }

void PlayerPanel::beginDrag (int from)
{
    if (! module.isUsed (from)) return;
    startMoving (false);
    dragged = from;
    setMouseCursor (juce::MouseCursor::DraggingHandCursor);
}

void PlayerPanel::dragOver (juce::Point<int> p, bool copies)
{
    if (dragged < 0) return;
    const auto to = keyUnder (p);
    aim (to);
    const auto what = module.nameOf (dragged).quoted();
    if (to < 0 || to == dragged)                 setHint ("Drop " + what + " on another key");
    else if (copies)                             setHint ("Copy " + what + " to " + nameOfKey (to));
    else if (module.isUsed (to))                 setHint ("Swap " + what + " and " + module.nameOf (to).quoted());
    else                                         setHint ("Move " + what + " to " + nameOfKey (to));
}

void PlayerPanel::endDrag (juce::Point<int> p, bool copies)
{
    if (dragged < 0) return;
    const auto from = std::exchange (dragged, -1), to = keyUnder (p);
    setMouseCursor (juce::MouseCursor::NormalCursor);
    aim (-1);
    setHint ({});
    if (to < 0 || to == from) return;
    if (copies) module.copy (from, to); else module.move (from, to);
    note = to;
    refresh();
}

void PlayerPanel::startMoving (bool b)
{
    isMoving = b && module.isUsed (note);
    move.setButtonText (isMoving ? "Cancel" : "Move");
    setHint (isMoving ? "Now play or click the key that " + module.nameOf (note).quoted() + " should go to" : juce::String());
}

void PlayerPanel::arrive (int to)
{
    const auto from = note;
    startMoving (false);
    module.move (from, to);
    note = to;
    refresh();
}

void PlayerPanel::mouseDown (const juce::MouseEvent&) {}

void PlayerPanel::mouseDrag (const juce::MouseEvent& e)
{
    if (! e.mouseWasDraggedSinceMouseDown() || ! list.isParentOf (e.eventComponent)) return;
    if (dragged < 0)
    {
        const auto row = list.getRowContainingPosition (10, e.getEventRelativeTo (&list).getMouseDownY());
        if (! juce::isPositiveAndBelow (row, (int) used.size()) || e.getEventRelativeTo (&list).getMouseDownX() > list.getWidth() - 14) return; // not the scroll bar
        beginDrag (used[(size_t) row].first);
    }
    dragOver (e.getEventRelativeTo (this).getPosition(), e.mods.isCommandDown());
}

void PlayerPanel::mouseUp (const juce::MouseEvent& e) { endDrag (e.getEventRelativeTo (this).getPosition(), e.mods.isCommandDown()); }

std::vector<std::pair<int, juce::String>> PlayerPanel::whatIsUsed() const
{
    std::vector<std::pair<int, juce::String>> v;
    for (int n = 0; n < 128; ++n)
        if (module.isUsed (n)) v.emplace_back (n, module.nameOf (n) + (module.key (n)->sample == nullptr ? " (missing)" : ""));
    return v;
}

void PlayerPanel::refresh()
{
    seen = module.changeCount();
    status = module.status();
    used = whatIsUsed();
    list.updateContent();
    showControls();
    map->repaint();
    repaint();
}

void PlayerPanel::choose (int n)
{
    if (! juce::isPositiveAndBelow (n, 128) || n == note) return;
    startMoving (false);
    note = n;
    showControls();
    map->repaint();
    repaint();
}

void PlayerPanel::showControls()
{
    knobs.clear();
    selectors.clear();
    const auto isUsed = module.isUsed (note);
    if (isUsed)
    {
        auto& k = *module.key (note);
        for (auto* p : { &k.level, &k.pan, &k.tune, &k.fade }) knobs.push_back (makeControl (*p, p->spec.name, accent));
        for (auto* p : { &k.mode, &k.group }) selectors.push_back (makeControl (*p, p->spec.name, accent));
        for (auto* all : { &knobs, &selectors }) for (auto& c : *all) addAndMakeVisible (*c);
    }
    listen.setVisible (isUsed);
    remove.setVisible (isUsed);
    move.setVisible (isUsed);
    files.setButtonText (isUsed ? "Replace..." : "Choose files...");
    clear.setEnabled (! used.empty());

    const auto it = std::find_if (used.begin(), used.end(), [this] (auto& u) { return u.first == note; });
    if (it != used.end()) list.selectRow ((int) (it - used.begin()));
    else                  list.deselectAllRows();
    resized();
}

void PlayerPanel::timerCallback()
{
    if (const auto played = module.takeLastPlayed(); played >= 0 && ! isMouseButtonDown (true)) // not from under a knob being turned
    {
        if (isMoving) arrive (played);
        else          choose (played);
    }
    map->follow();
    const auto isSounding = module.isLit (note);
    if (const juce::String text (isSounding ? "Stop" : "Listen"); listen.getButtonText() != text) listen.setButtonText (text);

    if (auto s = module.status(); s != status) { status = std::move (s); repaint(); }
    if (const auto now = module.changeCount(); now != seen)
    {
        seen = now;
        if (whatIsUsed() != used) refresh(); // or it was only a knob
    }
}

//==============================================================================
void PlayerPanel::paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected)
{
    if (! juce::isPositiveAndBelow (row, (int) used.size())) return;
    const auto& [n, name] = used[(size_t) row];
    if (selected) { g.setColour (theme::raised); g.fillRoundedRectangle (0.0f, 1.0f, (float) w, (float) h - 2.0f, 4.0f); }
    g.setFont (theme::label (15.0f, true));
    g.setColour (accent);
    g.drawText (nameOfKey (n), 8, 0, 38, h, juce::Justification::centredLeft);
    g.setFont (theme::body (14.5f));
    g.setColour (module.isUsed (n) && module.key (n)->sample == nullptr ? theme::danger : theme::text);
    g.drawText (name, 48, 0, w - 54, h, juce::Justification::centredLeft);
}

void PlayerPanel::selectedRowsChanged (int row) { if (juce::isPositiveAndBelow (row, (int) used.size())) choose (used[(size_t) row].first); }

juce::String PlayerPanel::getNameForRow (int row)
{
    return juce::isPositiveAndBelow (row, (int) used.size()) ? nameOfKey (used[(size_t) row].first) + " " + used[(size_t) row].second : juce::String();
}

//==============================================================================
bool PlayerPanel::isInterestedInFileDrag (const juce::StringArray& names)
{
    return std::any_of (names.begin(), names.end(), [] (auto& f) { return PlayerModule::canRead (juce::File (f)); });
}

void PlayerPanel::aim (int n) { map->setTarget (n); }

void PlayerPanel::fileDragMove (const juce::StringArray&, int x, int y)
{
    const auto n = map->keyAt (map->getLocalPoint (this, juce::Point<int> (x, y)).toFloat());
    aim (n >= 0 ? n : note);
}

void PlayerPanel::filesDropped (const juce::StringArray& names, int x, int y)
{
    aim (-1);
    module.takeLastPlayed(); // a key played just before must not take the place of this one afterwards
    const auto n = map->keyAt (map->getLocalPoint (this, juce::Point<int> (x, y)).toFloat());
    if (n >= 0) choose (n);
    juce::Array<juce::File> all;
    for (const auto& f : names) if (PlayerModule::canRead (juce::File (f))) all.add (juce::File (f));
    module.import (all, note);
}

void PlayerPanel::chooseFiles()
{
    static juce::File last = juce::File::getSpecialLocation (juce::File::userMusicDirectory);
    chooser = std::make_unique<juce::FileChooser> ("Choose recordings for " + nameOfKey (note) + " and the free keys above it", last, "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3;*.WAV;*.AIF;*.AIFF;*.FLAC;*.OGG;*.MP3");
    juce::Component::SafePointer<PlayerPanel> self (this);
    using B = juce::FileBrowserComponent;
    chooser->launchAsync (B::openMode | B::canSelectFiles | B::canSelectMultipleItems, [self, n = note] (const juce::FileChooser& c)
    {
        if (self == nullptr) return;
        if (const auto& chosen = c.getResults(); ! chosen.isEmpty())
        {
            last = chosen.getFirst().getParentDirectory();
            self->choose (n); // another may have been played meanwhile
            self->module.import (chosen, n);
        }
        if (self->onDone) self->onDone();
    });
}

void PlayerPanel::confirmClear()
{
    juce::Component::SafePointer<PlayerPanel> self (this);
    const auto o = juce::MessageBoxOptions().withTitle ("Clear all keys?").withMessage ("This takes every recording off its key in this sound. Your own files stay where they are.")
                                            .withButton ("Clear", 1).withButton ("Keep", 0).withAssociatedComponent (this);
    juce::AlertWindow::showAsync (o, [self] (int answer)
    {
        if (self == nullptr || answer != 1) return;
        self->module.clear();
        self->refresh();
    });
}

//==============================================================================
void PlayerPanel::paint (juce::Graphics& g)
{
    auto header = getLocalBounds().removeFromTop (34);
    const auto font = theme::body (21.0f, true);
    g.setFont (font);
    g.setColour (accent);
    g.drawText (module.info.name, header, juce::Justification::centredLeft);
    header.removeFromLeft ((int) juce::GlyphArrangement::getStringWidth (font, module.info.name) + 12);
    g.setFont (theme::body (14.5f));
    const auto& news = hint.isNotEmpty() ? hint : status;
    g.setColour (hint.isNotEmpty() ? theme::amber : news.isEmpty() ? theme::dim : theme::text);
    g.drawText (news.isEmpty() ? module.info.tagline : news, header.translated (0, 2), juce::Justification::centredLeft);

    const auto section = [&] (juce::Rectangle<int> r, const juce::String& title)
    {
        g.setColour (theme::panel);
        g.fillRoundedRectangle (r.toFloat(), theme::corner);
        g.setColour (theme::text);
        g.setFont (theme::label (16.0f, true));
        g.drawText (title, r.reduced (11, 9).removeFromTop (30).withTrimmedRight (r == keyArea ? (module.isUsed (note) ? 350 : 140) : 0), juce::Justification::centredLeft);
    };
    section (listArea, "Recordings");
    section (keyArea, nameOfKey (note) + (module.isUsed (note) ? "   " + module.nameOf (note) : juce::String()));
    section (allArea, "All keys");

    g.setColour (theme::dim);
    g.setFont (theme::body (15.0f));
    if (used.empty()) g.drawFittedText ("Nothing yet", listArea.reduced (14, 50), juce::Justification::centredTop, 1);
    if (! module.isUsed (note))
        g.drawFittedText ("Drop audio files on a key, or choose some.\nSeveral at once go on the free keys from here upwards.\n\nPlay or click a key to pick it.",
                          keyArea.reduced (20).withTrimmedTop (34), juce::Justification::centred, 5);
}

void PlayerPanel::resized()
{
    constexpr int gap = 8;
    auto r = getLocalBounds().withTrimmedTop (38);
    presets.setBounds (getWidth() - 8 - 86, 3, 86, 28);
    if (r.isEmpty()) return;
    map->setBounds (r.removeFromTop (92));
    r.removeFromTop (gap);

    listArea = r.removeFromLeft (290);
    r.removeFromLeft (gap);
    auto l = listArea.reduced (9);
    l.removeFromTop (30);
    clear.setBounds (l.removeFromBottom (30));
    l.removeFromBottom (6);
    list.setBounds (l);

    allArea = r.removeFromRight (150);
    r.removeFromRight (gap);
    auto a = allArea.reduced (9);
    a.removeFromTop (36);
    volume->setBounds (a.removeFromTop (Knob::height).withSizeKeepingCentre (92, Knob::height));
    a.removeFromTop (10);
    touch->setBounds (a.removeFromTop (Knob::height).withSizeKeepingCentre (92, Knob::height));

    keyArea = r;
    auto k = keyArea.reduced (9);
    auto top = k.removeFromTop (30);
    if (remove.isVisible())
    {
        remove.setBounds (top.removeFromRight (78));
        top.removeFromRight (6);
        move.setBounds (top.removeFromRight (74));
        top.removeFromRight (6);
    }
    files.setBounds (top.removeFromRight (remove.isVisible() ? 88 : 130));
    top.removeFromRight (6);
    listen.setBounds (top.removeFromRight (70));
    k.removeFromTop (16);
    if (! knobs.empty())
    {
        auto row = k.removeFromTop (Knob::height);
        const auto w = juce::jmin (110, row.getWidth() / (int) knobs.size());
        row = row.withSizeKeepingCentre (w * (int) knobs.size(), row.getHeight());
        for (auto& c : knobs) c->setBounds (row.removeFromLeft (w));
    }
    for (auto& c : selectors)
    {
        k.removeFromTop (14);
        auto* s = dynamic_cast<Selector*> (c.get());
        c->setBounds (k.removeFromTop (30).withSizeKeepingCentre (juce::jmin (k.getWidth(), s != nullptr ? s->idealWidth() : 300), 30));
    }
}

} // namespace ek
