// The advanced delay: when its echoes come, how loud, what is inside them, and that it never runs away.

#include "Tests.h"
#include "core/SavedFormat.h"
#include "effects/DelayAdvanced.h"
#include "ui/EffectViews.h"

static void feed (DelayAdvanced& d, const Sound& x, Sound& y, int block = 128, const std::function<void (int)>& perBlock = {})
{
    juce::AudioBuffer<float> b (2, block);
    juce::MidiBuffer none;
    for (size_t i = 0; i + (size_t) block <= x[0].size(); i += (size_t) block)
    {
        if (perBlock) perBlock ((int) (i / (size_t) block));
        for (int ch = 0; ch < 2; ++ch) b.copyFrom (ch, 0, x[(size_t) ch].data() + i, block);
        d.process (b, none);
        for (int ch = 0; ch < 2; ++ch) y[(size_t) ch].insert (y[(size_t) ch].end(), b.getReadPointer (ch), b.getReadPointer (ch) + block);
    }
}
static Sound clickAt (size_t at, size_t length, float l, float r) { Sound x; for (auto& c : x) c.resize (length); x[0][at] = l; x[1][at] = r; return x; }
static Sound answer (DelayAdvanced& d, size_t length, float l = 0.5f, float r = 0.5f, size_t at = 0, double sr = 48000.0)
{
    d.prepare (sr, 128);
    Sound y;
    feed (d, clickAt (at, length, l, r), y);
    return y;
}
/** Where there is anything louder than a little, and how loud. */
static std::vector<std::pair<int, float>> echoesIn (const std::vector<float>& x, float least = 0.003f)
{
    std::vector<std::pair<int, float>> v;
    for (size_t i = 0; i < x.size(); ++i) if (std::abs (x[i]) > least) v.emplace_back ((int) i, x[i]);
    return v;
}
static juce::String told (const std::vector<std::pair<int, float>>& v)
{
    juce::StringArray s;
    for (size_t i = 0; i < juce::jmin<size_t> (v.size(), 8); ++i) s.add (juce::String (v[i].first) + ": " + juce::String (v[i].second, 3));
    return s.joinIntoString (", ");
}
static const Module::Settings onlyEchoes { { "dry", 0 }, { "wet", 1 }, { "lUnit", 1 }, { "rUnit", 1 }, { "mUnit", 1 }, { "lLength", 6000 }, { "rLength", 9600 }, { "mLength", 4000 }, { "lFeedback", 0.5f }, { "rFeedback", 0.5f }, { "mFeedback", 0.5f } };
static Module::Settings with (Module::Settings more) { auto s = onlyEchoes; s.insert (s.end(), more.begin(), more.end()); return s; }
static bool isAt (const std::vector<std::pair<int, float>>& v, const std::vector<std::pair<int, float>>& wanted, float off = 0.004f)
{
    if (v.size() < wanted.size()) return false;
    for (size_t i = 0; i < wanted.size(); ++i) if (v[i].first != wanted[i].first || std::abs (v[i].second - wanted[i].second) > off) return false;
    return true;
}

