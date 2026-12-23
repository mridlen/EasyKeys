#include "SupersawModule.h"
#include <complex>
#include <numeric>

namespace ek
{

// Where each saw sits, from -1 to 1: unevenly, so that they never line up, and across the
// stereo field in another order, so that the furthest out of tune aren't all on one side.
static const float* offsetsFor (int count)
{
    static constexpr float three[] { -1.0f, 0.0f, 0.98f }, five[] { -1.0f, -0.42f, 0.0f, 0.44f, 0.97f },
                           seven[] { -1.0f, -0.61f, -0.2f, 0.0f, 0.21f, 0.58f, 0.96f },
                           nine[] { -1.0f, -0.74f, -0.47f, -0.21f, 0.0f, 0.19f, 0.45f, 0.71f, 0.97f };
    return count == 3 ? three : count == 5 ? five : count == 7 ? seven : nine;
}

static const float* placesFor (int count)
{
    static constexpr float three[] { -1.0f, 0.0f, 1.0f }, five[] { 0.5f, -1.0f, 0.0f, 1.0f, -0.5f },
                           seven[] { -0.33f, 1.0f, -0.67f, 0.0f, 0.67f, -1.0f, 0.33f },
                           nine[] { 0.25f, -1.0f, 0.5f, -0.5f, 0.0f, 0.75f, -0.25f, 1.0f, -0.75f };
    return count == 3 ? three : count == 5 ? five : count == 7 ? seven : nine;
}

float SupersawModule::detuneOf (float knob, int saw, int count)
{
    // Fine control where it matters most: a little detune already shimmers, and all of it is wild
    const auto x = juce::jlimit (0.0f, 1.0f, knob);
    const auto widest = 1.2f * (0.1f * x + 0.4f * x * x + 0.5f * x * x * x * x);
    return widest * offsetsFor (count)[juce::jlimit (0, count - 1, saw)];
}

SupersawModule::SupersawModule() : Module ({ "supersaw", "Supersaw", "Detuned saws: trance leads, huge pads and stabs", 0xffff8fb8, true })
{
    saws = &add (Param::choice ("saws", "Saws", { "3 saws", "5 saws", "7 saws", "9 saws" }, 2));
    sawWave = &add (Param::choice ("sawWave", "Wave of the stack", { "Saws", "Squares" }, 0));
    detune = &add (Param::percent ("detune", "Detune", 0.5f));
    mix = &add (Param::percent ("mix", "Sides", 0.6f));
    width = &add (Param::percent ("width", "Width", 0.8f));
    freeRun = &add (Param::toggle ("freeRun", "Free-running: each note starts somewhere new", true));
    lowCut = &add (Param::percent ("lowCut", "Thin out", 0.4f));

    wave2 = &add (Param::choice ("wave2", "Oscillator 2 wave", { "Saw", "Square", "Triangle", "Sine" }, 0));
    octave2 = &add (Param::choice ("octave2", "Oscillator 2 octave", { "2 down", "1 down", "Same", "1 up", "2 up" }, 1));
    tune2 = &add (Param::linear ("tune2", "Oscillator 2 tune", -12.0f, 12.0f, 0.0f, "st", 2));
    level2 = &add (Param::percent ("level2", "Oscillator 2 level", 0.0f));
    sub = &add (Param::percent ("sub", "Sub", 0.0f));
    noise = &add (Param::percent ("noise", "Noise", 0.0f));

    filterType = &add (Param::choice ("filterType", "Filter type", { "Low pass, steep", "Low pass, gentle", "Band pass", "High pass" }, 0));
    cutoff = &add (Param::logarithmic ("cutoff", "Cutoff", 30.0f, 20000.0f, 9000.0f, "Hz"));
    resonance = &add (Param::percent ("resonance", "Resonance", 0.1f));
    envelope = &add (Param::linear ("envelope", "Envelope", -100.0f, 100.0f, 0.0f, "%", 0));
    track = &add (Param::percent ("track", "Key track", 0.5f));
    const auto contourOf = [this] (Param** to, const juce::String& id, const juce::String& name, float a, float d, float s, float r)
    {
        to[0] = &add (Param::logarithmic (id + "Attack", name + " attack", 1.0f, 8000.0f, a, "ms"));
        to[1] = &add (Param::logarithmic (id + "Decay", name + " decay", 5.0f, 12000.0f, d, "ms"));
        to[2] = &add (Param::percent (id + "Sustain", name + " sustain", s));
        to[3] = &add (Param::logarithmic (id + "Release", name + " release", 5.0f, 12000.0f, r, "ms"));
    };
    contourOf (filterAdsr, "filter", "Filter", 2.0f, 600.0f, 0.5f, 300.0f);
    contourOf (loudAdsr, "loud", "Loudness", 2.0f, 600.0f, 1.0f, 300.0f);

    lfoShape = &add (Param::choice ("lfoShape", "LFO shape", { "Smooth", "Triangle", "Square", "Ramp down", "Random" }, 0));
    lfoRate = &add (Param::logarithmic ("lfoRate", "LFO speed", 0.05f, 30.0f, 5.0f, "Hz"));
    lfoFollow = &add (Param::choice ("lfoFollow", "LFO follows tempo", { "Off", "1/1", "1/2", "1/4", "1/4 triplet", "1/8", "1/8 triplet", "1/16", "1/16 triplet" }, 0));
    lfoPitch = &add (Param::percent ("lfoPitch", "To pitch", 0.2f));
    lfoFilter = &add (Param::percent ("lfoFilter", "To filter", 0.0f));
    lfoVolume = &add (Param::percent ("lfoVolume", "To volume", 0.0f));
    modBase = &add (Param::percent ("modBase", "Without wheel", 0.0f));

    voiceMode = &add (Param::choice ("voices", "Voices", { "Chords", "One note", "Legato" }, 0));
    auto s = Param::logarithmic ("glide", "Glide", 2.0f, 2500.0f, 2.0f, "ms");
    s.toText = [f = s.toText] (float n) { return n <= 0.0f ? juce::String ("Off") : f (n); };
    glide = &add (std::move (s));
    touch = &add (Param::percent ("touch", "Touch", 0.3f));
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

std::vector<Page> SupersawModule::panel()
{
    Graph filter;
    filter.type = Graph::Type::curve;
    filter.curve = [this] (float x)
    {
        const auto hz = 20.0f * std::pow (900.0f, x);
        const std::complex<float> s (0.0f, hz / cutoff->natural());
        const auto k = 2.0f - 1.95f * resonance->get();
        const auto low = [&] (float kk) { return 1.0f / (s * s + kk * s + 1.0f); };
        std::complex<float> h;
        switch (filterType->choiceIndex())
        {
            case 0:  h = low (1.4f) * low (k); break;
            case 1:  h = low (k); break;
            case 2:  h = k * s * low (k); break;
            default: h = s * s * low (k); break;
        }
        return juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (std::abs (h), -60.0f) + 36.0f) / 60.0f);
    };
    filter.dragX = "cutoff";
    filter.dragY = "resonance";
    filter.watched = { "cutoff", "resonance", "filterType" };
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
    return {
        { "Sound", {
            { { "Saws", 1.5f, { { { "saws", "" }, { "sawWave", "" } }, { { "freeRun", "Free-running" } },
                                { { "detune", "Detune" }, { "mix", "Sides" }, { "width", "Width" }, { "lowCut", "Thin out" } } } },
              { "Oscillator 2", 1.0f, { { { "wave2", "" } }, { { "octave2", "" } }, { { "tune2", "Tune" }, { "level2", "Level" } } } },
              { "Sub and noise", 0.6f, { {}, {}, { { "sub", "Sub" }, { "noise", "Noise" } } } } },
            { { "Filter", 1.1f, { { { "filterType", "" } }, { { "cutoff", "Cutoff" }, { "resonance", "Resonance" }, { "envelope", "Envelope" }, { "track", "Key track" } } }, filter },
              { "Filter envelope", 1.0f, { knobs ("filter") }, envelopeGraph ("filter") },
              { "Loudness envelope", 1.0f, { knobs ("loud") }, envelopeGraph ("loud") } } } },
        { "Movement", {
            { { "LFO: the mod wheel brings it in, or it is always there", 1.0f,
                { { { "lfoShape", "" }, { "lfoFollow", "Tempo" } },
                  { { "lfoRate", "Speed" }, { "lfoPitch", "To pitch" }, { "lfoFilter", "To filter" }, { "lfoVolume", "To volume" }, { "modBase", "Without wheel" } } } } },
            { { "Voices", 1.0f, { { { "voices", "" } }, { { "glide", "Glide" }, { "touch", "Touch" }, { "volume", "Volume" } } } } } } }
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

static float square (float phase, float step)
{
    auto other = phase + 0.5f;
    if (other >= 1.0f) other -= 1.0f;
    return 0.8f * (saw (phase, step) - saw (other, step));
}

static float triangle (float phase)
{
    return 1.0f - 4.0f * std::abs (phase - 0.5f); // its corners are gentle enough
}

float SupersawModule::Contour::next (bool gate)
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

void SupersawModule::Svf::run (float x, float g, float k, float& low, float& band, float& high)
{
    high = (x - (k + g) * s1 - s2) / (1.0f + g * (g + k));
    band = g * high + s1;
    low = g * band + s2;
    s1 = g * high + band;
    s2 = g * band + low;
}

float SupersawModule::random()
{
    seed = seed * 1664525u + 1013904223u;
    return (float) (juce::int32) seed * 4.6566129e-10f;
}

//==============================================================================
void SupersawModule::prepareToPlay (double sr, int)
{
    rate = 2.0f * (float) sr;
    bend = wheel = 0.0f;
    pedal = false;
    fresh = true;
    mode = voiceMode->choiceIndex();
    for (auto& v : voices)
    {
        v = {};
        for (auto& p : v.phase) p = 0.5f + 0.5f * random(); // free-running from the start
        v.phase2 = 0.5f + 0.5f * random();
    }
    reset();
}

void SupersawModule::reset()
{
    numHeld = 0;
    for (auto& v : voices) rest (v);
    for (auto& h : history) h.fill (0.0f);
    dc.fill (0.0f);
    quiet = 1 << 20;
}

void SupersawModule::rest (Voice& v)
{
    v.gate = v.sounding = false;
    v.filterContour.level = v.loudContour.level = 0.0f;
    for (auto& side : v.filters) side = {};
    v.lowCut.fill (0.0f);
}

void SupersawModule::start (Voice& v, int key, int strength)
{
    v.key = key;
    v.goal = (float) key;
    v.velocity = (float) strength / 127.0f;
    if (! v.sounding)
    {
        v.note = glide->get() <= 0.0f ? v.goal : lastNote;
        v.struck = v.velocity;
        if (! freeRun->isOn()) // every note starts alike, for plucks with the same edge each time
        {
            for (size_t i = 0; i < v.phase.size(); ++i) v.phase[i] = std::fmod (0.37f * (float) i, 1.0f);
            v.phase2 = v.subPhase = 0.0f;
        }
    }
    v.filterContour.rising = v.loudContour.rising = true;
    v.gate = v.sounding = true;
    v.age = ++strikes;
}

void SupersawModule::playKey (int key, int strength)
{
    // The same key again, else a resting voice, else the one that was let go or struck first
    auto* best = &voices[0];
    const auto rank = [key] (const Voice& v) { return v.sounding && v.key == key ? 0 : ! v.sounding ? 1 : ! v.gate ? 2 : 3; };
    for (auto& v : voices)
        if (const auto a = rank (v), b = rank (*best); a < b || (a == b && v.age < best->age)) best = &v;
    start (*best, key, strength);
    lastNote = (float) key;
}

void SupersawModule::releaseUnheld()
{
    for (auto& v : voices)
        if (v.gate && std::none_of (held.begin(), held.begin() + numHeld, [&] (const Held& h) { return h.key == v.key; })) v.gate = false;
}

void SupersawModule::pickNote (bool pressed)
{
    auto& v = voices[0];
    if (numHeld == 0) { for (auto& x : voices) x.gate = false; return; }
    const auto& newest = held[(size_t) numHeld - 1];
    const auto changed = (float) newest.key != v.goal;
    if (pressed && (! v.gate || (mode == oneNote && changed))) start (v, newest.key, newest.velocity);
    v.key = newest.key;
    v.goal = (float) newest.key;
    lastNote = (float) newest.key;
}

void SupersawModule::handle (const juce::MidiMessage& m)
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
    else if (m.isAllNotesOff())        { numHeld = 0; releaseUnheld(); }
    else if (m.isAllSoundOff())        { pedal = false; reset(); }
}

void SupersawModule::updateContours()
{
    const auto set = [this] (Contour& c, Param* const* p)
    {
        const auto step = [this] (float ms) { return 1.0f - std::exp (-1.0f / (ms * 0.001f * rate)); };
        c.attack = step (p[0]->natural() / 1.466f); // it aims beyond the top, and gets there in the time shown
        c.decay = step (p[1]->natural() / 3.0f);
        c.sustain = p[2]->get();
        c.release = step (p[3]->natural() / 4.6f);
    };
    set (voices[0].filterContour, filterAdsr);
    set (voices[0].loudContour, loudAdsr);
    const auto copy = [] (Contour& to, const Contour& from) { to.attack = from.attack; to.decay = from.decay; to.sustain = from.sustain; to.release = from.release; };
    for (auto& v : voices) { copy (v.filterContour, voices[0].filterContour); copy (v.loudContour, voices[0].loudContour); }
}

double SupersawModule::lfoBeats() const
{
    static constexpr double beats[] { 0.0, 4.0, 2.0, 1.0, 2.0 / 3.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0 };
    return beats[juce::jlimit (0, 8, lfoFollow->choiceIndex())];
}

void SupersawModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const auto total = buffer.getNumSamples();
    float* out[] { buffer.getWritePointer (0), buffer.getWritePointer (1) };

