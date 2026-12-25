#include "SequencerGrid.h"

namespace ek
{

namespace
{
constexpr int labelWidth = 84, barHeight = 30, laneHeight = 40, flagHeight = 17;
const char* const laneNames[] { "Loud", "Chance" };
bool isBlack (int note) { const auto n = note % 12; return n == 1 || n == 3 || n == 6 || n == 8 || n == 10; }
}

SequencerGrid::SequencerGrid (Sequencer& s, juce::Colour c) : seq (s), accent (c)
{
    up.setButtonText (juce::String::charToString ((juce::juce_wchar) 0x25b2));
    down.setButtonText (juce::String::charToString ((juce::juce_wchar) 0x25bc));
    for (auto* b : { &play, &record, &keyboard, &menu, &fewer, &more, &lowerKey, &key, &higherKey, &up, &down }) { b->setWantsKeyboardFocus (false); addAndMakeVisible (*b); }
    play.setTooltip ("Starts and stops every sequencer of the song");
    play.onClick = [this]
    {
        if (seq.isRunning()) { seq.wish = Sequencer::Wish::stop; seq.recording = false; return; }
        seq.enabled = true; // Play here means this one too
        seq.wish = Sequencer::Wish::play;
    };
    record.setTooltip ("What you play goes into the pattern, on the nearest step, while it goes round");
    record.setColour (juce::TextButton::buttonOnColourId, theme::danger.withAlpha (0.7f));
    record.onClick = [this]
    {
        if (seq.recording) { seq.recording = false; return; }
        seq.enabled = true;
        seq.recording = true;
        if (! seq.isRunning()) seq.wish = Sequencer::Wish::play;
    };
    keyboard.setTooltip ("Off, only the sequencer plays this sound, and the keyboard is free for others. Recording hears the keys all the same");
    keyboard.setColour (juce::TextButton::buttonOnColourId, accent.withAlpha (0.4f));
    keyboard.setColour (juce::TextButton::textColourOnId, theme::text);
    keyboard.onClick = [this] { if (seq.playFromKeyboard) seq.playFromKeyboard (! seq.playsFromKeyboard()); timerCallback(); };
    menu.setTooltip ("Ready-made beats and lines, and copying and clearing");
    menu.onClick = [this] { showMenu(); };
    fewer.setTitle ("Fewer steps"); more.setTitle ("More steps");
    fewer.onClick = [this] { seq.setPatternLength (shown(), seq.patternLength (shown()) - 1); showPage (page()); };
    more.onClick = [this] { seq.setPatternLength (shown(), seq.patternLength (shown()) + 1); showPage ((seq.patternLength (shown()) - 1) / perPage); };
    for (auto* b : { &fewer, &more, &lowerKey, &higherKey, &up, &down }) b->setRepeatSpeed (400, 80);
    lowerKey.setTitle ("Transpose down"); higherKey.setTitle ("Transpose up");
    lowerKey.onClick = [this] { seq.transposeBy (-1); };
    higherKey.onClick = [this] { seq.transposeBy (1); };
    key.setTooltip ("Plays all four patterns higher or lower, in semitones, without changing them. A tap here moves them by octaves");
    key.onClick = [this]
    {
        juce::PopupMenu m;
        m.addItem (1, "An octave up", seq.transposed() <= 12);
        m.addItem (2, "An octave down", seq.transposed() >= -12);
        m.addItem (3, "As it was drawn", seq.transposed() != 0);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (key), [safe = SafePointer (this)] (int r)
        {
            if (safe != nullptr && r > 0) safe->seq.transposeBy (r == 1 ? 12 : r == 2 ? -12 : -safe->seq.transposed());
        });
    };
    up.setTitle ("Higher notes"); down.setTitle ("Lower notes");
    up.onClick = [this] { scrollTo (lowest + 12); };
    down.onClick = [this] { scrollTo (lowest - 12); };

    // Opens where the notes are
    auto first = 128;
    for (int step = 0; step < seq.patternLength (shown()); ++step) for (const auto& n : seq.notesAt (shown(), step)) first = juce::jmin (first, n.note);
    if (first < 128) lowest = juce::jmax (0, first - 2);
    timerCallback();
    startTimerHz (30);
}

SequencerGrid::~SequencerGrid() { seq.recording = false; } // or it would go on where nobody sees it