EK_TEST ("when the advanced delay's echoes come")
{
    DelayAdvanced d;
    d.apply (onlyEchoes);
    const auto length = [&d] (const char* id) { return juce::roundToInt (d.param (id).natural()); };
    const auto a = length ("lLength"), b = length ("rLength");
    check (std::abs (a - 6000) < 20 && std::abs (b - 9600) < 30, "lengths in samples: " + juce::String (a) + ", " + juce::String (b));
    auto y = answer (d, 48000);
    auto l = echoesIn (y[0]), r = echoesIn (y[1]);
    check (isAt (l, { { a, 0.5f }, { 2 * a, 0.25f }, { 3 * a, 0.125f }, { 4 * a, 0.0625f } }), "left goes round by itself, to the sample: " + told (l));
    check (isAt (r, { { b, 0.5f }, { 2 * b, 0.25f }, { 3 * b, 0.125f } }), "and so does right: " + told (r));

    d.apply (with ({ { "lPhase", 0.5f } }));
    l = echoesIn (answer (d, 48000)[0]);
    check (isAt (l, { { a - a / 2, 0.5f }, { a - a / 2 + a, 0.25f }, { a - a / 2 + 2 * a, 0.125f } }), "a phase of 50% comes in between: " + told (l));

    d.apply (with ({ { "leftToRight", 1 }, { "lFeedback", 0 }, { "rFeedback", 0 }, { "lLimit", 6 }, { "rLimit", 6 } }));
    y = answer (d, 48000, 0.5f, 0.0f);
    l = echoesIn (y[0]); r = echoesIn (y[1]);
    check (l.size() == 1 && isAt (r, { { a + b, 0.5f } }) && r.size() == 1, "from left to right, and on from there: " + told (l) + "; " + told (r));

    // A quarter turn hands each to the other, and any turn keeps what there is as loud
    d.apply (with ({ { "turnLR", 90 }, { "rLength", 6000 }, { "lFeedback", 1 }, { "rFeedback", 1 }, { "lLimit", 6 }, { "rLimit", 6 } }));
    y = answer (d, 48000, 0.5f, 0.0f);
    check (std::abs (y[0][(size_t) a] - 0.5f) < 0.001f && std::abs (y[1][(size_t) a]) < 0.001f && std::abs (y[0][(size_t) (2 * a)]) < 0.001f && std::abs (std::abs (y[1][(size_t) (2 * a)]) - 0.5f) < 0.001f, "turned by 90 degrees they change sides");
    d.apply (with ({ { "turnLR", 35 }, { "turnLM", -70 }, { "turnMR", 130 }, { "rLength", 6000 }, { "mLength", 6000 }, { "lFeedback", 1 }, { "mFeedback", 1 }, { "rFeedback", 1 }, { "mLevel", 1 }, { "lBalance", 0 }, { "lPan", 0 }, { "mPan", 0 }, { "rPan", 0 }, { "mInput", 0 }, { "rInput", 0 } }));
    d.prepare (48000, 128);
    {
        // What the three hold together, from one time round to the next, by asking each alone
        auto sum = [&] (int turn)
        {
            auto s = 0.0;
            for (auto* only : { "lLevel", "mLevel", "rLevel" })
            {
                for (auto* id : { "lLevel", "mLevel", "rLevel" }) d.param (id).set (juce::String (id) == only ? 1.0f : 0.0f);
                s += juce::square (answer (d, 48000, 0.5f, 0.0f)[0][(size_t) (turn * a)]);
            }
            return s;
        };
        const auto first = sum (1), later = sum (6);
        check (first > 0.01 && std::abs (later / first - 1.0) < 0.01, "three lines turned into each other stay as loud: " + juce::String (later / first, 4));
    }

    // The middle one, which takes both sides and is heard in the middle
    d.apply (with ({ { "lLevel", 0 }, { "rLevel", 0 }, { "mLevel", 1 } }));
    y = answer (d, 48000);
    const auto c = length ("mLength");
    check (isAt (echoesIn (y[0]), { { c, 0.3536f }, { 2 * c, 0.1768f } }) && y[0] == y[1], "the middle line: " + told (echoesIn (y[0])));

    // By the tempo
    d.apply (with ({ { "lUnit", 2 }, { "lLength", 3 }, { "rUnit", 3 }, { "rLength", 4 } }));
    d.clock.tempo = 100.0;
    y = answer (d, 48000);
    check (echoesIn (y[0]).front().first == 21600 && echoesIn (y[1]).front().first == 19200, "a dotted eighth, and a third of a half, at 100: " + told (echoesIn (y[0])) + "; " + told (echoesIn (y[1])));
    d.clock.tempo = 120.0;

    // Backwards: a later click is heard sooner. The time is cut into pieces as long as the line
    d.apply (with ({ { "heard", 1 }, { "lFeedback", 0 }, { "rFeedback", 0 } }));
    d.prepare (48000, 128);
    {
        Sound x = clickAt (0, 48000, 0, 0), out;
        x[0][(size_t) a + 1000] = 0.5f; x[0][(size_t) a + 2500] = 0.25f;
        feed (d, x, out);
        l = echoesIn (out[0]);
        check (l.size() == 2 && std::abs (l[0].second - 0.25f) < 0.01f && std::abs (l[1].second - 0.5f) < 0.01f && l[1].first - l[0].first == 1500, "backwards, the last comes first: " + told (l));
        const auto twice = l.empty() ? 0 : l[0].first;
        check (twice > 2 * a && twice < 3 * a, "in the next stretch");
    }
    // Back and forth: one stretch each way
    d.apply (with ({ { "heard", 2 }, { "lFeedback", 0 }, { "rFeedback", 0 } }));
    d.prepare (48000, 128);
    {
        Sound x = clickAt (0, 48000, 0, 0), out;
        for (size_t k = 0; k < 4; ++k) { x[0][k * (size_t) a + 1000] = 0.5f; x[0][k * (size_t) a + 2500] = 0.25f; }
        feed (d, x, out);
        l = echoesIn (out[0]);
        auto same = 0, turned = 0;
        for (size_t i = 0; i + 1 < l.size(); ++i) { const auto gap = l[i + 1].first - l[i].first; if (gap == 1500) ++(l[i].second > l[i + 1].second ? same : turned); }
        check (same >= 1 && turned >= 1, "back and forth, in turn: " + told (l));
    }

    // The picture tells the same
    d.apply (onlyEchoes);
    d.prepare (48000, 128);
    auto shown = d.echoes (1.0);
    shown.erase (std::remove_if (shown.begin(), shown.end(), [] (const auto& e) { return e.line != DelayAdvanced::left; }), shown.end());
    check (shown.size() >= 4 && std::abs (shown[0].at * 48000 - a) < 1 && std::abs (shown[1].at * 48000 - 2 * a) < 1 && std::abs (shown[1].level - 0.5) < 0.01, "the picture shows them where they are");

    // The first sample counts, and what was there before it was switched off doesn't come back
    d.reset();
    Sound quiet;
    feed (d, clickAt (0, 24000, 0, 0), quiet);
    check (echoesIn (quiet[0], 0.0f).empty(), "nothing is left after a reset");
}

