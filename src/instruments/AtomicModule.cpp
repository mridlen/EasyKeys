#include "AtomicModule.h"
#include <numeric>

namespace ek
{

static const juce::StringArray& filterNames()
{
    static const juce::StringArray names { "None", "Ladder low-pass, 24 dB", "Clean low-pass, 12 dB", "Band-pass", "High-pass, 12 dB", "Clipped low-pass, 24 dB", "Silver low-pass, 18 dB",
                                           "Creamy low-pass, 24 dB", "Steep low-pass, 48 dB", "Two bands, an octave apart", "Steep band-pass", "Phase warp", "Comb 1, ringing", "Comb 2, hollow",
                                           "Vowels ah to oh", "Vowels oh to ee", "Vowels, five bands", "Band limit", "High-pass, 24 dB", "Comb 3, soft", "Comb 4, soft and hollow" };
    return names;
}

static const juce::StringArray& sourceNames()
{
    static const juce::StringArray names = []
    {
        juce::StringArray n { "Nothing", "Touch", "Letting go", "Keyboard", "Mod wheel", "Pressure", "Pitch wheel", "Sustain pedal", "Expression pedal", "Envelope 1, loudness", "Envelope 2, filter", "Envelope 3, free" };
        for (auto* l : { "LFO 1 ", "LFO 2 " })
            for (auto* w : { "sine", "sine, ahead", "triangle", "triangle, ahead", "saw", "saw, ahead", "square", "square, ahead" }) n.add (juce::String (l) + w);
        n.addArray ({ "Sample and hold", "Random, each note", "Random, all voices", "Glide", "Curve" });
        jassert (n.size() == AtomicModule::numSources);
        return n;
    }();
    return names;
}

static const juce::StringArray& destinationNames()
{
    static const juce::StringArray names = []
    {
        juce::StringArray n { "Nothing", "Pitch", "Pitch 1", "Pitch 2", "Pitch 3", "Pitch, fine", "Pitch 1, fine", "Pitch 2, fine", "Pitch 3, fine", "Shape 1", "Shape 2", "Shape 3", "FM",
                              "Level 1", "Level 2", "Level 3", "Ring level", "Noise level", "Balance 1", "Balance 2", "Balance 3", "Ring balance", "Noise balance", "Filter 1 into 2",
                              "Glide time", "Unison detune", "Cutoff 1", "Resonance 1", "Filter 1 envelope", "Filter 1 key follow", "Cutoff 2", "Resonance 2", "Filter 2 envelope", "Filter 2 key follow",
                              "LFO 1 speed", "LFO 1 amount", "LFO 2 speed", "LFO 2 amount", "Sample and hold speed", "Sample and hold lag", "Sample and hold amount",
                              "Filter 1 level", "Filter 2 level", "Unfiltered level", "Filter 1 pan", "Filter 2 pan", "Unfiltered pan", "Drive", "Volume", "Pan" };
        for (int e = 1; e <= 3; ++e)
            for (auto* w : { "amount", "speed", "attack", "decay", "sustain time", "sustain", "release" }) n.add ("Envelope " + juce::String (e) + " " + w);
        jassert (n.size() == AtomicModule::numDestinations);
        return n;
    }();
    return names;
}

static const juce::StringArray& tempoNames()
{
    static const juce::StringArray names { "Off", "4 bars", "2 bars", "1/1", "1/2 dotted", "1/2", "1/2 triplet", "1/4 dotted", "1/4", "1/4 triplet", "1/8 dotted", "1/8", "1/8 triplet", "1/16 dotted", "1/16", "1/16 triplet", "1/32", "1/64" };
    return names;
}
static double beatsOf (int choice)
{
    static constexpr double beats[] { 0.0, 16.0, 8.0, 4.0, 3.0, 2.0, 4.0 / 3.0, 1.5, 1.0, 2.0 / 3.0, 0.75, 0.5, 1.0 / 3.0, 0.375, 0.25, 1.0 / 6.0, 0.125, 0.0625 };
    return beats[juce::jlimit (0, 17, choice)];
}

AtomicModule::AtomicModule() : Module ({ "atomic", "Atomic Galaxy", "Three oscillators, twenty filters, and anything moving anything", 0xff8f9bff, true })
{
    const auto signedPercent = [] (const juce::String& id, const juce::String& name, float min, float max, float def) { return Param::linear (id, name, min, max, def, "%", 1); };
    for (int i = 0; i < 3; ++i)
    {
        const auto n = juce::String (i + 1), name = "Oscillator " + n + " ";
        auto& o = osc[i];
        o.wave = &add (Param::choice ("wave" + n, name + "wave", { "Sine", "Triangle to saw", "Pulse" }, 1));
        o.shape = &add (signedPercent ("shape" + n, name + "shape", -100.0f, 100.0f, 100.0f));
        o.octave = &add (Param::choice ("octave" + n, name + "octave", { "3 down", "2 down", "1 down", "Same", "1 up", "2 up", "3 up" }, 3));
        o.semi = &add (Param::linear ("semi" + n, name + "semitones", -7.0f, 7.0f, 0.0f, "st", 0));
        o.fine = &add (Param::linear ("fine" + n, name + "fine tune", -100.0f, 100.0f, i == 1 ? 7.0f : 0.0f, "ct", 1));
        o.bend = &add (Param::linear ("bend" + n, name + "bend range", 0.0f, 12.0f, 2.0f, "st", 0));
        o.level = &add (Param::percent ("level" + n, name + "level", i < 2 ? 0.8f : 0.0f));
        o.balance = &add (Param::percent ("balance" + n, name + "balance to filter 2", 0.0f));
    }
    sync = &add (Param::choice ("sync", "Sync", { "Off", "2 to 1, soft", "2 to 1, hard", "2 and 3 to 1, soft", "2 and 3 to 1, hard" }, 0));
    fm = &add (Param::percent ("fm", "FM", 0.0f));
    fmWay = &add (Param::choice ("fmWay", "FM route", { "3 bends 2 bends 1", "2 and 3 bend 1", "2 bends 1" }, 2));
    fmKind = &add (Param::choice ("fmKind", "FM kind", { "Phase", "Pitch" }, 0));
    ring = &add (Param::percent ("ring", "Ring modulator, 1 by 2", 0.0f));
    ringBalance = &add (Param::percent ("ringBalance", "Ring balance to filter 2", 0.0f));
    noise = &add (Param::percent ("noise", "Noise", 0.0f));
    noiseBalance = &add (Param::percent ("noiseBalance", "Noise balance to filter 2", 0.0f));
    noiseColour = &add (Param::choice ("noiseColour", "Noise colour", { "Pink", "White" }, 1));
    seriesLevel = &add (Param::percent ("series", "Filter 1 into filter 2", 0.0f));

    for (int i = 0; i < 2; ++i)
    {
        const auto n = juce::String (i + 1), name = "Filter " + n + " ";
        auto& f = filter[i];
        f.type = &add (Param::choice ("filter" + n, name + "type", filterNames(), i == 0 ? ladder4 : bypass));
        f.cutoff = &add (Param::logarithmic ("cutoff" + n, name + "cutoff", 20.0f, 20000.0f, i == 0 ? 2500.0f : 20000.0f, "Hz"));
        f.resonance = &add (Param::percent ("resonance" + n, name + "resonance", i == 0 ? 0.2f : 0.0f));
        f.keys = &add (signedPercent ("keys" + n, name + "key follow", -100.0f, 200.0f, i == 0 ? 50.0f : 0.0f));
        f.envelope = &add (signedPercent ("envelope" + n, name + "envelope", -100.0f, 100.0f, i == 0 ? 20.0f : 0.0f));
        f.out = &add (Param::percent ("out" + n, name + "level", i == 0 ? 1.0f : 0.0f));
        f.pan = &add (signedPercent ("pan" + n, name + "pan", -100.0f, 100.0f, 0.0f));
    }
    follows = &add (Param::toggle ("follows", "Filter 2 goes with filter 1", false));
    offset2 = &add (Param::linear ("apart", "Filter 2 above filter 1", -4.0f, 4.0f, 0.0f, "oct", 2));
    inverted = &add (Param::toggle ("inverted", "Filter 1 upside down", false));
    preFrom = &add (Param::choice ("preFrom", "Unfiltered", { "Oscillator 1", "Oscillator 2", "Oscillator 3", "Filter 1's mix", "Filter 2's mix", "Ring", "Noise" }, 3));
    preOut = &add (Param::percent ("preOut", "Unfiltered level", 0.0f));
    prePan = &add (signedPercent ("prePan", "Unfiltered pan", -100.0f, 100.0f, 0.0f));
    drive = &add (Param::choice ("drive", "Drive", { "Off", "Compressor", "Limiter", "Tube", "Distortion", "Amplifier", "Fuzz" }, 0));
    driveAmount = &add (Param::percent ("driveAmount", "Drive amount", 0.3f));
    volume = &add (Param::linear ("volume", "Volume", -24.0f, 12.0f, 0.0f, "dB", 1));

    const char* const envNames[] { "Loudness envelope ", "Filter envelope ", "Free envelope " };
    for (int i = 0; i < 3; ++i)
    {
        const juce::String n = juce::String (i + 1), name = envNames[i];
        const juce::StringArray shapes { "Straight", "Fast, then slow", "Slow, then fast" };
        auto& e = env[i];
        e.attack = &add (Param::logarithmic ("attack" + n, name + "attack", 0.5f, 30000.0f, 2.0f, "ms"));
        e.decay = &add (Param::logarithmic ("decay" + n, name + "decay", 0.5f, 30000.0f, 500.0f, "ms"));
        auto s = Param::logarithmic ("fade" + n, name + "sustain falls away in", 0.5f, 31000.0f, 31000.0f, "ms");
        s.toText = [f = s.toText] (float v) { return v >= 0.999f ? juce::String ("Holds") : f (v); };
        e.sustainTime = &add (std::move (s));
        e.sustain = &add (signedPercent ("sustain" + n, name + "sustain", i == 0 ? 0.0f : -100.0f, 100.0f, i == 0 ? 80.0f : 40.0f));
        e.release = &add (Param::logarithmic ("release" + n, name + "release", 2.0f, 30000.0f, 250.0f, "ms"));
        e.touch = &add (Param::percent ("touch" + n, name + "touch", i == 2 ? 0.0f : 0.3f));
        e.attackShape = &add (Param::choice ("attackShape" + n, name + "attack shape", shapes, 0));
        e.decayShape = &add (Param::choice ("decayShape" + n, name + "decay shape", shapes, 1));
        e.releaseShape = &add (Param::choice ("releaseShape" + n, name + "release shape", shapes, 1));
        e.loop = &add (Param::choice ("loop" + n, name + "goes round", { "Attack and decay", "All of it", "While held", "Once" }, 3));
        e.legato = &add (Param::toggle ("legato" + n, name + "goes on in legato", false));
        e.runs = &add (Param::toggle ("runs" + n, name + "runs through", false));
        e.pedal = &add (Param::toggle ("pedal" + n, name + "held by the pedal", true));
    }
    for (int i = 0; i < 2; ++i)
    {
        const auto n = juce::String (i + 1), name = "LFO " + n + " ";
        auto& l = lfo[i];
        l.rate = &add (Param::logarithmic ("rate" + n, name + "speed", 0.01f, 1000.0f, i == 0 ? 5.0f : 0.5f, "Hz"));
        l.follow = &add (Param::choice ("follow" + n, name + "follows tempo", tempoNames(), 0));
        l.start = &add (Param::choice ("start" + n, name + "starts", { "Shared, free", "Each voice, free", "Shared, with a key", "Each voice, with its key" }, 0));
        l.wheel = &add (Param::percent ("wheel" + n, name + "needs the wheel", i == 0 ? 1.0f : 0.0f));
    }
    holdRate = &add (Param::logarithmic ("holdRate", "Sample and hold speed", 0.01f, 1000.0f, 8.0f, "Hz"));
    holdFollow = &add (Param::choice ("holdFollow", "Sample and hold follows tempo", tempoNames(), 0));
    holdFrom = &add (Param::choice ("holdFrom", "Sample and hold takes", sourceNames(), sNone));
    holdLag = &add (Param::percent ("holdLag", "Sample and hold lag", 0.0f));
    curveFrom = &add (Param::choice ("curveFrom", "Curve bends", sourceNames(), sTouch));
    for (int i = 0; i < numPoints; ++i) curve[i] = &add (signedPercent ("curve" + juce::String (i), "Curve point " + juce::String (i + 1), -100.0f, 100.0f, -100.0f + 25.0f * (float) i));
    for (int i = 0; i < numRoutes; ++i)
    {
        const auto n = juce::String (i + 1), name = "Route " + n + " ";
        const auto first = i == 0; // vibrato, on the wheel
        route[i] = { &add (Param::choice ("from" + n, name + "from", sourceNames(), first ? (int) sLfo1 : (int) sNone)), &add (Param::choice ("to" + n, name + "to", destinationNames(), first ? (int) dPitchFine : (int) dNone)),
                     &add (signedPercent ("amount" + n, name + "amount", -100.0f, 100.0f, first ? 4.0f : 0.0f)), &add (signedPercent ("offset" + n, name + "offset", -100.0f, 100.0f, 0.0f)) };
    }
    mode = &add (Param::choice ("mode", "Mode", { "Chords", "One note", "Legato" }, 0));
    unison = &add (Param::choice ("unison", "Unison", { "Off", "2 voices", "4 voices", "8 voices" }, 0));
    unisonDetune = &add (Param::percent ("unisonDetune", "Unison detune", 0.3f));
    glide = &add (Param::logarithmic ("glide", "Glide", 10.0f, 10000.0f, 80.0f, "ms"));
    glideWhen = &add (Param::choice ("glideWhen", "Glides", { "Never", "Always", "In legato" }, 0));
    glideBy = &add (Param::choice ("glideBy", "Glide time is for", { "Any distance", "Each octave" }, 0));
    glideSteps = &add (Param::toggle ("glideSteps", "Glide in semitones", false));
    drift = &add (Param::percent ("drift", "Drift", 0.1f));
    width = &add (Param::percent ("width", "Width", 0.3f));

    // Keeps the lower half of what there is at double rate
    for (int i = 0; i < taps; ++i)
    {
        const auto x = (float) (i - taps / 2), pi = juce::MathConstants<float>::pi;
        const auto sinc = x == 0.0f ? 0.5f : std::sin (0.5f * pi * x) / (pi * x);
        const auto w = 2.0f * pi * (float) (i + 1) / (float) (taps + 1);
        kernel[(size_t) i] = sinc * (0.42f - 0.5f * std::cos (w) + 0.08f * std::cos (2.0f * w));
    }
    const auto sum = std::accumulate (kernel.begin(), kernel.end(), 0.0f);
    for (auto& k : kernel) k /= sum;
}

std::vector<Page> AtomicModule::panel()
{
    const auto one = [] (Control c, int span = 1) { Cell cell; cell.controls = { std::move (c) }; cell.span = span; return cell; };
    const auto two = [] (Control a, Control b) { Cell cell; cell.controls = { std::move (a), std::move (b) }; return cell; };
    const auto text = [] (const juce::String& t) { Cell cell; cell.text = t; return cell; };
    const auto tempos = [] { auto t = tempoNames(); t.set (0, "No tempo"); return t; }();
    const juce::StringArray octaves { "3 down", "2 down", "1 down", "Same", "1 up", "2 up", "3 up" };

    Section oscillators { "Oscillators", 760.0f, {} }, together { "Together", 222.0f, {} };
    oscillators.ruled = true;
    oscillators.columns = { 28, 118, 80, 80, 80, 80, 80, 80 };
    for (auto* n : { "1", "2", "3" })
        oscillators.grid.push_back ({ text (n), two ({ juce::String ("wave") + n, "", { "Sine", "Tri to saw", "Pulse" } }, { juce::String ("octave") + n, "", octaves }), one ({ juce::String ("shape") + n, "Shape" }),
                                      one ({ juce::String ("semi") + n, "Semitones" }), one ({ juce::String ("fine") + n, "Fine" }), one ({ juce::String ("bend") + n, "Bend" }),
                                      one ({ juce::String ("level") + n, "Level" }), one ({ juce::String ("balance") + n, "To filter 2" }) });
    together.columns = { 128, 72 };
    together.grid = { { two ({ "sync", "", { "No sync", "2 to 1 soft", "2 to 1 hard", "2, 3 to 1 soft", "2, 3 to 1 hard" } }, { "fmWay", "", { "3 to 2 to 1", "2 and 3 to 1", "2 to 1" } }), one ({ "fm", "FM" }) },
                      { two ({ "fmKind", "", { "FM: phase", "FM: pitch" } }, { "noiseColour", "", { "Pink noise", "White noise" } }), one ({ "noise", "Noise" }) },
                      { one ({ "noiseBalance", "Noise to filter 2" }), one ({ "ring", "Ring" }) } };
    Section voicesOf { "Voices", 500.0f, {} }, gliding { "Glide", 482.0f, {} };
    voicesOf.columns = { 128, 80, 80, 80, 80 };
    voicesOf.grid = { { two ({ "mode", "" }, { "unison", "", { "No unison", "2 voices", "4 voices", "8 voices" } }), one ({ "unisonDetune", "Detune" }), one ({ "drift", "Drift" }), one ({ "width", "Width" }), one ({ "volume", "Volume" }) } };
    gliding.columns = { 128, 80, 128, 110 };
    gliding.grid = { { two ({ "glideWhen", "", { "Never", "Always", "In legato" } }, { "glideBy", "", { "Any distance", "Each octave" } }), one ({ "glide", "Time" }), one ({ "glideSteps", "By semitones" }), one ({ "ringBalance", "Ring to filter 2" }) } };

    std::vector<std::vector<Section>> filters (1);
    for (auto* n : { "1", "2" })
    {
        const juce::String id = n;
        Section s { "Filter " + id, 382.0f, {} };
        s.columns = { 118, 118, 118 };
        s.grid = { { one ({ "filter" + id, "", filterNames() }, 3) },
                   { one ({ "cutoff" + id, "Cutoff" }), one ({ "resonance" + id, "Resonance" }), one ({ "envelope" + id, "Envelope" }) },
                   { one ({ "keys" + id, "Key follow" }), one ({ "out" + id, "Level" }), one ({ "pan" + id, "Pan" }) } };
        filters[0].push_back (std::move (s));
    }
    Section between { "Between, and out", 218.0f, {} };
    between.columns = { 98, 98 };
    between.grid = { { one ({ "follows", "2 with 1" }), one ({ "apart", "2 above 1" }) }, { one ({ "series", "1 into 2" }), one ({ "inverted", "Flip 1" }) },
                     { one ({ "preOut", "Unfiltered" }), one ({ "prePan", "Its pan" }) } };
    filters[0].push_back (std::move (between));
    Section unfiltered { "Unfiltered", 382.0f, {} }, driven { "Drive, on all of it", 600.0f, {} };
    unfiltered.columns = { 354 };
    unfiltered.grid = { { one ({ "preFrom", "", { "Osc 1", "Osc 2", "Osc 3", "Mix 1", "Mix 2", "Ring", "Noise" } }) } };
    driven.columns = { 440, 118 };
    driven.grid = { { one ({ "drive", "", { "Off", "Compressor", "Limiter", "Tube", "Distortion", "Amplifier", "Fuzz" } }), one ({ "driveAmount", "Amount" }) } };
    filters.push_back ({ std::move (unfiltered), std::move (driven) });

    std::vector<std::vector<Section>> envelopes;
    const char* const titles[] { "Envelope 1: loudness", "Envelope 2: filters", "Envelope 3: free" };
    for (int i = 0; i < 3; ++i)
    {
        const auto n = juce::String (i + 1);
        Section s { titles[i], 982.0f, {} };
        s.columns = { 72, 72, 72, 72, 72, 72, 126, 126, 126, 110 };
        s.grid = { { one ({ "attack" + n, "Attack" }), one ({ "decay" + n, "Decay" }), one ({ "sustain" + n, "Sustain" }), one ({ "fade" + n, "Falls in" }), one ({ "release" + n, "Release" }), one ({ "touch" + n, "Touch" }),
                     two ({ "attackShape" + n, "", { "Attack: straight", "Attack: fast first", "Attack: slow first" } }, { "decayShape" + n, "", { "Decay: straight", "Decay: fast first", "Decay: slow first" } }),
                     two ({ "releaseShape" + n, "", { "Rel: straight", "Rel: fast first", "Rel: slow first" } }, { "loop" + n, "", { "Loop: att, dec", "Loop: all", "Loop: held", "No loop" } }),
                     two ({ "runs" + n, "Runs through" }, { "legato" + n, "Legato" }), one ({ "pedal" + n, "Pedal" }) } };
        envelopes.push_back ({ std::move (s) });
    }

    Section first { "LFO 1", 316.0f, {} }, second { "LFO 2", 316.0f, {} }, hold { "Sample and hold", 330.0f, {} }, bent { "Curve: what goes in, from its lowest on the left to its highest, comes out as this", 982.0f, {} };
    for (int i = 0; i < 2; ++i)
    {
        const auto n = juce::String (i + 1);
        auto& s = i == 0 ? first : second;
        s.columns = { 148, 70, 70 };
        s.grid = { { two ({ "start" + n, "", { "Shared", "Each voice", "Shared, by key", "Each, by key" } }, { "follow" + n, "", tempos }), one ({ "rate" + n, "Speed" }), one ({ "wheel" + n, "By wheel" }) } };
    }
    hold.columns = { 158, 70, 70 };
    hold.grid = { { two ({ "holdFrom", "", sourceNames() }, { "holdFollow", "", tempos }), one ({ "holdRate", "Speed" }), one ({ "holdLag", "Lag" }) } };
    bent.columns = { 160 };
    bent.grid.resize (1);
    bent.grid[0].push_back (one ({ "curveFrom", "", sourceNames() }));
    for (int i = 0; i < numPoints; ++i) { bent.columns.push_back (84); bent.grid[0].push_back (one ({ "curve" + juce::String (i), i == 0 ? "Lowest" : i == 4 ? "Middle" : i == 8 ? "Highest" : juce::String (i + 1) })); }

    Section routes { "Routes: what moves what, and how far. An offset is added to it", 982.0f, {} };
    routes.ruled = true;
    for (int c = 0; c < 3; ++c) for (int w : { 178, 66, 66 }) routes.columns.push_back (w);
    for (int r = 0; r < 4; ++r)
    {
        std::vector<Cell> line;
        for (int c = 0; c < 3; ++c)
        {
            const auto n = juce::String (r * 3 + c + 1);
            line.push_back (two ({ "from" + n, "", sourceNames() }, { "to" + n, "", destinationNames() }));
            line.push_back (one ({ "amount" + n, "Amount" }));
            line.push_back (one ({ "offset" + n, "Offset" }));
        }
        routes.grid.push_back (std::move (line));
    }
    return { { "Oscillators", { { oscillators, together }, { voicesOf, gliding } } }, { "Filters", std::move (filters) }, { "Envelopes", std::move (envelopes) },
             { "LFOs and curve", { { first, second, hold }, { bent } } }, { "Routes", { { routes } } } };
}

//==============================================================================
static constexpr auto pi = juce::MathConstants<float>::pi;

/** What rounds a step or a corner of height 1, over the sample on either side of it. `turns` is the phase that
    has gone by since it, or still has to. */
static float cornerAt (float phase, float corner, float step)
{
    auto d = std::abs (phase - corner);
    d = juce::jmin (d, 1.0f - d) / step;
    return d >= 1.0f ? 0.0f : (1.0f - d) * (1.0f - d) * (1.0f - d) / 6.0f;
}
static float stepAt (float phase, float corner, float step)
{
    auto d = phase - corner;
    if (d < -0.5f) d += 1.0f; else if (d >= 0.5f) d -= 1.0f;
    d /= step;
    return d >= 1.0f || d <= -1.0f ? 0.0f : d >= 0.0f ? -0.5f * (1.0f - d) * (1.0f - d) : 0.5f * (1.0f + d) * (1.0f + d);
}

/** One wave as it is, and rounded where it would fold back as whistles. */
template <bool rounded>
static float waveOf (int kind, float phase, float shape, float step)
{
    if (kind == 0)
    {
        const auto s = std::sin (2.0f * pi * phase);
        return shape == 0.0f ? s : std::sin (2.0f * pi * phase + 1.4f * shape * s);
    }
    if (kind == 1)
    {
        // Up for `rise` of a turn and down for the rest: a triangle in the middle, a saw at either end
        const auto least = juce::jmin (0.5f, 2.0f * step), rise = juce::jlimit (least, 1.0f - least, 0.5f + 0.5f * shape);
        const auto y = phase < rise ? 2.0f * phase / rise - 1.0f : 1.0f - 2.0f * (phase - rise) / (1.0f - rise);
        if constexpr (! rounded) return y;
        return y + 2.0f * step * (1.0f / rise + 1.0f / (1.0f - rise)) * (cornerAt (phase, 0.0f, step) - cornerAt (phase, rise, step));
    }
    const auto high = 0.5f + 0.48f * shape;
    const auto y = (phase < high ? 1.0f : -1.0f) - (2.0f * high - 1.0f);
    if constexpr (! rounded) return 0.75f * y;
    return 0.75f * (y + 2.0f * (stepAt (phase, 0.0f, step) - stepAt (phase, high, step)));
}

static float bent (float t, int shape)
{
    static const auto end = 1.0f - std::exp (-4.0f);
    return shape == 0 ? t : shape == 1 ? (1.0f - std::exp (-4.0f * t)) / end : 1.0f - (1.0f - std::exp (-4.0f * (1.0f - t))) / end;
}

float AtomicModule::random()
{
    seed = seed * 1664525u + 1013904223u;
    return (float) (juce::int32) seed * 4.6566129e-10f;
}

//==============================================================================
/** Two poles, with every way out of them. */
struct TwoPoles { float low, band, high; };
static TwoPoles twoPoles (float* s, float x, float g, float damping)
{
    const auto a1 = 1.0f / (1.0f + g * (g + damping)), a2 = g * a1, a3 = g * a2;
    const auto v3 = x - s[1], v1 = a1 * s[0] + a2 * v3, v2 = s[1] + a2 * s[0] + a3 * v3;
    s[0] = 2.0f * std::tanh (0.5f * (2.0f * v1 - s[0])); // what keeps it from singing ever louder
    s[1] = 2.0f * v2 - s[1];
    return { v2, v1, x - damping * v1 - v2 };
}

/** Four poles round which the sound goes back, `tap` of them heard. */
static float fourPoles (float* s, float x, float g, float k, float keep, bool clips, int tap)
{
    const auto G = g / (1.0f + g), all = 1.0f + k * G * G * G * G;
    const auto S = (G * G * G * s[0] + G * G * s[1] + G * s[2] + s[3]) / (1.0f + g);
    auto y = clips ? std::tanh (1.3f * (keep * x - k * S) / all) / 1.3f : keep * x / all - 1.2f * std::tanh (k * S / all / 1.2f);
    auto heard = y;
    for (int i = 0; i < 4; ++i)
    {
        const auto v = G * (y - s[i]);
        y = v + s[i];
        s[i] = y + v;
        if (i + 1 == tap) heard = y;
    }
    return heard;
}

static bool inTurns (int type) // these are given a frequency as a part of the sample rate, the others what a pole needs
{
    return (type >= AtomicModule::comb1 && type <= AtomicModule::vowel3) || type == AtomicModule::comb3 || type == AtomicModule::comb4;
}

float AtomicModule::filterOnce (Filter& f, int type, float x, float g, float resonance)
{
    auto* s = f.s.data();
    const auto damping = 2.0f - 2.0f * std::sqrt (resonance);
    switch (type)
    {
        case ladder4:  { const auto k = 4.25f * resonance; return fourPoles (s, x, g, k, 1.0f + 0.35f * k, true, 4); }
        case clean2:   return twoPoles (s, x, g, damping - 0.02f * resonance).low;
        case band2:    { const auto d = juce::jmax (0.02f, damping * 0.8f); return twoPoles (s, x, g, d).band * (0.4f + 0.6f * d); }
        case high2:    return twoPoles (s, x, g, juce::jmax (0.01f, damping)).high;
        case clipped4: { const auto k = 4.25f * resonance; return 0.8f * fourPoles (s, std::tanh (2.0f * x), g, k, 1.0f + 0.3f * k, true, 4); }
        case silver3:  { const auto k = 4.2f * resonance; return fourPoles (s, x, g, k, 1.0f + 0.5f * k, true, 3); }
        case creamy4:  { const auto k = 4.1f * resonance; return fourPoles (s, x, g, k, 1.0f + 0.9f * k, false, 4); }
        case low8:     { const auto k = 3.6f * resonance; return fourPoles (s + 4, fourPoles (s, x, g, k, 1.0f + 0.6f * k, true, 4), g, 0.0f, 1.0f, false, 4); }
        case twoBands:
        {
            const auto d = 1.4f - 1.34f * resonance, level = 0.35f + 0.65f * d;
            return level * (twoPoles (s, x, g, d).band + twoPoles (s + 2, x, juce::jmin (0.9f, 2.0f * g), d).band);
        }
        case band6:
        {
            const auto d = 1.6f - 1.3f * resonance;
            auto y = x;
            for (int i = 0; i < 3; ++i) y = twoPoles (s + 2 * i, y, g, d).band * d;
            return y * (1.0f + resonance);
        }
        case phaseWarp:
        {
            const auto G = g / (1.0f + g);
            auto y = x + 0.92f * resonance * std::tanh (f.lost);
            for (int i = 0; i < 8; ++i)
            {
                const auto v = G * (y - s[i]), low = v + s[i];
                s[i] = low + v;
                y = 2.0f * low - y;
            }
            f.lost = -y;
            return 0.6f * (x + y);
        }
        case bandLimit:
        {
            const auto apart = std::exp2 (3.0f * (1.0f - resonance));
            return twoPoles (s + 2, twoPoles (s, x, g / apart, 1.4f).high, juce::jmin (0.9f, g * apart), 1.4f).low * (1.0f + resonance);
        }
        case high4:    return twoPoles (s + 2, twoPoles (s, x, g, juce::jmax (0.05f, damping)).high, g, 1.5f).high;
        case vowel1: case vowel2: case vowel3:
        {
            // `g` runs from 0 to 1 here, from one vowel to the other, or how long the tube is; s[15] is the sample rate
            struct Place { float from, to, level; };
            static constexpr Place ahOh[] { { 730, 480, 1.0f }, { 1090, 760, 0.6f }, { 2440, 2410, 0.3f } }, ohEe[] { { 450, 280, 1.0f }, { 750, 2290, 0.6f }, { 2400, 3010, 0.35f } },
                                   tube[] { { 125, 2000, 1.0f }, { 375, 6000, 0.7f }, { 625, 10000, 0.5f }, { 875, 14000, 0.35f }, { 1125, 18000, 0.25f } };
            const auto* place = type == vowel1 ? ahOh : type == vowel2 ? ohEe : tube;
            float y = 0.0f;
            for (int i = 0; i < (type == vowel3 ? 5 : 3); ++i)
            {
                const auto w = juce::jmin (0.7f, pi * place[i].from * std::exp2 (g * std::log2 (place[i].to / place[i].from)) / s[15]), d = 0.35f - 0.3f * resonance;
                y += twoPoles (s + 2 * i, x, w * (1.0f + w * w / 3.0f), d).band * d * place[i].level;
            }
            return y * (1.6f + 1.4f * resonance);
        }
        case comb1: case comb2: case comb3: case comb4:
        {
            if (f.comb == nullptr) return x;
            const auto hollow = type == comb2 || type == comb4, soft = type == comb3 || type == comb4;
            const auto delay = juce::jlimit (2.0f, (float) combSize - 3.0f, (hollow ? 0.5f : 1.0f) / juce::jmax (1.0e-5f, g));
            const auto whole = (int) delay;
            const auto part = delay - (float) whole;
            const auto a = f.comb[(f.write - whole) & (combSize - 1)], b = f.comb[(f.write - whole - 1) & (combSize - 1)];
            auto back = a + (b - a) * part;
            f.lost += (back - f.lost) * (soft ? 0.25f : 0.8f);
            const auto fed = (soft ? 0.9f : 0.98f) * std::sqrt (resonance) * f.lost;
            const auto y = x + (hollow ? -fed : fed);
            f.comb[f.write & (combSize - 1)] = 3.0f * std::tanh (y / 3.0f);
            f.write = (f.write + 1) & (combSize - 1);
            return (soft ? 0.6f * (y + (hollow ? -back : back)) : y) * (1.0f - 0.55f * resonance);
        }
        default: return x;
    }
}

//==============================================================================
void AtomicModule::chosen()
{
    if (! combs.empty()) return;
    combs.assign ((size_t) (numVoices * 2 * combSize), 0.0f);
    liveCombs.store (combs.data(), std::memory_order_release); // the audio thread takes it from here
}

void AtomicModule::prepareToPlay (double sr, int)
{
    rate = 2.0f * (float) sr;
    dt = (float) every / (float) sr;
    bend = wheel = channelPressure = 0.0f;
    expression = 1.0f;
    pedal = false;
    seed = 11;
    lfoShared.fill (0.0);
    combsTaken = false;
    for (auto& v : voices)
    {
        v = {};
        for (auto& p : v.phase) p = 0.5f + 0.4999f * random();
    }
    reset();
}

void AtomicModule::reset()
{
    numHeld = until = 0;
    playing = mode->choiceIndex() * 4 + unison->choiceIndex();
    for (auto& v : voices) rest (v);
    for (auto& h : history) h.fill (0.0f);
    for (auto& b : bus) b.fill (0.0f);
    dc.fill (0.0f);
    squash.fill (0.0f);
    tone.fill (0.0f);
    quiet = 1 << 20;
}

void AtomicModule::rest (Voice& v)
{
    v.gate = v.down = v.sounding = false;
    for (auto& e : v.env) e = {};
    for (auto& f : v.filters)
    {
        if (f.comb != nullptr && f.lost != 0.0f) juce::FloatVectorOperations::clear (f.comb, combSize);
        f.s.fill (0.0f);
        f.lost = 0.0f;
    }
    v.last.fill (0.0f);
    v.now.fill (0.0f);
    v.by.fill (0.0f);
}

void AtomicModule::start (Voice& v, int key, int strength, bool again, bool overlapping)
{
    const auto gliding = glideWhen->choiceIndex();
    v.from = v.sounding && mode->choiceIndex() != 0 ? v.note : lastNote;
    v.glideAt = gliding == 1 || (gliding == 2 && overlapping) ? 0.0f : 1.0f;
    v.key = key;
    v.down = true;
    if (! again) return; // legato: only the pitch moves
    v.velocity = (float) strength / 127.0f;
    v.letGo = 0.5f;
    v.pressure = 0.0f;
    v.chance = random();
    v.chanceAll = chanceAll;
    for (size_t i = 0; i < 3; ++i)
    {
        if (overlapping && v.sounding && env[i].legato->isOn()) continue;
        if (i > 0) v.env[i].level = 0.0f; // the loudness goes on from where it was, so as not to click
        v.env[i].go (Contour::attack);
    }
    for (size_t i = 0; i < 2; ++i) if (lfo[i].start->choiceIndex() == 3) v.lfoPhase[i] = 0.0f;
    v.holdPhase = 1.0f; // takes a first sample at once
    v.isNew = ! v.sounding;
    v.gate = v.sounding = true;
    v.age = ++strikes;
}

void AtomicModule::playKey (int key, int strength)
{
    // For each voice of a unison: the same key again, else a resting voice, else the one that was let go or struck first
    const auto n = stack();
    std::array<Voice*, 8> taken {};
    for (int c = 0; c < n; ++c)
    {
        Voice* best = nullptr;
        const auto rank = [key] (const Voice& v) { return v.sounding && v.key == key ? 0 : ! v.sounding ? 1 : ! v.gate ? 2 : 3; };
        for (auto& v : voices)
        {
            if (std::find (taken.begin(), taken.begin() + c, &v) != taken.begin() + c) continue;
            if (best == nullptr) { best = &v; continue; }
            if (const auto a = rank (v), b = rank (*best); a < b || (a == b && v.age < best->age)) best = &v;
        }
        taken[(size_t) c] = best;
        best->detune = best->place = n == 1 ? 0.0f : 2.0f * (float) c / (float) (n - 1) - 1.0f;
        start (*best, key, strength, true, numHeld > 1);
    }
    lastNote = (float) key;
}

void AtomicModule::releaseUnheld()
{
    for (auto& v : voices)
    {
        if (! v.gate) continue;
        const auto h = std::find_if (held.begin(), held.begin() + numHeld, [&] (const Held& one) { return one.key == v.key; });
        v.gate = h != held.begin() + numHeld;
        v.down = v.gate && h->down;
    }
}

void AtomicModule::toNewest (bool pressed)
{
    // One note at a time, on the first voices: the newest key held
    const auto n = stack();
    if (numHeld == 0) { for (auto& v : voices) v.gate = v.down = false; return; }
    const auto& newest = held[(size_t) numHeld - 1];
    for (int c = 0; c < n; ++c)
    {
        auto& v = voices[(size_t) c];
        v.detune = v.place = n == 1 ? 0.0f : 2.0f * (float) c / (float) (n - 1) - 1.0f;
        const auto overlapping = v.gate;
        if (pressed || v.key != newest.key || ! v.gate) start (v, newest.key, newest.velocity, ! (overlapping && mode->choiceIndex() == 2), overlapping);
        v.down = newest.down;
    }
    lastNote = (float) newest.key;
}

void AtomicModule::handle (const juce::MidiMessage& m)
{
    const auto drop = [this] (auto gone)
    {
        const auto end = std::remove_if (held.begin(), held.begin() + numHeld, gone);
        numHeld = (int) (end - held.begin());
    };
    const auto chords = mode->choiceIndex() == 0;
    if (m.isNoteOn())
    {
        drop ([&] (const Held& h) { return h.key == m.getNoteNumber(); });
        if (numHeld == 0)
            for (size_t i = 0; i < 2; ++i) if (lfo[i].start->choiceIndex() == 2) lfoShared[i] = 0.0;
        if (numHeld == (int) held.size()) drop ([first = held[0].key] (const Held& h) { return h.key == first; });
        held[(size_t) numHeld++] = { m.getNoteNumber(), m.getVelocity(), true };
        chanceAll = random();
        if (chords) { playKey (m.getNoteNumber(), m.getVelocity()); releaseUnheld(); }
        else        toNewest (true);
    }
    else if (m.isNoteOff())
    {
        for (auto& v : voices) if (v.gate && v.key == m.getNoteNumber()) v.letGo = (float) m.getVelocity() / 127.0f;
        if (pedal) for (auto& h : held) { if (h.key == m.getNoteNumber()) h.down = false; }
        else drop ([&] (const Held& h) { return h.key == m.getNoteNumber(); });
        if (chords) releaseUnheld(); else toNewest (false);
    }
    else if (m.isSustainPedalOn()) pedal = true;
    else if (m.isSustainPedalOff())
    {
        pedal = false;
        drop ([] (const Held& h) { return ! h.down; });
        if (chords) releaseUnheld(); else toNewest (false);
    }
    else if (m.isPitchWheel())          bend = (float) (m.getPitchWheelValue() - 8192) / 8192.0f;
    else if (m.isControllerOfType (1))  wheel = (float) m.getControllerValue() / 127.0f;
    else if (m.isControllerOfType (11)) expression = (float) m.getControllerValue() / 127.0f;
    else if (m.isChannelPressure())     channelPressure = (float) m.getChannelPressureValue() / 127.0f;
    else if (m.isAftertouch())
    {
        for (auto& v : voices) if (v.gate && v.key == m.getNoteNumber()) v.pressure = (float) m.getAfterTouchValue() / 127.0f;
    }
    else if (m.isAllNotesOff())         { numHeld = 0; releaseUnheld(); }
    else if (m.isAllSoundOff())         { pedal = false; reset(); }
}

//==============================================================================
float AtomicModule::sourceOf (const Voice& v, int source) const
{
    if (source >= sLfo1 && source < sHold)
    {
        const auto which = (size_t) ((source - sLfo1) / 8), shape = (size_t) ((source - sLfo1) % 8);
        auto t = v.lfoPhase[which] + (shape % 2 == 1 ? 0.25f : 0.0f);
        t -= std::floor (t);
        const auto need = lfo[which].wheel->get(), much = juce::jlimit (0.0f, 2.0f, 1.0f - need + need * wheel + v.moved[which == 0 ? dAmount1 : dAmount2]);
        return much * (shape < 2 ? std::sin (2.0f * pi * t) : shape < 4 ? (t < 0.25f ? 4.0f * t : t < 0.75f ? 2.0f - 4.0f * t : 4.0f * t - 4.0f) : shape < 6 ? 2.0f * t - 1.0f : t < 0.5f ? 1.0f : -1.0f);
    }
    switch (source)
    {
        case sTouch:      return v.velocity;
        case sLetGo:      return v.letGo;
        case sKey:        return (v.note - 60.0f) / 120.0f; // so that it is an octave to the octave at 100%
        case sWheel:      return wheel;
        case sPressure:   return juce::jmax (channelPressure, v.pressure);
        case sBend:       return bend;
        case sSustain:    return pedal ? 1.0f : 0.0f;
        case sExpression: return expression;
        case sEnv1: case sEnv2: case sEnv3:
        {
            const auto e = (size_t) (source - sEnv1);
            return v.env[e].level * (1.0f - env[e].touch->get() * (1.0f - v.velocity)) * juce::jlimit (0.0f, 2.0f, 1.0f + v.moved[(size_t) dEnv + e * dNumEnv]);
        }
        case sHold:       return v.lagged * juce::jlimit (0.0f, 2.0f, 1.0f + v.moved[dHoldAmount]);
        case sRandom:     return v.chance;
        case sRandomAll:  return v.chanceAll;
        case sGlide:      return 1.0f - v.glideAt;
        case sCurve:
        {
            const auto from = curveFrom->choiceIndex();
            if (from == sCurve) return 0.0f;
            const auto x = juce::jlimit (0.0f, (float) (numPoints - 1), (sourceOf (v, from) + 1.0f) * 0.5f * (float) (numPoints - 1));
            const auto i = juce::jmin (numPoints - 2, (int) x);
            const auto a = curve[i]->natural(), b = curve[i + 1]->natural();
            return 0.01f * (a + (b - a) * (x - (float) i));
        }
        default: return 0.0f;
    }
}

/** What all voices share, once a control step. */
void AtomicModule::control()
{
    const auto tempo = juce::jmax (1.0, clock.tempo.load (std::memory_order_relaxed)), beat = clock.beat.load (std::memory_order_relaxed);
    for (size_t i = 0; i < 2; ++i)
    {
        const auto beats = beatsOf (lfo[i].follow->choiceIndex());
        lfoShared[i] += (double) dt * (beats > 0.0 ? tempo / 60.0 / beats : (double) lfo[i].rate->natural() * std::exp2 ((double) lfoHurry[i]));
        if (beats > 0.0 && beat >= 0.0 && lfo[i].start->choiceIndex() == 0)
        {
            auto off = std::fmod (beat / beats, 1.0) - lfoShared[i]; // pulled gently into place on the song's beat
            off -= std::round (off);
            lfoShared[i] += off * 0.02;
        }
        lfoShared[i] -= std::floor (lfoShared[i]);
    }
    for (size_t f = 0; f < 2; ++f)
        if (const auto type = filter[f].type->choiceIndex(); std::exchange (types[f], type) != type)
            for (auto& v : voices) { v.filters[f].s.fill (0.0f); v.filters[f].lost = 0.0f; }
    for (size_t o = 0; o < 3; ++o) waves[o] = osc[o].wave->choiceIndex();
    if (! combsTaken)
        if (auto* made = liveCombs.load (std::memory_order_acquire))
        {
            juce::FloatVectorOperations::clear (made, numVoices * 2 * combSize);
            for (size_t v = 0; v < voices.size(); ++v) for (size_t f = 0; f < 2; ++f) voices[v].filters[f].comb = made + (v * 2 + f) * combSize;
            combsTaken = true;
        }

    // A new way of playing starts afresh: the voices fade as they would when let go
    if (const auto p = mode->choiceIndex() * 4 + unison->choiceIndex(); p != playing)
    {
        playing = p;
        numHeld = 0;
        for (auto& v : voices) v.gate = v.down = false;
    }
}

void AtomicModule::control (Voice& v, int index)
{
    const auto& m = v.moved;
    const auto tempo = juce::jmax (1.0f, (float) clock.tempo.load (std::memory_order_relaxed));

    for (size_t i = 0; i < 2; ++i)
    {
        const auto hurry = juce::jlimit (-10.0f, 10.0f, m[i == 0 ? dRate1 : dRate2]);
        if (v.age == strikes) lfoHurry[i] = hurry;
        if (const auto way = lfo[i].start->choiceIndex(); way == 0 || way == 2) { v.lfoPhase[i] = (float) lfoShared[i]; continue; }
        const auto beats = (float) beatsOf (lfo[i].follow->choiceIndex());
        v.lfoPhase[i] += dt * (beats > 0.0f ? tempo / 60.0f / beats : lfo[i].rate->natural() * std::exp2 (hurry));
        v.lfoPhase[i] -= std::floor (v.lfoPhase[i]);
    }

    // The envelopes
    for (size_t i = 0; i < 3; ++i)
    {
        auto& e = v.env[i];
        const auto& p = env[i];
        const auto* em = &m[(size_t) dEnv + i * dNumEnv];
        const auto part = [&] (float ms, int which) { return juce::jmin (1.0f, dt * 1000.0f / (juce::jmax (0.05f, ms) * std::exp2 (juce::jlimit (-16.0f, 16.0f, em[which] - em[1])))); };
        const auto sustain = juce::jlimit (i == 0 ? 0.0f : -1.0f, 1.0f, p.sustain->natural() * 0.01f + em[5]);
        const auto gate = v.gate && (p.pedal->isOn() || v.down);
        const auto loop = p.loop->choiceIndex();
        const auto runs = p.runs->isOn() && loop != 2 && ! (i == 0 && loop < 3); // the loudness may go round, but not for ever
        if (! gate && ! runs && e.stage != Contour::release && e.stage != Contour::idle) e.go (Contour::release);
        switch (e.stage)
        {
            case Contour::attack:
                e.at += part (p.attack->natural(), 2);
                e.level = e.from + (1.0f - e.from) * bent (juce::jmin (1.0f, e.at), p.attackShape->choiceIndex());
                if (e.at >= 1.0f) e.go (Contour::decay);
                break;
            case Contour::decay:
                e.at += part (p.decay->natural(), 3);
                e.level = e.from + (sustain - e.from) * bent (juce::jmin (1.0f, e.at), p.decayShape->choiceIndex());
                if (e.at >= 1.0f) e.go (loop == 0 || loop == 2 ? Contour::attack : runs || loop == 1 ? Contour::release : Contour::sustain);
                break;
            case Contour::sustain:
                if (p.sustainTime->natural() >= 30900.0f) { e.level += (sustain - e.level) * 0.05f; break; } // follows the knob
                e.at += part (p.sustainTime->natural(), 4);
                e.level = e.from * (1.0f - bent (juce::jmin (1.0f, e.at), p.decayShape->choiceIndex()));
                break;
            case Contour::release:
                e.at += part (p.release->natural(), 6);
                e.level = e.from * (1.0f - bent (juce::jmin (1.0f, e.at), p.releaseShape->choiceIndex()));
                if (e.at >= 1.0f) { e.level = 0.0f; e.go (loop == 1 && (gate || runs) ? Contour::attack : Contour::idle); }
                break;
            default: e.level = 0.0f; break;
        }
    }

    // Glide, then sample and hold
    if (v.glideAt < 1.0f)
    {
        const auto far = glideBy->choiceIndex() == 1 ? juce::jmax (0.08f, std::abs ((float) v.key - v.from) / 12.0f) : 1.0f;
        v.glideAt = juce::jmin (1.0f, v.glideAt + dt * 1000.0f / (glide->natural() * far * std::exp2 (juce::jlimit (-10.0f, 10.0f, m[dGlide]))));
    }
    v.note = v.from + ((float) v.key - v.from) * v.glideAt;
    if (glideSteps->isOn()) v.note = std::round (v.note);
    const auto holdBeats = (float) beatsOf (holdFollow->choiceIndex());
    v.holdPhase += dt * (holdBeats > 0.0f ? tempo / 60.0f / holdBeats : holdRate->natural() * std::exp2 (juce::jlimit (-10.0f, 10.0f, m[dHoldRate])));
    if (v.holdPhase >= 1.0f)
    {
        v.holdPhase -= std::floor (v.holdPhase);
        const auto from = holdFrom->choiceIndex();
        v.held = from == sHold ? v.held : from == sRandom || from == sRandomAll ? random() : sourceOf (v, from);
    }
    const auto lag = juce::jlimit (0.0f, 1.0f, holdLag->get() + m[dHoldLag]);
    v.lagged += (v.held - v.lagged) * (lag <= 0.0f ? 1.0f : 1.0f - std::exp (-dt / (0.002f + 1.5f * lag * lag)));

    // The routes. What they move is heard at the next step at the latest
    std::array<float, numDestinations> to {};
    for (const auto& r : route)
    {
        const auto where = r.to->choiceIndex(), from = r.source->choiceIndex();
        if (where == dNone || from == sNone) continue;
        to[(size_t) where] += 0.01f * (r.amount->natural() * sourceOf (v, from) + r.offset->natural());
    }
    // 100% goes all the way: ten octaves of pitch or cutoff, the whole of a knob
    to[dRate1] *= 16.6f; to[dRate2] *= 16.6f; to[dHoldRate] *= 16.6f; to[dGlide] *= 10.0f;
    for (size_t i = 0; i < 3; ++i) for (size_t k : { 1u, 2u, 3u, 4u, 6u }) to[(size_t) dEnv + i * dNumEnv + k] *= 15.9f;
    v.moved = to;

    // Where everything that glides is going
    std::array<float, numGlides> goal {};
    v.drift += (v.driftTo - v.drift) * dt * 0.8f;
    if (std::abs (v.driftTo - v.drift) < 0.05f) v.driftTo = random();
    const auto detune = juce::jlimit (0.0f, 1.0f, unisonDetune->get() + to[dDetune]);
    const auto played = v.note + 120.0f * to[dPitch] + 12.0f * to[dPitchFine] + v.detune * detune * detune * 0.5f + 0.25f * v.drift * drift->get();
    for (size_t o = 0; o < 3; ++o)
    {
        const auto& p = osc[o];
        const auto note = played + 12.0f * (float) (p.octave->choiceIndex() - 3) + p.semi->natural() + 0.01f * p.fine->natural() + bend * p.bend->natural() + 120.0f * to[dPitch1 + o] + 12.0f * to[dPitchFine1 + o];
        goal[step1 + o] = juce::jlimit (1.0e-6f, 0.25f, 440.0f * std::exp2 ((note - 69.0f) / 12.0f) / rate);
        goal[shape1 + o] = juce::jlimit (-1.0f, 1.0f, 0.01f * p.shape->natural() + 2.0f * to[dShape1 + o]);
    }
    const auto unit = [] (float x) { return juce::jlimit (0.0f, 1.0f, x); };
    const auto bends = unit (fm->get() + to[dFm]);
    goal[push] = fmKind->choiceIndex() == 0 ? bends * 32.0f / (2.0f * pi) : bends * 6.0f; // an index of 32, or six octaves each way
    const auto mix = [&] (size_t k, float level, float balance)
    {
        // In the middle both filters get all of it
        level = unit (level);
        balance = unit (balance);
        goal[toOne + k] = 0.4f * level * juce::jmin (1.0f, 2.0f - 2.0f * balance);
        goal[toTwo + k] = 0.4f * level * juce::jmin (1.0f, 2.0f * balance);
    };
    for (size_t o = 0; o < 3; ++o) mix (o, osc[o].level->get() + to[dLevel1 + o], osc[o].balance->get() + to[dBalance1 + o]);
    mix (3, ring->get() + to[dRing], ringBalance->get() + to[dRingBalance]);
    mix (4, noise->get() + to[dNoise], noiseBalance->get() + to[dNoiseBalance]);
    goal[series] = unit (seriesLevel->get() + to[dSeries]);

    const auto swept = sourceOf (v, sEnv2);
    float octaves[2];
    for (size_t f = 0; f < 2; ++f)
    {
        const auto& p = filter[f];
        const auto base = f == 1 && follows->isOn() ? std::log2 (filter[0].cutoff->natural()) + 10.0f * to[dCutoff1] + offset2->natural() : std::log2 (p.cutoff->natural());
        octaves[f] = base + 10.0f * to[f == 0 ? dCutoff1 : dCutoff2] + 10.0f * swept * (0.01f * p.envelope->natural() + 2.0f * to[f == 0 ? dEnvelope1 : dEnvelope2])
                   + (v.note - 60.0f) / 12.0f * (0.01f * p.keys->natural() + 3.0f * to[f == 0 ? dKeys1 : dKeys2]);
        const auto hz = juce::jlimit (16.0f, 0.21f * rate, std::exp2 (juce::jlimit (2.0f, 16.0f, octaves[f])));
        const auto isVowel = types[f] >= vowel1 && types[f] <= vowel3;
        if (isVowel) v.filters[f].s[15] = rate;
        goal[f == 0 ? g1 : g2] = isVowel ? unit (std::log2 (hz / 20.0f) / 10.0f) : inTurns (types[f]) ? hz / rate : std::tan (pi * hz / rate);
        goal[f == 0 ? r1 : r2] = unit (p.resonance->get() + to[f == 0 ? dResonance1 : dResonance2]);
    }

    const auto n = stack();
    const auto loud = juce::jmax (0.0f, sourceOf (v, sEnv1)) * juce::jlimit (0.0f, 2.0f, 1.0f + to[dVolume]) / std::sqrt ((float) n);
    const auto place = to[dPan] * 2.0f + width->get() * (n > 1 ? v.place : 0.35f * ((float) (index % 4) / 1.5f - 1.0f));
    const auto out = [&] (size_t left, float level, float pan)
    {
        const auto angle = pi * 0.25f * (1.0f + juce::jlimit (-1.0f, 1.0f, pan + place));
        goal[left] = 1.41421356f * loud * level * std::cos (angle);
        goal[left + 1] = 1.41421356f * loud * level * std::sin (angle);
    };
    out (left1, unit (filter[0].out->get() + to[dOut1]) * (inverted->isOn() ? -1.0f : 1.0f), 0.01f * filter[0].pan->natural() + 2.0f * to[dPan1]);
    out (left2, unit (filter[1].out->get() + to[dOut2]), 0.01f * filter[1].pan->natural() + 2.0f * to[dPan2]);
    out (leftPre, unit (preOut->get() + to[dOutPre]), 0.01f * prePan->natural() + 2.0f * to[dPanPre]);

    if (std::exchange (v.isNew, false))
        for (size_t k = 0; k < (size_t) left1; ++k) v.now[k] = goal[k]; // only the loudness comes up from nothing
    for (size_t k = 0; k < (size_t) numGlides; ++k) v.by[k] = (goal[k] - v.now[k]) / (float) (2 * every);
}

void AtomicModule::render (Voice& v, int from, int samples)
{
    const auto way = fmWay->choiceIndex(), kind = fmKind->choiceIndex(), syncs = sync->choiceIndex(), pre = preFrom->choiceIndex();
    const auto isPink = noiseColour->choiceIndex() == 0;
    const auto needsNoise = noise->get() > 0.0f || v.now[toOne + 4] > 0.0f || v.now[toTwo + 4] > 0.0f || pre == 6;
    const auto second = filter[1].out->get() > 0.0f || v.now[left2] != 0.0f || v.by[left2] != 0.0f || v.now[right2] != 0.0f || v.by[right2] != 0.0f;
    for (int i = from; i < from + samples; ++i)
    {
        auto& now = v.now;
        for (size_t k = 0; k < (size_t) numGlides; ++k) now[k] += v.by[k];

        // Each oscillator, bent by what the others gave last
        float gives[3];
        auto wrapped = false;
        float ago = 0.0f;
        for (size_t o = 0; o < 3; ++o)
        {
            const auto bentBy = o == 0 ? v.last[1] + (way == 1 ? v.last[2] : 0.0f) : o == 1 && way == 0 ? v.last[2] : 0.0f;
            auto step = now[step1 + o], along = 0.0f;
            if (bentBy != 0.0f && now[push] > 1.0e-6f)
            {
                if (kind == 0) along = now[push] * bentBy;
                else           step = juce::jmin (0.25f, step * std::exp2 (now[push] * bentBy));
            }
            auto& phase = v.phase[o];
            const auto lookedAt = [along] (float p) { p += along; return p - std::floor (p); };
            const auto follows1 = o > 0 && wrapped && syncs > (o == 1 ? 0 : 2);
            if (follows1 && syncs % 2 == 1) v.direction[o] = -v.direction[o]; // soft: it turns round
            if (syncs % 2 == 0 || (o == 2 && syncs < 3) || o == 0) v.direction[o] = 1.0f;
            phase += v.direction[o] * step;
            const auto turned = phase >= 1.0f;
            phase -= std::floor (phase);
            if (o == 0 && turned) { wrapped = true; ago = juce::jlimit (0.0f, 1.0f, phase / step); }
            if (follows1 && syncs % 2 == 0)
            {
                // Hard: started again when 1 came round, part of a sample ago; the jump is smoothed on both sides of it
                auto before = phase - ago * step;
                before -= std::floor (before);
                phase = ago * step;
                const auto jump = waveOf<false> (waves[o], lookedAt (0.0f), now[shape1 + o], step) - waveOf<false> (waves[o], lookedAt (before), now[shape1 + o], step);
                v.last[o] += 0.5f * jump * ago * ago;
                gives[o] = waveOf<false> (waves[o], lookedAt (phase), now[shape1 + o], step) - 0.5f * jump * (1.0f - ago) * (1.0f - ago);
            }
            else gives[o] = waveOf<true> (waves[o], lookedAt (phase), now[shape1 + o], step);
        }
        float source[5] { v.last[0], v.last[1], v.last[2], v.last[0] * v.last[1], 0.0f }; // a sample late, so that sync can be smoothed
        for (size_t o = 0; o < 3; ++o) v.last[o] = gives[o];
        if (needsNoise)
        {
            const auto white = random();
            if (isPink)
            {
                v.pink[0] = 0.99765f * v.pink[0] + white * 0.0990460f;
                v.pink[1] = 0.96300f * v.pink[1] + white * 0.2965164f;
                v.pink[2] = 0.57000f * v.pink[2] + white * 1.0526913f;
                source[4] = 0.25f * (v.pink[0] + v.pink[1] + v.pink[2] + white * 0.1848f);
            }
            else source[4] = white;
        }

        float in1 = 0.0f, in2 = 0.0f;
        for (size_t k = 0; k < 5; ++k) { in1 += source[k] * now[toOne + k]; in2 += source[k] * now[toTwo + k]; }
        const auto y1 = filterOnce (v.filters[0], types[0], in1, now[g1], juce::jlimit (0.0f, 1.0f, now[r1]));
        in2 += y1 * now[series];
        const auto y2 = second ? filterOnce (v.filters[1], types[1], in2, now[g2], juce::jlimit (0.0f, 1.0f, now[r2])) : 0.0f;
        const auto raw = pre < 3 ? 0.4f * source[pre] : pre == 3 ? in1 : pre == 4 ? in2 : 0.4f * source[pre - 2];
        bus[0][(size_t) i] += y1 * now[left1] + y2 * now[left2] + raw * now[leftPre];
        bus[1][(size_t) i] += y1 * now[right1] + y2 * now[right2] + raw * now[rightPre];
    }
}

/** What all voices go through together. */
void AtomicModule::driveBus (int samples)
{
    const auto kind = drive->choiceIndex();
    if (kind == 0) { squash.fill (0.0f); tone.fill (0.0f); return; }
    const auto stepOf = [this] (float ms) { return 1.0f - std::exp (-1.0f / (ms * 0.001f * rate)); };
    const auto ease = stepOf (15.0f), up = stepOf (kind == 1 ? 6.0f : 1.0f), down = stepOf (kind == 1 ? 160.0f : 70.0f), dull = stepOf (0.035f);
    const auto want = juce::jlimit (0.0f, 1.0f, driveAmount->get() + [this] { for (auto& v : voices) if (v.sounding && v.age == strikes) return v.moved[dDrive]; return 0.0f; }());
    for (size_t i = 0; i < (size_t) samples; ++i)
    {
        driveNow += (want - driveNow) * ease;
        const auto a = driveNow;
        auto &l = bus[0][i], &r = bus[1][i];
        if (kind <= 2)
        {
            const auto size = juce::jmax (std::abs (l), std::abs (r));
            squash[0] += (size - squash[0]) * (size > squash[0] ? up : down);
            const auto limit = 0.5f - 0.42f * a, over = squash[0] / limit;
            const auto gain = (over > 1.0f ? std::pow (over, kind == 1 ? -0.65f : -0.95f) : 1.0f) * (1.0f + (kind == 1 ? 1.4f : 2.2f) * a);
            l *= gain; r *= gain;
            continue;
        }
        for (size_t ch = 0; ch < 2; ++ch)
        {
            auto& x = bus[ch][i];
            if (kind == 3)      x = (std::tanh ((1.0f + 8.0f * a) * x + 0.25f) - 0.2449f) / (1.0f + 2.2f * a);
            else if (kind == 4) x = std::tanh ((2.0f + 40.0f * a * a) * x) * 0.55f;
            else
            {
                const auto y = kind == 5 ? std::tanh ((1.5f + 14.0f * a) * x + 0.15f) - 0.1489f : juce::jlimit (-1.0f, 1.0f, (4.0f + 120.0f * a) * x);
                tone[ch] += (y - tone[ch]) * dull;
                x = (kind == 5 ? 0.6f : 0.45f) * tone[ch];
            }
        }
    }
}

void AtomicModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const auto total = buffer.getNumSamples();
    float* out[] { buffer.getWritePointer (0), buffer.getWritePointer (1) };
    const auto loud = 0.75f * juce::Decibels::decibelsToGain (volume->natural());
    const auto blockDc = 1.0f - std::exp (-2.0f * pi * 8.0f / rate), easeGain = 1.0f - std::exp (-1.0f / (0.012f * 0.5f * rate));

