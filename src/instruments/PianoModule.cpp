#include "PianoModule.h"
#include "PianoTable.h"
#include "../effects/EffectTools.h"

namespace ek
{

using tools::twoPi;

namespace
{
constexpr int chunk = 16, lanes = 8;

/** Eight resonances side by side, which a processor can do at once. Each is a point going round: y is where the
    string is, x how fast it moves. */
struct Bundle
{
    float x[lanes] {}, y[lanes] {};                 // now
    float c[lanes] {}, s[lanes] {};                 // the turn it makes in a sample, and what it loses
    float hit[lanes] {}, seen[lanes] {}, out[lanes] {}; // what a push does, how far it is at the hammer, and how it is heard

    void clear() { for (int j = 0; j < lanes; ++j) x[j] = y[j] = 0.0f; }

    /** Goes on for n samples, pushed by `in` if that is given, and adds what is heard, lane by lane. */
    void run (const float* in, float keep, float* sum, int n)
    {
        float a[lanes], b[lanes], cc[lanes], ss[lanes];
        for (int j = 0; j < lanes; ++j) { a[j] = x[j]; b[j] = y[j]; cc[j] = c[j] * keep; ss[j] = s[j] * keep; }
        if (in != nullptr)
            for (int i = 0; i < n; ++i, sum += lanes)
            {
                const auto f = in[i];
                for (int j = 0; j < lanes; ++j)
                {
                    const auto p = a[j] + hit[j] * f;
                    a[j] = cc[j] * p - ss[j] * b[j];
                    b[j] = ss[j] * p + cc[j] * b[j];
                    sum[j] += out[j] * b[j];
                }
            }
        else
            for (int i = 0; i < n; ++i, sum += lanes)
                for (int j = 0; j < lanes; ++j)
                {
                    const auto p = a[j];
                    a[j] = cc[j] * p - ss[j] * b[j];
                    b[j] = ss[j] * p + cc[j] * b[j];
                    sum[j] += out[j] * b[j];
                }
        for (int j = 0; j < lanes; ++j) { x[j] = a[j]; y[j] = b[j]; }
    }

    /** Goes on by n steps of two samples each. */
    void runHalf (const float* in, float keep, float* sum, int n)
    {
        float a[lanes], b[lanes], cc[lanes], ss[lanes];
        for (int j = 0; j < lanes; ++j) { a[j] = x[j]; b[j] = y[j]; cc[j] = (c[j] * c[j] - s[j] * s[j]) * keep; ss[j] = 2.0f * c[j] * s[j] * keep; }
        for (int i = 0; i < n; ++i, sum += lanes)
        {
            const auto f = 2.0f * in[i];
            for (int j = 0; j < lanes; ++j)
            {
                const auto p = a[j] + hit[j] * f;
                a[j] = cc[j] * p - ss[j] * b[j];
                b[j] = ss[j] * p + cc[j] * b[j];
                sum[j] += out[j] * b[j];
            }
        }
        for (int j = 0; j < lanes; ++j) { x[j] = a[j]; y[j] = b[j]; }
    }

    /** Pushed by `in`, and heard in two places at once. */
    void runTwice (const float* in, const float* other, float* first, float* second, int n)
    {
        float a[lanes], b[lanes];
        for (int j = 0; j < lanes; ++j) { a[j] = x[j]; b[j] = y[j]; }
        for (int i = 0; i < n; ++i, first += lanes, second += lanes)
        {
            const auto f = in[i];
            for (int j = 0; j < lanes; ++j)
            {
                const auto p = a[j] + hit[j] * f;
                a[j] = c[j] * p - s[j] * b[j];
                b[j] = s[j] * p + c[j] * b[j];
                first[j] += out[j] * b[j];
                second[j] += other[j] * b[j];
            }
        }
        for (int j = 0; j < lanes; ++j) { x[j] = a[j]; y[j] = b[j]; }
    }

    float energy() const
    {
        auto e = 0.0f;
        for (int j = 0; j < lanes; ++j) e = juce::jmax (e, (x[j] * x[j] + y[j] * y[j]) * out[j] * out[j]);
        return e;
    }
};

/** A value for each key, from what is known of a few. */
float between (std::initializer_list<std::pair<float, float>> points, float key)
{
    const auto* p = points.begin();
    if (key <= p->first) return p->second;
    for (; p + 1 != points.end(); ++p)
        if (key <= p[1].first) return p->second + (p[1].second - p->second) * (key - p->first) / (p[1].first - p->first);
    return p->second;
}
float betweenLog (std::initializer_list<std::pair<float, float>> points, float key)
{
    const auto* p = points.begin();
    if (key <= p->first) return p->second;
    for (; p + 1 != points.end(); ++p)
        if (key <= p[1].first) return p->second * std::pow (p[1].second / p->second, (key - p->first) / (p[1].first - p->first));
    return p->second;
}

/** What was measured of a partial, between the two nearest of the keys that were measured. */
struct Measured { float gain, fast, slow, share; }; // the rates in decibels in a second
/** The measured key at or below a key, and how far it is from there to the next. */
std::pair<int, float> placeOf (const pianoTable::Piano& t, int key)
{
    auto low = 0;
    while (low < t.numKeys - 2 && t.keys[low + 1] <= key) ++low;
    return { low, juce::jlimit (0.0f, 1.0f, (float) (key - t.keys[low]) / (float) (t.keys[low + 1] - t.keys[low])) };
}
Measured measured (const pianoTable::Piano& t, int key, int n)
{
    const auto [low, part] = placeOf (t, key);
    const auto of = [n, &t] (int k) -> const pianoTable::Partial& { return t.partials[juce::jmin (t.first[k] + n - 1, t.first[k + 1] - 1)]; };
    const auto count = [&t] (int k) { return t.first[k + 1] - t.first[k]; };
    auto mix = part;
    if (n > count (low + 1)) mix = part < 0.99f && n <= count (low) ? 0.0f : part; // only the lower key has one so high
    const auto &a = of (low), &b = of (low + 1);
    const auto blend = [mix] (float x, float y) { return x + (y - x) * mix; };
    return { juce::Decibels::decibelsToGain (0.5f * blend (a.gain, b.gain), -100.0f), std::pow (10.0f, blend (a.fast, b.fast) / 90.0f),
             std::pow (10.0f, blend (a.slow, b.slow) / 90.0f), blend (a.share, b.share) / 255.0f };
}

/** Leaves what is played as it is, and keeps odd settings from being louder than ears should hear. */
float ceiling (float x)
{
    const auto size = std::abs (x);
    return size <= 0.9f ? x : std::copysign (0.9f + 0.5f * std::tanh ((size - 0.9f) / 0.5f), x);
}

/** Always the same for the same number, from -1 to 1. */
float luck (int n)
{
    auto h = (juce::uint32) n * 2654435761u;
    h ^= h >> 15; h *= 2246822519u; h ^= h >> 13; h *= 3266489917u; h ^= h >> 16;
    return (float) (h >> 8) / 8388608.0f - 1.0f;
}
} // namespace

/** Waves in a wooden board travel at different speeds, so that a blow arrives spread out, though as loud at every pitch. */
struct Spread
{
    std::vector<float> line[3];
    int at[3] {};
    void setUp (double rate, int side)
    {
        static constexpr float ms[2][3] { { 0.71f, 2.27f, 4.93f }, { 0.79f, 2.03f, 5.31f } };
        for (int i = 0; i < 3; ++i) line[i].assign ((size_t) juce::jmax (1, (int) (ms[side][i] * 0.001f * (float) rate)), 0.0f);
        clear();
    }
    void clear() { for (int i = 0; i < 3; ++i) { std::fill (line[i].begin(), line[i].end(), 0.0f); at[i] = 0; } }
    float next (float x)
    {
        for (int i = 0; i < 3; ++i)
        {
            auto& was = line[i][(size_t) at[i]];
            const auto in = x + 0.62f * was;
            x = was - 0.62f * in;
            was = in;
            if (++at[i] == (int) line[i].size()) at[i] = 0;
        }
        return x;
    }
};

struct PianoModule::Key
{
    enum { prompt, after, after2, along, numSets }; // what is heard at once, what stays, and what rings with the others
    std::vector<Bundle> bundles;
    int from[numSets + 1] {}, active[numSets] {};

