#include "HeldModule.h"
#include "HeldTable.h"
#include "HeldLife.h"
#include <complex>
#include "PolyModule.h"
#include "../effects/EffectTools.h"
#include <bit>
#include <string_view>

#if JUCE_MSVC
 #define EK_BY_ITSELF __declspec (noinline)
#else
 #define EK_BY_ITSELF __attribute__ ((noinline))
#endif

namespace ek
{
namespace
{
using tools::twoPi;
using namespace held;

const Measured& find (std::string_view name)
{
    for (const auto& m : measured) if (name == m.name) return m;
    jassertfalse;
    return measured[0];
}

/** One instrument to choose. Those that weren't recorded are a relative of the same build, longer or shorter: `shift`
    semitones, with its bell or body as much larger or smaller. */
struct Kind
{
    const char *name, *from;
    float shift = 0;
    float attack = 40;       // ms, as measured
    float vibratoRate = 5;   // Hz
    float swings = 0;        // how far vibrato goes into the breath rather than the pitch
    float air = 0, tilt = 0; // dB: more noise; and for each octave above the first partials, what no table says
    float odd = 0;           // dB off the even partials: a pipe that is closed at one end
    const char* many = nullptr; // measured on several players at once
    float plucked = 1.0f;    // seconds that a plucked string rings, in the middle
};
constexpr Kind brassKinds[] {
    { "Trumpet", "trumpet", 0, 24, 5.4f, 0.25f }, { "Flugelhorn", "trumpet", -3, 34, 5.0f, 0.25f, 2, -3.2f }, { "French horn", "horn", 0, 50, 4.4f, 0.3f },
    { "Trombone", "trombone", 0, 45, 4.8f, 0.2f }, { "Bass trombone", "trombone", -5, 55, 4.6f, 0.2f }, { "Euphonium", "tuba", 7, 45, 4.8f, 0.2f }, { "Tuba", "tuba", 0, 55, 4.2f, 0.2f } };
constexpr Kind woodKinds[] {
    { "Flute", "flute", 0, 45, 5.1f, 0.7f }, { "Piccolo", "flute", 7, 30, 5.6f, 0.6f }, { "Alto flute", "flute", -5, 60, 4.7f, 0.7f, 3 }, { "Recorder", "recorder", 0, 22, 4.8f, 0.6f },
    { "Pan pipes", "recorder", -7, 28, 4.8f, 0.6f, 17, -1.5f, 14 }, { "Clarinet", "clarinet", 0, 50, 4.4f, 0.3f }, { "Bass clarinet", "clarinet", -12, 60, 4.2f, 0.3f },
    { "Oboe", "oboe", 0, 45, 5.2f, 0.3f }, { "English horn", "oboe", -7, 55, 4.9f, 0.3f, 0, -1.0f }, { "Bassoon", "bassoon", 0, 50, 4.8f, 0.3f },
    { "Soprano sax", "soprano", 0, 28, 5.2f, 0.3f }, { "Alto sax", "tenor", 5, 28, 5.2f, 0.3f }, { "Tenor sax", "tenor", 0, 30, 5.0f, 0.3f }, { "Baritone sax", "tenor", -7, 38, 4.7f, 0.3f } };
constexpr Kind bowedKinds[] {
    { "Violin", "violin", 0, 70, 5.2f, 0.12f, 0, 0, 0, "violins", 1.0f }, { "Viola", "viola", 0, 85, 5.0f, 0.12f, 0, 0, 0, nullptr, 1.4f },
    { "Cello", "cello", 0, 95, 4.9f, 0.12f, 0, 0, 0, nullptr, 2.2f }, { "Double bass", "bass", 0, 110, 4.6f, 0.1f, 0, 0, 0, nullptr, 4.0f } };

const Kind* kindsOf (HeldFamily f) { return f == HeldFamily::brass ? brassKinds : f == HeldFamily::woodwinds ? woodKinds : bowedKinds; }
int howMany (HeldFamily f) { return f == HeldFamily::brass ? (int) std::size (brassKinds) : f == HeldFamily::woodwinds ? (int) std::size (woodKinds) : (int) std::size (bowedKinds); }
juce::StringArray namesOf (HeldFamily f) { juce::StringArray a; for (int i = 0; i < howMany (f); ++i) a.add (kindsOf (f)[i].name); return a; }

ModuleInfo infoOf (HeldFamily f)
{
    if (f == HeldFamily::brass) return { "brass", "Modelled Brass", "Lips on a tube with a bell, from the trumpet to the tuba, worked out as you play", 0xfff0b83c, true, "Brass" };
    if (f == HeldFamily::woodwinds) return { "winds", "Modelled Woodwinds", "Flutes, single reeds and double reeds, worked out as you play", 0xff8fcf9a, true, "Winds" };
    return { "bowed", "Modelled Strings", "Violin, viola, cello and double bass under the bow, alone or many together, worked out as you play", 0xffd98a5b, true, "Strings" };
}

/** 2 to the x, near enough (0.01 dB), and in a form that the compiler does four or eight of at a time. */
inline float power2 (float x)
{
    x = x < -60.0f ? -60.0f : x > 30.0f ? 30.0f : x;
    const auto whole = (int) (x + 64.0f) - 64;
    const auto f = x - (float) whole;
    return std::bit_cast<float> ((whole + 127) << 23) * (1.0f + f * (0.69606564f + f * (0.22449434f + f * 0.07944024f)));
}

/** What a wooden body and the room around it do to a tone, besides the curve of the table: hundreds of narrow resonances that
    add up at random, so that each partial moves by itself as the pitch does. Such a sum is a wandering complex number, as loud
    as it is far from nothing. In dB for each step of 10 cents, on average nothing; it starts again where it ends. */
struct Resonances
{
    static constexpr int size = 4096, perOctave = 120;
    float db[size];
    Resonances()
    {
        juce::Random dice (1713);
        std::vector<std::complex<float>> white (size), z (size);
        const auto normal = [&] { return std::sqrt (-2.0f * std::log (1.0f - dice.nextFloat())) * std::cos (juce::MathConstants<float>::twoPi * dice.nextFloat()); };
        for (auto& w : white) { const auto a = normal(), b = normal(); w = { a, b }; }
        auto mean = 0.0f;
        for (int i = 0; i < size; ++i)
        {
            for (int k = -12; k <= 12; ++k) z[(size_t) i] += white[(size_t) ((i + k + size) % size)] * std::exp (-(float) (k * k) / 3.5f);
            db[i] = 10.0f * std::log10 (std::norm (z[(size_t) i]) + 1.0e-6f);
            mean += db[i] / (float) size;
        }
        for (auto& x : db) x = juce::jlimit (-16.0f, 8.0f, x - mean);
    }
    float at (float step) const
    {
        const auto i = (int) step;
        const auto a = db[i & (size - 1)];
        return a + (step - (float) i) * (db[(i + 1) & (size - 1)] - a);
    }
};
const Resonances& resonances() { static const Resonances r; return r; }

const Life& lifeOf (const char* name)
{
    for (const auto& l : lives) if (std::string_view (l.name) == name) return l;
    return lives[0];
}

/** What the breath does in a woodwind: how much of it is heard, in dB more than on the recordings, which are of players who
    hide it well; and how much the tube rings with it. A clarinet's is shut at one end, and so rings at every other partial. */
struct Breath { const char* name; float air, rings; bool isShut; };
constexpr Breath breaths[] { { "flute", 7, 0.5f, false }, { "recorder", 5, 0.5f, false }, { "clarinet", 5, 0.4f, true }, { "oboe", 4, 0.25f, false },
                             { "bassoon", 5, 0.5f, false }, { "soprano", 6, 0.45f, false }, { "tenor", 7, 0.45f, false } };
const Breath& breathOf (const char* name)
{
    for (const auto& b : breaths) if (std::string_view (b.name) == name) return b;
    return breaths[0];
}

/** The bow's scrape before the string catches: the string slips now and then, which roughens its own tone, and the hair is heard a little
    besides. Both are a share of the tone, never a sound of their own: a noise that comes before its note is heard as a drum.
    How much and how long is from recordings of each; it is what tells a bow from a breath. */
struct Scrape
{
    const char* name;
    float slips;        // how far the tone is roughened at first, against the tone
    float hair, until;  // the hair at first, against the tone, and the Hz where it falls away
    float catches;      // seconds until there is about a third of it left
    float bass;         // dB: how much less there is of the partials from the third to the sixth than the table says
    float start;        // how much slower a loud note starts than its kind's attack, one player's or many's
    float many;
};
constexpr Scrape scrapes[] { { "violin", 0.6f, 0.16f, 4500, 0.035f, 0, 1.0f, 1.9f }, { "viola", 0.7f, 0.18f, 4200, 0.05f, 0, 0.9f, 0.9f },
    { "cello", 0.8f, 0.2f, 2200, 0.07f, 3.0f, 0.6f, 0.6f }, { "bass", 0.75f, 0.18f, 900, 0.06f, 4.2f, 0.9f, 1.2f } };
const Scrape& scrapeOf (const char* name)
{
    for (const auto& s : scrapes) if (std::string_view (s.name) == name) return s;
    return scrapes[0];
}

/** What an instrument does, in dB, made from the table for what is set on the panel. */
struct Tone
{
    float heights[3] {}, source[3][numNodes] {}, stronger[numNodes] {}, even[2] {}, body[numBody] {}, soft[numNoise] {}, strong[numNoise] {}, odd = 0;
};

/** A value between those of a list, held at its ends. */
float along (const float* list, int n, float at)
{
    at = juce::jlimit (0.0f, (float) (n - 1), at);
    const auto i = juce::jmin (n - 2, (int) at);
    return list[i] + (at - (float) i) * (list[i + 1] - list[i]);
}
/** The source of a table at any key. */
float sourceAt (const Measured& m, float key, int node)
{
    const auto at = key <= m.heights[1] ? (key - m.heights[0]) / (m.heights[1] - m.heights[0]) : 1.0f + (key - m.heights[1]) / (m.heights[2] - m.heights[1]);
    const float three[] { m.source[0][node], m.source[1][node], m.source[2][node] };
    return along (three, 3, at);
}
} // namespace

//==============================================================================
class Held final : public PolyModule
{
public:
    enum From { byTouch, byPressure, byWheel, byBreath };
    enum End { stops, falls, rises };
    enum Stroke { bowed, shortBow, tremolo, plucked, harmonic };
    enum Mute { open, straight, harmon, cup, plunger, stopped };

