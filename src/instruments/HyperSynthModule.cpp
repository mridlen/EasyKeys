#include "HyperSynthModule.h"
#include "SupersawModule.h"
#include <complex>
#include <numeric>

namespace ek
{

// New choices go at the end of a list, and grownLists() says how long it was, so that saved sounds keep theirs
static const juce::StringArray sourceNames { "Off", "LFO 1", "LFO 2", "LFO 3", "Filter envelope", "Loudness envelope", "Mod wheel", "Touch", "Pressure", "Key",
                                             "Envelope 3", "Envelope 4", "Random per note", "Pitch wheel", "LFO 1 upwards", "LFO 2 upwards", "LFO 3 upwards" };
static const juce::StringArray targetNames { "Pitch", "Osc 1 pitch", "Osc 2 pitch", "Osc 1 shape", "Osc 2 shape", "Osc 2 level", "Both cutoffs", "Cutoff 1",
                                             "Cutoff 2", "Resonance", "Saturation", "Formant", "Pan", "Volume",
                                             "Osc 1 level", "Osc 3 level", "Noise", "FM", "Osc 1 width", "Osc 2 width", "Osc 3 pitch",
                                             "Sub oscillator", "Ring modulation", "All oscillators", "Filter envelope", "Filter 2 envelope",
                                             "Filter attack", "Filter decay", "Filter release", "Loudness attack", "Loudness decay", "Loudness release",
                                             "LFO 1 speed", "LFO 2 speed", "LFO 3 speed", "Unison detune", "Drive", "Chorus mix", "Echo mix", "Reverb mix" };
/** What a route can be brought in by: the sources, and the first is none. */
static juce::StringArray viaNames() { auto v = sourceNames; v.set (0, "Always"); return v; }
static const juce::StringArray modelNames { "Classic", "HyperSaw", "Wavetable", "Grain", "Wave pulse", "Grain cloud", "Vowels" };
static const juce::StringArray delayNames { "1/16", "1/8 triplet", "1/8", "1/8 dotted", "1/4 triplet", "1/4", "1/4 dotted", "1/2" };

const std::vector<HyperSynthModule::Grown>& HyperSynthModule::grownLists()
{
    static const auto lists = []
    {
        std::vector<Grown> v { { "osc1Model", 4, 7 }, { "osc2Model", 4, 7 }, { "type1", 5, 8 }, { "unison", 4, 8 }, { "chorusMode", 3, 4 }, { "driveType", 3, 3 } };
        for (int i = 1; i <= 12; ++i) // six of them in the first version
        {
            v.push_back ({ "route" + juce::String (i) + "From", 10, 14 });
            v.push_back ({ "route" + juce::String (i) + "To", 14, 21 });
        }
        return v;
    }();
    return lists;
}

double HyperSynthModule::delayBeats (int choice)
{
    static constexpr double beats[] { 0.25, 1.0 / 3.0, 0.5, 0.75, 2.0 / 3.0, 1.0, 1.5, 2.0 };
    return beats[juce::jlimit (0, 7, choice)];
}

HyperSynthModule::HyperSynthModule()
    : Module ({ "hyper", "Hyper Synth", "Hypersaws, wavetables, grains and vowels, sync and FM, two filters, a big mod matrix and its own effects", 0xff5fb3e8, true }),
      tables (wavetables())
{
    for (int i = 0; i < 2; ++i)
    {
        auto& o = osc[(size_t) i];
        const auto id = "osc" + juce::String (i + 1), name = "Oscillator " + juce::String (i + 1) + " ";
        o.model = &add (Param::choice (id + "Model", name + "kind", modelNames, i == 0 ? hyperSaw : classic));
        o.semi = &add (Param::linear (id + "Semi", name + "semitones", -24.0f, 24.0f, 0.0f, "st"));
        o.fine = &add (Param::linear (id + "Fine", name + "fine tune", -50.0f, 50.0f, i == 0 ? 0.0f : 6.0f, "ct"));
        o.shape = &add (Param::percent (id + "Shape", name + "shape: saw to pulse, detune, or place in the table", i == 0 ? 0.45f : 0.0f));
        o.width = &add (Param::percent (id + "Width", name + "pulse width, or how loud the outer saws are", 0.5f));
        o.saws = &add (Param::choice (id + "Saws", name + "saws", { "3", "5", "7", "9" }, 3));
        o.table = &add (Param::choice (id + "Table", name + "waves", wavetableNames(), 0));
        o.formant = &add (Param::linear (id + "Formant", name + "formant of its grains", -12.0f, 36.0f, 12.0f, "st"));
        o.level = &add (Param::percent (id + "Level", name + "level", i == 0 ? 0.8f : 0.0f));
    }
    subLevel = &add (Param::percent ("subLevel", "Sub oscillator", 0.0f));
    subWave = &add (Param::choice ("subWave", "Sub oscillator wave", { "Square", "Triangle" }, 0));
    noiseLevel = &add (Param::percent ("noise", "Noise", 0.0f));
    ringLevel = &add (Param::percent ("ring", "Ring modulation of 1 by 2", 0.0f));
    sync = &add (Param::toggle ("sync", "Oscillator 2 starts again with 1 (sync)", false));
    fm = &add (Param::percent ("fm", "Oscillator 1 bends the pitch of 2 (FM)", 0.0f));
    thirdWave = &add (Param::choice ("osc3Wave", "Oscillator 3", { "Off", "Saw", "Pulse", "Sine", "Triangle" }, thirdOff));
    thirdSemi = &add (Param::linear ("osc3Semi", "Oscillator 3 semitones", -24.0f, 24.0f, -12.0f, "st"));
    thirdFine = &add (Param::linear ("osc3Fine", "Oscillator 3 fine tune", -50.0f, 50.0f, 0.0f, "ct"));
    thirdLevel = &add (Param::percent ("osc3Level", "Oscillator 3 level", 0.5f));

    type1 = &add (Param::choice ("type1", "Filter 1", { "Low 24 dB", "Low 12 dB", "High-pass", "Band-pass", "Notch", "Ladder 6 dB", "Ladder 12 dB", "Ladder 18 dB" }, 0));
    cutoff1 = &add (Param::logarithmic ("cutoff1", "Filter 1 cutoff", 20.0f, 18000.0f, 3000.0f, "Hz"));
    res1 = &add (Param::percent ("res1", "Filter 1 resonance", 0.15f));
    type2 = &add (Param::choice ("type2", "Filter 2", { "Low 12 dB", "High-pass", "Band-pass", "Notch" }, 1));
    cutoff2 = &add (Param::logarithmic ("cutoff2", "Filter 2 cutoff", 20.0f, 18000.0f, 20.0f, "Hz"));
    res2 = &add (Param::percent ("res2", "Filter 2 resonance", 0.0f));
    routing = &add (Param::choice ("routing", "Filters", { "In a row", "Side by side", "One for each oscillator" }, 0));
    auto env = Param::linear ("filterEnv", "Filter envelope", -100.0f, 100.0f, 35.0f, "%");
    env.bipolar = true;
    filterEnvAmount = &add (std::move (env));
    env2 = &add (Param::percent ("env2", "Filter envelope to filter 2", 0.0f));
    keyTrack = &add (Param::percent ("keyTrack", "Key follow", 0.5f));
    saturation = &add (Param::percent ("saturation", "Saturation", 0.0f));
    shaper = &add (Param::choice ("satType", "Saturation kind", { "Soft", "Hard", "Fold", "Rectify", "Fewer bits", "Lower rate" }, softShaper));
    filterTouch = &add (Param::percent ("filterTouch", "Filter envelope follows touch", 0.3f));
    const auto contourOf = [this] (Param** to, const juce::String& id, const juce::String& name, float a, float d, float s, float r)
    {
        to[0] = &add (Param::logarithmic (id + "Attack", name + " attack", 0.5f, 10000.0f, a, "ms"));
        to[1] = &add (Param::logarithmic (id + "Decay", name + " decay", 5.0f, 12000.0f, d, "ms"));
        to[2] = &add (Param::percent (id + "Sustain", name + " sustain", s));
        to[3] = &add (Param::logarithmic (id + "Release", name + " release", 5.0f, 12000.0f, r, "ms"));
    };
    contourOf (filterAdsr, "filter", "Filter", 2.0f, 600.0f, 0.4f, 300.0f);
    contourOf (loudAdsr, "loud", "Loudness", 2.0f, 600.0f, 1.0f, 300.0f);
    loudTouch = &add (Param::percent ("loudTouch", "Louder when struck harder", 0.3f));
    const auto slopeOf = [this] (const char* id, const char* name)
    {
        auto s = Param::linear (id, name, -100.0f, 100.0f, 0.0f, "%");
        s.bipolar = true;
        return &add (std::move (s));
    };
    filterSlope = slopeOf ("filterSlope", "Filter sustain falls or rises");
    loudSlope = slopeOf ("loudSlope", "Loudness sustain falls or rises");
    contourOf (env3Adsr, "env3", "Envelope 3", 2.0f, 600.0f, 0.5f, 300.0f);
    contourOf (env4Adsr, "env4", "Envelope 4", 300.0f, 1500.0f, 0.0f, 600.0f);

    for (int i = 0; i < numLfos; ++i)
    {
        const auto id = "lfo" + juce::String (i + 1), name = "LFO " + juce::String (i + 1) + " ";
        lfoShape[(size_t) i] = &add (Param::choice (id + "Shape", name + "shape", { "Sine", "Triangle", "Saw", "Square", "Random", "Smooth random" }, i == 2 ? 4 : 0));
        lfoRate[(size_t) i] = &add (Param::logarithmic (id + "Rate", name + "speed", 0.02f, 40.0f, i == 0 ? 5.0f : i == 1 ? 0.3f : 2.0f, "Hz"));
        lfoFollow[(size_t) i] = &add (Param::choice (id + "Follow", name + "follows tempo", { "Off", "1/1", "1/2", "1/4", "1/4 triplet", "1/8", "1/8 triplet", "1/16", "1/16 triplet" }, 0));
    }
    for (int i = 0; i < numRoutes; ++i)
    {
        const auto id = "route" + juce::String (i + 1), name = "Route " + juce::String (i + 1) + " ";
        routeFrom[(size_t) i] = &add (Param::choice (id + "From", name + "from", sourceNames, i == 0 ? modWheel : i == 1 ? lfo1 : none));
        routeVia[(size_t) i] = &add (Param::choice (id + "Via", name + "is brought in by", viaNames(), 0));
        routeTo[(size_t) i] = &add (Param::choice (id + "To", name + "to", targetNames, i == 0 ? toCutoffs : toPitch));
        auto a = Param::linear (id + "Amount", name + "amount", -100.0f, 100.0f, i == 0 ? 25.0f : 0.0f, "%");
        a.bipolar = true;
        routeAmount[(size_t) i] = &add (std::move (a));
    }

    mode = &add (Param::choice ("mode", "Voices", { "Chords", "One note", "Legato" }, 0));
    unisonVoices = &add (Param::choice ("unison", "Voices to a key", { "1", "2", "3", "4", "5", "6", "7", "8" }, 0));
    unisonDetune = &add (Param::percent ("unisonDetune", "Unison detune", 0.25f));
    unisonWidth = &add (Param::percent ("unisonWidth", "Unison width", 0.7f));
    auto g = Param::logarithmic ("glide", "Glide", 2.0f, 2500.0f, 2.0f, "ms");
    g.toText = [f = g.toText] (float n) { return n <= 0.0f ? juce::String ("Off") : f (n); };
    glide = &add (std::move (g));
    bendRange = &add (Param::linear ("bendRange", "Pitch wheel range", 1.0f, 12.0f, 2.0f, "st"));
    volume = &add (Param::linear ("volume", "Volume", -24.0f, 12.0f, 0.0f, "dB", 1));

    chorusMode = &add (Param::choice ("chorusMode", "Chorus, phaser or flanger", { "Off", "Chorus", "Phaser", "Flanger" }, 0));
    chorusRate = &add (Param::logarithmic ("chorusRate", "Chorus speed", 0.05f, 8.0f, 0.6f, "Hz"));
    chorusDepth = &add (Param::percent ("chorusDepth", "Chorus depth", 0.5f));
    chorusMix = &add (Param::percent ("chorusMix", "Chorus mix", 0.5f));
    delayTime = &add (Param::choice ("delayTime", "Echo time", delayNames, 3));
    delayFeedback = &add (Param::percent ("delayFeedback", "Echo repeats", 0.35f));
    delayMix = &add (Param::percent ("delayMix", "Echo mix", 0.0f));
    pingPong = &add (Param::toggle ("pingPong", "Echoes cross from side to side", true));
    reverbSize = &add (Param::percent ("reverbSize", "Reverb size", 0.6f));
    reverbMix = &add (Param::percent ("reverbMix", "Reverb mix", 0.0f));
    drive = &add (Param::percent ("drive", "Drive", 0.0f));
    driveType = &add (Param::choice ("driveType", "Drive kind", { "Warm", "Hard", "Fold", "Rectify", "Fewer bits", "Lower rate", "Low-pass", "High-pass" }, 0));
    const auto eqOf = [this] (const char* id, const char* name)
    {
        auto e = Param::linear (id, name, -12.0f, 12.0f, 0.0f, "dB", 1);
        e.bipolar = true;
        return &add (std::move (e));
    };
    eqLow = eqOf ("eqLow", "EQ low");
    eqMid = eqOf ("eqMid", "EQ middle");
    eqMidHz = &add (Param::logarithmic ("eqMidHz", "EQ middle frequency", 200.0f, 8000.0f, 1200.0f, "Hz"));
    eqHigh = eqOf ("eqHigh", "EQ high");
}

void HyperSynthModule::saveExtra (juce::XmlElement& xml) const
{
    // As the second version saved it where that loses nothing, so that an EasyKeys from before the third can open it
    const auto isNew = [this]
    {
        for (const auto& g : grownLists()) if (param (g.id).choiceIndex() >= g.second) return true;
        for (int i = 0; i < numRoutes; ++i)
            for (const auto* p : { routeVia[(size_t) i], i < 12 ? routeVia[(size_t) i] : routeFrom[(size_t) i], i < 12 ? routeVia[(size_t) i] : routeTo[(size_t) i],
                                   i < 12 ? routeVia[(size_t) i] : routeAmount[(size_t) i] })
                if (p->get() != p->spec.defaultValue || p->learned.code >= 0) return true;
        return false;
    }();
    xml.setAttribute ("hyperVersion", isNew ? 3 : 2);
    if (isNew) return;
    for (const auto& g : grownLists())
        if (auto* e = xml.getChildByAttribute ("id", g.id)) e->setAttribute ("value", juce::jmin (1.0, (double) param (g.id).get() * (param (g.id).spec.steps - 1) / (g.second - 1))); // not rounded: it may be between two
}

void HyperSynthModule::loadExtra (const juce::XmlElement& xml)
{
    // Saved when these lists were shorter: the same choice is at another place on the longer one
    const auto saved = xml.getIntAttribute ("hyperVersion", 1);
    if (saved >= 3) return;
    for (const auto& g : grownLists())
        for (auto* e : xml.getChildWithTagNameIterator ("Param"))
            if (e->getStringAttribute ("id") == g.id)
            {
                const auto value = e->getDoubleAttribute ("value");
                if (! std::isfinite (value)) break;
                const auto before = saved >= 2 ? g.second : g.first;
                auto& p = param (g.id);
                p.set ((float) (juce::jlimit (0.0, 1.0, value) * (before - 1) / (p.spec.steps - 1)));
                break;
            }
}

static float feedbackOf (float resonance) { return 4.2f * std::pow (juce::jlimit (0.0f, 1.0f, resonance), 0.9f); }
static float dampingOf (float resonance) { return 2.0f - 1.95f * juce::jlimit (0.0f, 1.0f, resonance); }

/** How a filter of two poles answers, for the panel: low, high, band or notch. */
static std::complex<float> twoPoles (int type, std::complex<float> s, float resonance)
{
    const auto k = dampingOf (resonance);
    const auto d = s * s + k * s + 1.0f;
    return (type == 0 ? 1.0f : type == 1 ? s * s : type == 2 ? k * s : s * s + 1.0f) / d * (0.4f + 0.3f * k);
}

std::vector<Page> HyperSynthModule::panel()
{
    Graph filters;
    filters.type = Graph::Type::curve;
    filters.curve = [this] (float x)
    {
        const auto hz = 20.0f * std::pow (900.0f, x);
        const std::complex<float> s1 (0.0f, hz / cutoff1->natural()), s2 (0.0f, hz / cutoff2->natural());
        std::complex<float> one;
        if (const auto t = type1->choiceIndex(); t == 0 || t >= 5)
        {
            // The ladder, heard after as many of its four stages as are chosen
            const auto k = juce::jmin (3.9f, feedbackOf (res1->get()));
            const auto p = 1.0f + s1;
            std::complex<float> after (1.0f);
            for (int stage = t == 0 ? 4 : t - 4; stage < 4; ++stage) after *= p;
            one = (1.0f + 0.5f * k) * after / (p * p * p * p + k);
        }
        else one = twoPoles (t - 1, s1, res1->get());
        const auto two = twoPoles (type2->choiceIndex(), s2, res2->get());
        const auto h = routing->choiceIndex() == serial ? one * two : 0.5f * (one + two);
        return juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (std::abs (h), -60.0f) + 36.0f) / 60.0f);
    };
    filters.dragX = "cutoff1";
    filters.dragY = "res1";
    filters.watched = { "cutoff1", "res1", "cutoff2", "res2", "type1", "type2", "routing" };
    const auto envelopeGraph = [] (const juce::String& id)
    {
        Graph g;
        g.type = Graph::Type::envelope;
        g.adsr = { id + "Attack", id + "Decay", id + "Sustain", id + "Release" };
        g.watched = g.adsr;
        return g;
    };
    const auto knobs = [] (const juce::String& id) -> std::vector<Control>
    {
        return { { id + "Attack", "Attack" }, { id + "Decay", "Decay" }, { id + "Sustain", "Sustain" }, { id + "Release", "Release" } };
    };
    auto filterKnobs = knobs ("filter"), loudKnobs = knobs ("loud");
    filterKnobs.push_back ({ "filterSlope", "Slope" });
    loudKnobs.push_back ({ "loudSlope", "Slope" });
    loudKnobs.push_back ({ "loudTouch", "Touch" });
    const auto oscillator = [] (int i) -> Section
    {
        const auto id = "osc" + juce::String (i);
        Section s { "Oscillator " + juce::String (i) + ": shape is saw to pulse, the saws' detune, the place in the waves, or the vowel", 1.0f,
                    { { { id + "Model", "" }, { id + "Saws", "Saws" }, { id + "Table", "Waves" } },
                      { { id + "Semi", "Semitones" }, { id + "Fine", "Fine" }, { id + "Shape", "Shape" }, { id + "Width", "Width" }, { id + "Formant", "Formant" }, { id + "Level", "Level" } } } };
        if (i == 2)
        {
            s.lines[0].push_back ({ "sync", "Sync" });
            s.lines[1].push_back ({ "fm", "FM" });
        }
        return s;
    };
    const auto lfo = [] (int i) -> Section
    {
        const auto id = "lfo" + juce::String (i);
        return { "LFO " + juce::String (i), 1.0f, { { { id + "Shape", "" }, { id + "Follow", "Tempo" } }, { { id + "Rate", "Speed" } } } };
    };
    const auto routes = [] (int from, int to) -> Section
    {
        // Each route a column: where from, what brings it in, where to, and how much
        std::vector<std::vector<Control>> lines (4);
        for (int i = from; i <= to; ++i)
        {
            const auto id = "route" + juce::String (i);
            lines[0].push_back ({ id + "From", "" });
            lines[1].push_back ({ id + "Via", "" });
            lines[2].push_back ({ id + "To", "" });
            lines[3].push_back ({ id + "Amount", "Route " + juce::String (i) });
        }
        return { "Routes " + juce::String (from) + " to " + juce::String (to) + ": from, brought in by, to, how much", 1.0f, lines };
    };
    return {
        { "Oscillators", {
            { oscillator (1), oscillator (2) },
            { { "Oscillator 3", 0.8f, { { { "osc3Wave", "" } }, { { "osc3Semi", "Semitones" }, { "osc3Fine", "Fine" }, { "osc3Level", "Level" } } } },
              { "Mixer", 0.8f, { { { "subWave", "Sub" } }, { { "subLevel", "Sub" }, { "noise", "Noise" }, { "ring", "Ring" } } } },
              { "Voices", 1.6f, { { { "mode", "" }, { "unison", "Voices to a key" } },
                                  { { "unisonDetune", "Detune" }, { "unisonWidth", "Width" }, { "glide", "Glide" }, { "bendRange", "Pitch wheel" }, { "volume", "Volume" } } } } } } },
        { "Filters", {
            { { "Filters: drag for filter 1", 1.6f, { { { "routing", "" }, { "type1", "1" }, { "type2", "2" } },
                                                      { { "cutoff1", "Cutoff 1" }, { "res1", "Resonance 1" }, { "cutoff2", "Cutoff 2" }, { "res2", "Resonance 2" } } }, filters },
              { "Saturation, and what moves the filters", 1.2f, { { { "satType", "" } },
                                                                  { { "saturation", "Saturation" }, { "filterEnv", "Envelope" }, { "env2", "To filter 2" }, { "keyTrack", "Key follow" }, { "filterTouch", "Touch" } } } } },
            { { "Filter envelope: slope moves the sustain", 1.2f, { filterKnobs }, envelopeGraph ("filter") },
              { "Loudness envelope", 1.4f, { loudKnobs }, envelopeGraph ("loud") } } } },
        { "Modulation", {
            { lfo (1), lfo (2), lfo (3) },
            { { "Envelope 3, for the routes", 1.0f, { knobs ("env3") }, envelopeGraph ("env3") },
              { "Envelope 4, for the routes", 1.0f, { knobs ("env4") }, envelopeGraph ("env4") } } } },
        { "Routes 1-6", { { routes (1, 3), routes (4, 6) } } },
        { "7-12", { { routes (7, 9), routes (10, 12) } } },
        { "13-18", { { routes (13, 15), routes (16, 18) } } },
        { "Effects", {
            { { "Drive", 0.6f, { { { "driveType", "" } }, { { "drive", "Drive" } } } },
              { "EQ", 1.0f, { {}, { { "eqLow", "Low" }, { "eqMid", "Middle" }, { "eqMidHz", "Frequency" }, { "eqHigh", "High" } } } } },
            { { "Chorus, phaser or flanger", 1.0f, { { { "chorusMode", "" } }, { { "chorusRate", "Speed" }, { "chorusDepth", "Depth" }, { "chorusMix", "Mix" } } } },
              { "Echo, in time with the song", 1.0f, { { { "delayTime", "" }, { "pingPong", "Side to side" } }, { { "delayFeedback", "Repeats" }, { "delayMix", "Mix" } } } },
              { "Reverb", 0.7f, { {}, { { "reverbSize", "Size" }, { "reverbMix", "Mix" } } } } } } }
    };
}