    int made = -1;          // for which settings
    bool down = false, held = false, sostenuto = false;
    float damped = 1.0f;    // how firmly the damper lies on it
    float damperPull = 40.0f;

    // The hammer
    bool touching = false;
    float hammer = 0.0f, speed = 0.0f, mass = 0.003f, stiff = 1.0e9f, power = 2.5f, giveAll = 0.0f;
    int contact = 0;
    float level = 1.0f, left[lanes] {}, right[lanes] {},  growling = 0.0f, phantom = 0.0f;
    // How the note opens: a real string from the middle upwards is at its loudest only some hundredths of a second after the blow
    float opens = 0.0f;                    // how much of that this key has
    float since = 1.0e6f, opening = 1.0f;  // seconds since the blow, and the loudness it has by now
    float cut[5] { 1, 0, 0, 0, 0 }, kept[2][2] {}; // takes away the push of the hammer, which is below the note itself
    float thumpAt = -1.0f, thumpSize = 0.0f; // of the blow on the wood
    float gave[chunk] {}; // to the bridge, since the last time that the others rang along
    bool didGive = false;
    float softer = 1.0f; // felt that is hardly pressed
    float loud = 0.0f; // for the panel
    bool isQuiet() const { return ! touching && active[prompt] + active[after] + active[after2] == 0; }
};

struct PianoModule::Strings
{
    std::array<Key, numKeys> keys;
    std::vector<Bundle> board;           // the wood's resonances, heard from the left
    std::vector<std::array<float, lanes>> boardRight; // and how from the right
    int version = 0, next = 0;
    float pedal = 0.0f;
    bool soft = false, sostenuto = false;
    float knock = 0.0f, knockFall = 0.0f, knockTone = 0.0f, knockLow = 0.0f, rustle = 0.0f;
    tools::Biquad low, lidTone, body;
    Spread spread[2];
    juce::SmoothedValue<float> loud, boardLevel, directLevel;
    float driven[chunk] {}, halo[2][chunk / 2 + 1] {}; // what stirs the other strings, and how they sound, at half the rate
    int filled = 0;
    float lidAt = -1.0f;
    float settings[7] {};
};

PianoModule::PianoModule() : Module ({ "piano", "Modelled Piano", "Hammers, strings and a soundboard, worked out as you play", 0xffe6dcc8, true, "Piano" })
{
    hardness = &add (Param::percent ("hardness", "Hammer hardness", 0.5f));
    felt = &add (Param::percent ("felt", "Felt between", 0.0f));
    place = &add (Param::linear ("place", "Where it strikes", 3.0f, 50.0f, 12.0f, "%", 1));
    dynamics = &add (Param::percent ("dynamics", "Dynamics", 0.42f));
    length = &add (Param::linear ("length", "Length", 1.0f, 3.0f, 2.7f, "m", 2));
    unison = &add (Param::percent ("unison", "Unison", 0.2f));
    stretch = &add (Param::linear ("stretch", "Stretch", 0.0f, 200.0f, 100.0f, "%"));
    ring = &add (Param::logarithmic ("ring", "Ring", 0.2f, 5.0f, 1.0f, "x"));
    condition = &add (Param::percent ("condition", "Wear", 0.05f));
    growl = &add (Param::percent ("growl", "Growl", 0.35f));
    sympathy = &add (Param::percent ("sympathy", "Sympathy", 0.5f));
    board = &add (Param::percent ("board", "Soundboard", 0.5f));
    lid = &add (Param::percent ("lid", "Lid", 0.85f));
    hammerNoise = &add (Param::percent ("hammerNoise", "Hammer noise", 0.35f));
    keyNoise = &add (Param::percent ("keyNoise", "Key and pedal noise", 0.3f));
    view = &add (Param::choice ("view", "Heard from", { "Player", "Audience", "Close by" }, 0));
    width = &add (Param::percent ("width", "Width", 0.7f));
    volume = &add (Param::linear ("volume", "Volume", -24.0f, 12.0f, 0.0f, "dB", 1));
    kind = &add (Param::choice ("kind", "Piano", { "Grand", "Stage grand", "Upright" }, 0));
}

PianoModule::~PianoModule() { live.store (nullptr); }

std::vector<Page> PianoModule::panel()
{
    Graph g;
    g.type = Graph::Type::picture;
    g.live = true;
    g.picture = [this] (juce::Graphics& to, juce::Rectangle<float> r)
    {
        // The strings from above, as long as they are, and lit while they ring
        r = r.reduced (8.0f, 6.0f);
        const auto step = r.getWidth() / (float) numKeys;
        const auto big = length->natural() / 3.0f;
        for (int k = 0; k < numKeys; ++k)
        {
            const auto key = (float) (k + lowest);
            const auto tall = r.getHeight() * juce::jlimit (0.06f, 1.0f, between ({ { 21, 1.0f }, { 40, 0.8f }, { 60, 0.42f }, { 80, 0.2f }, { 108, 0.08f } }, key) * (0.5f + 0.5f * big));
            const auto lit = juce::jlimit (0.0f, 1.0f, 1.0f + 0.2f * std::log10 (shown[(size_t) k].load (std::memory_order_relaxed) + 1.0e-9f));
            to.setColour (juce::Colour (info.accent).interpolatedWith (juce::Colours::white, lit * 0.5f).withAlpha (0.14f + 0.86f * lit));
            to.fillRect (r.getX() + step * (float) k, r.getBottom() - tall, juce::jmax (1.0f, step * (key < 34 ? 0.55f : 0.35f) + lit), tall);
        }
    };
    return { { "Piano", {
        { { "The strings, lit while they ring", 1.0f, { { { "kind", "Piano" } } }, g } },
        { { "Hammers", 1.0f, { { { "hardness", "Hardness" }, { "felt", "Felt" }, { "place", "Place" }, { "dynamics", "Dynamics" } } } },
          { "Strings", 1.5f, { { { "length", "Length" }, { "unison", "Unison" }, { "stretch", "Stretch" }, { "ring", "Ring" }, { "condition", "Wear" }, { "growl", "Growl" } } } } },
        { { "Around them", 1.0f, { { { "sympathy", "Sympathy" }, { "board", "Soundboard" }, { "lid", "Lid" } } } },
          { "Noises", 0.7f, { { { "hammerNoise", "Hammer" }, { "keyNoise", "Keys" } } } },
          { "Output", 1.0f, { { { "view", "" }, { "width", "Width" }, { "volume", "Volume" } } } } } } } };
}

float PianoModule::random() { seed = seed * 1664525u + 1013904223u; return (float) (seed >> 8) / 8388608.0f - 1.0f; }

/** How much a string's stiffness raises its higher partials: least in the middle of the bass, most at the top. */
float PianoModule::inharmonicity (int key) const
{
    const auto which = juce::jlimit (0, 2, kind->choiceIndex());
    const auto& t = pianoTable::pianos[which];
    const auto [low, part] = placeOf (t, key);
    const auto big = t.inharmonicity[low] * std::pow (t.inharmonicity[low + 1] / t.inharmonicity[low], part);
    static constexpr float itsLength[] { 2.7f, 2.1f, 1.3f };
    // A short piano has thicker strings in the bass; the top is about the same in all
    const auto more = std::pow (itsLength[which] / length->natural(), between ({ { 21, 2.8f }, { 48, 2.2f }, { 72, 0.8f }, { 108, 0.3f } }, (float) key));
    return juce::jmin (0.03f, big * more);
}

/** Octaves are tuned so that the partials of both keys agree, and so they are a little wide. */
float PianoModule::centsOf (int key) const
{
    auto sum = 0.0f;
    for (int k = juce::jmin (key, 69); k < juce::jmax (key, 69); ++k)
    {
        const auto partial = between ({ { 21, 4.0f }, { 45, 2.5f }, { 69, 1.0f } }, (float) k);
        const auto here = inharmonicity (k), up = inharmonicity (juce::jmin (lowest + numKeys - 1, k + 12));
        const auto wide = 0.5f * std::log2 ((1.0f + 4.0f * partial * partial * here) * (1.0f + up) / ((1.0f + partial * partial * up) * (1.0f + here)));
        sum += juce::jmax (0.0f, wide) * 100.0f;
    }
    return (key < 69 ? -sum : sum) * stretch->natural() / 100.0f;
}

void PianoModule::chosen()
{
    const juce::ScopedLock lock (making);
    if (strings != nullptr) return;
    auto s = std::make_unique<Strings>();
    for (int i = 0; i < numKeys; ++i)
    {
        auto& k = s->keys[(size_t) i];
        const auto hz = 440.0f * std::pow (2.0f, (float) (i + lowest - 69) / 12.0f);
        const auto full = juce::jlimit (1, 12, (int) std::ceil (10500.0f / hz / (float) lanes));
        const auto along = 1; // eight partials are enough for a halo, and with the pedal down every key has them
        const int sizes[] { full, full, i + lowest >= 46 ? full : 0, along };
        for (int n = 0; n < Key::numSets; ++n) k.from[n + 1] = k.from[n] + sizes[n];
        k.bundles.resize ((size_t) k.from[Key::numSets]);
    }
    s->board.resize (15);
    s->boardRight.resize (15);
    strings = std::move (s);
    if (rate > 0.0) prepareToPlay (rate, 0);
    else live.store (strings.get(), std::memory_order_release);
}

void PianoModule::prepareToPlay (double sr, int)
{
    const juce::ScopedLock lock (making);
    rate = sr;
    if (strings == nullptr) return;
    auto& s = *strings;
    ++s.version;
    for (int i = 0; i < numKeys; ++i) tune (s, i);

    // The soundboard: resonances close together, which die away sooner the higher they are. What it does to a string that
    // rings is in what was measured of the partials already, so what is heard of it is mostly how it answers the blow.
    auto hz = 40.0f;
    for (size_t b = 0; b < s.board.size(); ++b)
        for (int j = 0; j < lanes; ++j)
        {
            const auto n = (int) b * lanes + j;
            const auto seconds = (n % 3 == 0 ? 0.65f : 0.14f) * (1.0f + 0.3f * luck (n + 900)); // most of it is over at once, and some rings on
            const auto r = std::exp (-6.9f / (seconds * (float) sr)), w = twoPi * juce::jmin (hz, 0.45f * (float) sr) / (float) sr;
            auto& to = s.board[b];
            to.c[j] = r * std::cos (w);
            to.s[j] = r * std::sin (w);
            to.hit[j] = (1.0f - r) * 2.0f;
            const auto size = betweenLog ({ { 60, 0.7f }, { 125, 0.6f }, { 250, 0.6f }, { 500, 0.7f }, { 1000, 1.1f }, { 2000, 1.2f }, { 4000, 2.8f }, { 8000, 2.5f } }, hz) * (n % 3 == 0 ? betweenLog ({ { 50, 5.0f }, { 120, 2.5f }, { 300, 1.4f } }, hz) : 1.0f) * (0.7f + 0.3f * luck (n + 300)) * (n % 4 < 2 ? 1.0f : -1.0f), apart = 0.7f * luck (n + 500);
            to.out[j] = size * (1.0f + apart);
            s.boardRight[b][(size_t) j] = size * (1.0f - apart);
            hz += (15.0f + hz * 0.022f) * (1.0f + 0.5f * luck (n + 100));
        }
    s.loud.reset (sr, 0.03); s.loud.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (volume->natural()));
    s.boardLevel.reset (sr, 0.03); s.boardLevel.setCurrentAndTargetValue (0.16f * board->get() * board->get());
    s.directLevel.reset (sr, 0.03); s.directLevel.setCurrentAndTargetValue (1.0f);
    s.lidAt = -1.0f;
    for (int side = 0; side < 2; ++side) s.spread[side].setUp (sr, side);
    s.pedal = 0.0f; s.soft = s.sostenuto = false;
    live.store (nullptr, std::memory_order_release);
    reset();
    live.store (strings.get(), std::memory_order_release);
}