    explicit Held (HeldFamily f) : PolyModule (infoOf (f)), family (f)
    {
        resonances(); // made here, not while it plays
        const auto isBow = f == HeldFamily::strings, isBrass = f == HeldFamily::brass;
        instrument = &add (Param::choice ("instrument", "Instrument", namesOf (f), 0));
        other = &add (Param::choice ("other", "Turning into", namesOf (f), 0));
        blend = &add (Param::percent ("blend", "How far", 0.0f));
        size = &add (Param::linear ("size", isBow ? "Body size" : isBrass ? "Bell size" : "Tube size", -12.0f, 12.0f, 0.0f, "st", 1));
        from = &add (Param::choice ("from", isBow ? "Bow follows" : "Breath follows", { "Touch", "Touch and pressure", "Mod wheel", "Breath controller" }, byPressure));
        touch = &add (Param::percent ("touch", "Touch", 0.75f));
        edge = &add (Param::percent ("edge", isBow ? "Bright" : isBrass ? "Edge" : "Reedy", 0.5f));
        attack = &add (Param::logarithmic ("attack", "Start", 0.2f, 20.0f, 1.0f, "x"));
        swell = &add (Param::linear ("swell", "Swell", -100.0f, 100.0f, 0.0f, "%"));
        swellTime = &add (Param::logarithmic ("swellTime", "Swell time", 100.0f, 8000.0f, 1200.0f, "ms"));
        release = &add (Param::logarithmic ("release", "Release", 20.0f, 3000.0f, isBow ? 350.0f : 160.0f, "ms"));
        tongue = &add (Param::percent ("tongue", isBow ? "Bite" : "Tongue", 0.4f));
        noise = &add (Param::linear ("noise", isBow ? "Bow noise" : "Air", -24.0f, 24.0f, 0.0f, "dB", 1));
        vibrato = &add (Param::linear ("vibrato", "Vibrato", 0.0f, 100.0f, isBow ? 11.0f : 0.0f, "ct"));
        vibratoRate = &add (Param::linear ("vibratoRate", "Vibrato speed", 50.0f, 200.0f, 100.0f, "%"));
        vibratoDelay = &add (Param::logarithmic ("vibratoDelay", "Vibrato delay", 10.0f, 3000.0f, 350.0f, "ms"));
        growl = &add (Param::percent ("growl", isBow ? "Rough" : "Growl", 0.0f));
        growlSpeed = &add (Param::logarithmic ("growlSpeed", isBow ? "Roughness" : "Growl speed", 12.0f, 160.0f, 70.0f, "Hz"));

        if (isBow)
        {
            stroke = &add (Param::choice ("stroke", "Played", { "Bowed", "Short bows", "Tremolo", "Plucked", "Harmonics" }, bowed));
            speed = &add (Param::logarithmic ("speed", "Tremolo speed", 3.0f, 20.0f, 10.5f, "/s"));
            place = &add (Param::percent ("place", "Bow, towards the bridge", 0.5f));
            weight = &add (Param::percent ("weight", "Bow weight", 0.35f));
            mute = &add (Param::toggle ("mute", "Mute", false));
        }
        else if (isBrass)
        {
            mute = &add (Param::choice ("mute", "Mute", { "Open", "Straight", "Harmon", "Cup", "Plunger", "Hand-stopped" }, open));
            muted = &add (Param::percent ("muted", "How far in", 1.0f));
        }
        else
        {
            over = &add (Param::percent ("over", "Overblown", 0.0f));
            keys = &add (Param::percent ("keys", "Key noise", 0.25f));
        }

        solo = &add (Param::choice ("solo", "Play", { "Chords", "One note, slurred" }, 0));
        glide = &add (Param::logarithmic ("glide", isBrass ? "Slur or slide" : "Slur time", 5.0f, 1500.0f, isBow ? 45.0f : 25.0f, "ms"));
        scoop = &add (Param::linear ("scoop", "Scoop", 0.0f, 300.0f, isBow ? 8.0f : 18.0f, "ct"));
        end = &add (Param::choice ("end", "When let go", { "Stops", "Falls", "Rises" }, stops));
        fallTime = &add (Param::logarithmic ("fallTime", "Fall time", 80.0f, 2000.0f, 500.0f, "ms"));
        players = &add (Param::linear ("players", "Players", 1.0f, (float) mostPlayers, 1.0f, ""));
        apart = &add (Param::linear ("apart", "Out of tune", 0.0f, 50.0f, 9.0f, "ct", 1));
        loose = &add (Param::linear ("loose", "Out of step", 0.0f, 120.0f, 22.0f, "ms"));
        spread = &add (Param::percent ("spread", "Spread", 0.5f));
        human = &add (Param::percent ("human", "Unsteady", 0.4f));
        bendRange = &add (Param::linear ("bendRange", "Bend", 0.0f, 12.0f, 2.0f, "st"));
        volume = &add (Param::linear ("volume", "Volume", -24.0f, 12.0f, 0.0f, "dB", 1));
        for (auto& s : shown) s = 0.0f;
        for (int n = 0; n < mostPartials; ++n)
        {
            octaveOf[n] = std::log2 ((float) (n + 1));
            int k = 0;
            while (k < numNodes - 2 && nodes[k + 1] <= (float) (n + 1)) ++k;
            nodeOf[n] = k;
            nodeTo[n] = juce::jlimit (0.0f, 1.0f, (std::log2 ((float) (n + 1)) - std::log2 (nodes[k])) / (std::log2 (nodes[k + 1]) - std::log2 (nodes[k])));
        }
    }

    juce::String madeBy() const override { return family == HeldFamily::woodwinds ? "measured on recordings from VSCO 2 Community Edition and VCSL (CC0)" : "measured on recordings from VSCO 2 Community Edition (CC0)"; }