//==============================================================================
/** A falling ramp, without the sharp corner that would fold back as whistles. */
static float saw (float phase, float step)
{
    auto x = 1.0f - 2.0f * phase;
    if (phase < step)             { const auto t = phase / step;          x -= 1.0f - t * (2.0f - t); }
    else if (phase > 1.0f - step) { const auto t = (phase - 1.0f) / step; x += 1.0f + t * (2.0f + t); }
    return x;
}

/** High for 1 - width of each turn: the difference of two ramps, which has no offset whatever the width. */
static float pulse (float phase, float width, float step)
{
    auto other = phase + width;
    if (other >= 1.0f) other -= 1.0f;
    return 0.8f * (saw (phase, step) - saw (other, step));
}

/** Four poles, solved together so that resonance stays in tune however high it is turned; heard after the chosen stage. */
static float ladder (std::array<float, 4>& stages, float x, float hz, float resonance, float rate, int poles = 4)
{
    const auto k = feedbackOf (resonance);
    const auto g = std::tan (juce::MathConstants<float>::pi * juce::jlimit (20.0f, 0.2f * rate, hz) / rate);
    const auto G = g / (1.0f + g);
    const auto S = (G * G * G * stages[0] + G * G * stages[1] + G * stages[2] + stages[3]) / (1.0f + g);
    auto y = std::tanh ((0.5f * (1.0f + 0.5f * k) * x - k * S) / (1.0f + k * G * G * G * G));
    auto out = 0.0f;
    auto stage = 0;
    for (auto& st : stages)
    {
        const auto v = G * (y - st);
        y = v + st;
        st = y + v;
        if (++stage == poles) out = y;
    }
    return out;
}

/** Two poles, any of four ways out: low, high, band or notch. */
static float twoPole (float* state, int type, float x, float hz, float resonance, float rate)
{
    const auto g = std::tan (juce::MathConstants<float>::pi * juce::jlimit (20.0f, 0.45f * rate, hz) / rate);
    const auto k = dampingOf (resonance);
    const auto a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
    const auto in = std::tanh (0.7f * x);
    const auto v3 = in - state[1];
    const auto v1 = a1 * state[0] + a2 * v3;
    const auto v2 = state[1] + a2 * state[0] + a3 * v3;
    state[0] = 2.0f * v1 - state[0];
    state[1] = 2.0f * v2 - state[1];
    return (type == 0 ? v2 : type == 1 ? in - k * v1 - v2 : type == 2 ? k * v1 : in - k * v1) * (0.4f + 0.3f * k);
}

float HyperSynthModule::Contour::next (bool gate)
{
    if (! gate) { rising = false; level -= level * release; }
    else if (rising)
    {
        level += (1.3f - level) * attack;
        if (level >= 1.0f) { level = 1.0f; rising = false; }
    }
    else
    {
        // The sustain may fall or rise while the key is held
        if (slope != 0.0f) shift = juce::jlimit (-1.0f, 1.0f, shift + slope);
        level += ((shift == 0.0f ? sustain : juce::jlimit (0.0f, 1.0f, sustain + shift)) - level) * decay;
    }
    return level;
}

float HyperSynthModule::random()
{
    seed = seed * 1664525u + 1013904223u;
    return (float) (juce::int32) seed * 4.6566129e-10f;
}

float HyperSynthModule::offsetOf (int voice, int count) noexcept
{
    // Spread evenly from -1 to 1
    return count <= 1 ? 0.0f : -1.0f + 2.0f * (float) voice / (float) (count - 1);
}

//==============================================================================
void HyperSynthModule::prepareToPlay (double sr, int)
{
    rate = 2.0f * (float) sr;
    baseRate = sr;
    bend = wheel = channelPressure = 0.0f;
    pedal = false;
    fresh = true;
    seed = 5;
    for (auto& v : voices)
    {
        v = {};
        for (auto& o : v.saws) for (auto& p : o) p = 0.5f + 0.5f * random();
        for (auto& p : v.phase) p = 0.5f + 0.5f * random();
    }
    for (auto& l : chorusLines) l.prepare ((int) (sr * 0.03));
    {
        const juce::ScopedLock lock (making);
        echoRate = sr;
        if (echo != nullptr) for (auto& l : echo->lines) l.prepare ((int) (sr * 3.0));
    }
    for (auto& t : delayTone) t.setCutoff (5000.0f, sr);
    eqRate = 0.0; // its filters are made again for this rate
    delaySamples.prepare (sr, 1000.0f, 0.15);
    reverb.setSampleRate (sr);
    reset();
}

void HyperSynthModule::chosen()
{
    const juce::ScopedLock lock (making);
    if (echo != nullptr) return;
    auto made = std::make_unique<Echo>();
    for (auto& l : made->lines) l.prepare ((int) (juce::jmax (44100.0, echoRate) * 3.0));
    echo = std::move (made);
    liveEcho.store (echo.get(), std::memory_order_release);
}

void HyperSynthModule::reset()
{
    numHeld = 0;
    playing = mode->choiceIndex() + 8 * unisonVoices->choiceIndex();
    for (auto& v : voices) rest (v);
    for (auto& h : history) h.fill (0.0f);
    dc.fill (0.0f);
    quiet = 1 << 20;
    for (auto& l : chorusLines) l.clear();
    if (auto* e = liveEcho.load (std::memory_order_acquire)) for (auto& l : e->lines) l.clear();
    for (auto& a : allpass) a.fill (0.0f);
    phaserLast.fill (0.0f);
    flangerLast.fill (0.0f);
    for (auto& side : eq) for (auto& f : side) f.reset();
    for (auto& t : delayTone) t.z = 0.0f;
    reverb.reset();
    fxQuiet = 1 << 30;
    fxClear = true;
    fxMoved = {};
    driveLow.fill (0.0f);
    driveHeld.fill (0.0f);
    driveSince = 0.0f;
}

void HyperSynthModule::rest (Voice& v)
{
    v.gate = v.sounding = false;
    v.filterEnv.level = v.loudEnv.level = v.env3.level = v.env4.level = 0.0f;
    v.filter1.fill (0.0f);
    v.filter2.fill (0.0f);
}

void HyperSynthModule::start (Voice& v, int key, int strength, bool again)
{
    v.key = key;
    v.goal = (float) key;
    if (glide->natural() <= 2.0f) v.note = v.goal; // otherwise it glides from where it was
    if (! again) return;                            // legato: only the pitch moves
    v.velocity = (float) strength / 127.0f;
    v.pressure = 0.0f;
    v.filterEnv.rising = v.loudEnv.rising = v.env3.rising = v.env4.rising = true;
    v.filterEnv.shift = v.loudEnv.shift = v.env3.shift = v.env4.shift = 0.0f;
    noteSeed = noteSeed * 1664525u + 1013904223u; // its own, so that the noise stays as it was
    v.chance = (float) (juce::int32) noteSeed * 4.6566129e-10f;
    v.gate = v.sounding = true;
    v.age = ++strikes;
    if (numSlow > 0) setTimes (v); // its touch may be what they go by
}

//==============================================================================
void HyperSynthModule::findRoutes()
{
    numQuick = numSlow = 0;
    usesEnv3 = usesEnv4 = false;
    for (size_t r = 0; r < (size_t) numRoutes; ++r)
    {
        const Route route { routeFrom[r]->choiceIndex(), routeVia[r]->choiceIndex(), routeTo[r]->choiceIndex(), routeAmount[r]->natural() * 0.01f };
        if (route.from == none || route.amount == 0.0f) continue;
        if (route.to >= firstSlow) slowRoutes[(size_t) numSlow++] = route; else quickRoutes[(size_t) numQuick++] = route;
        for (const auto s : { route.from, route.via }) { usesEnv3 = usesEnv3 || s == env3Source; usesEnv4 = usesEnv4 || s == env4Source; }
    }
}

/** What each source is at now, for a voice. */
std::array<float, HyperSynthModule::numSources> HyperSynthModule::sourcesOf (const Voice& v) const
{
    return { 0.0f, lfoValue[0], lfoValue[1], lfoValue[2], v.filterEnv.level, v.loudEnv.level, wheel, v.velocity, juce::jmax (channelPressure, v.pressure), (v.note - 60.0f) / 24.0f,
             v.env3.level, v.env4.level, v.chance, bend, 0.5f + 0.5f * lfoValue[0], 0.5f + 0.5f * lfoValue[1], 0.5f + 0.5f * lfoValue[2] };
}

float HyperSynthModule::moved (const Voice& v, int target) const
{
    if (! isMoved (target)) return 0.0f;
    const auto sources = sourcesOf (v);
    auto sum = 0.0f;
    for (int r = 0; r < numSlow; ++r)
        if (const auto& route = slowRoutes[(size_t) r]; route.to == target)
            sum += route.amount * sources[(size_t) route.from] * (route.via == none ? 1.0f : sources[(size_t) route.via]);
    return sum;
}

bool HyperSynthModule::isMoved (int target) const noexcept
{
    for (int r = 0; r < numSlow; ++r) if (slowRoutes[(size_t) r].to == target) return true;
    return false;
}