void PianoModule::reset()
{
    seed = 1;
    if (strings == nullptr) return;
    auto& s = *strings;
    for (auto& k : s.keys)
    {
        for (auto& b : k.bundles) b.clear();
        for (auto& a : k.active) a = 0;
        k.touching = k.down = k.held = k.sostenuto = false;
        k.damped = 1.0f;
        k.phantom = k.loud = 0.0f;
        k.since = 1.0e6f; k.opening = 1.0f; k.thumpAt = -1.0f;
        for (auto& side : k.kept) for (auto& x : side) x = 0.0f;
        for (auto& x : k.gave) x = 0.0f;
        k.didGive = false;
    }
    for (auto& b : s.board) b.clear();
    for (auto& x : s.driven) x = 0.0f;
    for (auto& side : s.halo) for (auto& x : side) x = 0.0f;
    s.filled = 0;
    s.knock = s.knockLow = s.rustle = 0.0f;
    for (auto* f : { &s.low, &s.lidTone, &s.body }) f->clear();
    for (auto& x : s.spread) x.clear();
    for (auto& x : shown) x = 0.0f;
}

/** Works out a key's strings: where every partial is, how long it lasts, and what the hammer does to it. The
    sizes, masses and stiffnesses are near those that A. Chaigne and A. Askenfelt measured (JASA 95, 1994). */