    std::vector<Page> panel() override
    {
        Graph g;
        g.type = Graph::Type::picture;
        g.live = true;
        g.watched = { "instrument" };
        g.picture = [this] (juce::Graphics& to, juce::Rectangle<float> r)
        {
            // The partials of what is played last, each as loud as it is heard
            r = r.reduced (10.0f, 6.0f);
            const auto w = r.getWidth() / (float) numShown;
            for (int n = 0; n < numShown; ++n)
            {
                const auto lit = juce::jlimit (0.0f, 1.0f, 1.0f + juce::Decibels::gainToDecibels (shown[(size_t) n].load (std::memory_order_relaxed), -60.0f) / 54.0f);
                to.setColour (juce::Colour (info.accent).withAlpha (0.13f));
                to.fillRoundedRectangle (r.getX() + w * (float) n, r.getY(), w - 2.0f, r.getHeight(), 2.0f);
                to.setColour (juce::Colour (info.accent).withAlpha (0.45f + 0.5f * lit));
                to.fillRoundedRectangle (r.getX() + w * (float) n, r.getBottom() - r.getHeight() * lit, w - 2.0f, r.getHeight() * lit, 2.0f);
            }
        };
        const auto isBow = family == HeldFamily::strings, isBrass = family == HeldFamily::brass;
        std::vector<Control> own;
        if (isBow) own = { { "stroke", "Played" }, { "speed", "Speed", {}, "stroke", tremolo }, { "place", "To bridge" }, { "weight", "Weight" }, { "mute", "Mute" } };
        else if (isBrass) own = { { "mute", "Mute" }, { "muted", "How far in" }, { "growl", "Growl" }, { "growlSpeed", "Growl speed" } };
        else own = { { "over", "Overblown" }, { "keys", "Key noise" }, { "growl", "Growl" }, { "growlSpeed", "Growl speed" } };
        std::vector<Control> vib { { "vibrato", "Vibrato" }, { "vibratoRate", "Speed" }, { "vibratoDelay", "Delay" } };
        if (isBow) { vib.push_back ({ "growl", "Rough" }); vib.push_back ({ "growlSpeed", "Roughness" }); }
        return { { info.brief, {
                     { { "Instrument", 1.0f, { { { "instrument", "" }, { "other", "Turning into" }, { "blend", "How far" }, { "size", "Size" } } }, g } },
                     { { isBow ? "Bow" : "Breath", 1.0f, { { { "from", "Follows", { "Touch", "Press", "Wheel", "Breath" } }, { "touch", "Touch" }, { "edge", isBow ? "Bright" : isBrass ? "Edge" : "Reedy" }, { "noise", isBow ? "Noise" : "Air" } } } },
                       { isBow ? "Strokes" : isBrass ? "Mute and growl" : "Tricks", 1.0f, { own } } } } },
                 { "Notes and players", {
                     { { "Each note", 1.0f, { { { "attack", "Start" }, { "tongue", isBow ? "Bite" : "Tongue" }, { "scoop", "Scoop" }, { "swell", "Swell" }, { "swellTime", "Swell time" }, { "release", "Release" } } } },
                       { "Vibrato", 0.8f, { vib } } },
                     { { "Joining and ending", 1.0f, { { { "solo", "Play", { "Chords", "Slurred" } }, { "glide", "Slur" }, { "end", "Let go" }, { "fallTime", "Fall time" } } } },
                       { "Players", 1.2f, { { { "players", "Players" }, { "apart", "Tuning" }, { "loose", "Timing" }, { "human", "Unsteady" }, { "spread", "Spread" }, { "bendRange", "Bend" }, { "volume", "Volume" } } } } } } } };
    }

protected:
    void ready() override
    {
        hop = juce::jmax (chunk, chunk * juce::roundToInt (4.0f * rate / 48000.0f));
        if (family == HeldFamily::woodwinds)
        {
            tubeSize = juce::nextPowerOfTwo ((int) (rate / 24.0f) + 4); // down to the lowest key that sounds
            tubes.assign ((size_t) tubeSize * voices.size(), 0.0f);
        }
        if (family == HeldFamily::strings) room.assign ((size_t) juce::nextPowerOfTwo ((int) (0.026f * rate) + 2) * 2, 0.0f);
        goesOn = std::exp2 (-(float) hop / rate / 0.045f); // a partial's trembling is half forgotten after that
        for (int b = 0; b < numNoise; ++b)
        {
            const auto w = twoPi * juce::jmin (0.4f * rate, noiseFrom * std::exp2 ((float) b)) / rate, alpha = std::sin (w) / 2.8f; // an octave wide
            band[b] = { alpha / (1.0f + alpha), -2.0f * std::cos (w) / (1.0f + alpha), (1.0f - alpha) / (1.0f + alpha), noiseFrom * std::exp2 ((float) b) < 0.4f * rate };
        }
        stack.clear();
        isTuned = false;
    }
    void silence() override
    {
        for (auto& v : voices) v.sounds = v.held = false;
        stack.clear();
        seed = 5; left = 0; clock = 0; count = 0; breath = -1.0f; express = 1.0f; smoothBreath = 0.0f; smoothPress = 0.0f;
        for (auto& s : shown) s = 0.0f;
        std::fill (room.begin(), room.end(), 0.0f); roomLow[0] = roomLow[1] = 0.0f; roomNow = 0;
    }
    void controller (int number, float value) override
    {
        if (number == 2) breath = value;
        else if (number == 11) express = value;
    }

    void press_ (int key, float velocity) override
    {
        if (solo->choiceIndex() == 1)
        {
            stack.push (key);
            for (auto& v : voices)
                if (v.sounds && v.held)
                {
                    // The breath goes on, only the fingers or the lips change; a stronger touch leans into the note
                    v.key = key; v.velocity = juce::jmax (0.7f * v.velocity, velocity); v.dip = 1.0f;
                    return;
                }
        }
        Voice* v = nullptr;
        for (auto& x : voices) if (x.sounds && x.key == key && x.held) { v = &x; break; }
        if (v == nullptr) for (auto& x : voices) if (! x.sounds) { v = &x; break; }
        if (v == nullptr) { v = &voices[0]; for (auto& x : voices) if ((x.held ? 1.0e12 : 0.0) + (double) x.since < (v->held ? 1.0e12 : 0.0) + (double) v->since) v = &x; }
        // One who still sounds, let go, is left to end by himself; one that has to be taken starts from where it is
        const auto isTaken = v->sounds;
        if (! isTaken) *v = {};
        if (! isTaken && ! tubes.empty()) std::fill_n (tubes.begin() + (v - voices.data()) * tubeSize, tubeSize, 0.0f);
        v->sounds = v->held = true;
        v->key = key;
        v->at = (float) key;
        v->velocity = velocity;
        v->since = clock++;
        v->age = v->gone = v->dip = 0.0f;
        v->puff = 1.0f;
        v->number = ++count;
        const auto many = juce::jlimit (1, mostPlayers, juce::roundToInt (players->natural()));
        for (int p = 0; p < mostPlayers; ++p)
        {
            auto& q = v->players[p];
            const auto id = p * 7 + 1;
            const auto phase = q.phase; const auto wasIn = isTaken && q.isIn;
            if (! wasIn) { q = {}; q.phase = many > 1 ? 0.5f + 0.5f * luck (id + 31 * v->number) : 0.0f; }
            else q.phase = phase;
            q.isIn = p < many;
            q.tune = many > 1 ? luck (id) : 0.0f;
            q.wait = p == 0 ? 0.0f : 0.5f + 0.5f * luck (id + 17 * v->number);
            q.turn = 0.5f + 0.5f * luck (id + 3);
            q.pace = 1.0f + 0.09f * luck (id + 5);
            q.pan = many > 1 ? 2.0f * (float) p / (float) (many - 1) - 1.0f : 0.0f;
            q.bow = 0.5f + 0.5f * luck (id + 11);
            q.age = 0.0f;
            const auto differs = many > 1 ? 1.0f : 0.0f;
            q.slower = std::exp2 (0.35f * luck (id + 41 * v->number) + 0.3f * differs * luck (id + 13));
            q.tilt = 0.11f * differs * luck (id + 19);
            q.body = p == 0 ? 0.0f : 0.055f * luck (id + 23);
            q.deeper = 1.0f + 0.3f * differs * luck (id + 29);
            q.sharp = luck (id + 53 * v->number);
            q.from = 1024 + p * 467;
        }
    }

    void letGo (int key) override
    {
        if (solo->choiceIndex() == 1)
        {
            stack.remove (key);
            if (! stack.empty())
            {
                for (auto& v : voices) if (v.sounds && v.held && v.key == key) { v.key = stack.last(); v.dip = 1.0f; }
                return;
            }
            for (auto& v : voices) v.held = false;
            return;
        }
        stack.clear();
        for (auto& v : voices) if (v.key == key) v.held = false;
    }

