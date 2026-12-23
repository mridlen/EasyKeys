#pragma once

#include "PolyModule.h"
#include <map>
#include <mutex>
#include <string>

namespace ek::parts
{

inline constexpr float pi = juce::MathConstants<float>::pi, twoPi = juce::MathConstants<float>::twoPi;

/** Which key a voice plays, and since when. */
struct KeyVoice
{
    int key = -1;
    bool sounds = false, held = false, fresh = true;
    float velocity = 0, note = 60, goal = 60, age = 0;
    juce::int64 since = 0;
};

/** Hands out voices: many at once, or one that goes back to the key before when the last is let go. */
template <typename Voice, int size>
class Pool
{
public:
    enum Mode { many, one, smooth }; // one that starts again with each key, and one that only does after a gap
    std::array<Voice, (size_t) size> voices;

    void clear() { for (auto& v : voices) v = {}; numDown = 0; clock = 0; last = -1.0f; }

    /** The voice for a key that goes down, set up but for what is the synth's own; null if one that sounds goes on with it. */
    Voice* press (int key, float velocity, int mode, bool glides, int most = size)
    {
        const auto from = last;
        last = (float) key;
        if (mode != many)
        {
            forget (key);
            if (numDown == (int) down.size()) forget (down[0]);
            const auto joins = numDown > 0;
            down[(size_t) numDown++] = key;
            auto& v = voices[0];
            for (auto& x : voices) if (&x != &v) x.held = false;
            const auto goesOn = v.sounds;
            v.goal = (float) key; v.key = key;
            if (joins && v.held && mode == smooth) return nullptr;
            const auto at = glides && goesOn ? v.note : glides && from >= 0.0f ? from : (float) key;
            begin (v, key, velocity, at, goesOn);
            return &v;
        }
        Voice* v = nullptr;
        for (auto& x : voices) if (x.sounds && x.key == key) { v = &x; break; }
        if (v == nullptr) for (int i = 0; i < most; ++i) if (! voices[(size_t) i].sounds) { v = &voices[(size_t) i]; break; }
        if (v == nullptr) { v = &voices[0]; for (int i = 1; i < most; ++i) if (auto& x = voices[(size_t) i]; x.held != v->held ? ! x.held : x.since < v->since) v = &x; }
        begin (*v, key, velocity, glides && from >= 0.0f ? from : (float) key, v->sounds);
        return v;
    }
    void letGo (int key, int mode)
    {
        if (mode != many)
        {
            forget (key);
            if (numDown > 0) { voices[0].key = down[(size_t) numDown - 1]; voices[0].goal = last = (float) voices[0].key; }
            else for (auto& v : voices) v.held = false;
            return;
        }
        numDown = 0;
        for (auto& v : voices) if (v.key == key) v.held = false;
    }

private:
    void begin (Voice& v, int key, float velocity, float from, bool goesOn)
    {
        v.key = key; v.velocity = velocity; v.goal = (float) key; v.note = from;
        v.fresh = ! goesOn; v.sounds = v.held = true; v.since = ++clock; v.age = 0;
    }
    void forget (int key)
    {
        for (int i = 0; i < numDown; ++i)
            if (down[(size_t) i] == key) { for (int j = i; j + 1 < numDown; ++j) down[(size_t) j] = down[(size_t) j + 1]; --numDown; return; }
    }
    std::array<int, 32> down {};
    int numDown = 0;
    juce::int64 clock = 0;
    float last = -1.0f;
};

/** Attack, decay, sustain and release, which bend as those of analog synths do; it may go round for as long as the key is held. */
struct Contour
{
    float level = 0; int stage = 3; // rising, falling, held, let go
    void strike() { stage = 0; }
    /** Times in milliseconds; for a piece of so many seconds. */
    float next (float a, float d, float s, float r, bool held, bool round, float seconds)
    {
        if (! held) stage = 3; else if (stage == 3) stage = 1;
        if (stage == 0)
        {
            level = 1.25f - (1.25f - level) * std::exp (-seconds * 1609.0f / juce::jmax (0.5f, a));
            if (level >= 1.0f) { level = 1.0f; stage = 1; }
        }
        else if (stage == 1)
        {
            level += (s - level) * (1.0f - std::exp (-seconds * 4000.0f / juce::jmax (1.0f, d)));
            if (std::abs (level - s) < 0.002f) { if (round) stage = 0; else { level = s; stage = 2; } }
        }
        else if (stage == 2) { level += (s - level) * (1.0f - std::exp (-seconds / 0.01f)); if (round) stage = 0; }
        else level *= std::exp (-seconds * 5000.0f / juce::jmax (1.0f, r));
        return level;
    }
    bool isOver() const { return stage == 3 && level < 2.0e-5f; }
};

inline juce::StringArray slowWaves() { return { "Sine", "Triangle", "Saw up", "Saw down", "Square", "Chance", "Smooth chance" }; }
/** A slow wave. `chance` is asked for a new number from -1 to 1 at each turn. */
struct Slow
{
    float turn = 0, now = 0, before = 0;
    template <typename Chance> float next (int shape, float step, Chance&& chance)
    {
        turn += step;
        if (turn >= 1.0f) { turn -= std::floor (turn); before = now; now = chance(); }
        switch (shape)
        {
            case 0: return std::sin (twoPi * turn);
            case 1: return turn < 0.25f ? 4.0f * turn : turn < 0.75f ? 2.0f - 4.0f * turn : 4.0f * turn - 4.0f;
            case 2: return 2.0f * turn - 1.0f;
            case 3: return 1.0f - 2.0f * turn;
            case 4: return turn < 0.5f ? 1.0f : -1.0f;
            case 5: return now;
            default: return before + (now - before) * (0.5f - 0.5f * std::cos (pi * turn));
        }
    }
};

/** What is added at a corner of a wave so that it doesn't fold back; t from 0 to 1, d how far it moves with each sample. */
inline float corner (float t, float d)
{
    if (t < d) { const auto q = t / d; return q + q - q * q - 1.0f; }
    if (t > 1.0f - d) { const auto q = (t - 1.0f) / d; return q * q + q + q + 1.0f; }
    return 0.0f;
}
inline float saw (float t, float d) { return 2.0f * t - 1.0f - corner (t, d); }
inline float pulse (float t, float d, float width)
{
    auto t2 = t + 1.0f - width; if (t2 >= 1.0f) t2 -= 1.0f;
    return (t < width ? 1.0f : -1.0f) + corner (t, d) - corner (t2, d) + (1.0f - 2.0f * width);
}

/** Two poles, solved together, so that it is in tune and stable however it is set. */
struct Filter
{
    float b = 0, l = 0;
    struct Out { float low, band, high; };
    Out run (float x, float k, float q) // k = tan (pi f / rate), q from 2 (none) to 0 (rings for ever)
    {
        const auto high = (x - (q + k) * b - l) / (1.0f + k * (k + q)), band = k * high + b, low = k * band + l;
        b = k * high + band; l = k * band + low;
        return { low, band, high };
    }
};
inline float tuned (float hz, float rate) { return std::tan (pi * juce::jlimit (8.0f, 0.44f * rate, hz) / rate); }

/** Takes two samples and gives one, without what would fold back. */
class Halver
{
public:
    Halver()
    {
        for (int i = 0; i < taps; ++i)
        {
            const auto x = (float) (i - taps / 2), w = 0.42f + 0.5f * std::cos (twoPi * x / (float) (taps + 1)) + 0.08f * std::cos (2.0f * twoPi * x / (float) (taps + 1));
            kernel[(size_t) i] = (x == 0.0f ? 0.46f : std::sin (0.46f * pi * x) / (pi * x)) * w;
        }
        auto sum = 0.0f; for (auto k : kernel) sum += k;
        for (auto& k : kernel) k /= sum;
    }
    void clear() { past.fill (0.0f); at = 0; }
    float next (float a, float b)
    {
        at = (at + 2) & 63;
        past[(size_t) ((at - 1) & 63)] = a; past[(size_t) at] = b;
        auto sum = 0.0f;
        for (int t = 0; t < taps; ++t) sum += kernel[(size_t) t] * past[(size_t) ((at - t) & 63)];
        return sum;
    }
private:
    static constexpr int taps = 31;
    std::array<float, (size_t) taps> kernel;
    std::array<float, 64> past {};
    int at = 0;
};

/** Goes up at once and comes down slowly beyond a limit: keeps many voices from being too much. */
inline float gently (float x) { const auto a = std::abs (x); return a < 0.6f ? x : (x > 0 ? 1.0f : -1.0f) * (0.6f + 0.9f * std::tanh ((a - 0.6f) / 0.9f)); }

/** Numbered names, as "1 wave" "1w", kept for good as settings point to them. */
inline const char* idOf (const char* start, int n)
{
    static std::mutex mutex; const std::lock_guard<std::mutex> lock (mutex);
    static std::map<std::string, std::string> all;
    const auto s = std::string (start) + std::to_string (n);
    return all.emplace (s, s).first->second.c_str();
}

} // namespace ek::parts