void SequencerGrid::learnRows()
{
    const auto drums = seq.drumKeys ? seq.drumKeys() : std::vector<int> {};
    isDrums = ! drums.empty();
    std::vector<int> now;
    if (isDrums) now = drums;
    else
    {
        const auto rows = juce::jlimit (8, 26, grid.getHeight() / 14);
        lowest = juce::jlimit (0, 128 - rows, lowest);
        for (int i = 0; i < rows; ++i) now.push_back (lowest + i);
    }
    if (now != rowNotes) { rowNotes = std::move (now); repaint(); }
    up.setVisible (! isDrums);
    down.setVisible (! isDrums);
    for (auto* b : { &lowerKey, &key, &higherKey }) b->setVisible (! isDrums);
}

void SequencerGrid::scrollTo (int note) { lowest = note; learnRows(); }

void SequencerGrid::showPage (int p)
{
    firstStep = juce::jlimit (0, (seq.patternLength (shown()) - 1) / perPage, p) * perPage;
    repaint();
}

void SequencerGrid::timerCallback()
{
    learnRows();
    keyboard.setVisible (seq.playsFromKeyboard != nullptr);
    if (seq.playsFromKeyboard)
    {
        const auto plays = seq.playsFromKeyboard();
        keyboard.setToggleState (plays, juce::dontSendNotification);
        keyboard.setButtonText (plays ? "Keyboard: On" : "Keyboard: Off");
    }
    const auto by = seq.transposed();
    key.setButtonText ("Transpose " + juce::String (by > 0 ? "+" : "") + juce::String (by));
    const auto runs = seq.isRunning(), records = seq.recording.load(), on = seq.enabled.load();
    if (! runs && lastRuns) { seq.recording = false; }
    if (runs != lastRuns || records != lastRecords || on != lastOn)
    {
        lastRuns = runs; lastRecords = records; lastOn = on;
        play.setButtonText (runs ? "Stop" : "Play");
        record.setToggleState (records, juce::dontSendNotification);
        repaint();
    }
    if (const auto p = shown(); p != lastPattern) { lastPattern = p; showPage (page()); }
    if (const auto c = seq.changeCount(); c != lastChanges)
    {
        lastChanges = c;
        if (firstStep >= seq.patternLength (shown())) showPage (page());
        repaint();
    }
    if (const auto s = seq.playingStep(), p = seq.playingPattern(); s != lastStep || p != lastPlaying) { lastStep = s; lastPlaying = p; repaint(); }
}

void SequencerGrid::resized() { layOut(); }

void SequencerGrid::layOut()
{
    auto r = getLocalBounds();
    bar = r.removeFromTop (barHeight);
    r.removeFromTop (6);
    labels = r.removeFromLeft (labelWidth);
    accents = r.removeFromBottom (flagHeight);
    slides = r.removeFromBottom (flagHeight);
    r.removeFromBottom (4);
    laneArea = r.removeFromBottom (laneHeight);
    r.removeFromBottom (6);
    grid = r;
    auto b = bar;
    play.setBounds (b.removeFromLeft (60));
    b.removeFromLeft (6);
    record.setBounds (b.removeFromLeft (68));
    b.removeFromLeft (6);
    keyboard.setBounds (b.removeFromLeft (104));
    b.removeFromLeft (4 * 44 + 24); // the patterns
    menu.setBounds (b.removeFromLeft (92));
    more.setBounds (b.removeFromRight (28));
    b.removeFromRight (64); // the count of steps
    fewer.setBounds (b.removeFromRight (28));
    b.removeFromRight (8);
    higherKey.setBounds (b.removeFromRight (28));
    key.setBounds (b.removeFromRight (98).reduced (2, 0));
    lowerKey.setBounds (b.removeFromRight (28));
    up.setBounds (labels.getX(), grid.getY(), 26, 26);
    down.setBounds (labels.getX(), grid.getBottom() - 26, 26, 26);
    learnRows();
}

juce::Rectangle<int> SequencerGrid::patternTab (int i) const { return { keyboard.getRight() + 14 + i * 44, bar.getY(), 40, bar.getHeight() }; }
juce::Rectangle<int> SequencerGrid::pageTab (int i) const
{
    const auto from = menu.getRight() + 8, w = juce::jmin (58, (lowerKey.getX() - 4 - from) / (Sequencer::maxSteps / perPage));
    return { from + i * w, bar.getY() + 2, w - 4, bar.getHeight() - 4 };
}
juce::Rectangle<int> SequencerGrid::laneTab (int i) const    { return labels.withY (laneArea.getY()).withHeight (laneHeight / 2).translated (0, i * laneHeight / 2); }