    void render (float* l, float* r, int n) override
    {
        for (int done = 0; done < n;)
        {
            if (left <= 0) { left = hop; prepareTone(); for (auto& v : voices) if (v.sounds) plan (v); }
            const auto m = juce::jmin (n - done, left);
            for (auto& v : voices) if (v.sounds) play (v, l + done, r + done, m);
            left -= m;
            done += m;
        }
        if (! room.empty()) addRoom (l, r, n);
    }

private:
    /** A string is heard from the whole of its body and in a room, so that each side hears every partial at another strength. Without it
        one player is a point in the middle, as nothing real is. A few echoes close together, others on each side; none if it isn't spread. */
    void addRoom (float* l, float* r, int n)
    {
        static constexpr float ms[2][4] { { 3.1f, 7.3f, 13.7f, 23.9f }, { 4.3f, 8.9f, 17.1f, 20.3f } };
        const auto mask = (int) room.size() / 2 - 1;
        const auto wet = 0.95f * std::sqrt (spread->get()), dry = 1.0f - 0.35f * wet;
        const auto dull = 1.0f - std::exp (-twoPi * 5000.0f / rate);
        float* sides[] { l, r };
        for (int i = 0; i < n; ++i)
        {
            const auto in = 0.5f * (l[i] + r[i]);
            roomNow = (roomNow + 1) & mask;
            for (size_t side = 0; side < 2; ++side)
            {
                auto* line = room.data() + (side == 0 ? 0 : mask + 1);
                line[roomNow] = in;
                auto sum = 0.0f;
                for (int k = 0; k < 4; ++k) sum += (k % 2 == 0 ? 0.5f : -0.5f) * (1.0f - 0.13f * (float) k) * line[(roomNow - (int) (0.001f * ms[side][k] * rate)) & mask];
                roomLow[side] += (sum - roomLow[side]) * dull;
                sides[side][i] = dry * sides[side][i] + wet * roomLow[side];
            }
        }
    }

    static constexpr int mostPartials = 80, mostPlayers = 8, numShown = 32;

    struct Player
    {
        bool isIn = false;
        float phase = 0, turnPerSample = 0, tune = 0, wait = 0, turn = 0, pace = 1, pan = 0, bow = 0, wander = 0, wanderTo = 0, level = 0, levelTo = 0, age = 0, sway = 0, shake = 0;
        int partials = 0;
        float slower = 1, tilt = 0, body = 0, deeper = 1, sharp = 0; // no two instruments or players are alike
        int from = 0;                                                // where in the resonances its own begin
        float slips = 0, slipsStep = 0, grain = 0, hair = 0, hairStep = 0, hairLow[2] {}, hairBase = 0; // the scrape, see Scrape
        float a[mostPartials] {}, step[mostPartials] {}, trembles[mostPartials] {};
    };
    struct Voice
    {
        bool sounds = false, held = false;
        int key = 60, number = 0;
        juce::int64 since = 0;
        float at = 60, velocity = 0, env = 0, age = 0, gone = 0, dip = 0, puff = 0, loud = 0, growlAt = 0, growlBy = 0, growlRough = 0, tap = 0;
        float air[numNoise] {}, airStep[numNoise] {}, z1[2][numNoise] {}, z2[2][numNoise] {};
        float gust = 0, waver = 0, sways[numNoise] {}, tubeAt = 100, tubeLow = 0; // a woodwind's breath, which is never still
        int tubeNow = 0;
        std::array<Player, mostPlayers> players;
    };
    struct Band { float b0 = 0, a1 = 0, a2 = 0; bool isOn = false; };

    /** Fills in one instrument, moved to where a longer or shorter relative of it would be. */
    static Tone toneOf (const Kind& k, bool isMany)
    {
        const auto& m = find (isMany && k.many != nullptr ? k.many : k.from);
        Tone t;
        for (int h = 0; h < 3; ++h)
        {
            t.heights[h] = m.heights[h] + k.shift;
            for (int n = 0; n < numNodes; ++n) t.source[h][n] = m.source[h][n] + k.tilt * std::log2 (nodes[n]);
        }
        for (int n = 0; n < numNodes; ++n) t.stronger[n] = m.stronger[n];
        for (int e = 0; e < 2; ++e) t.even[e] = m.even[e];
        for (int b = 0; b < numBody; ++b) t.body[b] = along (m.body, numBody, (float) b - k.shift * bodyPerOctave / 12.0f);
        for (int b = 0; b < numNoise; ++b)
        {
            t.soft[b] = along (m.softNoise, numNoise, (float) b - k.shift / 12.0f) + k.air;
            t.strong[b] = along (m.strongNoise, numNoise, (float) b - k.shift / 12.0f) + k.air;
        }
        t.odd = k.odd;
        return t;
    }

    /** Works out the tone again when something on the panel has changed that it depends on. */
    void prepareTone()
    {
        const auto isBrass = family == HeldFamily::brass, isBow = family == HeldFamily::strings;
        const auto wah = isBrass ? juce::jlimit (0.0f, 1.0f, muted->get() - (mute->choiceIndex() == plunger && from->choiceIndex() != byWheel ? wheel : 0.0f)) : 0.0f;
        const std::array<float, 8> now { (float) instrument->choiceIndex(), (float) other->choiceIndex(), blend->get(), size->get(), mute != nullptr ? (float) mute->choiceIndex() : 0.0f, wah, players->natural() > 2.5f ? 1.0f : 0.0f, 0.0f };
        if (isTuned && now == tunedFor) return;
        isTuned = true; tunedFor = now;
        const auto isMany = players->natural() > 2.5f;
        const auto& a = kindsOf (family)[juce::jlimit (0, howMany (family) - 1, instrument->choiceIndex())];
        const auto& b = kindsOf (family)[juce::jlimit (0, howMany (family) - 1, other->choiceIndex())];
        tone = toneOf (a, isMany);
        const auto far = blend->get();
        kind = a;
        if (far > 0.0f)
        {
            const auto t = toneOf (b, isMany);
            const auto mix = [far] (float& x, float y) { x += far * (y - x); };
            for (int h = 0; h < 3; ++h)
                for (int n = 0; n < numNodes; ++n)
                {
                    const auto key = tone.heights[h], at = key <= t.heights[1] ? (key - t.heights[0]) / (t.heights[1] - t.heights[0]) : 1.0f + (key - t.heights[1]) / (t.heights[2] - t.heights[1]);
                    const float three[] { t.source[0][n], t.source[1][n], t.source[2][n] };
                    mix (tone.source[h][n], along (three, 3, at));
                }
            for (int n = 0; n < numNodes; ++n) mix (tone.stronger[n], t.stronger[n]);
            for (int e = 0; e < 2; ++e) mix (tone.even[e], t.even[e]);
            for (int i = 0; i < numBody; ++i) mix (tone.body[i], t.body[i]);
            for (int i = 0; i < numNoise; ++i) { mix (tone.soft[i], t.soft[i]); mix (tone.strong[i], t.strong[i]); }
            mix (tone.odd, t.odd); mix (kind.attack, b.attack); mix (kind.vibratoRate, b.vibratoRate); mix (kind.swings, b.swings); mix (kind.plucked, b.plucked);
        }
        const auto& alive = lifeOf (a.from);
        const auto& others = lifeOf (b.from);
        for (int n = 0; n < mostPartials; ++n)
        {
            int k = 0;
            while (k < numLife - 2 && lifeNodes[k + 1] <= (float) (n + 1)) ++k;
            const auto at = (float) k + juce::jlimit (0.0f, 1.0f, (octaveOf[n] - std::log2 (lifeNodes[k])) / (std::log2 (lifeNodes[k + 1]) - std::log2 (lifeNodes[k])));
            const auto both = [&] (const float (Life::* list)[numLife]) { return along (alive.*list, numLife, at) * (1.0f - far) + along (others.*list, numLife, at) * far; };
            // Lower, longer instruments take their time; the numbers are in seconds, and in octaves as all levels are when it is played
            lateOf[n] = 0.001f * both (&Life::late); slowOf[n] = 0.001f * both (&Life::slow);
            overOf[n] = both (&Life::over) / 6.0206f; ownOf[n] = both (&Life::own) / 6.0206f;
        }
        if (const std::string_view made (kind.from); made == "flute" || made == "recorder" || made == "bassoon" || made == "oboe")
            // Up there nearly all is air, which the table takes for tones
            for (int i = 0; i < numBody; ++i) tone.body[i] -= 9.0f * juce::jlimit (0.0f, 1.0f, std::log2 (bodyFrom * std::exp2 ((float) i / bodyPerOctave) / 6500.0f));
        const auto hzOf = [] (int i) { return bodyFrom * std::exp2 ((float) i / bodyPerOctave); };
        const auto bump = [] (float hz, float centre, float octaves) { const auto d = std::log2 (hz / centre) / octaves; return std::exp (-d * d); };
        if (isBow && mute->isOn())
            // The mute's weight on the bridge: what is above a kilohertz hardly reaches the body
            for (int i = 0; i < numBody; ++i) tone.body[i] += -13.0f * juce::jlimit (0.0f, 1.0f, 0.5f + 0.5f * std::log2 (hzOf (i) / 1500.0f)) + 2.0f * bump (hzOf (i), 450.0f, 0.6f);
        if (isBrass && mute->choiceIndex() != open && wah > 0.0f)
        {
            const auto which = mute->choiceIndex();
            // What the bell is against a trumpet's: its mute is as much larger
            const std::string_view made (a.from);
            const auto larger = a.shift + (made == "trumpet" ? 0.0f : made == "horn" ? -9.0f : made == "trombone" ? -12.0f : -19.0f);
            if (which == straight || which == harmon || which == stopped)
            {
                const auto& in = find (which == straight ? "straight" : which == harmon ? "harmon" : "stopped");
                const auto& out = find (which == stopped ? "horn" : "trumpet");
                const auto moved = which == stopped ? larger + 9.0f : larger;
                for (int h = 0; h < 3; ++h)
                    for (int n = 0; n < numNodes; ++n) tone.source[h][n] += wah * (sourceAt (in, tone.heights[h] - moved, n) - sourceAt (out, tone.heights[h] - moved, n));
                for (int n = 0; n < numNodes; ++n) tone.stronger[n] += wah * (in.stronger[n] - out.stronger[n]);
                for (int i = 0; i < numBody; ++i) { const auto at = (float) i - moved * bodyPerOctave / 12.0f; tone.body[i] += wah * (along (in.body, numBody, at) - along (out.body, numBody, at)); }
                for (int i = 0; i < numNoise; ++i) { tone.soft[i] += wah * (in.softNoise[i] - out.softNoise[i]); tone.strong[i] += wah * (in.strongNoise[i] - out.strongNoise[i]); }
            }
            else
            {
                const auto scale = std::exp2 (larger / 12.0f);
                for (int i = 0; i < numBody; ++i)
                {
                    const auto hz = hzOf (i) / scale;
                    // A cup takes the top and leaves a hollow middle; a hand before the bell shuts all but a vowel that moves as it opens
                    if (which == cup) tone.body[i] += wah * (7.0f * bump (hz, 950.0f, 0.55f) - 20.0f * juce::jlimit (0.0f, 1.0f, std::log2 (hz / 1500.0f)) - 5.0f * bump (hz, 350.0f, 0.7f));
                    else tone.body[i] += 11.0f * bump (hz, 480.0f * std::pow (3.4f, 1.0f - wah), 0.45f) * std::sqrt (wah) - wah * 24.0f * juce::jlimit (0.0f, 1.0f, 0.6f * std::log2 (hz / 800.0f));
                }
            }
        }
        if (const auto s = size->natural(); std::abs (s) > 0.01f)
        {
            float moved[numBody];
            for (int i = 0; i < numBody; ++i) moved[i] = along (tone.body, numBody, (float) i + s * bodyPerOctave / 12.0f);
            std::copy (std::begin (moved), std::end (moved), tone.body);
        }
    }

