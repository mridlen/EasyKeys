#include "WaveModule.h"
#include <numeric>

namespace ek
{

static constexpr float pi = juce::MathConstants<float>::pi, twoPi = juce::MathConstants<float>::twoPi;
static constexpr int chunk = 8; // samples between updates of what moves

static constexpr const char *sourceIds[] { "lfo1", "lfo2", "env", "wheel" }, *targetIds[] { "Wave1", "Wave2", "Warp", "Filter", "Pitch" };

static Param::Spec bipolar (juce::String id, juce::String name)
{
    auto s = Param::percent (std::move (id), std::move (name), 0.5f);
    s.bipolar = true;
    s.toNatural = [] (float n) { return 2.0f * n - 1.0f; };
    s.toText = [] (float n) { const auto p = juce::roundToInt ((2.0f * n - 1.0f) * 100.0f); return (p > 0 ? "+" : "") + juce::String (p) + "%"; };
    return s;
}

WaveModule::WaveModule() : Module ({ "wave", "Wavetable Synth", "Waves that move: talking basses, leads and pads", 0xffb08cff, true }), tables (wavetables())
{
    for (int i = 0; i < 2; ++i)
    {
        const auto n = juce::String (i + 1), name = "Oscillator " + n;
        table[i] = &add (Param::choice ("table" + n, name + " waves", wavetableNames(), 0));
        position[i] = &add (Param::percent ("wave" + n, name + " wave", i == 0 ? 0.5f : 0.0f));
        warpType[i] = &add (Param::choice ("warpType" + n, name + " warp", { "Straight", "Bend", "Sync", i == 0 ? "FM from 2" : "FM from 1" }, 0));
        warp[i] = &add (Param::percent ("warp" + n, name + " warp amount", 0.3f));
        octave[i] = &add (Param::choice ("octave" + n, name + " octave", { "-2", "-1", "0", "+1", "+2" }, 2));
        auto s = Param::linear ("semitone" + n, name + " semitones", -12.0f, 12.0f, 0.0f, "st");
        s.bipolar = true;
        s.toNatural = [f = s.toNatural] (float x) { return std::round (f (x)); };
        semitone[i] = &add (std::move (s));
        auto t = Param::linear ("fine" + n, name + " fine tune", -50.0f, 50.0f, 0.0f, "ct");
        t.bipolar = true;
        fine[i] = &add (std::move (t));
        level[i] = &add (Param::percent ("level" + n, name + " level", i == 0 ? 0.8f : 0.0f));
    }
    copies = &add (Param::choice ("copies", "Copies of each oscillator", { "1", "2", "3", "4", "5", "6", "7" }, 0));
    detune = &add (Param::percent ("detune", "Detune", 0.25f));
    spread = &add (Param::percent ("spread", "Spread", 0.8f));
    sub = &add (Param::percent ("sub", "Sub", 0.0f));
    noise = &add (Param::percent ("noise", "Noise", 0.0f));
    drive = &add (Param::percent ("drive", "Drive", 0.0f));

    filterType = &add (Param::choice ("filterType", "Filter", { "Low 24", "Low 12", "Band", "High", "Vowel" }, 0));
    cutoff = &add (Param::logarithmic ("cutoff", "Cutoff", 20.0f, 18000.0f, 18000.0f, "Hz"));
    resonance = &add (Param::percent ("resonance", "Resonance", 0.1f));
    track = &add (Param::percent ("track", "Key track", 0.0f));
    bite = &add (Param::percent ("bite", "Bite", 0.0f));

    const auto contourOf = [this] (Param** to, const juce::String& id, const juce::String& name, float a, float d, float s, float r)
    {
        to[0] = &add (Param::logarithmic (id + "Attack", name + " attack", 1.0f, 8000.0f, a, "ms"));
        to[1] = &add (Param::logarithmic (id + "Decay", name + " decay", 5.0f, 12000.0f, d, "ms"));
        to[2] = &add (Param::percent (id + "Sustain", name + " sustain", s));
        to[3] = &add (Param::logarithmic (id + "Release", name + " release", 5.0f, 12000.0f, r, "ms"));
    };
    contourOf (loudAdsr, "loud", "Loudness", 2.0f, 600.0f, 1.0f, 120.0f);
    contourOf (shapeAdsr, "shape", "Movement", 2.0f, 500.0f, 0.0f, 200.0f);

    for (int i = 0; i < 2; ++i)
    {
        const auto n = juce::String (i + 1);
        lfoRate[i] = &add (Param::logarithmic ("lfoRate" + n, "LFO " + n + " speed", 0.05f, 30.0f, i == 0 ? 2.0f : 0.3f, "Hz"));
        lfoShape[i] = &add (Param::choice ("lfoShape" + n, "LFO " + n + " shape", { "Smooth", "Rise", "Fall", "Square", "Random" }, 0));
    }
    lfoRestart = &add (Param::toggle ("lfoRestart", "Start with every key", true));
    static constexpr const char *sourceNames[] { "LFO 1", "LFO 2", "Envelope", "Wheel" }, *targetNames[] { "wave 1", "wave 2", "warp", "filter", "pitch" };
    for (int s = 0; s < numSources; ++s)
        for (int t = 0; t < numTargets; ++t)
            amount[s][t] = &add (bipolar (juce::String (sourceIds[s]) + targetIds[t], juce::String (sourceNames[s]) + " to " + targetNames[t]));

    voiceMode = &add (Param::choice ("voices", "Voices", { "One note", "Chords" }, 0));
    auto s = Param::logarithmic ("glide", "Glide", 2.0f, 2500.0f, 2.0f, "ms");
    s.toText = [f = s.toText] (float n) { return n <= 0.0f ? juce::String ("Off") : f (n); };
    glide = &add (std::move (s));
    touch = &add (Param::percent ("touch", "Touch", 0.3f));
    volume = &add (Param::linear ("volume", "Volume", -24.0f, 12.0f, 0.0f, "dB", 1));

    for (auto& x : shown) x = -1.0f;

    // Keeps the lower half of what there is at double rate
    for (int i = 0; i < taps; ++i)
    {
        const auto x = (float) (i - taps / 2);
        const auto sinc = x == 0.0f ? 0.5f : std::sin (0.5f * pi * x) / (pi * x);
        const auto w = twoPi * (float) (i + 1) / (float) (taps + 1);
        kernel[(size_t) i] = sinc * (0.42f - 0.5f * std::cos (w) + 0.08f * std::cos (2.0f * w));
    }
    const auto sum = std::accumulate (kernel.begin(), kernel.end(), 0.0f);
    for (auto& k : kernel) k /= sum;
}

/** Where in the wave to read, for a place in the cycle. */
static float warped (int type, float amount, float phase, float other)
{
    switch (type)
    {
        case WaveModule::bend:
        {
            const auto d = 0.5f - 0.46f * amount;
            return phase < d ? 0.5f * phase / d : 0.5f + 0.5f * (phase - d) / (1.0f - d);
        }
        case WaveModule::sync:
        {
            const auto p = phase * (1.0f + 7.0f * amount);
            return p - std::floor (p);
        }
        case WaveModule::fm:
        {
            const auto p = phase + 1.5f * amount * amount * other;
            return p - std::floor (p);
        }
        default: return phase;
    }
}

/** How much faster than usual that goes through the wave, at most. */
static float haste (int type, float amount)
{
    switch (type)
    {
        case WaveModule::bend: return 0.5f / (0.5f - 0.46f * amount);
        case WaveModule::sync: return 1.0f + 7.0f * amount;
        case WaveModule::fm:   return 1.0f + 4.0f * amount * amount;
        default:               return 1.0f;
    }
}

std::vector<Page> WaveModule::panel()
{
    const auto waveOf = [this] (int i)
    {
        Graph g;
        g.type = Graph::Type::curve;
        g.bipolar = true;
        g.live = true;
        g.curve = [this, i] (float x)
        {
            const auto now = shown[(size_t) i].load (std::memory_order_relaxed);
            const auto where = now >= 0.0f ? now : position[i]->get();
            const auto type = warpType[i]->choiceIndex();
            const auto p = juce::jmin (0.9999f, x);
            return juce::jlimit (0.0f, 1.0f, 0.5f + 0.36f * tables[(size_t) table[i]->choiceIndex()].read (1, where, warped (type, warp[i]->get(), p, std::sin (twoPi * p))));
        };
        g.dragX = "wave" + juce::String (i + 1);
        g.watched = { "wave" + juce::String (i + 1), "table" + juce::String (i + 1) };
        return g;
    };
    const auto envelope = [] (const juce::String& id)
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
    const auto oscillator = [&] (int i) -> Section
    {
        const auto n = juce::String (i + 1);
        return { "Oscillator " + n, 1.25f, { { { "table" + n, "" }, { "warpType" + n, "" }, { "octave" + n, "" } },
                                             { { "wave" + n, "Wave" }, { "warp" + n, "Warp" }, { "semitone" + n, "Semitones" }, { "fine" + n, "Fine" }, { "level" + n, "Level" } } }, waveOf (i) };
    };
    const auto moves = [] (int s) -> std::vector<Control>
    {
        const juce::String id (sourceIds[s]);
        return { { id + "Wave1", "Wave 1" }, { id + "Wave2", "Wave 2" }, { id + "Warp", "Warp" }, { id + "Filter", "Filter" }, { id + "Pitch", "Pitch" } };
    };
    return {
        { "Sound", {
            { oscillator (0), oscillator (1) },
            { { "Filter", 1.2f, { { { "filterType", "" } }, { { "cutoff", "Cutoff" }, { "resonance", "Resonance" }, { "track", "Key track" }, { "drive", "Drive" }, { "bite", "Bite" } } } },
              { "Copies", 0.9f, { { { "copies", "" } }, { { "detune", "Detune" }, { "spread", "Spread" } } } },
              { "Below and around", 0.6f, { {}, { { "sub", "Sub" }, { "noise", "Noise" } } } } } } },
        { "Movement", {
            { { "LFO 1 moves", 1.0f, { { { "lfoShape1", "" } }, { { "lfoRate1", "Speed" } }, moves (lfo1) } },
              { "LFO 2 moves", 1.0f, { { { "lfoShape2", "" }, { "lfoRestart", "Start with every key" } }, { { "lfoRate2", "Speed" } }, moves (lfo2) } } },
            { { "The movement envelope moves", 1.0f, { moves (shaper) } },
              { "The mod wheel moves", 1.0f, { moves (wheelSource) } } } } },
        { "Envelopes", {
            { { "Loudness envelope", 1.0f, { knobs ("loud") }, envelope ("loud") },
              { "Movement envelope", 1.0f, { knobs ("shape") }, envelope ("shape") } },
            { { "Voices and output", 1.0f, { { { "voices", "" } }, { { "glide", "Glide" }, { "touch", "Touch" }, { "volume", "Volume" } } } } } } }
    };
}

//==============================================================================
float WaveModule::Contour::next (bool gate)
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

WaveModule::Stage::Out WaveModule::Stage::next (float x, float g, float k)
{
    const auto v3 = x - b, v1 = (a + g * v3) / (1.0f + g * (g + k)), v2 = b + g * v1;
    a = 2.0f * v1 - a;
    b = 2.0f * v2 - b;
    return { v2, v1, x - k * v1 - v2 };
}

float WaveModule::random()
{
    seed = seed * 1664525u + 1013904223u;
    return (float) (juce::int32) seed * 4.6566129e-10f;
}

void WaveModule::prepareToPlay (double sr, int)
{
    rate = (float) sr;
    bendBy = wheel = wheelNow = 0.0f;
    pedal = false;
    setup = wantedSetup();
    dip = 1.0f;
    loud.reset (sr, 0.03);
    loud.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (volume->natural()));
    for (auto& v : voices) v = {};
    reset();
}

