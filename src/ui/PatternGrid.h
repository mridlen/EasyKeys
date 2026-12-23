#pragma once

#include "Theme.h"
#include "../effects/Arpeggiator.h"

namespace ek
{

/** The arpeggiator's picture, or, for "My pattern", the grid where the player draws it: a column
    for each step, a row for each held note, lowest at the bottom, and below them how loud, how
    high and how likely each step is, whether it is tied into the next or slides there, and whether it is accented. */
class PatternGrid final : public juce::Component, private juce::Timer
{
public:
    PatternGrid (Arpeggiator&, juce::Colour accent);
    ~PatternGrid() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;

    enum class Lane { loudness, octave, chance };
    void showPage (int);
    void showLane (Lane l) { lane = l; repaint(); }
    int page() const noexcept { return firstStep / perPage; }

    static constexpr int perPage = 16;

private:
    void timerCallback() override;
    bool isDrawing() const;
    void layOut();
    void edit (juce::Point<int>, bool first);
    int columnAt (int x) const; // -1 outside
    juce::Rectangle<float> cell (int column, int row) const;
    juce::Rectangle<int> pageTab (int i) const;
    juce::Rectangle<int> laneTab (int i) const;

    Arpeggiator& arp;
    juce::Colour accent;
    juce::TextButton startFrom { "Start from..." }, fewer { "-" }, more { "+" }, drawOwn { "Draw my own" };
    int firstStep = 0;
    Lane lane = Lane::loudness;

    // Where things are, from layOut
    juce::Rectangle<int> bar, grid, laneArea, ties, slides, accents, labels;

    // What a drag does: paints notes, ties, slides or accents on or off, or sets the lane
    enum class Drag { none, notes, ties, slides, accents, lane } drag = Drag::none;
    bool paintOn = false;

    juce::uint32 lastChanges = 0;
    int lastShown = -2;
};

} // namespace ek
