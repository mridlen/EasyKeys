#pragma once

#include <algorithm>
#include <optional>
#include <vector>

namespace ek
{

/** Works out a tempo from taps: a line through all of them, so that the more there are the closer it comes. A tap that
    is out of place is left out, and a missed one is allowed for. Times are in milliseconds. */
class TapTempo
{
public:
    /** Returns how many taps there have been in a row. A pause starts again, and so does another tempo. */
    int tap (double when);
    void clear() { taps.clear(); fit.reset(); }
    int count() const noexcept { return (int) taps.size(); }
    double lastTap() const noexcept { return taps.empty() ? -1.0e12 : taps.back(); }
    /** Whether another tap at this time would still belong to the same row. */
    bool goesOn (double now) const noexcept { return ! taps.empty() && now - taps.back() <= pause(); }

    struct Fit { double bpm, firstBeat; int used; }; // firstBeat: when the first tap should have been
    const std::optional<Fit>& found() const noexcept { return fit; } // from the third tap

private:
    double pause() const noexcept { return fit ? std::max (2000.0, 2.6 * 60000.0 / fit->bpm) : 2000.0; }
    static std::optional<Fit> through (const std::vector<double>&);
    bool hasNewTempo() const;

    static constexpr size_t most = 512;
    std::vector<double> taps;
    std::optional<Fit> fit;
};

} // namespace ek