    /** What the next few milliseconds of a voice will be: its breath, its pitch, and how loud each partial. */
    void plan (Voice& v)
    {
        const auto seconds = (float) hop / rate;
        const auto isBow = family == HeldFamily::strings, isBrass = family == HeldFamily::brass;
        const auto how = isBow ? stroke->choiceIndex() : (int) bowed;
        const auto follows = from->choiceIndex();
        const auto smooth = 1.0f - std::exp (-seconds / 0.012f);
        const auto towards = [&] (float ms) { return 1.0f - std::exp (-seconds / juce::jmax (0.0005f, 0.001f * ms)); };

        // How hard it is blown
        v.age += seconds;
        const auto t = touch->get();
        auto b = juce::jlimit (0.0f, 1.0f, 0.62f * (1.0f - t) + t * v.velocity);
        smoothPress += (press - smoothPress) * smooth;
        auto shut = 1.0f;
        if (follows == byPressure) b += (1.0f - b) * smoothPress;
        else if (follows == byWheel || (follows == byBreath && breath >= 0.0f))
        {
            const auto to = follows == byWheel ? wheel : breath;
            smoothBreath += (to - smoothBreath) * smooth;
            b = smoothBreath;
            if (follows == byBreath) shut = juce::jlimit (0.0f, 1.0f, b * 16.0f);
        }
        b = juce::jlimit (0.0f, 1.0f, b + 0.0085f * swell->natural() * juce::jmin (1.0f, 1000.0f * v.age / swellTime->natural()));
        shut *= express;

        // It takes a moment to speak; hard blown, less
        const auto isStruck = how == plucked || how == shortBow;
        const auto isSection = isBow && players->natural() > 2.5f;
        // A bow that is hardly pressed takes far longer to catch the string
        const auto gently = isBow ? 1.0f + 1.6f * (1.0f - b) * (1.0f - b) : 1.0f;
        const auto faster = attack->natural() * (1.45f - 0.9f * b) * gently * (isBow ? (isSection ? scrapeOf (kind.from).many : scrapeOf (kind.from).start) * (1.2f - 0.5f * tongue->get()) : 1.0f); // and with more bite, sooner
        // The partials come one after another, see below: what they share is quicker than that
        const auto start = isStruck ? (how == plucked ? 1.0f : 12.0f) : 0.25f * kind.attack * faster;
        const auto isEnding = ! v.held;
        if (! isEnding) v.env += (1.02f - v.env) * towards (start);
        else
        {
            v.gone += seconds;
            const auto ends = end->choiceIndex() != stops && how != plucked;
            if (ends) { const auto x = 1000.0f * v.gone / fallTime->natural(); v.env = x >= 1.0f ? 0.0f : juce::jmin (v.env, 1.0f - x * x); }
            else v.env *= std::exp (-6.9f * seconds / (0.001f * release->natural()));
        }
        v.env = juce::jlimit (0.0f, 1.0f, v.env);
        v.puff *= std::exp (-seconds / (isBow ? 0.045f : 0.022f));
        // How hard the bow scrapes, about one: none without bite, and as loud as the rest of its noise is set
        const auto heavy = isBow ? 14.0f * (weight->get() - 0.35f) : 0.0f;
        const auto scratch = isBow && how != plucked ? 2.5f * tongue->get() * juce::Decibels::decibelsToGain (noise->natural() + 0.2f * heavy - 5.0f * (1.0f - b)) : 0.0f;
        v.dip *= std::exp (-1000.0f * seconds / (0.6f * juce::jlimit (10.0f, 120.0f, glide->natural())));
        // From one note to the next: straight there for a slide, as for a finger that moves
        const auto to = (float) v.key;
        v.at += (to - v.at) * towards (0.33f * glide->natural());
        if (std::abs (v.at - to) < 0.003f) v.at = to;

        auto pitch = v.at + bend * bendRange->natural();
        if (isEnding && end->choiceIndex() != stops && how != plucked)
        {
            const auto x = juce::jmin (1.0f, 1000.0f * v.gone / fallTime->natural());
            pitch += (end->choiceIndex() == falls ? -11.0f : 7.0f) * std::pow (x, 1.4f);
        }
        const auto swept = std::exp (-v.age / 0.05f);
        const auto cents = -scoop->natural() * swept - 12.0f * v.dip * (isBow ? 0.0f : 1.0f);
        const auto shaking = juce::jmin (1.0f, juce::jmax (0.0f, 1000.0f * v.age - 0.5f * vibratoDelay->natural()) / juce::jmax (10.0f, vibratoDelay->natural()));
        const auto depth = juce::jmin (110.0f, vibrato->natural() * shaking * shaking + (follows == byWheel || (isBrass && mute->choiceIndex() == plunger) ? 0.0f : 42.0f * wheel)) * (how == plucked ? 0.35f : 1.0f);

        // Its source at this height, as strong as it is blown: the part that all players share
        const auto many = juce::jmax (1, (int) std::count_if (v.players.begin(), v.players.end(), [] (const Player& q) { return q.isIn; }));
        const auto isWind = family == HeldFamily::woodwinds;
        if (isWind)
        {
            // Lungs and lips: a slow unsteadiness and a quicker one. All that depends on the breath goes with them
            const auto moves = [&] (float& x, float halfLife) { const auto keeps = std::exp2 (-seconds / halfLife); x = keeps * x + std::sqrt (3.0f * (1.0f - keeps * keeps)) * random(); };
            moves (v.gust, 0.22f); moves (v.waver, 0.045f);
            for (auto& x : v.sways) moves (x, 0.05f);
        }
        const auto gusts = isWind ? 2.5f * juce::jmin (0.8f, human->get()) * juce::jlimit (-2.5f, 2.5f, 0.8f * v.gust + 0.6f * v.waver) : 0.0f; // about one, up or down
        const auto blown = juce::jlimit (0.0f, 1.15f, b * juce::jmin (1.0f, 0.25f + 0.75f * v.env) * (1.0f - 0.28f * v.dip) * (1.0f + 0.11f * gusts));
        const auto strength = blown - 0.6f + 1.1f * (edge->get() - 0.5f);
        float lowest[numNodes];
        const auto up = pitch <= tone.heights[1] ? (pitch - tone.heights[0]) / (tone.heights[1] - tone.heights[0]) : 1.0f + (pitch - tone.heights[1]) / (tone.heights[2] - tone.heights[1]);
        const auto brass = isBrass ? juce::jmax (0.0f, blown + 0.8f * (edge->get() - 0.5f) - 0.72f) * 11.0f : 0.0f; // the crack of a tube that is blown past its limit
        for (int k = 0; k < numNodes; ++k)
        {
            const float three[] { tone.source[0][k], tone.source[1][k], tone.source[2][k] };
            lowest[k] = along (three, 3, up) + strength * tone.stronger[k] + (nodes[k] > 3.0f ? brass * std::log2 (nodes[k] / 3.0f) : 0.0f);
            if (how == plucked) lowest[k] += -2.2f * std::log2 (nodes[k]);
            if (how == harmonic) lowest[k] -= 7.0f * (nodes[k] > 6.0f ? 6.0f : nodes[k] - 1.0f);
        }
        const auto even = juce::jmax (0.0f, 1.0f - juce::jmax (0.0f, up)) * tone.even[0] + juce::jmax (0.0f, 1.0f - std::abs (up - 1.0f)) * tone.even[1];
        const auto overblown = over != nullptr ? over->get() * juce::jlimit (0.0f, 1.0f, 2.2f * blown - 0.35f) : 0.0f;
        const auto step = family == HeldFamily::woodwinds && std::string_view (kind.from) == "clarinet" ? 3 : 2; // a clarinet jumps to its third
        const auto f0 = hertz (pitch);
        const auto count_ = juce::jlimit (1, mostPartials, (int) (juce::jmin (17500.0f, 0.45f * rate) / f0));
        const auto closer = isBow ? place->get() : 0.0f; // 1 is at the bridge
        const auto beta = 0.03f + 0.18f * std::pow (1.0f - closer, 1.17f);
        const auto spot = 0.03f + 0.18f * std::pow (0.5f, 1.17f);
        const auto& scrape = scrapeOf (kind.from);
        const auto lessBass = isBow && how != plucked ? scrape.bass * juce::jlimit (0.0f, 1.0f, (70.0f - pitch) / 12.0f) : 0.0f;
        float source[mostPartials];
        for (int n = 0; n < count_; ++n)
        {
            auto s = lowest[nodeOf[n]] + nodeTo[n] * (lowest[nodeOf[n] + 1] - lowest[nodeOf[n]]);
            if (n >= 8) s += n % 2 == 1 ? even : -even;
            if (n % 2 == 1) s -= tone.odd;
            if (lessBass > 0.0f && n >= 1 && n <= 7) s -= lessBass * (n == 1 || n >= 6 ? 0.4f : 1.0f);
            if (overblown > 0.0f) s += (n + 1) % step == 0 ? 4.0f * overblown : -34.0f * overblown;
            source[n] = s;
        }
        if (isBow && std::abs (closer - 0.5f) > 0.004f)
            // A bow can't move what stands still where it touches: near the bridge that is only what is very high
            for (int n = 0; n < count_; ++n)
            {
                const auto comb = [n] (float x) { return 0.35f + std::abs (std::sin (juce::MathConstants<float>::pi * x * (float) (n + 1))); };
                source[n] += 20.0f * std::log10 (comb (beta) / comb (spot)) + (closer - 0.5f) * 5.0f * octaveOf[n];
            }

        // As loud as the breath, whatever its tone: the same power for each key and instrument
        const auto lgF = std::log2 (f0 / bodyFrom);
        auto power = 0.0f;
        for (int n = 0; n < count_; ++n) { const auto g = power2 ((source[n] + bodyAt (lgF + octaveOf[n])) * 0.33219281f); power += g; }
        const auto lowKeys = juce::jlimit (0.0f, 1.0f, (52.0f - pitch) / 30.0f); // the ear hears less down there
        const auto loudness = 0.30f * juce::Decibels::decibelsToGain (19.0f * (b - 1.0f) + 5.0f * lowKeys + (how == plucked ? 5.0f : 0.0f) + 1.5f * brass) * shut * v.env * (1.0f - 0.35f * v.dip);
        const auto scale = loudness / std::sqrt (juce::jmax (1.0e-12f, power) * (float) many);
        v.loud = loudness;
        const auto lgScale = std::log2 (juce::jmax (1.0e-12f, scale)) + 0.1f * gusts;

        auto anyone = false;
        const auto unsteady = human->get();
        const auto& narrow = resonances();
        // A body of wood has far more of them than a bell or a tube, for which it is mostly the room
        const auto ringing = (isBow ? 1.1f : 0.32f) / 6.0206f * (0.4f + 1.5f * juce::jmin (0.5f, unsteady));
        const auto restless = juce::jmin (2.2f, 2.5f * unsteady) * (isBow && ! isSection ? 2.0f : 1.0f) * std::sqrt (1.0f - goesOn * goesOn) * 1.7320508f;
        const auto comes = how == plucked ? 0.0f : (how == shortBow ? 0.2f : how == tremolo ? 0.5f : 1.0f) * juce::jmin (isBow ? 8.0f : 6.0f, faster);
        auto drawn = 0.0f; // how fast the bows move, all players' power together: the hiss of the hair goes with it
        for (int p = 0; p < mostPlayers; ++p)
        {
            auto& q = v.players[(size_t) p];
            if (! q.isIn) continue;
            anyone = true;
            q.age += seconds;
            const auto late = 0.001f * loose->natural() * q.wait;
            const auto isIn = q.age >= late;
            // Nobody is quite steady
            if (random() > 1.0f - 2.0f * 7.0f * seconds) { q.wanderTo = random(); q.levelTo = random(); }
            q.wander += (q.wanderTo - q.wander) * towards (110.0f); q.level += (q.levelTo - q.level) * towards (110.0f);
            if (isBow) q.shake += (random() - q.shake) * towards (14.0f); // the string's own, from one moment to the next
            q.turn += seconds * kind.vibratoRate * 0.01f * vibratoRate->natural() * q.pace * (1.0f + (isBow ? 0.3f : 0.1f) * unsteady * q.wander); q.turn -= std::floor (q.turn);
            const auto swing = std::sin (twoPi * q.turn), depthOf = depth * q.deeper * (1.0f + 0.5f * unsteady * q.level);
            const auto c = cents + depthOf * (1.0f - 0.6f * kind.swings) * swing + apart->natural() * q.tune + (isBow ? 13.0f : 7.0f) * unsteady * q.wander + (isBow ? 5.0f * unsteady * q.shake : 0.0f)
                         + 30.0f * unsteady * q.sharp * std::exp (-juce::jmax (0.0f, q.age - late) / 0.035f) * (how == plucked ? 0.2f : 1.0f); // nobody hits it at once
            q.turnPerSample = f0 * std::exp2 (c / 1200.0f) / rate;
            auto extra = lgScale + (unsteady * 1.1f * q.level + 0.055f * depthOf * kind.swings * swing) / 6.02f;
            auto tilt = 0.012f * depthOf * kind.swings * swing; // more breath is brighter too
            auto dies = 0.0f;
            const auto unstroked = extra;
            if (how == tremolo)
            {
                q.bow += seconds * speed->natural() * 0.5f * (0.93f + 0.14f * q.pace * (1.0f + 0.3f * q.wander)); q.bow -= std::floor (q.bow);
                const auto s = std::abs (std::sin (twoPi * q.bow)); // still at each turn of the bow
                extra += std::log2 (0.16f + s); tilt += 1.2f * (s - 0.6f);
            }
            else if (how == shortBow) { const auto x = q.age - late; extra -= 9.966f * juce::jmax (0.0f, x - 0.035f) / (0.45f * std::pow (kind.plucked, 0.7f)); }
            else if (how == plucked) dies = 9.966f * juce::jmax (0.0f, q.age - late) / juce::jmax (0.15f, kind.plucked * std::exp2 ((tone.heights[1] - pitch) / 20.0f));
            if (how == tremolo || how == shortBow) drawn += isIn ? std::exp2 (2.0f * (extra - unstroked)) : 0.0f;
            const auto lg = lgF + c / 1200.0f + q.body, steps = (lgF + 3.0f + c / 1200.0f) * (float) Resonances::perOctave + (float) q.from;
            tilt = tilt * 0.4982892f + q.tilt;
            const auto sounding = q.age - late, settles = std::exp (-juce::jmax (0.0f, sounding) / 0.09f);
            float level[mostPartials];
            for (int n = 0; n < count_; ++n)
            {
                q.trembles[n] = goesOn * q.trembles[n] + restless * random();
                level[n] = (source[n] + bodyAt (lg + octaveOf[n])) * 0.16609640f + extra + tilt * octaveOf[n] - dies * (1.0f + 0.32f * (float) juce::jmin (n, 12))
                         + ringing * (n < 3 ? 0.5f + 0.17f * (float) n : 1.0f) * narrow.at (steps + octaveOf[n] * (float) Resonances::perOctave)
                         + juce::jlimit (-3.0f, 0.8f, ownOf[n] * q.trembles[n] * (1.0f + (isBow ? 3.0f : 1.5f) * settles));
            }
            if (comes > 0.0f && sounding < 1.5f * juce::jmax (1.0f, comes * q.slower))
                for (int n = 0; n < count_; ++n)
                {
                    // Each comes in when it does, goes past its level and settles there; how late is a little different each time
                    const auto when = comes * q.slower * (1.0f + 0.5f * luck (n + 97 * v.number + 13 * p));
                    const auto x = juce::jlimit (0.0f, 1.0f, 0.5f + (sounding - 0.012f * juce::jmin (1.0f, when) - lateOf[n] * when) / (1.6f * slowOf[n] * when));
                    level[n] += std::log2 (juce::jmax (1.0e-4f, x * x * (3.0f - 2.0f * x))) + overOf[n] * settles;
                }
            const auto most = juce::jmax (count_, q.partials);
            const auto per = 1.0f / (float) hop;
            for (int n = 0; n < most; ++n)
            {
                const auto goal = n < count_ && isIn ? power2 (level[n]) : 0.0f;
                q.step[n] = ((goal > 1.0e-7f ? goal : 0.0f) - q.a[n]) * per;
            }
            q.partials = most;
            while (q.partials > 1 && q.a[q.partials - 1] < 1.0e-6f && q.step[q.partials - 1] < 1.0e-9f) { --q.partials; q.a[q.partials] = q.step[q.partials] = 0.0f; }
            if (isBow)
            {
                // Each player's own, when their string catches
                const auto still = isIn ? scratch * std::exp (-sounding / (scrape.catches * std::sqrt (q.slower))) : 0.0f;
                auto sum = 0.0f; // not in the loop above, which would no longer be done eight at a time
                if (still > 0.001f) for (int n = 0; n < q.partials; ++n) { const auto g = q.a[n] + q.step[n] * (float) hop; sum += g * g; }
                const auto slips = still > 0.001f ? juce::jmin (1.0f, still * scrape.slips) : 0.0f;
                const auto hair = still > 0.001f ? juce::jmin (1.0f, still * scrape.hair) * std::sqrt (0.5f * sum) : 0.0f;
                if (still <= 0.001f) { if (q.slips < 1.0e-4f) q.slips = 0.0f; if (q.hair < 1.0e-6f) q.hair = 0.0f; }
                q.slipsStep = (slips - q.slips) * per; q.hairStep = (hair - q.hair) * per;
            }
        }
        // The air or the bow itself, in octaves, against the whole tone; the tongue lets a puff through
        const auto isPluck = how == plucked;
        const auto& windy = breathOf (kind.from);
        const auto breathes = isWind ? windy.air + 1.2f * gusts + 9.0f * std::exp (-v.age / 0.07f) : 0.0f; // the air is there before the tone is
        if (isWind)
        {
            v.tubeAt = juce::jlimit (4.0f, (float) tubeSize - 3.0f, rate / f0 * (windy.isShut ? 0.5f : 1.0f));
            ringsBy = windy.isShut ? -windy.rings : windy.rings;
        }
        const auto stroked = how == tremolo || how == shortBow ? std::sqrt (drawn / (float) many) : 1.0f;
        const auto toHiss = std::sqrt (0.5f * rate) / 0.57735f * 0.70711f;
        const auto puff = v.puff * tongue->get() * (isBow ? juce::Decibels::decibelsToGain (noise->natural()) : 1.0f);
        const auto extraAir = noise->natural() + heavy + (how == harmonic ? 5.0f : 0.0f) + 7.0f * overblown + (isBow ? 8.0f : 0.0f) * closer * closer + breathes;
        for (int i = 0; i < numNoise; ++i)
        {
            auto db = tone.soft[i] + blown * (tone.strong[i] - tone.soft[i]) + extraAir + (isWind ? 5.0f * juce::jmin (0.8f, human->get()) * juce::jlimit (-2.5f, 2.0f, v.sways[i]) : 0.0f);
            auto g = isPluck ? 0.0f : juce::Decibels::decibelsToGain (juce::jmin (-24.0f, db), -140.0f) * loudness * stroked;
            if (isSection && noiseFrom * std::exp2 ((float) i) > 3000.0f) g *= 0.8f;
            // A bow's own start is in each player's tone, above
            if (! isBow || isPluck)
                g += juce::Decibels::decibelsToGain (juce::jmin (-30.0f, tone.strong[i] + 20.0f), -140.0f) * puff * loudness * (isPluck ? 1.5f : 1.0f);
            v.airStep[i] = ((band[i].isOn ? g * toHiss : 0.0f) - v.air[i]) / (float) hop;
        }
        if (keys != nullptr && v.age <= seconds * 1.5f) v.tap = 0.05f * keys->get() * (0.4f + 0.6f * v.velocity);
        v.growlBy = growl->get();
        if (v.number == count) for (int n = 0; n < numShown; ++n) shown[(size_t) n].store (v.players[0].a[n] * std::sqrt ((float) many) * 4.0f, std::memory_order_relaxed);
        if (! anyone || (isEnding && v.env < 1.0e-4f) || (isPluck && v.age > 1.0f && v.players[0].a[0] + v.players[0].a[1] + v.players[0].a[2] + v.players[0].a[3] < 2.0e-6f))
        {
            v.sounds = v.held = false;
            if (v.number == count) for (auto& s : shown) s = 0.0f;
        }
    }