void WaveModule::reset()
{
    numHeld = 0;
    for (auto& v : voices) rest (v);
    for (auto& h : history) h.fill (0.0f);
    dc.fill (0.0f);
    quiet = 1 << 20;
    for (auto& x : shown) x = -1.0f;
}

void WaveModule::rest (Voice& v)
{
    v.gate = v.sounding = false;
    v.loudContour.level = v.shapeContour.level = 0.0f;
    v.stages = {};
    v.last = {};
    v.fresh = true;
}

void WaveModule::start (Voice& v, int key, int strength)
{
    v.key = key;
    v.goal = (float) key;
    v.velocity = (float) strength / 127.0f;
    if (! v.sounding)
    {
        v.note = glide->get() <= 0.0f ? v.goal : lastNote;
        v.struck = v.velocity;
        // The first copy always starts alike, so that every bass note hits the same. The others
        // are scattered, or they would begin as one.
        for (auto& o : v.phase) { o[0] = 0.0f; for (size_t u = 1; u < o.size(); ++u) o[u] = 0.5f + 0.4999f * random(); }
        v.subPhase = 0.0f;
        v.fresh = true;
    }
    if (lfoRestart->isOn()) for (auto& l : v.lfo) { l.phase = 0.0f; l.random = random(); }
    v.loudContour.rising = v.shapeContour.rising = true;
    v.gate = v.sounding = true;
    v.age = ++strikes;
}

void WaveModule::playKey (int key, int strength)
{
    // The same key again, else a resting voice, else the one that was let go or struck first
    auto* best = &voices[0];
    const auto rank = [key] (const Voice& v) { return v.sounding && v.key == key ? 0 : ! v.sounding ? 1 : ! v.gate ? 2 : 3; };
    for (auto& v : voices)
        if (const auto a = rank (v), b = rank (*best); a < b || (a == b && v.age < best->age)) best = &v;
    start (*best, key, strength);
    lastNote = (float) key;
}

void WaveModule::releaseUnheld()
{
    for (auto& v : voices)
        if (v.gate && std::none_of (held.begin(), held.begin() + numHeld, [&] (const Held& h) { return h.key == v.key; })) v.gate = false;
}

void WaveModule::pickNote (bool pressed)
{
    if (numHeld == 0) { for (auto& v : voices) v.gate = false; return; }
    const auto& newest = held[(size_t) numHeld - 1];
    auto& v = voices[0];
    if (pressed && ! v.gate) start (v, newest.key, newest.velocity);
    v.key = newest.key;
    v.goal = lastNote = (float) newest.key;
}

void WaveModule::handle (const juce::MidiMessage& m)
{
    const auto isChords = setup.mode == 1;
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
        if (isChords) { playKey (m.getNoteNumber(), m.getVelocity()); releaseUnheld(); }
        else          pickNote (true);
    }
    else if (m.isNoteOff())
    {
        if (pedal) { for (auto& h : held) if (h.key == m.getNoteNumber()) h.down = false; return; }
        drop ([&] (const Held& h) { return h.key == m.getNoteNumber(); });
        if (isChords) releaseUnheld(); else pickNote (false);
    }
    else if (m.isSustainPedalOn()) pedal = true;
    else if (m.isSustainPedalOff())
    {
        pedal = false;
        drop ([] (const Held& h) { return ! h.down; });
        if (isChords) releaseUnheld(); else pickNote (false);
    }
    else if (m.isPitchWheel())         bendBy = (float) (m.getPitchWheelValue() - 8192) / 8192.0f * 2.0f;
    else if (m.isControllerOfType (1)) wheel = (float) m.getControllerValue() / 127.0f;
    else if (m.isAllNotesOff())        { numHeld = 0; releaseUnheld(); }
    else if (m.isAllSoundOff())        { pedal = false; reset(); }
}

WaveModule::Setup WaveModule::wantedSetup() const
{
    Setup s;
    for (int i = 0; i < 2; ++i) { s.table[i] = table[i]->choiceIndex(); s.warp[i] = warpType[i]->choiceIndex(); }
    s.copies = 1 + copies->choiceIndex();
    s.filter = filterType->choiceIndex();
    s.mode = voiceMode->choiceIndex();
    return s;
}

void WaveModule::updateContours()
{
    const auto set = [this] (Contour& c, Param* const* p)
    {
        const auto step = [this] (float ms) { return 1.0f - std::exp (-1.0f / (ms * 0.001f * rate)); };
        c.attack = step (p[0]->natural() / 1.466f); // it aims beyond the top, and gets there in the time shown
        c.decay = step (p[1]->natural() / 3.0f);
        c.sustain = p[2]->get();
        c.release = step (p[3]->natural() / 4.6f);
    };
    Contour a, b;
    set (a, loudAdsr);
    set (b, shapeAdsr);
    const auto copy = [] (Contour& to, const Contour& from) { to.attack = from.attack; to.decay = from.decay; to.sustain = from.sustain; to.release = from.release; };
    for (auto& v : voices) { copy (v.loudContour, a); copy (v.shapeContour, b); }
}

/** Where everything that moves should be at the end of the next few samples. */
WaveModule::Moving WaveModule::aim (Voice& v, int n)
{
    float sources[numSources];
    for (size_t i = 0; i < 2; ++i)
    {
        auto& l = v.lfo[i];
        l.phase += lfoRate[i]->natural() * (float) n / rate;
        if (l.phase >= 1.0f) { l.phase -= std::floor (l.phase); l.random = random(); }
        float x = 0.0f;
        switch (lfoShape[i]->choiceIndex())
        {
            case 0:  x = -std::cos (twoPi * l.phase); break; // from the bottom, as a mouth that opens
            case 1:  x = 2.0f * l.phase - 1.0f; break;
            case 2:  x = 1.0f - 2.0f * l.phase; break;
            case 3:  x = l.phase < 0.5f ? 1.0f : -1.0f; break;
            default: x = l.random; break;
        }
        if (v.fresh) l.value = x;
        l.value += (x - l.value) * (1.0f - std::exp (-(float) n / (0.003f * rate))); // no clicks at the corners
        sources[i] = l.value;
    }
    sources[shaper] = v.shapeContour.level;
    sources[wheelSource] = wheelNow;
    float sum[numTargets] {};
    for (int s = 0; s < numSources; ++s)
        for (int t = 0; t < numTargets; ++t) sum[t] += sources[s] * (t == toPitch ? std::pow (std::abs (amount[s][t]->natural()), 2.0f) * (amount[s][t]->natural() < 0 ? -1.0f : 1.0f) : amount[s][t]->natural());

    const auto slide = glide->get() <= 0.0f ? 1.0f : 1.0f - std::exp (-8.0f * (float) n / (glide->natural() * 0.001f * rate));
    v.note += (v.goal - v.note) * slide;
    v.struck += (v.velocity - v.struck) * 0.1f;

    Moving m;
    const auto clip = [] (float x) { return juce::jlimit (0.0f, 1.0f, x); };
    for (int i = 0; i < 2; ++i)
    {
        m[(size_t) (wave1At + i)] = clip (position[i]->get() + sum[toWave1 + i]);
        m[(size_t) (warp1At + i)] = clip (warp[i]->get() + sum[toWarp]);
        m[(size_t) (level1At + i)] = level[i]->get() * level[i]->get() * 1.3f;
        const auto pitch = v.note + bendBy + 12.0f * (octave[i]->natural() - 2.0f) + semitone[i]->natural() + 0.01f * fine[i]->natural() + 12.0f * sum[toPitch] - 69.0f;
        m[(size_t) (step1At + i)] = juce::jlimit (1.0e-6f, 0.2f, 440.0f * std::exp2 (pitch / 12.0f) / (2.0f * rate));
    }
    m[subAt] = sub->get();
    m[noiseAt] = noise->get() * noise->get() * 0.6f;
    const auto octaves = std::log2 (cutoff->natural()) + 5.0f * sum[toFilter] + track->get() * (v.note + bendBy - 60.0f) / 12.0f;
    const auto g = [this] (float hz) { return std::tan (pi * juce::jlimit (15.0f, 0.42f * rate, hz) / (2.0f * rate)); };
    if (setup.filter == vowel)
    {
        const auto mouth = vowelAt (4.0f * (octaves - 7.0f) / 5.5f); // oo at 128 Hz on the knob, ee at 6 kHz
        for (size_t k = 0; k < 3; ++k) { m[g1At + k] = g (mouth.hz[k]); m[part1At + k] = 2.4f * mouth.strength[k]; }
        m[resonanceAt] = 1.0f / (3.0f + 14.0f * resonance->get());
    }
    else
    {
        m[part1At] = m[part2At] = m[part3At] = 0.0f;
        m[g1At] = m[g2At] = m[g3At] = g (std::exp2 (juce::jlimit (3.0f, 15.0f, octaves)));
        m[resonanceAt] = 1.6f * std::pow (0.035f, resonance->get());
    }
    m[driveAt] = std::pow (25.0f, drive->get());
    m[biteAt] = std::pow (25.0f, bite->get());
    return m;
}

