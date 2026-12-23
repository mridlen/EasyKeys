#include "PatternGrid.h"

namespace ek
{

namespace
{
constexpr int labelWidth = 52, barHeight = 28, laneHeight = 42, tieHeight = 16;
const char* const laneNames[] { "Loud", "Octave", "Chance" };
}

PatternGrid::PatternGrid (Arpeggiator& a, juce::Colour c) : arp (a), accent (c)
{
    for (auto* b : { &startFrom, &fewer, &more, &drawOwn }) addChildComponent (*b);
    startFrom.onClick = [this]
    {
        juce::PopupMenu m;
        m.addSectionHeader ("Replaces the pattern with");
        const auto& made = Arpeggiator::readyMade();
        for (size_t i = 0; i < made.size(); ++i) m.addItem ((int) i + 1, made[i].name);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (startFrom), [safe = SafePointer (this)] (int r)
        {
            if (safe == nullptr || r <= 0) return;
            safe->arp.usePattern (Arpeggiator::readyMade()[(size_t) r - 1]);
            safe->showPage (0);
        });
    };
    fewer.onClick = [this] { arp.setPatternLength (arp.patternLength() - 1); showPage (page()); };
    more.onClick = [this] { arp.setPatternLength (arp.patternLength() + 1); showPage ((arp.patternLength() - 1) / perPage); };
    for (auto* b : { &fewer, &more }) b->setRepeatSpeed (400, 80);
    drawOwn.onClick = [this] { arp.param ("mode").set (1.0f); };
    timerCallback();
    startTimerHz (30);
}

PatternGrid::~PatternGrid() = default;

bool PatternGrid::isDrawing() const { return arp.param ("mode").choiceIndex() == Arpeggiator::patternMode; }

void PatternGrid::showPage (int p)
{
    const auto pages = (arp.patternLength() + perPage - 1) / perPage;
    firstStep = juce::jlimit (0, pages - 1, p) * perPage;
    repaint();
}

void PatternGrid::timerCallback()
{
    const auto drawing = isDrawing();
    for (auto* b : { &startFrom, &fewer, &more }) b->setVisible (drawing); // nothing happens unless it changes
    drawOwn.setVisible (! drawing);
    if (const auto c = arp.changeCount(); c != lastChanges)
    {
        lastChanges = c;
        if (firstStep >= arp.patternLength()) showPage (page());
        repaint();
    }
    if (const auto s = arp.playingStep(); s != lastShown) { lastShown = s; if (drawing) repaint (grid.getUnion (accents)); }
}

void PatternGrid::resized() { layOut(); }

void PatternGrid::layOut()
{
    auto r = getLocalBounds();
    bar = r.removeFromTop (barHeight);
    r.removeFromTop (6);
    labels = r.removeFromLeft (labelWidth);
    accents = r.removeFromBottom (tieHeight);
    slides = r.removeFromBottom (tieHeight);
    ties = r.removeFromBottom (tieHeight);
    r.removeFromBottom (4);
    laneArea = r.removeFromBottom (laneHeight);
    r.removeFromBottom (6);
    grid = r;

    auto b = bar;
    startFrom.setBounds (b.removeFromLeft (118));
    more.setBounds (b.removeFromRight (32));
    b.removeFromRight (78); // the count of steps
    fewer.setBounds (b.removeFromRight (32));
    drawOwn.setBounds (getLocalBounds().removeFromBottom (30).removeFromRight (120).translated (-8, -8));
}

juce::Rectangle<int> PatternGrid::pageTab (int i) const
{
    return { startFrom.getRight() + 14 + i * 60, bar.getY() + 2, 56, bar.getHeight() - 4 };
}

juce::Rectangle<int> PatternGrid::laneTab (int i) const
{
    return labels.withY (laneArea.getY()).withHeight (laneHeight / 3).translated (0, i * laneHeight / 3);
}