int SequencerGrid::stepAt (int x, bool clamped) const
{
    auto c = (int) std::floor ((float) (x - grid.getX()) * perPage / (float) juce::jmax (1, grid.getWidth()));
    if (clamped) return juce::jlimit (firstStep, juce::jmin (firstStep + perPage, seq.patternLength (shown())) - 1, firstStep + c);
    return c >= 0 && c < perPage && firstStep + c < seq.patternLength (shown()) ? firstStep + c : -1;
}

int SequencerGrid::rowAt (int y) const
{
    const auto n = (int) rowNotes.size();
    return juce::jlimit (0, n - 1, (int) std::floor ((float) (grid.getBottom() - y) * (float) n / (float) juce::jmax (1, grid.getHeight())));
}

int SequencerGrid::rowOf (int note) const
{
    const auto it = std::find (rowNotes.begin(), rowNotes.end(), note);
    return it == rowNotes.end() ? -1 : (int) (it - rowNotes.begin());
}

juce::Rectangle<float> SequencerGrid::cell (int step, int row) const
{
    const auto w = (float) grid.getWidth() / perPage, h = (float) grid.getHeight() / (float) rowNotes.size();
    return { (float) grid.getX() + (float) (step - firstStep) * w, (float) grid.getBottom() - (float) (row + 1) * h, w, h };
}

juce::Point<int> SequencerGrid::middleOf (int step, int note) const { return cell (step, juce::jmax (0, rowOf (note))).getCentre().roundToInt(); }