/** How fast a voice's envelopes go: as the knobs say, and up to eight doublings longer or shorter by the routes. */
void HyperSynthModule::setTimes (Voice& v)
{
    const auto stepOf = [this] (float ms) { return 1.0f - std::exp (-1.0f / (juce::jmax (0.05f, ms) * 0.001f * rate)); };
    const auto slopeOf = [this] (Param* p) { const auto a = p->natural() * 0.01f; return a * std::abs (a) * 4.0f / rate; }; // all the way in a quarter second at most
    const auto timeOf = [&] (Param* p, int target) { return isMoved (target) ? juce::jlimit (0.5f, 20000.0f, p->natural() * std::exp2 (juce::jlimit (-8.0f, 8.0f, 8.0f * moved (v, target)))) : p->natural(); };
    v.filterEnv.attack = stepOf (timeOf (filterAdsr[0], toFilterAttack) / 1.466f); // it aims beyond the top, and gets there in the time shown
    v.filterEnv.decay = stepOf (timeOf (filterAdsr[1], toFilterDecay) / 3.0f);
    v.filterEnv.sustain = filterAdsr[2]->get();
    v.filterEnv.release = stepOf (timeOf (filterAdsr[3], toFilterRelease) / 4.6f);
    v.loudEnv.attack = stepOf (timeOf (loudAdsr[0], toLoudAttack) / 1.466f);
    v.loudEnv.decay = stepOf (timeOf (loudAdsr[1], toLoudDecay) / 3.0f);
    v.loudEnv.sustain = loudAdsr[2]->get();
    v.loudEnv.release = stepOf (timeOf (loudAdsr[3], toLoudRelease) / 4.6f);
    v.filterEnv.slope = slopeOf (filterSlope);
    v.loudEnv.slope = slopeOf (loudSlope);
    for (auto [c, adsr] : { std::pair<Contour*, Param**> { &v.env3, env3Adsr }, { &v.env4, env4Adsr } })
    {
        c->attack = stepOf (adsr[0]->natural() / 1.466f);
        c->decay = stepOf (adsr[1]->natural() / 3.0f);
        c->sustain = adsr[2]->get();
        c->release = stepOf (adsr[3]->natural() / 4.6f);
    }
}

void HyperSynthModule::playKey (int key, int strength)
{
    // For each voice of a unison: the same key again, else a resting voice, else the one that was let go or struck first
    const auto n = stack();
    std::array<Voice*, mostUnison> chosen {};
    for (int c = 0; c < n; ++c)
    {
        Voice* best = nullptr;
        const auto rank = [key] (const Voice& v) { return v.sounding && v.key == key ? 0 : ! v.sounding ? 1 : ! v.gate ? 2 : 3; };
        for (auto& v : voices)
        {
            if (std::find (chosen.begin(), chosen.begin() + c, &v) != chosen.begin() + c) continue;
            if (best == nullptr) { best = &v; continue; }
            if (const auto a = rank (v), b = rank (*best); a < b || (a == b && v.age < best->age)) best = &v;
        }
        chosen[(size_t) c] = best;
        best->detune = best->place = offsetOf (c, n);
        start (*best, key, strength, true);
    }
}

void HyperSynthModule::releaseUnheld()
{
    for (auto& v : voices)
        if (v.gate && std::none_of (held.begin(), held.begin() + numHeld, [&] (const Held& h) { return h.key == v.key; })) v.gate = false;
}

void HyperSynthModule::toNewest (bool pressed)
{
    // One note at a time, on the first voices: the newest key held
    const auto n = stack();
    if (numHeld == 0) { for (auto& v : voices) v.gate = false; return; }
    const auto& newest = held[(size_t) numHeld - 1];
    for (int c = 0; c < n; ++c)
    {
        auto& v = voices[(size_t) c];
        v.detune = v.place = offsetOf (c, n);
        const auto smooth = mode->choiceIndex() == legato && v.gate;
        if (pressed || v.key != newest.key || ! v.gate) start (v, newest.key, newest.velocity, ! smooth);
    }
}

void HyperSynthModule::handle (const juce::MidiMessage& m)
{
    const auto drop = [this] (auto gone)
    {
        const auto end = std::remove_if (held.begin(), held.begin() + numHeld, gone);
        numHeld = (int) (end - held.begin());
    };
    const auto isChords = mode->choiceIndex() == chords;
    if (m.isNoteOn())
    {
        drop ([&] (const Held& h) { return h.key == m.getNoteNumber(); });
        if (numHeld == (int) held.size()) drop ([first = held[0].key] (const Held& h) { return h.key == first; });
        held[(size_t) numHeld++] = { m.getNoteNumber(), m.getVelocity(), true };
        if (isChords) { playKey (m.getNoteNumber(), m.getVelocity()); releaseUnheld(); }
        else          toNewest (true);
    }
    else if (m.isNoteOff())
    {
        if (pedal) { for (auto& h : held) if (h.key == m.getNoteNumber()) h.down = false; return; }
        drop ([&] (const Held& h) { return h.key == m.getNoteNumber(); });
        if (isChords) releaseUnheld(); else toNewest (false);
    }
    else if (m.isSustainPedalOn()) pedal = true;
    else if (m.isSustainPedalOff())
    {
        pedal = false;
        drop ([] (const Held& h) { return ! h.down; });
        if (isChords) releaseUnheld(); else toNewest (false);
    }
    else if (m.isPitchWheel())         bend = (float) (m.getPitchWheelValue() - 8192) / 8192.0f;
    else if (m.isControllerOfType (1)) wheel = (float) m.getControllerValue() / 127.0f;
    else if (m.isChannelPressure())    channelPressure = (float) m.getChannelPressureValue() / 127.0f;
    else if (m.isAftertouch())
    {
        for (auto& v : voices) if (v.gate && v.key == m.getNoteNumber()) v.pressure = (float) m.getAfterTouchValue() / 127.0f;
    }
    else if (m.isAllNotesOff())        { numHeld = 0; releaseUnheld(); }
    else if (m.isAllSoundOff())        { pedal = false; reset(); }
}

void HyperSynthModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const auto total = buffer.getNumSamples();
    float* out[] { buffer.getWritePointer (0), buffer.getWritePointer (1) };

    // A new way of playing starts afresh: the voices fade as they would when let go
    if (const auto p = mode->choiceIndex() + 8 * unisonVoices->choiceIndex(); p != playing)
    {
        playing = p;
        numHeld = 0;
        for (auto& v : voices) v.gate = false;
    }

    enum { cutoff1At, cutoff2At, res1At, res2At, shape1At, shape2At, level1At, level2At, saturationAt, width1At, width2At, formant1At, formant2At };
    const std::array<float, numKnobs> set { std::log2 (cutoff1->natural()), std::log2 (cutoff2->natural()), res1->get(), res2->get(), osc[0].shape->get(), osc[1].shape->get(),
                                            osc[0].level->get(), osc[1].level->get(), saturation->get(), osc[0].width->get(), osc[1].width->get(),
                                            osc[0].formant->natural(), osc[1].formant->natural() };
    if (std::exchange (fresh, false)) now = set;

    const auto stepOf = [this] (float ms) { return 1.0f - std::exp (-1.0f / (juce::jmax (0.05f, ms) * 0.001f * rate)); };
    findRoutes();
    for (auto& v : voices) setTimes (v);

    // What moves the things that the voices share
    const auto* newest = &voices[0];
    for (const auto& v : voices) if (v.sounding && (! newest->sounding || v.age > newest->age)) newest = &v;

    struct Osc { int model, count; const Wavetable* table; float semis; };
    std::array<Osc, 2> oscs {};
    static constexpr int counts[] { 3, 5, 7, 9 };
    for (size_t o = 0; o < 2; ++o)
        oscs[o] = { osc[o].model->choiceIndex(), counts[juce::jlimit (0, 3, osc[o].saws->choiceIndex())],
                    tables.empty() ? nullptr : &tables[(size_t) juce::jlimit (0, (int) tables.size() - 1, osc[o].table->choiceIndex())],
                    osc[o].semi->natural() + osc[o].fine->natural() * 0.01f };

    const auto pi = juce::MathConstants<float>::pi, twoPi = 2.0f * pi;
    const auto knob = stepOf (12.0f), lfoEase = stepOf (1.5f);
    const auto slide = glide->natural() <= 2.0f ? 1.0f : stepOf (glide->natural() / 3.0f);
    const auto n = stack();
    const auto loud = 0.4f * juce::Decibels::decibelsToGain (volume->natural()) / std::sqrt ((float) n);
    const auto blockDc = 1.0f - std::exp (-2.0f * pi * 8.0f / rate);
    const auto type1Now = type1->choiceIndex(), type2Now = type2->choiceIndex(), routingNow = routing->choiceIndex();
    const auto envAmount = filterEnvAmount->natural() * 0.01f, env2Now = env2->get(), track = keyTrack->get(), touchFilter = filterTouch->get();
    const auto touchLoud = loudTouch->get(), subNow = subLevel->get(), noiseNow = noiseLevel->get(), ringNow = ringLevel->get();
    const auto subSquare = subWave->choiceIndex() == 0;
    const auto detuned = juce::jlimit (0.0f, 1.0f, unisonDetune->get() + moved (*newest, toDetune));
    const auto spread = detuned * detuned * 0.6f, widthNow = unisonWidth->get();
    const auto semis = bendRange->natural();
    const auto fmNow = fm->get(), thirdNow = thirdLevel->get();
    const auto syncing = sync->isOn();
    const auto third = thirdWave->choiceIndex(), shaperNow = shaper->choiceIndex();
    const auto thirdSemis = thirdSemi->natural() + thirdFine->natural() * 0.01f;

    // The LFOs, pulled gently into place on the song's beat when they follow it
    const auto sr = (double) rate;
    const auto tempo = juce::jmax (1.0, clock.tempo.load (std::memory_order_relaxed));
    const auto beat = clock.beat.load (std::memory_order_relaxed);
    static constexpr double lfoBeats[] { 0.0, 4.0, 2.0, 1.0, 2.0 / 3.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0 };
    std::array<double, numLfos> lfoStep {}, beats {};
    std::array<int, numLfos> shapes {};
    for (size_t l = 0; l < numLfos; ++l)
    {
        beats[l] = lfoBeats[juce::jlimit (0, 8, lfoFollow[l]->choiceIndex())];
        lfoStep[l] = beats[l] > 0.0 ? tempo / 60.0 / beats[l] / sr : (double) lfoRate[l]->natural() / sr;
        if (const auto target = toLfo1Speed + (int) l; beats[l] <= 0.0 && isMoved (target)) // one that follows the song stays with it
            lfoStep[l] = juce::jmin (100.0 / sr, lfoStep[l] * std::exp2 (8.0 * (double) juce::jlimit (-1.0f, 1.0f, moved (*newest, target))));
        shapes[l] = lfoShape[l]->choiceIndex();
    }
    const auto beatStep = tempo / 60.0 / sr;

    // One oscillator's wave, by its kind. Speed bends its pitch for FM; a restart (how many samples ago) is sync.
    const auto stepAt = [this] (float pitch) { return juce::jlimit (1.0e-7f, 0.24f, 440.0f * std::exp2 ((pitch - 69.0f) / 12.0f) / rate); };
    const auto wave = [&] (Voice& v, size_t o, float pitch, float shape, float width, float formant, float speed, float restart)
    {
        const auto& setup = oscs[o];
        const auto step = stepAt (pitch);
        auto& phase = v.phase[o];
        if (restart >= 0.0f) phase = juce::jmin (0.999f, restart * step);
        else
        {
            phase += step * speed;
            phase -= std::floor (phase);
        }
        switch (setup.model)
        {
            case hyperSaw:
            {
                // Each saw a little out of tune, the outer ones as loud as the width says
                const auto centre = 1.0f - 0.55f * width, side = 0.15f + 0.85f * width;
                const auto norm = 1.0f / std::sqrt (centre * centre + (float) (setup.count - 1) * side * side);
                float sum = 0.0f;
                for (int s = 0; s < setup.count; ++s)
                {
                    const auto st = juce::jmin (0.24f, step * (1.0f + 0.05776f * SupersawModule::detuneOf (shape, s, setup.count)));
                    auto& p = v.saws[o][(size_t) s];
                    p += st * speed;
                    p -= std::floor (p);
                    sum += saw (p, st) * (s == setup.count / 2 ? centre : side);
                }
                return sum * norm * 1.3f;
            }
            case wavetable:
                return setup.table == nullptr ? 0.0f : setup.table->read (Wavetable::levelFor (step), shape, phase);
            case grain:
            {
                // A grain of the wave each turn, played faster or slower: a resonance that stays where it is set
                if (setup.table == nullptr) return 0.0f;
                const auto ratio = std::exp2 (formant / 12.0f);
                auto inner = phase * ratio;
                inner -= std::floor (inner);
                const auto window = std::sin (pi * phase);
                return 1.6f * window * window * setup.table->read (Wavetable::levelFor (step * ratio), shape, inner);
            }
            case wavePulse:
            {
                // The waves less themselves half a width later: a pulse that keeps their colour
                if (setup.table == nullptr) return 0.0f;
                auto other = phase + juce::jlimit (0.05f, 0.95f, width);
                if (other >= 1.0f) other -= 1.0f;
                const auto level = Wavetable::levelFor (step);
                return 0.8f * (setup.table->read (level, shape, phase) - setup.table->read (level, shape, other));
            }
            case grains:
            {
                // Two grains half a turn apart, each growing as the other fades; the second a fifth higher and
                // further on in the waves, so that the two differ and the note stays where it is played
                if (setup.table == nullptr) return 0.0f;
                auto sum = 0.0f;
                for (int g = 0; g < 2; ++g)
                {
                    const auto ratio = std::exp2 (formant / 12.0f) * (g == 0 ? 1.0f : 1.5f);
                    auto at = phase + 0.5f * (float) g;
                    if (at >= 1.0f) at -= 1.0f;
                    auto inner = at * ratio;
                    inner -= std::floor (inner);
                    const auto window = std::sin (pi * at);
                    sum += (g == 0 ? 1.0f : 0.6f) * window * window * setup.table->read (Wavetable::levelFor (step * ratio), juce::jmin (1.0f, shape + 0.2f * (float) g), inner);
                }
                return 1.3f * sum;
            }
            case vowels:
            {
                // Each turn rings two resonances, as a mouth does; the shape goes from one vowel to the next
                static constexpr float low[] { 730.0f, 530.0f, 270.0f, 570.0f, 300.0f }, high[] { 1090.0f, 1840.0f, 2290.0f, 840.0f, 870.0f };
                const auto at = juce::jlimit (0.0f, 3.999f, shape * 4.0f);
                const auto i = (size_t) at;
                const auto t = at - (float) i;
                const auto moved = std::exp2 ((formant - 12.0f) / 12.0f);
                const auto hz = juce::jmax (1.0f, step * rate);
                const auto ring = [&] (float f) { return std::sin (twoPi * phase * juce::jmin (f * moved, 0.4f * rate) / hz); };
                const auto fade = std::exp (-phase / (0.004f * hz)) * (1.0f - phase);
                return 1.4f * fade * (ring (low[i] + t * (low[i + 1] - low[i])) + 0.5f * ring (high[i] + t * (high[i + 1] - high[i])));
            }
            default:
                return (1.0f - shape) * saw (phase, step) + shape * pulse (phase, juce::jlimit (0.05f, 0.95f, width), step);
        }
    };

    auto event = midi.begin();
    for (int i = 0; i < total; ++i)
    {
        for (; event != midi.end() && (*event).samplePosition <= i; ++event) handle ((*event).getMessage());

        auto any = false;
        for (auto& v : voices)
        {
            if (v.sounding && ! v.gate && v.loudEnv.level < 1.0e-5f) rest (v);
            any = any || v.sounding;
        }
        quiet = any ? 0 : quiet + 1;
        if (quiet > taps && std::abs (dc[0]) + std::abs (dc[1]) < 1.0e-6f)
        {
            dc.fill (0.0f);
            out[0][i] = out[1][i] = 0.0f;
            continue;
        }
        for (size_t k = 0; k < now.size(); ++k) now[k] += (set[k] - now[k]) * knob;

        float sums[2][2] {};
        for (int twice = 0; twice < 2; ++twice)
        {
            for (size_t l = 0; l < numLfos; ++l)
            {
                const auto before = lfoTurn[l];
                lfoTurn[l] += lfoStep[l];
                if (beats[l] > 0.0 && beat >= 0.0)
                {
                    auto off = std::fmod ((beat + (2 * i + twice) * beatStep) / beats[l], 1.0) - lfoTurn[l];
                    off -= std::round (off);
                    lfoTurn[l] += off * 0.001;
                }
                if (lfoTurn[l] >= 1.0 || lfoTurn[l] < before - 0.5) { lfoFrom[l] = lfoHeld[l]; lfoHeld[l] = random(); }
                lfoTurn[l] -= std::floor (lfoTurn[l]);
                const auto t = (float) lfoTurn[l];
                const float values[] { std::sin (twoPi * t), 1.0f - 4.0f * std::abs (t - 0.5f), 1.0f - 2.0f * t, t < 0.5f ? 1.0f : -1.0f, lfoHeld[l],
                                       lfoFrom[l] + (lfoHeld[l] - lfoFrom[l]) * t * t * (3.0f - 2.0f * t) };
                lfoValue[l] += (values[juce::jlimit (0, 5, shapes[l])] - lfoValue[l]) * lfoEase;
            }

            for (int k = 0; k < numVoices; ++k)
            {
                auto& v = voices[(size_t) k];
                if (! v.sounding) continue;
                v.note += (v.goal - v.note) * slide;
                const auto fEnv = v.filterEnv.next (v.gate);
                const auto aEnv = v.loudEnv.next (v.gate);

                // Where each route takes its target
                const auto env3 = usesEnv3 ? v.env3.next (v.gate) : 0.0f, env4 = usesEnv4 ? v.env4.next (v.gate) : 0.0f;
                std::array<float, firstSlow> mod {};
                if (numQuick > 0)
                {
                    const float sources[numSources] { 0.0f, lfoValue[0], lfoValue[1], lfoValue[2], fEnv, aEnv, wheel, v.velocity,
                                                      juce::jmax (channelPressure, v.pressure), (v.note - 60.0f) / 24.0f, env3, env4, v.chance, bend,
                                                      0.5f + 0.5f * lfoValue[0], 0.5f + 0.5f * lfoValue[1], 0.5f + 0.5f * lfoValue[2] };
                    for (int r = 0; r < numQuick; ++r)
                    {
                        const auto& route = quickRoutes[(size_t) r];
                        mod[(size_t) route.to] += route.amount * sources[route.from] * (route.via == none ? 1.0f : sources[route.via]);
                    }
                }

                const auto pitch = v.note + bend * semis + v.detune * spread + 24.0f * mod[toPitch];
                const auto pitch1 = pitch + oscs[0].semis + 24.0f * mod[toPitch1];
                const auto before = v.phase[0];
                const auto o1 = wave (v, 0, pitch1, juce::jlimit (0.0f, 1.0f, now[shape1At] + mod[toShape1]), juce::jlimit (0.0f, 1.0f, now[width1At] + mod[toWidth1]),
                                      now[formant1At] + 24.0f * mod[toFormant], 1.0f, -1.0f);
                const auto fmAmount = juce::jlimit (0.0f, 1.0f, fmNow + mod[toFm]);
                const auto restart = syncing && v.phase[0] < before ? v.phase[0] / stepAt (pitch1) : -1.0f;
                const auto o2 = wave (v, 1, pitch + oscs[1].semis + 24.0f * mod[toPitch2], juce::jlimit (0.0f, 1.0f, now[shape2At] + mod[toShape2]),
                                      juce::jlimit (0.0f, 1.0f, now[width2At] + mod[toWidth2]), now[formant2At] + 24.0f * mod[toFormant],
                                      fmAmount > 0.0f ? 1.0f + 4.0f * fmAmount * fmAmount * o1 : 1.0f, restart);

                // The third oscillator, a plain wave
                auto o3 = 0.0f;
                if (third != thirdOff)
                {
                    const auto st = stepAt (pitch + thirdSemis + 24.0f * mod[toPitch3]);
                    auto& p = v.thirdPhase;
                    p += st;
                    if (p >= 1.0f) p -= 1.0f;
                    o3 = (third == thirdSaw ? saw (p, st) : third == thirdPulse ? pulse (p, 0.5f, st) : third == thirdSine ? std::sin (twoPi * p) : 1.0f - 4.0f * std::abs (p - 0.5f))
                       * juce::jlimit (0.0f, 1.0f, thirdNow + mod[toLevel3]);
                }

                // The sub oscillator, an octave below the first
                const auto subStep = juce::jlimit (1.0e-7f, 0.24f, 220.0f * std::exp2 ((pitch + oscs[0].semis - 69.0f) / 12.0f) / rate);
                v.subPhase += subStep;
                if (v.subPhase >= 1.0f) v.subPhase -= 1.0f;
                const auto sub = subSquare ? pulse (v.subPhase, 0.5f, subStep) : 1.0f - 4.0f * std::abs (v.subPhase - 0.5f);

                const auto all = juce::jlimit (0.0f, 2.0f, 1.0f + mod[toOscillators]);
                const auto a = all * (o1 * juce::jlimit (0.0f, 1.0f, now[level1At] + mod[toLevel1]) + o3), b = all * o2 * juce::jlimit (0.0f, 1.0f, now[level2At] + mod[toLevel2]);
                const auto extras = all * sub * juce::jlimit (0.0f, 1.0f, subNow + mod[toSub]) + random() * juce::jlimit (0.0f, 1.0f, noiseNow + mod[toNoise]) * 0.7f
                                  + o1 * o2 * juce::jlimit (0.0f, 1.0f, ringNow + mod[toRing]);

                // Two filters, swept by the envelope, the keys and the routes
                const auto sweep = fEnv * 7.0f * (1.0f - touchFilter * (1.0f - v.velocity));
                const auto swept = juce::jlimit (-1.0f, 1.0f, envAmount + mod[toFilterEnv]) * sweep, swept2 = juce::jlimit (-1.0f, 1.0f, envAmount * env2Now + mod[toFilterEnv2]) * sweep;
                const auto shared = track * (pitch - 60.0f) / 12.0f + 6.0f * mod[toCutoffs];
                const auto hz1 = std::exp2 (now[cutoff1At] + swept + shared + 6.0f * mod[toCutoff1]);
                const auto hz2 = std::exp2 (now[cutoff2At] + swept2 + shared + 6.0f * mod[toCutoff2]);
                const auto r1 = juce::jlimit (0.0f, 1.0f, now[res1At] + mod[toResonance]), r2 = juce::jlimit (0.0f, 1.0f, now[res2At] + mod[toResonance]);
                const auto sat = juce::jlimit (0.0f, 1.0f, now[saturationAt] + mod[toSaturation]);
                const auto first = [&] (float x) { return type1Now == 0 ? ladder (v.filter1, x, hz1, r1, rate)
                                                        : type1Now >= 5 ? ladder (v.filter1, x, hz1, r1, rate, type1Now - 4)
                                                                        : twoPole (v.filter1.data(), type1Now - 1, x, hz1, r1, rate); };
                const auto second = [&] (float x) { return twoPole (v.filter2.data(), type2Now, x, hz2, r2, rate); };
                const auto saturate = [&] (float x)
                {
                    if (sat <= 0.0f) return x;
                    switch (shaperNow)
                    {
                        case hardShaper: return juce::jlimit (-1.0f, 1.0f, x * (1.0f + 6.0f * sat)) / (1.0f + 0.5f * sat);
                        case foldShaper: return std::sin (1.5707964f * x * (1.0f + 6.0f * sat)) / (1.0f + 0.5f * sat);
                        case rectifier:  return (1.0f - sat) * x + sat * 1.4f * std::abs (x);
                        case fewerBits:  { const auto steps = std::exp2 (8.0f - 6.5f * sat); return std::round (x * steps) / steps; }
                        case lowerRate:
                            if ((v.sinceHeld += 1.0f) >= 1.0f + 60.0f * sat * sat) { v.sinceHeld = 0.0f; v.heldSample = x; }
                            return v.heldSample;
                        default: return std::tanh (x * (1.0f + 6.0f * sat)) / (1.0f + 1.5f * sat);
                    }
                };
                float y;
                if (routingNow == serial)        y = second (saturate (first (a + b + extras)));
                else if (routingNow == parallel) y = saturate (0.7f * (first (a + b + extras) + second (a + b + extras)));
                else                             y = saturate (first (a + extras) + second (b));

                const auto heard = y * aEnv * (1.0f - touchLoud * (1.0f - v.velocity)) * juce::jmax (0.0f, 1.0f + mod[toVolume]);
                const auto place = juce::jlimit (-1.0f, 1.0f, (n > 1 ? v.place * widthNow : 0.15f * ((float) (k % 4) / 1.5f - 1.0f)) + mod[toPan]);
                const auto angle = pi * 0.25f * (1.0f + place);
                sums[0][twice] += heard * 1.41421356f * std::cos (angle);
                sums[1][twice] += heard * 1.41421356f * std::sin (angle);
            }
        }

        at = (at + 2) & 63;
        for (size_t ch = 0; ch < 2; ++ch)
        {
            const auto sum = HalfBand::next (history[ch], at, sums[ch][0], sums[ch][1]);
            dc[ch] += (sum - dc[ch]) * blockDc;
            out[ch][i] = (sum - dc[ch]) * loud;
        }
    }
    for (; event != midi.end(); ++event) handle ((*event).getMessage());

    effects (buffer);
}