    if (const auto m = voiceMode->choiceIndex(); m != mode)
    {
        mode = m;
        numHeld = 0;
        for (auto& v : voices) v.gate = false; // they fade as they would when let go
    }
    updateContours();

    enum { detuneAt, mixAt, widthAt, lowCutAt, level2At, subAt, noiseAt, cutoffAt, resonanceAt, envelopeAt, trackAt, pitchAt, filterAt, volumeAt, baseAt, tuneAt };
    const std::array<float, 16> set { detune->get(), mix->get(), width->get(), lowCut->get(), level2->get(), sub->get(), noise->get(),
                                      std::log2 (cutoff->natural()), resonance->get(), envelope->natural() / 100.0f, track->get(),
                                      lfoPitch->get() * lfoPitch->get() * 12.0f, lfoFilter->get() * 3.0f, lfoVolume->get(), modBase->get(), tune2->natural() };
    if (std::exchange (fresh, false)) now = set;

    // The stack, worked out once a block: the knobs move slowly enough
    static constexpr int counts[] { 3, 5, 7, 9 };
    const auto count = counts[juce::jlimit (0, 3, saws->choiceIndex())];
    std::array<float, mostSaws> ratios {}, lefts {}, rights {};
    {
        const auto* places = placesFor (count);
        const auto centre = 1.0f - 0.55f * now[mixAt], side = 0.15f + 0.85f * now[mixAt];
        const auto norm = 1.4f / std::sqrt (centre * centre + (float) (count - 1) * side * side);
        for (int i = 0; i < count; ++i)
        {
            ratios[(size_t) i] = std::exp2 (detuneOf (now[detuneAt], i, count) / 12.0f);
            const auto gain = (i == count / 2 ? centre : side) * norm;
            const auto angle = juce::MathConstants<float>::pi * 0.25f * (1.0f + now[widthAt] * places[i]);
            lefts[(size_t) i] = 1.41421356f * gain * std::cos (angle);
            rights[(size_t) i] = 1.41421356f * gain * std::sin (angle);
        }
    }
    const auto squares = sawWave->choiceIndex() == 1;
    const auto shape2 = wave2->choiceIndex(), filterKind = filterType->choiceIndex(), lfoKind = lfoShape->choiceIndex();
    const auto octaveShift = 12.0f * (float) (octave2->choiceIndex() - 2);