    float bodyAt (float octaves) const
    {
        const auto x = octaves * bodyPerOctave;
        const auto y = x < 0.0f ? 0.0f : x > (float) (numBody - 1) - 0.001f ? (float) (numBody - 1) - 0.001f : x;
        const auto i = (int) y;
        return tone.body[i] + (y - (float) i) * (tone.body[i + 1] - tone.body[i]);
    }

    /** The string that slips under the bow: what makes its tone louder and softer at random, and so rough around each partial, and
        some of the hair to add. Never put into play() itself: the compiler then no longer does the partials there eight at a time, and all of
        it takes more than twice as long. So does putting this into their loop in most other ways; see what "ten keys" cost in the tests. */
    EK_BY_ITSELF void scrapeAlong (Player& q, float* rough, float* hair, int n)
    {
        const auto turns = q.turnPerSample, until = juce::jmin (0.45f, juce::jmax (2.5f * turns, scrapeOf (kind.from).until / rate));
        // A noise through a filter that lets a share k of each sample in is quieter by the root of k / (2 - k)
        const auto slow = 1.0f - std::exp (-twoPi * juce::jlimit (30.0f / rate, 250.0f / rate, 0.35f * turns)), asOne = 1.7320508f * std::sqrt ((2.0f - slow) / slow);
        const auto high = 1.0f - std::exp (-twoPi * until), low = 1.0f - std::exp (-twoPi * 0.75f * turns);
        const auto hairAsOne = 1.7320508f / std::sqrt (juce::jmax (0.002f, juce::MathConstants<float>::halfPi * until - 2.0f * turns));
        for (int i = 0; i < n; ++i)
        {
            q.grain += slow * (random() - q.grain);
            q.hairLow[0] += high * (random() - q.hairLow[0]); q.hairLow[1] += high * (q.hairLow[0] - q.hairLow[1]);
            q.hairBase += low * (q.hairLow[1] - q.hairBase);
            rough[i] = 1.0f + juce::jlimit (-0.9f, 1.5f, q.slips * asOne * q.grain);
            hair[i] = q.hair * hairAsOne * (q.hairLow[1] - q.hairBase);
            q.slips = juce::jmax (0.0f, q.slips + q.slipsStep); q.hair = juce::jmax (0.0f, q.hair + q.hairStep);
        }
    }

