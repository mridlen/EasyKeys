#pragma once

#include <cmath>

namespace ek
{

/** Which beats and steps are still to be played at the start of a block. A step sounds on the first sample that isn't
    before it, so one that falls between the last sample of a block and the first of the next belongs to the next, though
    it is a fraction of a sample in the past by then. Audio thread. */
class StepsDue
{
public:
    static constexpr double near = 0.05; // beats. A clock that follows another may be off by less without having jumped.

    /** What is later than this is due, for a block that starts at this beat. After a jump, what fell just before it is too. */
    double after (double beat, double beatsPerSample) const noexcept
    {
        const auto from = isContinuous (beat, beatsPerSample) ? last : beat - beatsPerSample;
        return from + 1.0e-6 * beatsPerSample; // rounding, as where the samples of steps are worked out
    }
    void played (double beat, int samples, double beatsPerSample) noexcept
    {
        const auto end = beat + (samples - 1) * beatsPerSample;
        last = isContinuous (beat, beatsPerSample) ? std::fmax (last, end) : end;
    }

private:
    bool isContinuous (double beat, double beatsPerSample) const noexcept { return std::abs (beat - beatsPerSample - last) < near; }
    double last = -1.0e12; // the beat of the last sample there was
};

} // namespace ek