//==============================================================================
void SequencerGrid::paint (juce::Graphics& g)
{
    const auto p = shown(), length = seq.patternLength (p);
    const auto isPlaying = seq.playingStep() >= 0;
    const auto alpha = seq.enabled ? 1.0f : 0.55f;

    // The patterns, with a mark on those that have something, and the one that is playing lit until the chosen one comes in
    for (int i = 0; i < Sequencer::numPatterns; ++i)
    {
        const auto t = patternTab (i).toFloat();
        const auto sounds = isPlaying && seq.playingPattern() == i;
        g.setColour (i == p ? accent.withAlpha (0.4f) : theme::raised);
        g.fillRoundedRectangle (t, 4.0f);
        if (sounds) { g.setColour (accent); g.drawRoundedRectangle (t.reduced (1.0f), 4.0f, 2.0f); }
        g.setColour (i == p ? theme::text : theme::dim);
        g.setFont (theme::label (18.0f, true));
        g.drawText (juce::String::charToString ((juce::juce_wchar) ('A' + i)), t, juce::Justification::centred);
        if (! seq.isEmpty (i)) { g.setColour (accent); g.fillEllipse (t.getRight() - 9.0f, t.getY() + 4.0f, 5.0f, 5.0f); }
    }

    const auto pages = (length + perPage - 1) / perPage;
    g.setFont (theme::label (15.0f, true));
    for (int i = 0; i < pages && pages > 1; ++i)
    {
        const auto t = pageTab (i);
        const auto isHere = isPlaying && seq.playingPattern() == p && seq.playingStep() / perPage == i;
        g.setColour (i == page() ? accent.withAlpha (0.25f) : theme::raised);
        g.fillRoundedRectangle (t.toFloat(), 4.0f);
        g.setColour (i == page() ? theme::text : theme::dim);
        g.drawText (juce::String (i * perPage + 1) + "-" + juce::String (juce::jmin (length, (i + 1) * perPage)), t, juce::Justification::centred);
        if (isHere) { g.setColour (accent); g.fillRect (t.toFloat().removeFromBottom (2.0f).reduced (8.0f, 0.0f)); }
    }
    g.setColour (theme::text);
    g.drawText (juce::String (length) + (length == 1 ? " step" : " steps"), fewer.getRight(), bar.getY(), more.getX() - fewer.getRight(), bar.getHeight(), juce::Justification::centred);

    // The names of the rows, and of what is below
    const auto rows = (int) rowNotes.size();
    g.setFont (theme::label (juce::jmin (15.0f, (float) grid.getHeight() / (float) rows + 1.0f)));
    for (int r = 0; r < rows; ++r)
    {
        const auto c = cell (firstStep, r);
        const auto note = noteAtRow (r);
        if (! isDrums && note % 12 != 0 && ! (rows < 14 && ! isBlack (note))) continue;
        g.setColour (isDrums && note == focus ? accent : theme::dim);
        g.drawText (isDrums ? seq.nameOfKey (note) : juce::MidiMessage::getMidiNoteName (note, true, true, 4),
                    juce::Rectangle<float> ((float) labels.getX(), c.getY(), (float) labelWidth - 6.0f, c.getHeight()), juce::Justification::centredRight);
    }
    g.setFont (theme::label (13.5f));
    for (int i = 0; i < 2; ++i)
    {
        g.setColour (i == (int) lane ? accent : theme::dim);
        g.drawText (laneNames[i], laneTab (i).withTrimmedRight (6), juce::Justification::centredRight);
    }
    g.setColour (theme::dim);
    for (const auto& [name, where] : { std::pair ("Slide", slides), std::pair ("Accent", accents) })
        g.drawText (name, where.withX (labels.getX()).withWidth (labelWidth - 6), juce::Justification::centredRight);

    g.setColour (juce::Colour (0xff0d171c));
    g.fillRoundedRectangle (grid.toFloat().expanded (2.0f), 4.0f);
    g.fillRoundedRectangle (laneArea.toFloat().expanded (2.0f), 4.0f);

    const auto w = (float) grid.getWidth() / perPage;
    const auto now = isPlaying && seq.playingPattern() == p ? seq.playingStep() : -1;
    for (int step = firstStep; step < firstStep + perPage; ++step)
    {
        const auto column = juce::Rectangle<float> ((float) grid.getX() + (float) (step - firstStep) * w, (float) grid.getY(), w, (float) grid.getHeight());
        if (step >= length)
        {
            g.setColour (theme::panel.withAlpha (0.7f));
            g.fillRect (column.getUnion (column.withY ((float) laneArea.getY()).withHeight ((float) laneArea.getHeight())));
            continue;
        }
        for (int r = 0; r < rows; ++r)
        {
            g.setColour (theme::raised.withAlpha ((! isDrums && isBlack (noteAtRow (r)) ? 0.3f : 0.65f) + (step / 4 % 2 == 0 ? 0.12f : 0.0f)));
            g.fillRoundedRectangle (cell (step, r).reduced (1.0f, 0.8f), 2.0f);
        }
        if (step == now) { g.setColour (accent.withAlpha (0.2f)); g.fillRect (column); }
        if (step % 4 == 0) { g.setColour (accent.withAlpha (step % 16 == 0 ? 0.35f : 0.16f)); g.fillRect (column.withWidth (1.0f)); }

        // What the lane says: of the drum that was touched last, or of all that begin together
        auto value = 0, marked = 0;
        for (const auto& n : seq.notesAt (p, step))
            if (! isDrums || n.note == focus || focus < 0) { value = juce::jmax (value, lane == Lane::loudness ? n.velocity * 100 / 127 : n.chance); ++marked; }
        const auto l = juce::Rectangle<float> (column.getX() + 3.0f, (float) laneArea.getY() + 3.0f, w - 6.0f, (float) laneArea.getHeight() - 6.0f);
        if (marked > 0) { g.setColour (accent.withAlpha (0.8f * alpha)); g.fillRect (l.withTop (l.getBottom() - l.getHeight() * (float) value / 100.0f)); }

        const auto centre = column.getCentreX();
        const auto flag = [&] (bool isOn, juce::Rectangle<int> where, auto draw)
        {
            const auto a = juce::Rectangle<float> (centre - 7.0f, (float) where.getY() + 3.0f, 14.0f, (float) where.getHeight() - 7.0f);
            g.setColour (isOn ? accent : theme::raised);
            if (isOn) draw (a); else g.fillEllipse (a.withSizeKeepingCentre (5.0f, 5.0f));
        };
        flag (seq.isSlide (p, step), slides, [&] (juce::Rectangle<float> a) { g.drawLine (a.getX(), a.getBottom(), a.getRight(), a.getY(), 2.0f); });
        flag (seq.isAccent (p, step), accents, [&] (juce::Rectangle<float> a)
        {
            juce::Path mark;
            mark.startNewSubPath (a.getTopLeft());
            mark.lineTo (a.getRight(), a.getCentreY());
            mark.lineTo (a.getBottomLeft());
            g.strokePath (mark, juce::PathStrokeType (2.0f));
        });
    }

    // The notes, over the columns, as they can be longer than one
    juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (grid);
    auto above = 0, below = 0;
    for (int step = 0; step < juce::jmin (length, firstStep + perPage); ++step)
        for (const auto& n : seq.notesAt (p, step))
        {
            const auto r = rowOf (n.note);
            if (step >= firstStep && r < 0) { if (n.note > rowNotes.back()) ++above; else ++below; }
            if (r < 0 || (isDrums ? step : step + n.length - 1) < firstStep) continue;
            auto c = cell (step, r);
            if (! isDrums) c.setWidth (w * (float) juce::jmin (n.length, length - step));
            c = c.reduced (1.5f, 1.0f);
            const auto isNow = now >= step && now < step + (isDrums ? 1 : n.length);
            const auto loud = seq.isAccent (p, step) ? 1.0f : (float) n.velocity / 127.0f;
            g.setColour (accent.withAlpha ((0.3f + 0.7f * loud) * (n.chance < 100 ? 0.55f : 1.0f) * alpha));
            g.fillRoundedRectangle (c, 2.5f);
            if (n.chance < 100) { g.setColour (accent); g.drawRoundedRectangle (c.reduced (0.5f), 2.5f, 1.0f); }
            if (isNow) { g.setColour (theme::text); g.drawRoundedRectangle (c, 2.5f, 1.4f); }
        }
    g.setColour (accent);
    if (above > 0 && ! isDrums) g.fillRect (grid.toFloat().removeFromTop (2.0f)); // there are more that way
    if (below > 0 && ! isDrums) g.fillRect (grid.toFloat().removeFromBottom (2.0f));
}