    auto event = midi.begin();
    for (int done = 0; done < total;)
    {
        // Keys are heard at the next control step, a fifth of a millisecond later at most
        if (until == 0)
        {
            for (; event != midi.end() && (*event).samplePosition <= done; ++event) handle ((*event).getMessage());
            control();
            for (int k = 0; k < numVoices; ++k)
            {
                auto& v = voices[(size_t) k];
                if (! v.sounding) continue;
                if (v.env[0].stage == Contour::idle && std::abs (v.now[left1]) + std::abs (v.now[right1]) + std::abs (v.now[left2]) + std::abs (v.now[right2]) + std::abs (v.now[leftPre]) + std::abs (v.now[rightPre]) < 1.0e-5f) { rest (v); continue; }
                control (v, k);
            }
            until = every;
        }
        const auto n = juce::jmin (until, total - done);
        until -= n;
        auto any = false;
        for (auto& v : voices) any = any || v.sounding;
        if (! any && quiet > 4096 && std::abs (dc[0]) + std::abs (dc[1]) < 1.0e-6f)
        {
            for (auto& d : dc) d = 0.0f;
            for (int i = 0; i < n; ++i) out[0][done + i] = out[1][done + i] = 0.0f;
            done += n;
            continue;
        }
        quiet = any ? 0 : quiet + n;

        for (auto& b : bus) b.fill (0.0f);
        for (auto& v : voices) if (v.sounding) render (v, 0, 2 * n);
        driveBus (2 * n);
        for (int i = 0; i < n; ++i)
        {
            at = (at + 2) & 63;
            gainNow += (loud - gainNow) * easeGain;
            for (size_t ch = 0; ch < 2; ++ch)
            {
                auto& h = history[ch];
                h[(size_t) ((at - 1) & 63)] = bus[ch][(size_t) (2 * i)];
                h[(size_t) at] = bus[ch][(size_t) (2 * i + 1)];
                float sum = 0.0f;
                for (int tap = 0; tap < taps; ++tap) sum += kernel[(size_t) tap] * h[(size_t) ((at - tap) & 63)];
                dc[ch] += (sum - dc[ch]) * blockDc;
                out[ch][done + i] = (sum - dc[ch]) * gainNow;
            }
        }
        done += n;
    }
    for (; event != midi.end(); ++event) handle ((*event).getMessage());
}