void PianoModule::tune (Strings& s, int i)
{
    auto& k = s.keys[(size_t) i];
    const auto key = (float) (i + lowest);
    const auto sr = (float) rate, dt = 1.0f / sr;
    const auto worn = condition->get();
    const auto cents = centsOf (i + lowest) + worn * worn * 28.0f * luck (i + 40);
    const auto hz = 440.0f * std::pow (2.0f, (key - 69.0f + cents / 100.0f) / 12.0f);
    const auto stiffness = inharmonicity (i + lowest), first = std::sqrt (1.0f + stiffness);
    const auto metres = betweenLog ({ { 21, 2.0f }, { 36, 1.9f }, { 60, 0.62f }, { 96, 0.09f }, { 108, 0.052f } }, key);
    const auto mass = betweenLog ({ { 21, 0.19f }, { 36, 0.035f }, { 60, 0.0039f }, { 96, 0.00047f }, { 108, 0.0003f } }, key);
    const auto tension = 4.0f * mass * metres * hz * hz;
    // The hammer strikes nearer the end at the top
    const auto where = juce::jlimit (0.02f, 0.5f, place->natural() / 100.0f * between ({ { 21, 1.0f }, { 72, 1.0f }, { 96, 0.6f }, { 108, 0.5f } }, key));

    const auto longer = ring->natural() * (1.0f - 0.35f * worn);
    const auto apart = unison->get();
    const auto untuned = juce::jlimit (0.0f, 1.0f, (apart - 0.2f) / 0.8f);     // the strings of a key go their own ways, and are heard as several
    const auto spread = 0.35f + 26.0f * apart * apart * apart + 3.5f * apart; // cents, from one string of a key to the next
    const auto more = 0.9f + 2.0f * apart;                                      // how much of it is in what stays, beside what was measured

    k.mass = betweenLog ({ { 21, 0.0056f }, { 36, 0.0049f }, { 60, 0.003f }, { 96, 0.0022f }, { 108, 0.0019f } }, key);
    k.power = between ({ { 21, 2.3f }, { 36, 2.3f }, { 60, 2.5f }, { 96, 3.0f }, { 108, 3.1f } }, key);
    k.stiff = betweenLog ({ { 21, 3.0e8f }, { 36, 4.0e8f }, { 60, 4.5e9f }, { 96, 1.0e12f }, { 108, 3.0e12f } }, key)
              * std::pow (90.0f, 2.0f * hardness->get() - 1.0f) * std::pow (0.004f, felt->get()) * std::pow (3.0f, worn * luck (i + 700));
    {
        // Felt gets harder the more it is pressed, and more so than those figures say: a soft blow is duller. At a strong one it is as they say
        const auto more = between ({ { 36, 0.0f }, { 48, 0.6f }, { 60, 0.9f }, { 84, 1.3f } }, key);
        const auto press = std::pow ((k.power + 1.0f) * k.mass * 9.0f / (2.0f * k.stiff), 1.0f / (k.power + 1.0f));
        k.stiff /= std::pow (press, more);
        k.power += more;
    }
    k.damperPull = between ({ { 21, 13.0f }, { 48, 28.0f }, { 72, 55.0f }, { 89, 80.0f } }, key);
    k.growling = growl->get() * between ({ { 21, 1.0f }, { 45, 0.6f }, { 64, 0.1f }, { 72, 0.0f } }, key);
    k.level = 0.0105f * betweenLog ({ { 21, 1.6f }, { 48, 2.0f }, { 60, 2.6f }, { 72, 2.9f }, { 96, 4.6f }, { 108, 7.0f } }, key);
    k.giveAll = 0.0f;
    k.opens = between ({ { 52, 0.0f }, { 62, 0.8f }, { 70, 1.0f }, { 85, 1.0f }, { 92, 0.5f }, { 98, 0.0f } }, key);
    {
        const auto w = twoPi * juce::jmin (0.4f * sr, 0.74f * hz) * dt, c = std::cos (w), alpha = std::sin (w) * 0.62f, a0 = 1.0f + alpha;
        k.cut[0] = 0.5f * (1.0f + c) / a0; k.cut[1] = -2.0f * k.cut[0]; k.cut[2] = k.cut[0];
        k.cut[3] = -2.0f * c / a0; k.cut[4] = (1.0f - alpha) / a0;
    }

    const auto top = juce::jmin (13000.0f, 0.45f * sr);
    for (int set = 0; set < Key::numSets; ++set)
        for (int b = k.from[set]; b < k.from[set + 1]; ++b)
            for (int j = 0; j < lanes; ++j)
            {
                auto& to = k.bundles[(size_t) b];
                const auto n = (b - k.from[set]) * lanes + j + 1;
                const auto offset = set == Key::prompt ? 0.0f : set == Key::after ? spread * (0.75f + 0.25f * luck (i * 7 + 3)) : set == Key::after2 ? -spread * (0.7f + 0.3f * luck (i * 7 + 4)) : 0.0f;
                const auto f = (float) n * hz * std::sqrt (1.0f + stiffness * (float) (n * n)) / first * std::pow (2.0f, offset / 1200.0f);
                if (f > top) { to.c[j] = to.s[j] = to.hit[j] = to.seen[j] = to.out[j] = 0.0f; continue; }
                const auto was = measured (pianoTable::pianos[juce::jlimit (0, 2, kind->choiceIndex())], i + lowest, n);
                const auto share = was.share + (0.55f - was.share) * untuned;
                const auto loss = (set == Key::prompt ? was.fast : was.slow * std::pow (was.fast / was.slow, 0.6f * untuned)) * 0.11513f / longer * (1.0f + worn * f / 2000.0f);
                const auto w = twoPi * f, r = std::exp (-loss * dt);
                to.c[j] = r * std::cos (w * dt);
                to.s[j] = r * std::sin (w * dt);
                auto at = std::sin (juce::MathConstants<float>::pi * (float) n * where);
                if (std::abs (at) < 0.2f) at = at < 0.0f ? -0.2f : 0.2f; // felt has a width, and misses no partial altogether
                const auto push = dt * at * 2.0f / (mass * w);
                const auto heard = tension * juce::MathConstants<float>::pi * (float) n / metres * k.level * was.gain * (luck (i + 1300) > 0.0f ? 1.0f : -1.0f); // which way is up doesn't matter, but not every string should push at once
                if (set == Key::along)
                {
                    to.hit[j] = 1.6f * dt * std::sqrt (440.0f / (440.0f + f)); // how much of what the bridge does it takes up in a second
                    to.seen[j] = 0.0f;
                    to.out[j] = f > 4500.0f ? 0.0f : 1.0f;
                }
                else
                {
                    to.hit[j] = push * (set == Key::prompt ? 1.0f - share : (more + (1.0f - more) * untuned) * share * (k.from[Key::after2] == k.from[Key::along] ? 1.0f : set == Key::after ? 0.85f : 0.25f + 0.4f * apart));
                    to.seen[j] = set == Key::prompt ? at : 0.0f;
                    to.out[j] = heard;
                    k.giveAll += to.seen[j] * to.hit[j] * to.s[j];
                }
            }
    k.made = s.version;
}

