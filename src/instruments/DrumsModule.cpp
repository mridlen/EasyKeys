#include "Later.h"
#include "PolyModule.h"
#include "../effects/EffectTools.h"

namespace ek
{
namespace
{
using tools::twoPi;

/** What there is to hit. Both machines have the same, each in its own manner. */
enum Piece { kick, snare, clap, rim, closedHat, openHat, ride, crash, lowTom, midTom, highTom, lowConga, highConga, cowbell, shaker, claves, numPieces };

struct PieceInfo { const char *id, *name, *colour; int key; float pan; };
constexpr PieceInfo pieces[numPieces] {
    { "kick", "Bass drum", "Click", 36, 0.0f },       { "snare", "Snare", "Tone", 38, 0.05f },
    { "clap", "Clap", "Tone", 39, -0.1f },            { "rim", "Rim", "Tone", 37, 0.25f },
    { "closedHat", "Closed hat", "Bright", 42, 0.35f }, { "openHat", "Open hat", "Bright", 46, 0.35f },
    { "ride", "Ride", "Bell", 51, -0.45f },           { "crash", "Crash", "Bright", 49, 0.55f },
    { "lowTom", "Low tom", "Attack", 41, -0.5f },     { "midTom", "Mid tom", "Attack", 45, -0.1f },
    { "highTom", "High tom", "Attack", 48, 0.4f },    { "lowConga", "Low conga", "Slap", 64, -0.35f },
    { "highConga", "High conga", "Slap", 63, -0.2f }, { "cowbell", "Cowbell", "Bright", 56, 0.3f },
    { "shaker", "Shaker", "Bright", 70, -0.4f },      { "claves", "Claves", "Knock", 75, 0.5f } };

struct Struck { Piece piece; int semitones; float shorter = 1.0f; };

/** Which drum a key is, and how far from its usual pitch: as General MIDI has them, and the same again beyond. */
Struck struckBy (int key)
{
    if (key < 35 || key > 81) key = 36 + key % 12;
    static constexpr Struck keys[47] {
        { kick, -3 }, { kick, 0 }, { rim, 0 }, { snare, 0 }, { clap, 0 }, { snare, 3 }, { lowTom, 0 }, { closedHat, 0 }, { lowTom, 3 }, { closedHat, -2, 0.6f }, // 35 to 44
        { midTom, 0 }, { openHat, 0 }, { midTom, 3 }, { highTom, 0 }, { crash, 0 }, { highTom, 4 }, { ride, 0 }, { crash, -5 }, { ride, 7 }, { shaker, 5 },         // to 54
        { crash, 6, 0.6f }, { cowbell, 0 }, { crash, 3 }, { cowbell, -9 }, { ride, 3 }, { highConga, 8 }, { highConga, 4 }, { highConga, 1, 0.4f }, { highConga, 0 }, { lowConga, 0 }, // to 64
        { highTom, 9 }, { highTom, 6 }, { cowbell, 12 }, { cowbell, 7 }, { shaker, -5 }, { shaker, 0 }, { claves, 9, 1.5f }, { claves, 7, 4.0f }, { rim, -3 }, { rim, -5, 2.0f }, // to 74
        { claves, 0 }, { claves, -5 }, { claves, -10 }, { lowConga, 5, 0.6f }, { lowConga, 2 }, { cowbell, 17, 0.4f }, { cowbell, 17, 1.6f } };                                    // to 81
    return keys[(size_t) (key - 35)];
}

/** A filter of two poles that gives low, band and high at once. */
struct Svf
{
    float a = 0, b = 0, c = 0, k = 1, z1 = 0, z2 = 0, low = 0, band = 0, high = 0;
    void set (float hz, float q, float rate)
    {
        const auto g = std::tan (0.5f * twoPi * juce::jlimit (10.0f, rate * 0.45f, hz) / rate);
        k = 1.0f / q;
        a = 1.0f / (1.0f + g * (g + k));
        b = g * a;
        c = g * b;
        z1 = z2 = 0.0f;
    }
    void put (float x)
    {
        const auto v3 = x - z2;
        band = a * z1 + b * v3;
        low = z2 + b * z1 + c * v3;
        z1 = 2.0f * band - z1;
        z2 = 2.0f * low - z2;
        high = x - k * band - low;
    }
};

float corner (float p, float dt) // rounds the edge of a square, so that it has no overtones past what there is room for
{
    if (p < dt) { const auto t = p / dt; return t + t - t * t - 1.0f; }
    if (p > 1.0f - dt) { const auto t = (p - 1.0f) / dt; return t * t + t + t + 1.0f; }
    return 0.0f;
}
float square (float p, float dt) { return (p < 0.5f ? 1.0f : -1.0f) + corner (p, dt) - corner (p < 0.5f ? p + 0.5f : p - 0.5f, dt); }
float triangle (float p) { return p < 0.25f ? 4.0f * p : p < 0.75f ? 2.0f - 4.0f * p : 4.0f * p - 4.0f; }

/** A drum machine whose sounds are all worked out as they are hit: `analog` in the manner of the first ones made of circuits
    that ring, with a long low bass drum and metal made of six square waves; otherwise in that of the next ones, with a
    bass drum that drops and cymbals that are dense and a little rough. Written from what is generally known of how such
    circuits work; nothing of a machine is copied or sampled. */
class Drums final : public PolyModule
{
public:
    explicit Drums (bool isAnalog)
        : PolyModule (isAnalog ? ModuleInfo { "drums-analog", "Analog Drums", "A drum machine of circuits that ring: low, round and dry", 0xffff7a45, true, "Drums" }
                               : ModuleInfo { "drums-punch", "Punch Drums", "A drum machine with a kick that drops, snap and dense metal", 0xffe8c547, true, "Drums" }),
          analog (isAnalog)
    {
        for (int i = 0; i < numPieces; ++i)
        {
            const auto& p = pieces[i];
            const juce::String id (p.id), name (p.name);
            auto& s = set[(size_t) i];
            s.tune = &add (Param::linear (id + "Tune", name + " tune", -12.0f, 12.0f, 0.0f, "st", 1));
            s.decay = &add (Param::percent (id + "Decay", name + " decay", 0.5f));
            s.colour = &add (Param::percent (id + "Colour", name + " " + juce::String (p.colour).toLowerCase(), 0.5f));
            s.level = &add (Param::percent (id + "Level", name + " level", 0.75f));
        }
        drop = &add (Param::percent ("kickDrop", "Bass drum drop", 0.5f));
        snap = &add (Param::percent ("snareSnap", "Snare wires", 0.5f));
        tuneAll = &add (Param::linear ("tuneAll", "Tune all", -12.0f, 12.0f, 0.0f, "st", 1));
        decayAll = &add (Param::linear ("decayAll", "Decay all", -100.0f, 100.0f, 0.0f, "%"));
        accent = &add (Param::percent ("accent", "Accent", 0.6f));
        width = &add (Param::percent ("width", "Width", 0.4f));
        drive = &add (Param::percent ("drive", "Drive", 0.0f));
        volume = &add (Param::linear ("volume", "Volume", -24.0f, 12.0f, 0.0f, "dB", 1));
    }