EK_TEST ("filters, limits and the order inside the advanced delay")
{
    DelayAdvanced d;
    const auto levelAt = [] (const std::vector<float>& x, int from, int length, double hz)
    {
        std::complex<double> sum;
        for (int i = 0; i < length; ++i) sum += (double) x[(size_t) (from + i)] * std::polar (1.0, -juce::MathConstants<double>::twoPi * hz * i / 48000.0);
        return 20.0 * std::log10 (std::abs (sum) + 1.0e-9);
    };
    d.apply (with ({ { "lFilter", 1 }, { "lCutoff", 1000 }, { "lFeedback", 1 }, { "lLimit", 6 } }));
    const auto a = juce::roundToInt (d.param ("lLength").natural());
    auto y = answer (d, 48000);
    const auto fell = [&] (int echo) { return levelAt (y[0], echo * a - 20, a - 40, 3000) - levelAt (y[0], a - 20, a - 40, 3000); };
    const auto once = fell (2), twice = fell (3);
    check (once < -17 && once > -22 && std::abs (twice - 2 * once) < 0.5, "each time round it is filtered once more: " + juce::String (once, 1) + ", " + juce::String (twice, 1) + " dB");
    check (std::abs (levelAt (y[0], 3 * a - 20, a - 40, 100) - levelAt (y[0], a - 20, a - 40, 100)) < 0.3, "and what it lets through stays");
    d.param ("lStages").set (Module::positionOf (d.param ("lStages"), 2));
    y = answer (d, 48000);
    check (std::abs (fell (2) - 3 * once) < 1.0, "three in a row fall three times as steeply: " + juce::String (fell (2), 1));

    // Loud things stop at the limit, soft ones don't notice it
    d.apply (with ({ { "lLimit", -12 }, { "lFeedback", 1 } }));
    y = answer (d, 48000, 2.0f, 0.0f);
    const auto limit = juce::Decibels::decibelsToGain (-12.0f);
    check (y[0][(size_t) a] > 1.5f && y[0][(size_t) (2 * a)] <= limit * 1.001f && y[0][(size_t) (2 * a)] > 0.9f * limit, "a loud one comes back at the limit: " + juce::String (y[0][(size_t) (2 * a)], 3));
    y = answer (d, 48000, 0.1f, 0.0f);
    check (std::abs (y[0][(size_t) (4 * a)] - 0.1f) < 1.0e-4f, "a soft one as it was");

    // The order is heard: a limit before a filter that rings, or after it
    const auto peakOf = [&] (float order)
    {
        d.apply (with ({ { "lFilter", 1 }, { "lCutoff", 500 }, { "lResonance", 1 }, { "lFeedback", 1 }, { "lLimit", -12 }, { "order", order } }));
        d.prepare (48000, 128);
        Sound x = clickAt (0, 48000, 0, 0), out;
        for (size_t i = 0; i < x[0].size(); ++i) x[0][i] = 0.05f * (float) std::sin (juce::MathConstants<double>::twoPi * 500 * (double) i / 48000);
        feed (d, x, out);
        float p = 0; for (size_t i = 24000; i < out[0].size(); ++i) p = juce::jmax (p, std::abs (out[0][i]));
        return p;
    };
    const auto last = peakOf (0), first = peakOf (4);
    check (last < 0.06f + limit && first > 2.0f * last, "filter then limit, " + juce::String (last, 3) + ", or limit then filter, " + juce::String (first, 3));

    // Everything at its most, for a minute, and with every way through it
    juce::Random r (2);
    auto loudest = 0.0f;
    auto finite = true;
   #if defined (EASYKEYS_SLOWED)
    const int blocks = 2500;
   #else
    const int blocks = 48000 * 60 / 128;
   #endif
    for (int way = 0; way < 2; ++way)
    {
        for (auto* p : d.params()) p->set (1.0f);
        d.param ("freeze").set (0.0f);
        d.param ("duck").set (0.0f);
        d.param ("dry").set (0.0f);
        d.param ("joins").set (0.0f);
        d.param ("longest").set (0.0f);
        d.putInside (0, "harmonizer"); d.putInside (1, "chorus");
        d.prepare (48000, 128);
        juce::AudioBuffer<float> b (2, 128);
        juce::MidiBuffer none;
        for (int k = 0; k < blocks / 2; ++k)
        {
            if (way == 1 && k % 50 == 0) { auto* p = d.params()[(size_t) r.nextInt ((int) d.params().size())]; if (p->spec.id != "dry") p->set (r.nextFloat()); }
            for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < 128; ++i) b.setSample (ch, i, 2.0f * r.nextFloat() - 1.0f);
            d.process (b, none);
            finite = finite && isFinite (b);
            loudest = juce::jmax (loudest, b.getMagnitude (0, 128));
        }
    }
    check (finite && loudest < 30.1f, // three lines at +12 dB, twice as loud, and what reading between samples can add
           "at its most it stays within the limit: " + juce::String (loudest));
    d.apply (onlyEchoes);
    d.prepare (48000, 128);
    juce::AudioBuffer<float> b (2, 128); juce::MidiBuffer none;
    b.clear(); b.setSample (0, 5, std::numeric_limits<float>::quiet_NaN());
    d.process (b, none);
    Sound after;
    feed (d, clickAt (0, 24000, 0.5f, 0.5f), after);
    check (std::all_of (after[0].begin(), after[0].end(), [] (float v) { return std::isfinite (v); }) && echoesIn (after[0]).size() >= 2, "something that is no number doesn't stay, and echoes go on after it");
}

