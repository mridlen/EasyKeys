#pragma once

#include "Theme.h"
#include "../effects/Sequencer.h"

namespace ek
{

/** Where the sequencer's patterns are drawn: a column for each step, and a row for each drum or note. Below them how loud
    and how likely each is, and which steps are accented or slide into the next. A tap puts a note in or takes it out;
    dragging on paints drums, and makes a note longer. */
class SequencerGrid final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    SequencerGrid (Sequencer&, juce::Colour accent);
    ~SequencerGrid() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    static constexpr int perPage = 16;
    enum class Lane { loudness, chance };
    void showLane (Lane l) { lane = l; repaint(); }
    void showPage (int);
    int page() const noexcept { return firstStep / perPage; }
    void scrollTo (int lowestNote); // for notes; drums are all on show
    /** The middle of a cell, for tests. */
    juce::Point<int> middleOf (int step, int note) const;
    juce::Rectangle<int> patternTab (int i) const;
    void showMenu();
    juce::TextButton& keyboardButton() { return keyboard; } // for tests
    juce::TextButton& transposeButton (bool isUp) { return isUp ? higherKey : lowerKey; } // for tests

private:
    void timerCallback() override;
    void layOut();
    void learnRows();                                 // from the instrument
    int rowOf (int note) const;                       // -1 if it isn't on show
    int noteAtRow (int row) const { return rowNotes[(size_t) row]; }
    int stepAt (int x, bool clamped = false) const;   // -1 past the pattern's end
    int rowAt (int y) const;
    juce::Rectangle<float> cell (int step, int row) const;
    juce::Rectangle<int> pageTab (int i) const;
    juce::Rectangle<int> laneTab (int i) const;
    void setLane (juce::Point<int>);
    void hear (int note, int velocity);
    int shown() const noexcept { return seq.pattern(); } // the pattern that is drawn in

    Sequencer& seq;
    juce::Colour accent;
    juce::TextButton play { "Play" }, record { "Record" }, keyboard { "Keyboard: On" }, menu { "Patterns..." }, fewer { "-" }, more { "+" }, lowerKey { "-" }, higherKey { "+" }, key, up, down;
    std::vector<int> rowNotes; // lowest first
    bool isDrums = false;
    int lowest = 48, focus = -1, firstStep = 0;
    Lane lane = Lane::loudness;
    juce::Rectangle<int> bar, labels, grid, laneArea, slides, accents;

    enum class Drag { none, paint, erase, note, slides, accents, lane } drag = Drag::none;
    bool flagOn = false, wasThere = false, hasMoved = false;
    int dragStep = 0, dragNote = 0, lastPattern = -1;
    juce::uint32 lastChanges = 0;
    int lastStep = -2, lastPlaying = -1;
    bool lastRuns = false, lastRecords = false, lastOn = false;
};

} // namespace ek