    std::vector<int> drumKeys() const override
    {
        std::vector<int> keys;
        for (const auto& p : pieces) keys.push_back (p.key);
        return keys;
    }
    juce::String keyName (int key) const override
    {
        const auto s = struckBy (key);
        const auto& p = pieces[s.piece];
        return p.key == key ? juce::String (p.name) : p.name + juce::String (s.semitones > 0 ? " +" : " ") + juce::String (s.semitones);
    }

    std::vector<Page> panel() override
    {
        const auto knobs = [] (Piece i, const char* more = nullptr, const char* moreName = nullptr)
        {
            const auto& p = pieces[i];
            const juce::String id (p.id);
            std::vector<Control> line { { id + "Tune", "Tune" }, { id + "Decay", "Decay" }, { id + "Colour", p.colour } };
            if (more != nullptr) line.push_back ({ more, moreName });
            line.push_back ({ id + "Level", "Level" });
            return Section { p.name, more != nullptr ? 1.25f : 1.0f, { line } };
        };
        return { { "Drums", { { knobs (kick, "kickDrop", "Drop"), knobs (snare, "snareSnap", "Wires") },
                              { knobs (clap), knobs (rim) },
                              { { "The whole kit", 1.0f, { { { "tuneAll", "Tune" }, { "decayAll", "Decay" }, { "accent", "Accent" }, { "width", "Width" }, { "drive", "Drive" }, { "volume", "Volume" } } } } } } },
                 { "Metal", { { knobs (closedHat), knobs (openHat) }, { knobs (ride), knobs (crash) }, { knobs (cowbell), knobs (shaker) } } },
                 { "Toms", { { knobs (lowTom), knobs (midTom), knobs (highTom) }, { knobs (lowConga), knobs (highConga), knobs (claves) } } } };
    }