int PatternGrid::columnAt (int x) const
{
    if (x < grid.getX() || x >= grid.getRight()) return -1;
    const auto c = (x - grid.getX()) * perPage / juce::jmax (1, grid.getWidth());
    return firstStep + c < arp.patternLength() ? firstStep + c : -1;
}

juce::Rectangle<float> PatternGrid::cell (int column, int row) const
{
    const auto w = (float) grid.getWidth() / perPage, h = (float) grid.getHeight() / Arpeggiator::rows;
    return { (float) grid.getX() + (float) (column - firstStep) * w, (float) grid.getBottom() - (float) (row + 1) * h, w, h };
}

//==============================================================================
void PatternGrid::paint (juce::Graphics& g)
{
    if (! isDrawing())
    {
        arp.draw (g, getLocalBounds().toFloat());
        return;
    }

    const auto length = arp.patternLength();

    // Pages, and how many steps
    const auto pages = (length + perPage - 1) / perPage;
    g.setFont (theme::label (15.0f, true));
    for (int i = 0; i < pages && pages > 1; ++i)
    {
        const auto t = pageTab (i);
        g.setColour (i == page() ? accent.withAlpha (0.25f) : theme::raised);
        g.fillRoundedRectangle (t.toFloat(), 4.0f);
        g.setColour (i == page() ? theme::text : theme::dim);
        g.drawText (juce::String (i * perPage + 1) + "-" + juce::String (juce::jmin (length, (i + 1) * perPage)), t, juce::Justification::centred);
    }
    g.setColour (theme::text);
    g.drawText (juce::String (length) + (length == 1 ? " step" : " steps"), fewer.getRight(), bar.getY(), more.getX() - fewer.getRight(), bar.getHeight(), juce::Justification::centred);

    // Row names: the held notes, lowest first
    g.setFont (theme::label (13.0f));
    g.setColour (theme::dim);
    for (int r = 0; r < Arpeggiator::rows; ++r)
    {
        const auto c = cell (firstStep, r);
        g.drawText (r == 0 ? "1 low" : juce::String (r + 1), labels.getX(), (int) c.getY(), labelWidth - 6, (int) c.getHeight(), juce::Justification::centredRight);
    }
    for (int i = 0; i < 3; ++i)
    {
        g.setColour (i == (int) lane ? accent : theme::dim);
        g.drawText (laneNames[i], laneTab (i).withTrimmedRight (6), juce::Justification::centredRight);
    }
    g.setColour (theme::dim);
    for (const auto& [name, where] : { std::pair ("Tie", ties), std::pair ("Slide", slides), std::pair ("Accent", accents) })
        g.drawText (name, where.withX (labels.getX()).withWidth (labelWidth - 6), juce::Justification::centredRight);

    g.setColour (juce::Colour (0xff0d171c));
    g.fillRoundedRectangle (grid.toFloat().expanded (2.0f), 4.0f);
    g.fillRoundedRectangle (laneArea.toFloat().expanded (2.0f), 4.0f);

    const auto w = (float) grid.getWidth() / perPage;
    const auto playing = arp.playingStep();
    for (int col = firstStep; col < firstStep + perPage; ++col)
    {
        const auto x = (float) grid.getX() + (float) (col - firstStep) * w;
        const auto column = juce::Rectangle<float> (x, (float) grid.getY(), w, (float) grid.getHeight());
        if (col >= length)
        {
            g.setColour (theme::panel.withAlpha (0.7f));
            g.fillRect (column.getUnion (column.withY ((float) laneArea.getY()).withHeight ((float) laneArea.getHeight())));
            continue;
        }
        if (col == playing)
        {
            g.setColour (accent.withAlpha (0.16f));
            g.fillRect (column);
        }
        if (col % 4 == 0)
        {
            g.setColour (accent.withAlpha (col % 16 == 0 ? 0.3f : 0.14f));
            g.fillRect (x, (float) grid.getY(), 1.0f, (float) grid.getHeight());
        }

        const auto s = arp.getStep (col);
        for (int r = 0; r < Arpeggiator::rows; ++r)
        {
            auto c = cell (col, r).reduced (2.0f, 1.5f);
            if ((s.notes >> r & 1) == 0)
            {
                g.setColour (theme::raised.withAlpha (0.6f));
                g.fillRoundedRectangle (c, 2.5f);
                continue;
            }
            if (s.tie) c = c.withRight (c.getRight() + 4.0f); // runs into the next step
            g.setColour (accent.withAlpha (0.35f + 0.65f * (float) s.loudness / 150.0f).withMultipliedAlpha (s.chance < 100 ? 0.6f : 1.0f));
            g.fillRoundedRectangle (c, 2.5f);
            if (col == playing) { g.setColour (theme::text); g.drawRoundedRectangle (c, 2.5f, 1.2f); }
        }

        // The lane
        const auto l = juce::Rectangle<float> (x + 3.0f, (float) laneArea.getY() + 3.0f, w - 6.0f, (float) laneArea.getHeight() - 6.0f);
        g.setFont (theme::label (12.0f));
        switch (lane)
        {
            case Lane::loudness:
            {
                const auto h = l.getHeight() * (float) s.loudness / 150.0f;
                g.setColour (accent.withAlpha (s.notes != 0 ? 0.8f : 0.3f));
                g.fillRect (l.withTop (l.getBottom() - h));
                g.setColour (theme::dim.withAlpha (0.5f));
                g.fillRect (l.getX(), l.getBottom() - l.getHeight() * 100.0f / 150.0f, l.getWidth(), 1.0f); // as played
                break;
            }
            case Lane::octave:
            {
                const auto mid = l.getCentreY(), unit = l.getHeight() / 4.0f;
                g.setColour (theme::dim.withAlpha (0.5f));
                g.fillRect (l.getX(), mid, l.getWidth(), 1.0f);
                if (s.octave != 0)
                {
                    g.setColour (accent.withAlpha (s.notes != 0 ? 0.8f : 0.3f));
                    g.fillRect (juce::Rectangle<float> (l.getX(), mid, l.getWidth(), -unit * (float) s.octave).withHeight (unit * (float) std::abs (s.octave))
                                    .withY (s.octave > 0 ? mid - unit * (float) s.octave : mid));
                    g.setColour (theme::text);
                    g.drawText ((s.octave > 0 ? "+" : "") + juce::String (s.octave), l, s.octave > 0 ? juce::Justification::centredBottom : juce::Justification::centredTop);
                }
                break;
            }
            case Lane::chance:
            {
                const auto h = l.getHeight() * (float) s.chance / 100.0f;
                g.setColour (accent.withAlpha (s.notes != 0 ? 0.8f : 0.3f));
                g.fillRect (l.withTop (l.getBottom() - h));
                if (s.chance < 100) { g.setColour (theme::text); g.drawText (juce::String (s.chance) + "%", l, juce::Justification::centredTop); }
                break;
            }
        }

        // Ties
        const auto t = juce::Rectangle<float> (x + 3.0f, (float) ties.getY() + 2.0f, w - 6.0f, (float) ties.getHeight() - 4.0f);
        if (s.tie)
        {
            juce::Path arc;
            arc.startNewSubPath (t.getX() + t.getWidth() * 0.3f, t.getY() + 2.0f);
            arc.quadraticTo (t.getRight() + 3.0f, t.getBottom() + 2.0f, t.getRight() + w * 0.3f, t.getY() + 2.0f);
            g.setColour (accent);
            g.strokePath (arc, juce::PathStrokeType (2.0f));
        }
        else
        {
            g.setColour (theme::raised);
            g.fillEllipse (t.withSizeKeepingCentre (5.0f, 5.0f));
        }
        const auto sl = t.withY ((float) slides.getY() + 2.0f), ac = t.withY ((float) accents.getY() + 2.0f);
        g.setColour (s.slide ? accent : theme::raised);
        if (s.slide) g.drawLine (sl.getX() + sl.getWidth() * 0.3f, sl.getBottom() - 1.0f, sl.getRight() + w * 0.1f, sl.getY() + 1.0f, 2.0f);
        else         g.fillEllipse (sl.withSizeKeepingCentre (5.0f, 5.0f));
        g.setColour (s.accent ? accent : theme::raised);
        if (s.accent)
        {
            const auto a = ac.withSizeKeepingCentre (12.0f, 9.0f);
            juce::Path mark;
            mark.startNewSubPath (a.getTopLeft());
            mark.lineTo (a.getRight(), a.getCentreY());
            mark.lineTo (a.getBottomLeft());
            g.strokePath (mark, juce::PathStrokeType (2.0f));
        }
        else g.fillEllipse (ac.withSizeKeepingCentre (5.0f, 5.0f));
    }
}