//==============================================================================
void SequencerGrid::hear (int note, int velocity) { if (! seq.isRunning() || ! seq.enabled) seq.audition (note, velocity); }

void SequencerGrid::mouseDown (const juce::MouseEvent& e)
{
    drag = Drag::none;
    hasMoved = false;
    const auto at = e.getPosition();
    const auto p = shown();
    for (int i = 0; i < Sequencer::numPatterns; ++i) if (patternTab (i).contains (at)) { seq.choosePattern (i); return; }
    if (seq.patternLength (p) > perPage)
        for (int i = 0; i * perPage < seq.patternLength (p); ++i) if (pageTab (i).contains (at)) { showPage (i); return; }
    for (int i = 0; i < 2; ++i) if (laneTab (i).contains (at)) { showLane ((Lane) i); return; }
    if (at.x < grid.getX() && at.y >= grid.getY() && at.y < grid.getBottom()) // a row's name sounds it
    {
        focus = noteAtRow (rowAt (at.y));
        seq.audition (focus, 100);
        repaint();
        return;
    }
    const auto step = stepAt (at.x);
    if (step < 0) return;
    if (grid.contains (at))
    {
        const auto note = noteAtRow (rowAt (at.y));
        focus = note;
        dragStep = step;
        dragNote = note;
        if (isDrums)
        {
            const auto there = seq.noteAt (p, step, note).has_value();
            drag = there ? Drag::erase : Drag::paint;
            if (there) seq.removeNote (p, step, note);
            else if (seq.setNote (p, step, { note })) hear (note, 100);
        }
        else
        {
            // One that is there already may be about to be made longer; it goes only if it is let go where it was touched
            drag = Drag::note;
            wasThere = false;
            for (int s = step; s >= 0 && ! wasThere; --s)
                if (const auto n = seq.noteAt (p, s, note); n && s + n->length > step) { wasThere = true; dragStep = s; }
            if (! wasThere && seq.setNote (p, step, { note })) hear (note, 100);
        }
        repaint();
        return;
    }
    if (laneArea.contains (at)) { drag = Drag::lane; setLane (at); return; }
    if (slides.contains (at))  { drag = Drag::slides; flagOn = ! seq.isSlide (p, step); seq.setSlide (p, step, flagOn); return; }
    if (accents.contains (at)) { drag = Drag::accents; flagOn = ! seq.isAccent (p, step); seq.setAccent (p, step, flagOn); }
}