void PianoModule::strike (Strings& s, int i, float velocity)
{
    auto& k = s.keys[(size_t) i];
    if (k.made != s.version) tune (s, i);
    k.down = true;
    k.held = false;
    const auto range = 0.6f + 3.4f * dynamics->get();
    k.softer = juce::jmax (0.02f, std::pow (juce::jmin (1.0f, velocity / 0.36f), 1.5f));
    k.speed = 2.2f * std::exp (range * (velocity - 0.7f)) * (s.soft ? 0.8f : 1.0f) * (1.0f + 0.25f * condition->get() * random());
    if (! k.touching)
    {
        // It starts where the string is now, so that a key struck again meets one that moves
        auto y = 0.0f;
        for (int b = 0; b < k.from[1]; ++b) for (int j = 0; j < lanes; ++j) y += k.bundles[(size_t) b].seen[j] * k.bundles[(size_t) b].y[j];
        k.hammer = y;
    }
    k.touching = true;
    k.contact = 0;
    k.since = 0.0f;
    k.thumpAt = 0.0f;
    k.thumpSize = k.speed * k.opens * hammerNoise->get();
    for (int set = Key::prompt; set <= Key::after2; ++set) k.active[set] = k.from[set + 1] - k.from[set];

    const auto side = juce::jlimit (0, 2, view->choiceIndex());
    const auto pan = width->get() * ((float) i / (float) (numKeys - 1) - 0.5f) * (side == 0 ? 1.0f : side == 1 ? -0.45f : 1.35f);
    const auto angle = juce::MathConstants<float>::pi * 0.25f * (1.0f + juce::jlimit (-0.9f, 0.9f, pan * 1.3f));
    // A real piano's partials lean to one side or the other, each its own way: about 7 dB, measured
    for (int j = 0; j < lanes; ++j)
    {
        const auto lean = std::pow (10.0f, (j < 2 ? 0.4f : 0.79f) * width->get() * luck (i * lanes + j + 4000)); // right beside left
        const auto l = std::cos (angle), r = std::sin (angle) * lean;
        const auto even = 1.0f / std::sqrt (l * l + r * r);
        k.left[j] = l * even; k.right[j] = r * even;
    }
}

void PianoModule::handle (Strings& s, const juce::MidiMessage& m)
{
    const auto thump = [&] (float size, float seconds, float tone)
    {
        s.knock = juce::jmax (s.knock, size * keyNoise->get());
        s.knockFall = std::exp (-1.0f / (seconds * (float) rate));
        s.knockTone = tone;
    };
    auto n = m.getNoteNumber() - lowest;
    if (m.isNoteOnOrOff()) { while (n < 0) n += 12; while (n >= numKeys) n -= 12; } // beyond the keyboard: an octave nearer
    if (m.isNoteOn()) strike (s, n, m.getFloatVelocity());
    else if (m.isNoteOff())
    {
        auto& k = s.keys[(size_t) n];
        if (! k.down) return;
        k.down = false;
        k.held = true; // only the damper decides, from here on
        if (s.pedal < 0.5f) thump (0.006f, 0.012f, 0.12f);
    }
    else if (m.isControllerOfType (64))
    {
        const auto now = (float) m.getControllerValue() / 127.0f;
        if ((now >= 0.5f) != (s.pedal >= 0.5f)) thump (now >= 0.5f ? 0.03f : 0.02f, 0.05f, 0.04f);
        if (now >= 0.5f && s.pedal < 0.5f) s.rustle = 0.012f * keyNoise->get(); // the felt leaving every string at once
        s.pedal = now;
    }
    else if (m.isControllerOfType (66))
    {
        const auto on = m.getControllerValue() >= 64;
        if (on != s.sostenuto) for (auto& k : s.keys) k.sostenuto = on && k.down;
        s.sostenuto = on;
    }
    else if (m.isControllerOfType (67)) s.soft = m.getControllerValue() >= 64;
    else if (m.isAllNotesOff()) for (auto& k : s.keys) k.down = k.sostenuto = false;
    else if (m.isAllSoundOff()) { s.pedal = 0.0f; s.soft = s.sostenuto = false; reset(); }
}

