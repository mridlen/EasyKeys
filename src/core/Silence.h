#pragma once

namespace ek
{

/** How many samples it has been silent for. It stops counting where it no longer matters: an int that goes on is below zero after
    half a day, and an instrument that thinks it has just sounded works at full cost, silent, until the next note. */
class Silence
{
public:
    static constexpr int most = 1 << 30;
    constexpr Silence (int n = 0) noexcept : samples (n > most ? most : n) {}
    constexpr operator int() const noexcept { return samples; }
    constexpr Silence& operator+= (int n) noexcept { return *this = Silence (samples + (n > most ? most : n)); }
    constexpr Silence& operator++() noexcept { return *this += 1; }

private:
    int samples;
};
static_assert ((int) (Silence (Silence::most) += 4096) == Silence::most && (int) ++Silence (Silence::most) == Silence::most);

} // namespace ek