void WaveModule::play (Voice& v, const Moving& goal, float* left, float* right, int n)
{
    auto now = v.now;
    Moving by;
    for (size_t i = 0; i < by.size(); ++i) by[i] = (goal[i] - now[i]) / (float) n;

    const Wavetable* waves[] { &tables[(size_t) setup.table[0]], &tables[(size_t) setup.table[1]] };
    int versions[2];
    for (size_t o = 0; o < 2; ++o)
        versions[o] = Wavetable::levelFor (juce::jmax (now[step1At + o], goal[step1At + o]) * haste (setup.warp[o], juce::jmax (now[warp1At + o], goal[warp1At + o])));
    const auto isWide = setup.copies > 1;
    const auto isHeard = [&] (size_t o) { return goal[level1At + o] > 0.0f || now[level1At + o] > 1.0e-5f || setup.warp[1 - o] == fm; };

    // One oscillator after the other. If one is bent by the other, that one goes first.
    float l1[2 * chunk] {}, r1[2 * chunk] {};
    for (const auto o : { setup.warp[1] == fm ? (size_t) 0 : (size_t) 1, setup.warp[1] == fm ? (size_t) 1 : (size_t) 0 })
    {
        if (! isHeard (o)) { v.last[o].fill (0.0f); continue; }
        Wavetable::Place places[2 * chunk];
        float steps[2 * chunk], warps[2 * chunk], levels[2 * chunk], mix[2][2 * chunk] {};
        for (int i = 0; i < n; ++i)
        {
            const auto t = (float) (i + 1);
            places[i] = waves[o]->find (versions[o], now[wave1At + o] + t * by[wave1At + o]);
            steps[i] = now[step1At + o] + t * by[step1At + o];
            warps[i] = now[warp1At + o] + t * by[warp1At + o];
            levels[i] = now[level1At + o] + t * by[level1At + o];
        }
        const auto size = Wavetable::size (versions[o]);
        const auto other = v.last[1 - o];
        const auto turn = [&] (auto where) // the loop for each kind of warp, so that it needn't ask every time
        {
            for (int u = 0; u < setup.copies; ++u)
            {
                auto p = v.phase[o][(size_t) u];
                const auto ratio = ratios[(size_t) u], a = lefts[(size_t) u], b = rights[(size_t) u];
                for (int i = 0; i < n; ++i)
                {
                    p += steps[i] * ratio;
                    if (p >= 1.0f) p -= 1.0f;
                    const auto y = where (i, p);
                    mix[0][i] += y * a;
                    mix[1][i] += y * b;
                    if (u == 0) v.last[o][(size_t) i] = y;
                }
                v.phase[o][(size_t) u] = p;
            }
        };
        const auto read = [&] (int i, float p) { return Wavetable::read (places[i], size, p); };
        switch (setup.warp[o])
        {
            case bend: turn ([&] (int i, float p) { return read (i, warped (bend, warps[i], p, 0.0f)); }); break;
            case fm:   turn ([&] (int i, float p) { return read (i, warped (fm, warps[i], p, other[(size_t) i])); }); break;
            case sync: turn ([&] (int i, float p)
            {
                const auto p2 = p * p, p4 = p2 * p2; // fades before it starts over
                return read (i, warped (sync, warps[i], p, 0.0f)) * (1.0f - p4 * p4 * juce::jmin (1.0f, 10.0f * warps[i]));
            }); break;
            default:   turn (read); break;
        }
        for (int i = 0; i < n; ++i) { l1[i] += mix[0][i] * levels[i]; r1[i] += mix[1][i] * levels[i]; }
    }

    for (int i = 0; i < n; ++i)
    {
        for (size_t k = 0; k < now.size(); ++k) now[k] += by[k];
        auto l = l1[i], r = r1[i];
        if (now[noiseAt] > 0.0f) { const auto x = random() * now[noiseAt]; l += x; r += x; }

        const auto push = now[driveAt], hold = 1.0f / std::sqrt (push), harder = now[biteAt], ease = 1.0f / std::pow (harder, 0.62f), k = now[resonanceAt];
        const auto channel = [&] (float x, std::array<Stage, 3>& s)
        {
            x = std::tanh (push * x) * hold;
            switch (setup.filter)
            {
                case low24:    x = s[1].next (s[0].next (x, now[g1At], 1.2f).low, now[g1At], k).low; break;
                case low12:    x = s[0].next (x, now[g1At], k).low; break;
                case bandpass: x = s[0].next (x, now[g1At], k).band * (0.6f + 0.5f * k); break;
                case highpass: x = s[0].next (x, now[g1At], k).high; break;
                default:       x = k * (now[part1At] * s[0].next (x, now[g1At], k).band + now[part2At] * s[1].next (x, now[g2At], k).band + now[part3At] * s[2].next (x, now[g3At], k).band) + 0.06f * x; break;
            }
            return std::tanh (harder * x) * ease;
        };
        l = channel (l, v.stages[0]);
        r = isWide ? channel (r, v.stages[1]) : l;

        // The sub stays clean, whatever happens above it
        v.subPhase += 0.5f * now[step1At];
        if (v.subPhase >= 1.0f) v.subPhase -= 1.0f;
        const auto low = now[subAt] > 0.0f ? 0.7f * now[subAt] * std::sin (twoPi * v.subPhase) : 0.0f;
        left[i] = l + low;
        right[i] = r + low;
    }
    v.now = goal;
}

void WaveModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const auto total = buffer.getNumSamples();
    float* out[] { buffer.getWritePointer (0), buffer.getWritePointer (1) };
    updateContours();
    loud.setTargetValue (0.5f * juce::Decibels::decibelsToGain (volume->natural()));
    const auto wanted = wantedSetup();

    const auto arrange = [this]
    {
        const auto n = setup.copies;
        const auto share = std::pow ((float) n, -0.6f);
        for (int u = 0; u < n; ++u)
        {
            // The first is in the middle, the rest in pairs to either side
            const auto out2 = n == 1 ? 0.0f : (float) ((u + 1) / 2) / (float) (n / 2) * (u % 2 ? 1.0f : -1.0f);
            ratios[(size_t) u] = std::exp2 (out2 * detune->get() * detune->get() * 0.9f / 12.0f);
            const auto side = spread->get() * out2 * ((u + 1) / 2 % 2 ? 1.0f : -1.0f), angle = 0.25f * pi * (1.0f + side);
            lefts[(size_t) u] = 1.41421356f * share * std::cos (angle);
            rights[(size_t) u] = 1.41421356f * share * std::sin (angle);
        }
    };
    arrange();

    const auto touchNow = touch->get(), dipStep = 1.0f / (0.005f * rate), blockDc = 1.0f - std::exp (-twoPi * 12.0f / rate);
    auto event = midi.begin();
    for (int done = 0; done < total;)
    {
        for (; event != midi.end() && (*event).samplePosition <= done; ++event) handle ((*event).getMessage());
        auto n = juce::jmin (chunk, total - done);
        if (event != midi.end()) n = juce::jlimit (1, n, (*event).samplePosition - done);

        const auto isChanging = ! (wanted == setup);
        auto any = false;
        for (auto& v : voices)
        {
            if (v.sounding && ! v.gate && v.loudContour.level < 1.0e-5f) rest (v);
            any = any || v.sounding;
        }
        if (isChanging && (dip <= 0.0f || ! any))
        {
            if (wanted.mode != setup.mode) { numHeld = 0; for (auto& v : voices) v.gate = false; } // they fade as they would when let go
            setup = wanted;
            for (auto& v : voices) { v.stages = {}; v.fresh = true; }
            arrange();
        }
        wheelNow += (wheel - wheelNow) * (1.0f - std::exp (-(float) n / (0.012f * rate)));

        quiet = any ? 0 : quiet + n;
        if (quiet > taps + chunk && std::abs (dc[0]) + std::abs (dc[1]) < 1.0e-6f)
        {
            dc.fill (0.0f);
            loud.skip (n);
            dip = 1.0f;
            for (auto& x : shown) x.store (-1.0f, std::memory_order_relaxed);
            std::fill_n (out[0] + done, n, 0.0f);
            std::fill_n (out[1] + done, n, 0.0f);
            done += n;
            continue;
        }

        float sums[2][2 * chunk] {};
        const Voice* newest = nullptr;
        for (auto& v : voices)
        {
            if (! v.sounding) continue;
            auto goal = aim (v, n);
            if (v.fresh) v.now = goal;
            else for (size_t k = level1At; k <= noiseAt; ++k) goal[k] = v.now[k] + (goal[k] - v.now[k]) * 0.04f; // knobs, which jump
            for (auto k : { (size_t) resonanceAt, (size_t) driveAt, (size_t) biteAt, (size_t) g1At, (size_t) g2At, (size_t) g3At, (size_t) part1At, (size_t) part2At, (size_t) part3At, (size_t) wave1At, (size_t) wave2At, (size_t) warp1At, (size_t) warp2At })
                goal[k] = v.now[k] + (goal[k] - v.now[k]) * 0.15f;
            v.fresh = false;

            float l[2 * chunk], r[2 * chunk];
            play (v, goal, l, r, 2 * n);
            const auto strength = 1.0f - touchNow * (1.0f - v.struck);
            for (int i = 0; i < n; ++i)
            {
                v.shapeContour.next (v.gate);
                const auto a = v.loudContour.next (v.gate) * strength;
                for (int half = 0; half < 2; ++half)
                {
                    sums[0][2 * i + half] += l[2 * i + half] * a;
                    sums[1][2 * i + half] += r[2 * i + half] * a;
                }
            }
            if (newest == nullptr || v.age > newest->age) newest = &v;
        }
        if (newest != nullptr) for (size_t i = 0; i < 2; ++i) shown[i].store (newest->now[wave1At + i], std::memory_order_relaxed);

        for (int i = 0; i < n; ++i)
        {
            dip = juce::jlimit (0.0f, 1.0f, dip + (isChanging && ! (wanted == setup) ? -dipStep : dipStep));
            const auto gain = loud.getNextValue() * dip;
            at = (at + 2) & 63;
            for (size_t ch = 0; ch < 2; ++ch)
            {
                auto& h = history[ch];
                h[(size_t) ((at - 1) & 63)] = sums[ch][2 * i];
                h[(size_t) at] = sums[ch][2 * i + 1];
                float sum = 0.0f;
                for (int t = 0; t < taps; ++t) sum += kernel[(size_t) t] * h[(size_t) ((at - t) & 63)];
                dc[ch] += (sum - dc[ch]) * blockDc;
                out[ch][done + i] = (sum - dc[ch]) * gain;
            }
        }
        done += n;
    }
    for (; event != midi.end(); ++event) handle ((*event).getMessage());
}