    bool isBusy() const noexcept override { return std::any_of (voices.begin(), voices.end(), [] (const Voice& v) { return v.on; }); } // a long bass drum rings on without its key

private:
    struct Controls { Param *tune, *decay, *colour, *level; };
    struct Voice
    {
        bool on = false;
        Piece piece = kick;
        int age = 0;
        float env = 0, envK = 0, env2 = 0, env2K = 0, fall = 0, fallK = 0, fallBy = 0, click = 0, clickK = 0, fade = 1, fadeK = 1;
        std::array<float, 6> phase {}, step {};
        Svf one, two;
        float colour = 0, more = 0, left = 0, right = 0, hold = 0;
        int counter = 0;
    };

    void ready() override {}
    void silence() override { for (auto& v : voices) v.on = false; seed = 5; }
    void letGo (int) override {} // a drum rings for as long as it rings

    float falling (float seconds) const { return std::exp (-6.9078f / (juce::jmax (0.0005f, seconds) * rate)); } // to a thousandth in that time

    void end (Piece p, float seconds) // quickly, but without a click
    {
        for (auto& v : voices) if (v.on && v.piece == p && v.fadeK >= 1.0f) v.fadeK = falling (seconds);
    }

    void press_ (int key, float velocity) override
    {
        const auto struck = struckBy (key);
        const auto p = struck.piece;
        end (p, 0.006f);
        if (p == closedHat || p == openHat) { end (closedHat, 0.02f); end (openHat, 0.02f); } // one pair of hats

        // A place that is free, or else the one that has been fading for longest
        auto* v = &voices[0];
        for (auto& x : voices)
        {
            if (! x.on) { v = &x; break; }
            if (x.fadeK < 1.0f && (v->fadeK >= 1.0f || x.fade < v->fade)) v = &x;
        }
        *v = {};
        v->on = true;
        v->piece = p;

        const auto& s = set[(size_t) p];
        const auto up = s.tune->natural() + tuneAll->natural() + (float) struck.semitones;
        const auto pitch = std::exp2 (up / 12.0f);
        const auto d = s.decay->get() + 0.005f * decayAll->natural();
        const auto longer = [&] (float usual, float range = 4.0f) { return usual * struck.shorter * std::pow (range, 2.0f * juce::jlimit (-0.25f, 1.25f, d) - 1.0f); };
        const auto c = v->colour = s.colour->get();
        const auto hard = juce::jlimit (0.0f, 1.0f, velocity);
        const auto a = accent->get();
        auto loud = (1.0f - a) * 0.8f + a * (0.1f + 0.95f * hard * std::sqrt (hard));
        loud *= s.level->get() * s.level->get() * 1.78f; // three quarters of the way is where it belongs

        const auto tones = [&] (std::initializer_list<float> hz) { size_t i = 0; for (auto f : hz) v->step[i++] = juce::jmin (0.45f, f * pitch / rate); };
        const auto bright = std::exp2 ((c - 0.5f) * 2.0f);
        v->env = v->env2 = v->fall = v->click = 1.0f;
        float gainOf = 1.0f;
        switch (p)
        {
            case kick:
                tones ({ analog ? 49.0f : 51.0f });
                v->envK = falling (longer (analog ? 0.9f : 0.45f, analog ? 5.0f : 4.0f));
                v->fallBy = analog ? drop->get() * 2.4f : 0.6f + drop->get() * 6.5f;
                v->fallK = falling (analog ? 0.035f : 0.07f + 0.09f * drop->get());
                v->env2K = falling (analog ? 0.25f : 0.05f);
                v->clickK = falling (analog ? 0.006f : 0.012f);
                v->one.set (analog ? 1800.0f : 3800.0f * bright, 0.7f, rate);
                gainOf = analog ? 0.95f : 0.9f;
                break;
            case snare:
                if (analog) tones ({ 178.0f, 331.0f }); else tones ({ 186.0f, 279.0f });
                v->envK = falling (longer (analog ? 0.2f : 0.17f, 2.5f));
                v->env2K = falling (longer (analog ? 0.22f : 0.28f, 3.5f));
                v->more = snap->get();
                v->fallBy = analog ? 0.12f : 0.75f;
                v->fallK = falling (analog ? 0.03f : 0.045f);
                v->clickK = falling (0.008f);
                v->one.set (analog ? 1100.0f : 750.0f, 0.7f, rate);
                v->two.set ((analog ? 7000.0f : 8500.0f) * bright, 0.7f, rate);
                gainOf = 0.82f;
                break;
            case clap:
                v->envK = falling (longer (analog ? 0.32f : 0.24f));
                v->env2K = falling (0.03f);
                v->one.set ((analog ? 1050.0f : 1250.0f) * bright * pitch, analog ? 1.6f : 1.1f, rate);
                v->two.set (500.0f, 0.7f, rate);
                gainOf = analog ? 1.15f : 0.95f;
                break;
            case rim:
                if (analog) tones ({ 455.0f, 1667.0f }); else tones ({ 225.0f, 512.0f, 960.0f });
                v->envK = falling (longer (analog ? 0.05f : 0.075f));
                v->env2K = falling (longer (0.03f));
                v->one.set (analog ? 380.0f : 200.0f, 0.7f, rate);
                gainOf = 0.75f;
                break;
            case closedHat: case openHat: case crash: case ride: case cowbell:
            {
                if (p == cowbell) { if (analog) tones ({ 540.0f, 800.0f }); else tones ({ 587.0f, 845.0f }); }
                else if (analog) tones ({ 205.3f, 304.4f, 369.6f, 522.7f, 540.0f, 800.0f });
                else tones ({ 317.0f, 465.0f, 541.0f, 733.0f, 811.0f, 1163.0f });
                for (auto& x : v->phase) x = 0.5f + 0.5f * random(); // never quite the same, as they run all the time
                const auto isHat = p == closedHat || p == openHat;
                const auto time = p == closedHat ? longer (analog ? 0.085f : 0.1f, 3.0f) : p == openHat ? longer (analog ? 0.55f : 0.5f, 3.0f) : p == crash ? longer (analog ? 1.5f : 1.9f, 2.5f)
                                : p == ride ? longer (analog ? 1.3f : 1.7f, 2.5f) : longer (0.5f, 3.0f);
                v->envK = falling (time);
                v->env2K = falling (p == cowbell ? 0.05f : juce::jmin (0.4f, time * 0.3f));
                v->clickK = falling (0.02f);
                const auto from = p == cowbell ? 850.0f * pitch : isHat ? (analog ? 8200.0f : 7200.0f) : p == ride ? 6200.0f : analog ? 5200.0f : 4300.0f;
                v->one.set (from * bright * (p == cowbell ? 1.0f : std::sqrt (pitch)), p == cowbell ? 1.2f : 0.9f, rate);
                v->two.set (p == cowbell ? 420.0f * pitch : (isHat ? 6500.0f : p == ride ? 3000.0f : 2400.0f) * std::sqrt (bright), p == cowbell ? 0.7f : 0.8f, rate);
                gainOf = p == cowbell ? 0.42f : p == closedHat ? (analog ? 1.25f : 0.8f) : p == openHat ? (analog ? 0.7f : 0.5f) : p == ride ? (analog ? 0.8f : 0.5f) : analog ? 0.9f : 0.52f;
                break;
            }
            case lowTom: case midTom: case highTom:
            {
                const auto hz = p == lowTom ? 82.0f : p == midTom ? 122.0f : 172.0f;
                tones ({ hz, hz * 1.5f });
                v->envK = falling (longer ((analog ? 0.55f : 0.42f) * (p == lowTom ? 1.2f : p == highTom ? 0.8f : 1.0f), 3.0f));
                v->env2K = falling (0.12f);
                v->clickK = falling (0.01f);
                v->fallBy = analog ? 0.22f : 0.85f;
                v->fallK = falling (analog ? 0.16f : 0.11f);
                v->one.set (analog ? 900.0f : 2600.0f, 0.7f, rate);
                gainOf = 0.66f;
                break;
            }
            case lowConga: case highConga:
                tones ({ p == lowConga ? 196.0f : 292.0f, p == lowConga ? 415.0f : 619.0f });
                v->envK = falling (longer (p == lowConga ? 0.3f : 0.24f, 3.0f));
                v->env2K = falling (0.05f);
                v->clickK = falling (0.012f);
                v->fallBy = 0.09f;
                v->fallK = falling (0.03f);
                v->one.set (analog ? 1700.0f : 2400.0f, 1.2f, rate);
                gainOf = 0.56f;
                break;
            case shaker:
                v->envK = falling (longer (analog ? 0.07f : 0.1f, 3.0f));
                v->one.set ((analog ? 6200.0f : 5200.0f) * bright * std::sqrt (pitch), 0.8f, rate);
                v->two.set (4200.0f, 0.7f, rate);
                gainOf = 0.7f;
                break;
            case claves:
                tones ({ analog ? 2500.0f : 2210.0f, analog ? 1170.0f : 1480.0f });
                v->envK = falling (longer (0.075f));
                v->env2K = falling (0.015f);
                gainOf = 0.55f;
                break;
            case numPieces: break;
        }
        const auto at = pieces[p].pan * width->get() * 1.6f;
        loud *= gainOf;
        v->left = loud * std::sqrt (juce::jlimit (0.0f, 1.0f, 0.5f - 0.5f * at)) * 1.41421f;
        v->right = loud * std::sqrt (juce::jlimit (0.0f, 1.0f, 0.5f + 0.5f * at)) * 1.41421f;
    }