    void play (Voice& v, float* l, float* r, int n)
    {
        // A growl: the player's voice in the tube, opening and shutting the sound
        float growls[chunk];
        const auto isGrowling = v.growlBy > 0.001f;
        if (isGrowling)
        {
            const auto turns = growlSpeed->natural() / rate;
            for (int i = 0; i < n; ++i)
            {
                v.growlAt += turns * (1.0f + 0.35f * v.growlRough);
                if (v.growlAt >= 1.0f) { v.growlAt -= std::floor (v.growlAt); v.growlRough = random(); }
                const auto x = v.growlAt < 0.35f ? v.growlAt / 0.35f : (1.0f - v.growlAt) / 0.65f;
                growls[i] = 1.0f - 0.85f * v.growlBy * (1.0f - x * x * (3.0f - 2.0f * x)) * (1.0f + 0.2f * v.growlRough);
            }
        }
        const auto wide = spread->get();
        for (auto& q : v.players)
        {
            if (! q.isIn) continue;
            float lanes[chunk][8] {};
            // Every partial turns by itself, all from one phase, so they stay locked to each other
            const auto a = std::polar (1.0f, twoPi * q.phase), w = std::polar (1.0f, twoPi * q.turnPerSample);
            auto x = a, c = w;
            for (int from_ = 0; from_ < q.partials; from_ += 8)
            {
                float re[8], im[8], cr[8], ci[8], g[8], d[8];
                for (int k = 0; k < 8; ++k)
                {
                    re[k] = x.real(); im[k] = x.imag(); cr[k] = c.real(); ci[k] = c.imag();
                    x = { x.real() * a.real() - x.imag() * a.imag(), x.real() * a.imag() + x.imag() * a.real() };
                    c = { c.real() * w.real() - c.imag() * w.imag(), c.real() * w.imag() + c.imag() * w.real() };
                    g[k] = q.a[from_ + k]; d[k] = q.step[from_ + k];
                }
                for (int i = 0; i < n; ++i)
                    for (int k = 0; k < 8; ++k)
                    {
                        lanes[i][k] += g[k] * im[k];
                        g[k] += d[k];
                        const auto t = re[k] * cr[k] - im[k] * ci[k];
                        im[k] = re[k] * ci[k] + im[k] * cr[k];
                        re[k] = t;
                    }
                for (int k = 0; k < 8; ++k) q.a[from_ + k] = juce::jmax (0.0f, g[k]);
            }
            const auto isScraping = q.slips > 0.0f || q.slipsStep > 0.0f || q.hair > 0.0f || q.hairStep > 0.0f;
            float rough[chunk], hair[chunk];
            if (isScraping) scrapeAlong (q, rough, hair, n);
            q.phase += q.turnPerSample * (float) n; q.phase -= std::floor (q.phase);
            const auto at = q.pan * wide, toLeft = std::sqrt (0.5f * (1.0f - at)) * 1.41421f, toRight = std::sqrt (0.5f * (1.0f + at)) * 1.41421f;
            for (int i = 0; i < n; ++i)
            {
                auto y = lanes[i][0] + lanes[i][1] + lanes[i][2] + lanes[i][3] + lanes[i][4] + lanes[i][5] + lanes[i][6] + lanes[i][7];
                if (isScraping) y = y * rough[i] + hair[i];
                if (isGrowling) y *= growls[i];
                l[i] += y * toLeft; r[i] += y * toRight;
            }
        }
        auto* tube = tubes.empty() ? nullptr : tubes.data() + (&v - voices.data()) * tubeSize;
        const auto tubeSoft = 1.0f - std::exp (-twoPi * 3500.0f / rate);
        for (int i = 0; i < n; ++i)
        {
            const auto hiss = random();
            auto y = 0.0f;
            for (int k = 0; k < numNoise; ++k)
            {
                // A band-pass an octave wide, twice, as one alone lets the strong low bands leak into the faint high ones. Every other
                // is turned over: where two of them meet they are half a turn apart, and would leave a hole
                auto out = hiss;
                for (int twice = 0; twice < 2; ++twice)
                {
                    const auto in = band[k].b0 * out;
                    out = in + v.z1[twice][k];
                    v.z1[twice][k] = v.z2[twice][k] - band[k].a1 * out;
                    v.z2[twice][k] = -in - band[k].a2 * out;
                }
                y += (k % 2 == 0 ? out : -out) * v.air[k];
                v.air[k] += v.airStep[k];
            }
            if (tube != nullptr)
            {
                // The tube rings with the air in it, the less the higher
                const auto back = v.tubeAt - 1.0f; const auto whole = (int) back; const auto part = back - (float) whole;
                const auto a = tube[(v.tubeNow - whole) & (tubeSize - 1)], b = tube[(v.tubeNow - whole - 1) & (tubeSize - 1)];
                v.tubeLow += tubeSoft * (a + part * (b - a) - v.tubeLow);
                const auto rung = y + ringsBy * v.tubeLow;
                v.tubeNow = (v.tubeNow + 1) & (tubeSize - 1);
                tube[v.tubeNow] = rung;
                y = rung;
            }
            if (isGrowling) y *= growls[i];
            if (v.tap > 1.0e-5f) { y += v.tap * hiss * 0.6f; v.tap *= 1.0f - 1.0f / (0.0022f * rate); }
            l[i] += y; r[i] += y;
        }
    }