//==============================================================================
const std::vector<WaveSound>& waveSounds()
{
    enum { shapes, talker, yoi, fmGrowl, fmTalk, throat, machine, syncSweep, choir, glass, comb, swarm };
    enum { down2, down1, same, up1, up2 };
    enum { smooth, rise, fall, squareLfo, randomLfo };
    enum { straight, bend, sync, fm };
    enum { low24, low12, bandpass, highpass, vowel };
    constexpr auto type = "filterType";
    static const std::vector<WaveSound> sounds {
        // Growls. The wheel always does something worth doing.
        { "Talk To Me", "Wave growls", { { "table1", fmTalk }, { "wave1", 0.5f }, { "octave1", down1 }, { "lfoRate1", 1.6f }, { "lfo1Wave1", 0.5f }, { "table2", talker }, { "wave2", 0.5f }, { "octave2", down1 }, { "level2", 0.5f },
            { "lfo1Wave2", 0.4f }, { type, low24 }, { "cutoff", 5200 }, { "drive", 0.35f }, { "bite", 0.45f }, { "sub", 0.45f }, { "wheelWarp", 0.4f }, { "warpType1", bend }, { "warp1", 0 } } },
        { "Yoi Yoi", "Wave growls", { { "table1", yoi }, { "wave1", 0.5f }, { "octave1", down1 }, { "lfoRate1", 3.2f }, { "lfo1Wave1", 0.5f }, { type, vowel }, { "cutoff", 900 }, { "lfo1Filter", 0.4f }, { "resonance", 0.35f },
            { "drive", 0.4f }, { "bite", 0.6f }, { "sub", 0.5f }, { "wheelWave1", 0.35f }, { "volume", 1 } } },
        { "Wheel Mouth", "Wave growls", { { "table1", talker }, { "wave1", 0.02f }, { "octave1", down1 }, { "wheelWave1", 0.98f }, { "table2", fmGrowl }, { "wave2", 0.15f }, { "octave2", down1 }, { "level2", 0.5f }, { "wheelWave2", 0.5f },
            { "cutoff", 4200 }, { "drive", 0.45f }, { "bite", 0.5f }, { "sub", 0.45f } } },
        { "Angry Robot", "Wave growls", { { "table1", machine }, { "wave1", 0.4f }, { "octave1", down1 }, { "warpType1", fm }, { "warp1", 0.35f }, { "table2", shapes }, { "wave2", 0 }, { "level2", 0 }, { "octave2", same },
            { "lfoRate1", 4 }, { "lfoShape1", fall }, { "lfo1Wave1", 0.4f }, { "lfo1Filter", 0.3f }, { type, vowel }, { "cutoff", 1300 }, { "resonance", 0.5f }, { "drive", 0.3f }, { "bite", 0.65f }, { "sub", 0.5f }, { "wheelWarp", 0.5f } } },
        { "Say Yeah", "Wave growls", { { "table1", talker }, { "wave1", 1 }, { "octave1", down1 }, { "envWave1", -0.55f }, { "shapeAttack", 160 }, { "shapeDecay", 700 }, { "shapeSustain", 0.6f }, { "table2", throat }, { "wave2", 0.25f },
            { "octave2", down1 }, { "level2", 0.45f }, { "envWave2", 0.5f }, { "cutoff", 6000 }, { "drive", 0.4f }, { "bite", 0.5f }, { "sub", 0.45f }, { "wheelWave1", -0.4f } } },
        { "Throat Gravel", "Wave growls", { { "table1", throat }, { "wave1", 0.45f }, { "octave1", down1 }, { "lfoRate1", 2.1f }, { "lfo1Wave1", 0.35f }, { "lfoRate2", 27 }, { "lfo2Filter", 0.15f }, { "cutoff", 1500 }, { "resonance", 0.4f },
            { "lfo1Filter", 0.25f }, { "drive", 0.5f }, { "bite", 0.5f }, { "sub", 0.5f }, { "wheelFilter", 0.4f } } },
        { "Alien Argument", "Wave growls", { { "table1", fmTalk }, { "wave1", 0.5f }, { "octave1", down1 }, { "lfoShape1", randomLfo }, { "lfoRate1", 7 }, { "lfo1Wave1", 0.5f }, { "warpType1", sync }, { "warp1", 0.05f }, { "lfoRate2", 0.7f },
            { "lfo2Warp", 0.15f }, { type, vowel }, { "cutoff", 900 }, { "lfo1Filter", 0.35f }, { "resonance", 0.45f }, { "bite", 0.6f }, { "drive", 0.3f }, { "sub", 0.4f }, { "wheelPitch", 0.6f } } },
        { "Wide Snarl", "Wave growls", { { "table1", fmGrowl }, { "wave1", 0.45f }, { "octave1", down1 }, { "copies", 4 }, { "detune", 0.3f }, { "spread", 0.9f }, { "table2", yoi }, { "wave2", 0.4f }, { "octave2", down1 }, { "level2", 0.6f },
            { "lfoRate1", 1.2f }, { "lfo1Wave1", 0.4f }, { "lfo1Wave2", 0.4f }, { "cutoff", 3800 }, { "resonance", 0.25f }, { "lfo1Filter", 0.2f }, { "drive", 0.35f }, { "bite", 0.4f }, { "sub", 0.5f }, { "wheelFilter", 0.3f } } },
        { "Metal Gargle", "Wave growls", { { "table1", fmGrowl }, { "wave1", 0.6f }, { "octave1", down1 }, { "warpType1", fm }, { "warp1", 0.3f }, { "table2", shapes }, { "wave2", 0 }, { "octave2", up1 }, { "semitone2", 7 }, { "lfoRate1", 5.5f },
            { "lfo1Warp", 0.3f }, { "lfo1Wave1", 0.25f }, { type, bandpass }, { "cutoff", 900 }, { "resonance", 0.25f }, { "lfo1Filter", 0.25f }, { "bite", 0.7f }, { "drive", 0.3f }, { "sub", 0.55f }, { "wheelWarp", 0.5f } } },

        { "Wub", "Wave basses", { { "wave1", 0.6f }, { "octave1", down1 }, { "wave2", 0.5f }, { "octave2", down1 }, { "fine2", 9 }, { "level2", 0.7f }, { "cutoff", 450 }, { "resonance", 0.45f }, { "lfoRate1", 2.8f }, { "lfo1Filter", 0.45f },
            { "drive", 0.35f }, { "bite", 0.3f }, { "sub", 0.6f }, { "wheelFilter", 0.4f } } },
        { "Clean Sub", "Wave basses", { { "wave1", 0.06f }, { "octave1", down1 }, { "level1", 0.9f }, { "sub", 0.3f }, { "loudAttack", 4 }, { "loudRelease", 90 }, { "wheelWave1", 0.4f }, { "volume", 2 } } },
        { "Wide Reese", "Wave basses", { { "wave1", 0.5f }, { "octave1", down1 }, { "copies", 3 }, { "detune", 0.45f }, { "cutoff", 900 }, { "resonance", 0.2f }, { "lfoRate2", 0.2f }, { "lfo2Filter", 0.2f }, { "drive", 0.4f }, { "sub", 0.5f },
            { "wheelFilter", 0.5f }, { "volume", 2 } } },
        { "Plucked Bass", "Wave basses", { { "table1", syncSweep }, { "wave1", 0.05f }, { "octave1", down1 }, { "envWave1", 0.35f }, { "shapeDecay", 220 }, { "cutoff", 300 }, { "envFilter", 0.6f }, { "resonance", 0.3f }, { "loudDecay", 700 },
            { "loudSustain", 0.35f }, { "sub", 0.5f }, { "drive", 0.3f }, { "touch", 0.5f }, { "wheelFilter", 0.4f }, { "volume", 2 } } },
        { "Digital Slap", "Wave basses", { { "table1", machine }, { "wave1", 0.1f }, { "octave1", down1 }, { "envWave1", 0.6f }, { "shapeDecay", 160 }, { "cutoff", 700 }, { "envFilter", 0.5f }, { "resonance", 0.2f }, { "loudDecay", 900 },
            { "loudSustain", 0.3f }, { "bite", 0.3f }, { "sub", 0.4f }, { "touch", 0.6f }, { "wheelWave1", 0.4f }, { "volume", 2 } } },

        { "Huge Saws", "Wave leads", { { "wave1", 0.5f }, { "copies", 6 }, { "detune", 0.45f }, { "spread", 1 }, { "wave2", 0.5f }, { "octave2", up1 }, { "level2", 0.4f }, { "cutoff", 9000 }, { "voices", 1 }, { "loudRelease", 260 }, { "wheelFilter", -0.5f }, { "volume", 0 } } },
        { "Sync Lead", "Wave leads", { { "wave1", 0.5f }, { "warpType1", sync }, { "warp1", 0.25f }, { "lfoRate1", 0.4f }, { "lfo1Warp", 0.2f }, { "copies", 1 }, { "detune", 0.2f }, { "cutoff", 7500 }, { "bite", 0.25f }, { "glide", 60 },
            { "wheelWarp", 0.5f }, { "loudRelease", 200 }, { "volume", 1 } } },
        { "Singing Robot", "Wave leads", { { "table1", choir }, { "wave1", 0.3f }, { "lfoRate1", 5.4f }, { "lfo1Pitch", 0.15f }, { "lfoRate2", 0.35f }, { "lfo2Wave1", 0.3f }, { type, vowel }, { "cutoff", 800 }, { "lfo2Filter", 0.2f }, { "resonance", 0.4f },
            { "glide", 90 }, { "bite", 0.3f }, { "loudAttack", 20 }, { "loudRelease", 250 }, { "wheelFilter", 0.4f }, { "volume", 4 } } },
        { "Needle", "Wave leads", { { "table1", yoi }, { "wave1", 0.2f }, { "lfoRate1", 0.5f }, { "lfo1Wave1", 0.2f }, { "wave2", 0.5f }, { "level2", 0.45f }, { "cutoff", 8000 }, { "glide", 40 }, { "drive", 0.2f }, { "wheelWave1", 0.7f }, { "loudRelease", 180 } } },

        { "Drifting Pad", "Wave pads", { { "table1", choir }, { "wave1", 0.5f }, { "copies", 4 }, { "detune", 0.35f }, { "spread", 1 }, { "table2", comb }, { "wave2", 0.4f }, { "level2", 0.5f }, { "lfoRate1", 0.11f }, { "lfo1Wave1", 0.4f }, { "lfoRate2", 0.17f },
            { "lfo2Wave2", 0.4f }, { "lfoRestart", 0 }, { "cutoff", 3500 }, { "voices", 1 }, { "loudAttack", 600 }, { "loudRelease", 1800 }, { "touch", 0.15f }, { "wheelFilter", 0.4f }, { "volume", 3 } } },
        { "Swarm Pad", "Wave pads", { { "table1", swarm }, { "wave1", 0.5f }, { "copies", 2 }, { "detune", 0.3f }, { "spread", 1 }, { "wave2", 0.5f }, { "octave2", down1 }, { "level2", 0.45f }, { "lfoRate1", 0.07f }, { "lfoShape1", rise }, { "lfo1Wave1", 0.5f },
            { "lfoRestart", 0 }, { "cutoff", 2500 }, { "voices", 1 }, { "loudAttack", 900 }, { "loudRelease", 2200 }, { "touch", 0.15f }, { "wheelFilter", 0.5f }, { "volume", 3 } } },
        { "Vowel Choir", "Wave pads", { { "table1", choir }, { "wave1", 0.6f }, { "copies", 4 }, { "detune", 0.3f }, { "spread", 1 }, { type, vowel }, { "cutoff", 700 }, { "lfoRate2", 0.13f }, { "lfo2Filter", 0.25f }, { "lfoRestart", 0 }, { "resonance", 0.15f },
            { "voices", 1 }, { "loudAttack", 350 }, { "loudRelease", 1200 }, { "touch", 0.2f }, { "wheelFilter", 0.5f }, { "volume", 2 } } },

        { "Glass Keys", "Wave keys", { { "table1", glass }, { "wave1", 0.15f }, { "envWave1", 0.6f }, { "shapeDecay", 900 }, { "copies", 1 }, { "detune", 0.15f }, { "voices", 1 }, { "loudDecay", 2200 }, { "loudSustain", 0.1f }, { "loudRelease", 700 },
            { "touch", 0.7f }, { "wheelWave1", 0.5f }, { "volume", 1 } } },
        { "Digital Bells", "Wave keys", { { "table1", glass }, { "wave1", 0.8f }, { "envWave1", 0.2f }, { "warpType1", fm }, { "warp1", 0.1f }, { "envWarp", 0.35f }, { "shapeDecay", 1400 }, { "octave2", up1 }, { "semitone2", 7 }, { "voices", 1 }, { "loudDecay", 3500 },
            { "loudSustain", 0 }, { "loudRelease", 2500 }, { "touch", 0.6f }, { "wheelWarp", 0.4f }, { "volume", 2 } } },
        { "Comb Organ", "Wave keys", { { "table1", comb }, { "wave1", 0.3f }, { "lfoRate1", 0.3f }, { "lfo1Wave1", 0.15f }, { "voices", 1 }, { "cutoff", 6000 }, { "loudAttack", 5 }, { "loudRelease", 90 }, { "touch", 0 }, { "wheelWave1", 0.6f }, { "volume", -1 } } },
        { "Sweep Stabs", "Wave keys", { { "wave1", 0.5f }, { "copies", 4 }, { "detune", 0.35f }, { "spread", 1 }, { "cutoff", 500 }, { "envFilter", 0.7f }, { "shapeDecay", 350 }, { "resonance", 0.25f }, { "voices", 1 }, { "loudDecay", 700 }, { "loudSustain", 0.2f },
            { "loudRelease", 300 }, { "touch", 0.5f }, { "wheelFilter", 0.4f }, { "volume", 2 } } },

        // More of each
        { "Grind Teeth", "Wave growls", { { "table1", machine }, { "wave1", 0.55f }, { "octave1", down1 }, { "lfoRate1", 2.4f }, { "lfoShape1", rise }, { "lfo1Wave1", 0.4f }, { "table2", throat }, { "wave2", 0.5f }, { "octave2", down1 }, { "level2", 0.5f },
            { "lfo1Wave2", -0.3f }, { "cutoff", 2600 }, { "resonance", 0.3f }, { "lfo1Filter", 0.25f }, { "drive", 0.45f }, { "bite", 0.45f }, { "sub", 0.5f }, { "wheelFilter", 0.4f } } },
        { "Slow Mouth", "Wave growls", { { "table1", talker }, { "wave1", 0.5f }, { "octave1", down1 }, { "lfoRate1", 0.45f }, { "lfo1Wave1", 0.5f }, { "copies", 2 }, { "detune", 0.25f }, { type, vowel }, { "cutoff", 750 }, { "lfo1Filter", 0.35f },
            { "resonance", 0.4f }, { "drive", 0.35f }, { "bite", 0.4f }, { "sub", 0.5f }, { "wheelWarp", 0.4f }, { "warpType1", bend }, { "warp1", 0.05f } } },
        { "Chainsaw Choir", "Wave growls", { { "table1", choir }, { "wave1", 0.4f }, { "octave1", down1 }, { "warpType1", sync }, { "warp1", 0.2f }, { "lfoRate1", 3 }, { "lfo1Warp", 0.25f }, { "copies", 3 }, { "detune", 0.3f }, { "cutoff", 4500 },
            { "drive", 0.5f }, { "bite", 0.6f }, { "sub", 0.4f }, { "wheelWarp", 0.5f } } },

        { "Hollow Sub", "Wave basses", { { "wave1", 0.72f }, { "octave1", down1 }, { "cutoff", 320 }, { "resonance", 0.15f }, { "envFilter", 0.15f }, { "shapeDecay", 300 }, { "sub", 0.5f }, { "loudRelease", 100 }, { "wheelFilter", 0.5f }, { "volume", 3 } } },
        { "Talking Bass", "Wave basses", { { "table1", talker }, { "wave1", 0.15f }, { "octave1", down1 }, { "envWave1", 0.6f }, { "shapeDecay", 350 }, { "shapeSustain", 0.2f }, { "cutoff", 3000 }, { "sub", 0.5f }, { "drive", 0.25f }, { "loudDecay", 1500 },
            { "loudSustain", 0.6f }, { "touch", 0.5f }, { "wheelWave1", 0.5f }, { "volume", 1 } } },
        { "Glass Bass", "Wave basses", { { "table1", glass }, { "wave1", 0.1f }, { "octave1", down1 }, { "envWave1", 0.4f }, { "shapeDecay", 260 }, { "sub", 0.6f }, { "cutoff", 2500 }, { "loudDecay", 1200 }, { "loudSustain", 0.35f }, { "loudRelease", 120 },
            { "touch", 0.6f }, { "wheelWave1", 0.5f }, { "volume", 2 } } },
        { "Comb Bass", "Wave basses", { { "table1", comb }, { "wave1", 0.1f }, { "octave1", down1 }, { "envWave1", 0.5f }, { "shapeDecay", 500 }, { "copies", 1 }, { "detune", 0.2f }, { "cutoff", 1800 }, { "sub", 0.4f }, { "drive", 0.3f }, { "loudRelease", 110 },
            { "wheelWave1", 0.5f }, { "volume", 1 } } },

        { "Seven Saws", "Wave leads", { { "wave1", 0.5f }, { "copies", 6 }, { "detune", 0.6f }, { "spread", 1 }, { "cutoff", 11000 }, { "envFilter", -0.15f }, { "shapeDecay", 900 }, { "glide", 45 }, { "loudRelease", 300 }, { "wheelFilter", -0.4f }, { "volume", 1 } } },
        { "FM Flute", "Wave leads", { { "wave1", 0.05f }, { "warpType1", fm }, { "warp1", 0.12f }, { "envWarp", 0.15f }, { "wave2", 0 }, { "octave2", up1 }, { "level2", 0.12f }, { "noise", 0.03f }, { "shapeDecay", 300 }, { "lfoRate1", 5.2f }, { "lfo1Pitch", 0.12f },
            { "cutoff", 5000 }, { "glide", 50 }, { "loudAttack", 35 }, { "loudRelease", 220 }, { "wheelWarp", 0.4f }, { "volume", 2 } } },
        { "Pulse Runner", "Wave leads", { { "wave1", 0.8f }, { "lfoRate1", 0.7f }, { "lfo1Wave1", 0.15f }, { "copies", 1 }, { "detune", 0.2f }, { "wave2", 0.75f }, { "octave2", down1 }, { "level2", 0.45f }, { "cutoff", 4200 }, { "resonance", 0.25f }, { "envFilter", 0.2f },
            { "glide", 35 }, { "loudRelease", 180 }, { "wheelWave1", 0.2f }, { "volume", 1 } } },
        { "Swarm Lead", "Wave leads", { { "table1", swarm }, { "wave1", 0.3f }, { "copies", 2 }, { "detune", 0.25f }, { "spread", 0.9f }, { "lfoRate1", 0.3f }, { "lfo1Wave1", 0.25f }, { "cutoff", 7000 }, { "bite", 0.2f }, { "glide", 60 }, { "loudRelease", 260 },
            { "wheelWave1", 0.6f }, { "volume", 2 } } },

        { "Glass Cathedral", "Wave pads", { { "table1", glass }, { "wave1", 0.3f }, { "copies", 3 }, { "detune", 0.25f }, { "spread", 1 }, { "table2", choir }, { "wave2", 0.5f }, { "octave2", down1 }, { "level2", 0.5f }, { "lfoRate1", 0.09f }, { "lfo1Wave1", 0.3f },
            { "lfoRestart", 0 }, { "cutoff", 4200 }, { "voices", 1 }, { "loudAttack", 900 }, { "loudRelease", 2600 }, { "touch", 0.15f }, { "wheelFilter", 0.4f }, { "volume", 3 } } },
        { "Warm Blanket", "Wave pads", { { "wave1", 0.5f }, { "copies", 5 }, { "detune", 0.4f }, { "spread", 1 }, { "wave2", 0.25f }, { "octave2", down1 }, { "level2", 0.5f }, { "cutoff", 900 }, { "lfoRate2", 0.1f }, { "lfo2Filter", 0.15f }, { "lfoRestart", 0 },
            { "voices", 1 }, { "loudAttack", 500 }, { "loudRelease", 1600 }, { "touch", 0.2f }, { "wheelFilter", 0.5f }, { "volume", 1.5f } } },
        { "Breathing Machine", "Wave pads", { { "table1", machine }, { "wave1", 0.2f }, { "copies", 2 }, { "detune", 0.3f }, { "spread", 1 }, { "lfoRate1", 0.25f }, { "lfo1Wave1", 0.2f }, { "lfo1Filter", 0.3f }, { "lfoRestart", 0 }, { "cutoff", 1100 }, { "resonance", 0.2f },
            { "noise", 0.05f }, { "voices", 1 }, { "loudAttack", 700 }, { "loudRelease", 2000 }, { "touch", 0.15f }, { "wheelWave1", 0.4f }, { "volume", 2 } } },
        { "Rising Tide", "Wave pads", { { "table1", syncSweep }, { "wave1", 0.05f }, { "envWave1", 0.4f }, { "shapeAttack", 3500 }, { "shapeDecay", 4000 }, { "shapeSustain", 0.5f }, { "copies", 3 }, { "detune", 0.3f }, { "spread", 1 }, { "cutoff", 1400 },
            { "envFilter", 0.3f }, { "voices", 1 }, { "loudAttack", 800 }, { "loudRelease", 2200 }, { "touch", 0.15f }, { "wheelFilter", 0.4f }, { "volume", 3 } } },

        { "Tine Keys", "Wave keys", { { "wave1", 0.02f }, { "warpType1", fm }, { "warp1", 0.08f }, { "envWarp", 0.35f }, { "wave2", 0 }, { "octave2", up2 }, { "shapeDecay", 350 }, { "voices", 1 }, { "loudDecay", 2600 }, { "loudSustain", 0.1f }, { "loudRelease", 350 },
            { "touch", 0.7f }, { "wheelWarp", 0.3f }, { "volume", 3 } } },
        { "Pluck Rain", "Wave keys", { { "table1", comb }, { "wave1", 0.5f }, { "envWave1", -0.4f }, { "shapeDecay", 260 }, { "copies", 2 }, { "detune", 0.2f }, { "spread", 1 }, { "cutoff", 900 }, { "envFilter", 0.5f }, { "voices", 1 }, { "loudDecay", 900 },
            { "loudSustain", 0 }, { "loudRelease", 800 }, { "touch", 0.6f }, { "wheelWave1", 0.4f }, { "volume", 0.7f } } },
        { "Trance Pluck", "Wave keys", { { "wave1", 0.5f }, { "copies", 5 }, { "detune", 0.45f }, { "spread", 1 }, { "cutoff", 350 }, { "envFilter", 0.75f }, { "shapeDecay", 220 }, { "resonance", 0.15f }, { "voices", 1 }, { "loudDecay", 1200 }, { "loudSustain", 0.15f },
            { "loudRelease", 450 }, { "touch", 0.5f }, { "wheelFilter", 0.5f }, { "volume", -1.5f } } },

        { "Chewing Gum", "Wave growls", { { "table1", yoi }, { "wave1", 0.3f }, { "octave1", down1 }, { "lfoShape1", rise }, { "lfoRate1", 2.4f }, { "lfo1Wave1", 0.6f },
            { "warpType1", bend }, { "warp1", 0.2f }, { "filterType", vowel }, { "cutoff", 700 }, { "lfo1Filter", 0.3f }, { "resonance", 0.4f }, { "drive", 0.4f },
            { "bite", 0.4f }, { "sub", 0.5f }, { "wheelWave1", 0.5f } } },
        { "Rusty Hinge", "Wave growls", { { "table1", syncSweep }, { "wave1", 0.2f }, { "octave1", down1 }, { "envWave1", 0.7f }, { "shapeAttack", 500 },
            { "shapeDecay", 900 }, { "warpType1", fm }, { "warp1", 0.25f }, { "filterType", bandpass }, { "cutoff", 1100 }, { "resonance", 0.4f }, { "drive", 0.5f },
            { "bite", 0.6f }, { "sub", 0.5f }, { "wheelWarp", 0.5f } } },
        { "Lawnmower", "Wave growls", { { "table1", machine }, { "wave1", 0.3f }, { "octave1", down1 }, { "lfoShape1", squareLfo }, { "lfoRate1", 13 },
            { "lfo1Wave1", 0.4f }, { "lfo1Filter", 0.3f }, { "cutoff", 1500 }, { "resonance", 0.3f }, { "drive", 0.6f }, { "bite", 0.4f }, { "sub", 0.6f },
            { "wheelFilter", 0.4f } } },
        { "Dinosaur", "Wave growls", { { "table1", throat }, { "wave1", 0.7f }, { "octave1", down2 }, { "table2", fmGrowl }, { "wave2", 0.3f }, { "octave2", down1 },
            { "level2", 0.6f }, { "lfoRate1", 0.7f }, { "lfo1Wave1", 0.3f }, { "lfo1Wave2", 0.3f }, { "filterType", vowel }, { "cutoff", 500 }, { "resonance", 0.5f },
            { "lfo1Filter", 0.3f }, { "drive", 0.5f }, { "bite", 0.5f }, { "sub", 0.5f }, { "glide", 120 } } },
        { "Gurgling Drain", "Wave growls", { { "table1", talker }, { "wave1", 0.5f }, { "octave1", down1 }, { "lfoShape1", randomLfo }, { "lfoRate1", 12 },
            { "lfo1Wave1", 0.5f }, { "filterType", bandpass }, { "cutoff", 700 }, { "resonance", 0.5f }, { "lfo1Filter", 0.4f }, { "bite", 0.5f }, { "drive", 0.2f },
            { "sub", 0.5f }, { "wheelPitch", 0.3f } } },
        { "Barking Dog", "Wave growls", { { "table1", talker }, { "wave1", 0.8f }, { "octave1", down1 }, { "envWave1", -0.7f }, { "shapeDecay", 180 },
            { "filterType", vowel }, { "cutoff", 800 }, { "envFilter", 0.4f }, { "resonance", 0.5f }, { "drive", 0.5f }, { "bite", 0.5f }, { "sub", 0.4f },
            { "loudDecay", 300 }, { "loudSustain", 0.2f }, { "loudRelease", 70 }, { "wheelWave1", 0.3f } } },
        { "Wounded Robot", "Wave growls", { { "table1", fmTalk }, { "wave1", 0.6f }, { "octave1", down1 }, { "warpType1", sync }, { "warp1", 0.3f }, { "lfoRate1", 0.9f },
            { "lfoShape1", fall }, { "lfo1Warp", 0.4f }, { "lfo1Pitch", -0.08f }, { "filterType", low12 }, { "cutoff", 3000 }, { "resonance", 0.4f }, { "bite", 0.7f },
            { "drive", 0.3f }, { "sub", 0.4f }, { "wheelWarp", 0.5f } } },

        { "Rubber Tube", "Wave basses", { { "table1", comb }, { "wave1", 0.2f }, { "octave1", down1 }, { "envWave1", 0.4f }, { "shapeDecay", 300 }, { "cutoff", 700 },
            { "resonance", 0.35f }, { "envFilter", 0.3f }, { "sub", 0.4f }, { "loudRelease", 80 }, { "wheelWave1", 0.5f } } },
        { "Electric Eel", "Wave basses", { { "table1", syncSweep }, { "wave1", 0.4f }, { "octave1", down1 }, { "lfoRate2", 0.4f }, { "lfo2Wave1", 0.3f },
            { "cutoff", 1200 }, { "resonance", 0.35f }, { "envFilter", 0.35f }, { "shapeDecay", 250 }, { "drive", 0.4f }, { "sub", 0.4f }, { "wheelFilter", 0.4f } } },
        { "Machine Shop Bass", "Wave basses", { { "table1", machine }, { "wave1", 0.15f }, { "octave1", down1 }, { "copies", 1 }, { "detune", 0.2f }, { "cutoff", 900 },
            { "resonance", 0.15f }, { "drive", 0.5f }, { "bite", 0.3f }, { "sub", 0.5f }, { "envWave1", 0.3f }, { "shapeDecay", 120 }, { "wheelWave1", 0.4f } } },
        { "Slow Motion Bass", "Wave basses", { { "table1", fmGrowl }, { "wave1", 0.05f }, { "octave1", down1 }, { "lfoRate1", 0.15f }, { "lfo1Wave1", 0.35f },
            { "lfoRestart", 0 }, { "cutoff", 1100 }, { "drive", 0.3f }, { "sub", 0.6f }, { "glide", 180 }, { "loudRelease", 200 }, { "wheelFilter", 0.5f } } },
        { "Choir Pit Bass", "Wave basses", { { "table1", choir }, { "wave1", 0.3f }, { "octave1", down2 }, { "table2", shapes }, { "wave2", 0.05f }, { "octave2", down1 },
            { "level2", 0.5f }, { "cutoff", 700 }, { "resonance", 0.1f }, { "envFilter", 0.2f }, { "sub", 0.3f }, { "loudRelease", 120 }, { "wheelWave1", 0.6f } } },
        { "Short Circuit", "Wave basses", { { "warpType1", fm }, { "warp1", 0.05f }, { "wave1", 0.1f }, { "octave1", down1 }, { "envWarp", 0.7f }, { "shapeDecay", 90 },
            { "cutoff", 2500 }, { "sub", 0.5f }, { "loudDecay", 260 }, { "loudSustain", 0.15f }, { "loudRelease", 50 }, { "drive", 0.2f }, { "wheelWarp", 0.4f } } },
        { "Square Dance Bass", "Wave basses", { { "wave1", 0.85f }, { "octave1", down1 }, { "cutoff", 500 }, { "resonance", 0.4f }, { "envFilter", 0.5f },
            { "shapeDecay", 160 }, { "sub", 0.2f }, { "loudDecay", 400 }, { "loudSustain", 0.3f }, { "loudRelease", 60 }, { "wheelFilter", 0.4f } } },
        { "Fat Seven", "Wave basses", { { "copies", 6 }, { "detune", 0.35f }, { "wave1", 0.55f }, { "octave1", down1 }, { "spread", 0.5f }, { "sub", 0.7f },
            { "cutoff", 1600 }, { "resonance", 0.1f }, { "envFilter", 0.25f }, { "shapeDecay", 400 }, { "drive", 0.25f }, { "loudRelease", 110 }, { "wheelFilter", 0.4f } } },

        { "Glass Whistle", "Wave leads", { { "table1", glass }, { "wave1", 0.1f }, { "octave1", up1 }, { "copies", 1 }, { "detune", 0.1f }, { "cutoff", 9000 },
            { "lfoRate1", 5.5f }, { "lfo1Pitch", 0.01f }, { "loudAttack", 25 }, { "glide", 60 }, { "loudRelease", 250 }, { "wheelWave1", 0.6f } } },
        { "Talking Lead", "Wave leads", { { "table1", talker }, { "wave1", 0.2f }, { "copies", 2 }, { "detune", 0.15f }, { "envWave1", 0.5f }, { "shapeAttack", 120 },
            { "shapeDecay", 500 }, { "shapeSustain", 0.3f }, { "cutoff", 6000 }, { "glide", 50 }, { "loudRelease", 200 }, { "wheelWave1", 0.5f } } },
        { "Bent Reed Lead", "Wave leads", { { "wave1", 0.7f }, { "warpType1", bend }, { "warp1", 0.6f }, { "cutoff", 3500 }, { "resonance", 0.2f }, { "envWarp", -0.3f },
            { "shapeDecay", 350 }, { "lfoRate1", 5.8f }, { "lfo1Pitch", 0.008f }, { "glide", 45 }, { "wheelWarp", 0.4f } } },
        { "Laser Fingers", "Wave leads", { { "table1", syncSweep }, { "wave1", 0.9f }, { "copies", 3 }, { "detune", 0.2f }, { "envWave1", -0.8f }, { "shapeDecay", 450 },
            { "cutoff", 12000 }, { "bite", 0.2f }, { "glide", 20 }, { "loudRelease", 260 }, { "wheelWave1", 0.5f } } },
        { "Bit Of A Scream", "Wave leads", { { "table1", machine }, { "wave1", 0.6f }, { "copies", 2 }, { "detune", 0.25f }, { "warpType1", sync }, { "warp1", 0.15f },
            { "lfoRate2", 0.5f }, { "lfo2Warp", 0.15f }, { "cutoff", 5000 }, { "resonance", 0.4f }, { "drive", 0.5f }, { "bite", 0.5f }, { "glide", 35 },
            { "wheelWarp", 0.6f } } },
        { "Hollow Harmonics", "Wave leads", { { "table1", comb }, { "wave1", 0.6f }, { "table2", comb }, { "wave2", 0.2f }, { "level2", 0.6f }, { "fine2", 6 },
            { "lfoRate1", 0.3f }, { "lfo1Wave1", 0.3f }, { "lfo1Wave2", -0.2f }, { "cutoff", 8000 }, { "glide", 30 }, { "loudRelease", 300 }, { "wheelWave1", 0.4f } } },
        { "Tiny Violin", "Wave leads", { { "wave1", 0.52f }, { "copies", 1 }, { "detune", 0.12f }, { "octave1", up1 }, { "filterType", bandpass }, { "cutoff", 2200 },
            { "resonance", 0.05f }, { "loudAttack", 90 }, { "lfoRate1", 5.9f }, { "lfo1Pitch", 0.014f }, { "glide", 40 }, { "loudRelease", 180 }, { "wheelFilter", 0.4f } } },
        { "Fifth Runner", "Wave leads", { { "table1", shapes }, { "wave1", 0.5f }, { "table2", shapes }, { "wave2", 0.5f }, { "semitone2", 7 }, { "level2", 0.6f },
            { "copies", 3 }, { "detune", 0.2f }, { "cutoff", 7000 }, { "envFilter", 0.2f }, { "shapeDecay", 700 }, { "glide", 25 }, { "loudRelease", 260 },
            { "wheelFilter", 0.3f } } },
        { "Beehive Lead", "Wave leads", { { "table1", swarm }, { "wave1", 0.3f }, { "copies", 4 }, { "detune", 0.5f }, { "spread", 1 }, { "cutoff", 6000 },
            { "resonance", 0.2f }, { "lfoShape1", randomLfo }, { "lfoRate1", 9 }, { "lfo1Wave1", 0.2f }, { "glide", 30 }, { "loudRelease", 300 }, { "wheelWave1", 0.5f } } },
        { "Octave Bender", "Wave leads", { { "wave1", 0.4f }, { "table2", fmGrowl }, { "octave2", up1 }, { "wave2", 0.2f }, { "level2", 0.5f }, { "envPitch", -0.25f },
            { "shapeDecay", 80 }, { "cutoff", 5000 }, { "resonance", 0.25f }, { "glide", 30 }, { "wheelPitch", 0.5f }, { "loudRelease", 180 } } },

        { "Slow Vowels", "Wave pads", { { "table1", choir }, { "wave1", 0.3f }, { "copies", 4 }, { "detune", 0.2f }, { "lfoRate1", 0.1f }, { "lfo1Wave1", 0.5f },
            { "filterType", vowel }, { "cutoff", 800 }, { "lfoRate2", 0.07f }, { "lfo2Filter", 0.4f }, { "resonance", 0.2f }, { "loudAttack", 900 },
            { "loudRelease", 2500 }, { "voices", 1 }, { "wheelFilter", 0.4f } } },
        { "Northern Lights", "Wave pads", { { "table1", glass }, { "wave1", 0.4f }, { "table2", comb }, { "wave2", 0.5f }, { "octave2", up1 }, { "level2", 0.35f },
            { "copies", 3 }, { "detune", 0.25f }, { "lfoRate1", 0.13f }, { "lfo1Wave1", 0.4f }, { "lfoRate2", 0.09f }, { "lfo2Wave2", 0.4f }, { "cutoff", 5000 },
            { "loudAttack", 1200 }, { "loudRelease", 4000 }, { "voices", 1 }, { "lfoRestart", 0 } } },
        { "Wool Coat", "Wave pads", { { "wave1", 0.12f }, { "copies", 4 }, { "detune", 0.3f }, { "table2", choir }, { "wave2", 0.1f }, { "octave2", down1 },
            { "level2", 0.4f }, { "cutoff", 700 }, { "resonance", 0.05f }, { "loudAttack", 600 }, { "loudRelease", 1800 }, { "voices", 1 }, { "wheelFilter", 0.5f } } },
        { "Fog Machine", "Wave pads", { { "table1", machine }, { "wave1", 0.1f }, { "copies", 5 }, { "detune", 0.4f }, { "noise", 0.25f }, { "filterType", low12 },
            { "cutoff", 600 }, { "resonance", 0.3f }, { "lfoRate1", 0.08f }, { "lfo1Filter", 0.3f }, { "loudAttack", 1800 }, { "loudRelease", 3500 }, { "voices", 1 } } },
        { "Opening Flower", "Wave pads", { { "table1", syncSweep }, { "wave1", 0 }, { "copies", 3 }, { "envWave1", 0.9f }, { "shapeAttack", 4000 }, { "shapeDecay", 8000 },
            { "shapeSustain", 0.3f }, { "cutoff", 1500 }, { "envFilter", 0.3f }, { "loudAttack", 500 }, { "loudRelease", 2500 }, { "voices", 1 }, { "wheelWave1", 0.5f } } },
        { "Glass Ocean", "Wave pads", { { "table1", glass }, { "wave1", 0.7f }, { "warpType1", bend }, { "warp1", 0.4f }, { "lfoRate1", 0.2f }, { "lfo1Warp", 0.4f },
            { "copies", 4 }, { "detune", 0.2f }, { "filterType", highpass }, { "cutoff", 300 }, { "loudAttack", 1000 }, { "loudRelease", 3000 }, { "voices", 1 },
            { "lfoRestart", 0 } } },
        { "Crowd Of Ghosts", "Wave pads", { { "table1", swarm }, { "wave1", 0.6f }, { "table2", choir }, { "wave2", 0.7f }, { "level2", 0.6f }, { "copies", 4 },
            { "detune", 0.45f }, { "spread", 1 }, { "lfoRate1", 0.25f }, { "lfo1Wave1", 0.35f }, { "filterType", bandpass }, { "cutoff", 900 }, { "resonance", 0.15f },
            { "loudAttack", 1400 }, { "loudRelease", 3500 }, { "voices", 1 } } },
        { "Folded Paper", "Wave pads", { { "wave1", 0.65f }, { "warpType1", bend }, { "warp1", 0.1f }, { "lfoShape1", smooth }, { "lfoRate1", 0.33f },
            { "lfo1Warp", 0.45f }, { "copies", 2 }, { "detune", 0.15f }, { "cutoff", 2600 }, { "loudAttack", 350 }, { "loudRelease", 1400 }, { "voices", 1 },
            { "wheelWarp", 0.4f } } },
        { "Pulse Of The City", "Wave pads", { { "wave1", 0.8f }, { "copies", 4 }, { "detune", 0.2f }, { "lfoShape1", fall }, { "lfoRate1", 4 }, { "lfo1Filter", 0.45f },
            { "cutoff", 900 }, { "resonance", 0.3f }, { "loudAttack", 200 }, { "loudRelease", 900 }, { "voices", 1 }, { "wheelFilter", 0.4f } } },
        { "Fifths Aurora", "Wave pads", { { "table1", comb }, { "wave1", 0.3f }, { "table2", comb }, { "wave2", 0.6f }, { "semitone2", 7 }, { "level2", 0.55f },
            { "copies", 3 }, { "detune", 0.18f }, { "lfoRate2", 0.11f }, { "lfo2Wave1", 0.35f }, { "lfo2Wave2", -0.35f }, { "cutoff", 4000 }, { "loudAttack", 800 },
            { "loudRelease", 2600 }, { "voices", 1 } } },

        { "Music Box Waves", "Wave keys", { { "table1", glass }, { "wave1", 0.2f }, { "octave1", up2 }, { "loudDecay", 700 }, { "loudSustain", 0 }, { "loudRelease", 700 },
            { "cutoff", 9000 }, { "touch", 0.5f }, { "voices", 1 }, { "wheelWave1", 0.5f } } },
        { "Wooden Comb", "Wave keys", { { "table1", comb }, { "wave1", 0.8f }, { "envWave1", -0.6f }, { "shapeDecay", 120 }, { "cutoff", 2500 }, { "loudDecay", 500 },
            { "loudSustain", 0 }, { "loudRelease", 250 }, { "touch", 0.6f }, { "voices", 1 } } },
        { "Dream Clavinet", "Wave keys", { { "table1", machine }, { "wave1", 0.4f }, { "filterType", bandpass }, { "cutoff", 1000 }, { "resonance", 0.3f },
            { "envFilter", 0.4f }, { "shapeDecay", 140 }, { "loudDecay", 900 }, { "loudSustain", 0.1f }, { "loudRelease", 70 }, { "touch", 0.7f }, { "voices", 1 },
            { "bite", 0.2f } } },
        { "FM Electric", "Wave keys", { { "table1", shapes }, { "wave1", 0 }, { "warpType1", fm }, { "warp1", 0.05f }, { "envWarp", 0.35f }, { "shapeDecay", 350 },
            { "table2", shapes }, { "wave2", 0 }, { "octave2", up1 }, { "level2", 0.2f }, { "loudDecay", 2500 }, { "loudSustain", 0.05f }, { "loudRelease", 300 },
            { "touch", 0.7f }, { "voices", 1 }, { "wheelWarp", 0.4f } } },
        { "Organ Waves", "Wave keys", { { "table1", comb }, { "wave1", 0.1f }, { "table2", shapes }, { "wave2", 0 }, { "octave2", up1 }, { "level2", 0.5f },
            { "copies", 0 }, { "cutoff", 6000 }, { "loudRelease", 80 }, { "touch", 0 }, { "voices", 1 }, { "lfoRate1", 6.3f }, { "wheelPitch", 0 }, { "lfo1Pitch", 0.006f } } },
        { "Steel Rain", "Wave keys", { { "table1", fmTalk }, { "wave1", 0.9f }, { "envWave1", -0.8f }, { "shapeDecay", 200 }, { "octave1", up1 }, { "copies", 1 },
            { "detune", 0.15f }, { "cutoff", 7000 }, { "loudDecay", 900 }, { "loudSustain", 0 }, { "loudRelease", 1100 }, { "touch", 0.6f }, { "voices", 1 },
            { "spread", 1 } } },
        { "Choir Keys", "Wave keys", { { "table1", choir }, { "wave1", 0.5f }, { "envWave1", 0.3f }, { "shapeDecay", 900 }, { "copies", 2 }, { "detune", 0.18f },
            { "cutoff", 3000 }, { "loudDecay", 1800 }, { "loudSustain", 0.4f }, { "loudRelease", 500 }, { "touch", 0.5f }, { "voices", 1 } } },
        { "Sweeping Chimes", "Wave keys", { { "table1", syncSweep }, { "wave1", 0.6f }, { "octave1", up1 }, { "envWave1", -0.6f }, { "shapeDecay", 1500 },
            { "loudDecay", 2200 }, { "loudSustain", 0 }, { "loudRelease", 2000 }, { "cutoff", 8000 }, { "voices", 1 }, { "touch", 0.5f }, { "copies", 1 },
            { "detune", 0.1f } } },

        { "Zipper Pluck", "Wave plucks", { { "table1", syncSweep }, { "wave1", 0.1f }, { "envWave1", 0.9f }, { "shapeDecay", 70 }, { "copies", 2 }, { "detune", 0.2f },
            { "cutoff", 6000 }, { "loudDecay", 350 }, { "loudSustain", 0 }, { "loudRelease", 250 }, { "voices", 1 }, { "touch", 0.4f } } },
        { "Talking Pluck", "Wave plucks", { { "table1", talker }, { "wave1", 0.9f }, { "envWave1", -0.8f }, { "shapeDecay", 160 }, { "filterType", vowel },
            { "cutoff", 900 }, { "envFilter", 0.3f }, { "resonance", 0.3f }, { "loudDecay", 450 }, { "loudSustain", 0 }, { "loudRelease", 220 }, { "voices", 1 } } },
        { "Bubble Wrap", "Wave plucks", { { "table1", shapes }, { "wave1", 0.05f }, { "envPitch", 0.4f }, { "shapeDecay", 35 }, { "cutoff", 2500 }, { "resonance", 0.4f },
            { "envFilter", 0.3f }, { "loudDecay", 180 }, { "loudSustain", 0 }, { "loudRelease", 120 }, { "voices", 1 }, { "touch", 0.5f } } },
        { "Hall Of Plucks", "Wave plucks", { { "table1", swarm }, { "wave1", 0.2f }, { "copies", 4 }, { "detune", 0.3f }, { "spread", 1 }, { "cutoff", 1000 },
            { "envFilter", 0.5f }, { "shapeDecay", 220 }, { "resonance", 0.25f }, { "loudDecay", 1400 }, { "loudSustain", 0 }, { "loudRelease", 1500 }, { "voices", 1 } } },

        { "Dial Up", "Wave effects", { { "table1", machine }, { "wave1", 0.5f }, { "octave1", up1 }, { "lfoShape1", randomLfo }, { "lfoRate1", 16 }, { "lfo1Pitch", 0.7f },
            { "lfo1Wave1", 0.5f }, { "filterType", bandpass }, { "cutoff", 2000 }, { "resonance", 0.2f }, { "bite", 0.4f }, { "loudRelease", 60 } } },
        { "Creaking Ship", "Wave effects", { { "table1", throat }, { "wave1", 0.4f }, { "octave1", down2 }, { "lfoShape1", randomLfo }, { "lfoRate1", 1.5f },
            { "lfo1Pitch", 0.25f }, { "lfo1Wave1", 0.5f }, { "filterType", vowel }, { "cutoff", 700 }, { "resonance", 0.6f }, { "loudAttack", 200 },
            { "loudRelease", 900 }, { "bite", 0.3f } } },
        { "Space Zipper", "Wave effects", { { "table1", syncSweep }, { "wave1", 0.5f }, { "lfoShape1", rise }, { "lfoRate1", 0.8f }, { "lfo1Wave1", 0.5f },
            { "lfo1Pitch", 0.6f }, { "copies", 2 }, { "cutoff", 9000 }, { "loudAttack", 50 }, { "loudRelease", 1200 } } },
        { "Insect Night", "Wave effects", { { "table1", swarm }, { "wave1", 0.9f }, { "octave1", up2 }, { "lfoShape1", squareLfo }, { "lfoRate1", 18 },
            { "lfo1Filter", 0.6f }, { "lfoShape2", randomLfo }, { "lfoRate2", 2 }, { "lfo2Pitch", 0.1f }, { "filterType", bandpass }, { "cutoff", 4500 },
            { "resonance", 0.4f }, { "loudAttack", 400 }, { "loudRelease", 1000 }, { "voices", 1 } } },
        { "Reactor Alarm", "Wave effects", { { "table1", comb }, { "wave1", 0.5f }, { "lfoShape1", squareLfo }, { "lfoRate1", 1.6f }, { "lfo1Pitch", 0.3f },
            { "lfoRate2", 21 }, { "lfo2Wave1", 0.4f }, { "cutoff", 3000 }, { "resonance", 0.3f }, { "bite", 0.5f }, { "loudRelease", 200 } } },

        { "Melting Clock", "Wave effects", { { "table1", glass }, { "wave1", 0.5f }, { "envPitch", -0.8f }, { "shapeDecay", 5000 }, { "shapeAttack", 1 },
            { "lfoRate1", 0.4f }, { "lfo1Wave1", 0.5f }, { "copies", 2 }, { "detune", 0.4f }, { "loudAttack", 30 }, { "loudRelease", 1800 }, { "voices", 1 } } },
        { "Radio Between Stations", "Wave effects", { { "table1", fmTalk }, { "wave1", 0.5f }, { "noise", 0.5f }, { "lfoShape1", randomLfo }, { "lfoRate1", 4 },
            { "lfo1Wave1", 0.5f }, { "lfo1Filter", 0.6f }, { "filterType", bandpass }, { "cutoff", 1500 }, { "resonance", 0.4f }, { "bite", 0.6f }, { "loudAttack", 60 },
            { "loudRelease", 300 } } },

        { "Pneumatic Bass", "Wave basses", { { "table1", throat }, { "wave1", 0.1f }, { "octave1", down1 }, { "envWave1", 0.5f }, { "shapeDecay", 200 },
            { "filterType", low12 }, { "cutoff", 600 }, { "envFilter", 0.3f }, { "resonance", 0.3f }, { "noise", 0.05f }, { "sub", 0.5f }, { "loudDecay", 700 },
            { "loudSustain", 0.5f }, { "loudRelease", 70 } } },

        { "Yoi Clav", "Wave keys", { { "table1", yoi }, { "wave1", 0.7f }, { "envWave1", -0.5f }, { "shapeDecay", 150 }, { "filterType", highpass }, { "cutoff", 250 },
            { "loudDecay", 700 }, { "loudSustain", 0 }, { "loudRelease", 80 }, { "touch", 0.6f }, { "voices", 1 } } },
        { "Breath Bottles", "Wave keys", { { "table1", choir }, { "wave1", 0.8f }, { "octave1", up1 }, { "noise", 0.2f }, { "filterType", bandpass }, { "cutoff", 1200 },
            { "track", 0.7f }, { "resonance", 0.35f }, { "loudAttack", 25 }, { "loudDecay", 600 }, { "loudSustain", 0.4f }, { "loudRelease", 350 }, { "voices", 1 } } },
    };
    return sounds;
}

} // namespace ek