/** The strings that no damper lies on take up what the bridge carries: all together, and at half the rate, for with the
    pedal down that is every one of them. */
void PianoModule::ringAlong (Strings& s, float along)
{
    constexpr int steps = chunk / 2;
    alignas (32) float sum[steps * lanes] {};
    float in[steps], most = 0.0f;
    for (int t = 0; t < steps; ++t) { in[t] = 0.5f * (s.driven[2 * t] + s.driven[2 * t + 1]); most = juce::jmax (most, std::abs (in[t])); }
    for (auto& k : s.keys)
    {
        auto& ringing = k.active[Key::along];
        const auto open = 1.0f - k.damped;
        const auto stirred = most > 1.0e-5f && open > 0.02f; // below that, what rings goes on by itself
        if (stirred || ringing > 0)
        {
            float mine[steps];
            for (int t = 0; t < steps; ++t) mine[t] = (in[t] - (k.didGive ? 0.5f * along * (k.gave[2 * t] + k.gave[2 * t + 1]) : 0.0f)) * open; // the others, not itself
            auto& b = k.bundles[(size_t) k.from[Key::along]];
            b.runHalf (mine, std::exp (-2.0f * k.damperPull * k.damped / (float) rate), sum, steps);
            const auto energy = b.energy();
            ringing = stirred || energy > 1.0e-11f ? 1 : 0;
            if (ringing == 0) b.clear();
            k.loud = juce::jmax (k.loud, energy);
        }
        if (k.didGive) { std::fill (k.gave, k.gave + chunk, 0.0f); k.didGive = false; }
    }
    for (int side = 0; side < 2; ++side)
    {
        s.halo[side][0] = s.halo[side][steps];
        for (int t = 0; t < steps; ++t)
        {
            auto x = 0.0f;
            for (int j = 0; j < lanes; ++j) x += sum[t * lanes + j] * (side == 0 ? 0.7f : -0.7f) * (j % 2 == side ? 1.2f : -0.75f); // from all around
            s.halo[side][t + 1] = x;
        }
    }
}

void PianoModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    auto* playing = live.load (std::memory_order_acquire);
    if (playing == nullptr) return;
    auto& s = *playing;
    const auto total = buffer.getNumSamples();
    const auto sr = (float) rate, dt = 1.0f / sr;

    // What the strings are made of has changed: they follow a few at a time
    const float wanted[] { hardness->get() + 10.0f * felt->get(), place->get(), length->get() + 10.0f * (float) kind->choiceIndex(), unison->get() + 10.0f * stretch->get(), ring->get(), condition->get(), growl->get() };
    if (! std::equal (std::begin (wanted), std::end (wanted), s.settings)) { std::copy (std::begin (wanted), std::end (wanted), s.settings); ++s.version; }

    s.loud.setTargetValue (juce::Decibels::decibelsToGain (volume->natural()) * 1.0f);
    const auto close = view->choiceIndex() == 2;
    s.boardLevel.setTargetValue (0.16f * board->get() * board->get() * (close ? 0.6f : 1.0f));
    if (s.lidAt != lid->get())
    {
        s.lidAt = lid->get();
        s.low.set (tools::Biquad::highPass, 34.0f, 0.7f, 0.0f, rate);
        s.lidTone.set (tools::Biquad::highShelf, 2300.0f, 0.6f, -15.0f * (1.0f - s.lidAt), rate);
        s.body.set (tools::Biquad::peak, 260.0f, 0.7f, 3.0f * (1.0f - s.lidAt), rate);
    }
    const auto knocking = hammerNoise->get();
    constexpr auto openBy = 3.5f, openTo = 4.5f, thumpLevel = 0.075f; // against recordings of two grands
    const auto along = sympathy->get() * sympathy->get() * sympathy->get() * 0.9f;

    auto event = midi.begin();
    for (int done = 0; done < total;)
    {
        for (; event != midi.end() && (*event).samplePosition <= done; ++event) handle (s, (*event).getMessage());
        auto n = juce::jmin (chunk - s.filled, total - done);
        if (event != midi.end()) n = juce::jlimit (1, n, (*event).samplePosition - done);
        for (int tries = 0; tries < 2; ++tries)
        {
            if (s.keys[(size_t) s.next].made != s.version) tune (s, s.next);
            s.next = (s.next + 1) % numKeys;
        }

        float bridge[chunk] {}, left[chunk] {}, right[chunk] {}, thud[chunk] {};
        const auto settle = 1.0f - std::exp (-(float) n * dt / 0.008f);
        // Half-way down, the dampers only brush the strings
        const auto lifted = juce::jlimit (0.0f, 1.0f, (s.pedal - 0.25f) / 0.5f);
        const auto lying = (1.0f - lifted) * (1.0f - lifted) * (1.0f - lifted);
        for (int i = 0; i < numKeys; ++i)
        {
            auto& k = s.keys[(size_t) i];
            const auto goal = k.down || k.sostenuto || i + lowest >= firstUndamped ? 0.0f : lying;
            k.damped += (goal - k.damped) * settle;
            if (std::abs (goal - k.damped) < 1.0e-3f) k.damped = goal;

            if (k.isQuiet()) { k.loud *= 0.99f; continue; }

            alignas (32) float sum[chunk * lanes] {};
            float own[chunk] {}, l_[chunk], r_[chunk];
            const auto pull = k.damperPull * k.damped;
            auto done2 = 0;
            if (k.touching)
            {
                // Sample by sample, as the hammer and the string push each other
                const auto keep = std::exp (-pull * dt);
                const auto give = dt * dt / k.mass + k.giveAll;
                const auto stiff = k.stiff * k.softer * (s.soft ? 0.4f : 1.0f);
                const auto blow = 0.0011f * knocking * betweenLog ({ { 48, 0.6f }, { 60, 0.6f }, { 84, 1.0f }, { 90, 5.0f }, { 96, 14.0f }, { 102, 30.0f }, { 108, 100.0f } }, (float) (i + lowest));
                for (; done2 < n && k.touching; ++done2)
                {
                    float at[lanes] {};
                    for (int b = 0; b < k.from[Key::along]; ++b)
                    {
                        auto& u = k.bundles[(size_t) b];
                        for (int j = 0; j < lanes; ++j)
                        {
                            const auto p = u.x[j];
                            u.x[j] = keep * (u.c[j] * p - u.s[j] * u.y[j]);
                            u.y[j] = keep * (u.s[j] * p + u.c[j] * u.y[j]);
                            at[j] += u.seen[j] * u.y[j];
                        }
                    }
                    auto y = 0.0f;
                    for (auto a : at) y += a;
                    k.hammer += k.speed * dt;
                    // How far the felt is pressed, once the push that comes from it has moved both sides
                    const auto free = k.hammer - y;
                    auto force = 0.0f;
                    if (free > 0.0f)
                    {
                        auto press = juce::jmin (free, std::pow (free / (give * stiff), 1.0f / k.power));
                        for (int t = 0; t < 5; ++t)
                        {
                            const auto f = stiff * std::pow (press, k.power);
                            press = juce::jlimit (0.0f, free, press - (press + give * f - free) / (1.0f + give * k.power * f / juce::jmax (1.0e-9f, press)));
                        }
                        force = juce::jmax (0.0f, (free - press) / give);
                    }
                    k.hammer -= force * dt * dt / k.mass;
                    k.speed -= force * dt / k.mass;
                    float heard[lanes] {};
                    for (int b = 0; b < k.from[Key::along]; ++b)
                    {
                        auto& u = k.bundles[(size_t) b];
                        for (int j = 0; j < lanes; ++j)
                        {
                            const auto p = u.hit[j] * force;
                            u.x[j] += u.c[j] * p;
                            u.y[j] += u.s[j] * p;
                            heard[j] += u.out[j] * u.y[j];
                        }
                    }
                    for (int j = 0; j < lanes; ++j) sum[done2 * lanes + j] += heard[j];
                    thud[done2] += force * blow;
                    if (++k.contact > (int) (0.02f * sr) || (free <= 0.0f && k.speed < 0.0f)) k.touching = false;
                }
            }
            if (done2 < n)
                for (int set = Key::prompt; set <= Key::after2; ++set)
                {
                    auto& last = k.active[set];
                    for (int b = 0; b < last; ++b)
                        k.bundles[(size_t) (k.from[set] + b)].run (nullptr, std::exp (-pull * (1.0f + 0.25f * (float) b) * dt), sum + done2 * lanes, n - done2);
                    // The highest die first, and then take no more work
                    if (! k.touching && last > 0 && k.bundles[(size_t) (k.from[set] + last - 1)].energy() < 1.0e-11f)
                    {
                        k.bundles[(size_t) (k.from[set] + last - 1)].clear();
                        --last;
                    }
                }
            for (int t = 0; t < n; ++t)
            {
                auto o = 0.0f, l = 0.0f, r = 0.0f;
                for (int j = 0; j < lanes; ++j) { const auto x = sum[t * lanes + j]; o += x; l += x * k.left[j]; r += x * k.right[j]; }
                own[t] = o; l_[t] = l; r_[t] = r;
            }

            if (k.opens > 0.0f)
            {
                k.since += (float) n * dt;
                const auto risen = 1.0f - std::exp (-k.since / 0.0085f);
                const auto dB = k.opens * (-openBy + risen * (openBy + openTo * std::exp (-k.since / 0.22f)));
                const auto to = std::pow (10.0f, 0.05f * dB);
                const auto ease = 1.0f - std::exp (-dt / 0.0008f);
                const auto filter = [&k] (int side, float x)
                {
                    auto* z = k.kept[side];
                    const auto y = k.cut[0] * x + z[0];
                    z[0] = k.cut[1] * x - k.cut[3] * y + z[1];
                    z[1] = k.cut[2] * x - k.cut[4] * y;
                    return x + k.opens * (y - x);
                };
                for (int t = 0; t < n; ++t)
                {
                    k.opening += (to - k.opening) * ease;
                    left[t] += k.opening * filter (0, l_[t]);
                    right[t] += k.opening * filter (1, r_[t]);
                    if (k.thumpAt >= 0.0f)
                    {
                        // The wood takes the blow in some thousandths of a second: a knock well below the note
                        // The wood goes on for some hundredths of a second
                        k.thumpAt += dt;
                        const auto fade = (1.0f - k.thumpAt * k.thumpAt / 0.0225f);
                        if (k.thumpAt >= 0.15f) k.thumpAt = -1.0f;
                        else thud[t] += thumpLevel * k.thumpSize * std::sin (twoPi * 150.0f * k.thumpAt) * fade * std::exp (-k.thumpAt / 0.035f);
                    }
                }
            }
            else for (int t = 0; t < n; ++t) { left[t] += l_[t]; right[t] += r_[t]; }

            // A string that swings wide is pulled tighter twice in each turn, which is heard as a growl in the bass
            if (k.growling > 0.0f)
                for (int t = 0; t < n; ++t)
                {
                    const auto square = own[t] * own[t] * k.growling * 1.6f;
                    k.phantom += (square - k.phantom) * 0.02f * 48000.0f * dt;
                    const auto extra = juce::jlimit (-0.5f, 0.5f, square - k.phantom);
                    own[t] += extra; left[t] += extra * 0.7f; right[t] += extra * 0.7f;
                }

            auto most = 0.0f;
            k.didGive = true;
            for (int t = 0; t < n; ++t)
            {
                bridge[t] += own[t];
                k.gave[s.filled + t] = own[t];
                most = juce::jmax (most, std::abs (own[t]));
            }

            k.loud = juce::jmax (most * most, k.loud * 0.995f);
        }

        // Keys and pedals knock on the wood
        for (int t = 0; t < n; ++t)
        {
            if (s.knock > 1.0e-6f)
            {
                s.knockLow += (random() - s.knockLow) * s.knockTone;
                thud[t] += s.knock * s.knockLow * 6.0f;
                s.knock *= s.knockFall;
            }
            s.driven[s.filled + t] = bridge[t] * along + s.rustle * random();
            const auto h = s.filled + t; // the others, a moment later
            for (int side = 0; side < 2; ++side) (side == 0 ? left : right)[t] += h % 2 == 1 ? s.halo[side][h / 2 + 1] : 0.5f * (s.halo[side][h / 2] + s.halo[side][h / 2 + 1]);
            bridge[t] = bridge[t] * 0.06f + thud[t] * 5.0f;
        }
        s.rustle *= std::exp (-(float) n * dt / 0.05f);
        if (s.rustle < 1.0e-6f) s.rustle = 0.0f;
        s.filled += n;
        if (s.filled == chunk) { ringAlong (s, along); s.filled = 0; }

        alignas (32) float woodLeft[chunk * lanes] {}, woodRight[chunk * lanes] {};
        for (size_t b = 0; b < s.board.size(); ++b) s.board[b].runTwice (bridge, s.boardRight[b].data(), woodLeft, woodRight, n);
        for (int t = 0; t < n; ++t)
        {
            auto wl = 0.0f, wr = 0.0f;
            for (int j = 0; j < lanes; ++j) { wl += woodLeft[t * lanes + j]; wr += woodRight[t * lanes + j]; }
            const auto wood = s.boardLevel.getNextValue() * 3.0f, g = s.loud.getNextValue();
            const auto l = s.spread[0].next (left[t]) + wl * wood, r = s.spread[1].next (right[t]) + wr * wood;
            buffer.setSample (0, done + t, ceiling (g * s.body.tick (0, s.lidTone.tick (0, s.low.tick (0, l)))));
            buffer.setSample (1, done + t, ceiling (g * s.body.tick (1, s.lidTone.tick (1, s.low.tick (1, r)))));
        }
        done += n;
    }
    for (; event != midi.end(); ++event) handle (s, (*event).getMessage());
    for (size_t i = 0; i < numKeys; ++i) shown[i].store (s.keys[i].loud, std::memory_order_relaxed);
}