EK_TEST ("playing with the advanced delay")
{
    const auto cornerOf = [] (const std::vector<float>& x) { float m = 0; for (size_t i = 2; i < x.size(); ++i) m = juce::jmax (m, std::abs (x[i] - 2.0f * x[i - 1] + x[i - 2])); return m; };
    DelayAdvanced d;
    Sound tone;
    for (auto& c : tone) { c.resize (48000 * 4); for (size_t i = 0; i < c.size(); ++i) c[i] = 0.2f * (float) std::sin (juce::MathConstants<double>::twoPi * 150 * (double) i / 48000) * juce::jmin (1.0f, (float) i / 2000.0f); }
    const auto steady = cornerOf (tone[0]);
    juce::Random r (4);
    const auto sharpest = [&] (Module::Settings s, const std::function<void (int)>& change)
    {
        d.apply (s);
        d.prepare (48000, 128);
        Sound y;
        feed (d, tone, y, 128, [&] (int b) { if (b > 400 && b % 40 == 3) change (b); });
        return cornerOf (y[0]);
    };
    for (auto* id : { "lLength", "lPhase", "lFeedback", "lLevel", "lPan", "lBalance", "lCutoff", "lFilter", "lStages", "lLimit", "heard", "back", "turnLR", "leftToRight", "dry", "wet", "freeze", "pre", "joins", "duck", "lUnit" })
    {
        const auto most = sharpest (with ({ { "dry", 1 }, { "lFilter", 1 } }), [&] (int) { d.param (id).set (r.nextFloat()); });
        check (most < 12.0f * steady + 0.002f, juce::String (id) + " can be changed without a click: " + juce::String (most, 5) + ", " + juce::String (steady, 5) + " as it is");
    }
    check (sharpest (with ({ { "dry", 1 }, { "inertia", 0.5f }, { "lFeedback", 0 }, { "rFeedback", 0 } }), [&] (int) { d.param ("lLength").set (0.7f + 0.3f * r.nextFloat()); }) < 12.0f * steady, "nor with inertia");
    check (sharpest (with ({ { "dry", 1 } }), [&] (int) { d.clock.tempo = 90 + r.nextInt (60); }) < 12.0f * steady, "nor when the tempo changes");
    d.clock.tempo = 120.0;
    for (auto* type : { "chorus", "eq", "" })
    {
        // One that is new comes after others that still sound. Few repeats, as three in a row can add more than is taken away
        const auto sound = with ({ { "dry", 1 }, { "lFeedback", 0.15f }, { "rFeedback", 0.15f } });
        const auto put = [&] (int b) { d.putInside (b % 3, type); };
        const auto changing = sharpest (sound, put);
        check (changing < 12.0f * steady, juce::String ("nor by putting effects inside: ") + type + " " + juce::String (changing, 5));
    }
    check (sharpest (with ({ { "dry", 1 }, { "lLength", 1500 } }), [&] (int b) { d.param ("longest").set (b % 160 > 80 ? 0.34f : 0.0f); }) < 12.0f * steady, "nor with longer lines");

    // With inertia a new length bends the pitch on the way there, and it does arrive
    d.apply (with ({ { "inertia", 0.3f } }));
    d.prepare (48000, 128);
    Sound y;
    feed (d, clickAt (0, 9600, 0, 0), y);
    d.param ("lLength").set (Module::positionOf (d.param ("lLength"), 12000));
    feed (d, clickAt (0, 48000 * 4, 0, 0), y);
    Sound late;
    feed (d, clickAt (0, 24000, 0.5f, 0), late);
    const auto l = echoesIn (late[0]);
    check (! l.empty() && l[0].first == juce::roundToInt (d.param ("lLength").natural()), "it gets to the new length, to the sample: " + told (l));

    // Frozen, it goes round as it is for as long as one likes, and nothing new gets in
    d.apply (with ({ { "lFeedback", 0.2f } }));
    d.prepare (48000, 128);
    const auto a = (size_t) juce::roundToInt (d.param ("lLength").natural());
    Sound in = clickAt (100, 128 * 20, 0.5f, 0), out;
    feed (d, in, out);
    d.param ("freeze").set (1.0f);
    feed (d, clickAt (30000, 128 * 800, 0.5f, 0.5f), out);
    check (d.isBusy(), "a frozen one doesn't sleep");
    const auto one = std::abs (out[0][100 + a]), much = std::abs (out[0][100 + 15 * a]);
    check (one > 0.4f && std::abs (one - much) < 0.02f, "frozen, the fifteenth is as loud as the first: " + juce::String (one, 3) + ", " + juce::String (much, 3));
    check (echoesIn (std::vector<float> (out[0].begin() + 128 * 20 + 30000 + 1, out[0].end()), 0.01f).size() < 20, "and nothing is added");

    // A sound waits for an echo that is long in coming
    d.apply ({ { "longest", 2 }, { "lLength", 9000 }, { "rLength", 9000 } });
    d.prepare (48000, 128);
    check (! d.isBusy(), "silent, it may sleep");
    Sound start;
    feed (d, clickAt (0, 48000 * 5, 0.5f, 0.5f), start);
    check (d.isBusy(), "nine seconds later there is still something to come");
    feed (d, clickAt (0, 48000 * 5, 0, 0), start);
    check (echoesIn (start[0]).size() >= 2 && std::abs (echoesIn (start[0])[1].first - 432000) < 400, "and it comes: " + told (echoesIn (start[0])));

    // A controller moves settings on the audio thread, which can't make longer lines itself
    d.apply (with ({ { "lUnit", 0 }, { "lLength", 3000 }, { "lFeedback", 0 } }));
    d.prepare (48000, 128);
    std::thread ([&] { d.param ("longest").set (Module::positionOf (d.param ("longest"), 1)); }).join();
    std::vector<std::pair<int, float>> late3;
    const auto isLonger = [&] // the lines are made in the message thread's own time, and changed over between two sounds
    {
        Sound longer;
        feed (d, clickAt (0, 48000 * 4, 0.5f, 0), longer);
        late3 = echoesIn (longer[0]);
        return late3.size() == 1 && std::abs (late3[0].first - 144000) < 100;
    };
    check (waitFor (isLonger, 10000), "a controller can make the lines longer: " + told (late3));

    // Ducking and giving way
    for (auto* id : { "duck", "joins" })
    {
        const auto loud = [&] (float v) { d.apply (with ({ { "lLength", 3200 }, { "lFeedback", 0.9f } })); d.param (id).set (v); d.prepare (48000, 128); Sound o; feed (d, tone, o); double s = 0; for (size_t i = 96000; i < 192000; ++i) s += o[0][i] * o[0][i]; return s; };
        check (loud (1.0f) < 0.5 * loud (0.0f), juce::String (id) + " turns the echoes down while something is played");
    }
}