    float turn (Voice& v, size_t i, float by = 1.0f)
    {
        auto& p = v.phase[i];
        p += v.step[i] * by;
        p -= std::floor (p);
        return p;
    }
    static float sine (float p) { return std::sin (twoPi * p); }

    float sampleOf (Voice& v)
    {
        const auto noise = random();
        const auto drops = 1.0f + v.fallBy * v.fall;
        v.fall *= v.fallK;
        const auto bent = bent_ * drops;
        switch (v.piece)
        {
            case kick:
            {
                // The ring of the circuit, a little higher while it is loud, and the click of what sets it off
                const auto w = sine (turn (v, 0, bent * (analog ? 1.0f + 0.09f * v.env2 : 1.0f)));
                v.one.put ((analog ? 1.0f : noise) * v.click);
                const auto body = analog ? std::tanh (1.25f * w * v.env) * 0.95f : std::tanh ((1.3f + 1.2f * v.env2) * w * v.env);
                return body + (analog ? v.one.low * v.colour * 0.9f : v.one.band * v.colour * 1.4f);
            }
            case snare:
            {
                const auto a = turn (v, 0, bent), b = turn (v, 1, bent);
                const auto body = analog ? sine (a) * (1.1f - 0.6f * v.colour) + sine (b) * (0.25f + 0.7f * v.colour) * v.env
                                         : triangle (a) * 0.9f + sine (b) * 0.5f;
                v.one.put (noise);
                v.two.put (v.one.high);
                const auto wires = v.two.low * (0.75f * v.env2 + 0.5f * v.click) * v.more * 2.0f;
                return body * v.env * (1.1f - 0.35f * v.more) + wires;
            }
            case clap:
            {
                // Several hands, not quite together, and then the room
                static constexpr float at[2][4] { { 0.0f, 0.0105f, 0.021f, 0.031f }, { 0.0f, 0.0085f, 0.0205f, 0.0275f } };
                const auto t = (float) v.age / rate;
                auto e = 0.0f;
                if (v.counter < 4 && t >= at[analog ? 0 : 1][v.counter]) { v.env2 = 1.0f; ++v.counter; }
                if (v.counter < 4) { v.env = 1.0f; e = v.env2; } else e = 0.62f * v.env + 0.38f * v.env2;
                v.one.put (noise);
                v.two.put (v.one.band);
                return v.two.high * e * 1.9f;
            }
            case rim:
            {
                auto w = 0.0f;
                if (analog) w = sine (turn (v, 0, bent)) * (1.2f - 0.8f * v.colour) + sine (turn (v, 1, bent)) * (0.4f + 1.2f * v.colour) * v.env2;
                else        w = triangle (turn (v, 0, bent)) * (1.1f - 0.7f * v.colour) + triangle (turn (v, 1, bent)) + triangle (turn (v, 2, bent)) * (0.3f + 1.1f * v.colour) * v.env2;
                v.one.put (std::tanh (2.4f * w * v.env));
                return v.one.high;
            }
            case cowbell:
            {
                const auto a = turn (v, 0, bent), b = turn (v, 1, bent);
                const auto w = square (a, v.step[0] * bent) + square (b, v.step[1] * bent) + (analog ? 0.0f : 0.5f * sine (a) * sine (b));
                v.one.put (w);
                v.two.put (v.one.band);
                return v.two.high * (0.55f * v.env2 + 0.5f * v.env);
            }
            case closedHat: case openHat: case crash: case ride:
            {
                std::array<float, 6> s;
                for (size_t i = 0; i < 6; ++i) { const auto p = turn (v, i, bent); s[i] = square (p, juce::jmin (0.5f, v.step[i] * bent)); }
                auto w = 0.0f;
                if (analog) w = 0.3f * (s[0] + s[1] + s[2] + s[3] + s[4] + s[5]);
                else        w = 0.42f * (s[0] * s[5] + s[1] * s[4] + s[2] * s[3]) + 0.45f * noise; // each times another: many more tones, none in tune
                const auto isHat = v.piece == closedHat || v.piece == openHat;
                v.one.put (w);
                v.two.put (isHat ? v.one.band * 1.5f : w);
                if (isHat)
                {
                    auto x = v.two.high * v.env * 1.6f;
                    if (! analog) x = (std::round (x * 24.0f) / 24.0f * 0.35f + x * 0.65f) * (v.env > 0.02f ? 1.0f : v.env * 50.0f); // as if read from a small memory
                    return x;
                }
                // The high part dies away first, or the low; a ride has the ping of its bell as well
                const auto high = v.one.high, middle = v.two.band;
                if (v.piece == crash) return high * v.env * (0.35f + 0.8f * v.colour) + middle * (0.45f * v.env2 + 0.35f * v.env) + high * v.click * 0.4f;
                const auto ping = sine (v.phase[3] + 0.11f * s[1]) * 0.35f + sine (v.phase[5]) * 0.25f;
                return high * v.env * 0.5f + middle * 0.18f * v.env + ping * (0.1f + 0.9f * v.colour) * (0.5f * v.env + 0.5f * v.env2) + high * v.click * 0.5f;
            }
            case lowTom: case midTom: case highTom:
            {
                const auto a = turn (v, 0, bent), b = turn (v, 1, bent);
                v.one.put (noise);
                const auto w = analog ? sine (a) : 0.75f * sine (a) + 0.35f * triangle (a) + 0.18f * sine (b) * v.env2;
                return w * v.env + v.one.low * v.colour * (analog ? 0.5f * v.env2 : 1.1f * v.click + 0.12f * v.env2);
            }
            case lowConga: case highConga:
            {
                v.one.put (noise);
                return (sine (turn (v, 0, bent)) + 0.3f * sine (turn (v, 1, bent)) * v.env2) * v.env + v.one.band * v.click * v.colour * 1.6f;
            }
            case shaker:
            {
                v.one.put (noise);
                v.two.put (v.one.high);
                const auto rise = juce::jmin (1.0f, (float) v.age / (0.011f * rate));
                return v.two.high * v.env * rise * rise * 1.1f;
            }
            case claves:
                return std::tanh (1.5f * (sine (turn (v, 0, bent)) * v.env + sine (turn (v, 1, bent)) * v.env2 * v.colour)) * 0.9f;
            case numPieces: break;
        }
        return 0.0f;
    }