void HyperSynthModule::effects (juce::AudioBuffer<float>& buffer)
{
    const auto* newest = &voices[0];
    for (const auto& v : voices) if (v.sounding && (! newest->sounding || v.age > newest->age)) newest = &v;
    std::array<float, 4> to {};
    auto any = false;
    for (size_t k = 0; k < to.size(); ++k)
        if (isMoved (toDrive + (int) k)) { any = true; to[k] = moved (*newest, toDrive + (int) k); }
    if (! any) { fxMoved = {}; return applyEffects (buffer, {}); }

    // In small steps, so that what moves them isn't heard as a rattle
    const auto total = buffer.getNumSamples();
    const auto ease = 1.0f - std::exp (-32.0f / (0.01f * (float) baseRate));
    float* io[] { buffer.getWritePointer (0), buffer.getWritePointer (1) };
    for (int from = 0; from < total; from += 32)
    {
        for (size_t k = 0; k < to.size(); ++k) fxMoved[k] += (to[k] - fxMoved[k]) * ease;
        juce::AudioBuffer<float> some (io, 2, from, juce::jmin (32, total - from));
        applyEffects (some, fxMoved);
    }
}

void HyperSynthModule::applyEffects (juce::AudioBuffer<float>& buffer, const std::array<float, 4>& added)
{
    const auto total = buffer.getNumSamples();
    float* io[] { buffer.getWritePointer (0), buffer.getWritePointer (1) };
    const auto chorusKind = chorusMode->choiceIndex();
    const auto with = [&added] (const Param* p, size_t k) { return juce::jlimit (0.0f, 1.0f, p->get() + added[k]); };
    const auto driven = with (drive, 0), echoes = with (delayMix, 2), reverbed = with (reverbMix, 3);
    // One that a route can bring in goes on while it can't be heard
    const auto hasEcho = delayMix->get() > 0.0f || isMoved (toEcho), hasReverb = reverbMix->get() > 0.0f || isMoved (toReverb);
    const std::array<float, 4> eqWanted { eqLow->natural(), eqMid->natural(), eqMidHz->natural(), eqHigh->natural() };
    const auto shaped = eqWanted[0] != 0.0f || eqWanted[1] != 0.0f || eqWanted[3] != 0.0f;
    const auto clear = [this]
    {
        if (fxClear) return;
        for (auto& l : chorusLines) l.clear();
        if (auto* e = liveEcho.load (std::memory_order_acquire)) for (auto& l : e->lines) l.clear();
        reverb.reset();
        for (auto& side : eq) for (auto& f : side) f.reset();
        flangerLast.fill (0.0f);
        driveLow.fill (0.0f);
        driveHeld.fill (0.0f);
        fxClear = true;
    };
    if (chorusKind == chorusOff && ! hasEcho && ! hasReverb && driven <= 0.0f && ! shaped) { clear(); return; }

    // Asleep when nothing has come in or gone out for a while
    const auto coming = buffer.getMagnitude (0, total);
    if (coming > 1.0e-6f) fxQuiet = 0; // wakes
    if (fxQuiet > (int) baseRate) { clear(); return; }
    fxClear = false;

    if (driven > 0.0f)
    {
        const auto gain = 1.0f + 24.0f * driven * driven, makeUp = 1.0f / std::sqrt (gain);
        const auto kind = driveType->choiceIndex();
        if (kind >= rectifyDrive)
        {
            // Those that do something else than bend the wave: nothing of it at 0
            const auto steps = std::exp2 (10.0f - 6.0f * driven), every = 1.0f + 50.0f * driven * driven;
            const auto hz = kind == lowDrive ? 18000.0f * std::exp2 (-7.5f * driven) : kind == highDrive ? 20.0f * std::exp2 (7.5f * driven) : 10.0f;
            const auto follow = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * juce::jmin (hz, 0.45f * (float) baseRate) / (float) baseRate);
            for (int i = 0; i < total; ++i)
            {
                const auto takes = (driveSince += 1.0f) >= every;
                if (takes) driveSince = driveSince - every < every ? driveSince - every : 0.0f;
                for (size_t ch = 0; ch < 2; ++ch)
                {
                    auto& x = io[ch][i];
                    auto& low = driveLow[ch];
                    switch (kind)
                    {
                        case rectifyDrive: { const auto folded = (1.0f - driven) * x + 1.5f * driven * std::abs (x); low += (folded - low) * follow; x = folded - low; break; } // without its offset
                        case bitsDrive:    x = std::round (x * steps) / steps; break;
                        case rateDrive:    if (takes) driveHeld[ch] = x; x = driveHeld[ch]; break;
                        case lowDrive:     low += (x - low) * follow; x = low; break;
                        default:           low += (x - low) * follow; x -= low; break;
                    }
                    if (const auto size = std::abs (x); size > 0.7f) x = std::copysign (0.7f + 0.5f * std::tanh ((size - 0.7f) * 2.0f), x); // as the other kinds, they hold back what is too loud
                }
            }
        }
        else
        for (auto* ch : io)
            for (int i = 0; i < total; ++i)
            {
                const auto x = ch[i] * gain;
                ch[i] = makeUp * (kind == 0 ? std::tanh (x) : kind == 1 ? 0.6f * juce::jlimit (-1.0f, 1.0f, x) : std::sin (x));
            }
    }
    if (shaped)
    {
        if (eqWanted != eqSet || eqRate != baseRate)
        {
            const auto gainOf = [] (float db) { return juce::Decibels::decibelsToGain (db); };
            const juce::IIRCoefficients bands[] { juce::IIRCoefficients::makeLowShelf (baseRate, 250.0, 0.7, gainOf (eqWanted[0])),
                                                  juce::IIRCoefficients::makePeakFilter (baseRate, juce::jmin ((double) eqWanted[2], 0.45 * baseRate), 0.9, gainOf (eqWanted[1])),
                                                  juce::IIRCoefficients::makeHighShelf (baseRate, juce::jmin (4000.0, 0.45 * baseRate), 0.7, gainOf (eqWanted[3])) };
            for (auto& side : eq) for (size_t k = 0; k < 3; ++k) side[k].setCoefficients (bands[k]);
            eqSet = eqWanted;
            eqRate = baseRate;
        }
        for (size_t ch = 0; ch < 2; ++ch) for (auto& f : eq[ch]) f.processSamples (io[ch], total);
    }

    const auto twoPi = juce::MathConstants<float>::twoPi;
    if (chorusKind > 0)
    {
        const auto depth = chorusDepth->get();
        const tools::MixGains gains (with (chorusMix, 1));
        const auto step = (double) chorusRate->natural() / baseRate;
        for (int i = 0; i < total; ++i)
        {
            chorusTurn += step;
            chorusTurn -= std::floor (chorusTurn);
            for (size_t ch = 0; ch < 2; ++ch)
            {
                const auto swing = std::sin (twoPi * ((float) chorusTurn + 0.25f * (float) ch));
                const auto x = io[ch][i];
                float wet;
                if (chorusKind == flangerOn)
                {
                    // A shorter copy, fed back: the comb of a flanger
                    const auto lateness = (float) baseRate * 0.001f * (0.4f + 1.8f * depth * (1.0f + swing));
                    chorusLines[ch].write (x + 0.55f * flangerLast[ch]);
                    wet = chorusLines[ch].at (lateness);
                    flangerLast[ch] = wet;
                }
                else if (chorusKind == chorusOn)
                {
                    // A copy a few milliseconds late, the lateness swinging
                    const auto lateness = (float) baseRate * 0.001f * (7.0f + 5.0f * depth * (1.0f + swing));
                    chorusLines[ch].write (x);
                    wet = chorusLines[ch].at (lateness);
                }
                else
                {
                    // Four stages that shift the phase, swept up and down, fed back a little
                    const auto hz = 200.0f * std::exp2 (depth * 4.0f * (1.0f + swing) * 0.5f + 0.5f);
                    const auto t = std::tan (juce::MathConstants<float>::pi * juce::jmin (hz, (float) baseRate * 0.45f) / (float) baseRate);
                    const auto c = (t - 1.0f) / (t + 1.0f);
                    auto y = x + 0.5f * phaserLast[ch];
                    for (auto& z : allpass[ch])
                    {
                        const auto o = c * y + z;
                        z = y - c * o;
                        y = o;
                    }
                    phaserLast[ch] = y;
                    wet = y;
                }
                io[ch][i] = x * gains.dry + wet * gains.wet;
            }
        }
    }
    if (auto* e = liveEcho.load (std::memory_order_acquire); hasEcho && e != nullptr)
    {
        auto& delayLines = e->lines;
        const auto tempo = juce::jmax (20.0, clock.tempo.load (std::memory_order_relaxed));
        delaySamples.setTargetValue ((float) juce::jmin (baseRate * 2.9, delayBeats (delayTime->choiceIndex()) * 60.0 / tempo * baseRate));
        const auto feedback = 0.9f * delayFeedback->get();
        const auto across = pingPong->isOn();
        for (int i = 0; i < total; ++i)
        {
            const auto d = delaySamples.getNextValue();
            const float back[] { delayTone[0].low (delayLines[0].at (d)), delayTone[1].low (delayLines[1].at (d)) };
            if (across)
            {
                delayLines[0].write (0.5f * (io[0][i] + io[1][i]) + feedback * back[1]);
                delayLines[1].write (feedback * back[0]);
            }
            else for (size_t ch = 0; ch < 2; ++ch) delayLines[ch].write (io[ch][i] + feedback * back[ch]);
            for (size_t ch = 0; ch < 2; ++ch) io[ch][i] += echoes * back[ch];
        }
    }
    if (hasReverb)
    {
        juce::Reverb::Parameters p;
        p.roomSize = 0.3f + 0.65f * reverbSize->get();
        p.damping = 0.5f;
        p.wetLevel = 0.6f * reverbed;
        p.dryLevel = 1.0f - 0.5f * reverbed;
        p.width = 1.0f;
        reverb.setParameters (p);
        reverb.processStereo (io[0], io[1], total);
    }

    const auto going = buffer.getMagnitude (0, total);
    if (coming <= 1.0e-6f && going < 1.0e-4f) fxQuiet += total; // under -80 dB, and nothing more to come
    else fxQuiet = 0;
}