EK_TEST ("effects inside the advanced delay")
{
    DelayAdvanced d;
    const auto can = DelayAdvanced::canBeInside();
    check (can.size() >= 15 && std::none_of (can.begin(), can.end(), [] (const ModuleInfo& t) { return t.id == "delayadv" || t.id == "pedalboard"; }), "most effects can go inside, but not another of its kind: " + juce::String ((int) can.size()));
    check (d.putInside (0, "pedalboard") == nullptr && d.putInside (3, "chorus") == nullptr && d.putInside (0, "nonsense") == nullptr && d.inner().empty(), "others are refused");

    // An octave up each time round
    for (const auto& p : d.factoryPresets()) if (p.name == "Climbing") d.applyPreset (p);
    check (d.inner().size() == 1 && d.inner()[0]->info.id == "harmonizer", "a preset brings its effect");
    d.param ("dry").set (0.0f);
    d.param ("lFilter").set (0.0f); d.param ("rFilter").set (0.0f);
    d.param ("lLength").set (Module::positionOf (d.param ("lLength"), 500));
    d.prepare (48000, 128);
    Sound x = clickAt (0, 96000, 0, 0), y;
    for (size_t i = 0; i < 16000; ++i) x[0][i] = 0.3f * (float) std::sin (juce::MathConstants<double>::twoPi * 300 * (double) i / 48000) * (float) std::sin (juce::MathConstants<double>::pi * (double) i / 16000);
    feed (d, x, y);
    const auto at = [&] (int echo, double hz) { std::complex<double> s; for (int i = 0; i < 20000; ++i) s += (double) y[0][(size_t) (echo * 24000 + i)] * std::polar (1.0, -juce::MathConstants<double>::twoPi * hz * i / 48000.0); return std::abs (s); };
    check (at (1, 300) > 10 * at (1, 600) && at (2, 600) > 3 * at (2, 300) && at (3, 1200) > 3 * at (3, 600), "each echo is an octave higher than the one before");

    // Saved with it, with what moves them
    d.putInside (2, "reverb");
    d.inner()[0]->param ("tone").set (0.4f);
    d.inner()[1]->onOff.learn (Param::codeOf (1, 30));
    d.inner()[1]->enabled = false;
    const auto state = d.saveState();
    DelayAdvanced e;
    e.loadState (*state);
    check (e.saveState()->toString() == state->toString() && e.inside (1) == nullptr && e.inside (2) != nullptr && ! e.inside (2)->enabled && e.inside (2)->onOff.learned.code == Param::codeOf (1, 30), "comes back the same");
    e.apply ({});
    check (e.inner().empty(), "a fresh one has none");
    const auto was = d.changeCount();
    d.inner()[0]->param ("tone").set (0.6f);
    check (d.changeCount() != was, "a change inside is a change to the delay");

    // In a song, its settings are found by controllers
    Song song;
    auto& chain = song.current().keysplit.parts()[0]->chain;
    auto* in = dynamic_cast<DelayAdvanced*> (chain.addEffect ("delayadv", 0));
    check (in != nullptr, "it is among the effects");
    if (in == nullptr) return;
    auto* wah = in->putInside (1, "wah");
    auto found = false;
    song.forEachControl ([&] (Param& p) { found = found || &p == &wah->param ("mix"); });
    check (found, "a controller reaches what is inside");
    check (chain.saveState()->getIntAttribute ("format") == 5, "a sound with one needs an EasyKeys that has it");

    // Every one that there is, at both ends
    for (const auto& t : can)
    {
        d.apply ({});
        auto* m = d.putInside (0, t.id);
        check (m != nullptr, t.name + " goes inside");
        if (m == nullptr) continue;
        d.prepare (48000, 128);
        for (float v : { 0.0f, 1.0f })
        {
            for (auto* p : m->params()) p->set (v);
            Sound s;
            feed (d, clickAt (0, 24000, 0.5f, 0.5f), s);
            check (std::all_of (s[0].begin(), s[0].end(), [] (float q) { return std::isfinite (q) && std::abs (q) < 9.0f; }), t.name + " inside is steady");
        }
    }

    // While it plays, on two threads
    d.apply ({});
    d.prepare (48000, 128);
    std::atomic<bool> stop { false }, fine { true };
    std::thread audio ([&]
    {
        juce::AudioBuffer<float> b (2, 128); juce::MidiBuffer none; juce::Random q (1);
        while (! stop)
        {
            for (int i = 0; i < 128; ++i) { b.setSample (0, i, q.nextFloat() - 0.5f); b.setSample (1, i, q.nextFloat() - 0.5f); }
            d.process (b, none);
            if (! isFinite (b)) fine = false;
        }
    });
    juce::Random r (6);
    for (int i = 0; i < 300; ++i)
    {
        switch (r.nextInt (5))
        {
            case 0: d.putInside (r.nextInt (3), can[(size_t) r.nextInt ((int) can.size())].id); break;
            case 1: d.putInside (r.nextInt (3), {}); break;
            case 2: d.param ("longest").set (0.34f * (float) r.nextInt (2)); break;
            case 3: d.applyPreset (d.factoryPresets()[(size_t) r.nextInt ((int) d.factoryPresets().size())]); break;
            default: d.params()[(size_t) r.nextInt ((int) d.params().size() - 1)]->set (r.nextFloat()); break;
        }
        d.inner();
        juce::Thread::sleep (1);
    }
    stop = true;
    audio.join();
    check (fine, "changing it while it plays is safe");
}