    void render (float* l, float* r, int n) override
    {
        bent_ = std::exp2 (bend * 2.0f / 12.0f);
        auto any = false;
        for (auto& v : voices)
        {
            if (! v.on) continue;
            any = true;
            for (int i = 0; i < n; ++i)
            {
                const auto x = sampleOf (v) * v.fade;
                v.env *= v.envK; v.env2 *= v.env2K; v.click *= v.clickK; v.fade *= v.fadeK;
                ++v.age;
                l[i] += x * v.left;
                r[i] += x * v.right;
            }
            if (juce::jmax (v.env, v.env2) * v.fade < 2.0e-5f) v.on = false;
        }
        if (! any) return;
        // Everything goes through one amplifier, which rounds what is too much for it
        const auto by = 1.0f + 7.0f * drive->get() * drive->get(), back = 1.45f / std::pow (by, 0.62f);
        for (int i = 0; i < n; ++i)
        {
            l[i] = back * std::tanh (l[i] * by * (1.0f / 1.45f));
            r[i] = back * std::tanh (r[i] * by * (1.0f / 1.45f));
        }
    }

    const bool analog;
    std::array<Controls, numPieces> set {};
    Param *drop, *snap, *tuneAll, *decayAll, *accent, *width, *drive;
    std::array<Voice, 24> voices {};
    float bent_ = 1.0f;
};

struct Kit { const char *name, *beat; Module::Settings settings; };

const std::vector<Kit>& analogKits()
{
    static const std::vector<Kit> kits {
        { "Analog Drums", "Electro", {} },
        { "Long Low Boom", "Trap", { { "kickDecay", 1.0f }, { "kickTune", -2 }, { "kickColour", 0.65f }, { "snareSnap", 0.8f }, { "snareDecay", 0.35f }, { "closedHatDecay", 0.3f }, { "drive", 0.25f } } },
        { "Tight and Dry", "Synth Pop", { { "decayAll", -45 }, { "kickDecay", 0.25f }, { "kickColour", 0.8f }, { "width", 0.15f }, { "snareTune", 2 } } },
        { "Slow Jam", "Boom Bap", { { "kickTune", -1 }, { "kickDecay", 0.65f }, { "kickColour", 0.2f }, { "snareTune", -2 }, { "snareSnap", 0.4f }, { "clapDecay", 0.75f }, { "closedHatColour", 0.3f }, { "openHatColour", 0.3f }, { "rimLevel", 0.85f } } },
        { "Overloaded", "Trap", { { "drive", 0.8f }, { "kickDecay", 0.85f }, { "kickTune", 1 }, { "snareSnap", 0.7f }, { "closedHatLevel", 0.6f }, { "openHatLevel", 0.6f }, { "crashLevel", 0.6f } } },
        { "Little Box", "Bossa", { { "tuneAll", 5 }, { "decayAll", -30 }, { "kickDecay", 0.3f }, { "kickColour", 0.15f }, { "snareSnap", 0.3f }, { "width", 0 }, { "accent", 0.3f } } },
        { "Deep Under", "Deep House", { { "kickTune", -4 }, { "kickDecay", 0.6f }, { "kickColour", 0.1f }, { "kickDrop", 0.2f }, { "tuneAll", -1 }, { "clapColour", 0.3f }, { "closedHatColour", 0.35f }, { "openHatColour", 0.35f }, { "shakerLevel", 0.85f } } },
        { "Snappy Street", "Breakbeat", { { "snareSnap", 0.95f }, { "snareTune", 3 }, { "snareColour", 0.8f }, { "kickColour", 1.0f }, { "kickDecay", 0.4f }, { "kickDrop", 0.8f }, { "closedHatColour", 0.7f } } },
        { "Cowbell Party", "Electro", { { "cowbellLevel", 0.95f }, { "cowbellDecay", 0.65f }, { "clapLevel", 0.9f }, { "kickDecay", 0.7f }, { "clavesLevel", 0.4f } } },
        { "Tropical Box", "Jam in Claves", { { "lowCongaDecay", 0.7f }, { "highCongaDecay", 0.65f }, { "lowCongaLevel", 0.9f }, { "highCongaLevel", 0.9f }, { "clavesLevel", 0.85f }, { "shakerLevel", 0.9f }, { "kickDecay", 0.35f }, { "width", 0.8f } } },
        { "Far Away Metal", "Techno", { { "crashDecay", 1.0f }, { "rideDecay", 0.9f }, { "openHatDecay", 0.9f }, { "tuneAll", -4 }, { "kickTune", 3 }, { "width", 1.0f } } },
        { "Soft Pads", "One Drop", { { "accent", 1.0f }, { "kickColour", 0.0f }, { "kickDrop", 0.1f }, { "snareColour", 0.2f }, { "snareSnap", 0.35f }, { "clapColour", 0.2f }, { "closedHatColour", 0.2f }, { "openHatColour", 0.2f }, { "crashColour", 0.2f } } },
        { "Tuned Up", "Funk", { { "tuneAll", 4 }, { "snareSnap", 0.65f }, { "kickTune", -3 }, { "lowTomDecay", 0.7f }, { "midTomDecay", 0.7f }, { "highTomDecay", 0.7f } } },
        { "Tom Machine", "Jam in Claves", { { "lowTomDecay", 0.9f }, { "midTomDecay", 0.9f }, { "highTomDecay", 0.9f }, { "lowTomColour", 0.9f }, { "midTomColour", 0.9f }, { "highTomColour", 0.9f }, { "lowTomLevel", 0.85f }, { "midTomLevel", 0.85f }, { "highTomLevel", 0.85f }, { "width", 0.9f } } },
        { "Warm Machine", "House", { { "drive", 0.45f }, { "kickDecay", 0.4f }, { "kickTune", 1 }, { "clapLevel", 0.85f }, { "openHatDecay", 0.35f }, { "closedHatColour", 0.6f } } },
        { "Only the Click", "Techno", { { "kickDecay", 0.0f }, { "kickColour", 1.0f }, { "kickDrop", 1.0f }, { "decayAll", -80 }, { "tuneAll", 3 }, { "snareSnap", 0.6f }, { "width", 0.7f } } },
    };
    return kits;
}

const std::vector<Kit>& punchKits()
{
    static const std::vector<Kit> kits {
        { "Punch Drums", "House", {} },
        { "Warehouse", "Techno", { { "kickDecay", 0.7f }, { "kickTune", -1 }, { "kickDrop", 0.7f }, { "drive", 0.55f }, { "closedHatDecay", 0.35f }, { "rideLevel", 0.85f }, { "clapDecay", 0.7f } } },
        { "Basement Party", "House", { { "kickColour", 0.75f }, { "kickDecay", 0.45f }, { "clapLevel", 0.9f }, { "openHatLevel", 0.85f }, { "openHatDecay", 0.4f }, { "snareTune", 1 }, { "drive", 0.25f } } },
        { "Hard Knock", "Techno", { { "drive", 0.9f }, { "kickColour", 0.9f }, { "kickDrop", 0.85f }, { "kickDecay", 0.6f }, { "snareSnap", 0.8f }, { "closedHatLevel", 0.6f }, { "openHatLevel", 0.6f }, { "crashLevel", 0.6f } } },
        { "Soft and Deep", "Deep House", { { "kickColour", 0.1f }, { "kickDrop", 0.25f }, { "kickTune", -2 }, { "snareSnap", 0.35f }, { "closedHatColour", 0.25f }, { "openHatColour", 0.3f }, { "clapColour", 0.3f }, { "shakerLevel", 0.85f }, { "accent", 0.9f } } },
        { "Fast and Tight", "Drum and Bass", { { "kickDecay", 0.2f }, { "kickTune", 3 }, { "snareTune", 3 }, { "snareDecay", 0.35f }, { "snareSnap", 0.7f }, { "closedHatDecay", 0.25f }, { "decayAll", -15 } } },
        { "Big Hall Kick", "Techno", { { "kickDecay", 1.0f }, { "kickTune", -3 }, { "kickDrop", 0.4f }, { "kickColour", 0.4f }, { "crashDecay", 0.8f }, { "width", 0.8f } } },
        { "Disco Lights", "Disco", { { "kickDecay", 0.3f }, { "kickDrop", 0.3f }, { "snareSnap", 0.6f }, { "snareTune", -2 }, { "openHatDecay", 0.6f }, { "lowTomDecay", 0.7f }, { "midTomDecay", 0.7f }, { "highTomDecay", 0.7f }, { "cowbellLevel", 0.85f } } },
        { "Studio Pop", "Synth Pop", { { "snareDecay", 0.75f }, { "snareSnap", 0.65f }, { "snareTune", -1 }, { "clapDecay", 0.7f }, { "kickColour", 0.65f }, { "width", 0.7f }, { "crashDecay", 0.65f } } },
        { "Rock Machine", "Rock", { { "kickColour", 0.85f }, { "kickDecay", 0.35f }, { "snareTune", -3 }, { "snareDecay", 0.65f }, { "snareSnap", 0.7f }, { "lowTomTune", -3 }, { "midTomTune", -2 }, { "rideColour", 0.8f }, { "crashDecay", 0.75f }, { "drive", 0.35f } } },
        { "Old School Break", "Breakbeat", { { "drive", 0.5f }, { "tuneAll", -2 }, { "closedHatColour", 0.3f }, { "openHatColour", 0.3f }, { "snareColour", 0.35f }, { "kickColour", 0.4f }, { "kickDecay", 0.35f }, { "width", 0.1f } } },
        { "Dub Station", "One Drop", { { "kickTune", -4 }, { "kickColour", 0.15f }, { "kickDecay", 0.65f }, { "rimLevel", 0.9f }, { "rimDecay", 0.8f }, { "rimTune", 2 }, { "snareTune", 4 }, { "highTomDecay", 0.8f }, { "closedHatDecay", 0.35f } } },
        { "Glass and Tin", "Electro", { { "tuneAll", 7 }, { "kickTune", -5 }, { "closedHatColour", 0.85f }, { "openHatColour", 0.85f }, { "crashColour", 0.9f }, { "cowbellColour", 0.9f }, { "rideColour", 1.0f }, { "width", 0.9f } } },
        { "Heavy Boots", "Boom Bap", { { "kickTune", -2 }, { "kickColour", 0.7f }, { "kickDecay", 0.5f }, { "snareTune", -4 }, { "snareDecay", 0.6f }, { "snareColour", 0.35f }, { "drive", 0.65f }, { "closedHatColour", 0.35f } } },
        { "Hands Up", "House", { { "clapLevel", 1.0f }, { "clapDecay", 0.85f }, { "clapColour", 0.7f }, { "kickDrop", 0.75f }, { "crashDecay", 0.85f }, { "openHatDecay", 0.6f }, { "width", 0.8f } } },
        { "Pocket Funk", "Funk", { { "decayAll", -35 }, { "snareTune", 2 }, { "snareSnap", 0.6f }, { "kickColour", 0.6f }, { "accent", 0.95f }, { "highCongaLevel", 0.85f }, { "lowCongaLevel", 0.85f }, { "cowbellDecay", 0.25f } } },
    };
    return kits;
}

std::vector<LaterSound> soundsFrom (const std::vector<Kit>& kits)
{
    std::vector<LaterSound> sounds;
    for (const auto& k : kits) sounds.push_back ({ k.name, "Drum machines", k.settings });
    return sounds;
}
} // namespace

std::unique_ptr<Module> createAnalogDrums() { return std::make_unique<Drums> (true); }
std::unique_ptr<Module> createPunchDrums()  { return std::make_unique<Drums> (false); }
const std::vector<LaterSound>& analogDrumSounds() { static const auto s = soundsFrom (analogKits()); return s; }
const std::vector<LaterSound>& punchDrumSounds()  { static const auto s = soundsFrom (punchKits()); return s; }

juce::String beatFor (const juce::String& kit)
{
    for (const auto* kits : { &analogKits(), &punchKits() })
        for (const auto& k : *kits) if (kit == k.name) return k.beat;
    return {};
}

} // namespace ek