    const auto pi = juce::MathConstants<float>::pi;
    const auto knob = 1.0f - std::exp (-2.0f / (0.012f * rate));
    const auto slide = glide->get() <= 0.0f ? 1.0f : 1.0f - std::exp (-4.0f / (glide->natural() * 0.001f * 0.5f * rate));
    const auto touchNow = touch->get();
    const auto loud = 0.3f * juce::Decibels::decibelsToGain (volume->natural());
    const auto blockDc = 1.0f - std::exp (-2.0f * pi * 8.0f * 2.0f / rate);
    const auto lfoEase = 1.0f - std::exp (-1.0f / (0.0015f * 0.5f * rate)); // so that a gate opens without a click

    // Following the tempo, the LFO is pulled gently into place on the song's beat, as the tremolo is
    const auto sr = 0.5 * rate;
    const auto pulse = lfoBeats(), tempo = juce::jmax (1.0, clock.tempo.load (std::memory_order_relaxed));
    const auto beat = clock.beat.load (std::memory_order_relaxed);
    const auto lfoStep = pulse > 0.0 ? tempo / 60.0 / pulse / sr : (double) lfoRate->natural() / sr;
    const auto beatStep = tempo / 60.0 / sr;
    const auto locked = pulse > 0.0 && beat >= 0.0;

