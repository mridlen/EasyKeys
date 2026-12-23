#include "GrandPolyModule.h"
#include <complex>
#include <numeric>

namespace ek
{

static const char* const layerIds[] { "one", "two" };
static const char* const layerNames[] { "Layer I", "Layer II" };

GrandPolyModule::GrandPolyModule() : Module ({ "grand", "Grand Poly", "Two layers of voices that answer how you touch the keys", 0xffd9604f, true })
{
    const juce::StringArray octaves { "2 down", "1 down", "Same", "1 up", "2 up" };
    for (int l = 0; l < numLayers; ++l)
    {
        auto& p = layerParams[(size_t) l];
        const juce::String id = layerIds[l], name = juce::String (layerNames[l]) + " ";
        const auto two = l == 1;
        p.octave = &add (Param::choice (id + "Octave", name + "octave", octaves, 2));
        p.tune = &add (Param::linear (id + "Tune", name + "tune", -12.0f, 12.0f, two ? 0.08f : 0.0f, "st", 2));
        p.saw = &add (Param::toggle (id + "Saw", name + "saw", true));
        p.pulse = &add (Param::toggle (id + "Pulse", name + "pulse", false));
        p.width = &add (Param::percent (id + "Width", name + "pulse width", 0.5f));
        p.pwm = &add (Param::percent (id + "Pwm", name + "pulse width sweep", 0.0f));
        p.pwmRate = &add (Param::logarithmic (id + "PwmRate", name + "pulse width sweep speed", 0.05f, 20.0f, 0.8f, "Hz"));
        p.sine = &add (Param::percent (id + "Sine", name + "sine", 0.0f));
        p.noise = &add (Param::percent (id + "Noise", name + "noise", 0.0f));

        p.high = &add (Param::logarithmic (id + "High", name + "high-pass cutoff", 20.0f, 8000.0f, 20.0f, "Hz"));
        p.highRes = &add (Param::percent (id + "HighRes", name + "high-pass resonance", 0.0f));
        p.low = &add (Param::logarithmic (id + "Low", name + "low-pass cutoff", 20.0f, 18000.0f, 1500.0f, "Hz"));
        p.lowRes = &add (Param::percent (id + "LowRes", name + "low-pass resonance", 0.15f));

        p.start = &add (Param::percent (id + "Start", name + "filter envelope start", 0.0f));
        p.peak = &add (Param::percent (id + "Peak", name + "filter envelope attack level", 0.4f));
        p.attack = &add (Param::logarithmic (id + "Attack", name + "filter envelope attack", 1.0f, 10000.0f, 30.0f, "ms"));
        p.decay = &add (Param::logarithmic (id + "Decay", name + "filter envelope decay", 5.0f, 12000.0f, 800.0f, "ms"));
        p.release = &add (Param::logarithmic (id + "Release", name + "filter envelope release", 5.0f, 12000.0f, 400.0f, "ms"));

        p.loud[0] = &add (Param::logarithmic (id + "LoudAttack", name + "loudness attack", 1.0f, 10000.0f, 5.0f, "ms"));
        p.loud[1] = &add (Param::logarithmic (id + "LoudDecay", name + "loudness decay", 5.0f, 12000.0f, 800.0f, "ms"));
        p.loud[2] = &add (Param::percent (id + "LoudSustain", name + "loudness sustain", 1.0f));
        p.loud[3] = &add (Param::logarithmic (id + "LoudRelease", name + "loudness release", 5.0f, 12000.0f, 400.0f, "ms"));

        p.level = &add (Param::percent (id + "Level", name + "level", two ? 0.7f : 0.8f));
        p.touchBright = &add (Param::percent (id + "TouchBright", name + "brighter when struck harder", 0.3f));
        p.touchLevel = &add (Param::percent (id + "TouchLevel", name + "louder when struck harder", 0.3f));
    }

    ringDepth = &add (Param::percent ("ringDepth", "Ring modulator depth", 0.0f));
    ringSpeed = &add (Param::logarithmic ("ringSpeed", "Ring modulator speed", 1.0f, 2000.0f, 300.0f, "Hz"));
    ringKeys = &add (Param::toggle ("ringKeys", "Ring modulator follows the keys", false));
    ringAttack = &add (Param::logarithmic ("ringAttack", "Ring modulator attack", 1.0f, 10000.0f, 1.0f, "ms"));
    auto hold = Param::logarithmic ("ringDecay", "Ring modulator decay", 5.0f, 12000.0f, 12000.0f, "ms");
    hold.toText = [f = hold.toText] (float n) { return n >= 0.999f ? juce::String ("Hold") : f (n); };
    ringDecay = &add (std::move (hold));

    lfoShape = &add (Param::choice ("lfoShape", "LFO shape", { "Sine", "Triangle", "Saw down", "Saw up", "Square", "Random" }, 0));
    lfoRate = &add (Param::logarithmic ("lfoRate", "LFO speed", 0.05f, 30.0f, 5.5f, "Hz"));
    lfoFollow = &add (Param::choice ("lfoFollow", "LFO follows tempo", { "Off", "1/1", "1/2", "1/4", "1/4 triplet", "1/8", "1/8 triplet", "1/16", "1/16 triplet" }, 0));
    lfoDelay = &add (Param::linear ("lfoDelay", "LFO comes in after", 0.0f, 3000.0f, 0.0f, "ms"));
    lfoPitch = &add (Param::percent ("lfoPitch", "LFO to pitch (vibrato)", 0.0f));
    lfoFilter = &add (Param::percent ("lfoFilter", "LFO to the filters", 0.0f));
    lfoLevel = &add (Param::percent ("lfoLevel", "LFO to the level (tremolo)", 0.0f));
    wheelVibrato = &add (Param::percent ("wheelVibrato", "Mod wheel to vibrato", 0.5f));

    pressBright = &add (Param::percent ("pressBright", "Pressure brightens", 0.3f));
    pressLevel = &add (Param::percent ("pressLevel", "Pressure swells", 0.0f));
    pressVibrato = &add (Param::percent ("pressVibrato", "Pressure to vibrato", 0.3f));
    pressPitch = &add (Param::linear ("pressPitch", "Pressure bends", -2.0f, 2.0f, 0.0f, "st", 2));
    wheelPressure = &add (Param::toggle ("wheelPressure", "Mod wheel acts as pressure", false));

    auto r = Param::linear ("ribbon", "Ribbon", -1.0f, 1.0f, 0.0f, "", 2);
    r.bipolar = true;
    ribbon = &add (std::move (r));
    ribbonRange = &add (Param::linear ("ribbonRange", "Ribbon range", 1.0f, 24.0f, 12.0f, "st"));
    bendRange = &add (Param::linear ("bendRange", "Pitch wheel range", 1.0f, 12.0f, 2.0f, "st"));

    auto b = Param::linear ("brilliance", "Brilliance", -3.0f, 3.0f, 0.0f, "oct", 1);
    b.bipolar = true;
    brilliance = &add (std::move (b));
    auto s = Param::logarithmic ("glide", "Glide", 2.0f, 2500.0f, 2.0f, "ms");
    s.toText = [f = s.toText] (float n) { return n <= 0.0f ? juce::String ("Off") : f (n); };
    glide = &add (std::move (s));
    drift = &add (Param::percent ("drift", "Drift", 0.3f));
    width = &add (Param::percent ("width", "Width", 0.4f));
    volume = &add (Param::linear ("volume", "Volume", -24.0f, 12.0f, 0.0f, "dB", 1));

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

static float dampingOf (float resonance) { return 2.0f - 1.9f * juce::jlimit (0.0f, 1.0f, resonance); }

Graph GrandPolyModule::filterGraph (int l)
{
    const auto& p = layerParams[(size_t) l];
    Graph g;
    g.type = Graph::Type::curve;
    g.curve = [&p] (float x)
    {
        const auto hz = 20.0f * std::pow (900.0f, x);
        const std::complex<float> lo (0.0f, hz / p.low->natural()), hi (0.0f, hz / p.high->natural());
        const auto h = 1.0f / (lo * lo + dampingOf (p.lowRes->get()) * lo + 1.0f) * (hi * hi) / (hi * hi + dampingOf (p.highRes->get()) * hi + 1.0f);
        return juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (std::abs (h), -60.0f) + 36.0f) / 60.0f);
    };
    g.dragX = p.low->spec.id;
    g.dragY = p.lowRes->spec.id;
    g.watched = { p.low->spec.id, p.lowRes->spec.id, p.high->spec.id, p.highRes->spec.id };
    return g;
}

Graph GrandPolyModule::sweepGraph (int l)
{
    const auto& p = layerParams[(size_t) l];
    Graph g;
    g.type = Graph::Type::picture;
    g.picture = [&p, accent = juce::Colour (info.accent)] (juce::Graphics& to, juce::Rectangle<float> r)
    {
        // Each stage as wide as its time, on a scale of decades; held in the middle, then let go
        const auto span = [&r] (Param* t) { return r.getWidth() * 0.27f * juce::jlimit (0.05f, 1.0f, std::log10 (t->natural()) / 4.1f); };
        const auto y = [&r] (float level) { return r.getBottom() - level * r.getHeight(); };
        const auto a = span (p.attack), d = span (p.decay), rel = span (p.release);
        const auto start = p.start->get(), peak = p.peak->get();
        juce::Path path;
        path.startNewSubPath (r.getX(), y (start));
        path.lineTo (r.getX() + a, y (peak));
        for (int i = 1; i <= 16; ++i) path.lineTo (r.getX() + a + d * (float) i / 16.0f, y (peak * std::exp (-3.0f * (float) i / 16.0f)));
        const auto letGo = r.getRight() - rel;
        path.lineTo (letGo, y (peak * std::exp (-3.0f)));
        for (int i = 1; i <= 16; ++i) path.lineTo (letGo + rel * (float) i / 16.0f, y (start + (peak * std::exp (-3.0f) - start) * std::exp (-3.0f * (float) i / 16.0f)));
        to.setColour (accent.withAlpha (0.25f));
        to.drawHorizontalLine ((int) y (0.0f), r.getX(), r.getRight());
        to.setColour (accent);
        to.strokePath (path, juce::PathStrokeType (2.0f));
    };
    g.watched = { p.start->spec.id, p.peak->spec.id, p.attack->spec.id, p.decay->spec.id, p.release->spec.id };
    return g;
}

std::vector<std::vector<Section>> GrandPolyModule::layerPage (int l)
{
    const juce::String id = layerIds[l];
    Graph loudness;
    loudness.type = Graph::Type::envelope;
    loudness.adsr = { id + "LoudAttack", id + "LoudDecay", id + "LoudSustain", id + "LoudRelease" };
    loudness.watched = loudness.adsr;
    return {
        { { "Oscillator", 2.0f, { { { id + "Octave", "" }, { id + "Saw", "Saw" }, { id + "Pulse", "Pulse" } }, {},
                                  { { id + "Tune", "Tune" }, { id + "Width", "Pulse width" }, { id + "Pwm", "Sweep" }, { id + "PwmRate", "Speed" },
                                    { id + "Sine", "Sine" }, { id + "Noise", "Noise" } } } },
          { "Touch: struck harder", 1.0f, { {}, {}, { { id + "TouchBright", "Brighter" }, { id + "TouchLevel", "Louder" }, { id + "Level", "Level" } } } } },
        { { "Filters: high-pass, then low-pass", 1.0f,
            { { { id + "High", "High-pass" }, { id + "HighRes", "Resonance" }, { id + "Low", "Low-pass" }, { id + "LowRes", "Resonance" } } }, filterGraph (l) },
          { "Filter envelope: start, attack level, back to the cutoff", 1.2f,
            { { { id + "Start", "Start" }, { id + "Peak", "Attack level" }, { id + "Attack", "Attack" }, { id + "Decay", "Decay" }, { id + "Release", "Release" } } }, sweepGraph (l) },
          { "Loudness envelope", 1.0f, { { { id + "LoudAttack", "Attack" }, { id + "LoudDecay", "Decay" }, { id + "LoudSustain", "Sustain" }, { id + "LoudRelease", "Release" } } }, loudness } }
    };
}