//==============================================================================
const std::vector<HyperSynthSound>& hyperSynthSounds()
{
    enum { classic, hyper, table, grains, pulseWaves, cloud, vowel };
    enum { three, five, seven, nine };
    enum { low24, low12, high1, band1, notch1, ladder6, ladder12, ladder18 };
    enum { low, high, band, notch };
    enum { inARow, sideBySide, each };
    enum { chords, oneNote, legato };
    enum { one, two, threeVoices, four, fiveVoices, sixVoices, sevenVoices, eightVoices };
    enum { none, lfo1, lfo2, lfo3, filterEnvelope, loudEnvelope, modWheel, touch, pressure, key, env3, env4, chance, bendWheel };
    enum { pitch, pitch1, pitch2, shape1, shape2, level2, cutoffs, cutoff1, cutoff2, resonance, saturation, formant, pan, volume,
           level1, level3, noiseLevel, fmAmount, width1, width2, pitch3 };
    enum { thirdOff, thirdSaw, thirdPulse, thirdSine, thirdTriangle };
    enum { soft, hard, fold, rectify, bits, lowRate };
    enum { sine, triangle, sawShape, square, randomShape, smooth };
    enum { off, whole, half, quarter, quarterT, eighth, eighthT, sixteenth, sixteenthT };
    enum { sixteenthD, eighthTD, eighthD, eighthDotted, quarterTD, quarterD, quarterDotted, halfD };
    enum { basicShapes, talker, yoi, fmGrowl, fmTalk, throat, machine, syncSweep, choir, glass, combOrgan, swarm };
    enum { offFx, chorusFx, phaserFx, flangerFx };
    static const std::vector<HyperSynthSound> sounds {
        // Leads
        { "Hyper Lead", "Hyper Synth leads", { { "osc1Shape", 0.5f }, { "osc1Width", 0.7f }, { "osc2Model", classic }, { "osc2Semi", 12 }, { "osc2Level", 0.35f }, { "cutoff1", 5000 },
            { "res1", 0.2f }, { "filterEnv", 25 }, { "mode", legato }, { "glide", 40 }, { "route2Amount", 2 }, { "route2From", lfo1 }, { "delayMix", 0.25f }, { "delayTime", eighthDotted },
            { "reverbMix", 0.25f }, { "volume", -3 } } },
        { "Talking Lead", "Hyper Synth leads", { { "osc1Model", grains }, { "osc1Table", talker }, { "osc1Formant", 14 }, { "osc2Model", hyper }, { "osc2Shape", 0.3f }, { "osc2Level", 0.4f },
            { "cutoff1", 6000 }, { "filterEnv", 10 }, { "route3From", lfo2 }, { "route3To", formant }, { "route3Amount", 30 }, { "lfo2Rate", 0.7f }, { "mode", legato },
            { "glide", 50 }, { "delayMix", 0.2f }, { "volume", 3 } } },
        { "Wavetable Lead", "Hyper Synth leads", { { "osc1Model", table }, { "osc1Table", syncSweep }, { "osc1Shape", 0.2f }, { "osc2Model", classic }, { "osc2Fine", 8 }, { "osc2Level", 0.5f },
            { "cutoff1", 7000 }, { "filterEnv", 15 }, { "route3From", filterEnvelope }, { "route3To", shape1 }, { "route3Amount", 60 }, { "filterDecay", 900 }, { "filterSustain", 0.2f },
            { "mode", legato }, { "glide", 30 }, { "volume", 1 } } },
        { "Saturated Lead", "Hyper Synth leads", { { "osc1Model", classic }, { "osc2Model", classic }, { "osc2Shape", 1 }, { "osc2Width", 0.3f }, { "osc2Semi", 7 }, { "osc2Level", 0.5f },
            { "cutoff1", 2500 }, { "res1", 0.35f }, { "saturation", 0.6f }, { "filterEnv", 30 }, { "mode", legato }, { "unison", two }, { "unisonDetune", 0.3f },
            { "route1Amount", 40 }, { "volume", -4 } } },

        // Pads
        { "Trance Pad", "Hyper Synth pads", { { "osc1Shape", 0.5f }, { "osc1Width", 0.75f }, { "cutoff1", 2200 }, { "filterEnv", 15 }, { "filterAttack", 800 }, { "loudAttack", 500 },
            { "loudRelease", 1800 }, { "chorusMode", chorusFx }, { "chorusMix", 0.4f }, { "reverbMix", 0.4f }, { "reverbSize", 0.8f }, { "volume", 1 } } },
        { "Grain Choir", "Hyper Synth pads", { { "osc1Model", grains }, { "osc1Table", choir }, { "osc1Formant", 10 }, { "osc1Shape", 0.4f }, { "osc2Model", grains }, { "osc2Table", choir },
            { "osc2Formant", 17 }, { "osc2Fine", 9 }, { "osc2Level", 0.6f }, { "cutoff1", 5000 }, { "filterEnv", 0 }, { "loudAttack", 700 }, { "loudRelease", 2500 },
            { "route3From", lfo2 }, { "route3To", shape1 }, { "route3Amount", 25 }, { "lfo2Rate", 0.15f }, { "unison", two }, { "chorusMode", chorusFx }, { "chorusMix", 0.3f },
            { "reverbMix", 0.45f }, { "volume", 4 } } },
        { "Glass Waves", "Hyper Synth pads", { { "osc1Model", table }, { "osc1Table", glass }, { "osc1Shape", 0.3f }, { "osc2Model", table }, { "osc2Table", glass }, { "osc2Shape", 0.7f },
            { "osc2Semi", 12 }, { "osc2Level", 0.5f }, { "cutoff1", 6000 }, { "filterEnv", 0 }, { "loudAttack", 400 }, { "loudRelease", 2000 }, { "route3From", lfo3 },
            { "route3To", shape1 }, { "route3Amount", 30 }, { "lfo3Shape", smooth }, { "lfo3Rate", 0.4f }, { "delayMix", 0.3f }, { "reverbMix", 0.4f }, { "volume", 3 } } },
        { "Phased Strings", "Hyper Synth pads", { { "osc1Shape", 0.35f }, { "osc1Saws", seven }, { "cutoff1", 3500 }, { "filterEnv", 5 }, { "loudAttack", 300 }, { "loudRelease", 1200 },
            { "chorusMode", phaserFx }, { "chorusRate", 0.2f }, { "chorusDepth", 0.7f }, { "chorusMix", 0.5f }, { "reverbMix", 0.3f }, { "volume", 1 } } },
        { "Dark Swarm", "Hyper Synth pads", { { "osc1Model", table }, { "osc1Table", swarm }, { "osc1Shape", 0.5f }, { "subLevel", 0.4f }, { "cutoff1", 700 }, { "res1", 0.3f },
            { "filterEnv", 25 }, { "filterAttack", 2500 }, { "loudAttack", 900 }, { "loudRelease", 3000 }, { "unison", threeVoices }, { "unisonDetune", 0.2f }, { "reverbMix", 0.35f },
            { "volume", 3 } } },

        // Stabs and chords
        { "Hoover Stab", "Hyper Synth stabs", { { "osc1Shape", 0.8f }, { "osc1Width", 0.85f }, { "osc2Model", classic }, { "osc2Shape", 1 }, { "osc2Width", 0.2f }, { "osc2Semi", -12 },
            { "osc2Level", 0.5f }, { "cutoff1", 3000 }, { "filterEnv", 20 }, { "route3From", filterEnvelope }, { "route3To", pitch }, { "route3Amount", -4 }, { "filterAttack", 150 },
            { "loudRelease", 250 }, { "mode", legato }, { "glide", 80 }, { "volume", -2 } } },
        { "Pluck Chords", "Hyper Synth stabs", { { "osc1Shape", 0.4f }, { "cutoff1", 600 }, { "res1", 0.3f }, { "filterEnv", 55 }, { "filterDecay", 280 }, { "filterSustain", 0 },
            { "loudDecay", 900 }, { "loudSustain", 0.2f }, { "loudRelease", 300 }, { "delayMix", 0.3f }, { "delayTime", eighthDotted }, { "reverbMix", 0.25f }, { "volume", 2 } } },
        { "Supersaw Stab", "Hyper Synth stabs", { { "osc1Shape", 0.6f }, { "osc1Width", 0.8f }, { "osc2Model", hyper }, { "osc2Semi", 12 }, { "osc2Shape", 0.5f }, { "osc2Level", 0.4f },
            { "cutoff1", 2000 }, { "res1", 0.2f }, { "filterEnv", 40 }, { "filterDecay", 400 }, { "filterSustain", 0.2f }, { "loudDecay", 600 }, { "loudSustain", 0.3f },
            { "loudRelease", 200 }, { "reverbMix", 0.3f }, { "volume", 1 } } },
        { "Split Filter Keys", "Hyper Synth stabs", { { "routing", each }, { "osc1Model", classic }, { "osc2Model", classic }, { "osc2Shape", 1 }, { "osc2Level", 0.7f }, { "type2", band },
            { "cutoff1", 900 }, { "cutoff2", 1800 }, { "res2", 0.5f }, { "filterEnv", 40 }, { "env2", 1 }, { "filterDecay", 350 }, { "filterSustain", 0.1f }, { "loudDecay", 1200 },
            { "loudSustain", 0.3f }, { "volume", 3 } } },

        // Basses
        { "Hyper Bass", "Hyper Synth basses", { { "osc1Semi", -12 }, { "osc1Shape", 0.25f }, { "osc1Saws", five }, { "subLevel", 0.6f }, { "cutoff1", 400 }, { "res1", 0.25f },
            { "filterEnv", 45 }, { "filterDecay", 250 }, { "filterSustain", 0.2f }, { "loudRelease", 80 }, { "mode", oneNote }, { "volume", 0 } } },
        { "Growl Bass", "Hyper Synth basses", { { "osc1Model", table }, { "osc1Table", fmGrowl }, { "osc1Semi", -12 }, { "subLevel", 0.5f }, { "cutoff1", 1200 }, { "res1", 0.3f },
            { "filterEnv", 10 }, { "route3From", lfo1 }, { "route3To", shape1 }, { "route3Amount", 45 }, { "lfo1Follow", eighth }, { "lfo1Shape", triangle }, { "route2Amount", 0 },
            { "saturation", 0.4f }, { "loudRelease", 80 }, { "mode", legato }, { "volume", 0 } } },
        { "Reese Bass", "Hyper Synth basses", { { "osc1Model", classic }, { "osc1Semi", -12 }, { "osc2Model", classic }, { "osc2Semi", -12 }, { "osc2Fine", 18 }, { "osc2Level", 0.8f },
            { "cutoff1", 700 }, { "res1", 0.15f }, { "filterEnv", 10 }, { "saturation", 0.35f }, { "loudRelease", 100 }, { "mode", oneNote }, { "volume", -3 } } },
        { "Sub Drop", "Hyper Synth basses", { { "osc1Model", classic }, { "osc1Semi", -12 }, { "osc1Level", 0.3f }, { "subLevel", 1 }, { "subWave", 1 }, { "type1", low12 + 0 },
            { "cutoff1", 500 }, { "filterEnv", 0 }, { "route3From", loudEnvelope }, { "route3To", pitch }, { "route3Amount", 3 }, { "loudDecay", 1200 }, { "loudSustain", 0.6f },
            { "loudRelease", 150 }, { "mode", oneNote }, { "volume", 2 } } },

        // Effects and movement
        { "Gated Trance", "Hyper Synth movement", { { "osc1Shape", 0.5f }, { "cutoff1", 2500 }, { "filterEnv", 10 }, { "route3From", lfo3 }, { "route3To", volume }, { "route3Amount", -100 },
            { "lfo3Shape", square }, { "lfo3Follow", sixteenth }, { "loudRelease", 400 }, { "delayMix", 0.2f }, { "reverbMix", 0.3f }, { "volume", -3.6f } } },
        { "Machine Arp", "Hyper Synth movement", { { "osc1Model", table }, { "osc1Table", machine }, { "route3From", lfo3 }, { "route3To", shape1 }, { "route3Amount", 70 },
            { "lfo3Shape", randomShape }, { "lfo3Follow", sixteenth }, { "cutoff1", 3000 }, { "res1", 0.3f }, { "filterEnv", 30 }, { "filterDecay", 200 }, { "filterSustain", 0.2f },
            { "loudDecay", 300 }, { "loudSustain", 0.5f }, { "loudRelease", 120 }, { "delayMix", 0.3f }, { "delayTime", eighthTD }, { "volume", 12 } } },
        { "Notch Sweep", "Hyper Synth movement", { { "osc1Shape", 0.6f }, { "routing", sideBySide }, { "type1", notch1 }, { "type2", band }, { "cutoff1", 800 }, { "res1", 0.4f },
            { "cutoff2", 1600 }, { "res2", 0.4f }, { "filterEnv", 0 }, { "route3From", lfo2 }, { "route3To", cutoffs }, { "route3Amount", 40 }, { "lfo2Rate", 0.12f },
            { "loudAttack", 400 }, { "loudRelease", 1500 }, { "chorusMode", chorusFx }, { "volume", 1 } } },
        { "Ring Bells", "Hyper Synth movement", { { "osc1Model", classic }, { "osc1Level", 0.2f }, { "osc2Model", table }, { "osc2Table", basicShapes }, { "osc2Semi", 19 }, { "osc2Level", 0.2f },
            { "ring", 1 }, { "cutoff1", 9000 }, { "filterEnv", 0 }, { "loudDecay", 2500 }, { "loudSustain", 0 }, { "loudRelease", 1500 }, { "delayMix", 0.25f }, { "reverbMix", 0.35f },
            { "volume", 7 } } },
        { "Wobble", "Hyper Synth movement", { { "osc1Semi", -12 }, { "osc1Shape", 0.3f }, { "subLevel", 0.5f }, { "cutoff1", 250 }, { "res1", 0.45f }, { "filterEnv", 0 },
            { "route3From", lfo1 }, { "route3To", cutoff1 }, { "route3Amount", 55 }, { "lfo1Follow", eighthT }, { "lfo1Shape", triangle }, { "route2Amount", 0 }, { "saturation", 0.5f },
            { "mode", legato }, { "volume", 2 } } },

        // More of each
        { "Skyline Lead", "Hyper Synth leads", { { "osc1Shape", 0.6f }, { "osc1Width", 0.8f }, { "osc2Model", hyper }, { "osc2Semi", 12 }, { "osc2Shape", 0.4f }, { "osc2Level", 0.3f }, { "cutoff1", 7000 }, { "res1", 0.1f }, { "filterEnv", 15 }, { "mode", legato }, { "glide", 55 }, { "delayMix", 0.3f },
            { "delayTime", quarterD }, { "delayFeedback", 0.4f }, { "reverbMix", 0.3f }, { "volume", -3 } } },
        { "Ring Screamer", "Hyper Synth leads", { { "osc1Model", classic }, { "osc1Level", 0.5f }, { "osc2Model", classic }, { "osc2Semi", 7 }, { "osc2Level", 0.3f }, { "ring", 0.6f }, { "cutoff1", 3500 }, { "res1", 0.35f }, { "saturation", 0.5f }, { "filterEnv", 25 }, { "mode", legato }, { "glide", 45 },
            { "route2From", filterEnvelope }, { "route2To", pitch2 }, { "route2Amount", 12 }, { "volume", -2 } } },
        { "Machine Lead", "Hyper Synth leads", { { "osc1Model", table }, { "osc1Table", machine }, { "osc1Shape", 0.3f }, { "osc2Model", classic }, { "osc2Shape", 1 }, { "osc2Semi", -12 }, { "osc2Level", 0.4f }, { "cutoff1", 5000 }, { "filterEnv", 20 }, { "route1To", shape1 }, { "route1Amount", 60 },
            { "mode", oneNote }, { "glide", 25 }, { "delayMix", 0.2f }, { "volume", 2 } } },
        { "Duo Solo", "Hyper Synth leads", { { "osc1Model", classic }, { "osc1Shape", 1 }, { "osc1Width", 0.35f }, { "osc2Model", classic }, { "osc2Fine", 9 }, { "osc2Level", 0.6f }, { "cutoff1", 2200 }, { "res1", 0.2f }, { "filterEnv", 30 }, { "mode", legato }, { "glide", 65 }, { "chorusMode", chorusFx },
            { "chorusMix", 0.3f }, { "reverbMix", 0.2f }, { "volume", -2 } } },

        { "Northern Lights", "Hyper Synth pads", { { "osc1Model", table }, { "osc1Table", choir }, { "osc1Shape", 0.3f }, { "osc2Model", hyper }, { "osc2Shape", 0.4f }, { "osc2Level", 0.4f }, { "cutoff1", 2600 }, { "res1", 0.15f }, { "filterEnv", 15 }, { "filterAttack", 2500 }, { "loudAttack", 900 }, { "loudRelease", 3000 },
            { "route3From", lfo2 }, { "route3To", shape1 }, { "route3Amount", 40 }, { "lfo2Rate", 0.1f }, { "chorusMode", phaserFx }, { "chorusRate", 0.15f }, { "chorusMix", 0.4f }, { "reverbMix", 0.45f }, { "reverbSize", 0.9f }, { "volume", 2 } } },
        { "Comb Pad", "Hyper Synth pads", { { "osc1Model", table }, { "osc1Table", combOrgan }, { "osc1Shape", 0.4f }, { "osc2Model", table }, { "osc2Table", combOrgan }, { "osc2Shape", 0.7f }, { "osc2Fine", 10 }, { "osc2Level", 0.6f }, { "cutoff1", 2200 }, { "filterEnv", 5 }, { "loudAttack", 500 }, { "loudRelease", 1800 },
            { "route3From", lfo2 }, { "route3To", shape2 }, { "route3Amount", 35 }, { "lfo2Rate", 0.2f }, { "chorusMode", chorusFx }, { "chorusMix", 0.4f }, { "reverbMix", 0.3f }, { "volume", 2 } } },
        { "Split Horizon", "Hyper Synth pads", { { "osc1Shape", 0.4f }, { "osc2Model", grains }, { "osc2Table", glass }, { "osc2Semi", 12 }, { "osc2Formant", 12 }, { "osc2Level", 0.5f }, { "routing", each }, { "cutoff1", 900 }, { "type2", low }, { "cutoff2", 6000 }, { "filterEnv", 15 }, { "filterAttack", 1500 },
            { "loudAttack", 700 }, { "loudRelease", 2500 }, { "unisonWidth", 1 }, { "delayMix", 0.2f }, { "reverbMix", 0.4f }, { "volume", -1.5f } } },
        { "Soft Focus", "Hyper Synth pads", { { "osc1Shape", 0.3f }, { "osc1Saws", five }, { "subLevel", 0.3f }, { "subWave", 1 }, { "cutoff1", 1000 }, { "res1", 0.05f }, { "filterEnv", 10 }, { "filterAttack", 1500 }, { "loudAttack", 600 }, { "loudRelease", 2200 }, { "reverbMix", 0.35f }, { "volume", 4 } } },

        { "Neuro Bass", "Hyper Synth basses", { { "osc1Model", table }, { "osc1Table", fmGrowl }, { "osc1Semi", -12 }, { "osc1Shape", 0.4f }, { "osc2Model", table }, { "osc2Table", yoi }, { "osc2Semi", -12 }, { "osc2Shape", 0.3f }, { "osc2Level", 0.5f }, { "subLevel", 0.5f }, { "cutoff1", 2500 }, { "saturation", 0.6f },
            { "route3From", lfo1 }, { "route3To", shape1 }, { "route3Amount", 50 }, { "route4From", lfo1 }, { "route4To", shape2 }, { "route4Amount", -40 }, { "lfo1Follow", quarter }, { "filterEnv", 5 }, { "mode", legato }, { "glide", 40 }, { "volume", -2 } } },
        { "Trance Bass", "Hyper Synth basses", { { "osc1Model", classic }, { "osc1Semi", -12 }, { "osc2Model", classic }, { "osc2Semi", -12 }, { "osc2Shape", 1 }, { "osc2Fine", 8 }, { "osc2Level", 0.6f }, { "cutoff1", 350 }, { "res1", 0.3f }, { "filterEnv", 50 }, { "filterDecay", 180 }, { "filterSustain", 0.1f },
            { "loudDecay", 400 }, { "loudSustain", 0.5f }, { "loudRelease", 60 }, { "saturation", 0.25f }, { "mode", oneNote }, { "volume", 3 } } },
        { "Warm Sub", "Hyper Synth basses", { { "osc1Model", classic }, { "osc1Semi", -12 }, { "osc1Level", 0.4f }, { "subLevel", 0.8f }, { "subWave", 1 }, { "cutoff1", 280 }, { "res1", 0.1f }, { "filterEnv", 15 }, { "filterDecay", 400 }, { "loudRelease", 110 }, { "mode", oneNote }, { "volume", 5 } } },

        { "Crystal Pluck", "Hyper Synth keys", { { "osc1Model", table }, { "osc1Table", glass }, { "osc1Shape", 0.5f }, { "osc2Model", classic }, { "osc2Level", 0.3f }, { "cutoff1", 900 }, { "res1", 0.2f }, { "filterEnv", 55 }, { "filterDecay", 350 }, { "filterSustain", 0 }, { "loudDecay", 1200 }, { "loudSustain", 0 },
            { "loudRelease", 900 }, { "loudTouch", 0.5f }, { "delayMix", 0.3f }, { "delayTime", eighthDotted }, { "reverbMix", 0.3f }, { "volume", 8 } } },
        { "Hyper Stab", "Hyper Synth keys", { { "osc1Shape", 0.55f }, { "osc1Width", 0.8f }, { "cutoff1", 700 }, { "res1", 0.2f }, { "filterEnv", 55 }, { "filterDecay", 250 }, { "filterSustain", 0.05f }, { "loudDecay", 600 }, { "loudSustain", 0.1f }, { "loudRelease", 350 }, { "loudTouch", 0.4f }, { "reverbMix", 0.25f },
            { "volume", 5 } } },
        { "Night Keys", "Hyper Synth keys", { { "osc1Model", classic }, { "osc1Shape", 1 }, { "osc1Width", 0.4f }, { "osc2Model", table }, { "osc2Table", basicShapes }, { "osc2Shape", 0 }, { "osc2Semi", 12 }, { "osc2Level", 0.5f }, { "cutoff1", 800 }, { "res1", 0.1f }, { "filterEnv", 30 }, { "filterDecay", 900 }, { "filterSustain", 0.1f },
            { "loudDecay", 2500 }, { "loudSustain", 0.1f }, { "loudRelease", 400 }, { "loudTouch", 0.5f }, { "chorusMode", chorusFx }, { "chorusMix", 0.45f }, { "reverbMix", 0.2f }, { "volume", 4 } } },

        { "Pulse Train", "Hyper Synth sequences", { { "osc1Shape", 0.45f }, { "cutoff1", 2500 }, { "res1", 0.3f }, { "filterEnv", 10 }, { "route3From", lfo1 }, { "route3To", volume }, { "route3Amount", 100 }, { "route4From", lfo1 }, { "route4To", cutoffs }, { "route4Amount", 25 }, { "lfo1Shape", square },
            { "lfo1Follow", sixteenth }, { "route2Amount", 0 }, { "loudRelease", 250 }, { "delayMix", 0.2f }, { "reverbMix", 0.25f }, { "volume", -4 } } },
        { "Stepping Stones", "Hyper Synth sequences", { { "osc1Model", classic }, { "osc2Model", classic }, { "osc2Shape", 1 }, { "osc2Level", 0.5f }, { "cutoff1", 700 }, { "res1", 0.55f }, { "filterEnv", 10 }, { "route3From", lfo3 }, { "route3To", cutoffs }, { "route3Amount", 45 }, { "lfo3Shape", randomShape },
            { "lfo3Follow", sixteenth }, { "loudRelease", 200 }, { "delayMix", 0.3f }, { "delayTime", eighthDotted }, { "volume", 1 } } },

        { "Black Hole", "Hyper Synth effects", { { "osc1Model", grains }, { "osc1Table", throat }, { "osc1Semi", -24 }, { "osc1Formant", 5 }, { "osc2Model", table }, { "osc2Table", swarm }, { "osc2Semi", -12 }, { "osc2Level", 0.5f }, { "noise", 0.15f }, { "cutoff1", 500 }, { "res1", 0.4f }, { "filterEnv", 35 }, { "filterAttack", 4000 },
            { "filterDecay", 6000 }, { "loudAttack", 1500 }, { "loudRelease", 4000 }, { "route3From", lfo2 }, { "route3To", formant }, { "route3Amount", 45 }, { "lfo2Rate", 0.15f }, { "chorusMode", phaserFx }, { "chorusMix", 0.5f }, { "reverbMix", 0.5f }, { "reverbSize", 1 }, { "volume", 3 } } },

        // The later model's sync, FM, third oscillator, vowels, slopes and effects
        { "Hyper Sync Lead", "Hyper Synth leads", { { "osc1Model", classic }, { "osc1Level", 0.3f }, { "osc2Model", classic }, { "osc2Semi", 7 }, { "osc2Level", 0.8f }, { "sync", 1 },
            { "cutoff1", 6000 }, { "res1", 0.15f }, { "filterEnv", 15 }, { "route3From", env3 }, { "route3To", pitch2 }, { "route3Amount", 45 }, { "env3Attack", 5 }, { "env3Decay", 900 },
            { "env3Sustain", 0.2f }, { "mode", legato }, { "glide", 35 }, { "delayMix", 0.25f }, { "delayTime", eighthDotted }, { "reverbMix", 0.2f }, { "volume", -3 } } },
        { "Eight Saw Lead", "Hyper Synth leads", { { "osc1Shape", 0.45f }, { "osc1Width", 0.8f }, { "osc3Wave", thirdSaw }, { "osc3Semi", -12 }, { "osc3Level", 0.35f }, { "cutoff1", 5500 },
            { "res1", 0.1f }, { "filterEnv", 15 }, { "unison", eightVoices }, { "unisonDetune", 0.3f }, { "unisonWidth", 1 }, { "mode", legato }, { "glide", 40 }, { "drive", 0.2f },
            { "eqHigh", 3 }, { "delayMix", 0.2f }, { "reverbMix", 0.25f }, { "volume", -4 } } },
        { "Vowel Choir", "Hyper Synth pads", { { "osc1Model", vowel }, { "osc1Shape", 0.3f }, { "osc2Model", vowel }, { "osc2Shape", 0.6f }, { "osc2Fine", 9 }, { "osc2Level", 0.6f },
            { "cutoff1", 6000 }, { "filterEnv", 0 }, { "loudAttack", 600 }, { "loudRelease", 2200 }, { "route3From", lfo2 }, { "route3To", shape1 }, { "route3Amount", 30 },
            { "route4From", lfo3 }, { "route4To", shape2 }, { "route4Amount", -25 }, { "lfo2Rate", 0.2f }, { "lfo3Shape", smooth }, { "lfo3Rate", 0.3f }, { "unison", two },
            { "chorusMode", chorusFx }, { "chorusMix", 0.35f }, { "reverbMix", 0.45f }, { "reverbSize", 0.85f }, { "volume", 2 } } },
        { "Grain Cloud", "Hyper Synth pads", { { "osc1Model", cloud }, { "osc1Table", choir }, { "osc1Formant", 14 }, { "osc1Shape", 0.3f }, { "osc2Model", cloud }, { "osc2Table", glass },
            { "osc2Semi", 12 }, { "osc2Formant", 10 }, { "osc2Level", 0.4f }, { "cutoff1", 5000 }, { "filterEnv", 0 }, { "loudAttack", 900 }, { "loudRelease", 3000 },
            { "route3From", env3 }, { "route3To", formant }, { "route3Amount", 25 }, { "env3Attack", 3000 }, { "env3Sustain", 1 }, { "route4From", lfo2 }, { "route4To", shape1 },
            { "route4Amount", 30 }, { "lfo2Rate", 0.1f }, { "reverbMix", 0.5f }, { "reverbSize", 0.9f }, { "volume", 2 } } },
        { "Flanged Strings", "Hyper Synth pads", { { "osc1Shape", 0.4f }, { "osc1Saws", seven }, { "cutoff1", 3000 }, { "filterEnv", 10 }, { "filterAttack", 600 }, { "filterSlope", -25 },
            { "loudAttack", 350 }, { "loudRelease", 1500 }, { "chorusMode", flangerFx }, { "chorusRate", 0.12f }, { "chorusDepth", 0.6f }, { "chorusMix", 0.5f }, { "eqLow", -3 },
            { "eqHigh", 2 }, { "reverbMix", 0.35f }, { "volume", 1 } } },
        { "FM Bells", "Hyper Synth keys", { { "osc1Model", classic }, { "osc1Semi", 19 }, { "osc1Level", 0 }, { "osc2Model", table }, { "osc2Table", basicShapes }, { "osc2Level", 0.8f },
            { "fm", 0.45f }, { "route3From", env3 }, { "route3To", fmAmount }, { "route3Amount", 40 }, { "env3Decay", 1200 }, { "env3Sustain", 0 }, { "cutoff1", 12000 }, { "filterEnv", 0 },
            { "loudDecay", 2500 }, { "loudSustain", 0 }, { "loudRelease", 1200 }, { "loudTouch", 0.5f }, { "reverbMix", 0.35f }, { "delayMix", 0.15f }, { "volume", 8 } } },
        { "Wave Pulse Bass", "Hyper Synth basses", { { "osc1Model", pulseWaves }, { "osc1Table", fmGrowl }, { "osc1Semi", -12 }, { "osc1Shape", 0.3f }, { "osc1Width", 0.3f },
            { "subLevel", 0.5f }, { "type1", ladder12 }, { "cutoff1", 700 }, { "res1", 0.4f }, { "filterEnv", 40 }, { "filterDecay", 300 }, { "filterSustain", 0.2f },
            { "route3From", lfo1 }, { "route3To", width1 }, { "route3Amount", 35 }, { "lfo1Rate", 0.4f }, { "route2Amount", 0 }, { "loudRelease", 90 }, { "mode", oneNote },
            { "volume", 2 } } },
        { "Fold Bass", "Hyper Synth basses", { { "osc1Model", classic }, { "osc1Semi", -12 }, { "osc1Shape", 0.2f }, { "osc3Wave", thirdSine }, { "osc3Semi", -24 }, { "osc3Level", 0.6f },
            { "type1", ladder18 }, { "cutoff1", 900 }, { "res1", 0.25f }, { "saturation", 0.45f }, { "satType", fold }, { "filterEnv", 35 }, { "filterDecay", 250 },
            { "filterSustain", 0.15f }, { "loudRelease", 80 }, { "mode", legato }, { "glide", 20 }, { "volume", -2 } } },
        { "Crushed Arp", "Hyper Synth sequences", { { "osc1Model", classic }, { "osc1Shape", 1 }, { "osc1Width", 0.3f }, { "osc2Model", classic }, { "osc2Semi", 12 }, { "osc2Level", 0.4f },
            { "saturation", 0.5f }, { "satType", bits }, { "cutoff1", 3000 }, { "res1", 0.3f }, { "filterEnv", 30 }, { "route3From", chance }, { "route3To", cutoffs }, { "route3Amount", 30 },
            { "route4From", lfo3 }, { "route4To", volume }, { "route4Amount", -100 }, { "lfo3Shape", square }, { "lfo3Follow", sixteenth }, { "loudRelease", 200 },
            { "delayMix", 0.25f }, { "delayTime", eighthDotted }, { "volume", -3 } } },
        { "Rising Swell", "Hyper Synth movement", { { "osc1Shape", 0.5f }, { "osc2Model", hyper }, { "osc2Semi", 7 }, { "osc2Level", 0.4f }, { "cutoff1", 500 }, { "res1", 0.3f },
            { "filterEnv", 60 }, { "filterSustain", 0 }, { "filterSlope", 30 }, { "loudSustain", 0.3f }, { "loudSlope", 25 }, { "loudRelease", 1500 }, { "chorusMode", phaserFx },
            { "chorusMix", 0.4f }, { "reverbMix", 0.4f }, { "volume", 1 } } },

        { "Titanium Lead", "Hyper Synth leads", { { "osc1Shape", 0.35f }, { "osc1Width", 0.6f }, { "osc1Saws", seven }, { "osc2Model", classic }, { "osc2Shape", 1 },
            { "osc2Width", 0.5f }, { "osc2Semi", -12 }, { "osc2Level", 0.4f }, { "cutoff1", 4000 }, { "res1", 0.3f }, { "filterEnv", 20 }, { "mode", legato },
            { "glide", 60 }, { "saturation", 0.2f }, { "delayMix", 0.2f }, { "reverbMix", 0.2f } } },
        { "Vowel Rider", "Hyper Synth leads", { { "osc1Model", vowel }, { "osc1Shape", 0.2f }, { "osc2Model", classic }, { "osc2Level", 0.25f }, { "cutoff1", 7000 },
            { "filterEnv", 0 }, { "route3From", lfo2 }, { "route3To", shape1 }, { "route3Amount", 45 }, { "lfo2Rate", 0.9f }, { "mode", legato }, { "glide", 55 },
            { "unison", two }, { "unisonDetune", 0.15f }, { "delayMix", 0.2f } } },
        { "Scream Machine", "Hyper Synth leads", { { "osc1Model", classic }, { "osc2Model", classic }, { "sync", 1 }, { "osc2Level", 1 }, { "osc1Level", 0 },
            { "osc2Semi", 9 }, { "route3From", env3 }, { "route3To", pitch2 }, { "route3Amount", 40 }, { "env3Decay", 1400 }, { "env3Sustain", 0.2f }, { "cutoff1", 5000 },
            { "res1", 0.25f }, { "satType", hard }, { "saturation", 0.5f }, { "mode", legato }, { "glide", 45 }, { "reverbMix", 0.2f } } },
        { "Clean Sine Solo", "Hyper Synth leads", { { "osc1Model", classic }, { "osc1Level", 0 }, { "osc3Wave", thirdSine }, { "osc3Semi", 0 }, { "osc3Level", 1 },
            { "cutoff1", 9000 }, { "filterEnv", 0 }, { "loudAttack", 20 }, { "mode", legato }, { "glide", 90 }, { "route2From", lfo1 }, { "route2To", pitch },
            { "route2Amount", 1 }, { "delayMix", 0.3f }, { "reverbMix", 0.3f } } },
        { "Bit Reducer Lead", "Hyper Synth leads", { { "osc1Model", pulseWaves }, { "osc1Shape", 0.4f }, { "osc2Model", classic }, { "osc2Level", 0.3f },
            { "satType", bits }, { "saturation", 0.6f }, { "cutoff1", 6000 }, { "res1", 0.2f }, { "filterEnv", 15 }, { "mode", oneNote }, { "glide", 15 },
            { "delayMix", 0.25f }, { "delayTime", eighthDotted } } },
        { "Three Part Lead", "Hyper Synth leads", { { "osc1Model", classic }, { "osc2Model", classic }, { "osc2Semi", 7 }, { "osc2Level", 0.6f }, { "osc3Wave", thirdSaw },
            { "osc3Semi", 12 }, { "osc3Level", 0.5f }, { "cutoff1", 3500 }, { "res1", 0.2f }, { "filterEnv", 30 }, { "filterDecay", 800 }, { "mode", oneNote },
            { "glide", 25 }, { "reverbMix", 0.2f } } },
        { "Glider", "Hyper Synth leads", { { "osc1Model", grains }, { "osc1Table", glass }, { "osc1Formant", 7 }, { "osc1Shape", 0.5f }, { "cutoff1", 8000 },
            { "filterEnv", 0 }, { "mode", legato }, { "glide", 350 }, { "route2From", lfo1 }, { "route2To", pitch }, { "route2Amount", 1 }, { "route3From", modWheel },
            { "route3To", formant }, { "route3Amount", 50 }, { "reverbMix", 0.35f } } },
        { "Ladder Lead", "Hyper Synth leads", { { "osc1Model", classic }, { "osc2Model", classic }, { "osc2Fine", 11 }, { "osc2Level", 0.8f }, { "type1", ladder18 },
            { "cutoff1", 1200 }, { "res1", 0.6f }, { "filterEnv", 40 }, { "filterDecay", 700 }, { "filterSustain", 0.3f }, { "mode", legato }, { "glide", 50 },
            { "drive", 0.3f }, { "delayMix", 0.15f } } },
        { "Folded Tongue", "Hyper Synth leads", { { "osc1Model", classic }, { "osc1Shape", 0.7f }, { "satType", fold }, { "saturation", 0.8f }, { "cutoff1", 2500 },
            { "res1", 0.4f }, { "filterEnv", 35 }, { "filterDecay", 500 }, { "route3From", lfo2 }, { "route3To", saturation }, { "route3Amount", 40 },
            { "lfo2Rate", 1.1f }, { "mode", legato }, { "glide", 35 } } },
        { "Phaser Lead", "Hyper Synth leads", { { "osc1Shape", 0.3f }, { "osc1Saws", three }, { "osc2Model", classic }, { "osc2Semi", 12 }, { "osc2Level", 0.4f },
            { "cutoff1", 7000 }, { "filterEnv", 10 }, { "chorusMode", phaserFx }, { "chorusRate", 0.4f }, { "chorusDepth", 0.8f }, { "chorusMix", 0.6f },
            { "mode", legato }, { "glide", 40 } } },

        { "Ice Cathedral", "Hyper Synth pads", { { "osc1Model", table }, { "osc1Table", glass }, { "osc1Shape", 0.1f }, { "osc2Model", cloud }, { "osc2Table", glass },
            { "osc2Shape", 0.6f }, { "osc2Level", 0.6f }, { "osc2Semi", 12 }, { "cutoff1", 7000 }, { "filterEnv", 0 }, { "loudAttack", 1200 }, { "loudRelease", 4500 },
            { "route3From", lfo2 }, { "route3To", shape1 }, { "route3Amount", 40 }, { "lfo2Rate", 0.08f }, { "reverbMix", 0.6f }, { "reverbSize", 0.95f } } },
        { "Warm Blanket Six", "Hyper Synth pads", { { "osc1Model", classic }, { "osc2Model", classic }, { "osc2Fine", -9 }, { "osc2Level", 0.8f }, { "type1", ladder6 },
            { "cutoff1", 700 }, { "filterEnv", 20 }, { "filterAttack", 1500 }, { "filterDecay", 5000 }, { "loudAttack", 600 }, { "loudRelease", 1900 }, { "unison", two },
            { "unisonDetune", 0.2f }, { "chorusMode", chorusFx }, { "chorusMix", 0.4f } } },
        { "Cloud Nine", "Hyper Synth pads", { { "osc1Model", cloud }, { "osc1Table", choir }, { "osc1Shape", 0.4f }, { "osc2Model", cloud }, { "osc2Table", swarm },
            { "osc2Shape", 0.3f }, { "osc2Level", 0.5f }, { "cutoff1", 3000 }, { "filterEnv", 0 }, { "loudAttack", 1500 }, { "loudRelease", 4000 }, { "reverbMix", 0.5f },
            { "route3From", lfo3 }, { "route3To", pan }, { "route3Amount", 60 }, { "lfo3Shape", smooth }, { "lfo3Rate", 0.3f } } },
        { "Two Way Mirror", "Hyper Synth pads", { { "routing", sideBySide }, { "type1", low24 }, { "type2", high }, { "cutoff1", 500 }, { "cutoff2", 3000 },
            { "osc1Shape", 0.4f }, { "route3From", lfo2 }, { "route3To", cutoff1 }, { "route3Amount", 30 }, { "route4From", lfo2 }, { "route4To", cutoff2 },
            { "route4Amount", -30 }, { "lfo2Rate", 0.1f }, { "loudAttack", 700 }, { "loudRelease", 2200 }, { "filterEnv", 0 }, { "reverbMix", 0.35f } } },
        { "Slow Vowel Choir", "Hyper Synth pads", { { "osc1Model", vowel }, { "osc1Shape", 0.1f }, { "osc2Model", vowel }, { "osc2Shape", 0.7f }, { "osc2Fine", 8 },
            { "osc2Level", 0.7f }, { "cutoff1", 5000 }, { "filterEnv", 0 }, { "route3From", lfo2 }, { "route3To", shape1 }, { "route3Amount", 60 }, { "route4From", lfo2 },
            { "route4To", shape2 }, { "route4Amount", -50 }, { "lfo2Rate", 0.07f }, { "loudAttack", 900 }, { "loudRelease", 2500 }, { "chorusMode", chorusFx },
            { "chorusMix", 0.5f }, { "reverbMix", 0.45f } } },
        { "Tape Swell Pad", "Hyper Synth pads", { { "osc1Shape", 0.3f }, { "osc1Saws", five }, { "noise", 0.08f }, { "cutoff1", 1100 }, { "res1", 0.1f },
            { "filterEnv", 30 }, { "filterAttack", 3500 }, { "filterDecay", 6000 }, { "loudAttack", 1800 }, { "loudRelease", 3000 }, { "route3From", lfo3 },
            { "route3To", pitch }, { "route3Amount", 1 }, { "lfo3Shape", smooth }, { "lfo3Rate", 0.8f }, { "reverbMix", 0.4f } } },
        { "Metallic Sheen", "Hyper Synth pads", { { "osc1Model", classic }, { "osc1Level", 0.4f }, { "osc2Model", classic }, { "osc2Semi", 19 }, { "osc2Level", 0.3f },
            { "ring", 0.6f }, { "type1", band1 }, { "cutoff1", 2500 }, { "res1", 0.2f }, { "filterEnv", 0 }, { "loudAttack", 900 }, { "loudRelease", 3000 },
            { "route3From", lfo2 }, { "route3To", pitch2 }, { "route3Amount", 1 }, { "reverbMix", 0.5f } } },
        { "Dusk Over Water", "Hyper Synth pads", { { "osc1Model", table }, { "osc1Table", combOrgan }, { "osc1Shape", 0.3f }, { "osc3Wave", thirdTriangle },
            { "osc3Semi", -12 }, { "osc3Level", 0.6f }, { "cutoff1", 1500 }, { "filterEnv", 0 }, { "route3From", lfo2 }, { "route3To", shape1 }, { "route3Amount", 40 },
            { "lfo2Rate", 0.12f }, { "chorusMode", flangerFx }, { "chorusRate", 0.1f }, { "chorusMix", 0.4f }, { "loudAttack", 800 }, { "loudRelease", 2600 },
            { "reverbMix", 0.35f } } },
        { "Pressed Flowers", "Hyper Synth pads", { { "osc1Shape", 0.25f }, { "cutoff1", 900 }, { "filterEnv", 0 }, { "route1From", pressure }, { "route1To", cutoffs },
            { "route1Amount", 45 }, { "route3From", pressure }, { "route3To", noiseLevel }, { "route3Amount", 25 }, { "route4From", pressure }, { "route4To", pitch },
            { "route4Amount", 0 }, { "loudAttack", 400 }, { "loudRelease", 1600 }, { "reverbMix", 0.3f }, { "chorusMode", chorusFx }, { "chorusMix", 0.35f } } },
        { "Fifth Avenue", "Hyper Synth pads", { { "osc1Shape", 0.3f }, { "osc1Saws", seven }, { "osc2Model", hyper }, { "osc2Shape", 0.3f }, { "osc2Semi", 7 },
            { "osc2Level", 0.6f }, { "cutoff1", 1800 }, { "filterEnv", 15 }, { "filterAttack", 1000 }, { "loudAttack", 450 }, { "loudRelease", 1700 },
            { "reverbMix", 0.35f } } },
        { "Trembling String Hall", "Hyper Synth pads", { { "osc1Shape", 0.35f }, { "osc1Width", 0.5f }, { "cutoff1", 3800 }, { "type2", high }, { "cutoff2", 250 },
            { "filterEnv", 0 }, { "route3From", lfo1 }, { "route3To", volume }, { "route3Amount", 35 }, { "lfo1Rate", 6.5f }, { "route2From", lfo1 },
            { "route2To", pitch }, { "route2Amount", 0 }, { "loudAttack", 200 }, { "loudRelease", 900 }, { "reverbMix", 0.4f }, { "reverbSize", 0.8f } } },
        { "Broken Hologram", "Hyper Synth pads", { { "osc1Model", table }, { "osc1Table", fmTalk }, { "osc1Shape", 0.4f }, { "route3From", lfo3 }, { "route3To", shape1 },
            { "route3Amount", 50 }, { "lfo3Shape", randomShape }, { "lfo3Rate", 6 }, { "satType", lowRate }, { "saturation", 0.4f }, { "cutoff1", 3000 },
            { "filterEnv", 0 }, { "loudAttack", 500 }, { "loudRelease", 2000 }, { "delayMix", 0.35f }, { "reverbMix", 0.4f } } },

        { "Warehouse Stab", "Hyper Synth stabs", { { "osc1Shape", 0.5f }, { "osc2Model", hyper }, { "osc2Semi", 3 }, { "osc2Shape", 0.5f }, { "osc2Level", 0.7f },
            { "osc3Wave", thirdSaw }, { "osc3Semi", 7 }, { "osc3Level", 0.5f }, { "cutoff1", 1500 }, { "res1", 0.3f }, { "filterEnv", 45 }, { "filterDecay", 300 },
            { "filterSustain", 0 }, { "loudDecay", 400 }, { "loudSustain", 0 }, { "loudRelease", 250 }, { "reverbMix", 0.35f } } },
        { "Vowel Stab", "Hyper Synth stabs", { { "osc1Model", vowel }, { "osc1Shape", 0.6f }, { "route3From", filterEnvelope }, { "route3To", shape1 },
            { "route3Amount", -60 }, { "filterDecay", 200 }, { "filterSustain", 0 }, { "loudDecay", 350 }, { "loudSustain", 0.1f }, { "loudRelease", 150 },
            { "unison", threeVoices }, { "unisonDetune", 0.3f }, { "cutoff1", 8000 }, { "reverbMix", 0.25f } } },
        { "Brass Impact", "Hyper Synth stabs", { { "osc1Model", classic }, { "osc2Model", classic }, { "osc2Fine", 10 }, { "osc2Level", 0.8f }, { "unison", threeVoices },
            { "unisonDetune", 0.25f }, { "cutoff1", 600 }, { "filterEnv", 60 }, { "filterAttack", 25 }, { "filterDecay", 280 }, { "filterSustain", 0.3f },
            { "loudDecay", 500 }, { "loudSustain", 0.6f }, { "loudRelease", 180 }, { "filterTouch", 0.6f } } },
        { "Crushed Chord", "Hyper Synth stabs", { { "osc1Shape", 0.5f }, { "satType", lowRate }, { "saturation", 0.55f }, { "cutoff1", 3500 }, { "res1", 0.3f },
            { "filterEnv", 25 }, { "filterDecay", 250 }, { "loudDecay", 450 }, { "loudSustain", 0.2f }, { "loudRelease", 150 }, { "delayMix", 0.2f },
            { "delayTime", eighthDotted } } },
        { "Glass Slam", "Hyper Synth stabs", { { "osc1Model", table }, { "osc1Table", glass }, { "osc1Shape", 0.8f }, { "osc2Model", classic }, { "osc2Semi", 12 },
            { "osc2Level", 0.4f }, { "ring", 0.4f }, { "noise", 0.3f }, { "route3From", filterEnvelope }, { "route3To", noiseLevel }, { "route3Amount", 60 },
            { "filterDecay", 90 }, { "filterSustain", 0 }, { "cutoff1", 9000 }, { "loudDecay", 700 }, { "loudSustain", 0 }, { "loudRelease", 600 }, { "reverbMix", 0.4f } } },

        { "Tar Pit", "Hyper Synth basses", { { "osc1Model", classic }, { "osc1Semi", -12 }, { "osc2Model", classic }, { "osc2Semi", -24 }, { "osc2Level", 0.8f },
            { "type1", ladder12 }, { "cutoff1", 260 }, { "res1", 0.4f }, { "filterEnv", 35 }, { "filterDecay", 350 }, { "filterSustain", 0.2f }, { "saturation", 0.4f },
            { "mode", legato }, { "glide", 70 }, { "loudRelease", 90 } } },
        { "Talking Low", "Hyper Synth basses", { { "osc1Model", vowel }, { "osc1Semi", -12 }, { "osc1Shape", 0.3f }, { "subLevel", 0.6f }, { "cutoff1", 2500 },
            { "filterEnv", 0 }, { "route3From", lfo1 }, { "route3To", shape1 }, { "route3Amount", 55 }, { "lfo1Follow", quarter }, { "lfo1Shape", triangle },
            { "route2From", lfo1 }, { "route2To", pitch }, { "route2Amount", 0 }, { "saturation", 0.35f }, { "mode", legato }, { "glide", 50 }, { "loudRelease", 90 } } },
        { "Rectified", "Hyper Synth basses", { { "osc1Model", classic }, { "osc1Semi", -12 }, { "osc1Shape", 0.5f }, { "satType", rectify }, { "saturation", 0.8f },
            { "cutoff1", 900 }, { "res1", 0.2f }, { "filterEnv", 35 }, { "filterDecay", 220 }, { "filterSustain", 0.2f }, { "subLevel", 0.4f }, { "mode", oneNote },
            { "loudRelease", 70 } } },
        { "Upright Hyper", "Hyper Synth basses", { { "osc1Model", classic }, { "osc1Level", 0.8f }, { "osc3Wave", thirdTriangle }, { "osc3Semi", -12 }, { "osc3Level", 1 },
            { "osc1Semi", -12 }, { "cutoff1", 900 }, { "filterEnv", 30 }, { "filterDecay", 150 }, { "filterSustain", 0.1f }, { "loudDecay", 1400 }, { "loudSustain", 0 },
            { "loudRelease", 130 }, { "mode", oneNote }, { "noise", 0.05f } } },
        { "Machine Gun Bass", "Hyper Synth basses", { { "osc1Model", table }, { "osc1Table", machine }, { "osc1Semi", -12 }, { "osc1Shape", 0.3f }, { "route3From", lfo3 },
            { "route3To", volume }, { "route3Amount", -90 }, { "lfo3Shape", square }, { "lfo3Follow", sixteenth }, { "cutoff1", 1300 }, { "res1", 0.3f },
            { "filterEnv", 15 }, { "subLevel", 0.5f }, { "mode", oneNote }, { "drive", 0.3f }, { "loudRelease", 60 } } },
        { "FM Slap", "Hyper Synth basses", { { "osc1Model", classic }, { "osc1Semi", -12 }, { "osc1Level", 0 }, { "osc2Model", classic }, { "osc2Semi", -12 },
            { "osc2Level", 0.9f }, { "fm", 0.1f }, { "route3From", env3 }, { "route3To", fmAmount }, { "route3Amount", 50 }, { "env3Decay", 90 }, { "env3Sustain", 0 },
            { "cutoff1", 2500 }, { "filterEnv", 20 }, { "filterDecay", 120 }, { "loudDecay", 700 }, { "loudSustain", 0.4f }, { "loudRelease", 70 }, { "mode", oneNote } } },
        { "Notch Crawler", "Hyper Synth basses", { { "osc1Shape", 0.35f }, { "osc1Semi", -12 }, { "osc1Saws", three }, { "type1", notch1 }, { "type2", notch },
            { "cutoff1", 400 }, { "cutoff2", 1200 }, { "res1", 0.5f }, { "res2", 0.5f }, { "filterEnv", 0 }, { "route3From", lfo2 }, { "route3To", cutoffs },
            { "route3Amount", 40 }, { "lfo2Rate", 0.5f }, { "subLevel", 0.6f }, { "mode", legato }, { "glide", 60 }, { "saturation", 0.3f } } },
        { "Festival Bass", "Hyper Synth basses", { { "osc1Semi", -12 }, { "osc1Shape", 0.4f }, { "osc1Width", 0.7f }, { "osc3Wave", thirdSine }, { "osc3Semi", -12 },
            { "osc3Level", 0.9f }, { "cutoff1", 3500 }, { "filterEnv", 25 }, { "filterDecay", 180 }, { "filterSustain", 0.4f }, { "mode", oneNote }, { "drive", 0.4f },
            { "driveType", 1 }, { "loudRelease", 80 } } },
        { "Low Pressure", "Hyper Synth basses", { { "osc1Model", pulseWaves }, { "osc1Semi", -12 }, { "osc1Shape", 0.6f }, { "cutoff1", 450 }, { "res1", 0.15f },
            { "filterEnv", 0 }, { "route1From", pressure }, { "route1To", cutoffs }, { "route1Amount", 40 }, { "route3From", lfo2 }, { "route3To", shape1 },
            { "route3Amount", 35 }, { "lfo2Rate", 0.4f }, { "subLevel", 0.5f }, { "subWave", 1 }, { "mode", legato }, { "glide", 90 }, { "loudRelease", 140 } } },

        { "Phased Electric", "Hyper Synth keys", { { "osc1Model", classic }, { "osc1Level", 0 }, { "osc3Wave", thirdSine }, { "osc3Semi", 0 }, { "osc3Level", 0.9f },
            { "osc2Model", classic }, { "osc2Shape", 1 }, { "osc2Width", 0.2f }, { "osc2Level", 0.15f }, { "route3From", touch }, { "route3To", level2 },
            { "route3Amount", 30 }, { "cutoff1", 2500 }, { "filterEnv", 30 }, { "filterDecay", 400 }, { "filterSustain", 0 }, { "loudDecay", 2500 },
            { "loudSustain", 0.05f }, { "loudRelease", 300 }, { "chorusMode", phaserFx }, { "chorusRate", 0.3f }, { "chorusMix", 0.5f }, { "loudTouch", 0.6f } } },
        { "Nylon Table", "Hyper Synth keys", { { "osc1Model", table }, { "osc1Table", combOrgan }, { "osc1Shape", 0.6f }, { "route3From", filterEnvelope },
            { "route3To", shape1 }, { "route3Amount", -40 }, { "cutoff1", 2000 }, { "filterEnv", 30 }, { "filterDecay", 180 }, { "filterSustain", 0 },
            { "loudDecay", 1100 }, { "loudSustain", 0 }, { "loudRelease", 350 }, { "loudTouch", 0.6f }, { "reverbMix", 0.2f } } },
        { "Trance Organ", "Hyper Synth keys", { { "osc1Model", classic }, { "osc1Shape", 1 }, { "osc1Width", 0.5f }, { "osc2Model", classic }, { "osc2Semi", 12 },
            { "osc2Shape", 1 }, { "osc2Level", 0.5f }, { "osc3Wave", thirdSine }, { "osc3Semi", 19 }, { "osc3Level", 0.3f }, { "cutoff1", 5000 }, { "filterEnv", 0 },
            { "loudRelease", 70 }, { "loudTouch", 0 }, { "delayMix", 0.2f }, { "reverbMix", 0.2f } } },
        { "Vibes In Space", "Hyper Synth keys", { { "osc1Model", classic }, { "osc1Level", 0 }, { "osc2Model", classic }, { "osc2Level", 0 }, { "osc3Wave", thirdSine },
            { "osc3Semi", 12 }, { "osc3Level", 0.9f }, { "route3From", lfo1 }, { "route3To", volume }, { "route3Amount", 30 }, { "route2From", lfo1 },
            { "route2To", pitch }, { "route2Amount", 0 }, { "lfo1Rate", 5.5f }, { "cutoff1", 9000 }, { "filterEnv", 0 }, { "loudDecay", 2200 }, { "loudSustain", 0 },
            { "loudRelease", 1800 }, { "loudTouch", 0.6f }, { "delayMix", 0.3f }, { "reverbMix", 0.5f } } },
        { "Harpsi Hyper", "Hyper Synth keys", { { "osc1Model", classic }, { "osc1Shape", 1 }, { "osc1Width", 0.1f }, { "osc2Model", classic }, { "osc2Semi", 12 },
            { "osc2Level", 0.5f }, { "type2", high }, { "cutoff2", 400 }, { "cutoff1", 8000 }, { "filterEnv", 10 }, { "loudDecay", 1200 }, { "loudSustain", 0 },
            { "loudRelease", 130 }, { "loudTouch", 0.1f }, { "reverbMix", 0.25f } } },
        { "Grain Kalimba", "Hyper Synth keys", { { "osc1Model", grains }, { "osc1Table", basicShapes }, { "osc1Formant", 24 }, { "osc1Shape", 0.2f },
            { "route3From", env3 }, { "route3To", formant }, { "route3Amount", -25 }, { "env3Decay", 60 }, { "env3Sustain", 0 }, { "cutoff1", 6000 }, { "filterEnv", 0 },
            { "loudDecay", 600 }, { "loudSustain", 0 }, { "loudRelease", 500 }, { "loudTouch", 0.6f }, { "reverbMix", 0.3f } } },

        { "Chance Machine", "Hyper Synth sequences", { { "osc1Model", classic }, { "osc1Shape", 0.6f }, { "route3From", chance }, { "route3To", cutoffs },
            { "route3Amount", 45 }, { "route4From", chance }, { "route4To", pan }, { "route4Amount", 70 }, { "cutoff1", 1500 }, { "res1", 0.5f }, { "filterEnv", 30 },
            { "filterDecay", 120 }, { "filterSustain", 0 }, { "loudDecay", 350 }, { "loudSustain", 0 }, { "loudRelease", 180 }, { "delayMix", 0.3f },
            { "delayTime", eighthDotted } } },
        { "Rubber Clock", "Hyper Synth sequences", { { "osc1Model", classic }, { "osc1Shape", 0.8f }, { "cutoff1", 700 }, { "res1", 0.6f }, { "filterEnv", 50 },
            { "filterDecay", 90 }, { "filterSustain", 0 }, { "loudDecay", 350 }, { "loudSustain", 0 }, { "loudRelease", 90 }, { "mode", oneNote }, { "glide", 25 },
            { "delayMix", 0.15f } } },
        { "Sixteenth Saws", "Hyper Synth sequences", { { "osc1Shape", 0.45f }, { "route3From", lfo3 }, { "route3To", volume }, { "route3Amount", -85 },
            { "lfo3Shape", sawShape }, { "lfo3Follow", sixteenth }, { "route4From", lfo2 }, { "route4To", cutoffs }, { "route4Amount", 35 }, { "lfo2Follow", 1 },
            { "cutoff1", 1500 }, { "res1", 0.3f }, { "filterEnv", 0 }, { "loudRelease", 350 }, { "delayMix", 0.25f }, { "reverbMix", 0.3f } } },
        { "Ping Of Glass", "Hyper Synth sequences", { { "osc1Model", table }, { "osc1Table", glass }, { "osc1Shape", 0.4f }, { "osc1Semi", 12 }, { "route3From", chance },
            { "route3To", shape1 }, { "route3Amount", 60 }, { "cutoff1", 9000 }, { "filterEnv", 0 }, { "loudDecay", 450 }, { "loudSustain", 0 }, { "loudRelease", 200 },
            { "delayMix", 0.45f }, { "delayFeedback", 0.6f }, { "reverbMix", 0.3f } } },
        { "Growing Steps", "Hyper Synth sequences", { { "osc1Model", classic }, { "osc2Model", classic }, { "sync", 1 }, { "osc2Semi", 12 }, { "osc2Level", 0.8f },
            { "osc1Level", 0.2f }, { "route3From", lfo3 }, { "route3To", pitch2 }, { "route3Amount", 30 }, { "lfo3Shape", sawShape }, { "lfo3Follow", whole },
            { "cutoff1", 3000 }, { "filterEnv", 20 }, { "filterDecay", 120 }, { "loudDecay", 500 }, { "loudSustain", 0.3f }, { "loudRelease", 120 }, { "mode", oneNote } } },

        { "Wormhole", "Hyper Synth effects", { { "osc1Model", cloud }, { "osc1Table", swarm }, { "osc1Shape", 0.7f }, { "noise", 0.3f }, { "type1", band1 },
            { "cutoff1", 800 }, { "res1", 0.5f }, { "filterEnv", 60 }, { "filterAttack", 5000 }, { "route3From", lfo2 }, { "route3To", pitch }, { "route3Amount", 12 },
            { "lfo2Rate", 0.15f }, { "loudAttack", 1500 }, { "loudRelease", 4000 }, { "chorusMode", flangerFx }, { "chorusMix", 0.6f }, { "reverbMix", 0.6f },
            { "reverbSize", 1 } } },
        { "Alien Radio", "Hyper Synth effects", { { "osc1Model", table }, { "osc1Table", fmTalk }, { "osc1Shape", 0.5f }, { "route3From", lfo3 }, { "route3To", pitch },
            { "route3Amount", 14 }, { "route4From", lfo3 }, { "route4To", shape1 }, { "route4Amount", 60 }, { "lfo3Shape", randomShape }, { "lfo3Rate", 9 },
            { "satType", bits }, { "saturation", 0.7f }, { "type1", band1 }, { "cutoff1", 1800 }, { "res1", 0.3f }, { "filterEnv", 0 }, { "delayMix", 0.3f } } },
        { "Falling Metal", "Hyper Synth effects", { { "osc1Model", classic }, { "osc2Model", classic }, { "ring", 1 }, { "osc1Level", 0 }, { "osc2Level", 0 },
            { "osc2Semi", 17 }, { "osc2Fine", 30 }, { "route3From", env3 }, { "route3To", pitch2 }, { "route3Amount", -24 }, { "env3Attack", 1 }, { "env3Decay", 3000 },
            { "env3Sustain", 0 }, { "cutoff1", 8000 }, { "filterEnv", 0 }, { "loudDecay", 3000 }, { "loudSustain", 0 }, { "loudRelease", 2500 }, { "reverbMix", 0.5f } } },
        { "Static Storm", "Hyper Synth effects", { { "osc1Level", 0 }, { "noise", 1 }, { "route3From", lfo3 }, { "route3To", noiseLevel }, { "route3Amount", -60 },
            { "lfo3Shape", randomShape }, { "lfo3Rate", 18 }, { "type1", high1 }, { "cutoff1", 1500 }, { "res1", 0.4f }, { "filterEnv", 0 }, { "route4From", lfo2 },
            { "route4To", cutoffs }, { "route4Amount", 40 }, { "lfo2Rate", 0.2f }, { "loudAttack", 300 }, { "loudRelease", 1200 }, { "reverbMix", 0.35f } } },
    };
    return sounds;
}

} // namespace ek