    auto event = midi.begin();
    for (int i = 0; i < total; ++i)
    {
        for (; event != midi.end() && (*event).samplePosition <= i; ++event) handle ((*event).getMessage());

        for (size_t k = 0; k < now.size(); ++k) now[k] += (set[k] - now[k]) * knob;

        const auto before = lfoTurn;
        lfoTurn += lfoStep;
        if (locked)
        {
            auto off = std::fmod ((beat + i * beatStep) / pulse, 1.0) - lfoTurn;
            off -= std::round (off);
            lfoTurn += off * 0.002;
        }
        lfoTurn -= std::floor (lfoTurn);
        if (lfoTurn < before - 0.5) lfoHeld = random(); // a new step for random, once a turn
        const auto t = (float) lfoTurn;
        const auto lfoRaw = lfoKind == 0 ? std::sin (2.0f * pi * t)
                          : lfoKind == 1 ? 1.0f - 4.0f * std::abs (t - 0.5f)
                          : lfoKind == 2 ? (t < 0.5f ? 1.0f : -1.0f)
                          : lfoKind == 3 ? 1.0f - 2.0f * t
                          : lfoHeld;
        lfoSmooth += (lfoRaw - lfoSmooth) * lfoEase;

        auto any = false;
        for (auto& v : voices)
        {
            if (v.sounding && ! v.gate && v.loudContour.level < 1.0e-5f) rest (v);
            any = any || v.sounding;
        }
        quiet = any ? 0 : quiet + 1;
        if (quiet > taps && std::abs (dc[0]) + std::abs (dc[1]) < 1.0e-6f)
        {
            dc.fill (0.0f);
            out[0][i] = out[1][i] = 0.0f;
            continue;
        }

        const auto amount = juce::jmin (1.0f, now[baseAt] + wheel);
        const auto moving = amount * lfoSmooth;
        const auto gate = 1.0f - amount * now[volumeAt] * (0.5f - 0.5f * lfoSmooth);
        const auto k = 2.0f - 1.95f * now[resonanceAt];

        float sums[2][2] {};
        for (auto& v : voices)
        {
            if (! v.sounding) continue;
            v.note += (v.goal - v.note) * slide;
            v.struck += (v.velocity - v.struck) * knob * 4.0f;
            const auto pitch = v.note + bend + moving * now[pitchAt];
            const auto hz = 440.0f * std::exp2 ((pitch - 69.0f) / 12.0f);
            const auto step = juce::jlimit (1.0e-7f, 0.25f, hz / rate);
            const auto step2 = juce::jlimit (1.0e-7f, 0.25f, step * std::exp2 ((octaveShift + now[tuneAt]) / 12.0f));
            const auto subStep = 0.5f * step;
            const auto cut = juce::jmin (0.5f, 2.0f * pi * hz * now[lowCutAt] / rate);

            const auto octave = now[cutoffAt] + v.filterContour.level * (1.0f - touchNow * 0.6f * (1.0f - v.struck)) * now[envelopeAt] * 7.0f
                              + now[trackAt] * (v.note + bend - 60.0f) / 12.0f + moving * now[filterAt];
            const auto g = std::tan (pi * juce::jlimit (15.0f, 0.22f * rate, std::exp2 (octave)) / rate);
            const auto strength = (1.0f - touchNow * (1.0f - v.struck)) * gate;

            for (int half = 0; half < 2; ++half)
            {
                float side[2] {};
                for (int s = 0; s < count; ++s)
                {
                    auto& p = v.phase[(size_t) s];
                    const auto st = juce::jmin (0.25f, step * ratios[(size_t) s]);
                    p += st;
                    if (p >= 1.0f) p -= 1.0f;
                    const auto x = squares ? square (p, st) : saw (p, st);
                    side[0] += x * lefts[(size_t) s];
                    side[1] += x * rights[(size_t) s];
                }
                v.phase2 += step2;
                if (v.phase2 >= 1.0f) v.phase2 -= 1.0f;
                v.subPhase += subStep;
                if (v.subPhase >= 1.0f) v.subPhase -= 1.0f;
                const auto two = shape2 == 0 ? saw (v.phase2, step2) : shape2 == 1 ? square (v.phase2, step2)
                               : shape2 == 2 ? triangle (v.phase2) : std::sin (2.0f * pi * v.phase2);
                const auto middle = two * now[level2At] + std::sin (2.0f * pi * v.subPhase) * now[subAt] + random() * now[noiseAt] * 0.6f;

                v.filterContour.next (v.gate);
                const auto level = v.loudContour.next (v.gate) * strength;
                for (size_t ch = 0; ch < 2; ++ch)
                {
                    auto x = 0.5f * (side[ch] + middle);
                    v.lowCut[ch] += (x - v.lowCut[ch]) * cut; // the stack thins out below its note, as on the classic
                    x -= v.lowCut[ch] * juce::jmin (1.0f, now[lowCutAt] * 4.0f);
                    float lo, band, hi;
                    if (filterKind == 0)
                    {
                        v.filters[ch][0].run (x, g, 1.4f, lo, band, hi);
                        v.filters[ch][1].run (lo, g, k, lo, band, hi);
                        x = lo;
                    }
                    else
                    {
                        v.filters[ch][0].run (x, g, k, lo, band, hi);
                        x = filterKind == 1 ? lo : filterKind == 2 ? band * k : hi;
                    }
                    sums[ch][half] += std::tanh (x) * level; // loud resonance stays in bounds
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
const std::vector<SupersawSound>& supersawSounds()
{
    enum { three, five, seven, nine };
    enum { chordsMode, oneNoteMode, legatoMode };
    enum { steep, gentle, bandPass, highPass };
    enum { smooth, tri, sq, ramp, rnd };
    enum { off, whole, half, quarter, quarterT, eighth, eighthT, sixteenth, sixteenthT };
    static const std::vector<SupersawSound> sounds {
        // Leads
        { "Anthem Lead", "Supersaw leads", { { "detune", 0.55f }, { "mix", 0.7f }, { "cutoff", 7000 }, { "voices", legatoMode }, { "glide", 40 }, { "loudRelease", 350 },
            { "lfoPitch", 0.18f } } },
        { "Laser Lead", "Supersaw leads", { { "detune", 0.4f }, { "mix", 0.55f }, { "level2", 0.5f }, { "octave2", 3 }, { "cutoff", 2500 }, { "resonance", 0.35f }, { "envelope", 45 },
            { "filterDecay", 400 }, { "filterSustain", 0.4f }, { "voices", oneNoteMode }, { "glide", 25 } } },
        { "Hoover", "Supersaw leads", { { "detune", 0.85f }, { "mix", 0.8f }, { "sawWave", 1 }, { "level2", 0.6f }, { "octave2", 1 }, { "sub", 0.4f }, { "cutoff", 4000 },
            { "voices", legatoMode }, { "glide", 180 }, { "lfoPitch", 0.3f }, { "lfoRate", 6 }, { "volume", -2 } } },
        { "Soft Saw Lead", "Supersaw leads", { { "saws", five }, { "detune", 0.3f }, { "mix", 0.45f }, { "cutoff", 2200 }, { "resonance", 0.15f }, { "envelope", 20 }, { "loudAttack", 20 },
            { "voices", legatoMode }, { "glide", 70 }, { "lfoPitch", 0.2f } } },
        { "Euphoria", "Supersaw leads", { { "saws", nine }, { "detune", 0.62f }, { "mix", 0.8f }, { "width", 1 }, { "level2", 0.35f }, { "octave2", 3 }, { "cutoff", 9000 },
            { "loudRelease", 500 } } },

        // Pads
        { "Trance Pad", "Supersaw pads", { { "detune", 0.5f }, { "mix", 0.75f }, { "cutoff", 2800 }, { "envelope", 25 }, { "filterAttack", 900 }, { "filterDecay", 3000 },
            { "filterSustain", 0.6f }, { "loudAttack", 350 }, { "loudRelease", 1500 }, { "volume", -1 } } },
        { "Shimmer Pad", "Supersaw pads", { { "saws", nine }, { "detune", 0.35f }, { "mix", 0.85f }, { "width", 1 }, { "cutoff", 6000 }, { "resonance", 0.2f }, { "loudAttack", 600 },
            { "loudRelease", 2500 }, { "lfoFilter", 0.15f }, { "lfoRate", 0.3f }, { "lfoPitch", 0 }, { "modBase", 1 }, { "volume", -2 } } },
        { "Dark Strings", "Supersaw pads", { { "detune", 0.3f }, { "mix", 0.6f }, { "cutoff", 900 }, { "resonance", 0.1f }, { "envelope", 20 }, { "filterAttack", 400 }, { "loudAttack", 250 },
            { "loudRelease", 900 }, { "touch", 0.4f }, { "volume", 1 } } },
        { "Breathing Pad", "Supersaw pads", { { "detune", 0.45f }, { "mix", 0.7f }, { "noise", 0.15f }, { "cutoff", 1200 }, { "resonance", 0.25f }, { "loudAttack", 800 },
            { "loudRelease", 2000 }, { "lfoShape", tri }, { "lfoFollow", whole }, { "lfoFilter", 0.35f }, { "lfoPitch", 0 }, { "modBase", 1 } } },
        { "Wide Choir Saws", "Supersaw pads", { { "saws", nine }, { "detune", 0.25f }, { "mix", 0.9f }, { "level2", 0.4f }, { "wave2", 2 }, { "octave2", 2 }, { "filterType", gentle },
            { "cutoff", 1800 }, { "loudAttack", 500 }, { "loudRelease", 1800 } } },

        // Stabs and chords
        { "Rave Stab", "Supersaw stabs", { { "detune", 0.6f }, { "mix", 0.75f }, { "cutoff", 1500 }, { "resonance", 0.3f }, { "envelope", 55 }, { "filterDecay", 220 },
            { "filterSustain", 0 }, { "loudDecay", 700 }, { "loudSustain", 0.1f }, { "loudRelease", 300 }, { "freeRun", 0 }, { "volume", 4 } } },
        { "House Chords", "Supersaw stabs", { { "saws", five }, { "detune", 0.35f }, { "mix", 0.55f }, { "cutoff", 900 }, { "resonance", 0.2f }, { "envelope", 45 }, { "filterDecay", 300 },
            { "filterSustain", 0.1f }, { "loudDecay", 700 }, { "loudSustain", 0.35f }, { "loudRelease", 250 }, { "touch", 0.5f }, { "volume", 4 } } },
        { "Big Room Chord", "Supersaw stabs", { { "saws", nine }, { "detune", 0.55f }, { "mix", 0.8f }, { "width", 1 }, { "sub", 0.3f }, { "cutoff", 5000 }, { "loudRelease", 400 } } },
        { "Trance Gate", "Supersaw stabs", { { "detune", 0.5f }, { "mix", 0.75f }, { "cutoff", 4500 }, { "loudRelease", 300 }, { "lfoShape", sq }, { "lfoFollow", sixteenth },
            { "lfoVolume", 1 }, { "lfoPitch", 0 }, { "modBase", 1 } } },
        { "Eighth Gate Pad", "Supersaw stabs", { { "detune", 0.45f }, { "mix", 0.7f }, { "cutoff", 2400 }, { "loudAttack", 80 }, { "loudRelease", 800 }, { "lfoShape", ramp },
            { "lfoFollow", eighth }, { "lfoVolume", 0.85f }, { "lfoFilter", 0.25f }, { "lfoPitch", 0 }, { "modBase", 1 } } },
        { "Filter Sweep Gate", "Supersaw stabs", { { "detune", 0.5f }, { "mix", 0.7f }, { "cutoff", 700 }, { "resonance", 0.45f }, { "lfoShape", tri }, { "lfoFollow", sixteenthT },
            { "lfoFilter", 0.6f }, { "lfoPitch", 0 }, { "modBase", 1 }, { "volume", 2 } } },

        // Plucks
        { "Saw Pluck", "Supersaw plucks", { { "detune", 0.4f }, { "mix", 0.65f }, { "cutoff", 400 }, { "resonance", 0.25f }, { "envelope", 70 }, { "filterDecay", 260 },
            { "filterSustain", 0 }, { "loudDecay", 1200 }, { "loudSustain", 0 }, { "loudRelease", 700 }, { "freeRun", 0 }, { "touch", 0.5f }, { "volume", 7 } } },
        { "Bright Arp Pluck", "Supersaw plucks", { { "saws", five }, { "detune", 0.3f }, { "mix", 0.5f }, { "cutoff", 900 }, { "resonance", 0.35f }, { "envelope", 60 },
            { "filterDecay", 160 }, { "filterSustain", 0 }, { "loudDecay", 800 }, { "loudSustain", 0 }, { "loudRelease", 500 }, { "freeRun", 0 }, { "volume", 6 } } },
        { "Glass Pluck", "Supersaw plucks", { { "sawWave", 1 }, { "detune", 0.25f }, { "mix", 0.6f }, { "level2", 0.4f }, { "wave2", 3 }, { "octave2", 4 }, { "cutoff", 1500 },
            { "envelope", 50 }, { "filterDecay", 400 }, { "filterSustain", 0.05f }, { "loudDecay", 1200 }, { "loudSustain", 0 }, { "loudRelease", 900 }, { "volume", 3 } } },

        // Basses
        { "Saw Bass", "Supersaw basses", { { "saws", three }, { "detune", 0.25f }, { "mix", 0.4f }, { "width", 0.3f }, { "lowCut", 0 }, { "sub", 0.6f }, { "cutoff", 600 },
            { "resonance", 0.2f }, { "envelope", 40 }, { "filterDecay", 300 }, { "filterSustain", 0.2f }, { "voices", oneNoteMode }, { "loudRelease", 80 }, { "volume", 1 } } },
        { "Reese", "Supersaw basses", { { "saws", three }, { "detune", 0.42f }, { "mix", 0.9f }, { "width", 0.4f }, { "lowCut", 0 }, { "sub", 0.5f }, { "filterType", gentle },
            { "cutoff", 700 }, { "voices", legatoMode }, { "glide", 30 }, { "loudRelease", 100 } } },
        { "Offbeat Bass", "Supersaw basses", { { "saws", five }, { "detune", 0.3f }, { "mix", 0.5f }, { "lowCut", 0 }, { "sub", 0.45f }, { "cutoff", 500 }, { "resonance", 0.3f },
            { "envelope", 50 }, { "filterDecay", 160 }, { "filterSustain", 0.1f }, { "loudDecay", 400 }, { "loudSustain", 0.45f }, { "loudRelease", 90 }, { "voices", oneNoteMode },
            { "freeRun", 0 }, { "volume", 5 } } },

        // More of each
        { "Sunrise Lead", "Supersaw leads", { { "saws", nine }, { "detune", 0.5f }, { "mix", 0.75f }, { "width", 0.9f }, { "level2", 0.3f }, { "wave2", 1 }, { "octave2", 1 }, { "cutoff", 5500 }, { "resonance", 0.12f }, { "envelope", 15 }, { "filterDecay", 800 },
            { "voices", legatoMode }, { "glide", 55 }, { "loudRelease", 450 }, { "lfoPitch", 0.15f } } },
        { "Square Stack Lead", "Supersaw leads", { { "sawWave", 1 }, { "saws", five }, { "detune", 0.35f }, { "mix", 0.5f }, { "cutoff", 3800 }, { "resonance", 0.15f }, { "voices", legatoMode }, { "glide", 45 }, { "lfoPitch", 0.2f }, { "volume", -1 } } },
        { "Fifth Anthem", "Supersaw leads", { { "detune", 0.5f }, { "mix", 0.7f }, { "level2", 0.45f }, { "octave2", 2 }, { "tune2", 7 }, { "cutoff", 6500 }, { "loudRelease", 350 }, { "voices", oneNoteMode }, { "glide", 20 } } },
        { "Razor Lead", "Supersaw leads", { { "saws", three }, { "detune", 0.7f }, { "mix", 0.85f }, { "filterType", highPass }, { "cutoff", 350 }, { "resonance", 0.35f }, { "level2", 0.4f }, { "octave2", 2 }, { "voices", legatoMode }, { "glide", 60 }, { "volume", -1 } } },

        { "Evening Pad", "Supersaw pads", { { "saws", seven }, { "detune", 0.38f }, { "mix", 0.7f }, { "cutoff", 1500 }, { "resonance", 0.1f }, { "envelope", 18 }, { "filterAttack", 1800 }, { "filterDecay", 4000 }, { "filterSustain", 0.4f }, { "sub", 0.2f },
            { "loudAttack", 600 }, { "loudRelease", 2200 } } },
        { "Airy Pad", "Supersaw pads", { { "saws", nine }, { "detune", 0.45f }, { "mix", 0.8f }, { "width", 1 }, { "noise", 0.08f }, { "filterType", highPass }, { "cutoff", 500 }, { "resonance", 0.1f }, { "loudAttack", 700 }, { "loudRelease", 2500 }, { "touch", 0.2f }, { "volume", 1 } } },
        { "Square Choir Pad", "Supersaw pads", { { "sawWave", 1 }, { "detune", 0.3f }, { "mix", 0.75f }, { "cutoff", 1600 }, { "resonance", 0.2f }, { "level2", 0.3f }, { "wave2", 3 }, { "octave2", 3 }, { "loudAttack", 450 }, { "loudRelease", 1600 }, { "lfoPitch", 0.1f },
            { "modBase", 0.4f } } },

        { "Offbeat Stab", "Supersaw stabs", { { "detune", 0.45f }, { "mix", 0.65f }, { "cutoff", 1100 }, { "resonance", 0.2f }, { "envelope", 50 }, { "filterDecay", 150 }, { "filterSustain", 0.05f }, { "loudDecay", 350 }, { "loudSustain", 0.05f }, { "loudRelease", 180 }, { "freeRun", 0 },
            { "touch", 0.4f }, { "volume", 9 } } },
        { "Band Pass Stab", "Supersaw stabs", { { "detune", 0.55f }, { "mix", 0.7f }, { "filterType", bandPass }, { "cutoff", 1200 }, { "resonance", 0.3f }, { "envelope", 35 }, { "filterDecay", 260 }, { "filterSustain", 0.1f }, { "loudDecay", 600 }, { "loudSustain", 0.2f },
            { "loudRelease", 260 }, { "volume", 10 } } },
        { "Quarter Pump", "Supersaw stabs", { { "saws", nine }, { "detune", 0.5f }, { "mix", 0.75f }, { "cutoff", 4000 }, { "loudRelease", 700 }, { "lfoShape", ramp }, { "lfoFollow", quarter }, { "lfoVolume", 0.8f }, { "lfoPitch", 0 }, { "modBase", 1 } } },

        { "Soft Pluck", "Supersaw plucks", { { "saws", five }, { "detune", 0.3f }, { "mix", 0.5f }, { "cutoff", 350 }, { "resonance", 0.1f }, { "envelope", 55 }, { "filterDecay", 450 }, { "filterSustain", 0 }, { "loudDecay", 1600 }, { "loudSustain", 0 }, { "loudRelease", 900 },
            { "touch", 0.5f }, { "volume", 6 } } },
        { "Progressive Pluck", "Supersaw plucks", { { "saws", nine }, { "detune", 0.55f }, { "mix", 0.75f }, { "width", 1 }, { "cutoff", 300 }, { "resonance", 0.3f }, { "envelope", 75 }, { "filterDecay", 350 }, { "filterSustain", 0.05f }, { "loudDecay", 900 }, { "loudSustain", 0.1f },
            { "loudRelease", 600 }, { "freeRun", 0 }, { "volume", 4 } } },

        { "Wide Sub Bass", "Supersaw basses", { { "saws", five }, { "detune", 0.2f }, { "mix", 0.5f }, { "width", 0.5f }, { "lowCut", 0.2f }, { "sub", 0.8f }, { "cutoff", 420 }, { "resonance", 0.1f }, { "envelope", 20 }, { "filterDecay", 400 }, { "filterSustain", 0.3f },
            { "voices", oneNoteMode }, { "loudRelease", 100 }, { "volume", 2 } } },
        { "Snarling Bass", "Supersaw basses", { { "sawWave", 1 }, { "saws", three }, { "detune", 0.5f }, { "mix", 0.8f }, { "width", 0.4f }, { "lowCut", 0 }, { "sub", 0.4f }, { "cutoff", 900 }, { "resonance", 0.4f }, { "envelope", 30 }, { "filterDecay", 250 }, { "filterSustain", 0.35f },
            { "voices", legatoMode }, { "glide", 50 }, { "loudRelease", 90 } } },
        { "Rolling Bass", "Supersaw basses", { { "saws", three }, { "detune", 0.15f }, { "mix", 0.35f }, { "width", 0.2f }, { "lowCut", 0 }, { "sub", 0.5f }, { "cutoff", 260 }, { "resonance", 0.35f }, { "envelope", 45 }, { "filterDecay", 120 }, { "filterSustain", 0.1f }, { "loudDecay", 300 },
            { "loudSustain", 0.4f }, { "loudRelease", 60 }, { "voices", oneNoteMode }, { "freeRun", 0 }, { "volume", 6 } } },

        { "Main Stage", "Supersaw leads", { { "saws", nine }, { "detune", 0.48f }, { "mix", 0.75f }, { "width", 1 }, { "sub", 0.25f }, { "cutoff", 12000 },
            { "noise", 0.05f }, { "loudRelease", 420 }, { "lfoPitch", 0.12f } } },
        { "Pitch Diver", "Supersaw leads", { { "detune", 0.45f }, { "mix", 0.65f }, { "voices", legatoMode }, { "glide", 260 }, { "cutoff", 5000 }, { "resonance", 0.2f },
            { "lfoPitch", 0.25f }, { "lfoRate", 5.5f } } },
        { "Minor Third Stack", "Supersaw leads", { { "detune", 0.4f }, { "mix", 0.6f }, { "wave2", 0 }, { "octave2", 2 }, { "tune2", 3 }, { "level2", 0.5f },
            { "cutoff", 6000 }, { "voices", oneNoteMode }, { "glide", 20 } } },
        { "Buzz Cut", "Supersaw leads", { { "saws", three }, { "sawWave", 1 }, { "detune", 0.7f }, { "mix", 0.9f }, { "lowCut", 0.7f }, { "cutoff", 7000 },
            { "resonance", 0.35f }, { "voices", oneNoteMode }, { "glide", 15 } } },
        { "Solo Star", "Supersaw leads", { { "saws", three }, { "detune", 0.2f }, { "mix", 0.3f }, { "level2", 0.4f }, { "wave2", 1 }, { "octave2", 1 },
            { "cutoff", 3000 }, { "resonance", 0.25f }, { "envelope", 25 }, { "filterDecay", 900 }, { "voices", legatoMode }, { "glide", 90 }, { "lfoPitch", 0.3f } } },
        { "Whistle Over Saws", "Supersaw leads", { { "detune", 0.5f }, { "mix", 0.6f }, { "level2", 0.7f }, { "wave2", 3 }, { "octave2", 4 }, { "cutoff", 6500 },
            { "loudAttack", 8 }, { "voices", legatoMode }, { "glide", 55 } } },
        { "Hard Edge", "Supersaw leads", { { "saws", seven }, { "detune", 0.95f }, { "mix", 0.9f }, { "lowCut", 0.6f }, { "filterType", steep }, { "cutoff", 5000 },
            { "resonance", 0.45f }, { "envelope", 30 }, { "filterDecay", 180 }, { "filterSustain", 0.6f }, { "voices", oneNoteMode } } },
        { "Slow Riser Lead", "Supersaw leads", { { "detune", 0.5f }, { "mix", 0.7f }, { "cutoff", 700 }, { "resonance", 0.3f }, { "envelope", 70 },
            { "filterAttack", 4000 }, { "filterDecay", 4000 }, { "filterSustain", 0.8f }, { "voices", legatoMode }, { "glide", 40 } } },
        { "Vibrato Anthem", "Supersaw leads", { { "detune", 0.35f }, { "mix", 0.6f }, { "lfoPitch", 0.35f }, { "modBase", 0.4f }, { "lfoRate", 5.8f }, { "cutoff", 8000 },
            { "loudAttack", 12 }, { "loudRelease", 260 } } },
        { "Tinny Radio Lead", "Supersaw leads", { { "filterType", bandPass }, { "cutoff", 1800 }, { "resonance", 0.2f }, { "detune", 0.5f }, { "mix", 0.7f },
            { "track", 0.7f }, { "voices", oneNoteMode }, { "glide", 25 } } },
        { "Octave Laser", "Supersaw leads", { { "saws", five }, { "detune", 0.55f }, { "level2", 0.8f }, { "octave2", 4 }, { "wave2", 0 }, { "cutoff", 3500 },
            { "envelope", 60 }, { "filterDecay", 150 }, { "filterSustain", 0.25f }, { "resonance", 0.3f }, { "voices", oneNoteMode } } },

        { "Morning Mist", "Supersaw pads", { { "saws", nine }, { "detune", 0.3f }, { "mix", 0.8f }, { "width", 1 }, { "noise", 0.2f }, { "filterType", gentle },
            { "cutoff", 1500 }, { "loudAttack", 1200 }, { "loudRelease", 3500 }, { "envelope", 20 }, { "filterAttack", 2500 }, { "filterDecay", 6000 } } },
        { "Cinema Floor", "Supersaw pads", { { "octave2", 0 }, { "wave2", 3 }, { "level2", 0.7f }, { "sub", 0.4f }, { "detune", 0.35f }, { "mix", 0.6f },
            { "cutoff", 600 }, { "envelope", 30 }, { "filterAttack", 3000 }, { "filterDecay", 8000 }, { "loudAttack", 900 }, { "loudRelease", 3000 } } },
        { "Highpass Heaven", "Supersaw pads", { { "filterType", highPass }, { "cutoff", 1200 }, { "resonance", 0.15f }, { "track", 0.8f }, { "saws", nine },
            { "detune", 0.45f }, { "mix", 0.9f }, { "width", 1 }, { "loudAttack", 700 }, { "loudRelease", 2800 } } },
        { "Orchestra Of Saws", "Supersaw pads", { { "saws", nine }, { "detune", 0.42f }, { "mix", 0.7f }, { "cutoff", 3200 }, { "loudAttack", 180 },
            { "loudRelease", 700 }, { "touch", 0.5f }, { "lfoPitch", 0.12f }, { "modBase", 0.3f }, { "lfoRate", 5.2f } } },
        { "Slow Swirl", "Supersaw pads", { { "detune", 0.4f }, { "mix", 0.8f }, { "filterType", bandPass }, { "cutoff", 1300 }, { "resonance", 0.35f },
            { "lfoShape", smooth }, { "lfoRate", 0.12f }, { "lfoFilter", 0.5f }, { "lfoPitch", 0 }, { "modBase", 1 }, { "loudAttack", 800 }, { "loudRelease", 2200 } } },
        { "Fifth Dimension", "Supersaw pads", { { "octave2", 2 }, { "wave2", 0 }, { "tune2", 7 }, { "level2", 0.5f }, { "detune", 0.35f }, { "mix", 0.7f },
            { "cutoff", 2000 }, { "loudAttack", 450 }, { "loudRelease", 1700 } } },
        { "Heavy Curtain", "Supersaw pads", { { "sub", 0.5f }, { "detune", 0.28f }, { "mix", 0.65f }, { "lowCut", 0 }, { "cutoff", 450 }, { "resonance", 0.05f },
            { "loudAttack", 600 }, { "loudRelease", 1500 }, { "track", 0.3f } } },
        { "Square Horizon", "Supersaw pads", { { "sawWave", 1 }, { "saws", nine }, { "detune", 0.22f }, { "mix", 0.85f }, { "cutoff", 1100 }, { "resonance", 0.2f },
            { "envelope", 25 }, { "filterAttack", 1800 }, { "filterDecay", 4000 }, { "loudAttack", 700 }, { "loudRelease", 2400 } } },
        { "Trembling Air", "Supersaw pads", { { "detune", 0.4f }, { "mix", 0.75f }, { "lfoVolume", 0.5f }, { "lfoPitch", 0 }, { "lfoRate", 6 }, { "modBase", 1 },
            { "cutoff", 3500 }, { "loudAttack", 400 }, { "loudRelease", 1200 } } },
        { "Night Flight", "Supersaw pads", { { "saws", five }, { "detune", 0.5f }, { "mix", 0.6f }, { "wave2", 2 }, { "octave2", 1 }, { "level2", 0.6f },
            { "cutoff", 1000 }, { "resonance", 0.3f }, { "lfoShape", rnd }, { "lfoFollow", quarter }, { "lfoFilter", 0.25f }, { "lfoPitch", 0 }, { "modBase", 1 },
            { "loudAttack", 300 }, { "loudRelease", 1400 } } },
        { "Endless Reverse", "Supersaw pads", { { "detune", 0.45f }, { "mix", 0.8f }, { "loudAttack", 2500 }, { "loudRelease", 120 }, { "cutoff", 900 },
            { "envelope", 60 }, { "filterAttack", 2500 }, { "filterRelease", 100 } } },

        { "Festival Chord", "Supersaw stabs", { { "saws", nine }, { "detune", 0.55f }, { "mix", 0.8f }, { "width", 1 }, { "sub", 0.3f }, { "cutoff", 9000 },
            { "loudDecay", 500 }, { "loudSustain", 0.35f }, { "loudRelease", 220 }, { "freeRun", 0 } } },
        { "Short And Sour", "Supersaw stabs", { { "detune", 0.75f }, { "mix", 0.8f }, { "cutoff", 2500 }, { "resonance", 0.5f }, { "envelope", 45 }, { "filterDecay", 90 },
            { "filterSustain", 0 }, { "loudDecay", 160 }, { "loudSustain", 0 }, { "loudRelease", 90 }, { "freeRun", 0 } } },
        { "Garage Organ Stab", "Supersaw stabs", { { "sawWave", 1 }, { "saws", three }, { "detune", 0.12f }, { "mix", 0.3f }, { "level2", 0.6f }, { "wave2", 3 },
            { "octave2", 2 }, { "cutoff", 2600 }, { "loudDecay", 220 }, { "loudSustain", 0.2f }, { "loudRelease", 80 } } },
        { "Minor Stab", "Supersaw stabs", { { "octave2", 2 }, { "tune2", 3 }, { "level2", 0.6f }, { "detune", 0.4f }, { "mix", 0.6f }, { "cutoff", 1800 },
            { "envelope", 45 }, { "filterDecay", 260 }, { "filterSustain", 0.05f }, { "loudDecay", 420 }, { "loudSustain", 0 }, { "loudRelease", 260 } } },
        { "Sidechain Swell", "Supersaw stabs", { { "lfoShape", ramp }, { "lfoFollow", quarter }, { "lfoVolume", 0.85f }, { "lfoPitch", 0 }, { "modBase", 1 },
            { "saws", nine }, { "detune", 0.5f }, { "mix", 0.8f }, { "cutoff", 6500 }, { "loudAttack", 30 }, { "loudRelease", 500 } } },
        { "Triplet Gate", "Supersaw stabs", { { "lfoShape", sq }, { "lfoFollow", eighthT }, { "lfoVolume", 0.95f }, { "lfoPitch", 0 }, { "modBase", 1 },
            { "detune", 0.5f }, { "mix", 0.7f }, { "cutoff", 4500 }, { "resonance", 0.2f }, { "loudRelease", 350 } } },
        { "Sixteenth Chop", "Supersaw stabs", { { "lfoShape", sq }, { "lfoFollow", sixteenth }, { "lfoVolume", 1 }, { "lfoPitch", 0 }, { "modBase", 1 }, { "saws", five },
            { "detune", 0.6f }, { "mix", 0.75f }, { "filterType", highPass }, { "cutoff", 500 }, { "loudRelease", 250 } } },
        { "Quiver Stab", "Supersaw stabs", { { "lfoShape", tri }, { "lfoRate", 12 }, { "lfoFilter", 0.4f }, { "lfoPitch", 0 }, { "modBase", 1 }, { "detune", 0.5f },
            { "mix", 0.7f }, { "cutoff", 1600 }, { "envelope", 30 }, { "filterDecay", 400 }, { "loudDecay", 700 }, { "loudSustain", 0.1f }, { "loudRelease", 300 } } },
        { "Door Slam Chord", "Supersaw stabs", { { "noise", 0.5f }, { "sub", 0.5f }, { "detune", 0.6f }, { "mix", 0.8f }, { "cutoff", 700 }, { "envelope", 75 },
            { "filterDecay", 120 }, { "filterSustain", 0.1f }, { "loudDecay", 350 }, { "loudSustain", 0.1f }, { "loudRelease", 200 }, { "freeRun", 0 } } },
        { "Bright Brass Stab", "Supersaw stabs", { { "detune", 0.3f }, { "mix", 0.55f }, { "cutoff", 900 }, { "envelope", 60 }, { "filterAttack", 25 },
            { "filterDecay", 350 }, { "filterSustain", 0.4f }, { "loudAttack", 8 }, { "loudDecay", 600 }, { "loudSustain", 0.7f }, { "loudRelease", 150 }, { "touch", 0.5f } } },
        { "Ramp Filter Chop", "Supersaw stabs", { { "lfoShape", ramp }, { "lfoFollow", eighth }, { "lfoFilter", 0.7f }, { "lfoPitch", 0 }, { "modBase", 1 },
            { "detune", 0.5f }, { "mix", 0.75f }, { "cutoff", 1200 }, { "resonance", 0.4f }, { "loudRelease", 300 } } },

        { "Tropical Pluck", "Supersaw plucks", { { "saws", five }, { "detune", 0.35f }, { "mix", 0.6f }, { "level2", 0.5f }, { "wave2", 3 }, { "octave2", 2 },
            { "cutoff", 1500 }, { "envelope", 45 }, { "filterDecay", 140 }, { "filterSustain", 0 }, { "loudDecay", 380 }, { "loudSustain", 0 }, { "loudRelease", 320 },
            { "freeRun", 0 } } },
        { "Fifths Pluck", "Supersaw plucks", { { "octave2", 3 }, { "tune2", -5 }, { "level2", 0.4f }, { "detune", 0.4f }, { "mix", 0.6f }, { "cutoff", 1700 },
            { "envelope", 50 }, { "filterDecay", 200 }, { "filterSustain", 0 }, { "loudDecay", 600 }, { "loudSustain", 0 }, { "loudRelease", 500 } } },
        { "Square Marimba", "Supersaw plucks", { { "sawWave", 1 }, { "saws", three }, { "detune", 0.15f }, { "mix", 0.4f }, { "cutoff", 900 }, { "envelope", 55 },
            { "filterDecay", 70 }, { "filterSustain", 0 }, { "loudDecay", 350 }, { "loudSustain", 0 }, { "loudRelease", 280 }, { "track", 0.8f } } },
        { "Resonant Drip", "Supersaw plucks", { { "saws", three }, { "detune", 0.3f }, { "cutoff", 700 }, { "resonance", 0.75f }, { "envelope", 65 },
            { "filterDecay", 110 }, { "filterSustain", 0 }, { "loudDecay", 450 }, { "loudSustain", 0 }, { "loudRelease", 400 } } },
        { "Long Memory", "Supersaw plucks", { { "saws", seven }, { "detune", 0.4f }, { "mix", 0.7f }, { "cutoff", 2500 }, { "envelope", 35 }, { "filterDecay", 900 },
            { "filterSustain", 0 }, { "loudDecay", 2500 }, { "loudSustain", 0 }, { "loudRelease", 2200 }, { "width", 1 } } },
        { "Noise Kissed Pluck", "Supersaw plucks", { { "noise", 0.35f }, { "detune", 0.45f }, { "mix", 0.7f }, { "cutoff", 2000 }, { "envelope", 50 },
            { "filterDecay", 80 }, { "filterSustain", 0.15f }, { "loudDecay", 500 }, { "loudSustain", 0.05f }, { "loudRelease", 250 } } },
        { "Highpass Pick", "Supersaw plucks", { { "filterType", highPass }, { "cutoff", 900 }, { "resonance", 0.4f }, { "envelope", -35 }, { "filterDecay", 200 },
            { "filterSustain", 0 }, { "detune", 0.4f }, { "mix", 0.6f }, { "loudDecay", 420 }, { "loudSustain", 0 }, { "loudRelease", 260 } } },
        { "Harp Of Lasers", "Supersaw plucks", { { "saws", nine }, { "detune", 0.3f }, { "mix", 0.8f }, { "level2", 0.4f }, { "octave2", 4 }, { "wave2", 2 },
            { "cutoff", 3000 }, { "envelope", 40 }, { "filterDecay", 300 }, { "filterSustain", 0 }, { "loudDecay", 1200 }, { "loudSustain", 0 }, { "loudRelease", 1300 },
            { "width", 1 } } },
        { "Dark Arp", "Supersaw plucks", { { "saws", five }, { "detune", 0.35f }, { "mix", 0.5f }, { "sub", 0.3f }, { "cutoff", 400 }, { "resonance", 0.35f },
            { "envelope", 45 }, { "filterDecay", 180 }, { "filterSustain", 0.05f }, { "loudDecay", 400 }, { "loudSustain", 0.1f }, { "loudRelease", 200 } } },

        { "Festival Low End", "Supersaw basses", { { "saws", three }, { "detune", 0.2f }, { "mix", 0.35f }, { "sub", 0.8f }, { "lowCut", 0 }, { "cutoff", 1800 },
            { "envelope", 30 }, { "filterDecay", 200 }, { "filterSustain", 0.4f }, { "voices", oneNoteMode }, { "loudRelease", 90 }, { "width", 0.4f } } },
        { "Neuro Reese", "Supersaw basses", { { "saws", five }, { "detune", 0.65f }, { "mix", 0.8f }, { "lowCut", 0 }, { "filterType", bandPass }, { "cutoff", 450 },
            { "resonance", 0.35f }, { "lfoRate", 0.3f }, { "lfoFilter", 0.35f }, { "lfoPitch", 0 }, { "modBase", 1 }, { "sub", 0.6f }, { "voices", oneNoteMode },
            { "loudRelease", 140 } } },
        { "Hollow Square Bass", "Supersaw basses", { { "sawWave", 1 }, { "saws", three }, { "detune", 0.1f }, { "mix", 0.25f }, { "lowCut", 0 }, { "cutoff", 600 },
            { "resonance", 0.15f }, { "sub", 0.3f }, { "voices", oneNoteMode }, { "loudRelease", 80 }, { "width", 0.2f } } },
        { "Hardstyle Kick Tail", "Supersaw basses", { { "saws", three }, { "detune", 0.15f }, { "lowCut", 0 }, { "wave2", 3 }, { "octave2", 0 }, { "level2", 0.9f },
            { "cutoff", 1200 }, { "resonance", 0.3f }, { "envelope", 50 }, { "filterDecay", 120 }, { "filterSustain", 0.2f }, { "voices", oneNoteMode },
            { "loudDecay", 500 }, { "loudSustain", 0.4f }, { "loudRelease", 90 } } },
        { "Pluck And Sub", "Supersaw basses", { { "sub", 0.9f }, { "lowCut", 0 }, { "detune", 0.4f }, { "mix", 0.6f }, { "cutoff", 250 }, { "envelope", 65 },
            { "filterDecay", 130 }, { "filterSustain", 0 }, { "loudDecay", 700 }, { "loudSustain", 0.5f }, { "loudRelease", 80 }, { "voices", oneNoteMode },
            { "freeRun", 0 } } },
        { "Triplet Wobble Bass", "Supersaw basses", { { "lowCut", 0 }, { "sub", 0.5f }, { "detune", 0.4f }, { "mix", 0.6f }, { "cutoff", 400 }, { "resonance", 0.35f },
            { "lfoFollow", eighthT }, { "lfoFilter", 0.6f }, { "lfoPitch", 0 }, { "modBase", 1 }, { "voices", legatoMode }, { "glide", 40 }, { "loudRelease", 100 } } },
        { "Warehouse Floor", "Supersaw basses", { { "saws", seven }, { "detune", 0.55f }, { "mix", 0.7f }, { "lowCut", 0.1f }, { "cutoff", 280 }, { "resonance", 0.5f },
            { "envelope", 35 }, { "filterDecay", 280 }, { "filterSustain", 0.1f }, { "voices", oneNoteMode }, { "sub", 0.4f }, { "loudRelease", 70 } } },
        { "Slow Glide Reese", "Supersaw basses", { { "detune", 0.8f }, { "mix", 0.9f }, { "saws", three }, { "lowCut", 0 }, { "cutoff", 900 }, { "voices", legatoMode },
            { "glide", 300 }, { "sub", 0.3f }, { "loudRelease", 200 }, { "width", 0.7f } } },
        { "Fuzzy Low Fifth", "Supersaw basses", { { "lowCut", 0 }, { "detune", 0.3f }, { "mix", 0.5f }, { "octave2", 1 }, { "tune2", 7 }, { "level2", 0.6f },
            { "wave2", 1 }, { "sub", 0.4f }, { "cutoff", 1000 }, { "resonance", 0.1f }, { "voices", oneNoteMode }, { "loudRelease", 100 } } },

        { "Riser", "Supersaw effects", { { "detune", 0.7f }, { "mix", 0.9f }, { "noise", 0.5f }, { "filterType", highPass }, { "cutoff", 200 }, { "resonance", 0.4f },
            { "envelope", 80 }, { "filterAttack", 6000 }, { "filterDecay", 6000 }, { "filterSustain", 1 }, { "loudAttack", 3000 }, { "loudRelease", 400 } } },
        { "Falling Down", "Supersaw effects", { { "detune", 0.8f }, { "mix", 0.9f }, { "noise", 0.4f }, { "cutoff", 9000 }, { "resonance", 0.4f }, { "envelope", -80 },
            { "filterAttack", 5000 }, { "filterDecay", 5000 }, { "filterSustain", 1 }, { "loudRelease", 1500 } } },
        { "Swarm Of Bees", "Supersaw effects", { { "saws", nine }, { "detune", 1 }, { "mix", 1 }, { "width", 1 }, { "filterType", bandPass }, { "cutoff", 1500 },
            { "resonance", 0.4f }, { "lfoShape", rnd }, { "lfoRate", 9 }, { "lfoFilter", 0.35f }, { "lfoPitch", 0.3f }, { "modBase", 1 }, { "loudAttack", 200 },
            { "loudRelease", 500 } } },
        { "Police Chase", "Supersaw effects", { { "saws", three }, { "detune", 0.2f }, { "sawWave", 1 }, { "lfoShape", tri }, { "lfoRate", 0.6f }, { "lfoPitch", 1 },
            { "modBase", 1 }, { "cutoff", 3000 }, { "voices", oneNoteMode }, { "loudRelease", 200 } } },
        { "Random Machine", "Supersaw effects", { { "lfoShape", rnd }, { "lfoFollow", sixteenth }, { "lfoFilter", 0.8f }, { "lfoPitch", 0 }, { "modBase", 1 },
            { "detune", 0.6f }, { "mix", 0.7f }, { "cutoff", 1000 }, { "resonance", 0.7f }, { "loudRelease", 150 } } },
        { "Jet Engine", "Supersaw effects", { { "noise", 1 }, { "saws", nine }, { "detune", 1 }, { "mix", 1 }, { "lowCut", 0 }, { "cutoff", 1500 }, { "resonance", 0.35f },
            { "lfoRate", 0.08f }, { "lfoFilter", 0.6f }, { "lfoPitch", 0 }, { "modBase", 1 }, { "loudAttack", 1500 }, { "loudRelease", 2500 }, { "track", 0 } } },
        { "Helicopter", "Supersaw effects", { { "noise", 0.8f }, { "sub", 0.6f }, { "lowCut", 0 }, { "lfoShape", ramp }, { "lfoRate", 9 }, { "lfoVolume", 1 },
            { "lfoPitch", 0 }, { "modBase", 1 }, { "cutoff", 700 }, { "resonance", 0.2f }, { "loudAttack", 400 }, { "loudRelease", 900 } } },

        { "Saw Organ", "Supersaw keys", { { "saws", three }, { "detune", 0.12f }, { "mix", 0.35f }, { "level2", 0.6f }, { "wave2", 3 }, { "octave2", 3 },
            { "cutoff", 4000 }, { "loudAttack", 4 }, { "loudRelease", 80 }, { "touch", 0 } } },
        { "Soft Dance Keys", "Supersaw keys", { { "saws", five }, { "detune", 0.25f }, { "mix", 0.5f }, { "filterType", gentle }, { "cutoff", 900 }, { "envelope", 40 },
            { "filterDecay", 700 }, { "filterSustain", 0.2f }, { "loudDecay", 1500 }, { "loudSustain", 0.4f }, { "loudRelease", 300 }, { "touch", 0.6f }, { "freeRun", 0 } } },
        { "Piano House Saws", "Supersaw keys", { { "saws", three }, { "detune", 0.18f }, { "mix", 0.4f }, { "level2", 0.6f }, { "wave2", 2 }, { "octave2", 3 },
            { "cutoff", 1800 }, { "envelope", 40 }, { "filterDecay", 300 }, { "filterSustain", 0.1f }, { "loudDecay", 1100 }, { "loudSustain", 0.1f },
            { "loudRelease", 180 }, { "touch", 0.6f }, { "freeRun", 0 } } },
        { "Nylon Saws", "Supersaw keys", { { "sawWave", 1 }, { "saws", five }, { "detune", 0.3f }, { "mix", 0.6f }, { "wave2", 0 }, { "octave2", 1 }, { "level2", 0.3f },
            { "filterType", bandPass }, { "cutoff", 1100 }, { "resonance", 0.15f }, { "envelope", 25 }, { "filterDecay", 250 }, { "loudDecay", 900 },
            { "loudSustain", 0.05f }, { "loudRelease", 300 }, { "touch", 0.5f } } },
        { "Glass Organ", "Supersaw keys", { { "saws", five }, { "detune", 0.15f }, { "mix", 0.6f }, { "wave2", 3 }, { "octave2", 4 }, { "level2", 0.5f },
            { "filterType", highPass }, { "cutoff", 500 }, { "loudAttack", 6 }, { "loudRelease", 350 }, { "lfoVolume", 0.25f }, { "lfoPitch", 0 }, { "lfoRate", 6.5f },
            { "modBase", 1 } } },
    };
    return sounds;
}

} // namespace ek
