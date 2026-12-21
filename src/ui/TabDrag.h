#pragma once

#include <juce_gui_extra/juce_gui_extra.h>
#include <algorithm>
#include <vector>

namespace ek
{

/** Picking up a row of equally wide tabs and putting them down somewhere else in the row, as the
    sound and layout bars do. It only keeps count; the bar draws the tabs where this says and does
    the moving when they are let go.

    The tabs that are carried (one, or a linked sound's ranges) travel together under the pointer,
    and the others close up around the gap where they would land. */
class TabDrag
{
public:
    /** On pressing a tab. `carried` are the indices of the tabs that would move, `count` how many
        there are in all, and `x` where the pointer is in the row; tab i starts at origin + i * step. */
    void press (std::vector<int> carried, int count, float x, int origin, int step)
    {
        tabs = std::move (carried);
        pressed = carrying = false;
        if (tabs.empty()) return;
        std::sort (tabs.begin(), tabs.end());
        all = count; first = origin; width = juce::jmax (1, step);
        grab = x - (float) (first + tabs.front() * width);
        at = x;
        pressed = true;
    }

    void pickUp()               { carrying = pressed; }
    void moveTo (float x)       { at = x; }
    void release()              { pressed = carrying = false; }
    bool isPressed() const      { return pressed; }
    bool isCarrying() const     { return carrying; }
    bool carries (int i) const  { return carrying && std::find (tabs.begin(), tabs.end(), i) != tabs.end(); }

    /** Where they would land, counted among the tabs that don't move (see Keysplit::movePart). */
    int place() const
    {
        const auto others = all - (int) tabs.size();
        return juce::jlimit (0, others, juce::roundToInt ((left() - (float) first) / (float) width));
    }

    /** Where they were picked up from, counted the same way. */
    int startPlace() const { return tabs.empty() ? 0 : tabs.front(); }

    /** The slot that tab i is drawn in while carrying (for a carried one, where it would land). */
    int slotOf (int i) const
    {
        if (! carrying) return i;
        const auto p = place();
        if (const auto it = std::find (tabs.begin(), tabs.end(), i); it != tabs.end()) return p + (int) (it - tabs.begin());
        const auto before = (int) std::count_if (tabs.begin(), tabs.end(), [i] (int t) { return t < i; });
        const auto amongOthers = i - before;
        return amongOthers < p ? amongOthers : amongOthers + (int) tabs.size();
    }

    /** Where a carried tab is drawn: under the pointer, as it was picked up. */
    float carriedX (int i) const
    {
        const auto it = std::find (tabs.begin(), tabs.end(), i);
        return left() + (float) ((it - tabs.begin()) * width);
    }

private:
    float left() const { return at - grab; }

    std::vector<int> tabs;
    int all = 0, first = 0, width = 1;
    float grab = 0.0f, at = 0.0f;
    bool pressed = false, carrying = false;
};

} // namespace ek