EK_TEST ("the advanced delay's presets and panel")
{
    DelayAdvanced d;
    std::set<juce::String> names, groups; juce::String group;
    for (const auto& p : d.factoryPresets())
    {
        check (names.insert (p.name).second, p.name + " is there once");
        if (p.group != group) { group = p.group; check (groups.insert (group).second, "each part of the menu is in one piece: " + group); }
        d.applyPreset (p);
        d.prepare (48000, 128);
        Sound x = clickAt (0, 48000 * 4, 0, 0), y;
        for (int n = 0; n < 4; ++n) for (size_t i = 0; i < 6000; ++i) for (auto& c : x) c[(size_t) n * 24000 + i] = 0.3f * (float) std::sin (juce::MathConstants<double>::twoPi * 220 * (1 + n) * (double) i / 48000) * (1.0f - (float) i / 6000.0f);
        feed (d, x, y);
        float peak = 0, after = 0;
        for (size_t i = 0; i < y[0].size(); ++i) { const auto v = juce::jmax (std::abs (y[0][i]), std::abs (y[1][i])); peak = juce::jmax (peak, v); if (i > 80000) after = juce::jmax (after, v); }
        check (peak < 1.5f && after > 0.005f, p.name + " echoes, and not too loud: " + juce::String (peak, 2) + ", then " + juce::String (after, 3));
    }
    check (names.size() >= 15, "there are some to start from");

    // Each effect's knobs are whole inside the delay's own panel
    ModulePanel panel (d);
    panel.setSize (1020, 480);
    d.apply ({});
    panel.showPage (2);
    InsideView* view = nullptr;
    std::function<void (juce::Component&)> look = [&] (juce::Component& c) { for (auto* child : c.getChildren()) { if (auto* v = dynamic_cast<InsideView*> (child)) view = v; look (*child); } };
    look (panel);
    check (view != nullptr, "there are places for them");
    if (view == nullptr) return;
    for (const auto& t : DelayAdvanced::canBeInside())
    {
        d.putInside (0, t.id);
        view->choose (0);
        check (view->shownPanel() != nullptr && &view->shownPanel()->shows() == d.inside (0).get(), t.name + " shows its panel");
        if (view->shownPanel() == nullptr) continue;
        std::function<void (juce::Component&)> inspect = [&] (juce::Component& c)
        {
            for (auto* child : c.getChildren())
            {
                if (! child->isVisible()) continue;
                if (dynamic_cast<Knob*> (child) != nullptr) check (child->getHeight() >= Knob::height - 20 && juce::jmin (child->getWidth(), child->getHeight() - 20) - 6 >= 24, t.name + " inside: " + child->getTitle() + " is a whole knob " + child->getBounds().toString());
                inspect (*child);
            }
        };
        inspect (*view->shownPanel());
    }
    d.putInside (0, {});
    view->choose (0);
    check (view->shownPanel() == nullptr, "and an empty one shows none");

    // From another program
    Song song; AudioHost host (song); SongLibrary songs (temp);
    MainView main (song, host, library, songs, nullptr);
    const auto ask = [&] (const juce::String& json) { return main.control (juce::JSON::parse (json)); };
    check (! ask ("{\"do\": \"put-inside\", \"place\": 1, \"type\": \"chorus\"}")["ok"] && ! ask ("{\"do\": \"bands\"}")["ok"], "says when there is none");
    check (ask ("{\"do\": \"add-effect\", \"type\": \"delayadv\", \"position\": 1}")["ok"] && ask ("{\"do\": \"put-inside\", \"place\": 2, \"type\": \"chorus\"}")["ok"], "puts one inside");
    check (ask ("{\"do\": \"set\", \"module\": \"1.2\", \"param\": \"mix\", \"value\": 0.3}")["ok"] && ask ("{\"do\": \"set\", \"module\": \"delayadv.2\", \"param\": \"mix\", \"value\": 0.3}")["ok"]
           && ! ask ("{\"do\": \"set\", \"module\": \"1.1\", \"param\": \"mix\", \"value\": 0.3}")["ok"], "and turns its knobs");
    check (! ask ("{\"do\": \"put-inside\", \"place\": 1, \"type\": \"looper\"}")["ok"] && ask ("{\"do\": \"put-inside\", \"place\": 2}")["ok"], "refuses what can't be, and takes it out");
    check (ask ("{\"do\": \"add-effect\", \"type\": \"parameq\", \"position\": 1}")["ok"] && ask ("{\"do\": \"add-band\", \"hz\": 440, \"gain\": 3, \"kind\": \"notch\"}")["bands"].size() == 5
           && ask ("{\"do\": \"set\", \"module\": \"parameq\", \"param\": \"b5hz\", \"value\": 880}")["ok"] && ask ("{\"do\": \"remove-band\", \"band\": 1}")["bands"].size() == 4 && ! ask ("{\"do\": \"remove-band\", \"band\": 1}")["ok"], "an EQ's bands as well");
    song.stopped();
}
