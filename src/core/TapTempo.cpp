#include "TapTempo.h"
#include <cmath>

namespace ek
{

static double middleOf (std::vector<double> v)
{
    const auto half = v.begin() + (std::ptrdiff_t) (v.size() / 2);
    std::nth_element (v.begin(), half, v.end());
    return *half;
}

int TapTempo::tap (double when)
{
    if (! goesOn (when) || when < taps.back()) clear();
    if (taps.size() == most) taps.erase (taps.begin());
    taps.push_back (when);
    if (hasNewTempo()) taps.erase (taps.begin(), taps.end() - 4);
    fit = through (taps);
    return count();
}

/** The last four are even among themselves, but not at the tempo of those before. */
bool TapTempo::hasNewTempo() const
{
    if (! fit || taps.size() < 7) return false;
    const auto* last = taps.data() + taps.size() - 4;
    const auto each = (last[3] - last[0]) / 3.0, before = 60000.0 / fit->bpm;
    for (int i = 0; i < 3; ++i) if (std::abs (last[i + 1] - last[i] - each) > 0.08 * each) return false;
    const auto ratio = each / before;
    return std::abs (ratio - std::max (1.0, std::round (ratio))) > 0.1; // every second beat, say, is the same tempo
}

std::optional<TapTempo::Fit> TapTempo::through (const std::vector<double>& t)
{
    if (t.size() < 3) return {};
    std::vector<double> gaps;
    for (size_t i = 1; i < t.size(); ++i) gaps.push_back (t[i] - t[i - 1]);
    const auto usual = middleOf (gaps);
    if (usual < 100.0) return {};

    // Which beat each tap is on, counted from the last good one. The first may itself be out of place, so the next two
    // are tried as well.
    struct On { double beat, time; };
    std::vector<On> on;
    for (size_t from = 0; from + 1 < t.size() && from < 3; ++from)
    {
        std::vector<On> tried { { 0.0, t[from] } };
        for (auto i = from + 1; i < t.size(); ++i)
        {
            const auto beats = (t[i] - tried.back().time) / usual, whole = std::round (beats);
            if (whole >= 1.0 && std::abs (beats - whole) < 0.25) tried.push_back ({ tried.back().beat + whole, t[i] });
        }
        if (tried.size() > on.size()) on = std::move (tried);
    }

    double start = 0.0, each = usual;
    const auto line = [&]
    {
        if (on.size() < 3) return false;
        double b = 0.0, x = 0.0, bb = 0.0, bx = 0.0;
        for (const auto& o : on) { b += o.beat; x += o.time - on[0].time; }
        b /= (double) on.size(); x /= (double) on.size();
        for (const auto& o : on) { bb += (o.beat - b) * (o.beat - b); bx += (o.beat - b) * (o.time - on[0].time - x); }
        each = bx / bb;
        start = on[0].time + x - b * each;
        return each > 0.0;
    };
    if (! line()) return {};

    // Again without those that lie far off it, compared with the others
    if (on.size() >= 5)
    {
        std::vector<double> off;
        for (const auto& o : on) off.push_back (std::abs (o.time - start - o.beat * each));
        const auto far = std::max (0.06 * each, 4.0 * middleOf (off));
        auto good = on;
        good.erase (std::remove_if (good.begin(), good.end(), [&] (const On& o) { return std::abs (o.time - start - o.beat * each) > far; }), good.end());
        if (good.size() >= 4 && good.size() < on.size())
        {
            on = std::move (good);
            if (! line()) return {};
        }
    }
    return Fit { 60000.0 / each, start, (int) on.size() };
}

} // namespace ek