//==============================================================================
const std::vector<AtomicSound>& atomicSounds()
{
    enum { sine, tri, pulse };
    enum { down3, down2, down1, same, up1, up2, up3 };
    enum { softSync = 1, hardSync, softBoth, hardBoth };
    enum { chain321, both, just2 };
    enum { offPedal, compressor, limiter, tube, distortion, amplifier, fuzz };
    enum { chords, oneNote, legato };
    enum { attackDecay, allOfIt, whileHeld, once };
    enum { always = 1, inLegato };
    enum { bar1 = 3, half = 5, quarter = 8, eighth = 11, sixteenth = 14 };
    using A = AtomicModule;
    static const std::vector<AtomicSound> sounds {
        // Pads
        { "Event Horizon", "Atomic Galaxy pads", { { "fine2", -9 }, { "level3", 0.6f }, { "octave3", down1 }, { "cutoff1", 700 }, { "resonance1", 0.25f }, { "envelope1", 20 }, { "attack1", 900 }, { "release1", 2200 }, { "attack2", 2500 },
            { "decay2", 4000 }, { "sustain2", 50 }, { "from2", A::sLfo2 }, { "to2", A::dCutoff1 }, { "amount2", 5 }, { "rate2", 0.12f }, { "width", 0.8f }, { "drift", 0.3f }, { "volume", 1 } } },
        { "Nebula Voices", "Atomic Galaxy pads", { { "wave2", pulse }, { "shape2", 20 }, { "balance1", 0.5f }, { "balance2", 0.5f }, { "filter1", A::vowel1 }, { "filter2", A::vowel2 }, { "cutoff1", 600 }, { "cutoff2", 400 }, { "envelope1", 0 }, { "keys1", 0 },
            { "resonance1", 0.5f }, { "resonance2", 0.5f }, { "out2", 0.8f }, { "pan1", -50 }, { "pan2", 50 }, { "from2", A::sLfo2 }, { "to2", A::dCutoff1 }, { "amount2", 35 }, { "from3", A::sLfo2 + 1 }, { "to3", A::dCutoff2 }, { "amount3", 35 },
            { "rate2", 0.15f }, { "attack1", 500 }, { "release1", 1600 }, { "volume", 0 } } },
        { "Eight Pole Dusk", "Atomic Galaxy pads", { { "filter1", A::low8 }, { "shape1", 60 }, { "fine2", 11 }, { "cutoff1", 500 }, { "resonance1", 0.4f }, { "envelope1", 25 }, { "attack2", 1800 }, { "decay2", 3000 }, { "sustain2", 30 },
            { "attack1", 600 }, { "release1", 1800 }, { "width", 0.7f }, { "volume", 4 } } },
        { "Phase Drift", "Atomic Galaxy pads", { { "filter1", A::phaseWarp }, { "cutoff1", 900 }, { "resonance1", 0.55f }, { "envelope1", 0 }, { "keys1", 20 }, { "series", 1 }, { "filter2", A::creamy4 }, { "cutoff2", 3500 }, { "out1", 0 }, { "out2", 1 },
            { "from2", A::sLfo2 + 2 }, { "to2", A::dCutoff1 }, { "amount2", 14 }, { "rate2", 0.09f }, { "attack1", 700 }, { "release1", 2000 }, { "width", 0.6f }, { "volume", 2 } } },
        { "Bent Glass", "Atomic Galaxy pads", { { "wave1", sine }, { "wave2", sine }, { "shape1", 40 }, { "shape2", -40 }, { "octave2", up1 }, { "level2", 0.5f }, { "from2", A::sLfo2 }, { "to2", A::dShape1 }, { "amount2", 25 }, { "from3", A::sEnv2 }, { "to3", A::dShape2 },
            { "amount3", 40 }, { "cutoff1", 5000 }, { "envelope1", 0 }, { "attack1", 350 }, { "release1", 1500 }, { "rate2", 0.3f }, { "width", 0.6f }, { "volume", 2 } } },
        { "Octave Fog", "Atomic Galaxy pads", { { "filter1", A::twoBands }, { "cutoff1", 600 }, { "resonance1", 0.45f }, { "envelope1", 12 }, { "keys1", 60 }, { "noise", 0.15f }, { "noiseColour", 0 }, { "preOut", 0.12f }, { "attack1", 800 }, { "release1", 2500 },
            { "attack2", 2000 }, { "decay2", 5000 }, { "width", 0.8f }, { "volume", -2 } } },

        // Leads
        { "Reactor Lead", "Atomic Galaxy leads", { { "mode", legato }, { "unison", 1 }, { "unisonDetune", 0.35f }, { "glideWhen", inLegato }, { "glide", 70 }, { "cutoff1", 2200 }, { "resonance1", 0.35f }, { "envelope1", 22 }, { "decay2", 700 }, { "drive", tube },
            { "driveAmount", 0.3f }, { "width", 0.6f }, { "volume", 0 } } },
        { "Hard Sync Comet", "Atomic Galaxy leads", { { "mode", legato }, { "sync", hardSync }, { "level1", 0 }, { "level2", 1 }, { "semi2", 7 }, { "fine2", 0 }, { "from2", A::sEnv3 }, { "to2", A::dPitch2 }, { "amount2", 18 }, { "attack3", 1 }, { "decay3", 900 }, { "sustain3", 20 },
            { "cutoff1", 7000 }, { "envelope1", 5 }, { "volume", 2 } } },
        { "Soft Sync Whisper", "Atomic Galaxy leads", { { "mode", legato }, { "sync", softSync }, { "level1", 0.3f }, { "wave2", tri }, { "shape2", 0 }, { "octave2", up1 }, { "from2", A::sLfo2 }, { "to2", A::dPitchFine2 }, { "amount2", 40 }, { "rate2", 0.4f }, { "cutoff1", 4500 },
            { "envelope1", 0 }, { "attack1", 25 }, { "release1", 400 }, { "volume", 3 } } },
        { "Fuzz Pilot", "Atomic Galaxy leads", { { "mode", legato }, { "glideWhen", always }, { "glide", 45 }, { "wave2", pulse }, { "shape2", 0 }, { "octave2", down1 }, { "cutoff1", 3000 }, { "drive", fuzz }, { "driveAmount", 0.35f }, { "volume", -4 } } },
        { "Hollow Comb Reed", "Atomic Galaxy leads", { { "filter1", A::comb2 }, { "cutoff1", 261.6f }, { "keys1", 100 }, { "resonance1", 0.7f }, { "envelope1", 0 }, { "level2", 0 }, { "level1", 0.5f }, { "shape1", 0 }, { "noise", 0.12f }, { "attack1", 40 }, { "release1", 250 }, { "volume", 0 } } },
        { "Vowel Soloist", "Atomic Galaxy leads", { { "mode", legato }, { "wave1", pulse }, { "shape1", 60 }, { "level2", 0.5f }, { "filter1", A::vowel2 }, { "cutoff1", 300 }, { "resonance1", 0.6f }, { "keys1", 0 }, { "envelope1", 45 }, { "attack2", 120 }, { "decay2", 900 },
            { "sustain2", 40 }, { "from2", A::sWheel }, { "to2", A::dCutoff1 }, { "amount2", 50 }, { "volume", 5 } } },

        // Basses
        { "Heavy Element", "Atomic Galaxy basses", { { "mode", oneNote }, { "octave1", down1 }, { "octave2", down1 }, { "level3", 0.8f }, { "wave3", pulse }, { "shape3", 0 }, { "octave3", down2 }, { "cutoff1", 260 }, { "resonance1", 0.3f }, { "envelope1", 30 }, { "decay2", 300 },
            { "sustain2", 20 }, { "release1", 80 }, { "volume", 2 } } },
        { "Silver Squelch", "Atomic Galaxy basses", { { "mode", legato }, { "glideWhen", inLegato }, { "glide", 60 }, { "filter1", A::silver3 }, { "octave1", down1 }, { "level2", 0 }, { "level1", 1 }, { "cutoff1", 180 }, { "resonance1", 0.88f }, { "envelope1", 38 }, { "decay2", 260 }, { "sustain2", 0 },
            { "touch2", 0.7f }, { "release1", 60 }, { "drive", distortion }, { "driveAmount", 0.12f }, { "volume", -1 } } },
        { "Clipped Growl", "Atomic Galaxy basses", { { "mode", oneNote }, { "filter1", A::clipped4 }, { "octave1", down1 }, { "octave2", down1 }, { "wave2", pulse }, { "shape2", 40 }, { "cutoff1", 420 }, { "resonance1", 0.45f }, { "envelope1", 24 }, { "decay2", 450 }, { "sustain2", 30 },
            { "from2", A::sLfo2 + 4 }, { "to2", A::dCutoff1 }, { "amount2", 6 }, { "rate2", 27 }, { "release1", 90 }, { "volume", 1 } } },
        { "Steel Tube Bass", "Atomic Galaxy basses", { { "wave1", sine }, { "wave2", sine }, { "octave1", down1 }, { "octave2", down1 }, { "fine2", 0 }, { "level2", 0 }, { "level1", 1 }, { "fm", 0.045f }, { "from2", A::sEnv2 }, { "to2", A::dFm }, { "amount2", 9 }, { "attack2", 0.5f }, { "decay2", 350 },
            { "sustain2", 10 }, { "cutoff1", 8000 }, { "resonance1", 0 }, { "envelope1", 0 }, { "release1", 120 }, { "volume", 0 } } },
        { "Sub Orbit", "Atomic Galaxy basses", { { "mode", legato }, { "wave1", sine }, { "octave1", down1 }, { "level1", 1 }, { "wave2", tri }, { "shape2", 0 }, { "octave2", down1 }, { "fine2", 0 }, { "level2", 0.5f }, { "cutoff1", 800 }, { "resonance1", 0 }, { "envelope1", 0 }, { "drive", compressor }, { "driveAmount", 0.3f }, { "release1", 100 }, { "volume", 0 } } },

        // Keys and plucks
        { "Ringing Atoms", "Atomic Galaxy keys", { { "wave1", sine }, { "wave2", sine }, { "octave2", up1 }, { "semi2", 7 }, { "fine2", 4 }, { "level1", 0.6f }, { "level2", 0 }, { "ring", 0.6f }, { "attack1", 1 }, { "decay1", 2200 }, { "sustain1", 0 }, { "release1", 900 }, { "cutoff1", 9000 }, { "envelope1", 0 }, { "touch1", 0.6f }, { "volume", 4 } } },
        { "Plucked Comb", "Atomic Galaxy keys", { { "filter1", A::comb1 }, { "cutoff1", 261.6f }, { "keys1", 100 }, { "resonance1", 0.99f }, { "envelope1", 0 }, { "level1", 0 }, { "level2", 0 }, { "from2", A::sEnv2 }, { "to2", A::dNoise }, { "amount2", 100 }, { "noise", 0 }, { "attack2", 0.5f },
            { "decay2", 40 }, { "sustain2", 0 }, { "decay1", 3000 }, { "sustain1", 0 }, { "release1", 500 }, { "volume", 11 } } },
        { "Glass Particle", "Atomic Galaxy keys", { { "wave1", sine }, { "wave2", sine }, { "octave2", up2 }, { "fine2", 3 }, { "level2", 0 }, { "level1", 0.9f }, { "from2", A::sEnv2 }, { "to2", A::dFm }, { "amount2", 7 }, { "attack2", 0.5f }, { "decay2", 700 }, { "sustain2", 0 }, { "touch2", 0.7f },
            { "decay1", 2600 }, { "sustain1", 0 }, { "release1", 700 }, { "touch1", 0.6f }, { "cutoff1", 12000 }, { "envelope1", 0 }, { "volume", 2 } } },
        { "Creamy Poly Keys", "Atomic Galaxy keys", { { "filter1", A::creamy4 }, { "cutoff1", 900 }, { "resonance1", 0.3f }, { "envelope1", 28 }, { "decay2", 600 }, { "sustain2", 25 }, { "decay1", 1800 }, { "sustain1", 45 }, { "release1", 300 }, { "touch1", 0.5f }, { "width", 0.5f }, { "volume", 2 } } },
        { "Muted Quark", "Atomic Galaxy keys", { { "filter1", A::band6 }, { "cutoff1", 700 }, { "resonance1", 0.3f }, { "envelope1", 18 }, { "decay2", 300 }, { "sustain2", 0 }, { "decay1", 800 }, { "sustain1", 0 }, { "release1", 200 }, { "preOut", 0.15f }, { "volume", 9 } } },

        // Rhythms and movement
        { "Pulsar", "Atomic Galaxy movement", { { "from2", A::sLfo2 + 6 }, { "to2", A::dVolume }, { "amount2", 50 }, { "offset2", -50 }, { "follow2", sixteenth }, { "cutoff1", 1500 }, { "resonance1", 0.4f }, { "envelope1", 15 }, { "release1", 500 }, { "volume", 3 } } },
        { "Random Isotopes", "Atomic Galaxy movement", { { "holdFrom", A::sRandom }, { "holdFollow", sixteenth }, { "from2", A::sHold }, { "to2", A::dCutoff1 }, { "amount2", 18 }, { "from3", A::sHold }, { "to3", A::dPan }, { "amount3", 40 }, { "cutoff1", 1200 }, { "resonance1", 0.6f }, { "envelope1", 0 }, { "release1", 600 }, { "volume", 2 } } },
        { "Looping Half-life", "Atomic Galaxy movement", { { "loop3", attackDecay }, { "attack3", 5 }, { "decay3", 330 }, { "sustain3", 0 }, { "from2", A::sEnv3 }, { "to2", A::dCutoff1 }, { "amount2", 35 }, { "cutoff1", 250 }, { "resonance1", 0.5f }, { "envelope1", 0 }, { "release1", 700 }, { "volume", 4 } } },
        { "Bent by Curve", "Atomic Galaxy movement", { { "curveFrom", A::sLfo2 + 4 }, { "curve0", 0 }, { "curve1", 100 }, { "curve2", 20 }, { "curve3", 60 }, { "curve4", -40 }, { "curve5", 80 }, { "curve6", 0 }, { "curve7", 40 }, { "curve8", -60 }, { "follow2", bar1 }, { "from2", A::sCurve }, { "to2", A::dCutoff1 },
            { "amount2", 25 }, { "cutoff1", 700 }, { "resonance1", 0.55f }, { "envelope1", 0 }, { "release1", 800 }, { "volume", 3 } } },

        // Effects
        { "Big Bang", "Atomic Galaxy effects", { { "noise", 0.9f }, { "level1", 0.5f }, { "level2", 0 }, { "octave1", down2 }, { "cutoff1", 200 }, { "envelope1", 60 }, { "attack2", 1 }, { "decay2", 2800 }, { "sustain2", 0 }, { "decay1", 3500 }, { "sustain1", 0 }, { "release1", 3000 }, { "drive", distortion }, { "driveAmount", 0.4f }, { "volume", 0 } } },
        { "Falling Satellite", "Atomic Galaxy effects", { { "from2", A::sEnv3 }, { "to2", A::dPitch }, { "amount2", 30 }, { "attack3", 1 }, { "decay3", 3000 }, { "decayShape3", 0 }, { "sustain3", 0 }, { "from3", A::sLfo2 }, { "to3", A::dPitchFine }, { "amount3", 60 }, { "rate2", 9 }, { "wave1", pulse }, { "shape1", 50 }, { "level2", 0 },
            { "cutoff1", 5000 }, { "decay1", 3200 }, { "sustain1", 0 }, { "release1", 900 }, { "volume", 4 } } },
        { "Alien Weather", "Atomic Galaxy effects", { { "level1", 0 }, { "level2", 0 }, { "noise", 1 }, { "filter1", A::band6 }, { "cutoff1", 900 }, { "resonance1", 0.9f }, { "envelope1", 0 }, { "keys1", 100 }, { "from2", A::sLfo2 + 2 }, { "to2", A::dCutoff1 }, { "amount2", 12 }, { "rate2", 0.2f }, { "from3", A::sLfo1 }, { "to3", A::dCutoff1 }, { "amount3", 4 },
            { "wheel1", 0 }, { "rate1", 0.53f }, { "attack1", 900 }, { "release1", 2500 }, { "volume", 12 } } },
        { "Metal Storm", "Atomic Galaxy effects", { { "wave1", pulse }, { "wave2", pulse }, { "wave3", tri }, { "semi2", 6 }, { "octave3", up1 }, { "fine3", 40 }, { "level3", 0.3f }, { "fmKind", 1 }, { "fm", 0.4f }, { "fmWay", both }, { "ring", 0.6f }, { "level2", 0.2f }, { "level1", 0.4f }, { "filter1", A::bandLimit }, { "cutoff1", 2500 }, { "resonance1", 0.2f }, { "envelope1", 0 },
            { "from2", A::sLfo2 }, { "to2", A::dFm }, { "amount2", 25 }, { "rate2", 0.3f }, { "attack1", 60 }, { "release1", 900 }, { "volume", 4 } } },

        { "Solar Wind", "Atomic Galaxy pads", { { "noise", 0.35f }, { "noiseColour", 0 }, { "filter1", A::band2 }, { "cutoff1", 900 }, { "resonance1", 0.5f },
            { "envelope1", 0 }, { "from2", A::sLfo2 }, { "to2", A::dCutoff1 }, { "amount2", 25 }, { "rate2", 0.1f }, { "attack1", 1200 }, { "release1", 3500 },
            { "width", 0.8f } } },
        { "Comet Trail", "Atomic Galaxy pads", { { "wave1", pulse }, { "shape1", 30 }, { "wave2", pulse }, { "shape2", -30 }, { "fine2", 12 }, { "from2", A::sLfo1 },
            { "to2", A::dShape1 }, { "amount2", 40 }, { "from3", A::sLfo1 + 4 }, { "to3", A::dShape2 }, { "amount3", 40 }, { "rate1", 0.4f }, { "from1", A::sLfo2 },
            { "to1", A::dCutoff1 }, { "amount1", 10 }, { "cutoff1", 1800 }, { "attack1", 500 }, { "release1", 1800 }, { "width", 0.7f } } },
        { "Dark Matter", "Atomic Galaxy pads", { { "octave1", down1 }, { "octave2", down1 }, { "filter1", A::creamy4 }, { "cutoff1", 350 }, { "resonance1", 0.35f },
            { "envelope1", 30 }, { "attack2", 3500 }, { "decay2", 5000 }, { "sustain2", 40 }, { "attack1", 1000 }, { "release1", 3000 }, { "width", 0.6f } } },
        { "Vowel Nebula", "Atomic Galaxy pads", { { "filter1", A::vowel3 }, { "cutoff1", 700 }, { "resonance1", 0.6f }, { "envelope1", 0 }, { "from2", A::sLfo2 },
            { "to2", A::dCutoff1 }, { "amount2", 45 }, { "rate2", 0.08f }, { "fine2", 9 }, { "attack1", 800 }, { "release1", 2400 }, { "width", 0.8f } } },
        { "Comb Ocean", "Atomic Galaxy pads", { { "filter1", A::comb1 }, { "cutoff1", 300 }, { "resonance1", 0.6f }, { "envelope1", 0 }, { "keys1", 100 },
            { "from2", A::sLfo2 }, { "to2", A::dCutoff1 }, { "amount2", 6 }, { "rate2", 0.13f }, { "attack1", 900 }, { "release1", 2800 }, { "width", 0.9f },
            { "noise", 0.08f } } },
        { "Three Moons", "Atomic Galaxy pads", { { "level3", 0.7f }, { "octave3", up1 }, { "fine2", -8 }, { "fine3", 5 }, { "wave3", tri }, { "filter1", A::silver3 },
            { "cutoff1", 1400 }, { "envelope1", 12 }, { "attack2", 1500 }, { "decay2", 4000 }, { "attack1", 600 }, { "release1", 2200 }, { "width", 0.7f } } },
        { "Sine Halo", "Atomic Galaxy pads", { { "wave1", sine }, { "shape1", 0 }, { "wave2", sine }, { "shape2", 0 }, { "octave2", up1 }, { "fine2", 6 },
            { "level2", 0.5f }, { "wave3", sine }, { "shape3", 30 }, { "semi3", 7 }, { "octave3", up1 }, { "level3", 0.3f }, { "cutoff1", 9000 }, { "envelope1", 0 },
            { "attack1", 1100 }, { "release1", 3500 }, { "width", 0.9f } } },
        { "Split Orbit", "Atomic Galaxy pads", { { "balance1", 0 }, { "balance2", 1 }, { "filter1", A::low8 }, { "filter2", A::high4 }, { "cutoff1", 800 },
            { "cutoff2", 900 }, { "out2", 0.8f }, { "pan1", -60 }, { "pan2", 60 }, { "envelope1", 15 }, { "envelope2", -10 }, { "attack1", 500 }, { "release1", 2000 } } },
        { "Warped Dawn", "Atomic Galaxy pads", { { "filter1", A::phaseWarp }, { "cutoff1", 500 }, { "resonance1", 0.4f }, { "envelope1", 35 }, { "attack2", 5000 },
            { "decay2", 8000 }, { "sustain2", 60 }, { "wave2", pulse }, { "shape2", 0 }, { "fine2", 10 }, { "attack1", 700 }, { "release1", 2500 }, { "width", 0.8f } } },
        { "Tidal Lock", "Atomic Galaxy pads", { { "from2", A::sLfo2 }, { "to2", A::dCutoff1 }, { "amount2", 30 }, { "follow2", 1 }, { "filter1", A::ladder4 },
            { "cutoff1", 600 }, { "resonance1", 0.4f }, { "envelope1", 0 }, { "fine2", 14 }, { "attack1", 300 }, { "release1", 1500 }, { "width", 0.7f } } },

        { "Photon Torpedo", "Atomic Galaxy leads", { { "mode", legato }, { "glideWhen", inLegato }, { "glide", 60 }, { "wave2", pulse }, { "shape2", 0 },
            { "octave2", down1 }, { "cutoff1", 1800 }, { "resonance1", 0.45f }, { "envelope1", 35 }, { "decay2", 500 }, { "drive", distortion }, { "driveAmount", 0.4f } } },
        { "Ring Theory", "Atomic Galaxy leads", { { "mode", oneNote }, { "ring", 0.7f }, { "level1", 0.3f }, { "level2", 0.2f }, { "semi2", 7 }, { "cutoff1", 4000 },
            { "envelope1", 10 }, { "wave1", pulse }, { "shape1", 0 }, { "wave2", sine }, { "shape2", 0 } } },
        { "Whistling Quasar", "Atomic Galaxy leads", { { "mode", legato }, { "wave1", sine }, { "shape1", 0 }, { "level2", 0 }, { "cutoff1", 9000 }, { "envelope1", 0 },
            { "attack1", 40 }, { "release1", 350 }, { "glideWhen", always }, { "glide", 120 }, { "from2", A::sLfo1 }, { "to2", A::dPitchFine }, { "amount2", 12 },
            { "rate1", 5.4f } } },
        { "FM Meteor", "Atomic Galaxy leads", { { "mode", oneNote }, { "fm", 0.35f }, { "wave1", sine }, { "wave2", sine }, { "shape1", 0 }, { "shape2", 0 },
            { "octave2", up1 }, { "level2", 0.2f }, { "from2", A::sEnv2 }, { "to2", A::dFm }, { "amount2", 40 }, { "decay2", 600 }, { "sustain2", 20 },
            { "cutoff1", 7000 }, { "envelope1", 0 } } },
        { "Three Voice Unison", "Atomic Galaxy leads", { { "mode", legato }, { "unison", 2 }, { "unisonDetune", 0.45f }, { "level3", 0.6f }, { "octave3", down1 },
            { "cutoff1", 3000 }, { "resonance1", 0.2f }, { "envelope1", 15 }, { "glide", 50 }, { "glideWhen", inLegato }, { "width", 0.8f }, { "drive", tube },
            { "driveAmount", 0.2f } } },
        { "Telescope Lead", "Atomic Galaxy leads", { { "filter1", A::band6 }, { "cutoff1", 1200 }, { "resonance1", 0.3f }, { "envelope1", 25 }, { "decay2", 800 },
            { "mode", legato }, { "glide", 45 }, { "glideWhen", inLegato }, { "keys1", 90 }, { "fine2", 10 } } },
        { "Gravity Bend", "Atomic Galaxy leads", { { "mode", legato }, { "glideWhen", always }, { "glide", 220 }, { "filter1", A::clipped4 }, { "cutoff1", 1500 },
            { "resonance1", 0.5f }, { "envelope1", 20 }, { "level3", 0.5f }, { "octave3", down1 }, { "drive", amplifier }, { "driveAmount", 0.35f } } },
        { "Shape Runner", "Atomic Galaxy leads", { { "mode", oneNote }, { "wave1", pulse }, { "wave2", tri }, { "shape2", 40 }, { "from2", A::sLfo2 },
            { "to2", A::dShape1 }, { "amount2", 60 }, { "from3", A::sLfo2 + 1 }, { "to3", A::dShape2 }, { "amount3", 60 }, { "rate2", 1.2f }, { "cutoff1", 4500 },
            { "resonance1", 0.2f }, { "envelope1", 10 } } },
        { "Softened Reed", "Atomic Galaxy leads", { { "mode", legato }, { "wave1", pulse }, { "shape1", 70 }, { "level2", 0.25f }, { "octave2", up1 }, { "wave2", sine },
            { "shape2", 0 }, { "filter1", A::clean2 }, { "cutoff1", 2500 }, { "attack1", 35 }, { "release1", 180 }, { "noise", 0.04f } } },
        { "Pressure Vessel", "Atomic Galaxy leads", { { "mode", legato }, { "sync", softBoth }, { "semi2", 5 }, { "from2", A::sPressure }, { "to2", A::dPitch2 },
            { "amount2", 20 }, { "from3", A::sPressure }, { "to3", A::dCutoff1 }, { "amount3", 30 }, { "cutoff1", 2200 }, { "resonance1", 0.35f }, { "envelope1", 15 },
            { "glide", 40 }, { "glideWhen", inLegato } } },

        { "Neutron Star", "Atomic Galaxy basses", { { "octave1", down1 }, { "octave2", down2 }, { "wave2", pulse }, { "shape2", 0 }, { "filter1", A::ladder4 },
            { "cutoff1", 300 }, { "resonance1", 0.35f }, { "envelope1", 35 }, { "decay2", 250 }, { "sustain2", 15 }, { "mode", oneNote }, { "release1", 80 } } },
        { "Square Root Bass", "Atomic Galaxy basses", { { "wave1", pulse }, { "shape1", 0 }, { "octave1", down1 }, { "level2", 0 }, { "level3", 0.5f }, { "wave3", sine },
            { "octave3", down2 }, { "shape3", 0 }, { "cutoff1", 700 }, { "envelope1", 20 }, { "decay2", 300 }, { "mode", oneNote }, { "release1", 70 } } },
        { "Electron Slap", "Atomic Galaxy basses", { { "octave1", down1 }, { "octave2", down1 }, { "filter1", A::creamy4 }, { "cutoff1", 400 }, { "resonance1", 0.5f },
            { "envelope1", 55 }, { "decay2", 90 }, { "sustain2", 0 }, { "noise", 0.1f }, { "decay1", 600 }, { "sustain1", 40 }, { "mode", oneNote }, { "release1", 60 },
            { "drive", compressor }, { "driveAmount", 0.5f } } },
        { "Fold Space Bass", "Atomic Galaxy basses", { { "octave1", down1 }, { "wave1", tri }, { "shape1", 30 }, { "level2", 0.4f }, { "octave2", down2 },
            { "wave2", sine }, { "shape2", 0 }, { "from2", A::sEnv2 }, { "to2", A::dShape1 }, { "amount2", 60 }, { "decay2", 450 }, { "sustain2", 10 },
            { "cutoff1", 3000 }, { "envelope1", 0 }, { "mode", oneNote }, { "release1", 70 } } },
        { "Dark Star Growl", "Atomic Galaxy basses", { { "octave1", down1 }, { "octave2", down1 }, { "fine2", 18 }, { "filter1", A::vowel1 }, { "cutoff1", 400 },
            { "resonance1", 0.5f }, { "envelope1", 0 }, { "from2", A::sLfo1 }, { "to2", A::dCutoff1 }, { "amount2", 40 }, { "follow1", 11 }, { "mode", legato },
            { "drive", distortion }, { "driveAmount", 0.35f }, { "release1", 90 } } },
        { "Gluon", "Atomic Galaxy basses", { { "octave1", down1 }, { "octave2", down1 }, { "sync", hardSync }, { "level1", 0.3f }, { "semi2", 4 }, { "from2", A::sEnv2 },
            { "to2", A::dPitch2 }, { "amount2", 14 }, { "decay2", 160 }, { "sustain2", 0 }, { "cutoff1", 1500 }, { "envelope1", 20 }, { "mode", oneNote },
            { "release1", 70 } } },
        { "Rubber Comet", "Atomic Galaxy basses", { { "octave1", down1 }, { "wave1", tri }, { "shape1", 0 }, { "level2", 0.5f }, { "octave2", down1 }, { "wave2", pulse },
            { "shape2", 20 }, { "filter1", A::silver3 }, { "cutoff1", 350 }, { "resonance1", 0.6f }, { "envelope1", 30 }, { "decay2", 220 }, { "sustain2", 10 },
            { "glideWhen", inLegato }, { "glide", 70 }, { "mode", legato }, { "release1", 90 } } },
        { "Fuzz Planet", "Atomic Galaxy basses", { { "octave1", down1 }, { "octave2", down1 }, { "level3", 0.6f }, { "octave3", down2 }, { "cutoff1", 900 },
            { "resonance1", 0.2f }, { "envelope1", 20 }, { "decay2", 300 }, { "drive", fuzz }, { "driveAmount", 0.45f }, { "mode", oneNote }, { "release1", 80 } } },
        { "Eight Pole Low", "Atomic Galaxy basses", { { "octave1", down1 }, { "octave2", down1 }, { "filter1", A::low8 }, { "cutoff1", 350 }, { "resonance1", 0.3f },
            { "envelope1", 40 }, { "decay2", 350 }, { "sustain2", 20 }, { "mode", oneNote }, { "release1", 80 }, { "fine2", 10 } } },
        { "Tight Orbit Bass", "Atomic Galaxy basses", { { "octave1", down1 }, { "level2", 0 }, { "wave1", tri }, { "shape1", 100 }, { "filter1", A::ladder4 },
            { "cutoff1", 250 }, { "envelope1", 60 }, { "decay2", 70 }, { "sustain2", 0 }, { "decay1", 220 }, { "sustain1", 0 }, { "mode", oneNote }, { "release1", 50 } } },

        { "Isotope Piano", "Atomic Galaxy keys", { { "wave1", sine }, { "shape1", 20 }, { "wave2", sine }, { "shape2", 0 }, { "octave2", up1 }, { "level2", 0.3f },
            { "fm", 0.15f }, { "from2", A::sEnv2 }, { "to2", A::dFm }, { "amount2", 25 }, { "decay2", 250 }, { "sustain2", 0 }, { "cutoff1", 5000 }, { "envelope1", 0 },
            { "decay1", 2200 }, { "sustain1", 0 }, { "release1", 300 }, { "touch1", 0.6f } } },
        { "Quantum Clav", "Atomic Galaxy keys", { { "wave1", pulse }, { "shape1", 60 }, { "level2", 0 }, { "filter1", A::high2 }, { "cutoff1", 500 },
            { "resonance1", 0.4f }, { "envelope1", 0 }, { "decay1", 700 }, { "sustain1", 0 }, { "release1", 60 }, { "touch1", 0.5f } } },
        { "Comb Harp", "Atomic Galaxy keys", { { "filter1", A::comb2 }, { "cutoff1", 250 }, { "keys1", 100 }, { "resonance1", 0.8f }, { "envelope1", 0 },
            { "noise", 0.3f }, { "level1", 0.3f }, { "level2", 0 }, { "decay1", 1600 }, { "sustain1", 0 }, { "release1", 1300 }, { "touch1", 0.5f }, { "width", 0.6f } } },
        { "Particle Organ", "Atomic Galaxy keys", { { "wave1", sine }, { "shape1", 0 }, { "wave2", sine }, { "shape2", 0 }, { "octave2", up1 }, { "wave3", sine },
            { "shape3", 0 }, { "octave3", up2 }, { "level3", 0.4f }, { "cutoff1", 9000 }, { "envelope1", 0 }, { "sustain1", 100 }, { "release1", 70 }, { "touch1", 0 },
            { "from2", A::sLfo1 }, { "to2", A::dVolume }, { "amount2", 12 }, { "rate1", 6.3f } } },
        { "Half Spin Keys", "Atomic Galaxy keys", { { "fine2", 5 }, { "cutoff1", 700 }, { "envelope1", 40 }, { "decay2", 500 }, { "sustain2", 0 }, { "decay1", 1400 },
            { "sustain1", 30 }, { "release1", 300 }, { "touch1", 0.5f }, { "filter1", A::creamy4 } } },
        { "Glass Orbit", "Atomic Galaxy keys", { { "wave1", sine }, { "shape1", 0 }, { "wave2", sine }, { "shape2", 0 }, { "ring", 0.5f }, { "semi2", 5 },
            { "octave2", up2 }, { "level2", 0.1f }, { "cutoff1", 9000 }, { "envelope1", 0 }, { "decay1", 1500 }, { "sustain1", 0 }, { "release1", 1400 },
            { "touch1", 0.5f }, { "width", 0.7f } } },
        { "Muon Marimba", "Atomic Galaxy keys", { { "wave1", sine }, { "shape1", 0 }, { "wave2", sine }, { "shape2", 0 }, { "octave2", up2 }, { "level2", 0.25f },
            { "decay1", 350 }, { "sustain1", 0 }, { "release1", 300 }, { "from2", A::sEnv2 }, { "to2", A::dLevel2 }, { "amount2", -40 }, { "decay2", 40 },
            { "cutoff1", 7000 }, { "envelope1", 0 }, { "touch1", 0.6f } } },
        { "Bright Matter", "Atomic Galaxy keys", { { "wave1", pulse }, { "shape1", -20 }, { "fine2", 9 }, { "cutoff1", 2500 }, { "resonance1", 0.2f }, { "envelope1", 30 },
            { "decay2", 200 }, { "sustain2", 10 }, { "decay1", 900 }, { "sustain1", 10 }, { "release1", 400 }, { "width", 0.7f }, { "unison", 1 }, { "unisonDetune", 0.2f } } },
        { "Lunar Reed Organ", "Atomic Galaxy keys", { { "wave1", pulse }, { "shape1", 65 }, { "wave2", pulse }, { "shape2", 40 }, { "octave2", down1 },
            { "filter1", A::clean2 }, { "cutoff1", 2200 }, { "envelope1", 0 }, { "attack1", 50 }, { "sustain1", 100 }, { "release1", 140 }, { "touch1", 0.1f } } },
        { "Nylon Orbit", "Atomic Galaxy keys", { { "wave1", tri }, { "shape1", 40 }, { "level2", 0.3f }, { "wave2", sine }, { "shape2", 0 }, { "filter1", A::ladder4 },
            { "cutoff1", 500 }, { "envelope1", 40 }, { "decay2", 160 }, { "sustain2", 0 }, { "decay1", 1000 }, { "sustain1", 0 }, { "release1", 300 }, { "touch1", 0.6f } } },

        { "Gated Galaxy", "Atomic Galaxy movement", { { "from2", A::sLfo1 + 3 }, { "to2", A::dVolume }, { "amount2", 80 }, { "follow1", 14 }, { "cutoff1", 3000 },
            { "envelope1", 0 }, { "fine2", 13 }, { "release1", 400 }, { "width", 0.8f }, { "unison", 1 }, { "unisonDetune", 0.3f } } },
        { "Stepping Isotopes", "Atomic Galaxy movement", { { "from2", A::sHold }, { "to2", A::dPitch }, { "amount2", 7 }, { "holdFrom", A::sRandomAll },
            { "holdFollow", 11 }, { "cutoff1", 1500 }, { "resonance1", 0.45f }, { "envelope1", 20 }, { "decay2", 200 }, { "mode", oneNote }, { "release1", 150 } } },
        { "Opposite Orbits", "Atomic Galaxy movement", { { "filter1", A::band2 }, { "filter2", A::band2 }, { "balance2", 1 }, { "out2", 0.8f }, { "cutoff1", 800 },
            { "cutoff2", 1600 }, { "resonance1", 0.5f }, { "resonance2", 0.5f }, { "from2", A::sLfo2 }, { "to2", A::dCutoff1 }, { "amount2", 35 }, { "from3", A::sLfo2 },
            { "to3", A::dCutoff2 }, { "amount3", -35 }, { "rate2", 0.35f }, { "envelope1", 0 }, { "pan1", -70 }, { "pan2", 70 }, { "attack1", 200 }, { "release1", 1300 } } },
        { "Breathing Atom", "Atomic Galaxy movement", { { "loop2", allOfIt }, { "attack2", 700 }, { "decay2", 900 }, { "sustain2", 0 }, { "envelope1", 55 },
            { "cutoff1", 400 }, { "resonance1", 0.4f }, { "attack1", 200 }, { "release1", 1500 }, { "fine2", 11 }, { "width", 0.7f } } },
        { "Panning Swarm", "Atomic Galaxy movement", { { "unison", 2 }, { "unisonDetune", 0.6f }, { "from2", A::sLfo1 }, { "to2", A::dPan }, { "amount2", 80 },
            { "rate1", 0.6f }, { "cutoff1", 2000 }, { "resonance1", 0.2f }, { "envelope1", 0 }, { "noise", 0.1f }, { "attack1", 400 }, { "release1", 1800 }, { "width", 1 } } },
        { "Triplet Collider", "Atomic Galaxy movement", { { "from2", A::sLfo1 + 2 }, { "to2", A::dCutoff1 }, { "amount2", 45 }, { "follow1", 12 }, { "cutoff1", 700 },
            { "resonance1", 0.55f }, { "envelope1", 0 }, { "wave2", pulse }, { "shape2", 10 }, { "release1", 250 }, { "drive", tube }, { "driveAmount", 0.3f } } },
        { "Random Constellation", "Atomic Galaxy movement", { { "from2", A::sRandom }, { "to2", A::dPan }, { "amount2", 90 }, { "from3", A::sRandom },
            { "to3", A::dCutoff1 }, { "amount3", 30 }, { "cutoff1", 1200 }, { "resonance1", 0.5f }, { "envelope1", 30 }, { "decay2", 150 }, { "sustain2", 0 },
            { "decay1", 450 }, { "sustain1", 0 }, { "release1", 500 }, { "width", 0.8f } } },
        { "Ring Cycle", "Atomic Galaxy movement", { { "ring", 0.6f }, { "level1", 0.4f }, { "level2", 0.3f }, { "from2", A::sLfo2 }, { "to2", A::dPitch2 },
            { "amount2", 12 }, { "rate2", 0.12f }, { "cutoff1", 3500 }, { "envelope1", 0 }, { "attack1", 300 }, { "release1", 1800 }, { "width", 0.7f } } },
        { "Wheel Of Vowels", "Atomic Galaxy movement", { { "filter1", A::vowel2 }, { "cutoff1", 500 }, { "resonance1", 0.6f }, { "envelope1", 0 }, { "from2", A::sWheel },
            { "to2", A::dCutoff1 }, { "amount2", 60 }, { "from3", A::sLfo2 }, { "to3", A::dCutoff1 }, { "amount3", 15 }, { "rate2", 0.5f }, { "fine2", 8 },
            { "mode", legato }, { "release1", 250 } } },
        { "Curved Steps", "Atomic Galaxy movement", { { "curveFrom", A::sLfo1 + 2 }, { "curve0", -100 }, { "curve1", -100 }, { "curve2", -40 }, { "curve3", -40 },
            { "curve4", 20 }, { "curve5", 20 }, { "curve6", 60 }, { "curve7", 60 }, { "curve8", 100 }, { "from2", A::sCurve }, { "to2", A::dCutoff1 }, { "amount2", 45 },
            { "follow1", 5 }, { "cutoff1", 900 }, { "resonance1", 0.5f }, { "envelope1", 0 }, { "release1", 300 } } },

        { "Reentry", "Atomic Galaxy effects", { { "noise", 0.8f }, { "noiseColour", 0 }, { "level1", 0.2f }, { "level2", 0.2f }, { "octave1", down2 },
            { "filter1", A::ladder4 }, { "cutoff1", 200 }, { "resonance1", 0.4f }, { "envelope1", 70 }, { "attack2", 4000 }, { "decay2", 6000 }, { "attack1", 2000 },
            { "release1", 3000 }, { "drive", distortion }, { "driveAmount", 0.3f } } },
        { "Atom Smasher", "Atomic Galaxy effects", { { "fm", 0.8f }, { "fmKind", 1 }, { "semi2", 6 }, { "octave2", up1 }, { "from2", A::sHold }, { "to2", A::dFm },
            { "amount2", 60 }, { "holdFrom", A::sRandomAll }, { "holdRate", 13 }, { "cutoff1", 5000 }, { "envelope1", 0 }, { "decay1", 800 }, { "sustain1", 40 },
            { "release1", 500 }, { "mode", oneNote } } },
        { "Warning Light", "Atomic Galaxy effects", { { "from2", A::sLfo1 + 3 }, { "to2", A::dPitch }, { "amount2", 5 }, { "rate1", 1.8f }, { "wave1", pulse },
            { "shape1", 0 }, { "level2", 0 }, { "filter1", A::band2 }, { "cutoff1", 1400 }, { "envelope1", 0 }, { "release1", 200 } } },
        { "Space Dust", "Atomic Galaxy effects", { { "noise", 1 }, { "noiseColour", 1 }, { "level1", 0 }, { "level2", 0 }, { "filter1", A::comb3 }, { "cutoff1", 700 },
            { "resonance1", 0.8f }, { "envelope1", 0 }, { "from2", A::sHold }, { "to2", A::dCutoff1 }, { "amount2", 50 }, { "holdFrom", A::sRandomAll }, { "holdRate", 7 },
            { "holdLag", 0.3f }, { "attack1", 300 }, { "release1", 2000 }, { "width", 0.9f } } },
        { "Shrinking Star", "Atomic Galaxy effects", { { "from2", A::sEnv3 }, { "to2", A::dPitch }, { "amount2", 24 }, { "attack3", 1 }, { "decay3", 6000 },
            { "sustain3", -100 }, { "cutoff1", 4000 }, { "resonance1", 0.3f }, { "envelope1", 10 }, { "ring", 0.4f }, { "release1", 2500 }, { "width", 0.6f } } },
        { "Time Slip", "Atomic Galaxy effects", { { "from2", A::sLfo1 + 2 }, { "to2", A::dPitch }, { "amount2", 12 }, { "from3", A::sLfo2 }, { "to3", A::dRate1 },
            { "amount3", 60 }, { "rate1", 2 }, { "rate2", 0.1f }, { "sync", hardSync }, { "semi2", 7 }, { "cutoff1", 3000 }, { "envelope1", 0 }, { "release1", 800 } } },
        { "Contact Mic", "Atomic Galaxy effects", { { "noise", 0.2f }, { "filter1", A::comb4 }, { "cutoff1", 180 }, { "resonance1", 0.9f }, { "envelope1", 20 },
            { "decay2", 60 }, { "sustain2", 0 }, { "level1", 0.15f }, { "level2", 0 }, { "decay1", 500 }, { "sustain1", 0 }, { "release1", 500 }, { "drive", compressor },
            { "driveAmount", 0.6f } } },

        { "Supernova Brass", "Atomic Galaxy brass", { { "fine2", 11 }, { "level3", 0.4f }, { "octave3", down1 }, { "cutoff1", 500 }, { "envelope1", 50 },
            { "attack2", 45 }, { "decay2", 900 }, { "sustain2", 45 }, { "attack1", 20 }, { "release1", 220 }, { "filter1", A::creamy4 }, { "width", 0.5f } } },
        { "Moon Base Horns", "Atomic Galaxy brass", { { "fine2", 7 }, { "filter1", A::ladder4 }, { "cutoff1", 350 }, { "envelope1", 40 }, { "attack2", 120 },
            { "decay2", 1500 }, { "sustain2", 50 }, { "attack1", 70 }, { "release1", 350 }, { "touch2", 0.6f } } },
        { "Laser Stabs", "Atomic Galaxy brass", { { "unison", 1 }, { "unisonDetune", 0.35f }, { "cutoff1", 700 }, { "resonance1", 0.25f }, { "envelope1", 60 },
            { "attack2", 5 }, { "decay2", 200 }, { "sustain2", 10 }, { "decay1", 350 }, { "sustain1", 30 }, { "release1", 140 }, { "width", 0.8f } } },
        { "Low Orbit Brass", "Atomic Galaxy brass", { { "octave1", down1 }, { "octave2", down1 }, { "fine2", 12 }, { "cutoff1", 300 }, { "envelope1", 55 },
            { "attack2", 60 }, { "decay2", 700 }, { "sustain2", 40 }, { "attack1", 30 }, { "release1", 250 }, { "drive", tube }, { "driveAmount", 0.25f } } },
        { "Fifth Moon Fanfare", "Atomic Galaxy brass", { { "semi2", 7 }, { "fine2", 0 }, { "level2", 0.6f }, { "cutoff1", 700 }, { "envelope1", 45 }, { "attack2", 25 },
            { "decay2", 600 }, { "sustain2", 50 }, { "attack1", 12 }, { "release1", 200 } } },

        { "Meteor Shower", "Atomic Galaxy plucks", { { "wave1", tri }, { "shape1", 60 }, { "octave2", up1 }, { "fine2", 6 }, { "cutoff1", 900 }, { "resonance1", 0.5f },
            { "envelope1", 50 }, { "decay2", 110 }, { "sustain2", 0 }, { "decay1", 400 }, { "sustain1", 0 }, { "release1", 700 }, { "from2", A::sRandom },
            { "to2", A::dPan }, { "amount2", 80 }, { "width", 0.9f } } },
        { "Pebble On Glass", "Atomic Galaxy plucks", { { "wave1", sine }, { "shape1", 50 }, { "level2", 0 }, { "from2", A::sEnv2 }, { "to2", A::dPitch }, { "amount2", 9 },
            { "decay2", 25 }, { "sustain2", 0 }, { "envelope1", 0 }, { "cutoff1", 7000 }, { "decay1", 260 }, { "sustain1", 0 }, { "release1", 260 }, { "octave1", up1 } } },
        { "Square Orbit Pluck", "Atomic Galaxy plucks", { { "wave1", pulse }, { "shape1", 0 }, { "wave2", pulse }, { "shape2", 30 }, { "fine2", 8 },
            { "filter1", A::ladder4 }, { "cutoff1", 450 }, { "resonance1", 0.4f }, { "envelope1", 55 }, { "decay2", 180 }, { "sustain2", 0 }, { "decay1", 600 },
            { "sustain1", 0 }, { "release1", 450 } } },
        { "Phase Pluck", "Atomic Galaxy plucks", { { "filter1", A::phaseWarp }, { "cutoff1", 1500 }, { "resonance1", 0.6f }, { "envelope1", 45 }, { "decay2", 200 },
            { "sustain2", 0 }, { "decay1", 700 }, { "sustain1", 0 }, { "release1", 500 }, { "width", 0.7f } } },
        { "Banjo Satellite", "Atomic Galaxy plucks", { { "wave1", pulse }, { "shape1", 75 }, { "filter1", A::high2 }, { "cutoff1", 600 }, { "envelope1", -20 },
            { "decay2", 100 }, { "sustain2", 0 }, { "level2", 0.4f }, { "fine2", 4 }, { "decay1", 380 }, { "sustain1", 0 }, { "release1", 160 }, { "touch1", 0.6f } } },
        { "Deep Space Koto", "Atomic Galaxy plucks", { { "sync", hardSync }, { "level1", 0.2f }, { "semi2", 5 }, { "from2", A::sEnv2 }, { "to2", A::dPitch2 },
            { "amount2", 10 }, { "decay2", 120 }, { "sustain2", 0 }, { "cutoff1", 3500 }, { "envelope1", 0 }, { "decay1", 900 }, { "sustain1", 0 }, { "release1", 700 } } },
        { "Spring Loaded", "Atomic Galaxy plucks", { { "filter1", A::twoBands }, { "cutoff1", 700 }, { "resonance1", 0.6f }, { "envelope1", 45 }, { "decay2", 90 },
            { "sustain2", 0 }, { "decay1", 320 }, { "sustain1", 0 }, { "release1", 240 }, { "mode", chords }, { "drive", compressor }, { "driveAmount", 0.3f } } },
        { "Lunar Drops", "Atomic Galaxy plucks", { { "wave1", sine }, { "shape1", 0 }, { "wave2", sine }, { "shape2", 0 }, { "semi2", 7 }, { "octave2", up1 },
            { "level2", 0.4f }, { "decay1", 550 }, { "sustain1", 0 }, { "release1", 900 }, { "cutoff1", 9000 }, { "envelope1", 0 }, { "from2", A::sRandomAll },
            { "to2", A::dLevel2 }, { "amount2", 40 }, { "width", 0.8f } } },
    };
    return sounds;
}

} // namespace ek