    const HeldFamily family;
    Param *instrument, *other, *blend, *size, *from, *touch, *edge, *attack, *swell, *swellTime, *release, *tongue, *noise, *vibrato, *vibratoRate, *vibratoDelay, *growl, *growlSpeed;
    Param *stroke = nullptr, *speed = nullptr, *place = nullptr, *weight = nullptr, *mute = nullptr, *muted = nullptr, *over = nullptr, *keys = nullptr;
    Param *solo, *glide, *scoop, *end, *fallTime, *players, *apart, *loose, *spread, *human, *bendRange;
    std::array<Voice, 12> voices;
    /** The keys that are down, the last one struck at the end. It has room for all, as this is no place to ask for memory. */
    struct Stack
    {
        std::array<int, 128> keys {};
        int size = 0;
        void clear() noexcept { size = 0; }
        bool empty() const noexcept { return size == 0; }
        int last() const noexcept { return keys[(size_t) size - 1]; }
        void remove (int key) noexcept { size = (int) (std::remove (keys.begin(), keys.begin() + size, key) - keys.begin()); }
        void push (int key) noexcept { remove (key); if (size < (int) keys.size()) keys[(size_t) size++] = key; }
    };
    Stack stack;
    std::vector<float> tubes; // the air in each voice's, of a woodwind
    int tubeSize = 0;
    std::vector<float> room; // what was heard in the last hundredths of a second, for strings
    int roomNow = 0;
    float roomLow[2] {};
    float ringsBy = 0.0f;
    Tone tone;
    Kind kind {};
    std::array<float, 8> tunedFor {};
    bool isTuned = false;
    Band band[numNoise];
    float octaveOf[mostPartials] {}, nodeTo[mostPartials] {};
    int nodeOf[mostPartials] {};
    float lateOf[mostPartials] {}, slowOf[mostPartials] {}, overOf[mostPartials] {}, ownOf[mostPartials] {}, goesOn = 0;
    int hop = 128, left = 0, count = 0;
    float breath = -1.0f, express = 1.0f, smoothBreath = 0.0f, smoothPress = 0.0f;
    juce::int64 clock = 0;
    std::array<std::atomic<float>, numShown> shown;
};

std::unique_ptr<Module> createBrass()    { return std::make_unique<Held> (HeldFamily::brass); }
std::unique_ptr<Module> createWoodwinds() { return std::make_unique<Held> (HeldFamily::woodwinds); }
std::unique_ptr<Module> createBowed()    { return std::make_unique<Held> (HeldFamily::strings); }

} // namespace ek