std::vector<Page> GrandPolyModule::panel()
{
    Graph strip;
    strip.type = Graph::Type::picture;
    strip.picture = [this] (juce::Graphics& g, juce::Rectangle<float> r)
    {
        const auto accent = juce::Colour (info.accent);
        g.setColour (accent.withAlpha (0.15f));
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (accent.withAlpha (0.4f));
        g.drawVerticalLine ((int) r.getCentreX(), r.getY(), r.getBottom());
        const auto x = r.getX() + ribbon->get() * r.getWidth();
        g.setColour (accent);
        g.fillRoundedRectangle (x - 4.0f, r.getY(), 8.0f, r.getHeight(), 4.0f);
        g.setColour (accent.withAlpha (0.7f));
        g.drawText ("Touch anywhere and slide: it bends from there", r.reduced (10.0f).withWidth (r.getWidth() * 0.45f), juce::Justification::bottomLeft);
    };
    strip.dragX = "ribbon";
    strip.springsBack = true;
    strip.watched = { "ribbon" };
    return {
        { layerNames[0], layerPage (0) },
        { layerNames[1], layerPage (1) },
        { "Touch and ribbon", {
            { { "Pressure: pressing into the keys, or the mod wheel standing in", 1.0f,
                { { { "wheelPressure", "Wheel acts as pressure" } }, { { "pressBright", "Brighter" }, { "pressLevel", "Swell" }, { "pressVibrato", "Vibrato" }, { "pressPitch", "Bend" } } } },
              { "Ribbon", 1.4f, { { { "ribbonRange", "Range" }, { "bendRange", "Pitch wheel" } } }, strip } },
            { { "LFO", 1.4f, { { { "lfoShape", "" }, { "lfoFollow", "Tempo" } },
                               { { "lfoRate", "Speed" }, { "lfoDelay", "Comes in" }, { "lfoPitch", "Vibrato" }, { "lfoFilter", "Filters" }, { "lfoLevel", "Tremolo" }, { "wheelVibrato", "Wheel" } } } },
              { "Ring modulator", 1.0f, { { { "ringKeys", "Follows the keys" } }, { { "ringDepth", "Depth" }, { "ringSpeed", "Speed" }, { "ringAttack", "Attack" }, { "ringDecay", "Decay" } } } },
              { "Voices", 1.3f, { {}, { { "brilliance", "Brilliance" }, { "glide", "Glide" }, { "drift", "Drift" }, { "width", "Width" }, { "volume", "Volume" } } } } } } }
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

float GrandPolyModule::Contour::next (bool gate)
{
    if (! gate) { rising = false; level -= level * release; }
    else if (rising)
    {
        level += (1.3f - level) * attack;
        if (level >= 1.0f) { level = 1.0f; rising = false; }
    }
    else level += (sustain - level) * decay;
    return level;
}

float GrandPolyModule::Sweep::next (bool gate)
{
    if (! gate) stage = 2;
    if (stage == 0)
    {
        const auto up = peak >= start;
        level += up ? rise : -rise;
        if (up ? level >= peak : level <= peak) { level = peak; stage = 1; }
    }
    else if (stage == 1) level -= level * fall;
    else level += (start - level) * back;
    return level;
}

void GrandPolyModule::Filter::tune (float g, float damping) noexcept
{
    k = damping;
    a1 = 1.0f / (1.0f + g * (g + k));
    a2 = g * a1;
    a3 = g * a2;
}

float GrandPolyModule::Filter::run (float x, bool high) noexcept
{
    const auto v3 = x - s2;
    const auto v1 = a1 * s1 + a2 * v3;
    const auto v2 = s2 + a2 * s1 + a3 * v3;
    s1 = 2.0f * v1 - s1;
    s2 = 2.0f * v2 - s2;
    return high ? x - k * v1 - v2 : v2;
}

float GrandPolyModule::random()
{
    seed = seed * 1664525u + 1013904223u;
    return (float) (juce::int32) seed * 4.6566129e-10f;
}

double GrandPolyModule::lfoBeats() const
{
    static constexpr double beats[] { 0.0, 4.0, 2.0, 1.0, 2.0 / 3.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0 };
    return beats[juce::jlimit (0, 8, lfoFollow->choiceIndex())];
}

//==============================================================================
void GrandPolyModule::prepareToPlay (double sr, int)
{
    rate = 2.0f * (float) sr;
    bend = wheel = channelPressure = 0.0f;
    pedal = false;
    fresh = true;
    seed = 7; // the same voices every time, so a sound is the same each time it is played
    for (auto& v : voices)
    {
        v = {};
        for (auto& y : v.layers)
        {
            y.pitchDrift = random();
            y.cutoffDrift = random();
            y.phase = 0.5f + 0.5f * random();
            y.sweepPhase = 0.5f + 0.5f * random();
        }
    }
    reset();
}

void GrandPolyModule::reset()
{
    numHeld = 0;
    for (auto& v : voices) rest (v);
    for (auto& h : history) h.fill (0.0f);
    dc.fill (0.0f);
    quiet = 1 << 20;
}

void GrandPolyModule::rest (Voice& v)
{
    v.gate = v.sounding = false;
    v.ring.level = 0.0f;
    for (auto& y : v.layers)
    {
        y.loud.level = 0.0f;
        y.sweep.level = 0.0f;
        y.sweep.stage = 2;
        y.high.s1 = y.high.s2 = y.low.s1 = y.low.s2 = 0.0f;
    }
}

void GrandPolyModule::playKey (int key, int strength)
{
    // The same key again, else a resting voice, else the one that was let go or struck first
    auto* best = &voices[0];
    const auto rank = [key] (const Voice& v) { return v.sounding && v.key == key ? 0 : ! v.sounding ? 1 : ! v.gate ? 2 : 3; };
    for (auto& v : voices)
        if (const auto a = rank (v), b = rank (*best); a < b || (a == b && v.age < best->age)) best = &v;

    auto& v = *best;
    const auto noGlide = glide->natural() <= 2.0f;
    v.key = key;
    v.goal = (float) key;
    if (noGlide) v.note = v.goal; // otherwise each voice glides from where it was
    v.velocity = (float) strength / 127.0f;
    v.pressure = 0.0f;
    if (! v.sounding) { v.squeeze = 0.0f; v.since = 0.0f; }
    for (auto& y : v.layers) { y.loud.rising = true; y.sweep.strike(); }
    v.ring.rising = true;
    v.gate = v.sounding = true;
    v.age = ++strikes;
}

void GrandPolyModule::releaseUnheld()
{
    for (auto& v : voices)
        if (v.gate && std::none_of (held.begin(), held.begin() + numHeld, [&] (const Held& h) { return h.key == v.key; })) v.gate = false;
}

void GrandPolyModule::handle (const juce::MidiMessage& m)
{
    const auto drop = [this] (auto gone)
    {
        const auto end = std::remove_if (held.begin(), held.begin() + numHeld, gone);
        numHeld = (int) (end - held.begin());
    };
    if (m.isNoteOn())
    {
        drop ([&] (const Held& h) { return h.key == m.getNoteNumber(); });
        if (numHeld == (int) held.size()) drop ([first = held[0].key] (const Held& h) { return h.key == first; });
        held[(size_t) numHeld++] = { m.getNoteNumber(), true };
        playKey (m.getNoteNumber(), m.getVelocity());
        releaseUnheld();
    }
    else if (m.isNoteOff())
    {
        if (pedal) { for (auto& h : held) if (h.key == m.getNoteNumber()) h.down = false; return; }
        drop ([&] (const Held& h) { return h.key == m.getNoteNumber(); });
        releaseUnheld();
    }
    else if (m.isSustainPedalOn()) pedal = true;
    else if (m.isSustainPedalOff())
    {
        pedal = false;
        drop ([] (const Held& h) { return ! h.down; });
        releaseUnheld();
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

void GrandPolyModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const auto total = buffer.getNumSamples();
    float* out[] { buffer.getWritePointer (0), buffer.getWritePointer (1) };

    // Knobs that glide, so that turning them never clicks: two for all, then six for each layer
    enum { brillianceAt, ribbonAt, layerAt };
    enum { lowAt, highAt, lowResAt, highResAt, levelAt, tuneAt, perLayer };
    std::array<float, numKnobs> set {};
    set[brillianceAt] = brilliance->natural();
    set[ribbonAt] = ribbon->natural() * ribbonRange->natural();
    for (int l = 0; l < numLayers; ++l)
    {
        const auto& p = layerParams[(size_t) l];
        auto* to = set.data() + layerAt + perLayer * l;
        to[lowAt] = std::log2 (p.low->natural());
        to[highAt] = std::log2 (p.high->natural());
        to[lowResAt] = p.lowRes->get();
        to[highResAt] = p.highRes->get();
        to[levelAt] = p.level->get();
        to[tuneAt] = p.tune->natural();
    }
    if (std::exchange (fresh, false)) now = set;

    const auto stepOf = [this] (float ms) { return 1.0f - std::exp (-1.0f / (juce::jmax (0.1f, ms) * 0.001f * rate)); };
    const auto holds = ringDecay->get() >= 0.999f;
    for (auto& v : voices)
    {
        for (int l = 0; l < numLayers; ++l)
        {
            const auto& p = layerParams[(size_t) l];
            auto& y = v.layers[(size_t) l];
            y.loud.attack = stepOf (p.loud[0]->natural() / 1.466f); // it aims beyond the top, and gets there in the time shown
            y.loud.decay = stepOf (p.loud[1]->natural() / 3.0f);
            y.loud.sustain = p.loud[2]->get();
            y.loud.release = stepOf (p.loud[3]->natural() / 4.6f);
            y.sweep.start = p.start->get();
            y.sweep.peak = p.peak->get();
            y.sweep.rise = juce::jmax (1.0e-6f, std::abs (y.sweep.peak - y.sweep.start) / (p.attack->natural() * 0.001f * rate));
            y.sweep.fall = stepOf (p.decay->natural() / 3.0f);
            y.sweep.back = stepOf (p.release->natural() / 3.0f);
        }
        v.ring.attack = stepOf (ringAttack->natural() / 1.466f);
        v.ring.decay = holds ? 0.0f : stepOf (ringDecay->natural() / 3.0f);
        v.ring.sustain = holds ? 1.0f : 0.0f;
        v.ring.release = v.ring.decay;
    }

    struct Setup { int octave; bool saw, pulse; float width, pwm, pwmStep, sine, noise, touchBright, touchLevel; };
    std::array<Setup, numLayers> layer {};
    for (int l = 0; l < numLayers; ++l)
    {
        const auto& p = layerParams[(size_t) l];
        layer[(size_t) l] = { 12 * (p.octave->choiceIndex() - 2), p.saw->isOn(), p.pulse->isOn(), p.width->get(), p.pwm->get(), p.pwmRate->natural() / rate,
                              p.sine->get(), p.noise->get(), p.touchBright->get(), p.touchLevel->get() };
    }

    const auto pi = juce::MathConstants<float>::pi, twoPi = 2.0f * pi;
    const auto knob = stepOf (12.0f), squeezeEase = stepOf (25.0f), lfoEase = stepOf (1.5f);
    const auto slide = glide->natural() <= 2.0f ? 1.0f : stepOf (glide->natural() / 3.0f);
    const auto loud = 0.25f * juce::Decibels::decibelsToGain (volume->natural());
    const auto blockDc = 1.0f - std::exp (-2.0f * pi * 8.0f / rate);
    const auto shape = lfoShape->choiceIndex();
    const auto delay = lfoDelay->natural() * 0.001f;
    const auto vibratoBase = lfoPitch->get() * lfoPitch->get();
    const auto byWheel = wheelPressure->isOn();
    const auto wheelDepth = byWheel ? 0.0f : wheelVibrato->get() * wheelVibrato->get();
    const auto pressDepth = pressVibrato->get() * pressVibrato->get();
    const auto toFilters = lfoFilter->get() * 2.0f, tremolo = lfoLevel->get() * 0.5f;
    const auto bright = pressBright->get() * 3.0f, swell = pressLevel->get() * 0.85f, pressBend = pressPitch->natural();
    const auto semis = bendRange->natural();
    const auto ringDeep = ringDepth->get(), ringHz = ringSpeed->natural();
    const auto ringByKey = ringKeys->isOn();
    const auto age = drift->get(), widthNow = width->get();

    // Following the tempo, the LFO is pulled gently into place on the song's beat
    const auto sr = (double) rate;
    const auto beats = lfoBeats(), tempo = juce::jmax (1.0, clock.tempo.load (std::memory_order_relaxed));
    const auto beat = clock.beat.load (std::memory_order_relaxed);
    const auto lfoStep = beats > 0.0 ? tempo / 60.0 / beats / sr : (double) lfoRate->natural() / sr;
    const auto beatStep = tempo / 60.0 / sr;
    const auto locked = beats > 0.0 && beat >= 0.0;

    auto event = midi.begin();
    for (int i = 0; i < total; ++i)
    {
        for (; event != midi.end() && (*event).samplePosition <= i; ++event) handle ((*event).getMessage());

        auto any = false;
        for (auto& v : voices)
        {
            if (v.sounding && ! v.gate && v.layers[0].loud.level < 1.0e-5f && v.layers[1].loud.level < 1.0e-5f) rest (v);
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
            const auto before = lfoTurn;
            lfoTurn += lfoStep;
            if (locked)
            {
                auto off = std::fmod ((beat + (2 * i + twice) * beatStep) / beats, 1.0) - lfoTurn;
                off -= std::round (off);
                lfoTurn += off * 0.001;
            }
            if (lfoTurn >= 1.0 || lfoTurn < before - 0.5) lfoHeld = random(); // a new random step each time round
            lfoTurn -= std::floor (lfoTurn);
            const auto t = (float) lfoTurn;
            const float shapes[] { std::sin (twoPi * t), 1.0f - 4.0f * std::abs (t - 0.5f), 1.0f - 2.0f * t, 2.0f * t - 1.0f, t < 0.5f ? 1.0f : -1.0f, lfoHeld };
            lfoSmooth += (shapes[juce::jlimit (0, 5, shape)] - lfoSmooth) * lfoEase;
            const auto lfo = lfoSmooth;
            const auto retune = (tick++ & 3) == 0;

            for (int n = 0; n < numVoices; ++n)
            {
                auto& v = voices[(size_t) n];
                if (! v.sounding) continue;
                v.note += (v.goal - v.note) * slide;
                v.since += 1.0f / rate;
                const auto fade = delay <= 0.001f ? 1.0f : juce::jmin (1.0f, v.since / delay);
                v.squeeze += (juce::jmax (channelPressure, v.pressure, byWheel ? wheel : 0.0f) - v.squeeze) * squeezeEase;
                const auto vibrato = (vibratoBase + wheel * wheelDepth + v.squeeze * pressDepth) * lfo * fade;
                const auto pitch = v.note + bend * semis + now[ribbonAt] + pressBend * v.squeeze + vibrato;

                // The ring modulator: a sine that the whole voice is multiplied by, as deeply as its envelope says
                v.ringPhase += (ringByKey ? 440.0f * std::exp2 ((pitch - 69.0f) / 12.0f) * ringHz / 261.63f : ringHz) / rate;
                v.ringPhase -= std::floor (v.ringPhase);
                const auto ringNow = ringDeep * v.ring.next (v.gate);
                const auto ring = 1.0f - ringNow + ringNow * std::sin (twoPi * v.ringPhase);

                const auto gain = (1.0f - swell * (1.0f - v.squeeze)) * (1.0f - tremolo * (1.0f + lfo) * fade) * ring;
                const auto shared = now[brillianceAt] + bright * v.squeeze + toFilters * lfo * fade + 0.5f * (pitch - 60.0f) / 12.0f;

                for (int l = 0; l < numLayers; ++l)
                {
                    auto& y = v.layers[(size_t) l];
                    const auto& q = layer[(size_t) l];
                    const auto* k = now.data() + layerAt + perLayer * l;
                    const auto sweep = y.sweep.next (v.gate);
                    const auto level = y.loud.next (v.gate);

                    const auto hz = 440.0f * std::exp2 ((pitch + (float) q.octave + k[tuneAt] + age * 0.1f * y.pitchDrift - 69.0f) / 12.0f);
                    const auto step = juce::jlimit (1.0e-7f, 0.25f, hz / rate);
                    y.phase += step;
                    if (y.phase >= 1.0f) y.phase -= 1.0f;
                    y.sweepPhase += q.pwmStep;
                    if (y.sweepPhase >= 1.0f) y.sweepPhase -= 1.0f;
                    auto x = 0.0f;
                    if (q.saw) x += saw (y.phase, step);
                    if (q.pulse) x += pulse (y.phase, juce::jlimit (0.05f, 0.95f, q.width + 0.45f * q.pwm * std::sin (twoPi * y.sweepPhase)), step);
                    if (q.sine > 0.0f) x += q.sine * std::sin (twoPi * y.phase);
                    if (q.noise > 0.0f) x += q.noise * random();

                    if (retune)
                    {
                        const auto octaves = shared + q.touchBright * (v.velocity - 0.7f) * 4.0f + age * 0.3f * y.cutoffDrift;
                        const auto gOf = [&] (float oct) { return std::tan (pi * juce::jlimit (10.0f, 0.45f * rate, std::exp2 (oct)) / rate); };
                        y.low.tune (gOf (k[lowAt] + octaves + 7.0f * sweep), dampingOf (k[lowResAt]));
                        y.high.tune (gOf (k[highAt] + octaves + 3.5f * sweep), dampingOf (k[highResAt]));
                    }
                    const auto filtered = y.low.run (std::tanh (0.7f * y.high.run (x, true)), false) * (0.4f + 0.3f * y.low.k); // as loud, resonant or not

                    const auto heard = filtered * level * k[levelAt] * (1.0f - q.touchLevel * (1.0f - v.velocity)) * gain;
                    const auto place = (l == 0 ? -0.8f : 0.8f) + 0.2f * ((float) n / 3.5f - 1.0f);
                    const auto angle = pi * 0.25f * (1.0f + widthNow * place);
                    sums[0][twice] += heard * 1.41421356f * std::cos (angle);
                    sums[1][twice] += heard * 1.41421356f * std::sin (angle);
                }
            }
        }

        at = (at + 2) & 63;
        for (size_t ch = 0; ch < 2; ++ch)
        {
            auto& h = history[ch];
            h[(size_t) ((at - 1) & 63)] = sums[ch][0];
            h[(size_t) at] = sums[ch][1];
            float sum = 0.0f;
            for (int tap = 0; tap < taps; ++tap) sum += kernel[(size_t) tap] * h[(size_t) ((at - tap) & 63)];
            dc[ch] += (sum - dc[ch]) * blockDc;
            out[ch][i] = (sum - dc[ch]) * loud;
        }
    }
    for (; event != midi.end(); ++event) handle ((*event).getMessage());
}

//==============================================================================
const std::vector<GrandPolySound>& grandPolySounds()
{
    enum { twoDown, oneDown, same, oneUp, twoUp };
    enum { sine, triangle, sawDown, sawUp, square, randomShape };
    static const std::vector<GrandPolySound> sounds {
        // Brass
        { "Rain Brass", "Grand Poly brass", { { "oneLow", 500 }, { "oneStart", 0.1f }, { "onePeak", 0.55f }, { "oneAttack", 180 }, { "oneDecay", 1500 }, { "oneLoudAttack", 60 },
            { "oneLoudRelease", 900 }, { "twoTune", 0.12f }, { "twoLow", 700 }, { "twoPeak", 0.45f }, { "twoAttack", 250 }, { "twoDecay", 2000 }, { "twoLoudAttack", 90 },
            { "twoLoudRelease", 1200 }, { "pressBright", 0.5f }, { "pressVibrato", 0.4f }, { "lfoDelay", 600 }, { "lfoPitch", 0.2f }, { "volume", 2 } } },
        { "Night Brass", "Grand Poly brass", { { "oneLow", 350 }, { "oneLowRes", 0.3f }, { "onePeak", 0.6f }, { "oneAttack", 300 }, { "oneDecay", 2500 }, { "oneLoudAttack", 120 },
            { "oneLoudRelease", 1800 }, { "twoOctave", oneDown }, { "twoTune", 0.06f }, { "twoLow", 400 }, { "twoPeak", 0.5f }, { "twoAttack", 400 }, { "twoDecay", 3000 },
            { "twoLoudAttack", 150 }, { "twoLoudRelease", 2000 }, { "pressBright", 0.6f }, { "pressVibrato", 0.5f }, { "lfoPitch", 0.15f }, { "lfoDelay", 900 }, { "width", 0.6f },
            { "volume", 3 } } },
        { "Bright Fanfare", "Grand Poly brass", { { "oneLow", 900 }, { "onePeak", 0.5f }, { "oneAttack", 40 }, { "oneDecay", 700 }, { "oneLoudAttack", 15 }, { "twoOctave", oneUp },
            { "twoTune", 0.05f }, { "twoLevel", 0.45f }, { "twoLow", 1200 }, { "twoPeak", 0.45f }, { "twoAttack", 50 }, { "twoDecay", 600 }, { "twoLoudAttack", 20 },
            { "oneTouchBright", 0.6f }, { "twoTouchBright", 0.6f }, { "volume", 1 } } },
        { "Swell Brass", "Grand Poly brass", { { "oneLow", 600 }, { "onePeak", 0.3f }, { "oneAttack", 400 }, { "oneLoudAttack", 40 }, { "twoTune", 0.1f }, { "twoLow", 800 },
            { "twoPeak", 0.3f }, { "twoAttack", 500 }, { "twoLoudAttack", 60 }, { "pressBright", 0.7f }, { "pressLevel", 0.6f }, { "pressVibrato", 0.3f }, { "wheelPressure", 1 },
            { "volume", 3 } } },

        // Strings and pads
        { "Grand Strings", "Grand Poly pads", { { "oneSaw", 0 }, { "onePulse", 1 }, { "oneWidth", 0.35f }, { "onePwm", 0.5f }, { "onePwmRate", 0.6f }, { "oneLow", 2400 },
            { "oneHigh", 180 }, { "onePeak", 0.1f }, { "oneLoudAttack", 400 }, { "oneLoudRelease", 1500 }, { "twoTune", 0.14f }, { "twoLow", 3000 }, { "twoHigh", 250 },
            { "twoPeak", 0.1f }, { "twoLoudAttack", 500 }, { "twoLoudRelease", 1800 }, { "lfoPitch", 0.15f }, { "lfoDelay", 400 }, { "width", 0.8f }, { "drift", 0.45f } } },
        { "Velvet Pad", "Grand Poly pads", { { "oneSaw", 0 }, { "onePulse", 1 }, { "onePwm", 0.6f }, { "onePwmRate", 0.4f }, { "oneLow", 1100 }, { "onePeak", 0.15f },
            { "oneAttack", 1500 }, { "oneLoudAttack", 900 }, { "oneLoudRelease", 2500 }, { "twoOctave", oneUp }, { "twoSaw", 0 }, { "twoSine", 0.8f }, { "twoLevel", 0.35f },
            { "twoLoudAttack", 1200 }, { "twoLoudRelease", 3000 }, { "width", 0.8f }, { "volume", 3 } } },
        { "Long Horizon", "Grand Poly pads", { { "oneLow", 300 }, { "oneLowRes", 0.35f }, { "oneStart", 0 }, { "onePeak", 0.6f }, { "oneAttack", 4000 }, { "oneDecay", 8000 },
            { "oneLoudAttack", 1500 }, { "oneLoudRelease", 4000 }, { "twoTune", -0.1f }, { "twoLow", 350 }, { "twoPeak", 0.55f }, { "twoAttack", 5000 }, { "twoDecay", 9000 },
            { "twoLoudAttack", 1800 }, { "twoLoudRelease", 4000 }, { "width", 0.9f }, { "drift", 0.5f }, { "volume", 2 } } },
        { "Choir Of Glass", "Grand Poly pads", { { "oneSaw", 0 }, { "onePulse", 1 }, { "oneWidth", 0.2f }, { "oneLow", 1800 }, { "oneLowRes", 0.5f }, { "oneHigh", 400 },
            { "oneHighRes", 0.4f }, { "onePeak", 0.1f }, { "oneLoudAttack", 600 }, { "oneLoudRelease", 2500 }, { "twoOctave", oneUp }, { "twoSaw", 0 }, { "twoSine", 1 },
            { "twoNoise", 0.1f }, { "twoLow", 5000 }, { "twoLevel", 0.4f }, { "twoLoudAttack", 800 }, { "twoLoudRelease", 2500 }, { "lfoPitch", 0.12f }, { "width", 0.8f },
            { "volume", 3 } } },
        { "Dark Cloud", "Grand Poly pads", { { "oneOctave", oneDown }, { "oneLow", 250 }, { "oneLowRes", 0.25f }, { "onePeak", 0.3f }, { "oneAttack", 2000 }, { "oneLoudAttack", 1200 },
            { "oneLoudRelease", 3500 }, { "twoSaw", 0 }, { "twoPulse", 1 }, { "twoPwm", 0.7f }, { "twoPwmRate", 0.2f }, { "twoLow", 600 }, { "twoLoudAttack", 1500 },
            { "twoLoudRelease", 3500 }, { "lfoFilter", 0.15f }, { "lfoRate", 0.15f }, { "width", 0.9f }, { "volume", 3 } } },

        // Leads
        { "Ribbon Lead", "Grand Poly leads", { { "oneLow", 2200 }, { "oneLowRes", 0.3f }, { "onePeak", 0.3f }, { "oneDecay", 600 }, { "twoLevel", 0 }, { "glide", 60 },
            { "pressVibrato", 0.6f }, { "pressBright", 0.5f }, { "lfoDelay", 300 }, { "lfoPitch", 0.2f }, { "ribbonRange", 12 }, { "volume", -2 } } },
        { "Crying Lead", "Grand Poly leads", { { "oneSaw", 0 }, { "onePulse", 1 }, { "oneWidth", 0.3f }, { "oneLow", 1400 }, { "oneLowRes", 0.45f }, { "onePeak", 0.4f },
            { "oneAttack", 120 }, { "twoTune", 0.08f }, { "twoLow", 1800 }, { "pressPitch", 1 }, { "pressVibrato", 0.5f }, { "pressBright", 0.5f }, { "glide", 90 },
            { "volume", -1 } } },
        { "Twin Lead", "Grand Poly leads", { { "oneLow", 3000 }, { "onePeak", 0.2f }, { "twoOctave", oneUp }, { "twoSaw", 0 }, { "twoPulse", 1 }, { "twoWidth", 0.25f },
            { "twoLow", 3500 }, { "twoLevel", 0.5f }, { "lfoPitch", 0.2f }, { "lfoDelay", 500 }, { "glide", 40 }, { "volume", -3 } } },

        // Keys
        { "Grand Keys", "Grand Poly keys", { { "oneLow", 800 }, { "onePeak", 0.55f }, { "oneAttack", 2 }, { "oneDecay", 900 }, { "oneLoudDecay", 2500 }, { "oneLoudSustain", 0.1f },
            { "oneLoudRelease", 500 }, { "twoOctave", oneUp }, { "twoSaw", 0 }, { "twoSine", 1 }, { "twoLevel", 0.4f }, { "twoLoudDecay", 1200 }, { "twoLoudSustain", 0 },
            { "twoLoudRelease", 400 }, { "oneTouchBright", 0.5f }, { "oneTouchLevel", 0.5f }, { "twoTouchLevel", 0.6f }, { "volume", 5 } } },
        { "Layered Keys", "Grand Poly keys", { { "oneSaw", 0 }, { "onePulse", 1 }, { "oneWidth", 0.2f }, { "oneLow", 1500 }, { "onePeak", 0.4f }, { "oneAttack", 1 },
            { "oneDecay", 500 }, { "oneLoudDecay", 3000 }, { "oneLoudSustain", 0 }, { "oneLoudRelease", 300 }, { "twoTune", 0.1f }, { "twoLow", 1200 }, { "twoPeak", 0.3f },
            { "twoAttack", 1 }, { "twoDecay", 700 }, { "twoLoudDecay", 3500 }, { "twoLoudSustain", 0 }, { "twoLoudRelease", 300 }, { "oneTouchBright", 0.6f },
            { "twoTouchBright", 0.6f }, { "volume", 5 } } },
        { "Soft Clav", "Grand Poly keys", { { "oneSaw", 0 }, { "onePulse", 1 }, { "oneWidth", 0.15f }, { "oneLow", 600 }, { "oneLowRes", 0.4f }, { "oneHigh", 150 },
            { "onePeak", 0.6f }, { "oneAttack", 1 }, { "oneDecay", 200 }, { "oneLoudDecay", 800 }, { "oneLoudSustain", 0.3f }, { "oneLoudRelease", 100 }, { "twoLevel", 0 },
            { "oneTouchBright", 0.7f }, { "volume", 10 } } },
        { "Harp Strings", "Grand Poly keys", { { "oneLow", 700 }, { "onePeak", 0.5f }, { "oneAttack", 1 }, { "oneDecay", 350 }, { "oneLoudDecay", 2500 }, { "oneLoudSustain", 0 },
            { "oneLoudRelease", 1500 }, { "twoOctave", oneUp }, { "twoSaw", 0 }, { "twoSine", 1 }, { "twoLevel", 0.3f }, { "twoLoudDecay", 1500 }, { "twoLoudSustain", 0 },
            { "twoLoudRelease", 1200 }, { "width", 0.7f }, { "volume", 7 } } },

        // Bells, made by the ring modulator
        { "Ring Bells", "Grand Poly bells", { { "oneSaw", 0 }, { "oneSine", 1 }, { "oneLow", 8000 }, { "onePeak", 0 }, { "oneLoudAttack", 1 }, { "oneLoudDecay", 3000 },
            { "oneLoudSustain", 0 }, { "oneLoudRelease", 2000 }, { "twoLevel", 0 }, { "ringDepth", 1 }, { "ringKeys", 1 }, { "ringSpeed", 733 }, { "width", 0.5f },
            { "volume", 6 } } },
        { "Temple Bell", "Grand Poly bells", { { "oneSaw", 0 }, { "oneSine", 1 }, { "oneLow", 6000 }, { "onePeak", 0 }, { "oneLoudAttack", 1 }, { "oneLoudDecay", 6000 },
            { "oneLoudSustain", 0 }, { "oneLoudRelease", 3500 }, { "twoOctave", oneDown }, { "twoSaw", 0 }, { "twoSine", 1 }, { "twoLevel", 0.5f }, { "twoLoudAttack", 1 },
            { "twoLoudDecay", 8000 }, { "twoLoudSustain", 0 }, { "twoLoudRelease", 4000 }, { "ringDepth", 0.8f }, { "ringKeys", 1 }, { "ringSpeed", 925 }, { "ringDecay", 2500 },
            { "width", 0.6f }, { "volume", 6 } } },
        { "Glass Chimes", "Grand Poly bells", { { "oneOctave", oneUp }, { "oneSaw", 0 }, { "oneSine", 1 }, { "oneLow", 9000 }, { "onePeak", 0 }, { "oneLoudAttack", 1 },
            { "oneLoudDecay", 1800 }, { "oneLoudSustain", 0 }, { "oneLoudRelease", 1500 }, { "twoLevel", 0 }, { "ringDepth", 0.7f }, { "ringKeys", 1 }, { "ringSpeed", 1100 },
            { "width", 0.6f }, { "volume", 8 } } },

        // Basses
        { "Grand Bass", "Grand Poly basses", { { "oneOctave", oneDown }, { "oneLow", 300 }, { "oneLowRes", 0.3f }, { "onePeak", 0.5f }, { "oneAttack", 1 }, { "oneDecay", 300 },
            { "oneLoudRelease", 120 }, { "twoOctave", oneDown }, { "twoSaw", 0 }, { "twoPulse", 1 }, { "twoTune", 0.05f }, { "twoLow", 250 }, { "twoPeak", 0.4f },
            { "twoAttack", 1 }, { "twoDecay", 250 }, { "twoLoudRelease", 120 }, { "width", 0.15f }, { "volume", 2 } } },
        { "Sub Pluck", "Grand Poly basses", { { "oneOctave", oneDown }, { "oneLow", 200 }, { "oneLowRes", 0.45f }, { "onePeak", 0.6f }, { "oneAttack", 1 }, { "oneDecay", 180 },
            { "oneLoudDecay", 700 }, { "oneLoudSustain", 0.4f }, { "oneLoudRelease", 90 }, { "twoOctave", twoDown }, { "twoSaw", 0 }, { "twoSine", 1 }, { "twoLevel", 0.6f },
            { "twoLoudRelease", 90 }, { "width", 0.1f }, { "volume", 4 } } },

        // Effects
        { "Wind Sweep", "Grand Poly effects", { { "oneSaw", 0 }, { "oneNoise", 1 }, { "oneLow", 700 }, { "oneLowRes", 0.7f }, { "oneHigh", 200 }, { "oneHighRes", 0.5f },
            { "onePeak", 0.6f }, { "oneAttack", 3000 }, { "oneDecay", 6000 }, { "oneLoudAttack", 1500 }, { "oneLoudRelease", 4000 }, { "twoLevel", 0 }, { "lfoFilter", 0.3f },
            { "lfoRate", 0.2f }, { "lfoShape", triangle }, { "width", 0.9f }, { "volume", 12 } } },
        { "Metal Drone", "Grand Poly effects", { { "oneLow", 2000 }, { "oneLoudAttack", 800 }, { "oneLoudRelease", 3000 }, { "twoOctave", oneDown }, { "twoTune", 0.3f },
            { "twoLoudAttack", 800 }, { "twoLoudRelease", 3000 }, { "ringDepth", 0.6f }, { "ringSpeed", 37 }, { "ringAttack", 2500 }, { "lfoFilter", 0.2f },
            { "lfoShape", randomShape }, { "lfoRate", 3 }, { "width", 0.8f }, { "volume", 1 } } },
        { "Robot Talk", "Grand Poly effects", { { "oneSaw", 0 }, { "onePulse", 1 }, { "oneLow", 900 }, { "oneLowRes", 0.6f }, { "twoLevel", 0 }, { "lfoShape", randomShape },
            { "lfoRate", 9 }, { "lfoFilter", 0.6f }, { "ringDepth", 0.5f }, { "ringSpeed", 90 }, { "volume", 2 } } },

        // More of each
        { "Distant Horns", "Grand Poly brass", { { "oneLow", 300 }, { "onePeak", 0.5f }, { "oneAttack", 250 }, { "oneDecay", 1800 }, { "oneLoudAttack", 140 }, { "oneLoudRelease", 1200 }, { "twoOctave", oneUp }, { "twoTune", 0.08f }, { "twoLevel", 0.4f }, { "twoLow", 400 }, { "twoPeak", 0.4f },
            { "twoAttack", 350 }, { "twoDecay", 2200 }, { "twoLoudAttack", 200 }, { "twoLoudRelease", 1500 }, { "pressBright", 0.5f }, { "width", 0.6f }, { "volume", 4 } } },
        { "Section Stabs", "Grand Poly brass", { { "oneLow", 700 }, { "onePeak", 0.55f }, { "oneAttack", 12 }, { "oneDecay", 300 }, { "oneLoudAttack", 5 }, { "oneLoudDecay", 700 }, { "oneLoudSustain", 0.5f }, { "oneLoudRelease", 180 }, { "twoTune", 0.12f }, { "twoLow", 900 }, { "twoPeak", 0.5f },
            { "twoAttack", 18 }, { "twoDecay", 350 }, { "twoLoudAttack", 8 }, { "twoLoudDecay", 700 }, { "twoLoudSustain", 0.5f }, { "twoLoudRelease", 200 }, { "oneTouchBright", 0.6f }, { "twoTouchBright", 0.6f }, { "volume", 4 } } },

        { "Seven Seas", "Grand Poly pads", { { "oneSaw", 0 }, { "onePulse", 1 }, { "onePwm", 0.5f }, { "onePwmRate", 0.3f }, { "oneLow", 900 }, { "oneLowRes", 0.2f }, { "onePeak", 0.2f }, { "oneAttack", 2500 }, { "oneLoudAttack", 1000 }, { "oneLoudRelease", 3500 }, { "twoTune", 0.12f }, { "twoNoise", 0.12f },
            { "twoLow", 1200 }, { "twoPeak", 0.15f }, { "twoLoudAttack", 1300 }, { "twoLoudRelease", 3500 }, { "lfoFilter", 0.2f }, { "lfoRate", 0.12f }, { "width", 0.9f }, { "volume", 3 } } },
        { "Solina Cloud", "Grand Poly pads", { { "oneLow", 3500 }, { "oneHigh", 300 }, { "onePeak", 0 }, { "oneLoudAttack", 250 }, { "oneLoudRelease", 1200 }, { "twoOctave", oneUp }, { "twoTune", 0.1f }, { "twoLow", 4500 }, { "twoHigh", 400 }, { "twoPeak", 0 }, { "twoLevel", 0.5f }, { "twoLoudAttack", 300 },
            { "twoLoudRelease", 1300 }, { "lfoPitch", 0.14f }, { "lfoRate", 5.8f }, { "width", 0.9f }, { "drift", 0.6f } } },
        { "Moon Garden", "Grand Poly pads", { { "oneSaw", 0 }, { "oneSine", 0.9f }, { "oneLow", 4000 }, { "onePeak", 0 }, { "oneLoudAttack", 700 }, { "oneLoudRelease", 2800 }, { "twoOctave", oneUp }, { "twoTune", 7 }, { "twoSaw", 0 }, { "twoPulse", 1 }, { "twoPwm", 0.4f }, { "twoLow", 900 }, { "twoLevel", 0.3f },
            { "twoPeak", 0.2f }, { "twoAttack", 1500 }, { "twoLoudAttack", 1500 }, { "twoLoudRelease", 3000 }, { "width", 0.8f }, { "volume", 4 } } },
        { "Slow Vowel", "Grand Poly pads", { { "oneLow", 700 }, { "oneLowRes", 0.6f }, { "oneHigh", 250 }, { "oneHighRes", 0.4f }, { "onePeak", 0.3f }, { "oneAttack", 1800 }, { "oneDecay", 3500 }, { "oneLoudAttack", 500 }, { "oneLoudRelease", 1800 }, { "twoTune", 0.1f }, { "twoLow", 1100 }, { "twoLowRes", 0.5f },
            { "twoPeak", 0.25f }, { "twoAttack", 2500 }, { "twoLoudAttack", 600 }, { "twoLoudRelease", 2000 }, { "width", 0.7f }, { "volume", 3 } } },

        { "Soprano Lead", "Grand Poly leads", { { "oneOctave", oneUp }, { "oneSaw", 0 }, { "oneSine", 0.8f }, { "onePulse", 1 }, { "oneWidth", 0.45f }, { "oneLow", 1600 }, { "onePeak", 0.15f }, { "oneLoudAttack", 40 }, { "twoLevel", 0 }, { "lfoPitch", 0.25f }, { "lfoDelay", 350 }, { "pressVibrato", 0.5f },
            { "glide", 80 }, { "volume", 0 } } },
        { "Growl Lead", "Grand Poly leads", { { "oneLow", 1500 }, { "oneLowRes", 0.5f }, { "onePeak", 0.4f }, { "oneAttack", 25 }, { "oneDecay", 500 }, { "twoOctave", oneDown }, { "twoTune", 0.05f }, { "twoLow", 1200 }, { "ringDepth", 0.25f }, { "ringSpeed", 45 }, { "pressBright", 0.6f }, { "glide", 50 }, { "volume", -1 } } },

        { "Broken Tines", "Grand Poly keys", { { "oneSaw", 0 }, { "oneSine", 1 }, { "oneLow", 5000 }, { "onePeak", 0.1f }, { "oneLoudAttack", 1 }, { "oneLoudDecay", 2800 }, { "oneLoudSustain", 0.05f }, { "oneLoudRelease", 350 }, { "twoOctave", twoUp }, { "twoSaw", 0 }, { "twoSine", 1 }, { "twoLevel", 0.25f },
            { "twoLoudAttack", 1 }, { "twoLoudDecay", 350 }, { "twoLoudSustain", 0 }, { "twoLoudRelease", 200 }, { "twoTouchLevel", 0.9f }, { "ringDepth", 0.2f }, { "ringKeys", 1 }, { "ringSpeed", 524 }, { "ringDecay", 300 }, { "lfoLevel", 0.25f }, { "lfoRate", 4.8f }, { "width", 0.5f }, { "volume", 5 } } },
        { "Warm Harmonium", "Grand Poly keys", { { "oneSaw", 0 }, { "onePulse", 1 }, { "oneWidth", 0.3f }, { "oneLow", 1400 }, { "onePeak", 0 }, { "oneLoudAttack", 50 }, { "oneLoudRelease", 180 }, { "twoOctave", oneDown }, { "twoTune", 0.06f }, { "twoLow", 1000 }, { "twoPeak", 0 }, { "twoLevel", 0.5f },
            { "twoLoudAttack", 70 }, { "twoLoudRelease", 200 }, { "lfoLevel", 0.12f }, { "lfoRate", 4 }, { "oneTouchLevel", 0.1f }, { "twoTouchLevel", 0.1f }, { "volume", 2 } } },
        { "Muted Guitar", "Grand Poly keys", { { "oneSaw", 1 }, { "oneLow", 350 }, { "oneLowRes", 0.3f }, { "onePeak", 0.55f }, { "oneAttack", 1 }, { "oneDecay", 130 }, { "oneLoudAttack", 1 }, { "oneLoudDecay", 650 }, { "oneLoudSustain", 0 }, { "oneLoudRelease", 120 }, { "twoSaw", 0 }, { "twoPulse", 1 }, { "twoWidth", 0.1f },
            { "twoLow", 500 }, { "twoPeak", 0.5f }, { "twoAttack", 1 }, { "twoDecay", 100 }, { "twoLevel", 0.5f }, { "twoLoudAttack", 1 }, { "twoLoudDecay", 350 }, { "twoLoudSustain", 0 }, { "twoLoudRelease", 100 }, { "oneTouchBright", 0.7f }, { "volume", 10.5f } } },

        { "Clock Tower", "Grand Poly bells", { { "oneOctave", oneDown }, { "oneSaw", 0 }, { "oneSine", 1 }, { "oneLow", 7000 }, { "onePeak", 0 }, { "oneLoudAttack", 1 }, { "oneLoudDecay", 7000 }, { "oneLoudSustain", 0 }, { "oneLoudRelease", 4000 }, { "twoTune", 3.2f }, { "twoSaw", 0 }, { "twoSine", 1 }, { "twoLevel", 0.4f },
            { "twoLoudAttack", 1 }, { "twoLoudDecay", 4000 }, { "twoLoudSustain", 0 }, { "twoLoudRelease", 3000 }, { "ringDepth", 0.6f }, { "ringKeys", 1 }, { "ringSpeed", 690 }, { "ringDecay", 4000 }, { "width", 0.6f }, { "volume", 6 } } },
        { "Ice Drops", "Grand Poly bells", { { "oneOctave", twoUp }, { "oneSaw", 0 }, { "oneSine", 1 }, { "oneLow", 12000 }, { "onePeak", 0 }, { "oneLoudAttack", 1 }, { "oneLoudDecay", 1000 }, { "oneLoudSustain", 0 }, { "oneLoudRelease", 600 }, { "twoOctave", oneUp }, { "twoTune", 7 }, { "twoSaw", 0 }, { "twoSine", 1 },
            { "twoLevel", 0.35f }, { "twoLoudAttack", 1 }, { "twoLoudDecay", 1200 }, { "twoLoudSustain", 0 }, { "twoLoudRelease", 1000 }, { "ringDepth", 0.35f }, { "ringKeys", 1 }, { "ringSpeed", 1570 }, { "width", 0.8f }, { "volume", 7 } } },

        { "Winter Horns", "Grand Poly brass", { { "oneLow", 420 }, { "onePeak", 0.4f }, { "oneAttack", 140 }, { "oneDecay", 1100 }, { "oneLoudAttack", 70 },
            { "oneLoudRelease", 500 }, { "twoOctave", oneDown }, { "twoLow", 350 }, { "twoPeak", 0.45f }, { "twoAttack", 200 }, { "twoDecay", 1600 },
            { "twoLoudAttack", 100 }, { "twoLoudRelease", 700 }, { "lfoPitch", 0.1f }, { "lfoDelay", 900 } } },
        { "Copper Section", "Grand Poly brass", { { "oneLow", 700 }, { "onePeak", 0.55f }, { "oneAttack", 25 }, { "oneDecay", 350 }, { "twoTune", 0.15f },
            { "twoLow", 650 }, { "twoPeak", 0.55f }, { "twoAttack", 35 }, { "twoDecay", 450 }, { "oneTouchBright", 0.7f }, { "twoTouchBright", 0.7f }, { "width", 0.7f },
            { "drift", 0.5f } } },
        { "Herald Of Two", "Grand Poly brass", { { "oneLow", 800 }, { "onePeak", 0.5f }, { "oneAttack", 20 }, { "oneDecay", 600 }, { "twoTune", 7 }, { "twoLevel", 0.5f },
            { "twoLow", 800 }, { "twoPeak", 0.5f }, { "twoAttack", 30 }, { "twoDecay", 700 }, { "oneLoudAttack", 10 }, { "twoLoudAttack", 15 } } },
        { "Muffled Marching", "Grand Poly brass", { { "oneLow", 300 }, { "oneHigh", 200 }, { "onePeak", 0.5f }, { "oneAttack", 60 }, { "oneDecay", 300 }, { "twoSaw", 0 },
            { "twoPulse", 1 }, { "twoWidth", 0.3f }, { "twoLow", 500 }, { "twoPeak", 0.35f }, { "twoAttack", 50 }, { "twoDecay", 250 }, { "twoLevel", 0.5f },
            { "oneLoudRelease", 180 }, { "twoLoudRelease", 180 } } },
        { "Pressure Trombones", "Grand Poly brass", { { "oneOctave", oneDown }, { "twoOctave", oneDown }, { "twoTune", 0.07f }, { "oneLow", 380 }, { "twoLow", 420 },
            { "onePeak", 0.25f }, { "twoPeak", 0.25f }, { "oneAttack", 90 }, { "twoAttack", 110 }, { "oneLoudAttack", 40 }, { "twoLoudAttack", 50 },
            { "pressBright", 0.9f }, { "pressLevel", 0.5f }, { "pressVibrato", 0.2f }, { "wheelPressure", 1 }, { "glide", 40 } } },
        { "Slow Sunrise Brass", "Grand Poly brass", { { "oneLow", 250 }, { "onePeak", 0.75f }, { "oneAttack", 2500 }, { "oneDecay", 6000 }, { "oneLoudAttack", 600 },
            { "oneLoudRelease", 1800 }, { "twoTune", 0.1f }, { "twoLow", 300 }, { "twoPeak", 0.7f }, { "twoAttack", 3500 }, { "twoDecay", 7000 }, { "twoLoudAttack", 900 },
            { "twoLoudRelease", 2200 }, { "width", 0.7f } } },
        { "Sforzando", "Grand Poly brass", { { "oneLow", 450 }, { "oneStart", 0.7f }, { "onePeak", 0.7f }, { "oneAttack", 1 }, { "oneDecay", 260 }, { "twoLow", 500 },
            { "twoStart", 0 }, { "twoPeak", 0.5f }, { "twoAttack", 1800 }, { "twoDecay", 4000 }, { "twoLoudAttack", 1200 }, { "twoTune", 0.09f }, { "oneLoudDecay", 500 },
            { "oneLoudSustain", 0.4f } } },

        { "Glacier", "Grand Poly pads", { { "oneSaw", 0 }, { "oneSine", 1 }, { "oneOctave", oneUp }, { "oneLoudAttack", 1500 }, { "oneLoudRelease", 4500 },
            { "twoNoise", 0.3f }, { "twoSaw", 0.5f }, { "twoLow", 900 }, { "twoHigh", 400 }, { "twoLoudAttack", 2500 }, { "twoLoudRelease", 5000 }, { "lfoFilter", 0.2f },
            { "lfoRate", 0.15f }, { "width", 1 } } },
        { "Tape Orchestra", "Grand Poly pads", { { "oneSaw", 0.7f }, { "onePulse", 0.7f }, { "onePwm", 0.4f }, { "onePwmRate", 0.9f }, { "oneLow", 1600 },
            { "oneHigh", 200 }, { "oneLoudAttack", 250 }, { "oneLoudRelease", 900 }, { "twoOctave", oneUp }, { "twoLow", 2200 }, { "twoHigh", 350 }, { "twoLevel", 0.4f },
            { "twoLoudAttack", 350 }, { "twoLoudRelease", 1000 }, { "drift", 0.9f }, { "lfoPitch", 0.08f }, { "lfoRate", 4.8f } } },
        { "Dim Lights", "Grand Poly pads", { { "oneSaw", 0 }, { "onePulse", 1 }, { "oneWidth", 0.4f }, { "oneLow", 600 }, { "onePeak", 0.1f }, { "oneLoudAttack", 500 },
            { "oneLoudRelease", 1600 }, { "twoOctave", oneDown }, { "twoSaw", 0 }, { "twoSine", 1 }, { "twoLevel", 0.6f }, { "twoLoudAttack", 700 },
            { "twoLoudRelease", 2000 }, { "lfoLevel", 0.12f }, { "lfoRate", 3 } } },
        { "Two Skies", "Grand Poly pads", { { "oneLow", 500 }, { "onePeak", 0.6f }, { "oneAttack", 3000 }, { "oneDecay", 3000 }, { "twoStart", 0.8f }, { "twoLow", 400 },
            { "twoPeak", 0.8f }, { "twoAttack", 1 }, { "twoDecay", 6000 }, { "oneLoudAttack", 1800 }, { "oneLoudRelease", 3000 }, { "twoLoudAttack", 300 },
            { "twoLoudRelease", 3000 }, { "twoTune", 0.12f }, { "width", 1 } } },
        { "Fifths Of Velvet", "Grand Poly pads", { { "twoTune", 7 }, { "twoLevel", 0.4f }, { "oneLow", 800 }, { "twoLow", 700 }, { "onePeak", 0.15f },
            { "twoPeak", 0.15f }, { "oneAttack", 900 }, { "twoAttack", 1400 }, { "oneLoudAttack", 600 }, { "twoLoudAttack", 900 }, { "oneLoudRelease", 2000 },
            { "twoLoudRelease", 2200 }, { "width", 0.8f } } },
        { "Highpass Choir", "Grand Poly pads", { { "oneHigh", 700 }, { "oneHighRes", 0.5f }, { "oneLow", 3500 }, { "twoHigh", 500 }, { "twoHighRes", 0.5f },
            { "twoLow", 2800 }, { "twoTune", 0.16f }, { "onePeak", 0.05f }, { "oneLoudAttack", 700 }, { "twoLoudAttack", 800 }, { "oneLoudRelease", 2200 },
            { "twoLoudRelease", 2200 }, { "lfoFilter", 0.12f }, { "lfoRate", 0.3f }, { "width", 0.9f } } },
        { "Breathing Forest", "Grand Poly pads", { { "oneNoise", 0.25f }, { "oneSaw", 0.7f }, { "oneLow", 700 }, { "oneLowRes", 0.35f }, { "twoSaw", 0 },
            { "twoPulse", 0.8f }, { "twoPwm", 0.6f }, { "twoLow", 900 }, { "lfoShape", triangle }, { "lfoFollow", 1 }, { "lfoFilter", 0.35f }, { "oneLoudAttack", 900 },
            { "twoLoudAttack", 1200 }, { "oneLoudRelease", 2500 }, { "twoLoudRelease", 2800 }, { "width", 0.8f } } },
        { "Sleeping Giant", "Grand Poly pads", { { "oneOctave", twoDown }, { "twoOctave", oneDown }, { "twoTune", -0.12f }, { "oneLow", 200 }, { "oneLowRes", 0.4f },
            { "onePeak", 0.45f }, { "oneAttack", 5000 }, { "oneDecay", 8000 }, { "twoLow", 300 }, { "twoPeak", 0.2f }, { "oneLoudAttack", 1500 },
            { "twoLoudAttack", 2000 }, { "oneLoudRelease", 4000 }, { "twoLoudRelease", 4000 } } },
        { "Sequined Air", "Grand Poly pads", { { "oneSaw", 0 }, { "onePulse", 1 }, { "oneWidth", 0.85f }, { "oneOctave", oneUp }, { "oneHigh", 900 }, { "oneLow", 7000 },
            { "oneLoudAttack", 400 }, { "oneLoudRelease", 1800 }, { "twoOctave", twoUp }, { "twoSaw", 0 }, { "twoSine", 0.8f }, { "twoLevel", 0.25f },
            { "twoLoudAttack", 1000 }, { "twoLoudRelease", 2500 }, { "lfoLevel", 0.2f }, { "lfoRate", 5.5f }, { "width", 1 } } },
        { "Broken Mirror Pad", "Grand Poly pads", { { "ringDepth", 0.35f }, { "ringSpeed", 2 }, { "ringAttack", 1 }, { "oneLow", 1300 }, { "twoLow", 1100 },
            { "twoTune", 0.2f }, { "oneLoudAttack", 500 }, { "twoLoudAttack", 700 }, { "oneLoudRelease", 2500 }, { "twoLoudRelease", 2500 }, { "width", 0.9f },
            { "drift", 0.7f } } },

        { "Chamber Strings", "Grand Poly strings", { { "oneHigh", 250 }, { "oneLow", 2600 }, { "onePeak", 0.05f }, { "oneLoudAttack", 160 }, { "oneLoudRelease", 500 },
            { "twoTune", 0.1f }, { "twoHigh", 350 }, { "twoLow", 3200 }, { "twoPeak", 0.05f }, { "twoLoudAttack", 220 }, { "twoLoudRelease", 600 }, { "lfoPitch", 0.18f },
            { "lfoDelay", 350 }, { "lfoRate", 5.8f }, { "oneTouchLevel", 0.6f }, { "twoTouchLevel", 0.6f } } },
        { "Pizzicato Pair", "Grand Poly strings", { { "oneLow", 900 }, { "oneStart", 0.5f }, { "onePeak", 0.5f }, { "oneAttack", 1 }, { "oneDecay", 90 },
            { "oneLoudAttack", 1 }, { "oneLoudDecay", 220 }, { "oneLoudSustain", 0 }, { "oneLoudRelease", 200 }, { "twoTune", 0.08f }, { "twoLow", 1100 },
            { "twoStart", 0.5f }, { "twoAttack", 1 }, { "twoDecay", 70 }, { "twoLoudAttack", 1 }, { "twoLoudDecay", 260 }, { "twoLoudSustain", 0 },
            { "twoLoudRelease", 240 }, { "oneTouchBright", 0.6f } } },
        { "Cellos At Dusk", "Grand Poly strings", { { "oneOctave", oneDown }, { "twoOctave", oneDown }, { "twoTune", 0.09f }, { "oneLow", 900 }, { "twoLow", 1100 },
            { "oneHigh", 60 }, { "onePeak", 0.12f }, { "oneLoudAttack", 220 }, { "twoLoudAttack", 280 }, { "oneLoudRelease", 700 }, { "twoLoudRelease", 800 },
            { "lfoPitch", 0.2f }, { "lfoDelay", 500 }, { "lfoRate", 5.2f }, { "pressBright", 0.5f } } },
        { "Octave Violins", "Grand Poly strings", { { "oneOctave", oneUp }, { "twoOctave", twoUp }, { "twoLevel", 0.4f }, { "oneHigh", 500 }, { "twoHigh", 900 },
            { "oneLow", 4500 }, { "twoLow", 6000 }, { "onePeak", 0 }, { "twoPeak", 0 }, { "oneLoudAttack", 200 }, { "twoLoudAttack", 260 }, { "oneLoudRelease", 700 },
            { "twoLoudRelease", 700 }, { "lfoPitch", 0.22f }, { "lfoDelay", 300 }, { "width", 0.8f } } },
        { "Mellow Quartet", "Grand Poly strings", { { "oneSaw", 0.5f }, { "onePulse", 0.6f }, { "oneWidth", 0.25f }, { "oneLow", 1300 }, { "oneHigh", 150 },
            { "twoSaw", 0.8f }, { "twoTune", -0.08f }, { "twoLow", 1000 }, { "oneLoudAttack", 110 }, { "twoLoudAttack", 150 }, { "oneLoudRelease", 380 },
            { "twoLoudRelease", 420 }, { "onePeak", 0.1f }, { "lfoPitch", 0.15f }, { "lfoDelay", 450 } } },

        { "Broken Heart Lead", "Grand Poly leads", { { "twoTune", 0.13f }, { "oneLow", 1600 }, { "twoLow", 1500 }, { "oneLowRes", 0.4f }, { "twoLowRes", 0.4f },
            { "onePeak", 0.3f }, { "oneDecay", 1200 }, { "glide", 80 }, { "pressVibrato", 0.7f }, { "pressBright", 0.4f }, { "lfoRate", 5.8f }, { "ribbonRange", 12 } } },
        { "Mountain Flute", "Grand Poly leads", { { "oneSaw", 0 }, { "oneSine", 1 }, { "oneNoise", 0.12f }, { "oneLow", 3000 }, { "oneLoudAttack", 60 },
            { "oneLoudRelease", 200 }, { "twoLevel", 0.1f }, { "twoSaw", 0 }, { "twoPulse", 0.6f }, { "twoLow", 1200 }, { "twoLoudAttack", 80 }, { "lfoPitch", 0.18f },
            { "lfoDelay", 400 }, { "lfoRate", 5.3f }, { "glide", 30 } } },
        { "Ring Tongue", "Grand Poly leads", { { "ringDepth", 0.5f }, { "ringSpeed", 90 }, { "ringKeys", 1 }, { "ringAttack", 1 }, { "ringDecay", 300 },
            { "oneLow", 2400 }, { "twoLow", 2000 }, { "onePeak", 0.35f }, { "oneDecay", 500 }, { "twoTune", 0.05f }, { "glide", 40 } } },
        { "Vowel Solo", "Grand Poly leads", { { "oneHigh", 600 }, { "oneHighRes", 0.7f }, { "oneLow", 1200 }, { "oneLowRes", 0.6f }, { "twoHigh", 900 },
            { "twoHighRes", 0.6f }, { "twoLow", 2400 }, { "twoLowRes", 0.6f }, { "twoTune", 0.03f }, { "onePeak", 0.2f }, { "oneAttack", 90 }, { "oneDecay", 600 },
            { "pressBright", 0.6f }, { "glide", 55 }, { "lfoPitch", 0.12f } } },
        { "Thin Blue Line", "Grand Poly leads", { { "oneSaw", 0 }, { "onePulse", 1 }, { "oneWidth", 0.9f }, { "oneHigh", 300 }, { "oneLow", 6000 }, { "twoLevel", 0 },
            { "onePeak", 0.05f }, { "oneLoudRelease", 180 }, { "glide", 60 }, { "lfoPitch", 0.16f }, { "lfoDelay", 300 }, { "wheelVibrato", 0.8f } } },
        { "Octaves In Love", "Grand Poly leads", { { "twoOctave", oneUp }, { "twoLevel", 0.5f }, { "oneLow", 800 }, { "twoLow", 1800 }, { "oneLowRes", 0.55f },
            { "onePeak", 0.4f }, { "oneDecay", 500 }, { "twoPeak", 0.3f }, { "twoDecay", 900 }, { "glide", 70 }, { "pressLevel", 0.4f }, { "lfoPitch", 0.1f },
            { "lfoDelay", 500 }, { "twoPulse", 1 }, { "twoSaw", 0 }, { "twoWidth", 0.2f } } },

        { "Smoky Electric", "Grand Poly keys", { { "oneSaw", 0 }, { "oneSine", 1 }, { "oneLoudDecay", 2500 }, { "oneLoudSustain", 0 }, { "oneLoudRelease", 300 },
            { "twoSaw", 0 }, { "twoPulse", 0.6f }, { "twoWidth", 0.3f }, { "twoLow", 600 }, { "twoPeak", 0.45f }, { "twoAttack", 1 }, { "twoDecay", 300 },
            { "twoLoudDecay", 1200 }, { "twoLoudSustain", 0 }, { "twoLoudRelease", 250 }, { "oneTouchLevel", 0.6f }, { "twoTouchBright", 0.9f }, { "lfoLevel", 0.15f },
            { "lfoRate", 4.8f } } },
        { "Spinet", "Grand Poly keys", { { "oneSaw", 0 }, { "onePulse", 1 }, { "oneWidth", 0.88f }, { "oneHigh", 200 }, { "oneLow", 5000 }, { "onePeak", 0.2f },
            { "oneAttack", 1 }, { "oneDecay", 400 }, { "oneLoudDecay", 1600 }, { "oneLoudSustain", 0 }, { "oneLoudRelease", 120 }, { "twoOctave", oneUp }, { "twoSaw", 0 },
            { "twoPulse", 1 }, { "twoWidth", 0.92f }, { "twoLow", 7000 }, { "twoLevel", 0.35f }, { "twoLoudDecay", 1100 }, { "twoLoudSustain", 0 },
            { "twoLoudRelease", 100 }, { "oneTouchLevel", 0.1f } } },
        { "Cloud Piano", "Grand Poly keys", { { "oneLow", 500 }, { "onePeak", 0.5f }, { "oneAttack", 1 }, { "oneDecay", 700 }, { "oneLoudAttack", 1 },
            { "oneLoudDecay", 2800 }, { "oneLoudSustain", 0 }, { "oneLoudRelease", 500 }, { "twoLow", 1200 }, { "twoPeak", 0.1f }, { "twoLoudAttack", 900 },
            { "twoLoudRelease", 2500 }, { "twoLevel", 0.35f }, { "twoTune", 0.1f }, { "oneTouchBright", 0.7f }, { "width", 0.7f } } },
        { "Reed Room", "Grand Poly keys", { { "oneSaw", 0 }, { "onePulse", 1 }, { "oneWidth", 0.75f }, { "oneLow", 1700 }, { "twoSaw", 0 }, { "twoPulse", 1 },
            { "twoWidth", 0.6f }, { "twoTune", -0.06f }, { "twoLow", 1400 }, { "onePeak", 0 }, { "twoPeak", 0 }, { "oneLoudAttack", 45 }, { "twoLoudAttack", 60 },
            { "oneLoudRelease", 130 }, { "twoLoudRelease", 150 }, { "lfoLevel", 0.08f } } },
        { "Bouncing Clav", "Grand Poly keys", { { "oneSaw", 0 }, { "onePulse", 1 }, { "oneWidth", 0.8f }, { "oneHigh", 150 }, { "oneLow", 1500 }, { "oneLowRes", 0.5f },
            { "oneStart", 0.6f }, { "onePeak", 0.6f }, { "oneAttack", 1 }, { "oneDecay", 130 }, { "oneLoudDecay", 700 }, { "oneLoudSustain", 0.1f },
            { "oneLoudRelease", 60 }, { "twoLevel", 0 }, { "oneTouchBright", 0.9f } } },
        { "Marimba Pair", "Grand Poly keys", { { "oneSaw", 0 }, { "oneSine", 1 }, { "oneLoudAttack", 1 }, { "oneLoudDecay", 420 }, { "oneLoudSustain", 0 },
            { "oneLoudRelease", 380 }, { "twoOctave", twoUp }, { "twoSaw", 0 }, { "twoSine", 1 }, { "twoLevel", 0.3f }, { "twoLoudAttack", 1 }, { "twoLoudDecay", 90 },
            { "twoLoudSustain", 0 }, { "twoLoudRelease", 80 }, { "oneTouchLevel", 0.6f }, { "twoTouchLevel", 0.8f } } },
        { "Fading Photograph", "Grand Poly keys", { { "oneSaw", 0.6f }, { "oneSine", 0.6f }, { "oneLow", 900 }, { "onePeak", 0.3f }, { "oneAttack", 1 },
            { "oneDecay", 500 }, { "oneLoudDecay", 1800 }, { "oneLoudSustain", 0.2f }, { "oneLoudRelease", 700 }, { "twoTune", 0.18f }, { "twoLow", 700 },
            { "twoLoudDecay", 2200 }, { "twoLoudSustain", 0.1f }, { "twoLoudRelease", 900 }, { "drift", 1 }, { "lfoPitch", 0.1f }, { "lfoRate", 1.1f } } },
        { "Plucked Brocade", "Grand Poly keys", { { "oneLow", 1000 }, { "oneLowRes", 0.45f }, { "oneStart", 0.5f }, { "onePeak", 0.45f }, { "oneAttack", 1 },
            { "oneDecay", 240 }, { "oneLoudDecay", 900 }, { "oneLoudSustain", 0 }, { "oneLoudRelease", 800 }, { "twoTune", 12 }, { "twoLow", 1500 }, { "twoStart", 0.4f },
            { "twoAttack", 1 }, { "twoDecay", 180 }, { "twoLoudDecay", 600 }, { "twoLoudSustain", 0 }, { "twoLoudRelease", 700 }, { "twoLevel", 0.4f }, { "width", 0.9f } } },

        { "Frozen Fountain", "Grand Poly bells", { { "oneSaw", 0 }, { "oneSine", 1 }, { "oneOctave", oneUp }, { "ringDepth", 0.6f }, { "ringSpeed", 700 },
            { "ringKeys", 1 }, { "ringAttack", 1 }, { "ringDecay", 900 }, { "oneLoudDecay", 1800 }, { "oneLoudSustain", 0 }, { "oneLoudRelease", 1600 }, { "twoSaw", 0 },
            { "twoSine", 1 }, { "twoOctave", twoUp }, { "twoLevel", 0.3f }, { "twoLoudDecay", 900 }, { "twoLoudSustain", 0 }, { "twoLoudRelease", 900 }, { "width", 0.9f } } },
        { "Prayer Bowl", "Grand Poly bells", { { "oneSaw", 0 }, { "oneSine", 1 }, { "twoSaw", 0 }, { "twoSine", 1 }, { "twoTune", 0.09f }, { "ringDepth", 0.3f },
            { "ringSpeed", 430 }, { "oneLoudAttack", 80 }, { "oneLoudDecay", 6000 }, { "oneLoudSustain", 0 }, { "oneLoudRelease", 4500 }, { "twoLoudAttack", 120 },
            { "twoLoudDecay", 7000 }, { "twoLoudSustain", 0 }, { "twoLoudRelease", 4500 }, { "width", 0.7f } } },
        { "Tin Carillon", "Grand Poly bells", { { "oneSaw", 0 }, { "onePulse", 1 }, { "oneWidth", 0.7f }, { "oneHigh", 800 }, { "twoSaw", 0 }, { "twoSine", 1 },
            { "twoTune", 6.4f }, { "ringDepth", 0.7f }, { "ringSpeed", 1100 }, { "ringKeys", 1 }, { "oneLoudDecay", 700 }, { "oneLoudSustain", 0 },
            { "oneLoudRelease", 600 }, { "twoLoudDecay", 1400 }, { "twoLoudSustain", 0 }, { "twoLoudRelease", 1200 } } },
        { "Sunken Chimes", "Grand Poly bells", { { "oneSaw", 0 }, { "oneSine", 1 }, { "oneLow", 1400 }, { "twoSaw", 0 }, { "twoSine", 1 }, { "twoTune", 3.7f },
            { "twoLevel", 0.5f }, { "ringDepth", 0.4f }, { "ringSpeed", 210 }, { "oneLoudDecay", 2600 }, { "oneLoudSustain", 0 }, { "oneLoudRelease", 2200 },
            { "twoLoudDecay", 2000 }, { "twoLoudSustain", 0 }, { "twoLoudRelease", 2000 }, { "lfoPitch", 0.12f }, { "lfoRate", 0.8f } } },

        { "Velvet Rope Bass", "Grand Poly basses", { { "oneOctave", oneDown }, { "twoOctave", twoDown }, { "oneLow", 350 }, { "onePeak", 0.4f }, { "oneStart", 0.3f },
            { "oneAttack", 1 }, { "oneDecay", 320 }, { "twoSaw", 0 }, { "twoSine", 1 }, { "twoLevel", 0.8f }, { "oneLoudDecay", 900 }, { "oneLoudSustain", 0.5f },
            { "oneLoudRelease", 90 }, { "twoLoudRelease", 90 }, { "width", 0 } } },
        { "Pulse Width Bass", "Grand Poly basses", { { "oneOctave", oneDown }, { "oneSaw", 0 }, { "onePulse", 1 }, { "onePwm", 0.6f }, { "onePwmRate", 1.4f },
            { "twoOctave", oneDown }, { "twoTune", 0.08f }, { "oneLow", 600 }, { "twoLow", 400 }, { "onePeak", 0.25f }, { "oneDecay", 300 }, { "oneLoudRelease", 90 },
            { "twoLoudRelease", 90 }, { "width", 0.1f } } },
        { "Resonant Two Bass", "Grand Poly basses", { { "oneOctave", oneDown }, { "twoOctave", oneDown }, { "oneLow", 260 }, { "oneLowRes", 0.65f }, { "oneStart", 0.6f },
            { "onePeak", 0.6f }, { "oneAttack", 1 }, { "oneDecay", 220 }, { "twoLow", 260 }, { "twoLowRes", 0.3f }, { "twoStart", 0.3f }, { "twoAttack", 1 },
            { "twoDecay", 500 }, { "oneLoudRelease", 80 }, { "twoLoudRelease", 80 }, { "width", 0.1f } } },
        { "Growing Bass", "Grand Poly basses", { { "oneOctave", twoDown }, { "twoOctave", oneDown }, { "oneLow", 200 }, { "onePeak", 0.6f }, { "oneAttack", 700 },
            { "oneDecay", 1500 }, { "twoLow", 250 }, { "twoPeak", 0.5f }, { "twoAttack", 1100 }, { "twoDecay", 1500 }, { "pressBright", 0.8f }, { "glide", 120 },
            { "oneLoudRelease", 200 }, { "twoLoudRelease", 200 }, { "width", 0.2f } } },
        { "Ring Mod Bass", "Grand Poly basses", { { "oneOctave", oneDown }, { "twoOctave", oneDown }, { "ringDepth", 0.6f }, { "ringSpeed", 55 }, { "ringKeys", 1 },
            { "ringDecay", 350 }, { "oneLow", 900 }, { "twoLow", 500 }, { "onePeak", 0.3f }, { "oneDecay", 200 }, { "oneLoudRelease", 90 }, { "twoLoudRelease", 90 } } },

        { "Submarine Descent", "Grand Poly effects", { { "oneSaw", 0 }, { "oneSine", 1 }, { "ribbon", -0.4f }, { "ribbonRange", 24 }, { "lfoPitch", 0.5f },
            { "lfoRate", 0.25f }, { "twoNoise", 1 }, { "twoSaw", 0 }, { "twoLow", 300 }, { "twoLowRes", 0.5f }, { "twoLevel", 0.4f }, { "oneLoudAttack", 700 },
            { "twoLoudAttack", 1200 }, { "oneLoudRelease", 3000 }, { "twoLoudRelease", 3000 } } },
        { "Flock Of Machines", "Grand Poly effects", { { "lfoShape", randomShape }, { "lfoRate", 13 }, { "lfoPitch", 0.6f }, { "lfoFilter", 0.5f }, { "oneHigh", 600 },
            { "oneLowRes", 0.6f }, { "twoTune", 5.3f }, { "oneLoudAttack", 200 }, { "twoLoudAttack", 300 }, { "oneLoudRelease", 800 }, { "twoLoudRelease", 900 },
            { "width", 1 } } },
        { "Radioactive Rain", "Grand Poly effects", { { "oneSaw", 0 }, { "oneNoise", 1 }, { "oneHigh", 1800 }, { "oneHighRes", 0.8f }, { "oneLow", 5000 },
            { "lfoShape", randomShape }, { "lfoRate", 9 }, { "lfoFilter", 0.8f }, { "twoLevel", 0 }, { "oneLoudAttack", 400 }, { "oneLoudRelease", 1200 },
            { "ringDepth", 0.4f }, { "ringSpeed", 1400 }, { "width", 1 } } },
        { "Clockwork Drone", "Grand Poly effects", { { "lfoShape", square }, { "lfoRate", 3.5f }, { "lfoLevel", 0.6f }, { "oneOctave", twoDown }, { "twoOctave", oneDown },
            { "twoTune", 0.25f }, { "oneLow", 700 }, { "oneLowRes", 0.6f }, { "twoLow", 450 }, { "twoLowRes", 0.6f }, { "ringDepth", 0.5f }, { "ringSpeed", 33 },
            { "oneLoudAttack", 150 }, { "oneLoudRelease", 1500 }, { "twoLoudRelease", 1500 } } },
        { "Rewinding Tape", "Grand Poly effects", { { "lfoShape", sawUp }, { "lfoRate", 1.3f }, { "lfoPitch", 0.9f }, { "lfoFilter", 0.3f }, { "oneHigh", 300 },
            { "twoHigh", 300 }, { "twoTune", 0.3f }, { "oneLoudAttack", 60 }, { "oneLoudRelease", 300 }, { "twoLoudRelease", 300 }, { "drift", 1 } } },

        { "Two Handed Solo", "Grand Poly leads", { { "oneLow", 1900 }, { "oneLowRes", 0.25f }, { "onePeak", 0.35f }, { "oneAttack", 15 }, { "oneDecay", 900 },
            { "twoOctave", oneDown }, { "twoSaw", 0 }, { "twoPulse", 1 }, { "twoWidth", 0.4f }, { "twoLow", 1300 }, { "twoLevel", 0.6f }, { "glide", 50 },
            { "lfoPitch", 0.08f }, { "pressVibrato", 0.5f } } },
        { "Sine Of Life", "Grand Poly leads", { { "oneSaw", 0 }, { "oneSine", 1 }, { "twoSaw", 0 }, { "twoSine", 1 }, { "twoOctave", oneUp }, { "twoLevel", 0.25f },
            { "glide", 140 }, { "lfoPitch", 0.2f }, { "lfoDelay", 250 }, { "lfoRate", 5.7f }, { "oneLoudAttack", 30 }, { "twoLoudAttack", 60 }, { "oneLoudRelease", 300 } } },
        { "Fuzzy Caterpillar", "Grand Poly leads", { { "oneNoise", 0.35f }, { "oneLow", 1100 }, { "oneLowRes", 0.6f }, { "oneHigh", 250 }, { "onePeak", 0.45f },
            { "oneAttack", 40 }, { "oneDecay", 350 }, { "twoTune", -12 }, { "twoLow", 900 }, { "twoLowRes", 0.5f }, { "twoPeak", 0.4f }, { "glide", 35 }, { "drift", 0.6f } } },

        { "Lantern Festival", "Grand Poly pads", { { "oneSaw", 0.8f }, { "oneLow", 900 }, { "oneLowRes", 0.3f }, { "lfoShape", triangle }, { "lfoRate", 0.4f },
            { "lfoFilter", 0.35f }, { "twoOctave", oneUp }, { "twoSaw", 0 }, { "twoPulse", 0.7f }, { "twoWidth", 0.3f }, { "twoLow", 2000 }, { "twoLevel", 0.35f },
            { "oneLoudAttack", 350 }, { "twoLoudAttack", 1500 }, { "oneLoudRelease", 1800 }, { "twoLoudRelease", 3000 }, { "width", 0.9f } } },
        { "Dust In Sunlight", "Grand Poly pads", { { "oneSaw", 0 }, { "oneNoise", 0.7f }, { "oneHigh", 1200 }, { "oneLow", 3500 }, { "oneLowRes", 0.4f },
            { "oneLevel", 0.4f }, { "twoLow", 1000 }, { "twoTune", 0.1f }, { "twoLoudAttack", 700 }, { "oneLoudAttack", 1500 }, { "oneLoudRelease", 2800 },
            { "twoLoudRelease", 2400 }, { "lfoLevel", 0.2f }, { "lfoRate", 0.6f }, { "width", 1 } } },
        { "Old Projector", "Grand Poly pads", { { "lfoShape", square }, { "lfoRate", 11 }, { "lfoLevel", 0.35f }, { "oneLow", 1100 }, { "twoLow", 900 },
            { "twoTune", 0.17f }, { "drift", 1 }, { "oneHigh", 250 }, { "oneLoudAttack", 250 }, { "twoLoudAttack", 300 }, { "oneLoudRelease", 1200 },
            { "twoLoudRelease", 1300 } } },

        { "Night Club Keys", "Grand Poly keys", { { "oneSaw", 0 }, { "onePulse", 0.6f }, { "oneSine", 0.8f }, { "oneWidth", 0.2f }, { "oneLow", 1100 },
            { "onePeak", 0.3f }, { "oneAttack", 1 }, { "oneDecay", 260 }, { "oneLoudDecay", 1500 }, { "oneLoudSustain", 0.2f }, { "oneLoudRelease", 220 },
            { "twoTune", 0.05f }, { "twoLow", 600 }, { "twoLoudDecay", 1300 }, { "twoLoudSustain", 0.2f }, { "twoLoudRelease", 220 }, { "twoLevel", 0.4f },
            { "lfoLevel", 0.2f }, { "lfoRate", 6.2f } } },
        { "Thumbed Tines", "Grand Poly keys", { { "oneSaw", 0 }, { "oneSine", 1 }, { "oneOctave", oneUp }, { "oneLoudAttack", 1 }, { "oneLoudDecay", 700 },
            { "oneLoudSustain", 0 }, { "oneLoudRelease", 600 }, { "twoOctave", twoUp }, { "twoTune", 5 }, { "twoSaw", 0 }, { "twoSine", 1 }, { "twoLevel", 0.25f },
            { "twoLoudAttack", 1 }, { "twoLoudDecay", 120 }, { "twoLoudSustain", 0 }, { "twoLoudRelease", 100 }, { "ringDepth", 0.2f }, { "ringSpeed", 180 },
            { "ringDecay", 200 }, { "oneTouchLevel", 0.7f } } },

        { "Walking In Boots", "Grand Poly basses", { { "oneOctave", oneDown }, { "twoOctave", oneDown }, { "oneLow", 300 }, { "oneStart", 0.6f }, { "onePeak", 0.5f },
            { "oneAttack", 1 }, { "oneDecay", 110 }, { "twoSaw", 0 }, { "twoNoise", 0.5f }, { "twoLow", 700 }, { "twoLoudDecay", 50 }, { "twoLoudSustain", 0 },
            { "twoLevel", 0.4f }, { "oneLoudDecay", 700 }, { "oneLoudSustain", 0.4f }, { "oneLoudRelease", 80 }, { "width", 0 } } },
        { "Oil Slick Bass", "Grand Poly basses", { { "oneOctave", oneDown }, { "twoOctave", oneDown }, { "twoTune", 0.2f }, { "lfoRate", 0.35f }, { "lfoFilter", 0.45f },
            { "oneLow", 450 }, { "oneLowRes", 0.5f }, { "twoLow", 380 }, { "twoLowRes", 0.5f }, { "glide", 90 }, { "oneLoudRelease", 180 }, { "twoLoudRelease", 180 },
            { "width", 0.4f } } },

        { "Martian Birds", "Grand Poly effects", { { "oneOctave", twoUp }, { "oneSaw", 0 }, { "oneSine", 1 }, { "twoLevel", 0 }, { "lfoShape", sawDown },
            { "lfoRate", 6.5f }, { "lfoPitch", 1 }, { "ringDepth", 0.4f }, { "ringSpeed", 1700 }, { "oneLoudAttack", 40 }, { "oneLoudRelease", 500 } } },
        { "Hull Breach", "Grand Poly effects", { { "oneSaw", 0 }, { "oneNoise", 1 }, { "oneLow", 400 }, { "oneLowRes", 0.7f }, { "oneStart", 0 }, { "onePeak", 1 },
            { "oneAttack", 6000 }, { "oneDecay", 6000 }, { "twoOctave", twoDown }, { "twoTune", 1 }, { "twoLow", 300 }, { "twoLowRes", 0.5f }, { "ringDepth", 0.8f },
            { "ringSpeed", 27 }, { "oneLoudAttack", 1200 }, { "oneLoudRelease", 2500 }, { "twoLoudRelease", 2500 }, { "width", 0.8f } } },

        { "Porcelain", "Grand Poly bells", { { "oneSaw", 0 }, { "oneSine", 1 }, { "oneOctave", oneUp }, { "oneLoudDecay", 500 }, { "oneLoudSustain", 0 },
            { "oneLoudRelease", 450 }, { "twoSaw", 0 }, { "twoSine", 1 }, { "twoOctave", twoUp }, { "twoTune", 7.6f }, { "twoLevel", 0.35f }, { "twoLoudDecay", 180 },
            { "twoLoudSustain", 0 }, { "twoLoudRelease", 180 }, { "oneTouchLevel", 0.7f }, { "width", 0.8f } } },
    };
    return sounds;
}

} // namespace ek