void SequencerGrid::mouseDrag (const juce::MouseEvent& e)
{
    if (drag == Drag::none) return;
    const auto p = shown(), step = stepAt (e.x, true);
    switch (drag)
    {
        case Drag::paint: if (! seq.noteAt (p, step, dragNote)) seq.setNote (p, step, { dragNote }); break;
        case Drag::erase: seq.removeNote (p, step, dragNote); break;
        case Drag::note:
            if (e.getDistanceFromDragStart() < 5 && ! hasMoved) break;
            hasMoved = true;
            if (auto n = seq.noteAt (p, dragStep, dragNote)) { n->length = juce::jmax (1, step - dragStep + 1); seq.setNote (p, dragStep, *n); }
            break;
        case Drag::slides:  seq.setSlide (p, step, flagOn); break;
        case Drag::accents: seq.setAccent (p, step, flagOn); break;
        case Drag::lane:    setLane (e.getPosition()); break;
        case Drag::none: break;
    }
    repaint();
}

void SequencerGrid::mouseUp (const juce::MouseEvent&)
{
    if (drag == Drag::note && wasThere && ! hasMoved) { seq.removeNote (shown(), dragStep, dragNote); repaint(); }
    drag = Drag::none;
}

void SequencerGrid::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (isDrums || wheel.deltaY == 0.0f) return Component::mouseWheelMove (e, wheel);
    scrollTo (lowest + (wheel.deltaY > 0.0f ? 2 : -2));
}

void SequencerGrid::setLane (juce::Point<int> at)
{
    const auto p = shown(), step = stepAt (at.x, true);
    const auto v = juce::jlimit (0.0f, 1.0f, (float) (laneArea.getBottom() - 3 - at.y) / (float) (laneArea.getHeight() - 6));
    for (auto n : seq.notesAt (p, step))
        if (! isDrums || n.note == focus || focus < 0)
        {
            if (lane == Lane::loudness) n.velocity = juce::jlimit (1, 127, juce::roundToInt (v * 127.0f));
            else                        n.chance = juce::roundToInt (v * 20.0f) * 5;
            seq.setNote (p, step, n);
        }
    repaint();
}

void SequencerGrid::showMenu()
{
    const auto letter = [] (int i) { return juce::String::charToString ((juce::juce_wchar) ('A' + i)); };
    const auto& made = Sequencer::readyMade();
    constexpr int all = 4, perEntry = 5, copyFrom = 10000, clearAll = 20000, clearOne = 20001;
    juce::PopupMenu m, beats, lines, copies;
    for (size_t i = 0; i < made.size(); ++i)
    {
        juce::PopupMenu one;
        int count = 0;
        for (const auto* t : made[i].parts) count += t != nullptr ? 1 : 0;
        const auto base = 1 + (int) i * perEntry;
        if (count > 1) one.addItem (base + all, "Into A to " + letter (count - 1));
        for (int k = 0; k < count; ++k)
            one.addItem (base + k, (made[i].isBeat ? juce::String (Sequencer::partNames()[k]) : count > 1 ? "Part " + juce::String (k + 1) : juce::String ("The line")) + " into " + letter (shown()));
        (made[i].isBeat ? beats : lines).addSubMenu (made[i].name, one);
    }
    for (int i = 0; i < Sequencer::numPatterns; ++i) if (i != shown()) copies.addItem (copyFrom + i, letter (i));
    m.addSubMenu ("Beats", beats);
    m.addSubMenu ("Lines and chords", lines);
    m.addSeparator();
    m.addSubMenu ("Copy " + letter (shown()) + " to", copies, ! seq.isEmpty (shown()));
    m.addItem (clearOne, "Clear " + letter (shown()));
    m.addItem (clearAll, "Clear all four");
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (menu), [safe = SafePointer (this)] (int r)
    {
        if (safe == nullptr || r <= 0) return;
        auto& s = safe->seq;
        const auto p = safe->shown();
        if (r == clearAll)       { for (int i = 0; i < Sequencer::numPatterns; ++i) s.clear (i); return; }
        if (r == clearOne)       return s.clear (p);
        if (r >= copyFrom)       return s.copy (p, r - copyFrom);
        const auto& chosen = Sequencer::readyMade()[(size_t) ((r - 1) / perEntry)];
        if ((r - 1) % perEntry == all) s.useAll (chosen); else s.use (chosen, (r - 1) % perEntry, p);
        s.enabled = true;
        auto lowestNote = 128;
        for (int i = 0; i < s.patternLength (safe->shown()); ++i) for (const auto& n : s.notesAt (safe->shown(), i)) lowestNote = juce::jmin (lowestNote, n.note);
        if (lowestNote < 128) safe->scrollTo (juce::jmax (0, lowestNote - 2));
        safe->showPage (0);
    });
}

} // namespace ek
