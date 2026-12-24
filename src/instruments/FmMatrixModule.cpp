#include "FmMatrixModule.h"
#include <numeric>

namespace ek
{

static constexpr float coarseRatios[] { 0.25f, 0.5f, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 24, 32 };
static constexpr int harmonicsAt[] { 64, 16, 4, 1 }; // in each table, so that high notes don't fold back

float FmMatrixModule::ratioOf (int coarse, float fine)
{
    return coarseRatios[juce::jlimit (0, (int) std::size (coarseRatios) - 1, coarse)] * (1.0f + juce::jlimit (0.0f, 1.0f, fine));
}

const std::vector<float>& FmMatrixModule::tables()
{
    // Each wave is drawn plainly, taken apart into its harmonics, then built again from as many as each table may have
    static const std::vector<float> all = []
    {
        constexpr int n = 4096, most = 64, row = tableSize + 1;
        const auto twoPi = juce::MathConstants<double>::twoPi;
        const auto plain = [] (int wave, double t)
        {
            const auto s = std::sin (juce::MathConstants<double>::twoPi * t);
            switch (wave)
            {
                case 1:  return t < 0.25 ? 4 * t : t < 0.75 ? 2 - 4 * t : 4 * t - 4;
                case 2:  return 2 * (t + 0.5 - std::floor (t + 0.5)) - 1;
                case 3:  return t < 0.5 ? 1.0 : -1.0;
                case 4:  return std::max (0.0, s) - 1 / juce::MathConstants<double>::pi;
                case 5:  return std::abs (s) - 2 / juce::MathConstants<double>::pi;
                case 6:  return s + 0.5 * std::sin (2 * juce::MathConstants<double>::twoPi * t) + 0.25 * std::sin (3 * juce::MathConstants<double>::twoPi * t);
                case 7:  return (t < 0.25 ? 1.0 : -1.0) + 0.5;
                default: return s;
            }
        };
        std::vector<float> out ((size_t) (numWaves * numLevels * row));
        for (int w = 0; w < numWaves; ++w)
        {
            std::array<double, most + 1> a {}, b {};
            for (int h = 1; h <= most; ++h)
                for (int i = 0; i < n; ++i)
                {
                    const auto x = plain (w, (double) i / n), angle = twoPi * h * i / n;
                    a[(size_t) h] += 2.0 / n * x * std::cos (angle);
                    b[(size_t) h] += 2.0 / n * x * std::sin (angle);
                }
            double peak = 0;
            for (int level = 0; level < numLevels; ++level)
            {
                auto* t = out.data() + (size_t) ((w * numLevels + level) * row);
                for (int i = 0; i < row; ++i)
                {
                    double sum = 0;
                    for (int h = 1; h <= harmonicsAt[level]; ++h)
                        sum += a[(size_t) h] * std::cos (twoPi * h * i / tableSize) + b[(size_t) h] * std::sin (twoPi * h * i / tableSize);
                    t[i] = (float) sum;
                    if (level == 0) peak = std::max (peak, std::abs (sum));
                }
            }
            for (int i = 0; i < numLevels * row; ++i) out[(size_t) (w * numLevels * row + i)] /= (float) std::max (1.0e-6, peak); // all as loud as the fullest
        }
        return out;
    }();
    return all;
}

FmMatrixModule::FmMatrixModule() : Module ({ "fmmatrix", "FM Matrix", "Six operators of many waves, any of them changing any other", 0xff7fd8c4, true })
{
    juce::StringArray ratioNames;
    for (auto r : coarseRatios) ratioNames.add (r < 1.0f ? juce::String (r) : juce::String ((int) r));
    for (int i = 0; i < numOps; ++i)
    {
        const auto id = "op" + juce::String (i + 1), name = "Operator " + opName (i);
        auto& o = ops[(size_t) i];
        o.wave = &add (Param::choice (id + "wave", name + " wave", { "Sine", "Triangle", "Saw", "Square", "Half sine", "Bumps", "Rich sine", "Narrow pulse" }, 0));
        o.coarse = &add (Param::choice (id + "coarse", name + " ratio", ratioNames, 2));
        o.fine = &add (Param::percent (id + "fine", name + " fine", 0.0f));
        o.detune = &add (Param::linear (id + "detune", name + " detune", -50.0f, 50.0f, 0.0f, "cents", 0));
        o.fixed = &add (Param::toggle (id + "fixed", name + " at a fixed pitch", false));
        o.hz = &add (Param::logarithmic (id + "hz", name + " fixed pitch", 1.0f, 8000.0f, 440.0f, "Hz"));
        o.adsr[0] = &add (Param::logarithmic (id + "attack", name + " attack", 1.0f, 10000.0f, 2.0f, "ms"));
        o.adsr[1] = &add (Param::logarithmic (id + "decay", name + " decay", 5.0f, 20000.0f, 1500.0f, "ms"));
        o.adsr[2] = &add (Param::percent (id + "sustain", name + " sustain", 0.7f));
        o.adsr[3] = &add (Param::logarithmic (id + "release", name + " release", 5.0f, 12000.0f, 300.0f, "ms"));
        o.touch = &add (Param::percent (id + "touch", name + " touch", 0.3f));
        o.keyScale = &add (Param::linear (id + "keyScale", name + " less in higher keys", -100.0f, 100.0f, 0.0f, "%", 0));
        o.pan = &add (Param::balance (id + "pan", name + " place"));
    }
    for (int to = 0; to < numOps; ++to)
        for (int from = 0; from < numOps; ++from)
            mods[(size_t) to][(size_t) from] = &add (Param::percent ("mod" + juce::String (to + 1) + juce::String (from + 1),
                                                                     from == to ? opName (to) + " changes itself" : opName (from) + " changes " + opName (to), 0.0f));
    for (int i = 0; i < numOps; ++i)
        outs[(size_t) i] = &add (Param::percent ("out" + juce::String (i + 1), opName (i) + " heard", i == 0 ? 1.0f : 0.0f));

    const juce::StringArray follow { "Off", "1/1", "1/2", "1/4", "1/4 triplet", "1/8", "1/8 triplet", "1/16", "1/16 triplet" };
    for (int k = 0; k < 2; ++k)
    {
        const auto id = "lfo" + juce::String (k + 1), name = "LFO " + juce::String (k + 1);
        lfoShape[k] = &add (Param::choice (id + "shape", name + " shape", { "Smooth", "Triangle", "Ramp up", "Ramp down", "Square", "Random" }, 0));
        lfoRate[k] = &add (Param::logarithmic (id + "rate", name + " speed", 0.05f, 30.0f, k == 0 ? 5.0f : 0.5f, "Hz"));
        lfoFollow[k] = &add (Param::choice (id + "follow", name + " follows tempo", follow, 0));
    }
    modAdsr[0] = &add (Param::logarithmic ("modAttack", "Mod envelope attack", 1.0f, 10000.0f, 2.0f, "ms"));
    modAdsr[1] = &add (Param::logarithmic ("modDecay", "Mod envelope decay", 5.0f, 20000.0f, 600.0f, "ms"));
    modAdsr[2] = &add (Param::percent ("modSustain", "Mod envelope sustain", 0.0f));
    modAdsr[3] = &add (Param::logarithmic ("modRelease", "Mod envelope release", 5.0f, 12000.0f, 300.0f, "ms"));

    juce::StringArray targets { "Pitch" };
    for (int i = 0; i < numOps; ++i) targets.add (opName (i) + "'s level");
    targets.addArray ({ "All the FM", "Filter", "Place", "Volume" });
    for (int k = 0; k < numSlots; ++k)
    {
        const auto id = "route" + juce::String (k + 1), name = "Route " + juce::String (k + 1);
        slotFrom[k] = &add (Param::choice (id + "from", name + " from", { "Off", "LFO 1", "LFO 2", "Mod envelope", "Mod wheel", "Touch", "Key", "Pressure" }, 0));
        slotTo[k] = &add (Param::choice (id + "to", name + " to", targets, 0));
        slotAmount[k] = &add (Param::linear (id + "amount", name + " amount", -100.0f, 100.0f, 0.0f, "%", 0));
    }

    filterType = &add (Param::choice ("filterType", "Filter", { "Off", "Low pass", "Band pass", "High pass" }, 0));
    cutoff = &add (Param::logarithmic ("cutoff", "Cutoff", 30.0f, 20000.0f, 8000.0f, "Hz"));
    resonance = &add (Param::percent ("resonance", "Resonance", 0.1f));
    keyTrack = &add (Param::percent ("keyTrack", "Key follow", 0.5f));
    voiceMode = &add (Param::choice ("voices", "Voices", { "Chords", "One note", "Legato" }, 0));
    auto s = Param::logarithmic ("glide", "Glide", 2.0f, 2500.0f, 2.0f, "ms");
    s.toText = [f = s.toText] (float n) { return n <= 0.0f ? juce::String ("Off") : f (n); };
    glide = &add (std::move (s));
    touch = &add (Param::percent ("touch", "Touch", 0.3f));
    volume = &add (Param::linear ("volume", "Volume", -24.0f, 12.0f, 0.0f, "dB", 1));

    noiseHeard = &add (Param::percent ("noise", "Noise heard", 0.0f));
    noiseCutoff = &add (Param::logarithmic ("noiseCutoff", "Noise cutoff", 30.0f, 20000.0f, 8000.0f, "Hz"));
    noiseResonance = &add (Param::percent ("noiseResonance", "Noise resonance", 0.0f));
    noiseAdsr[0] = &add (Param::logarithmic ("noiseAttack", "Noise attack", 1.0f, 10000.0f, 2.0f, "ms"));
    noiseAdsr[1] = &add (Param::logarithmic ("noiseDecay", "Noise decay", 5.0f, 20000.0f, 300.0f, "ms"));
    noiseAdsr[2] = &add (Param::percent ("noiseSustain", "Noise sustain", 0.0f));
    noiseAdsr[3] = &add (Param::logarithmic ("noiseRelease", "Noise release", 5.0f, 12000.0f, 200.0f, "ms"));
    for (int i = 0; i < numOps; ++i) noiseTo[i] = &add (Param::percent ("noiseTo" + juce::String (i + 1), "Noise changes " + opName (i), 0.0f));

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
    tables(); // made now, not when the first note is played
}

std::vector<Page> FmMatrixModule::panel()
{
    Graph matrix;
    matrix.type = Graph::Type::matrix;
    for (int to = 0; to < numOps; ++to)
    {
        matrix.rowNames.add (opName (to));
        for (int from = 0; from < numOps; ++from) matrix.cells.add ("mod" + juce::String (to + 1) + juce::String (from + 1));
        matrix.cells.add ("out" + juce::String (to + 1));
    }
    for (int from = 0; from < numOps; ++from) matrix.columnNames.add (opName (from));
    matrix.columnNames.add ("Heard");
    matrix.watched = matrix.cells;

    const auto envelopeGraph = [] (juce::StringArray adsr)
    {
        Graph g;
        g.type = Graph::Type::envelope;
        g.adsr = adsr;
        g.watched = g.adsr;
        return g;
    };
    const auto knobs = [] (const juce::String& id) -> std::vector<Control>
    {
        return { { id + "attack", "Attack" }, { id + "decay", "Decay" }, { id + "sustain", "Sustain" }, { id + "release", "Release" } };
    };

    std::vector<Page> pages;
    pages.push_back ({ "Matrix", {
        { { "Matrix: along each row, what changes that operator; the last column, how much of it is heard", 1.0f, {}, matrix } },
        { { "Voices", 1.0f, { { { "voices", "" } }, { { "glide", "Glide" }, { "touch", "Touch" }, { "volume", "Volume" } } } },
          { "Filter", 1.0f, { { { "filterType", "" } }, { { "cutoff", "Cutoff" }, { "resonance", "Resonance" }, { "keyTrack", "Key follow" } } } } } } });
    for (int i = 0; i < numOps; ++i)
    {
        const auto id = "op" + juce::String (i + 1);
        const auto envelope = envelopeGraph ({ id + "attack", id + "decay", id + "sustain", id + "release" });
        pages.push_back ({ opName (i), {
            { { "Pitch", 1.3f, { { { id + "coarse", "Ratio" }, { id + "fixed", "Fixed" } }, { { id + "fine", "Fine" }, { id + "detune", "Detune" }, { id + "hz", "Fixed pitch" } } } },
              { "Wave", 1.0f, { { { id + "wave", "" } }, { { id + "pan", "Place" } } } },
              { "Touch and keys", 0.8f, { {}, { { id + "touch", "Touch" }, { id + "keyScale", "Higher keys" } } } } },
            { { "Envelope of " + opName (i), 1.0f, { knobs (id) }, envelope } } } });
    }
    {
        std::vector<Control> to;
        for (int i = 0; i < numOps; ++i) to.push_back ({ "noiseTo" + juce::String (i + 1), opName (i) });
        pages.push_back ({ "Noise", {
            { { "Noise", 1.0f, { { { "noise", "Heard" }, { "noiseCutoff", "Cutoff" }, { "noiseResonance", "Resonance" } } } },
              { "How much it changes each operator", 1.6f, { to } } },
            { { "Envelope of the noise", 1.0f, { knobs ("noise") }, envelopeGraph ({ "noiseAttack", "noiseDecay", "noiseSustain", "noiseRelease" }) } } } });
        auto& line = pages.back().rows[1][0].lines[0];
        for (size_t i = 0; i < line.size(); ++i) line[i].param = juce::StringArray { "noiseAttack", "noiseDecay", "noiseSustain", "noiseRelease" }[(int) i];
    }
    // Each route from anything to anything, three to a row; a line holds knobs or selectors, not both
    std::vector<std::vector<Section>> routes (2);
    for (int k = 0; k < 6; ++k)
    {
        const auto id = "route" + juce::String (k + 1);
        routes[(size_t) k / 3].push_back ({ "Route " + juce::String (k + 1), 1.0f, { { { id + "from", "" }, { id + "to", "to" } }, { { id + "amount", "Amount" } } } });
    }
    pages.push_back ({ "Movement", {
        { { "LFO 1", 0.8f, { { { "lfo1shape", "" } }, { { "lfo1follow", "Tempo" } }, { { "lfo1rate", "Speed" } } } },
          { "LFO 2", 0.8f, { { { "lfo2shape", "" } }, { { "lfo2follow", "Tempo" } }, { { "lfo2rate", "Speed" } } } },
          { "Mod envelope", 1.2f, { { { "modAttack", "Attack" }, { "modDecay", "Decay" }, { "modSustain", "Sustain" }, { "modRelease", "Release" } } },
            envelopeGraph ({ "modAttack", "modDecay", "modSustain", "modRelease" }) } } } });
    pages.push_back ({ "Routes", routes });
    return pages;
}

//==============================================================================
float FmMatrixModule::Contour::next (bool gate)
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

void FmMatrixModule::Svf::run (float x, float g, float k, float& low, float& band, float& high)
{
    high = (x - (k + g) * s1 - s2) / (1.0f + g * (g + k));
    band = g * high + s1;
    low = g * band + s2;
    s1 = g * high + band;
    s2 = g * band + low;
}

float FmMatrixModule::random()
{
    seed = seed * 1664525u + 1013904223u;
    return (float) (juce::int32) seed * 4.6566129e-10f;
}

double FmMatrixModule::beatsOf (int choice) const
{
    static constexpr double beats[] { 0.0, 4.0, 2.0, 1.0, 2.0 / 3.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0 };
    return beats[juce::jlimit (0, 8, choice)];
}

float FmMatrixModule::lfoValue (int k, double turn) const
{
    const auto t = (float) turn;
    switch (lfoShape[k]->choiceIndex())
    {
        case 1:  return 1.0f - 4.0f * std::abs (t - 0.5f);
        case 2:  return 2.0f * t - 1.0f;
        case 3:  return 1.0f - 2.0f * t;
        case 4:  return t < 0.5f ? 1.0f : -1.0f;
        case 5:  return lfoHeld[(size_t) k];
        default: return std::sin (juce::MathConstants<float>::twoPi * t);
    }
}

//==============================================================================
void FmMatrixModule::prepareToPlay (double sr, int)
{
    rate = 2.0f * (float) sr;
    bend = wheel = channelPressure = 0.0f;
    pedal = false;
    fresh = true;
    mode = voiceMode->choiceIndex();
    for (auto& v : voices) v = {};
    reset();
}

void FmMatrixModule::reset()
{
    numHeld = 0;
    for (auto& v : voices) rest (v);
    for (auto& h : history) h.fill (0.0f);
    dc.fill (0.0f);
    quiet = 1 << 20;
}

void FmMatrixModule::rest (Voice& v)
{
    v.gate = v.sounding = false;
    for (auto& c : v.contours) c.level = 0.0f;
    v.modContour.level = v.noiseContour.level = v.noiseOut = 0.0f;
    v.noiseFilter = {};
    v.out.fill (0.0f);
    v.before.fill (0.0f);
    v.phase.fill (0.0f); // every note starts alike, as FM sounds are made to
    v.filters = {};
    v.pressure = 0.0f;
}

void FmMatrixModule::start (Voice& v, int key, int strength)
{
    v.key = key;
    v.goal = (float) key;
    v.velocity = (float) strength / 127.0f;
    if (! v.sounding) v.note = glide->natural() <= 2.0f ? v.goal : v.note;
    for (auto& c : v.contours) c.rising = true;
    v.modContour.rising = v.noiseContour.rising = true;
    v.gate = v.sounding = true;
    v.age = ++strikes;
}

void FmMatrixModule::playKey (int key, int strength)
{
    // The same key again, else a resting voice, else the one that was let go or struck first
    auto* best = &voices[0];
    const auto rank = [key] (const Voice& v) { return v.sounding && v.key == key ? 0 : ! v.sounding ? 1 : ! v.gate ? 2 : 3; };
    for (auto& v : voices)
        if (const auto a = rank (v), b = rank (*best); a < b || (a == b && v.age < best->age)) best = &v;
    if (! best->sounding) best->note = (float) key;
    start (*best, key, strength);
}

void FmMatrixModule::releaseUnheld()
{
    for (auto& v : voices)
        if (v.gate && std::none_of (held.begin(), held.begin() + numHeld, [&] (const Held& h) { return h.key == v.key; })) v.gate = false;
}

void FmMatrixModule::pickNote (bool pressed)
{
    auto& v = voices[0];
    if (numHeld == 0) { for (auto& x : voices) x.gate = false; return; }
    const auto& newest = held[(size_t) numHeld - 1];
    const auto changed = (float) newest.key != v.goal;
    if (pressed && (! v.gate || (mode == oneNote && changed))) start (v, newest.key, newest.velocity);
    v.key = newest.key;
    v.goal = (float) newest.key;
    if (glide->natural() <= 2.0f) v.note = v.goal;
}

void FmMatrixModule::handle (const juce::MidiMessage& m)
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
        held[(size_t) numHeld++] = { m.getNoteNumber(), m.getVelocity(), true };
        if (mode == chords) { playKey (m.getNoteNumber(), m.getVelocity()); releaseUnheld(); }
        else                pickNote (true);
    }
    else if (m.isNoteOff())
    {
        if (pedal) { for (auto& h : held) if (h.key == m.getNoteNumber()) h.down = false; return; }
        drop ([&] (const Held& h) { return h.key == m.getNoteNumber(); });
        if (mode == chords) releaseUnheld(); else pickNote (false);
    }
    else if (m.isSustainPedalOn()) pedal = true;
    else if (m.isSustainPedalOff())
    {
        pedal = false;
        drop ([] (const Held& h) { return ! h.down; });
        if (mode == chords) releaseUnheld(); else pickNote (false);
    }
    else if (m.isPitchWheel())         bend = (float) (m.getPitchWheelValue() - 8192) / 8192.0f * 2.0f;
    else if (m.isControllerOfType (1)) wheel = (float) m.getControllerValue() / 127.0f;
    else if (m.isChannelPressure())    channelPressure = (float) m.getChannelPressureValue() / 127.0f;
    else if (m.isAftertouch())
    {
        for (auto& v : voices) if (v.gate && v.key == m.getNoteNumber()) v.pressure = (float) m.getAfterTouchValue() / 127.0f;
    }
    else if (m.isAllNotesOff())        { numHeld = 0; releaseUnheld(); }
    else if (m.isAllSoundOff())        { pedal = false; reset(); }
}

void FmMatrixModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const auto total = buffer.getNumSamples();
    float* out[] { buffer.getWritePointer (0), buffer.getWritePointer (1) };

    if (const auto m = voiceMode->choiceIndex(); m != mode)
    {
        mode = m;
        numHeld = 0;
        for (auto& v : voices) v.gate = false; // they fade as they would when let go
    }

    // Read once a block: the knobs move slowly enough, and the matrix glides
    const auto stepOf = [this] (float ms) { return 1.0f - std::exp (-1.0f / (juce::jmax (0.1f, ms) * 0.001f * rate)); };
    std::array<float, numOps * numOps + numOps> set {};
    for (int to = 0; to < numOps; ++to)
    {
        for (int from = 0; from < numOps; ++from) set[(size_t) (to * numOps + from)] = depthOf (mods[(size_t) to][(size_t) from]->get()) * (from == to ? 0.25f : 1.0f);
        set[(size_t) (numOps * numOps + to)] = outs[(size_t) to]->get();
    }
    std::array<float, numOps + 1> noiseSet {};
    for (int n = 0; n < numOps; ++n) noiseSet[(size_t) n] = depthOf (noiseTo[n]->get());
    noiseSet[numOps] = noiseHeard->get();
    if (std::exchange (fresh, false)) { now = set; noiseNow = noiseSet; }
    const auto noisy = std::any_of (noiseSet.begin(), noiseSet.end(), [] (float x) { return x > 0.0f; })
                    || std::any_of (noiseNow.begin(), noiseNow.end(), [] (float x) { return x > 1.0e-5f; });
    const auto noiseG = std::tan (juce::MathConstants<float>::pi * juce::jmin (0.4f * rate, noiseCutoff->natural()) / rate), noiseK = 1.41f - 1.36f * noiseResonance->get();

    struct OpNow { float ratio, hz, panL, panR, touch, keyScale; int wave; bool fixed; };
    std::array<OpNow, numOps> o {};
    for (int i = 0; i < numOps; ++i)
    {
        const auto& p = ops[(size_t) i];
        const auto angle = juce::MathConstants<float>::pi * 0.25f * (1.0f + p.pan->natural());
        o[(size_t) i] = { ratioOf (p.coarse->choiceIndex(), p.fine->get()) * std::exp2 (p.detune->natural() / 1200.0f), p.hz->natural(),
                          1.41421356f * std::cos (angle), 1.41421356f * std::sin (angle), p.touch->get(), p.keyScale->natural() / 100.0f,
                          p.wave->choiceIndex(), p.fixed->isOn() };
        for (auto& v : voices)
        {
            auto& c = v.contours[(size_t) i];
            c.attack = stepOf (p.adsr[0]->natural() / 1.466f); // it aims beyond the top, and gets there in the time shown
            c.decay = stepOf (p.adsr[1]->natural() / 3.0f);
            c.sustain = p.adsr[2]->get();
            c.release = stepOf (p.adsr[3]->natural() / 4.6f);
        }
    }
    for (auto& v : voices)
    {
        v.modContour.attack = stepOf (modAdsr[0]->natural() / 1.466f);
        v.modContour.decay = stepOf (modAdsr[1]->natural() / 3.0f);
        v.modContour.sustain = modAdsr[2]->get();
        v.modContour.release = stepOf (modAdsr[3]->natural() / 4.6f);
        v.noiseContour.attack = stepOf (noiseAdsr[0]->natural() / 1.466f);
        v.noiseContour.decay = stepOf (noiseAdsr[1]->natural() / 3.0f);
        v.noiseContour.sustain = noiseAdsr[2]->get();
        v.noiseContour.release = stepOf (noiseAdsr[3]->natural() / 4.6f);
    }
    std::array<int, numSlots> from {}, to {};
    std::array<float, numSlots> amount {};
    for (int k = 0; k < numSlots; ++k)
    {
        from[(size_t) k] = slotFrom[k]->choiceIndex();
        to[(size_t) k] = slotTo[k]->choiceIndex();
        amount[(size_t) k] = slotAmount[k]->natural() / 100.0f;
    }

    const auto pi = juce::MathConstants<float>::pi;
    const auto knob = stepOf (12.0f);
    const auto slide = glide->natural() <= 2.0f ? 1.0f : stepOf (glide->natural() / 3.0f);
    const auto touchNow = touch->get();
    const auto loud = 0.25f * juce::Decibels::decibelsToGain (volume->natural());
    const auto blockDc = 1.0f - std::exp (-2.0f * pi * 8.0f / rate);
    const auto kind = filterType->choiceIndex();
    const auto base = std::log2 (cutoff->natural()), k = 2.0f - 1.95f * resonance->get(), follow = keyTrack->get();
    const auto& table = tables();
    constexpr int row = tableSize + 1;

    // Following the tempo, an LFO is pulled gently into place on the song's beat
    const auto sr = 0.5 * (double) rate;
    const auto tempo = juce::jmax (1.0, clock.tempo.load (std::memory_order_relaxed));
    const auto beat = clock.beat.load (std::memory_order_relaxed);
    std::array<double, 2> lfoStep {}, pulse {};
    for (int l = 0; l < 2; ++l)
    {
        pulse[(size_t) l] = beatsOf (lfoFollow[l]->choiceIndex());
        lfoStep[(size_t) l] = pulse[(size_t) l] > 0.0 ? tempo / 60.0 / pulse[(size_t) l] / sr : (double) lfoRate[l]->natural() / sr;
    }

    auto event = midi.begin();
    for (int i = 0; i < total; ++i)
    {
        for (; event != midi.end() && (*event).samplePosition <= i; ++event) handle ((*event).getMessage());

        auto any = false;
        for (auto& v : voices)
        {
            if (v.sounding && ! v.gate)
            {
                // Done when nothing that is heard is left
                auto left = 0.0f;
                for (int n = 0; n < numOps; ++n) if (now[(size_t) (numOps * numOps + n)] > 1.0e-3f) left = juce::jmax (left, v.contours[(size_t) n].level);
                if (noiseNow[numOps] > 1.0e-3f) left = juce::jmax (left, v.noiseContour.level);
                if (left < 1.0e-5f) rest (v);
            }
            any = any || v.sounding;
        }
        quiet = any ? 0 : quiet + 1;
        if (quiet > taps && std::abs (dc[0]) + std::abs (dc[1]) < 1.0e-6f)
        {
            dc.fill (0.0f);
            out[0][i] = out[1][i] = 0.0f;
            continue;
        }
        for (size_t c = 0; c < now.size(); ++c) now[c] += (set[c] - now[c]) * knob;
        if (noisy) for (size_t c = 0; c < noiseNow.size(); ++c) noiseNow[c] += (noiseSet[c] - noiseNow[c]) * knob;

        std::array<float, 2> lfos {};
        for (int l = 0; l < 2; ++l)
        {
            auto& turn = lfoTurn[(size_t) l];
            const auto before = turn;
            turn += lfoStep[(size_t) l];
            if (pulse[(size_t) l] > 0.0 && beat >= 0.0)
            {
                auto off = std::fmod ((beat + i * tempo / 60.0 / sr) / pulse[(size_t) l], 1.0) - turn;
                off -= std::round (off);
                turn += off * 0.002;
            }
            turn -= std::floor (turn);
            if (turn < before - 0.5) lfoHeld[(size_t) l] = random();
            lfos[(size_t) l] = lfoValue (l, turn);
        }

        float sums[2][2] {};
        for (auto& v : voices)
        {
            if (! v.sounding) continue;
            v.note += (v.goal - v.note) * slide;

            std::array<float, numTargets> moved {};
            for (int twice = 0; twice < 2; ++twice)
            {
                const auto modLevel = v.modContour.next (v.gate);
                if (twice == 0)
                {
                    const float sources[numSources] { 0.0f, lfos[0], lfos[1], modLevel, wheel, v.velocity,
                                                      juce::jlimit (-1.0f, 1.0f, (v.note - 60.0f) / 24.0f), juce::jmax (channelPressure, v.pressure) };
                    for (int s = 0; s < numSlots; ++s)
                        if (from[(size_t) s] != none) moved[(size_t) to[(size_t) s]] += sources[from[(size_t) s]] * amount[(size_t) s];
                }
                const auto pitch = v.note + bend + moved[toPitch] * 12.0f;
                const auto noteHz = 440.0f * std::exp2 ((pitch - 69.0f) / 12.0f);
                const auto fm = juce::jmax (0.0f, 1.0f + moved[toFm]);
                const auto strength = (1.0f - touchNow * (1.0f - v.velocity)) * juce::jmax (0.0f, 1.0f + moved[toVolume]);

                if (noisy)
                {
                    noiseSeed = noiseSeed * 1664525u + 1013904223u;
                    float low, band, highs;
                    v.noiseFilter.run ((float) (juce::int32) noiseSeed * 4.6566129e-10f, noiseG, noiseK, low, band, highs);
                    v.noiseOut = low * v.noiseContour.next (v.gate);
                }
                std::array<float, numOps> next {};
                for (int n = 0; n < numOps; ++n)
                {
                    const auto& op = o[(size_t) n];
                    const auto hz = op.fixed ? op.hz : noteHz * op.ratio;
                    const auto step = juce::jlimit (0.0f, 0.45f, hz / rate);
                    auto push = 0.0f;
                    for (int m = 0; m < numOps; ++m)
                        if (const auto depth = now[(size_t) (n * numOps + m)]; depth > 0.0f)
                            push += depth * (m == n ? 0.5f * (v.out[(size_t) m] + v.before[(size_t) m]) : v.out[(size_t) m]);
                    if (noisy) push += noiseNow[(size_t) n] * v.noiseOut;
                    auto x = v.phase[(size_t) n] + push * fm * (0.5f / pi);
                    x -= std::floor (x);
                    if (x >= 1.0f) x = 0.0f; // from a hair below nothing it is rounded up to one, which is past the table
                    const auto room = 0.4f / juce::jmax (1.0e-6f, step);
                    const auto level = room >= 64.0f ? 0 : room >= 16.0f ? 1 : room >= 4.0f ? 2 : 3;
                    const auto* t = table.data() + (size_t) ((op.wave * numLevels + level) * row);
                    const auto at = x * (float) tableSize;
                    const auto whole = (int) at;
                    const auto wave = t[whole] + (t[whole + 1] - t[whole]) * (at - (float) whole);
                    const auto keyed = juce::jlimit (0.0f, 4.0f, std::exp2 (-op.keyScale * (v.note - 60.0f) / 12.0f));
                    const auto gain = v.contours[(size_t) n].next (v.gate) * (1.0f - op.touch * (1.0f - v.velocity)) * keyed
                                    * juce::jlimit (0.0f, 2.0f, 1.0f + moved[(size_t) (toLevel1 + n)]);
                    next[(size_t) n] = wave * gain;
                    v.phase[(size_t) n] += step;
                    if (v.phase[(size_t) n] >= 1.0f) v.phase[(size_t) n] -= 1.0f;
                }
                v.before = v.out;
                v.out = next;

                float side[2] {};
                for (int n = 0; n < numOps; ++n)
                    if (const auto heard = now[(size_t) (numOps * numOps + n)]; heard > 0.0f)
                    {
                        side[0] += next[(size_t) n] * heard * o[(size_t) n].panL;
                        side[1] += next[(size_t) n] * heard * o[(size_t) n].panR;
                    }
                if (noisy) for (auto& s : side) s += v.noiseOut * noiseNow[numOps];
                if (moved[toPan] != 0.0f)
                {
                    const auto p = juce::jlimit (-1.0f, 1.0f, moved[toPan]);
                    side[0] *= 1.0f - juce::jmax (0.0f, p);
                    side[1] *= 1.0f + juce::jmin (0.0f, p);
                }
                if (kind > 0)
                {
                    const auto octaves = base + follow * (v.note - 60.0f) / 12.0f + moved[toFilter] * 4.0f;
                    const auto g = std::tan (pi * juce::jlimit (15.0f, 0.22f * rate, std::exp2 (octaves)) / rate);
                    for (size_t ch = 0; ch < 2; ++ch)
                    {
                        float lo, band, hi;
                        v.filters[ch].run (side[ch], g, k, lo, band, hi);
                        side[ch] = kind == 1 ? lo : kind == 2 ? band * k : hi;
                    }
                }
                sums[0][twice] += side[0] * strength;
                sums[1][twice] += side[1] * strength;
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

} // namespace ek

namespace ek
{

//==============================================================================
const std::vector<FmMatrixSound>& fmMatrixSounds()
{
    // Ratios count from 0: 0.25, 0.5, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 24, 32
    enum { r025, r05, r1, r2, r3, r4, r5, r6, r7, r8, r9, r10, r11, r12, r13, r14, r15, r16, r24, r32 };
    enum { sine, triangle, saw, square, halfSine, bumps, richSine, narrowPulse };
    enum { off, lfo1, lfo2, modEnv, modWheel, touched, key, pressure };
    enum { pitch, levelA, levelB, levelC, levelD, levelE, levelF, allFm, filter, place, loudness };
    enum { chordsMode, oneNoteMode, legatoMode };
    enum { noFilter, lowPass, bandPass, highPass };
    enum { follows = 0, whole, half, quarter, quarterT, eighth, eighthT, sixteenth, sixteenthT };
    static const std::vector<FmMatrixSound> sounds {
        // Keys
        { "Tine Piano", "FM Matrix keys", { { "op1decay", 4000 }, { "op1sustain", 0.1f }, { "op1release", 400 }, { "op1pan", -0.3f },
            { "op2coarse", r14 }, { "op2decay", 250 }, { "op2sustain", 0 }, { "op2touch", 0.8f }, { "mod12", 0.28f },
            { "op3detune", 4 }, { "op3decay", 4000 }, { "op3sustain", 0.1f }, { "op3release", 400 }, { "op3pan", 0.3f }, { "out3", 0.8f }, { "out1", 0.8f },
            { "op4decay", 1800 }, { "op4sustain", 0.1f }, { "op4touch", 0.6f }, { "mod34", 0.4f }, { "volume", -1 } } },
        { "Glass Piano", "FM Matrix keys", { { "op1decay", 3500 }, { "op1sustain", 0.1f }, { "op1release", 500 },
            { "op2coarse", r3 }, { "op2decay", 1200 }, { "op2sustain", 0 }, { "op2touch", 0.7f }, { "mod12", 0.38f },
            { "op3coarse", r2 }, { "op3decay", 2500 }, { "op3sustain", 0 }, { "out3", 0.35f }, { "op4coarse", r7 }, { "op4decay", 900 }, { "op4sustain", 0 }, { "mod34", 0.25f },
            { "volume", -1 } } },
        { "Digital Clav", "FM Matrix keys", { { "op1decay", 900 }, { "op1sustain", 0.2f }, { "op1release", 120 }, { "op2wave", saw }, { "op2decay", 300 }, { "op2sustain", 0.15f },
            { "op2touch", 0.6f }, { "mod12", 0.45f }, { "op3coarse", r3 }, { "op3decay", 120 }, { "op3sustain", 0 }, { "mod13", 0.2f }, { "volume", 2 } } },
        { "FM Organ", "FM Matrix keys", { { "op1sustain", 1 }, { "op1release", 80 }, { "op1touch", 0 }, { "op2coarse", r2 }, { "op2sustain", 1 }, { "op2release", 80 }, { "op2touch", 0 },
            { "out2", 0.55f }, { "op3coarse", r4 }, { "op3sustain", 1 }, { "op3release", 80 }, { "op3touch", 0 }, { "out3", 0.35f },
            { "op4coarse", r1 }, { "op4sustain", 1 }, { "op4release", 80 }, { "mod44", 0.45f }, { "out4", 0.2f }, { "touch", 0 }, { "volume", -2 } } },
        { "Electric Grand", "FM Matrix keys", { { "op1decay", 5000 }, { "op1sustain", 0.05f }, { "op1release", 500 }, { "op2coarse", r1 }, { "op2decay", 1500 }, { "op2sustain", 0.1f },
            { "op2touch", 0.7f }, { "mod12", 0.42f }, { "op3coarse", r2 }, { "op3decay", 3000 }, { "op3sustain", 0 }, { "out3", 0.4f }, { "op4coarse", r6 }, { "op4decay", 400 },
            { "op4sustain", 0 }, { "mod34", 0.3f }, { "volume", 0 } } },

        // Bells
        { "Tubular Bell", "FM Matrix bells", { { "op1decay", 7000 }, { "op1sustain", 0 }, { "op1release", 3000 }, { "op2coarse", r3 }, { "op2fine", 0.166f }, { "op2decay", 5000 },
            { "op2sustain", 0 }, { "mod12", 0.45f }, { "op3coarse", r2 }, { "op3detune", 6 }, { "op3decay", 5000 }, { "op3sustain", 0 }, { "op3release", 2500 }, { "out3", 0.4f },
            { "op4coarse", r7 }, { "op4decay", 2500 }, { "op4sustain", 0 }, { "mod34", 0.3f }, { "volume", 1 } } },
        { "Crystal Bell", "FM Matrix bells", { { "op1decay", 5000 }, { "op1sustain", 0 }, { "op1release", 2500 }, { "op2coarse", r7 }, { "op2fine", 0.41f }, { "op2decay", 3000 },
            { "op2sustain", 0 }, { "mod12", 0.32f }, { "op3coarse", r4 }, { "op3decay", 2000 }, { "op3sustain", 0 }, { "out3", 0.3f }, { "op3pan", 0.5f }, { "op1pan", -0.3f },
            { "volume", 1 } } },
        { "Music Box", "FM Matrix bells", { { "op1coarse", r2 }, { "op1decay", 2500 }, { "op1sustain", 0 }, { "op1release", 1200 }, { "op2coarse", r8 }, { "op2decay", 900 },
            { "op2sustain", 0 }, { "mod12", 0.25f }, { "op1keyScale", 30 }, { "volume", 4 } } },
        { "Gamelan", "FM Matrix bells", { { "op1decay", 4000 }, { "op1sustain", 0 }, { "op1release", 2000 }, { "op2coarse", r2 }, { "op2fine", 0.38f }, { "op2decay", 2500 },
            { "op2sustain", 0 }, { "mod12", 0.4f }, { "op3coarse", r5 }, { "op3fine", 0.08f }, { "op3decay", 1500 }, { "op3sustain", 0 }, { "out3", 0.35f },
            { "op4coarse", r1 }, { "op4fine", 0.5f }, { "op4decay", 800 }, { "op4sustain", 0 }, { "mod34", 0.35f }, { "volume", 1 } } },

        // Basses
        { "Solid FM Bass", "FM Matrix basses", { { "op1coarse", r05 }, { "op1decay", 1500 }, { "op1sustain", 0.6f }, { "op1release", 100 }, { "op2coarse", r05 }, { "op2decay", 400 },
            { "op2sustain", 0.2f }, { "mod12", 0.5f }, { "mod22", 0.35f }, { "voices", oneNoteMode }, { "volume", 1 } } },
        { "Slap Bass", "FM Matrix basses", { { "op1decay", 1200 }, { "op1sustain", 0.3f }, { "op1release", 90 }, { "op2decay", 160 }, { "op2sustain", 0.1f }, { "op2touch", 0.8f },
            { "mod12", 0.6f }, { "op3coarse", r3 }, { "op3decay", 60 }, { "op3sustain", 0 }, { "mod13", 0.25f }, { "voices", oneNoteMode }, { "volume", 2 } } },
        { "Wobble FM Bass", "FM Matrix basses", { { "op1coarse", r05 }, { "op1sustain", 1 }, { "op1release", 100 }, { "op2coarse", r05 }, { "op2sustain", 1 }, { "mod12", 0.45f },
            { "route1from", lfo1 }, { "route1to", allFm }, { "route1amount", -90 }, { "lfo1shape", 1 }, { "lfo1follow", eighth }, { "voices", oneNoteMode } } },
        { "Sub Growl", "FM Matrix basses", { { "op1coarse", r05 }, { "op1sustain", 1 }, { "op1release", 100 }, { "op2wave", saw }, { "op2coarse", r05 }, { "op2sustain", 1 },
            { "mod12", 0.3f }, { "route1from", modWheel }, { "route1to", allFm }, { "route1amount", 100 }, { "voices", legatoMode }, { "glide", 40 } } },
        { "Pluck Bass", "FM Matrix basses", { { "op1coarse", r05 }, { "op1decay", 700 }, { "op1sustain", 0 }, { "op1release", 120 }, { "op2coarse", r1 }, { "op2decay", 150 },
            { "op2sustain", 0 }, { "mod12", 0.55f }, { "voices", oneNoteMode }, { "volume", 4 } } },

        // Pads
        { "Breathing Pad", "FM Matrix pads", { { "op1attack", 800 }, { "op1sustain", 1 }, { "op1release", 2000 }, { "op1pan", -0.4f }, { "op2coarse", r2 }, { "op2sustain", 1 },
            { "mod12", 0.3f }, { "op3detune", 7 }, { "op3attack", 900 }, { "op3sustain", 1 }, { "op3release", 2000 }, { "op3pan", 0.4f }, { "out3", 0.8f },
            { "op4sustain", 1 }, { "mod34", 0.25f }, { "route1from", lfo2 }, { "route1to", levelB }, { "route1amount", 100 }, { "route2from", lfo2 }, { "route2to", levelD },
            { "route2amount", -100 }, { "lfo2rate", 0.2f }, { "volume", -1 } } },
        { "Evolving Spectrum", "FM Matrix pads", { { "op1attack", 600 }, { "op1sustain", 1 }, { "op1release", 2500 }, { "op2coarse", r3 }, { "op2sustain", 0.5f }, { "mod12", 0.25f },
            { "op3coarse", r5 }, { "op3sustain", 0.5f }, { "mod13", 0.2f }, { "op4coarse", r7 }, { "op4attack", 3000 }, { "op4sustain", 1 }, { "mod14", 0.18f },
            { "route1from", lfo1 }, { "route1to", levelB }, { "route1amount", 100 }, { "route2from", lfo2 }, { "route2to", levelC }, { "route2amount", 100 },
            { "lfo1rate", 0.13f }, { "lfo2rate", 0.21f }, { "volume", 1 } } },
        { "Warm FM Strings", "FM Matrix pads", { { "op1wave", saw }, { "op1attack", 300 }, { "op1sustain", 1 }, { "op1release", 900 }, { "op1pan", -0.5f },
            { "op2wave", saw }, { "op2detune", 9 }, { "op2attack", 350 }, { "op2sustain", 1 }, { "op2release", 900 }, { "op2pan", 0.5f }, { "out2", 1 },
            { "op3sustain", 1 }, { "mod13", 0.12f }, { "mod23", 0.0f }, { "filterType", lowPass }, { "cutoff", 2800 }, { "route1from", lfo1 }, { "route1to", pitch },
            { "route1amount", 1 }, { "lfo1rate", 5.5f }, { "volume", -3 } } },
        { "Glass Choir", "FM Matrix pads", { { "op1wave", triangle }, { "op1attack", 500 }, { "op1sustain", 1 }, { "op1release", 1800 }, { "op2coarse", r4 }, { "op2sustain", 0.6f },
            { "mod12", 0.18f }, { "op3coarse", r2 }, { "op3wave", bumps }, { "op3attack", 700 }, { "op3sustain", 1 }, { "op3release", 1800 }, { "out3", 0.4f }, { "op3pan", 0.5f },
            { "op1pan", -0.3f }, { "volume", 1 } } },

        // Leads
        { "Bright FM Lead", "FM Matrix leads", { { "op1sustain", 1 }, { "op1release", 200 }, { "op2sustain", 0.8f }, { "mod12", 0.5f }, { "mod22", 0.45f }, { "voices", legatoMode },
            { "glide", 50 }, { "route1from", lfo1 }, { "route1to", pitch }, { "route1amount", 2 }, { "volume", -2 } } },
        { "Sweeping Lead", "FM Matrix leads", { { "op1sustain", 1 }, { "op1release", 200 }, { "op2coarse", r2 }, { "op2sustain", 1 }, { "mod12", 0.7f }, { "route1from", modEnv },
            { "route1to", allFm }, { "route1amount", 100 }, { "modDecay", 900 }, { "voices", legatoMode }, { "glide", 30 }, { "volume", -3 } } },
        { "Hollow Square Lead", "FM Matrix leads", { { "op1wave", square }, { "op1sustain", 1 }, { "op1release", 200 }, { "op2coarse", r2 }, { "op2sustain", 1 }, { "mod12", 0.2f },
            { "voices", legatoMode }, { "route1from", lfo1 }, { "route1to", pitch }, { "route1amount", 2 }, { "volume", -5 } } },
        { "Pressure Brass", "FM Matrix leads", { { "op1attack", 40 }, { "op1sustain", 1 }, { "op1release", 200 }, { "op2attack", 80 }, { "op2sustain", 0.8f }, { "mod12", 0.35f },
            { "route1from", touched }, { "route1to", allFm }, { "route1amount", 60 }, { "route2from", pressure }, { "route2to", allFm }, { "route2amount", 80 },
            { "op3detune", 6 }, { "op3attack", 40 }, { "op3sustain", 1 }, { "out3", 0.7f }, { "op4sustain", 0.8f }, { "mod34", 0.3f }, { "volume", -2 } } },

        // Plucks and hits
        { "Harp Pluck", "FM Matrix plucks", { { "op1decay", 1500 }, { "op1sustain", 0 }, { "op1release", 800 }, { "op2coarse", r4 }, { "op2decay", 250 }, { "op2sustain", 0 },
            { "mod12", 0.35f }, { "volume", 2 } } },
        { "Kalimba", "FM Matrix plucks", { { "op1decay", 900 }, { "op1sustain", 0 }, { "op1release", 500 }, { "op2coarse", r7 }, { "op2decay", 120 }, { "op2sustain", 0 },
            { "mod12", 0.45f }, { "op1keyScale", 20 }, { "volume", 2 } } },
        { "Metal Hit", "FM Matrix plucks", { { "op1decay", 1200 }, { "op1sustain", 0 }, { "op1release", 600 }, { "op2coarse", r1 }, { "op2fine", 0.41f }, { "op2decay", 500 },
            { "op2sustain", 0 }, { "mod12", 0.75f }, { "op3coarse", r3 }, { "op3fine", 0.17f }, { "op3decay", 300 }, { "op3sustain", 0 }, { "mod23", 0.5f }, { "volume", 2 } } },
        { "Formant Voice", "FM Matrix plucks", { { "op1attack", 60 }, { "op1sustain", 1 }, { "op1release", 300 }, { "op2sustain", 0.8f }, { "mod12", 0.15f }, { "op3coarse", r6 },
            { "op3attack", 80 }, { "op3sustain", 1 }, { "op3release", 300 }, { "op3keyScale", 60 }, { "out3", 0.3f }, { "op4coarse", r10 }, { "op4attack", 80 }, { "op4sustain", 1 },
            { "op4keyScale", 80 }, { "out4", 0.12f }, { "route1from", lfo1 }, { "route1to", pitch }, { "route1amount", 2 }, { "volume", -1 } } },

        // More of each
        { "Suitcase FM", "FM Matrix keys", { { "op1decay", 4500 }, { "op1sustain", 0.08f }, { "op1release", 350 }, { "op1pan", -0.25f }, { "op2coarse", r1 }, { "op2decay", 1800 }, { "op2sustain", 0.1f }, { "op2touch", 0.8f }, { "mod12", 0.35f }, { "op3detune", 5 }, { "op3decay", 4500 }, { "op3sustain", 0.08f }, { "op3release", 350 },
            { "op3pan", 0.25f }, { "out3", 0.7f }, { "out1", 0.8f }, { "op4coarse", r10 }, { "op4decay", 180 }, { "op4sustain", 0 }, { "op4touch", 0.9f }, { "mod34", 0.2f }, { "route1from", lfo1 }, { "route1to", place }, { "route1amount", 35 }, { "lfo1rate", 4.5f }, { "volume", 0 } } },
        { "Toy Piano", "FM Matrix keys", { { "op1coarse", r2 }, { "op1decay", 1400 }, { "op1sustain", 0 }, { "op1release", 250 }, { "op2coarse", r5 }, { "op2fine", 0.2f }, { "op2decay", 500 }, { "op2sustain", 0 }, { "op2touch", 0.6f }, { "mod12", 0.3f }, { "op3coarse", r1 }, { "op3decay", 900 }, { "op3sustain", 0 }, { "out3", 0.4f },
            { "volume", 1.5f } } },
        { "Reed Organ", "FM Matrix keys", { { "op1attack", 25 }, { "op1sustain", 1 }, { "op1release", 100 }, { "op1touch", 0.1f }, { "op2sustain", 1 }, { "op2touch", 0.1f }, { "mod12", 0.4f }, { "mod22", 0.4f }, { "op3coarse", r2 }, { "op3attack", 35 }, { "op3sustain", 1 }, { "op3release", 100 }, { "out3", 0.4f }, { "op3detune", 5 },
            { "touch", 0.1f }, { "volume", -2 } } },

        { "Church Bell", "FM Matrix bells", { { "op1coarse", r05 }, { "op1decay", 9000 }, { "op1sustain", 0 }, { "op1release", 4000 }, { "op2coarse", r1 }, { "op2fine", 0.19f }, { "op2decay", 7000 }, { "op2sustain", 0 }, { "mod12", 0.5f }, { "op3coarse", r1 }, { "op3detune", 8 }, { "op3decay", 6000 }, { "op3sustain", 0 },
            { "op3release", 3000 }, { "out3", 0.4f }, { "op4coarse", r2 }, { "op4fine", 0.75f }, { "op4decay", 3000 }, { "op4sustain", 0 }, { "mod34", 0.35f }, { "volume", 1 } } },
        { "Thumb Piano", "FM Matrix bells", { { "op1decay", 1100 }, { "op1sustain", 0 }, { "op1release", 500 }, { "op2coarse", r5 }, { "op2fine", 0.4f }, { "op2decay", 90 }, { "op2sustain", 0 }, { "op2touch", 0.8f }, { "mod12", 0.45f }, { "op3coarse", r3 }, { "op3decay", 250 }, { "op3sustain", 0 }, { "out3", 0.15f }, { "op1keyScale", 20 },
            { "volume", 2.5f } } },
        { "Steel Pan", "FM Matrix bells", { { "op1attack", 4 }, { "op1decay", 1600 }, { "op1sustain", 0 }, { "op1release", 700 }, { "op2coarse", r2 }, { "op2decay", 800 }, { "op2sustain", 0 }, { "mod12", 0.35f }, { "op3coarse", r2 }, { "op3fine", 0.01f }, { "op3attack", 12 }, { "op3decay", 1200 }, { "op3sustain", 0 }, { "op3release", 500 },
            { "out3", 0.45f }, { "op4coarse", r3 }, { "op4decay", 300 }, { "op4sustain", 0 }, { "mod34", 0.3f }, { "volume", 0 } } },

        { "Dark Reese FM", "FM Matrix basses", { { "op1coarse", r05 }, { "op1wave", saw }, { "op1sustain", 1 }, { "op1release", 120 }, { "op1detune", -9 }, { "op2coarse", r05 }, { "op2wave", saw }, { "op2sustain", 1 }, { "op2release", 120 }, { "op2detune", 9 }, { "out2", 1 }, { "filterType", lowPass }, { "cutoff", 600 },
            { "voices", legatoMode }, { "glide", 40 }, { "volume", -1 } } },
        { "Wood Bass", "FM Matrix basses", { { "op1coarse", r05 }, { "op1decay", 1300 }, { "op1sustain", 0.15f }, { "op1release", 140 }, { "op2coarse", r05 }, { "op2decay", 220 }, { "op2sustain", 0 }, { "op2touch", 0.6f }, { "mod12", 0.4f }, { "op3coarse", r4 }, { "op3fine", 0.3f }, { "op3decay", 45 }, { "op3sustain", 0 },
            { "mod13", 0.25f }, { "voices", oneNoteMode }, { "volume", 4 } } },

        { "Hollow Wind", "FM Matrix pads", { { "op1attack", 700 }, { "op1sustain", 1 }, { "op1release", 1800 }, { "op2coarse", r2 }, { "op2attack", 900 }, { "op2sustain", 1 }, { "mod12", 0.2f }, { "op3coarse", r3 }, { "op3attack", 1200 }, { "op3sustain", 1 }, { "op3release", 1800 }, { "out3", 0.25f }, { "route1from", lfo2 },
            { "route1to", levelC }, { "route1amount", 80 }, { "lfo2rate", 0.3f }, { "volume", 0 } } },
        { "Copper Sky", "FM Matrix pads", { { "op1attack", 900 }, { "op1sustain", 1 }, { "op1release", 2800 }, { "op1pan", -0.5f }, { "op2coarse", r1 }, { "op2detune", 5 }, { "op2attack", 2500 }, { "op2sustain", 1 }, { "mod12", 0.4f }, { "op3coarse", r1 }, { "op3detune", -6 }, { "op3attack", 1100 }, { "op3sustain", 1 },
            { "op3release", 2800 }, { "op3pan", 0.5f }, { "out3", 0.9f }, { "op4coarse", r3 }, { "op4attack", 4000 }, { "op4sustain", 0.8f }, { "mod34", 0.25f }, { "volume", -2 } } },

        { "FM Trumpet", "FM Matrix leads", { { "op1attack", 25 }, { "op1sustain", 0.9f }, { "op1release", 150 }, { "op2attack", 70 }, { "op2decay", 600 }, { "op2sustain", 0.7f }, { "op2touch", 0.6f }, { "mod12", 0.55f }, { "mod22", 0.2f }, { "voices", legatoMode }, { "glide", 25 }, { "route1from", lfo1 }, { "route1to", pitch },
            { "route1amount", 1 }, { "lfo1rate", 5.3f }, { "volume", -1 } } },
        { "Glass Flute", "FM Matrix leads", { { "op1attack", 40 }, { "op1sustain", 1 }, { "op1release", 220 }, { "op2coarse", r2 }, { "op2attack", 10 }, { "op2decay", 150 }, { "op2sustain", 0.25f }, { "mod12", 0.25f }, { "op3coarse", r4 }, { "op3attack", 60 }, { "op3sustain", 0.8f }, { "op3release", 180 }, { "out3", 0.08f },
            { "voices", legatoMode }, { "glide", 40 }, { "route1from", lfo1 }, { "route1to", pitch }, { "route1amount", 1 }, { "volume", 0 } } },
        { "Feedback Scream", "FM Matrix leads", { { "op1sustain", 1 }, { "op1release", 180 }, { "mod11", 0.5f }, { "op2coarse", r2 }, { "op2sustain", 1 }, { "op2release", 180 }, { "mod22", 0.55f }, { "out2", 0.35f }, { "route1from", modWheel }, { "route1to", allFm }, { "route1amount", 50 }, { "voices", legatoMode }, { "glide", 70 },
            { "volume", -2 } } },

        { "Velvet Tines", "FM Matrix keys", { { "op1decay", 5000 }, { "op1sustain", 0.05f }, { "op1release", 350 }, { "op1pan", -0.3f }, { "op1touch", 0.5f },
            { "op2coarse", r1 }, { "op2decay", 1200 }, { "op2sustain", 0.1f }, { "op2touch", 0.9f }, { "mod12", 0.22f }, { "op3decay", 5000 }, { "op3sustain", 0.05f },
            { "op3release", 350 }, { "op3detune", -5 }, { "op3pan", 0.3f }, { "op3touch", 0.5f }, { "op4coarse", r14 }, { "op4decay", 120 }, { "op4sustain", 0 },
            { "op4touch", 1 }, { "mod34", 0.12f }, { "out3", 0.9f } } },
        { "Wurly Bark", "FM Matrix keys", { { "op1decay", 2200 }, { "op1sustain", 0.05f }, { "op1release", 200 }, { "op2coarse", r1 }, { "op2decay", 600 },
            { "op2sustain", 0.2f }, { "op2touch", 1 }, { "op2wave", halfSine }, { "mod12", 0.45f }, { "op3coarse", r2 }, { "op3decay", 700 }, { "op3sustain", 0 },
            { "op3touch", 0.8f }, { "out3", 0.25f }, { "mod31", 0.1f }, { "filterType", lowPass }, { "cutoff", 5000 }, { "route1from", lfo1 }, { "route1to", loudness },
            { "route1amount", 15 } } },
        { "Pipe Dreams", "FM Matrix keys", { { "op1sustain", 1 }, { "op1release", 90 }, { "op1touch", 0 }, { "op2coarse", r2 }, { "op2sustain", 1 }, { "op2release", 90 },
            { "op2touch", 0 }, { "op3coarse", r4 }, { "op3sustain", 1 }, { "op3release", 90 }, { "op3touch", 0 }, { "op4coarse", r8 }, { "op4sustain", 1 },
            { "op4release", 70 }, { "op4touch", 0 }, { "out2", 0.7f }, { "out3", 0.5f }, { "out4", 0.3f }, { "op5coarse", r3 }, { "op5sustain", 0 }, { "op5decay", 40 },
            { "out5", 0.3f }, { "route1from", lfo2 }, { "route1to", pitch }, { "route1amount", 0.1f } } },
        { "Plucked Clavier", "FM Matrix keys", { { "op1wave", richSine }, { "op1decay", 900 }, { "op1sustain", 0 }, { "op1release", 70 }, { "op1touch", 0.7f },
            { "op2coarse", r3 }, { "op2decay", 250 }, { "op2sustain", 0 }, { "op2touch", 0.9f }, { "mod12", 0.4f }, { "mod11", 0.2f }, { "op3coarse", r2 },
            { "op3decay", 500 }, { "op3sustain", 0 }, { "op3release", 60 }, { "out3", 0.4f }, { "filterType", highPass }, { "cutoff", 250 } } },
        { "Dry Marimba", "FM Matrix keys", { { "op1decay", 350 }, { "op1sustain", 0 }, { "op1release", 250 }, { "op1touch", 0.6f }, { "op2coarse", r4 },
            { "op2decay", 70 }, { "op2sustain", 0 }, { "op2touch", 0.8f }, { "mod12", 0.3f }, { "op3coarse", r10 }, { "op3decay", 40 }, { "op3sustain", 0 },
            { "op3touch", 1 }, { "out3", 0.2f } } },
        { "Small Church", "FM Matrix keys", { { "op1wave", richSine }, { "op1sustain", 1 }, { "op1attack", 20 }, { "op1release", 250 }, { "op1touch", 0 },
            { "op2coarse", r2 }, { "op2sustain", 1 }, { "op2attack", 30 }, { "op2release", 250 }, { "op2touch", 0 }, { "out2", 0.6f }, { "op3coarse", r05 },
            { "op3sustain", 1 }, { "op3attack", 40 }, { "op3release", 300 }, { "op3touch", 0 }, { "out3", 0.6f }, { "op4coarse", r6 }, { "op4sustain", 1 },
            { "op4attack", 20 }, { "op4release", 150 }, { "out4", 0.15f }, { "noise", 0.03f }, { "noiseSustain", 1 }, { "noiseCutoff", 2000 } } },
        { "Frosted Keys", "FM Matrix keys", { { "op1decay", 2500 }, { "op1sustain", 0 }, { "op1release", 900 }, { "op1pan", -0.5f }, { "op2coarse", r7 },
            { "op2decay", 500 }, { "op2sustain", 0 }, { "op2touch", 0.8f }, { "mod12", 0.18f }, { "op3coarse", r3 }, { "op3detune", 6 }, { "op3decay", 1500 },
            { "op3sustain", 0 }, { "op3release", 900 }, { "op3pan", 0.5f }, { "op4coarse", r11 }, { "op4decay", 250 }, { "op4sustain", 0 }, { "mod34", 0.2f },
            { "out3", 0.5f }, { "filterType", highPass }, { "cutoff", 300 } } },
        { "Dulcimer Matrix", "FM Matrix keys", { { "op1decay", 1400 }, { "op1sustain", 0 }, { "op1release", 900 }, { "op1pan", -0.4f }, { "op2coarse", r3 },
            { "op2decay", 180 }, { "op2sustain", 0 }, { "op2touch", 0.7f }, { "mod12", 0.5f }, { "op3detune", 8 }, { "op3decay", 1500 }, { "op3sustain", 0 },
            { "op3release", 900 }, { "op3pan", 0.4f }, { "op4coarse", r5 }, { "op4decay", 140 }, { "op4sustain", 0 }, { "mod34", 0.4f }, { "out3", 1 }, { "touch", 0.6f } } },

        { "Temple Gong", "FM Matrix bells", { { "op1coarse", r05 }, { "op1decay", 9000 }, { "op1sustain", 0 }, { "op1release", 5000 }, { "op2coarse", r1 },
            { "op2fine", 0.41f }, { "op2decay", 8000 }, { "op2sustain", 0 }, { "op2release", 5000 }, { "mod12", 0.45f }, { "op3coarse", r1 }, { "op3fine", 0.19f },
            { "op3decay", 7000 }, { "op3sustain", 0 }, { "op3release", 4000 }, { "op3pan", 0.4f }, { "op4coarse", r2 }, { "op4fine", 0.67f }, { "op4decay", 3000 },
            { "op4sustain", 0 }, { "mod34", 0.4f }, { "out3", 0.7f }, { "op1attack", 15 } } },
        { "Ice Cream Van", "FM Matrix bells", { { "op1coarse", r2 }, { "op1decay", 900 }, { "op1sustain", 0 }, { "op1release", 800 }, { "op2coarse", r6 },
            { "op2fine", 0.8f }, { "op2decay", 300 }, { "op2sustain", 0 }, { "mod12", 0.2f }, { "op3coarse", r8 }, { "op3decay", 250 }, { "op3sustain", 0 },
            { "op3release", 250 }, { "out3", 0.2f }, { "route1from", lfo1 }, { "route1to", pitch }, { "route1amount", 0.15f }, { "lfo1rate", 6 } } },
        { "Bowed Glass", "FM Matrix bells", { { "op1coarse", r2 }, { "op1attack", 500 }, { "op1sustain", 1 }, { "op1release", 1800 }, { "op2coarse", r5 },
            { "op2fine", 0.4f }, { "op2attack", 800 }, { "op2sustain", 0.6f }, { "op2release", 1500 }, { "mod12", 0.1f }, { "op3coarse", r6 }, { "op3attack", 700 },
            { "op3sustain", 0.5f }, { "op3release", 2000 }, { "op3pan", 0.5f }, { "out3", 0.3f }, { "route1from", lfo2 }, { "route1to", loudness }, { "route1amount", 20 },
            { "lfo2rate", 0.4f } } },
        { "Handbells", "FM Matrix bells", { { "op1coarse", r1 }, { "op1decay", 3500 }, { "op1sustain", 0 }, { "op1release", 2500 }, { "op2coarse", r3 },
            { "op2fine", 0.01f }, { "op2decay", 2500 }, { "op2sustain", 0 }, { "out2", 0.4f }, { "op3coarse", r5 }, { "op3fine", 0.4f }, { "op3decay", 1200 },
            { "op3sustain", 0 }, { "out3", 0.25f }, { "op4coarse", r2 }, { "op4fine", 0.76f }, { "op4decay", 600 }, { "op4sustain", 0 }, { "mod14", 0.25f } } },
        { "Alarm Bell", "FM Matrix bells", { { "op1coarse", r4 }, { "op1decay", 400 }, { "op1sustain", 0.5f }, { "op1release", 300 }, { "op2coarse", r3 },
            { "op2fine", 0.55f }, { "op2sustain", 1 }, { "op2release", 300 }, { "mod12", 0.6f }, { "route1from", lfo1 }, { "route1to", loudness }, { "route1amount", 80 },
            { "lfo1shape", 3 }, { "lfo1rate", 14 }, { "op3coarse", r7 }, { "op3fine", 0.3f }, { "op3sustain", 0.6f }, { "op3decay", 300 }, { "out3", 0.3f } } },
        { "Raindrops On Tin", "FM Matrix bells", { { "op1coarse", r3 }, { "op1decay", 150 }, { "op1sustain", 0 }, { "op1release", 140 }, { "op1touch", 0.6f },
            { "op2coarse", r7 }, { "op2fine", 0.35f }, { "op2decay", 60 }, { "op2sustain", 0 }, { "mod12", 0.6f }, { "op3coarse", r1 }, { "op3fine", 0.5f },
            { "op3decay", 300 }, { "op3sustain", 0 }, { "op3release", 250 }, { "op3pan", 0.6f }, { "op4coarse", r9 }, { "op4decay", 50 }, { "op4sustain", 0 },
            { "mod34", 0.4f }, { "out3", 0.6f } } },
        { "Dark Carillon", "FM Matrix bells", { { "op1coarse", r05 }, { "op1decay", 6000 }, { "op1sustain", 0 }, { "op1release", 3500 }, { "op2coarse", r1 },
            { "op2fine", 0.2f }, { "op2decay", 5000 }, { "op2sustain", 0 }, { "mod12", 0.3f }, { "op3coarse", r1 }, { "op3detune", -7 }, { "op3decay", 5000 },
            { "op3sustain", 0 }, { "op3release", 3500 }, { "out3", 0.6f }, { "op4coarse", r2 }, { "op4fine", 0.4f }, { "op4decay", 2500 }, { "op4sustain", 0 },
            { "mod34", 0.35f }, { "filterType", lowPass }, { "cutoff", 3000 } } },

        { "Punchy Pair", "FM Matrix basses", { { "op1coarse", r05 }, { "op1decay", 900 }, { "op1sustain", 0.4f }, { "op1release", 80 }, { "op2coarse", r05 },
            { "op2decay", 140 }, { "op2sustain", 0.1f }, { "op2touch", 0.7f }, { "mod12", 0.55f }, { "op3coarse", r05 }, { "op3sustain", 0.8f }, { "op3release", 80 },
            { "out3", 0.5f }, { "voices", oneNoteMode } } },
        { "Iron Bass", "FM Matrix basses", { { "op1coarse", r05 }, { "op1wave", square }, { "op1decay", 800 }, { "op1sustain", 0.5f }, { "op1release", 70 },
            { "op2coarse", r1 }, { "op2fine", 0.01f }, { "op2decay", 400 }, { "op2sustain", 0.3f }, { "mod12", 0.4f }, { "mod22", 0.3f }, { "filterType", lowPass },
            { "cutoff", 1500 }, { "resonance", 0.2f }, { "route1from", modEnv }, { "route1to", filter }, { "route1amount", 40 }, { "modDecay", 180 },
            { "voices", oneNoteMode } } },
        { "Didgeridoo", "FM Matrix basses", { { "op1coarse", r05 }, { "op1sustain", 1 }, { "op1attack", 60 }, { "op1release", 200 }, { "op2coarse", r05 },
            { "op2sustain", 1 }, { "mod12", 0.4f }, { "mod22", 0.5f }, { "op3coarse", r3 }, { "op3sustain", 0.6f }, { "mod13", 0.2f }, { "route1from", lfo2 },
            { "route1to", allFm }, { "route1amount", 50 }, { "lfo2rate", 1.3f }, { "route2from", lfo1 }, { "route2to", levelC }, { "route2amount", 40 },
            { "lfo1rate", 3.1f }, { "voices", legatoMode }, { "glide", 60 } } },
        { "Fretless FM", "FM Matrix basses", { { "op1coarse", r05 }, { "op1attack", 20 }, { "op1sustain", 0.8f }, { "op1decay", 1800 }, { "op1release", 130 },
            { "op2coarse", r1 }, { "op2attack", 40 }, { "op2decay", 600 }, { "op2sustain", 0.25f }, { "mod12", 0.25f }, { "voices", legatoMode }, { "glide", 80 },
            { "route1from", modWheel }, { "route1to", pitch }, { "route1amount", 0 }, { "route2from", lfo1 }, { "route2to", pitch }, { "route2amount", 0.15f },
            { "lfo1rate", 5 } } },
        { "Chain Reaction Bass", "FM Matrix basses", { { "op1coarse", r05 }, { "op1sustain", 0.8f }, { "op1release", 80 }, { "op2coarse", r1 }, { "op2sustain", 0.6f },
            { "op2decay", 300 }, { "op3coarse", r3 }, { "op3decay", 200 }, { "op3sustain", 0.2f }, { "op4coarse", r2 }, { "op4decay", 120 }, { "op4sustain", 0 },
            { "mod12", 0.4f }, { "mod23", 0.4f }, { "mod34", 0.4f }, { "voices", oneNoteMode } } },
        { "Broken Sub", "FM Matrix basses", { { "op1coarse", r025 }, { "op1wave", triangle }, { "op1sustain", 1 }, { "op1release", 100 }, { "op2coarse", r05 },
            { "op2wave", saw }, { "op2decay", 300 }, { "op2sustain", 0.3f }, { "out2", 0.4f }, { "mod12", 0.2f }, { "filterType", lowPass }, { "cutoff", 700 },
            { "resonance", 0.35f }, { "voices", legatoMode }, { "glide", 90 } } },
        { "Lately Round", "FM Matrix basses", { { "op1coarse", r05 }, { "op1decay", 700 }, { "op1sustain", 0.3f }, { "op1release", 70 }, { "op1touch", 0.5f },
            { "op2coarse", r05 }, { "op2decay", 250 }, { "op2sustain", 0 }, { "op2touch", 0.8f }, { "op3coarse", r1 }, { "op3decay", 700 }, { "op3sustain", 0.2f },
            { "op3release", 70 }, { "op4coarse", r2 }, { "op4decay", 100 }, { "op4sustain", 0 }, { "mod12", 0.7f }, { "mod34", 0.35f }, { "out3", 0.5f },
            { "mod22", 0.15f }, { "voices", oneNoteMode } } },
        { "Rubber Matrix", "FM Matrix basses", { { "op1coarse", r05 }, { "op1wave", halfSine }, { "op1decay", 600 }, { "op1sustain", 0.4f }, { "op1release", 80 },
            { "op2coarse", r2 }, { "op2attack", 30 }, { "op2decay", 160 }, { "op2sustain", 0 }, { "mod12", 0.6f }, { "op3coarse", r05 }, { "op3sustain", 0.7f },
            { "out3", 0.3f }, { "voices", legatoMode }, { "glide", 45 } } },

        { "Cathedral Of Sines", "FM Matrix pads", { { "op1attack", 900 }, { "op1sustain", 1 }, { "op1release", 3500 }, { "op1pan", -0.6f }, { "op2coarse", r2 },
            { "op2attack", 1200 }, { "op2sustain", 0.8f }, { "op2release", 3500 }, { "op2pan", 0.6f }, { "op3coarse", r3 }, { "op3attack", 1600 }, { "op3sustain", 0.6f },
            { "op3release", 3000 }, { "op3pan", -0.3f }, { "op4coarse", r5 }, { "op4attack", 2200 }, { "op4sustain", 0.4f }, { "op4release", 3000 }, { "op4pan", 0.3f },
            { "out2", 0.6f }, { "out3", 0.4f }, { "out4", 0.25f }, { "route1from", lfo2 }, { "route1to", levelC }, { "route1amount", 40 }, { "lfo2rate", 0.13f } } },
        { "Slow Bloom", "FM Matrix pads", { { "op1attack", 600 }, { "op1sustain", 1 }, { "op1release", 2500 }, { "op2coarse", r1 }, { "op2attack", 4000 },
            { "op2decay", 8000 }, { "op2sustain", 0.6f }, { "op2release", 2500 }, { "mod12", 0.55f }, { "op3detune", 9 }, { "op3attack", 700 }, { "op3sustain", 1 },
            { "op3release", 2500 }, { "op3pan", 0.6f }, { "op4coarse", r2 }, { "op4attack", 6000 }, { "op4sustain", 0.5f }, { "mod34", 0.4f }, { "out3", 0.9f } } },
        { "Aurora Matrix", "FM Matrix pads", { { "op1wave", triangle }, { "op1attack", 800 }, { "op1sustain", 1 }, { "op1release", 3000 }, { "op1pan", -0.5f },
            { "op2coarse", r7 }, { "op2attack", 2000 }, { "op2sustain", 0.7f }, { "mod12", 0.08f }, { "op3wave", triangle }, { "op3coarse", r2 }, { "op3detune", 5 },
            { "op3attack", 1200 }, { "op3sustain", 0.8f }, { "op3release", 3000 }, { "op3pan", 0.5f }, { "out3", 0.5f }, { "route1from", lfo1 }, { "route1to", levelB },
            { "route1amount", 60 }, { "lfo1rate", 0.2f }, { "route2from", lfo2 }, { "route2to", place }, { "route2amount", 40 }, { "lfo2rate", 0.11f } } },
        { "Reed Pad", "FM Matrix pads", { { "op1wave", narrowPulse }, { "op1attack", 300 }, { "op1sustain", 1 }, { "op1release", 1200 }, { "op1pan", -0.4f },
            { "op2wave", narrowPulse }, { "op2detune", 7 }, { "op2attack", 350 }, { "op2sustain", 1 }, { "op2release", 1200 }, { "op2pan", 0.4f }, { "out2", 1 },
            { "filterType", lowPass }, { "cutoff", 1800 }, { "keyTrack", 0.6f }, { "route1from", lfo2 }, { "route1to", filter }, { "route1amount", 15 },
            { "lfo2rate", 0.3f } } },
        { "Electric Mist", "FM Matrix pads", { { "op1attack", 700 }, { "op1sustain", 1 }, { "op1release", 2500 }, { "op2coarse", r1 }, { "op2fine", 0.006f },
            { "op2sustain", 1 }, { "op2attack", 1500 }, { "op2release", 2500 }, { "mod12", 0.5f }, { "mod21", 0.1f }, { "op3coarse", r05 }, { "op3attack", 900 },
            { "op3sustain", 0.8f }, { "op3release", 2500 }, { "out3", 0.5f }, { "filterType", lowPass }, { "cutoff", 2200 }, { "route1from", pressure },
            { "route1to", allFm }, { "route1amount", 50 } } },
        { "Breath And Bone", "FM Matrix pads", { { "op1attack", 350 }, { "op1sustain", 1 }, { "op1release", 1500 }, { "noise", 0.25f }, { "noiseAttack", 500 },
            { "noiseSustain", 0.6f }, { "noiseCutoff", 2500 }, { "noiseResonance", 0.4f }, { "op2coarse", r2 }, { "op2attack", 700 }, { "op2sustain", 0.5f },
            { "mod12", 0.15f }, { "op3coarse", r4 }, { "op3attack", 800 }, { "op3sustain", 0.4f }, { "op3release", 1500 }, { "out3", 0.15f } } },
        { "Two Suns", "FM Matrix pads", { { "op1wave", saw }, { "op1attack", 900 }, { "op1sustain", 1 }, { "op1release", 2200 }, { "op1pan", -0.7f }, { "op2wave", saw },
            { "op2coarse", r1 }, { "op2fine", 0.003f }, { "op2attack", 900 }, { "op2sustain", 1 }, { "op2release", 2200 }, { "op2pan", 0.7f }, { "out2", 1 },
            { "op3coarse", r05 }, { "op3sustain", 1 }, { "op3attack", 600 }, { "mod13", 0.15f }, { "mod23", 0.15f }, { "filterType", lowPass }, { "cutoff", 1300 },
            { "resonance", 0.3f }, { "route1from", lfo2 }, { "route1to", filter }, { "route1amount", 25 }, { "lfo2rate", 0.09f } } },
        { "Metal Dawn", "FM Matrix pads", { { "op1coarse", r1 }, { "op1attack", 1200 }, { "op1sustain", 1 }, { "op1release", 3500 }, { "op2coarse", r1 },
            { "op2fine", 0.5f }, { "op2attack", 2500 }, { "op2sustain", 0.6f }, { "op2release", 3500 }, { "mod12", 0.25f }, { "op3coarse", r3 }, { "op3fine", 0.2f },
            { "op3attack", 3500 }, { "op3sustain", 0.4f }, { "op3release", 3500 }, { "op3pan", 0.6f }, { "mod32", 0.2f }, { "out3", 0.4f }, { "route1from", lfo1 },
            { "route1to", place }, { "route1amount", 30 }, { "lfo1rate", 0.3f } } },

        { "Rock Harmonica", "FM Matrix leads", { { "op1wave", richSine }, { "op1attack", 25 }, { "op1sustain", 1 }, { "op1release", 120 }, { "op2coarse", r2 },
            { "op2sustain", 0.8f }, { "op2attack", 50 }, { "mod12", 0.35f }, { "op3detune", 10 }, { "op3attack", 25 }, { "op3sustain", 1 }, { "op3release", 120 },
            { "op4coarse", r3 }, { "op4sustain", 0.6f }, { "mod34", 0.3f }, { "out3", 0.7f }, { "route1from", lfo1 }, { "route1to", loudness }, { "route1amount", 12 },
            { "lfo1rate", 5.6f }, { "voices", oneNoteMode } } },
        { "Laser Violin", "FM Matrix leads", { { "op1wave", saw }, { "op1attack", 70 }, { "op1sustain", 1 }, { "op1release", 200 }, { "op2coarse", r1 },
            { "op2sustain", 0.5f }, { "op2attack", 200 }, { "mod12", 0.2f }, { "filterType", bandPass }, { "cutoff", 1800 }, { "resonance", 0.1f }, { "route1from", lfo1 },
            { "route1to", pitch }, { "route1amount", 0.3f }, { "lfo1rate", 5.9f }, { "voices", legatoMode }, { "glide", 45 } } },
        { "Double Reed", "FM Matrix leads", { { "op1wave", bumps }, { "op1attack", 30 }, { "op1sustain", 1 }, { "op1release", 130 }, { "op2coarse", r4 },
            { "op2sustain", 0.8f }, { "op2attack", 60 }, { "mod12", 0.25f }, { "mod22", 0.15f }, { "filterType", highPass }, { "cutoff", 500 }, { "route1from", lfo1 },
            { "route1to", pitch }, { "route1amount", 0.15f }, { "lfo1rate", 5.3f }, { "voices", legatoMode }, { "glide", 20 } } },
        { "Neon Lead", "FM Matrix leads", { { "op1wave", square }, { "op1sustain", 1 }, { "op1release", 200 }, { "op1pan", -0.2f }, { "op2wave", square },
            { "op2detune", 11 }, { "op2sustain", 1 }, { "op2release", 200 }, { "op2pan", 0.2f }, { "out2", 0.9f }, { "op3coarse", r2 }, { "op3decay", 350 },
            { "op3sustain", 0 }, { "mod13", 0.5f }, { "mod23", 0.5f }, { "filterType", lowPass }, { "cutoff", 6000 }, { "voices", oneNoteMode }, { "glide", 20 } } },
        { "Wheel Of Metal", "FM Matrix leads", { { "op1sustain", 1 }, { "op1release", 180 }, { "op2coarse", r3 }, { "op2fine", 0.5f }, { "op2sustain", 1 },
            { "mod12", 0.15f }, { "route1from", modWheel }, { "route1to", allFm }, { "route1amount", 90 }, { "op3coarse", r1 }, { "op3sustain", 1 }, { "op3release", 180 },
            { "op3detune", 7 }, { "out3", 0.6f }, { "voices", legatoMode }, { "glide", 40 } } },
        { "Ocarina", "FM Matrix leads", { { "op1attack", 40 }, { "op1sustain", 1 }, { "op1release", 150 }, { "op2coarse", r2 }, { "op2attack", 60 },
            { "op2sustain", 0.4f }, { "out2", 0.12f }, { "noise", 0.08f }, { "noiseSustain", 1 }, { "noiseCutoff", 1800 }, { "noiseResonance", 0.5f },
            { "route1from", lfo1 }, { "route1to", pitch }, { "route1amount", 0.2f }, { "lfo1rate", 4.9f }, { "voices", legatoMode }, { "glide", 25 } } },
        { "Hot Wire", "FM Matrix leads", { { "op1wave", saw }, { "op1sustain", 1 }, { "op1release", 150 }, { "mod11", 0.35f }, { "op2coarse", r2 }, { "op2sustain", 1 },
            { "mod12", 0.4f }, { "mod21", 0.3f }, { "filterType", lowPass }, { "cutoff", 4500 }, { "resonance", 0.3f }, { "route1from", modEnv }, { "route1to", filter },
            { "route1amount", 30 }, { "voices", oneNoteMode }, { "glide", 30 } } },
        { "Falling Feather", "FM Matrix leads", { { "op1attack", 15 }, { "op1sustain", 1 }, { "op1release", 350 }, { "op2coarse", r1 }, { "op2decay", 2500 },
            { "op2sustain", 0.1f }, { "mod12", 0.6f }, { "op3coarse", r2 }, { "op3attack", 15 }, { "op3decay", 1500 }, { "op3sustain", 0.2f }, { "op3release", 350 },
            { "out3", 0.3f }, { "route1from", modEnv }, { "route1to", pitch }, { "route1amount", 1.5f }, { "modDecay", 80 }, { "voices", legatoMode }, { "glide", 70 } } },

        { "Steel Koto", "FM Matrix plucks", { { "op1decay", 1100 }, { "op1sustain", 0 }, { "op1release", 500 }, { "op2coarse", r1 }, { "op2decay", 160 },
            { "op2sustain", 0 }, { "op2touch", 0.8f }, { "mod12", 0.7f }, { "op3coarse", r2 }, { "op3fine", 0.005f }, { "op3decay", 700 }, { "op3sustain", 0 },
            { "op3release", 400 }, { "op4coarse", r3 }, { "op4decay", 90 }, { "op4sustain", 0 }, { "mod34", 0.5f }, { "out3", 0.5f }, { "route1from", modEnv },
            { "route1to", pitch }, { "route1amount", 0.5f }, { "modDecay", 60 } } },
        { "Plastic Comb", "FM Matrix plucks", { { "op1wave", narrowPulse }, { "op1decay", 320 }, { "op1sustain", 0 }, { "op1release", 150 }, { "op2coarse", r5 },
            { "op2decay", 90 }, { "op2sustain", 0 }, { "mod12", 0.25f }, { "filterType", bandPass }, { "cutoff", 1500 }, { "resonance", 0.25f }, { "route1from", modEnv },
            { "route1to", filter }, { "route1amount", 40 }, { "modDecay", 90 } } },
        { "Bamboo", "FM Matrix plucks", { { "op1decay", 250 }, { "op1sustain", 0 }, { "op1release", 180 }, { "op1touch", 0.6f }, { "op2coarse", r1 }, { "op2fine", 0.7f },
            { "op2decay", 60 }, { "op2sustain", 0 }, { "op2touch", 0.8f }, { "mod12", 0.7f }, { "noise", 0.3f }, { "noiseDecay", 35 }, { "noiseCutoff", 2500 },
            { "noiseResonance", 0.4f } } },
        { "Fingertip Harp", "FM Matrix plucks", { { "op1wave", halfSine }, { "op1decay", 1600 }, { "op1sustain", 0 }, { "op1release", 1200 }, { "op1pan", -0.4f },
            { "op2wave", halfSine }, { "op2coarse", r2 }, { "op2decay", 900 }, { "op2sustain", 0 }, { "op2release", 900 }, { "op2pan", 0.4f }, { "out2", 0.35f },
            { "op3coarse", r4 }, { "op3decay", 120 }, { "op3sustain", 0 }, { "mod13", 0.25f }, { "touch", 0.5f } } },
        { "Zither Cloud", "FM Matrix plucks", { { "op1decay", 1800 }, { "op1sustain", 0 }, { "op1release", 1500 }, { "op1pan", -0.6f }, { "op2coarse", r5 },
            { "op2decay", 200 }, { "op2sustain", 0 }, { "mod12", 0.4f }, { "op3fine", 0.004f }, { "op3decay", 1900 }, { "op3sustain", 0 }, { "op3release", 1500 },
            { "op3pan", 0.6f }, { "op4coarse", r4 }, { "op4decay", 220 }, { "op4sustain", 0 }, { "mod34", 0.45f }, { "out3", 1 }, { "op5coarse", r2 },
            { "op5fine", 0.002f }, { "op5decay", 1300 }, { "op5sustain", 0 }, { "op5release", 1300 }, { "out5", 0.4f } } },
        { "Muted Matrix", "FM Matrix plucks", { { "op1wave", richSine }, { "op1decay", 160 }, { "op1sustain", 0 }, { "op1release", 90 }, { "op1touch", 0.6f },
            { "op2coarse", r1 }, { "op2decay", 60 }, { "op2sustain", 0 }, { "mod12", 0.8f }, { "filterType", lowPass }, { "cutoff", 1500 }, { "resonance", 0.15f } } },
        { "Drop In The Well", "FM Matrix plucks", { { "op1coarse", r2 }, { "op1decay", 220 }, { "op1sustain", 0 }, { "op1release", 500 }, { "route1from", modEnv },
            { "route1to", pitch }, { "route1amount", -7 }, { "modDecay", 45 }, { "op2coarse", r1 }, { "op2decay", 60 }, { "op2sustain", 0 }, { "mod12", 0.2f },
            { "op3coarse", r4 }, { "op3decay", 700 }, { "op3sustain", 0 }, { "op3release", 900 }, { "out3", 0.12f } } },

        { "Turning Wheels", "FM Matrix movement", { { "op1sustain", 1 }, { "op1release", 500 }, { "op2coarse", r2 }, { "op2sustain", 1 }, { "op3coarse", r3 },
            { "op3sustain", 1 }, { "op4coarse", r5 }, { "op4sustain", 1 }, { "mod12", 0.4f }, { "mod13", 0.3f }, { "mod14", 0.25f }, { "route1from", lfo1 },
            { "route1to", levelB }, { "route1amount", 80 }, { "route2from", lfo2 }, { "route2to", levelC }, { "route2amount", 80 }, { "route3from", lfo1 },
            { "route3to", levelD }, { "route3amount", -80 }, { "lfo1follow", half }, { "lfo2follow", whole } } },
        { "Eighth Note Engine", "FM Matrix movement", { { "op1wave", saw }, { "op1sustain", 1 }, { "op1release", 250 }, { "op2coarse", r1 }, { "op2sustain", 1 },
            { "mod12", 0.5f }, { "route1from", lfo1 }, { "route1to", loudness }, { "route1amount", 90 }, { "lfo1shape", 3 }, { "lfo1follow", eighth },
            { "route2from", lfo2 }, { "route2to", allFm }, { "route2amount", 60 }, { "lfo2follow", whole }, { "filterType", lowPass }, { "cutoff", 4000 } } },
        { "Sample Hold Glass", "FM Matrix movement", { { "op1coarse", r2 }, { "op1sustain", 1 }, { "op1release", 600 }, { "op2coarse", r7 }, { "op2sustain", 1 },
            { "mod12", 0.25f }, { "route1from", lfo1 }, { "route1to", levelB }, { "route1amount", 100 }, { "lfo1shape", 4 }, { "lfo1follow", sixteenth },
            { "op3coarse", r3 }, { "op3sustain", 0.6f }, { "op3release", 600 }, { "op3pan", 0.6f }, { "out3", 0.3f }, { "route2from", lfo1 }, { "route2to", place },
            { "route2amount", 50 } } },
        { "Slow Alarm", "FM Matrix movement", { { "op1wave", square }, { "op1sustain", 1 }, { "op1release", 400 }, { "route1from", lfo1 }, { "route1to", pitch },
            { "route1amount", 3 }, { "lfo1shape", 3 }, { "lfo1follow", quarter }, { "op2coarse", r2 }, { "op2sustain", 1 }, { "mod12", 0.3f }, { "route2from", lfo2 },
            { "route2to", levelB }, { "route2amount", 70 }, { "lfo2rate", 0.2f }, { "filterType", bandPass }, { "cutoff", 1400 } } },
        { "Orbit Of Six", "FM Matrix movement", { { "op1sustain", 1 }, { "op1release", 900 }, { "op1pan", -0.8f }, { "op2coarse", r1 }, { "op2detune", 8 },
            { "op2sustain", 1 }, { "op2release", 900 }, { "op2pan", 0.8f }, { "out2", 1 }, { "op3coarse", r2 }, { "op3sustain", 1 }, { "op3attack", 600 },
            { "mod13", 0.35f }, { "mod23", 0.35f }, { "route1from", lfo2 }, { "route1to", place }, { "route1amount", 70 }, { "lfo2rate", 0.25f }, { "route2from", lfo1 },
            { "route2to", levelC }, { "route2amount", 60 }, { "lfo1rate", 0.17f } } },

        { "Robot Argument", "FM Matrix effects", { { "op1sustain", 1 }, { "op1release", 80 }, { "op2coarse", r1 }, { "op2fixed", 1 }, { "op2hz", 130 },
            { "op2sustain", 1 }, { "mod12", 0.8f }, { "op3fixed", 1 }, { "op3hz", 7 }, { "op3sustain", 1 }, { "mod23", 0.7f }, { "route1from", lfo1 },
            { "route1to", levelB }, { "route1amount", 90 }, { "lfo1shape", 4 }, { "lfo1rate", 9 }, { "filterType", bandPass }, { "cutoff", 1300 }, { "resonance", 0.3f } } },
        { "Deep Space Signal", "FM Matrix effects", { { "op1fixed", 1 }, { "op1hz", 880 }, { "op1sustain", 1 }, { "op1attack", 200 }, { "op1release", 2500 },
            { "op2fixed", 1 }, { "op2hz", 3 }, { "op2sustain", 1 }, { "mod12", 0.4f }, { "op3fixed", 1 }, { "op3hz", 1.2f }, { "op3sustain", 1 }, { "mod23", 0.3f },
            { "route1from", lfo2 }, { "route1to", pitch }, { "route1amount", 4 }, { "lfo2rate", 0.12f }, { "op4coarse", r05 }, { "op4sustain", 0.6f },
            { "op4attack", 1500 }, { "op4release", 2500 }, { "out4", 0.5f } } },
        { "Shattered Plate", "FM Matrix effects", { { "op1coarse", r5 }, { "op1fine", 0.3f }, { "op1decay", 500 }, { "op1sustain", 0 }, { "op1release", 500 },
            { "op1pan", -0.5f }, { "op2coarse", r7 }, { "op2fine", 0.61f }, { "op2decay", 400 }, { "op2sustain", 0 }, { "mod12", 0.9f }, { "mod22", 0.6f },
            { "op3coarse", r11 }, { "op3fine", 0.2f }, { "op3decay", 350 }, { "op3sustain", 0 }, { "op3release", 400 }, { "op3pan", 0.5f }, { "out3", 0.7f },
            { "noise", 0.5f }, { "noiseDecay", 120 }, { "noiseCutoff", 9000 } } },
        { "Steam Whistle", "FM Matrix effects", { { "op1wave", triangle }, { "op1attack", 120 }, { "op1sustain", 1 }, { "op1release", 250 }, { "op2coarse", r1 },
            { "op2fine", 0.26f }, { "op2attack", 120 }, { "op2sustain", 1 }, { "op2release", 250 }, { "op3coarse", r1 }, { "op3fine", 0.5f }, { "op3attack", 130 },
            { "op3sustain", 1 }, { "op3release", 250 }, { "out2", 0.8f }, { "out3", 0.7f }, { "noise", 0.4f }, { "noiseAttack", 60 }, { "noiseSustain", 0.8f },
            { "noiseCutoff", 3000 }, { "noiseTo1", 0.15f }, { "route1from", modEnv }, { "route1to", pitch }, { "route1amount", -2 }, { "modDecay", 200 } } },
        { "Chaos Engine", "FM Matrix effects", { { "op1sustain", 1 }, { "op1release", 600 }, { "op2coarse", r1 }, { "op2fine", 0.33f }, { "op2sustain", 1 },
            { "op3coarse", r2 }, { "op3fine", 0.71f }, { "op3sustain", 1 }, { "mod12", 0.6f }, { "mod23", 0.6f }, { "mod31", 0.6f }, { "mod11", 0.3f },
            { "route1from", lfo2 }, { "route1to", allFm }, { "route1amount", 70 }, { "lfo2shape", 5 }, { "lfo2rate", 0.8f }, { "out3", 0.3f } } },

        { "Tack Upright", "FM Matrix keys", { { "op1wave", richSine }, { "op1decay", 1600 }, { "op1sustain", 0 }, { "op1release", 160 }, { "op1touch", 0.5f },
            { "op1pan", -0.3f }, { "op2coarse", r1 }, { "op2decay", 200 }, { "op2sustain", 0 }, { "op2touch", 0.9f }, { "mod12", 0.5f }, { "op3wave", richSine },
            { "op3detune", 9 }, { "op3decay", 1500 }, { "op3sustain", 0 }, { "op3release", 160 }, { "op3pan", 0.3f }, { "op4coarse", r9 }, { "op4decay", 50 },
            { "op4sustain", 0 }, { "op4touch", 0.8f }, { "mod34", 0.35f }, { "out3", 0.9f } } },
        { "Combo Organ Matrix", "FM Matrix keys", { { "op1wave", square }, { "op1sustain", 1 }, { "op1release", 60 }, { "op1touch", 0 }, { "op2coarse", r2 },
            { "op2wave", triangle }, { "op2sustain", 1 }, { "op2release", 60 }, { "op2touch", 0 }, { "op3coarse", r4 }, { "op3wave", triangle }, { "op3sustain", 1 },
            { "op3release", 60 }, { "op3touch", 0 }, { "out2", 0.6f }, { "out3", 0.35f }, { "route1from", lfo1 }, { "route1to", pitch }, { "route1amount", 0.2f },
            { "lfo1rate", 6.8f }, { "filterType", lowPass }, { "cutoff", 5500 } } },

        { "Glass Harp Bells", "FM Matrix bells", { { "op1coarse", r3 }, { "op1decay", 2600 }, { "op1sustain", 0 }, { "op1release", 2200 }, { "op1pan", -0.4f },
            { "op2coarse", r3 }, { "op2fine", 0.007f }, { "op2decay", 2600 }, { "op2sustain", 0 }, { "op2release", 2200 }, { "op2pan", 0.4f }, { "out2", 0.9f },
            { "op3coarse", r8 }, { "op3fine", 0.2f }, { "op3decay", 300 }, { "op3sustain", 0 }, { "mod13", 0.2f }, { "mod23", 0.2f } } },

        { "Two Tone Siren Lead", "FM Matrix leads", { { "op1sustain", 1 }, { "op1release", 220 }, { "op2coarse", r3 }, { "op2sustain", 1 }, { "mod12", 0.5f },
            { "route1from", lfo1 }, { "route1to", levelB }, { "route1amount", 90 }, { "lfo1rate", 3.5f }, { "mod22", 0.3f }, { "op3coarse", r05 }, { "op3sustain", 1 },
            { "op3release", 220 }, { "out3", 0.4f }, { "voices", legatoMode }, { "glide", 55 }, { "filterType", lowPass }, { "cutoff", 5000 } } },

        { "Pin Cushion", "FM Matrix plucks", { { "op1coarse", r1 }, { "op1decay", 420 }, { "op1sustain", 0 }, { "op1release", 300 }, { "op2coarse", r12 },
            { "op2decay", 35 }, { "op2sustain", 0 }, { "op2touch", 1 }, { "mod12", 0.6f }, { "op3coarse", r2 }, { "op3decay", 250 }, { "op3sustain", 0 },
            { "op3release", 200 }, { "op3pan", 0.4f }, { "out3", 0.4f }, { "op4coarse", r1 }, { "op4fine", 0.5f }, { "op4decay", 80 }, { "op4sustain", 0 },
            { "mod34", 0.5f } } },
    };
    return sounds;
}

} // namespace ek