//==============================================================================
void PatternGrid::mouseDown (const juce::MouseEvent& e)
{
    drag = Drag::none;
    if (! isDrawing()) return;
    const auto p = e.getPosition();
    for (int i = 0; i < 4; ++i)
        if (pageTab (i).contains (p) && i * perPage < arp.patternLength() && arp.patternLength() > perPage) { showPage (i); return; }
    for (int i = 0; i < 3; ++i)
        if (laneTab (i).contains (p)) { showLane ((Lane) i); return; }
    edit (p, true);
}

void PatternGrid::mouseDrag (const juce::MouseEvent& e)
{
    if (drag != Drag::none) edit (e.getPosition(), false);
}

void PatternGrid::edit (juce::Point<int> p, bool first)
{
    const auto col = columnAt (p.x);
    if (col < 0) return;
    auto s = arp.getStep (col);

    if (first)
    {
        if (grid.contains (p))
        {
            drag = Drag::notes;
            const auto row = juce::jlimit (0, Arpeggiator::rows - 1, (grid.getBottom() - 1 - p.y) * Arpeggiator::rows / juce::jmax (1, grid.getHeight()));
            paintOn = (s.notes >> row & 1) == 0;
        }
        else if (laneArea.contains (p)) drag = Drag::lane;
        else if (ties.contains (p)) { drag = Drag::ties; paintOn = ! s.tie; }
        else if (slides.contains (p)) { drag = Drag::slides; paintOn = ! s.slide; }
        else if (accents.contains (p)) { drag = Drag::accents; paintOn = ! s.accent; }
        else return;
    }

    switch (drag)
    {
        case Drag::notes:
        {
            const auto row = juce::jlimit (0, Arpeggiator::rows - 1, (grid.getBottom() - 1 - p.y) * Arpeggiator::rows / juce::jmax (1, grid.getHeight()));
            s.notes = paintOn ? s.notes | 1 << row : s.notes & ~(1 << row);
            break;
        }
        case Drag::ties: s.tie = paintOn; break;
        case Drag::slides: s.slide = paintOn; break;
        case Drag::accents: s.accent = paintOn; break;
        case Drag::lane:
        {
            const auto v = juce::jlimit (0.0f, 1.0f, (float) (laneArea.getBottom() - p.y) / (float) laneArea.getHeight());
            if (lane == Lane::loudness) s.loudness = juce::jlimit (10, 150, juce::roundToInt (v * 150.0f / 5.0f) * 5);
            if (lane == Lane::chance)   s.chance = juce::roundToInt (v * 100.0f / 5.0f) * 5;
            if (lane == Lane::octave)   s.octave = juce::jlimit (-2, 2, juce::roundToInt ((v - 0.5f) * 4.0f));
            break;
        }
        case Drag::none: return;
    }
    arp.setStep (col, s);
    repaint();
}

} // namespace ek