//==============================================================================
const std::vector<PianoSound>& pianoSounds()
{
    enum { player, audience, closeBy };
    enum { stage = 1, upright };
    static const std::vector<PianoSound> sounds {
        { "Modelled Piano", "Modelled grands", {} },
        { "Concert Grand", "Modelled grands", { { "kind", stage }, { "length", 2.4f }, { "hardness", 0.52f }, { "lid", 1 }, { "board", 0.5f }, { "sympathy", 0.6f }, { "view", audience }, { "width", 0.8f }, { "volume", 0.5f } } },
        { "Bright Pop Grand", "Modelled grands", { { "hardness", 0.68f }, { "lid", 1 }, { "dynamics", 0.35f }, { "board", 0.4f }, { "view", closeBy }, { "sympathy", 0.4f } } },
        { "Warm Ballad Grand", "Modelled grands", { { "kind", stage }, { "length", 2.1f }, { "hardness", 0.36f }, { "lid", 0.6f }, { "sympathy", 0.65f }, { "ring", 1.15f }, { "volume", 0.5f } } },
        { "Parlour Grand", "Modelled grands", { { "kind", stage }, { "length", 1.7f }, { "hardness", 0.5f }, { "lid", 0.75f }, { "board", 0.6f }, { "growl", 0.45f }, { "width", 0.6f }, { "volume", 0.5f } } },
        { "Baby Grand, Lid Closed", "Modelled grands", { { "length", 1.9f }, { "hardness", 0.45f }, { "lid", 0.15f }, { "board", 0.65f }, { "ring", 0.85f } } },
        { "Rock Grand", "Modelled grands", { { "hardness", 0.8f }, { "dynamics", 0.25f }, { "growl", 0.7f }, { "lid", 1 }, { "sympathy", 0.3f } } },
        { "Jazz Trio", "Modelled grands", { { "kind", stage }, { "length", 2.1f }, { "hardness", 0.58f }, { "ring", 0.85f }, { "view", closeBy }, { "width", 0.5f }, { "dynamics", 0.5f }, { "volume", 0.5f } } },

        { "Upright", "Modelled uprights", { { "kind", upright }, { "length", 1.3f }, { "unison", 0.22f }, { "lid", 0.8f }, { "board", 0.6f }, { "width", 0.5f }, { "keyNoise", 0.45f } } },
        { "Felt Piano", "Modelled uprights", { { "kind", upright }, { "length", 1.3f }, { "felt", 0.6f }, { "hardness", 0.42f }, { "unison", 0.24f }, { "condition", 0.12f }, { "lid", 0.7f }, { "board", 0.6f }, { "hammerNoise", 0.7f }, { "keyNoise", 0.85f }, { "view", closeBy }, { "dynamics", 0.35f }, { "volume", 2 } } },
        { "Honky-Tonk", "Modelled uprights", { { "kind", upright }, { "length", 1.3f }, { "unison", 0.62f }, { "hardness", 0.66f }, { "condition", 0.25f }, { "lid", 0.9f }, { "width", 0.4f }, { "volume", -1.5f } } },
        { "Tack Piano", "Modelled uprights", { { "kind", upright }, { "length", 1.3f }, { "hardness", 0.95f }, { "unison", 0.42f }, { "condition", 0.15f }, { "dynamics", 0.25f }, { "ring", 0.8f }, { "hammerNoise", 0.6f }, { "lid", 1 } } },
        { "Left in the Barn", "Modelled uprights", { { "kind", upright }, { "length", 1.2f }, { "condition", 1 }, { "unison", 0.6f }, { "hardness", 0.55f }, { "lid", 0.4f }, { "ring", 0.8f }, { "keyNoise", 0.8f }, { "hammerNoise", 0.6f }, { "volume", -1 } } },
        { "Practice Pedal", "Modelled uprights", { { "kind", upright }, { "length", 1.3f }, { "felt", 0.4f }, { "lid", 0.45f }, { "board", 0.65f }, { "keyNoise", 0.6f } } },

        { "Fortepiano", "Modelled oddities", { { "kind", upright }, { "length", 1.9f }, { "hardness", 0.66f }, { "ring", 0.45f }, { "growl", 0.1f }, { "sympathy", 0.25f }, { "lid", 0.9f }, { "stretch", 40 }, { "width", 0.6f }, { "volume", 2 } } },
        { "Endless Strings", "Modelled oddities", { { "kind", stage }, { "length", 2.6f }, { "ring", 5 }, { "sympathy", 0.9f }, { "hardness", 0.38f }, { "volume", -1.5f } } },
        { "Struck in the Middle", "Modelled oddities", { { "place", 50 }, { "ring", 1.6f }, { "sympathy", 0.6f } } },
        { "Glass Hammers", "Modelled oddities", { { "hardness", 0.95f }, { "place", 5 }, { "ring", 1.5f }, { "growl", 0 }, { "board", 0.3f }, { "dynamics", 0.45f } } },
        { "Music Room Ghost", "Modelled oddities", { { "kind", upright }, { "length", 1.3f }, { "felt", 0.8f }, { "ring", 3 }, { "sympathy", 1 }, { "lid", 0.35f }, { "board", 0.4f } } },
        { "Short Wires", "Modelled oddities", { { "kind", upright }, { "length", 1 }, { "stretch", 200 }, { "place", 25 }, { "hardness", 0.7f }, { "ring", 0.6f }, { "unison", 0.35f } } },
        { "Wooden Marimba", "Modelled oddities", { { "ring", 0.2f }, { "hardness", 0.38f }, { "place", 40 }, { "sympathy", 0 }, { "board", 1 }, { "hammerNoise", 1 }, { "growl", 0 }, { "volume", 6 } } },
    };
    return sounds;
}

} // namespace ek
