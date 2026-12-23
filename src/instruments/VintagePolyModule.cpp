#include "VintagePolyModule.h"
#include <complex>
#include <numeric>

namespace ek
{

VintagePolyModule::VintagePolyModule() : Module ({ "poly", "Vintage Poly", "Warm analog voices for brass, pads, sync leads and keys", 0xffe8a35c, true })
{
    const juce::StringArray octaves { "2 down", "1 down", "Same", "1 up", "2 up" };
    aOctave = &add (Param::choice ("aOctave", "Oscillator A octave", octaves, 2));
    aSaw = &add (Param::toggle ("aSaw", "Oscillator A saw", true));
    aPulse = &add (Param::toggle ("aPulse", "Oscillator A pulse", false));
    aWidth = &add (Param::percent ("aWidth", "Oscillator A pulse width", 0.5f));
    aSync = &add (Param::toggle ("aSync", "Oscillator A follows B (sync)", false));

    bOctave = &add (Param::choice ("bOctave", "Oscillator B octave", octaves, 2));
    bTune = &add (Param::linear ("bTune", "Oscillator B tune", -12.0f, 12.0f, 0.08f, "st", 2));
    bSaw = &add (Param::toggle ("bSaw", "Oscillator B saw", true));
    bTriangle = &add (Param::toggle ("bTriangle", "Oscillator B triangle", false));
    bPulse = &add (Param::toggle ("bPulse", "Oscillator B pulse", false));
    bWidth = &add (Param::percent ("bWidth", "Oscillator B pulse width", 0.5f));
    bLow = &add (Param::toggle ("bLow", "Oscillator B slow, for poly mod", false));
    bKeys = &add (Param::toggle ("bKeys", "Oscillator B follows the keys", true));

    aLevel = &add (Param::percent ("aLevel", "Oscillator A level", 0.8f));
    bLevel = &add (Param::percent ("bLevel", "Oscillator B level", 0.7f));
    noiseLevel = &add (Param::percent ("noise", "Noise", 0.0f));

    cutoff = &add (Param::logarithmic ("cutoff", "Cutoff", 20.0f, 18000.0f, 2500.0f, "Hz"));
    resonance = &add (Param::percent ("resonance", "Resonance", 0.1f));
    envAmount = &add (Param::percent ("envAmount", "Filter envelope", 0.35f));
    keyTrack = &add (Param::choice ("keyTrack", "Key follow", { "Off", "Half", "Full" }, 1));
    const auto contourOf = [this] (Param** to, const juce::String& id, const juce::String& name, float a, float d, float s, float r)
    {
        to[0] = &add (Param::logarithmic (id + "Attack", name + " attack", 1.0f, 10000.0f, a, "ms"));
        to[1] = &add (Param::logarithmic (id + "Decay", name + " decay", 5.0f, 12000.0f, d, "ms"));
        to[2] = &add (Param::percent (id + "Sustain", name + " sustain", s));
        to[3] = &add (Param::logarithmic (id + "Release", name + " release", 5.0f, 12000.0f, r, "ms"));
    };
    contourOf (filterAdsr, "filter", "Filter", 2.0f, 700.0f, 0.4f, 250.0f);
    contourOf (loudAdsr, "loud", "Loudness", 2.0f, 700.0f, 1.0f, 250.0f);

    pmEnv = &add (Param::percent ("pmEnv", "Poly mod from the filter envelope", 0.0f));
    pmB = &add (Param::percent ("pmB", "Poly mod from oscillator B", 0.0f));
    pmFreqA = &add (Param::toggle ("pmFreqA", "Poly mod to A's pitch", false));
    pmWidthA = &add (Param::toggle ("pmWidthA", "Poly mod to A's pulse width", false));
    pmFilter = &add (Param::toggle ("pmFilter", "Poly mod to the filter", false));

    lfoShape = &add (Param::choice ("lfoShape", "LFO shape", { "Triangle", "Saw", "Square" }, 0));
    lfoRate = &add (Param::logarithmic ("lfoRate", "LFO speed", 0.05f, 30.0f, 5.0f, "Hz"));
    lfoFollow = &add (Param::choice ("lfoFollow", "LFO follows tempo", { "Off", "1/1", "1/2", "1/4", "1/4 triplet", "1/8", "1/8 triplet", "1/16", "1/16 triplet" }, 0));
    lfoNoise = &add (Param::percent ("lfoNoise", "LFO or noise", 0.0f));
    lfoAmount = &add (Param::percent ("lfoAmount", "Wheel mod amount", 0.3f));
    modBase = &add (Param::percent ("modBase", "Without wheel", 0.0f));
    wmFreqA = &add (Param::toggle ("wmFreqA", "Wheel mod to A's pitch", true));
    wmFreqB = &add (Param::toggle ("wmFreqB", "Wheel mod to B's pitch", true));
    wmWidthA = &add (Param::toggle ("wmWidthA", "Wheel mod to A's pulse width", false));
    wmWidthB = &add (Param::toggle ("wmWidthB", "Wheel mod to B's pulse width", false));
    wmFilter = &add (Param::toggle ("wmFilter", "Wheel mod to the filter", false));

    voicing = &add (Param::choice ("voicing", "Voices", { "5 voices", "10 voices", "Unison" }, 0));
    auto s = Param::logarithmic ("glide", "Glide", 2.0f, 2500.0f, 2.0f, "ms");
    s.toText = [f = s.toText] (float n) { return n <= 0.0f ? juce::String ("Off") : f (n); };
    glide = &add (std::move (s));
    vintage = &add (Param::percent ("vintage", "Vintage", 0.3f));
    width = &add (Param::percent ("width", "Width", 0.3f));
    touch = &add (Param::percent ("touch", "Touch", 0.2f));
    volume = &add (Param::linear ("volume", "Volume", -24.0f, 12.0f, 0.0f, "dB", 1));
    aTune = &add (Param::linear ("aTune", "Oscillator A tune", -12.0f, 12.0f, 0.0f, "st", 2));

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

static float feedbackOf (float resonance) { return 4.2f * std::pow (juce::jlimit (0.0f, 1.0f, resonance), 0.9f); }

std::vector<Page> VintagePolyModule::panel()
{
    Graph filter;
    filter.type = Graph::Type::curve;
    filter.curve = [this] (float x)
    {
        const auto hz = 20.0f * std::pow (900.0f, x);
        const std::complex<float> s (0.0f, hz / cutoff->natural());
        const auto k = juce::jmin (3.9f, feedbackOf (resonance->get()));
        const auto one = 1.0f + s;
        const auto h = (1.0f + 0.5f * k) / (one * one * one * one + k);
        return juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (std::abs (h), -60.0f) + 36.0f) / 60.0f);
    };
    filter.dragX = "cutoff";
    filter.dragY = "resonance";
    filter.watched = { "cutoff", "resonance" };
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
            { { "Oscillator A", 1.0f, { { { "aOctave", "" }, { "aSync", "Sync" } }, { { "aSaw", "Saw" }, { "aPulse", "Pulse" } }, { { "aTune", "Tune" }, { "aWidth", "Pulse width" } } } },
              { "Oscillator B", 1.3f, { { { "bOctave", "" }, { "bLow", "Slow" }, { "bKeys", "Keys" } }, { { "bSaw", "Saw" }, { "bTriangle", "Triangle" }, { "bPulse", "Pulse" } },
                                         { { "bTune", "Tune" }, { "bWidth", "Pulse width" } } } },
              { "Mixer", 0.8f, { {}, {}, { { "aLevel", "A" }, { "bLevel", "B" }, { "noise", "Noise" } } } } },
            { { "Filter", 1.2f, { { { "keyTrack", "Key follow" } }, { { "cutoff", "Cutoff" }, { "resonance", "Resonance" }, { "envAmount", "Envelope" } } }, filter },
              { "Filter envelope", 1.0f, { knobs ("filter") }, envelopeGraph ("filter") },
              { "Loudness envelope", 1.0f, { knobs ("loud") }, envelopeGraph ("loud") } } } },
        { "Modulation", {
            { { "Poly mod: in every voice, from its own envelope and oscillator B", 1.0f,
                { { { "pmFreqA", "To A's pitch" }, { "pmWidthA", "To A's pulse width" }, { "pmFilter", "To the filter" } },
                  { { "pmEnv", "Filter envelope" }, { "pmB", "Oscillator B" } } } },
              { "Wheel mod: the mod wheel brings it in, or it is always there", 1.4f,
                { { { "lfoShape", "" }, { "lfoFollow", "Tempo" } },
                  { { "wmFreqA", "A's pitch" }, { "wmFreqB", "B's pitch" }, { "wmWidthA", "A's width" }, { "wmWidthB", "B's width" }, { "wmFilter", "Filter" } },
                  { { "lfoRate", "Speed" }, { "lfoNoise", "LFO or noise" }, { "lfoAmount", "Amount" }, { "modBase", "Without wheel" } } } } },
            { { "Voices", 1.0f, { { { "voicing", "" } }, { { "glide", "Glide" }, { "vintage", "Vintage" }, { "width", "Width" }, { "touch", "Touch" }, { "volume", "Volume" } } } } } } }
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

static float plainPulse (float phase, float width)
{
    auto other = phase + width;
    if (other >= 1.0f) other -= 1.0f;
    return 0.8f * 2.0f * (other - phase);
}

float VintagePolyModule::Contour::next (bool gate)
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

float VintagePolyModule::random()
{
    seed = seed * 1664525u + 1013904223u;
    return (float) (juce::int32) seed * 4.6566129e-10f;
}

double VintagePolyModule::lfoBeats() const
{
    static constexpr double beats[] { 0.0, 4.0, 2.0, 1.0, 2.0 / 3.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0 };
    return beats[juce::jlimit (0, 8, lfoFollow->choiceIndex())];
}

//==============================================================================
void VintagePolyModule::prepareToPlay (double sr, int)
{
    rate = 2.0f * (float) sr;
    bend = wheel = 0.0f;
    pedal = false;
    fresh = true;
    mode = voicing->choiceIndex();
    seed = 7; // the same voice cards every time, so a sound is the same each time it is played
    for (size_t i = 0; i < voices.size(); ++i)
    {
        auto& v = voices[i];
        v = {};
        v.pitchDrift = random();
        v.cutoffDrift = random();
        v.timeDrift = random();
        v.phaseA = 0.5f + 0.5f * random();
        v.phaseB = 0.5f + 0.5f * random();
        v.spread = (float) (i % 5) / 2.0f - 1.0f;
    }
    reset();
}

void VintagePolyModule::reset()
{
    numHeld = 0;
    for (auto& v : voices) rest (v);
    for (auto& h : history) h.fill (0.0f);
    dc.fill (0.0f);
    quiet = 1 << 20;
}

void VintagePolyModule::rest (Voice& v)
{
    v.gate = v.sounding = false;
    v.filterContour.level = v.loudContour.level = 0.0f;
    v.stages.fill (0.0f);
    v.previousA = 0.0f;
}

void VintagePolyModule::start (Voice& v, int key, int strength)
{
    v.key = key;
    v.goal = (float) key;
    v.velocity = (float) strength / 127.0f;
    if (! v.sounding || glide->natural() <= 2.0f) v.note = glide->natural() <= 2.0f ? v.goal : v.note; // each voice glides from where it was
    if (! v.sounding) v.struck = v.velocity;
    v.filterContour.rising = v.loudContour.rising = true;
    v.gate = v.sounding = true;
    v.age = ++strikes;
}

void VintagePolyModule::playKey (int key, int strength)
{
    // The same key again, else a resting voice, else the one that was let go or struck first
    auto* best = &voices[0];
    const auto rank = [key] (const Voice& v) { return v.sounding && v.key == key ? 0 : ! v.sounding ? 1 : ! v.gate ? 2 : 3; };
    for (int i = 0; i < voiceCount(); ++i)
        if (const auto a = rank (voices[(size_t) i]), b = rank (*best); a < b || (a == b && voices[(size_t) i].age < best->age)) best = &voices[(size_t) i];
    start (*best, key, strength);
}

void VintagePolyModule::releaseUnheld()
{
    for (auto& v : voices)
        if (v.gate && std::none_of (held.begin(), held.begin() + numHeld, [&] (const Held& h) { return h.key == v.key; })) v.gate = false;
}

void VintagePolyModule::pickNote (bool pressed)
{
    // In unison, every voice plays the newest key
    if (numHeld == 0) { for (auto& v : voices) v.gate = false; return; }
    const auto& newest = held[(size_t) numHeld - 1];
    for (int i = 0; i < 5; ++i)
    {
        auto& v = voices[(size_t) i];
        if (pressed) start (v, newest.key, newest.velocity);
        v.key = newest.key;
        v.goal = (float) newest.key;
        if (glide->natural() <= 2.0f) v.note = v.goal;
    }
}

void VintagePolyModule::handle (const juce::MidiMessage& m)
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
        if (mode != unison) { playKey (m.getNoteNumber(), m.getVelocity()); releaseUnheld(); }
        else                pickNote (true);
    }
    else if (m.isNoteOff())
    {
        if (pedal) { for (auto& h : held) if (h.key == m.getNoteNumber()) h.down = false; return; }
        drop ([&] (const Held& h) { return h.key == m.getNoteNumber(); });
        if (mode != unison) releaseUnheld(); else pickNote (false);
    }
    else if (m.isSustainPedalOn()) pedal = true;
    else if (m.isSustainPedalOff())
    {
        pedal = false;
        drop ([] (const Held& h) { return ! h.down; });
        if (mode != unison) releaseUnheld(); else pickNote (false);
    }
    else if (m.isPitchWheel())         bend = (float) (m.getPitchWheelValue() - 8192) / 8192.0f * 2.0f;
    else if (m.isControllerOfType (1)) wheel = (float) m.getControllerValue() / 127.0f;
    else if (m.isAllNotesOff())        { numHeld = 0; releaseUnheld(); }
    else if (m.isAllSoundOff())        { pedal = false; reset(); }
}

void VintagePolyModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const auto total = buffer.getNumSamples();
    float* out[] { buffer.getWritePointer (0), buffer.getWritePointer (1) };

    if (const auto m = voicing->choiceIndex(); m != mode)
    {
        mode = m;
        numHeld = 0;
        for (auto& v : voices) v.gate = false; // they fade as they would when let go
    }

    enum { cutoffAt, resonanceAt, envAt, aWidthAt, bWidthAt, aLevelAt, bLevelAt, noiseAt, pmEnvAt, pmBAt, tuneAt, vintageAt, tuneAAt };
    const std::array<float, 13> set { std::log2 (cutoff->natural()), resonance->get(), envAmount->get(), aWidth->get(), bWidth->get(), aLevel->get(), bLevel->get(),
                                      noiseLevel->get(), pmEnv->get() * pmEnv->get(), pmB->get() * pmB->get(), bTune->natural(), vintage->get(), aTune->natural() };
    if (std::exchange (fresh, false)) now = set;

    // Contours, a little faster or slower in each voice when it is vintage
    const auto stepOf = [this] (float ms) { return 1.0f - std::exp (-1.0f / (juce::jmax (0.1f, ms) * 0.001f * rate)); };
    for (auto& v : voices)
    {
        const auto stretch = 1.0f + 0.15f * vintage->get() * v.timeDrift;
        const auto setUp = [&] (Contour& c, Param* const* p)
        {
            c.attack = stepOf (p[0]->natural() * stretch / 1.466f); // it aims beyond the top, and gets there in the time shown
            c.decay = stepOf (p[1]->natural() * stretch / 3.0f);
            c.sustain = p[2]->get();
            c.release = stepOf (p[3]->natural() * stretch / 4.6f);
        };
        setUp (v.filterContour, filterAdsr);
        setUp (v.loudContour, loudAdsr);
    }

    const auto pi = juce::MathConstants<float>::pi;
    const auto knob = stepOf (12.0f);
    const auto slide = glide->natural() <= 2.0f ? 1.0f : stepOf (glide->natural() / 3.0f);
    const auto touchNow = touch->get(), widthNow = width->get();
    const auto loud = 0.25f * juce::Decibels::decibelsToGain (volume->natural());
    const auto blockDc = 1.0f - std::exp (-2.0f * pi * 8.0f / rate);
    const auto lfoEase = stepOf (1.5f);
    const auto octA = 12.0f * (float) (aOctave->choiceIndex() - 2), octB = 12.0f * (float) (bOctave->choiceIndex() - 2);
    const auto hasASaw = aSaw->isOn(), hasAPulse = aPulse->isOn(), sync = aSync->isOn();
    const auto hasBSaw = bSaw->isOn(), hasBTriangle = bTriangle->isOn(), hasBPulse = bPulse->isOn(), slowB = bLow->isOn(), keysB = bKeys->isOn();
    const auto toFreqA = pmFreqA->isOn(), toWidthA = pmWidthA->isOn(), toFilter = pmFilter->isOn();
    const auto wmA = wmFreqA->isOn(), wmB = wmFreqB->isOn(), wmWA = wmWidthA->isOn(), wmWB = wmWidthB->isOn(), wmF = wmFilter->isOn();
    const auto track = 0.5f * (float) keyTrack->choiceIndex();
    const auto shape = lfoShape->choiceIndex();
    const auto depth = lfoAmount->get() * lfoAmount->get();
    const auto count = mode == unison ? 5 : voiceCount();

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
        for (size_t k = 0; k < now.size(); ++k) now[k] += (set[k] - now[k]) * knob;
        const auto k = feedbackOf (now[resonanceAt]);
        const auto amount = juce::jmin (1.0f, modBase->get() + wheel) * depth;

        // Each voice wanders slowly, a new way several times a second
        if (++wanderCount >= 6000)
        {
            wanderCount = 0;
            for (auto& v : voices) v.wanderGoal = random();
        }

        float sums[2][2] {};
        for (int twice = 0; twice < 2; ++twice)
        {
            lfoTurn += lfoStep;
            if (locked)
            {
                auto off = std::fmod ((beat + (2 * i + twice) * beatStep) / beats, 1.0) - lfoTurn;
                off -= std::round (off);
                lfoTurn += off * 0.001;
            }
            lfoTurn -= std::floor (lfoTurn);
            const auto t = (float) lfoTurn;
            const auto lfoRaw = shape == 0 ? 1.0f - 4.0f * std::abs (t - 0.5f) : shape == 1 ? 2.0f * t - 1.0f : (t < 0.5f ? 1.0f : -1.0f);
            lfoSmooth += (lfoRaw - lfoSmooth) * lfoEase;
            noiseSmooth += (random() - noiseSmooth) * 0.2f;
            const auto wm = amount * (lfoSmooth + (noiseSmooth * 2.0f - lfoSmooth) * lfoNoise->get());

            for (int n = 0; n < count; ++n)
            {
                auto& v = voices[(size_t) n];
                if (! v.sounding) continue;
                v.note += (v.goal - v.note) * slide;
                v.struck += (v.velocity - v.struck) * knob * 4.0f;
                v.wander += (v.wanderGoal - v.wander) * 2.0e-5f;
                const auto age = now[vintageAt];
                const auto fEnv = v.filterContour.next (v.gate);
                const auto level = v.loudContour.next (v.gate);
                const auto pitch = v.note + bend + age * (0.12f * v.pitchDrift + 0.06f * v.wander)
                                 + (mode == unison ? v.spread * (0.05f + 0.2f * age) : 0.0f);

                // B first: it can bend A, sweep its pulse or move the filter, and sync it
                const auto pitchB = (keysB ? pitch : 60.0f + bend) + octB + now[tuneAt] + (wmB ? wm * 12.0f : 0.0f);
                const auto hzB = 440.0f * std::exp2 ((pitchB - 69.0f) / 12.0f) / (slowB ? 100.0f : 1.0f);
                const auto stepB = juce::jlimit (1.0e-7f, 0.25f, hzB / rate);
                v.phaseB += stepB;
                const auto wrapped = v.phaseB >= 1.0f;
                if (wrapped) v.phaseB -= 1.0f;
                const auto widthB = juce::jlimit (0.05f, 0.95f, now[bWidthAt] + (wmWB ? 0.4f * wm : 0.0f));
                auto b = 0.0f;
                if (hasBSaw) b += saw (v.phaseB, stepB);
                if (hasBTriangle) b += 1.0f - 4.0f * std::abs (v.phaseB - 0.5f);
                if (hasBPulse) b += pulse (v.phaseB, widthB, stepB);
                const auto bOnly = (hasBSaw || hasBTriangle || hasBPulse) ? b : 0.0f;

                const auto poly = now[pmEnvAt] * fEnv + now[pmBAt] * bOnly;
                const auto pitchA = pitch + octA + now[tuneAAt] + (toFreqA ? poly * 48.0f : 0.0f) + (wmA ? wm * 12.0f : 0.0f);
                const auto stepA = juce::jlimit (1.0e-7f, 0.25f, 440.0f * std::exp2 ((pitchA - 69.0f) / 12.0f) / rate);
                const auto widthA = juce::jlimit (0.05f, 0.95f, now[aWidthAt] + (toWidthA ? 0.45f * poly : 0.0f) + (wmWA ? 0.4f * wm : 0.0f));
                const auto plainA = [&] (float p) { return (hasASaw ? 1.0f - 2.0f * p : 0.0f) + (hasAPulse ? plainPulse (p, widthA) : 0.0f); };
                v.phaseA += stepA;
                if (v.phaseA >= 1.0f) v.phaseA -= 1.0f;
                float a;
                if (sync && wrapped && ! slowB)
                {
                    // Started again when B came round, part of a sample ago; the jump is smoothed on both sides of it
                    const auto since = juce::jlimit (0.0f, 1.0f, v.phaseB / stepB);
                    auto before = v.phaseA - since * stepA;
                    if (before < 0.0f) before += 1.0f;
                    v.phaseA = since * stepA;
                    const auto jump = plainA (0.0f) - plainA (before);
                    v.previousA += 0.5f * jump * since * since;
                    a = plainA (v.phaseA) - 0.5f * jump * (1.0f - since) * (1.0f - since);
                }
                else a = (hasASaw ? saw (v.phaseA, stepA) : 0.0f) + (hasAPulse ? pulse (v.phaseA, widthA, stepA) : 0.0f);
                const auto heardA = std::exchange (v.previousA, a);

                const auto x = heardA * now[aLevelAt] + bOnly * now[bLevelAt] + random() * now[noiseAt] * 0.7f;

                // Four poles, solved together so that resonance stays in tune however high it is turned
                const auto strength = 1.0f - touchNow * (1.0f - v.struck);
                const auto octaves = now[cutoffAt] + now[envAt] * fEnv * 7.0f * strength + track * (pitch - 60.0f) / 12.0f
                                   + (toFilter ? poly * 4.0f : 0.0f) + (wmF ? wm * 3.0f : 0.0f) + age * 0.25f * v.cutoffDrift;
                const auto g = std::tan (pi * juce::jlimit (20.0f, 0.2f * rate, std::exp2 (octaves)) / rate);
                const auto G = g / (1.0f + g);
                const auto S = (G * G * G * v.stages[0] + G * G * v.stages[1] + G * v.stages[2] + v.stages[3]) / (1.0f + g);
                const auto u = std::tanh ((0.5f * (1.0f + 0.5f * k) * x - k * S) / (1.0f + k * G * G * G * G));
                auto y = u;
                for (auto& st : v.stages)
                {
                    const auto vv = G * (y - st);
                    y = vv + st;
                    st = y + vv;
                }
                const auto heard = y * level * strength;
                const auto place = mode == unison ? v.spread : (float) (n % 5) / 2.0f - 1.0f;
                const auto angle = pi * 0.25f * (1.0f + widthNow * place);
                sums[0][twice] += heard * 1.41421356f * std::cos (angle);
                sums[1][twice] += heard * 1.41421356f * std::sin (angle);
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
const std::vector<VintagePolySound>& vintagePolySounds()
{
    enum { twoDown, oneDown, same, oneUp, twoUp };
    enum { trackOff, trackHalf, trackFull };
    enum { tri, sawShape, squareShape };
    enum { five, ten, unison };
    enum { off, whole, half, quarter, quarterT, eighth, eighthT, sixteenth, sixteenthT };
    static const std::vector<VintagePolySound> sounds {
        // Brass
        { "Poly Brass", "Vintage Poly brass", { { "bTune", 0.1f }, { "cutoff", 900 }, { "envAmount", 0.4f }, { "filterAttack", 60 }, { "filterDecay", 600 }, { "filterSustain", 0.5f },
            { "loudAttack", 20 }, { "loudRelease", 300 }, { "volume", 1 } } },
        { "Fanfare", "Vintage Poly brass", { { "bOctave", oneUp }, { "bTune", 0.05f }, { "bLevel", 0.5f }, { "cutoff", 1200 }, { "resonance", 0.15f }, { "envAmount", 0.5f },
            { "filterAttack", 30 }, { "filterDecay", 400 }, { "filterSustain", 0.45f }, { "loudAttack", 10 } } },
        { "Soft Brass", "Vintage Poly brass", { { "aSaw", 0 }, { "aPulse", 1 }, { "aWidth", 0.35f }, { "cutoff", 700 }, { "envAmount", 0.3f }, { "filterAttack", 150 },
            { "filterDecay", 900 }, { "filterSustain", 0.6f }, { "loudAttack", 60 }, { "loudRelease", 500 }, { "volume", 2 } } },
        { "Stab Brass", "Vintage Poly brass", { { "bTune", 0.12f }, { "cutoff", 600 }, { "resonance", 0.2f }, { "envAmount", 0.55f }, { "filterDecay", 250 }, { "filterSustain", 0.2f },
            { "loudDecay", 600 }, { "loudSustain", 0.5f }, { "loudRelease", 200 }, { "volume", 2 } } },

        // Pads and strings
        { "Warm Pad", "Vintage Poly pads", { { "aSaw", 0 }, { "aPulse", 1 }, { "aWidth", 0.4f }, { "bTune", 0.12f }, { "cutoff", 1100 }, { "envAmount", 0.15f },
            { "filterAttack", 800 }, { "loudAttack", 500 }, { "loudRelease", 1500 }, { "lfoAmount", 0.2f }, { "wmWidthA", 1 }, { "wmFreqA", 0 }, { "wmFreqB", 0 },
            { "lfoRate", 0.7f }, { "modBase", 1 }, { "width", 0.6f }, { "vintage", 0.45f } } },
        { "Analog Strings", "Vintage Poly pads", { { "bTune", 0.15f }, { "cutoff", 2200 }, { "envAmount", 0.1f }, { "loudAttack", 300 }, { "loudRelease", 900 },
            { "lfoAmount", 0.2f }, { "lfoRate", 5.5f }, { "width", 0.7f }, { "vintage", 0.5f }, { "touch", 0.3f } } },
        { "Sweep Pad", "Vintage Poly pads", { { "bTune", 0.1f }, { "cutoff", 250 }, { "resonance", 0.45f }, { "envAmount", 0.55f }, { "filterAttack", 3000 }, { "filterDecay", 5000 },
            { "filterSustain", 0.3f }, { "loudAttack", 800 }, { "loudRelease", 2500 }, { "width", 0.6f }, { "volume", 1 } } },
        { "Glass Pad", "Vintage Poly pads", { { "aSaw", 0 }, { "aPulse", 1 }, { "aWidth", 0.25f }, { "bSaw", 0 }, { "bTriangle", 1 }, { "bOctave", oneUp }, { "bTune", 0.02f },
            { "pmB", 0.35f }, { "pmFilter", 1 }, { "cutoff", 1500 }, { "resonance", 0.3f }, { "envAmount", 0.1f }, { "loudAttack", 400 }, { "loudRelease", 2000 }, { "width", 0.6f } } },
        { "Dream Pad", "Vintage Poly pads", { { "bLow", 1 }, { "bKeys", 0 }, { "bOctave", twoUp }, { "bTriangle", 1 }, { "bSaw", 0 }, { "bLevel", 0 }, { "pmB", 0.3f },
            { "pmWidthA", 1 }, { "aPulse", 1 }, { "aWidth", 0.5f }, { "cutoff", 1600 }, { "envAmount", 0.1f }, { "loudAttack", 700 }, { "loudRelease", 2500 }, { "width", 0.8f },
            { "volume", 2 } } },
        { "Ten Voice Choir", "Vintage Poly pads", { { "voicing", ten }, { "aSaw", 0 }, { "aPulse", 1 }, { "aWidth", 0.45f }, { "bSaw", 0 }, { "bTriangle", 1 }, { "noise", 0.08f },
            { "cutoff", 1300 }, { "resonance", 0.25f }, { "envAmount", 0.1f }, { "loudAttack", 450 }, { "loudRelease", 1800 }, { "width", 0.8f }, { "vintage", 0.5f } } },

        // Leads
        { "Sync Sweep Lead", "Vintage Poly leads", { { "aSync", 1 }, { "aOctave", oneUp }, { "pmEnv", 0.55f }, { "pmFreqA", 1 }, { "bLevel", 0 }, { "cutoff", 5000 },
            { "envAmount", 0.1f }, { "filterDecay", 900 }, { "filterSustain", 0.2f }, { "voicing", unison }, { "glide", 40 }, { "vintage", 0.2f }, { "volume", -2 } } },
        { "Screaming Sync", "Vintage Poly leads", { { "aSync", 1 }, { "aOctave", oneUp }, { "pmEnv", 0.7f }, { "pmFreqA", 1 }, { "bLevel", 0.3f }, { "cutoff", 3500 },
            { "resonance", 0.3f }, { "envAmount", 0.2f }, { "filterDecay", 500 }, { "filterSustain", 0.4f }, { "voicing", unison }, { "lfoAmount", 0.25f }, { "volume", -4 } } },
        { "Unison Lead", "Vintage Poly leads", { { "voicing", unison }, { "vintage", 0.6f }, { "cutoff", 2500 }, { "resonance", 0.2f }, { "envAmount", 0.3f }, { "filterDecay", 500 },
            { "filterSustain", 0.6f }, { "glide", 60 }, { "width", 0.6f }, { "volume", -3 } } },
        { "Pulse Lead", "Vintage Poly leads", { { "aSaw", 0 }, { "aPulse", 1 }, { "aWidth", 0.3f }, { "bSaw", 0 }, { "bPulse", 1 }, { "bWidth", 0.2f }, { "bTune", 0.06f },
            { "cutoff", 2800 }, { "envAmount", 0.2f }, { "voicing", unison }, { "glide", 50 }, { "volume", -3 } } },

        // Keys and plucks
        { "Poly Keys", "Vintage Poly keys", { { "bTune", 0.06f }, { "cutoff", 600 }, { "envAmount", 0.45f }, { "filterDecay", 700 }, { "filterSustain", 0.1f }, { "loudDecay", 1800 },
            { "loudSustain", 0.2f }, { "loudRelease", 400 }, { "touch", 0.5f }, { "volume", 5 } } },
        { "Poly Pluck", "Vintage Poly keys", { { "aSaw", 0 }, { "aPulse", 1 }, { "aWidth", 0.3f }, { "cutoff", 400 }, { "resonance", 0.3f }, { "envAmount", 0.6f }, { "filterDecay", 250 },
            { "filterSustain", 0 }, { "loudDecay", 900 }, { "loudSustain", 0 }, { "loudRelease", 500 }, { "volume", 9 } } },
        { "Bell Keys", "Vintage Poly keys", { { "aSaw", 0 }, { "aPulse", 1 }, { "aWidth", 0.5f }, { "bSaw", 0 }, { "bTriangle", 1 }, { "bOctave", twoUp }, { "bTune", 0.3f },
            { "bLevel", 0 }, { "pmB", 0.5f }, { "pmFreqA", 1 }, { "cutoff", 3000 }, { "envAmount", 0.2f }, { "filterDecay", 1200 }, { "filterSustain", 0 }, { "loudDecay", 2500 },
            { "loudSustain", 0 }, { "loudRelease", 1200 }, { "volume", 2 } } },
        { "Clav Keys", "Vintage Poly keys", { { "aSaw", 0 }, { "aPulse", 1 }, { "aWidth", 0.15f }, { "bLevel", 0 }, { "cutoff", 900 }, { "resonance", 0.35f }, { "envAmount", 0.5f },
            { "filterDecay", 180 }, { "filterSustain", 0.1f }, { "loudDecay", 600 }, { "loudSustain", 0.3f }, { "loudRelease", 120 }, { "keyTrack", trackFull }, { "volume", 8 } } },

        // Basses
        { "Unison Bass", "Vintage Poly basses", { { "voicing", unison }, { "aOctave", oneDown }, { "bOctave", oneDown }, { "cutoff", 400 }, { "resonance", 0.25f }, { "envAmount", 0.4f },
            { "filterDecay", 400 }, { "filterSustain", 0.3f }, { "loudRelease", 100 }, { "vintage", 0.4f }, { "width", 0.2f }, { "volume", -2 } } },
        { "Fat Bass", "Vintage Poly basses", { { "voicing", unison }, { "aOctave", oneDown }, { "bOctave", twoDown }, { "bSaw", 0 }, { "bPulse", 1 }, { "cutoff", 300 },
            { "envAmount", 0.35f }, { "filterDecay", 300 }, { "filterSustain", 0.2f }, { "loudRelease", 80 }, { "width", 0.1f }, { "volume", -2 } } },
        { "Pluck Bass", "Vintage Poly basses", { { "aOctave", oneDown }, { "bOctave", oneDown }, { "bTune", 0.04f }, { "cutoff", 200 }, { "resonance", 0.35f }, { "envAmount", 0.6f },
            { "filterDecay", 200 }, { "filterSustain", 0 }, { "loudDecay", 700 }, { "loudSustain", 0.3f }, { "loudRelease", 80 }, { "volume", 5 } } },

        // Effects
        { "Space Sweep", "Vintage Poly effects", { { "bLow", 1 }, { "bKeys", 0 }, { "bLevel", 0 }, { "pmB", 0.6f }, { "pmFilter", 1 }, { "noise", 0.2f }, { "cutoff", 800 },
            { "resonance", 0.6f }, { "envAmount", 0 }, { "loudAttack", 600 }, { "loudRelease", 2500 }, { "width", 0.8f } } },
        { "Metal Clang", "Vintage Poly effects", { { "aSync", 1 }, { "aOctave", twoUp }, { "bSaw", 0 }, { "bPulse", 1 }, { "bTune", 6.3f }, { "pmB", 0.4f }, { "pmFreqA", 1 },
            { "cutoff", 4000 }, { "envAmount", 0.2f }, { "filterDecay", 600 }, { "filterSustain", 0 }, { "loudDecay", 1500 }, { "loudSustain", 0 }, { "loudRelease", 800 }, { "volume", 4 } } },
        { "Wobble Chords", "Vintage Poly effects", { { "bTune", 0.1f }, { "cutoff", 500 }, { "resonance", 0.4f }, { "envAmount", 0.1f }, { "wmFilter", 1 }, { "wmFreqA", 0 },
            { "wmFreqB", 0 }, { "lfoAmount", 0.8f }, { "lfoFollow", eighth }, { "modBase", 1 }, { "loudRelease", 300 }, { "volume", 2 } } },

        // More of each
        { "Royal Brass", "Vintage Poly brass", { { "voicing", ten }, { "bTune", 0.14f }, { "cutoff", 500 }, { "resonance", 0.05f }, { "envAmount", 0.5f }, { "filterAttack", 90 }, { "filterDecay", 1200 }, { "filterSustain", 0.55f }, { "loudAttack", 35 }, { "loudRelease", 450 },
            { "touch", 0.45f }, { "width", 0.5f }, { "volume", 1 } } },
        { "Fifth Horns", "Vintage Poly brass", { { "bTune", 7 }, { "bLevel", 0.5f }, { "cutoff", 750 }, { "resonance", 0.12f }, { "envAmount", 0.4f }, { "filterAttack", 45 }, { "filterDecay", 500 }, { "filterSustain", 0.5f }, { "loudAttack", 15 }, { "loudRelease", 250 }, { "volume", 2 } } },
        { "Slow Swell", "Vintage Poly brass", { { "bOctave", oneDown }, { "bTune", 0.1f }, { "cutoff", 350 }, { "resonance", 0.18f }, { "envAmount", 0.55f }, { "filterAttack", 900 }, { "filterDecay", 2500 }, { "filterSustain", 0.5f }, { "loudAttack", 300 }, { "loudRelease", 900 },
            { "volume", 1 } } },

        { "Dark Velvet", "Vintage Poly pads", { { "aPulse", 1 }, { "aSaw", 0 }, { "aWidth", 0.48f }, { "bOctave", oneDown }, { "bTune", 0.1f }, { "cutoff", 480 }, { "resonance", 0.1f }, { "envAmount", 0.12f }, { "filterAttack", 1200 }, { "loudAttack", 600 }, { "loudRelease", 2000 },
            { "width", 0.6f }, { "vintage", 0.5f }, { "volume", 4 } } },
        { "Silver Strings", "Vintage Poly pads", { { "voicing", ten }, { "aPulse", 1 }, { "aWidth", 0.3f }, { "bTune", 0.18f }, { "cutoff", 4500 }, { "envAmount", 0.05f }, { "loudAttack", 220 }, { "loudRelease", 800 }, { "lfoAmount", 0.25f }, { "lfoRate", 0.9f },
            { "wmWidthA", 1 }, { "wmFreqA", 0 }, { "wmFreqB", 0 }, { "modBase", 1 }, { "width", 0.8f }, { "vintage", 0.5f }, { "volume", -2 } } },
        { "Octave Strings", "Vintage Poly pads", { { "bOctave", oneUp }, { "bTune", 0.08f }, { "bLevel", 0.55f }, { "cutoff", 2600 }, { "envAmount", 0.12f }, { "filterAttack", 500 }, { "loudAttack", 400 }, { "loudRelease", 1200 }, { "width", 0.7f }, { "vintage", 0.4f }, { "touch", 0.3f } } },
        { "Falling Leaves", "Vintage Poly pads", { { "bTune", 0.12f }, { "cutoff", 600 }, { "resonance", 0.35f }, { "envAmount", 0.45f }, { "filterAttack", 5 }, { "filterDecay", 4500 }, { "filterSustain", 0.05f }, { "filterRelease", 2500 }, { "loudAttack", 80 }, { "loudRelease", 2500 },
            { "width", 0.7f }, { "volume", 1 } } },
        { "Shimmer Pad", "Vintage Poly pads", { { "aOctave", oneUp }, { "aSaw", 0 }, { "aPulse", 1 }, { "aWidth", 0.3f }, { "aLevel", 0.4f }, { "bTriangle", 1 }, { "bTune", 0.06f }, { "pmB", 0.15f }, { "pmWidthA", 1 }, { "cutoff", 2800 }, { "resonance", 0.2f }, { "envAmount", 0.08f },
            { "loudAttack", 700 }, { "loudRelease", 2800 }, { "width", 0.8f }, { "lfoAmount", 0.15f }, { "lfoRate", 4.5f }, { "modBase", 0.5f } } },

        { "Fifth Lead", "Vintage Poly leads", { { "voicing", unison }, { "bTune", 7 }, { "bLevel", 0.6f }, { "cutoff", 2200 }, { "resonance", 0.2f }, { "envAmount", 0.3f }, { "filterDecay", 500 }, { "filterSustain", 0.5f }, { "glide", 45 }, { "vintage", 0.4f }, { "volume", -3 } } },
        { "Hollow Solo", "Vintage Poly leads", { { "aSaw", 0 }, { "aPulse", 1 }, { "bSaw", 0 }, { "bTriangle", 1 }, { "bOctave", oneUp }, { "bLevel", 0.4f }, { "cutoff", 1700 }, { "resonance", 0.15f }, { "envAmount", 0.15f }, { "filterAttack", 30 }, { "loudAttack", 20 },
            { "voicing", unison }, { "vintage", 0.15f }, { "width", 0.2f }, { "glide", 70 }, { "lfoAmount", 0.2f }, { "lfoRate", 5.4f }, { "volume", -2 } } },
        { "Sync Chords", "Vintage Poly leads", { { "aSync", 1 }, { "aTune", 7 }, { "aOctave", oneUp }, { "pmEnv", 0.4f }, { "pmFreqA", 1 }, { "bLevel", 0.25f }, { "cutoff", 3800 }, { "resonance", 0.15f }, { "envAmount", 0.2f }, { "filterDecay", 700 }, { "filterSustain", 0.2f },
            { "loudRelease", 350 }, { "width", 0.5f } } },
        { "Nasal Sync", "Vintage Poly leads", { { "aSync", 1 }, { "aTune", 4 }, { "aOctave", oneUp }, { "aSaw", 0 }, { "aPulse", 1 }, { "aWidth", 0.25f }, { "bLevel", 0 }, { "pmB", 0.12f }, { "pmFreqA", 1 }, { "cutoff", 2600 }, { "resonance", 0.35f }, { "envAmount", 0.3f }, { "filterDecay", 350 },
            { "filterSustain", 0.3f }, { "voicing", unison }, { "vintage", 0.2f }, { "glide", 55 }, { "volume", -1 } } },

        { "Wurly Keys", "Vintage Poly keys", { { "aSaw", 0 }, { "aPulse", 1 }, { "aWidth", 0.42f }, { "bSaw", 0 }, { "bTriangle", 1 }, { "bTune", 0.05f }, { "cutoff", 700 }, { "resonance", 0.08f }, { "envAmount", 0.35f }, { "filterDecay", 450 }, { "filterSustain", 0.1f }, { "loudDecay", 1800 },
            { "loudSustain", 0.1f }, { "loudRelease", 200 }, { "lfoAmount", 0.35f }, { "lfoRate", 5 }, { "wmFreqA", 0 }, { "wmFreqB", 0 }, { "wmFilter", 1 }, { "modBase", 0.3f }, { "touch", 0.6f }, { "volume", 7 } } },
        { "Glass Chimes", "Vintage Poly keys", { { "aSaw", 0 }, { "aPulse", 1 }, { "aOctave", oneUp }, { "bSaw", 0 }, { "bTriangle", 1 }, { "bOctave", twoUp }, { "bTune", 5.2f }, { "bLevel", 0.15f }, { "pmB", 0.4f }, { "pmFreqA", 1 }, { "cutoff", 4500 }, { "envAmount", 0.1f }, { "loudDecay", 3200 },
            { "loudSustain", 0 }, { "loudRelease", 2200 }, { "touch", 0.5f }, { "width", 0.6f }, { "volume", 1 } } },
        { "Harp Pluck", "Vintage Poly keys", { { "bOctave", oneUp }, { "bTune", 0.05f }, { "bLevel", 0.4f }, { "cutoff", 500 }, { "resonance", 0.15f }, { "envAmount", 0.5f }, { "filterDecay", 350 }, { "filterSustain", 0 }, { "loudDecay", 1400 }, { "loudSustain", 0 }, { "loudRelease", 900 },
            { "keyTrack", trackFull }, { "touch", 0.5f }, { "width", 0.6f }, { "volume", 7 } } },
        { "Poly Organ", "Vintage Poly keys", { { "aSaw", 0 }, { "aPulse", 1 }, { "bSaw", 0 }, { "bPulse", 1 }, { "bOctave", oneUp }, { "bLevel", 0.6f }, { "bTune", 0 }, { "cutoff", 3200 }, { "envAmount", 0 }, { "resonance", 0 }, { "loudRelease", 60 }, { "vintage", 0.15f }, { "touch", 0 },
            { "lfoAmount", 0.15f }, { "lfoRate", 6.3f }, { "modBase", 0.6f } } },

        { "Rubber Band", "Vintage Poly basses", { { "aOctave", oneDown }, { "bOctave", oneDown }, { "bSaw", 0 }, { "bPulse", 1 }, { "bWidth", 0.3f }, { "cutoff", 180 }, { "resonance", 0.5f }, { "envAmount", 0.5f }, { "filterDecay", 260 }, { "filterSustain", 0.1f }, { "loudDecay", 900 },
            { "loudSustain", 0.5f }, { "loudRelease", 90 }, { "volume", 5 } } },
        { "Sync Bass", "Vintage Poly basses", { { "aSync", 1 }, { "aOctave", same }, { "aTune", 5 }, { "bOctave", oneDown }, { "bLevel", 0.6f }, { "pmEnv", 0.35f }, { "pmFreqA", 1 }, { "cutoff", 900 }, { "resonance", 0.2f }, { "envAmount", 0.3f }, { "filterDecay", 300 }, { "filterSustain", 0.2f },
            { "loudRelease", 90 }, { "voicing", unison }, { "vintage", 0.15f }, { "width", 0.1f }, { "volume", -2 } } },

        { "Robot Chatter", "Vintage Poly effects", { { "bLow", 1 }, { "bKeys", 0 }, { "bSaw", 0 }, { "bPulse", 1 }, { "bOctave", twoUp }, { "bTune", 12 }, { "bLevel", 0 }, { "pmB", 0.45f }, { "pmFreqA", 1 }, { "pmFilter", 1 }, { "cutoff", 1400 }, { "resonance", 0.5f }, { "envAmount", 0.1f },
            { "loudRelease", 200 }, { "volume", 1 } } },
        { "Distant Storm", "Vintage Poly effects", { { "aLevel", 0.1f }, { "bLevel", 0.1f }, { "bOctave", twoDown }, { "noise", 0.9f }, { "cutoff", 300 }, { "resonance", 0.45f }, { "envAmount", 0.25f }, { "filterAttack", 2500 }, { "filterDecay", 4000 }, { "filterSustain", 0.2f },
            { "wmFilter", 1 }, { "wmFreqA", 0 }, { "wmFreqB", 0 }, { "lfoAmount", 0.6f }, { "lfoRate", 0.3f }, { "lfoNoise", 0.4f }, { "modBase", 1 }, { "loudAttack", 900 }, { "loudRelease", 3000 }, { "width", 0.8f }, { "volume", 11 } } },

        { "Marching Brass", "Vintage Poly brass", { { "bTune", 0.05f }, { "cutoff", 700 }, { "resonance", 0.05f }, { "envAmount", 0.45f }, { "filterAttack", 45 },
            { "filterDecay", 500 }, { "filterSustain", 0.6f }, { "loudAttack", 20 }, { "loudRelease", 160 }, { "touch", 0.4f } } },
        { "French Horns", "Vintage Poly brass", { { "bOctave", oneDown }, { "bLevel", 0.4f }, { "aPulse", 0.4f }, { "cutoff", 420 }, { "envAmount", 0.3f },
            { "filterAttack", 160 }, { "filterDecay", 1200 }, { "filterSustain", 0.55f }, { "loudAttack", 90 }, { "loudRelease", 350 }, { "vintage", 0.4f } } },
        { "Muted Trumpets", "Vintage Poly brass", { { "aSaw", 0 }, { "aPulse", 1 }, { "aWidth", 0.12f }, { "bSaw", 0 }, { "bPulse", 1 }, { "bWidth", 0.16f },
            { "cutoff", 1300 }, { "resonance", 0.35f }, { "envAmount", 0.2f }, { "filterAttack", 30 }, { "filterDecay", 250 }, { "loudAttack", 12 }, { "loudRelease", 120 } } },
        { "Falling Fanfare", "Vintage Poly brass", { { "bTune", 7 }, { "bLevel", 0.4f }, { "cutoff", 900 }, { "envAmount", 0.5f }, { "filterAttack", 10 },
            { "filterDecay", 1800 }, { "filterSustain", 0.1f }, { "loudDecay", 3000 }, { "loudSustain", 0.4f }, { "loudRelease", 600 } } },
        { "Bright Section", "Vintage Poly brass", { { "aOctave", oneUp }, { "aLevel", 0.4f }, { "bTune", 0.12f }, { "cutoff", 1400 }, { "envAmount", 0.4f },
            { "filterAttack", 25 }, { "filterDecay", 350 }, { "filterSustain", 0.5f }, { "loudRelease", 180 }, { "width", 0.6f }, { "voicing", ten } } },
        { "Low Brass Choir", "Vintage Poly brass", { { "aOctave", oneDown }, { "bOctave", oneDown }, { "bTune", 0.09f }, { "cutoff", 380 }, { "resonance", 0.08f },
            { "envAmount", 0.45f }, { "filterAttack", 110 }, { "filterDecay", 900 }, { "filterSustain", 0.5f }, { "loudAttack", 50 }, { "loudRelease", 300 } } },

        { "Slow Harbor", "Vintage Poly pads", { { "cutoff", 500 }, { "envAmount", 0.35f }, { "filterAttack", 3000 }, { "filterDecay", 6000 }, { "filterSustain", 0.5f },
            { "filterRelease", 3000 }, { "loudAttack", 1200 }, { "loudRelease", 2800 }, { "bTune", 0.12f }, { "vintage", 0.6f }, { "width", 0.8f } } },
        { "Pulse Sea", "Vintage Poly pads", { { "aSaw", 0 }, { "aPulse", 1 }, { "bSaw", 0 }, { "bPulse", 1 }, { "bTune", 0.1f }, { "lfoRate", 0.5f }, { "modBase", 0.6f },
            { "wmFreqA", 0 }, { "wmFreqB", 0 }, { "wmWidthA", 1 }, { "wmWidthB", 1 }, { "cutoff", 1800 }, { "envAmount", 0.1f }, { "loudAttack", 500 },
            { "loudRelease", 1500 }, { "width", 0.7f } } },
        { "Breath Of Winter", "Vintage Poly pads", { { "aSaw", 0.6f }, { "noise", 0.35f }, { "bTriangle", 1 }, { "bSaw", 0 }, { "cutoff", 1100 }, { "resonance", 0.4f },
            { "envAmount", 0.1f }, { "filterAttack", 1000 }, { "loudAttack", 900 }, { "loudRelease", 2500 }, { "width", 0.9f } } },
        { "Velvet Octaves", "Vintage Poly pads", { { "bOctave", oneDown }, { "bTriangle", 1 }, { "bSaw", 0 }, { "bLevel", 0.9f }, { "aPulse", 0.6f }, { "cutoff", 650 },
            { "envAmount", 0.15f }, { "filterAttack", 500 }, { "loudAttack", 350 }, { "loudRelease", 1300 } } },
        { "Sun Through Blinds", "Vintage Poly pads", { { "lfoShape", squareShape }, { "lfoFollow", eighth }, { "modBase", 0.5f }, { "wmFreqA", 0 }, { "wmFreqB", 0 },
            { "wmFilter", 1 }, { "cutoff", 900 }, { "resonance", 0.25f }, { "envAmount", 0.1f }, { "loudAttack", 200 }, { "loudRelease", 1100 }, { "voicing", ten } } },
        { "Glowing Embers", "Vintage Poly pads", { { "pmB", 0.3f }, { "bLow", 1 }, { "bKeys", 0 }, { "pmFilter", 1 }, { "bLevel", 0 }, { "aPulse", 0.7f },
            { "cutoff", 800 }, { "resonance", 0.2f }, { "envAmount", 0.2f }, { "loudAttack", 600 }, { "loudRelease", 1800 }, { "voicing", ten }, { "width", 0.9f } } },
        { "Paper Lanterns", "Vintage Poly pads", { { "aSaw", 0 }, { "aPulse", 1 }, { "aWidth", 0.25f }, { "bSaw", 0 }, { "bTriangle", 1 }, { "bOctave", oneUp },
            { "cutoff", 1500 }, { "envAmount", 0.15f }, { "filterAttack", 700 }, { "loudAttack", 400 }, { "loudRelease", 2000 }, { "vintage", 0.7f } } },
        { "Suspended Fifths", "Vintage Poly pads", { { "bTune", 7 }, { "bLevel", 0.55f }, { "cutoff", 1000 }, { "envAmount", 0.2f }, { "filterAttack", 1200 },
            { "filterDecay", 3000 }, { "loudAttack", 500 }, { "loudRelease", 1700 }, { "voicing", ten }, { "width", 0.7f } } },
        { "Whale Watching", "Vintage Poly pads", { { "aOctave", oneDown }, { "bOctave", twoDown }, { "cutoff", 300 }, { "resonance", 0.45f }, { "envAmount", 0.35f },
            { "filterAttack", 2500 }, { "filterDecay", 4000 }, { "filterSustain", 0.2f }, { "loudAttack", 1500 }, { "loudRelease", 2600 } } },
        { "High Clouds", "Vintage Poly pads", { { "aOctave", oneUp }, { "bOctave", oneUp }, { "bTune", 0.14f }, { "cutoff", 3000 }, { "keyTrack", trackHalf },
            { "envAmount", 0 }, { "loudAttack", 900 }, { "loudRelease", 2600 }, { "vintage", 0.7f }, { "width", 1 }, { "voicing", ten } } },

        { "Prophet Of Doom", "Vintage Poly leads", { { "aSync", 1 }, { "aPulse", 0.5f }, { "bLevel", 0.2f }, { "pmEnv", 0.7f }, { "pmFreqA", 1 }, { "filterDecay", 1500 },
            { "filterSustain", 0.2f }, { "cutoff", 2500 }, { "resonance", 0.3f }, { "envAmount", 0.25f }, { "voicing", unison }, { "glide", 60 } } },
        { "Two Saw Solo", "Vintage Poly leads", { { "voicing", unison }, { "bTune", 0.1f }, { "cutoff", 1700 }, { "resonance", 0.25f }, { "envAmount", 0.35f },
            { "filterDecay", 600 }, { "glide", 40 }, { "loudRelease", 180 }, { "modBase", 0.05f } } },
        { "Reed Whisper", "Vintage Poly leads", { { "aSaw", 0 }, { "aPulse", 1 }, { "aWidth", 0.1f }, { "bLevel", 0 }, { "noise", 0.1f }, { "cutoff", 2200 },
            { "envAmount", 0.1f }, { "loudAttack", 45 }, { "loudRelease", 160 }, { "modBase", 0.12f }, { "lfoRate", 5.6f }, { "voicing", unison }, { "width", 0 } } },
        { "Octave Jumper", "Vintage Poly leads", { { "bOctave", oneUp }, { "bLevel", 0.5f }, { "bPulse", 1 }, { "bSaw", 0 }, { "cutoff", 2000 }, { "resonance", 0.15f },
            { "envAmount", 0.3f }, { "filterDecay", 300 }, { "filterSustain", 0.3f }, { "loudRelease", 140 } } },
        { "Lunar Theremin", "Vintage Poly leads", { { "aSaw", 0 }, { "bSaw", 0 }, { "bTriangle", 1 }, { "aLevel", 0 }, { "bLevel", 1 }, { "cutoff", 3000 },
            { "envAmount", 0 }, { "loudAttack", 80 }, { "loudRelease", 350 }, { "glide", 220 }, { "modBase", 0.2f }, { "lfoRate", 5.9f }, { "voicing", unison },
            { "width", 0 } } },
        { "Filter FM Lead", "Vintage Poly leads", { { "pmB", 0.45f }, { "pmFilter", 1 }, { "bOctave", oneUp }, { "bLevel", 0.3f }, { "cutoff", 1400 },
            { "resonance", 0.4f }, { "envAmount", 0.3f }, { "filterDecay", 500 }, { "loudRelease", 170 }, { "voicing", unison }, { "glide", 30 } } },
        { "Wheel Growl", "Vintage Poly leads", { { "lfoRate", 28 }, { "lfoAmount", 0.7f }, { "wmFreqA", 0 }, { "wmFreqB", 0 }, { "wmFilter", 1 }, { "cutoff", 1500 },
            { "resonance", 0.35f }, { "envAmount", 0.3f }, { "voicing", unison }, { "glide", 50 } } },
        { "Tin Soldier", "Vintage Poly leads", { { "aSync", 1 }, { "aTune", 5 }, { "bLevel", 0 }, { "aPulse", 1 }, { "aSaw", 0 }, { "aWidth", 0.3f }, { "cutoff", 4500 },
            { "envAmount", 0.1f }, { "loudDecay", 500 }, { "loudSustain", 0.6f }, { "loudRelease", 120 } } },
        { "Chasing Tails", "Vintage Poly leads", { { "aSync", 1 }, { "bLevel", 0 }, { "lfoRate", 0.25f }, { "modBase", 0.6f }, { "wmFreqB", 0 }, { "cutoff", 4000 },
            { "resonance", 0.2f }, { "envAmount", 0.1f }, { "loudRelease", 400 } } },

        { "Suitcase Memories", "Vintage Poly keys", { { "aSaw", 0 }, { "bSaw", 0 }, { "bTriangle", 1 }, { "aPulse", 0.5f }, { "aLevel", 0.35f }, { "bLevel", 0.9f },
            { "cutoff", 900 }, { "envAmount", 0.35f }, { "filterDecay", 400 }, { "filterSustain", 0.1f }, { "loudDecay", 2200 }, { "loudSustain", 0.1f },
            { "loudRelease", 280 }, { "touch", 0.7f } } },
        { "Toy Piano", "Vintage Poly keys", { { "aSaw", 0 }, { "bSaw", 0 }, { "bTriangle", 1 }, { "aLevel", 0 }, { "aOctave", oneUp }, { "bOctave", oneUp },
            { "pmB", 0.4f }, { "cutoff", 4000 }, { "envAmount", 0.4f }, { "filterDecay", 90 }, { "filterSustain", 0 }, { "loudDecay", 800 }, { "loudSustain", 0 },
            { "loudRelease", 250 }, { "touch", 0.6f }, { "bLevel", 1 } } },
        { "Harpsichord Hall", "Vintage Poly keys", { { "aSaw", 0 }, { "aPulse", 1 }, { "aWidth", 0.08f }, { "bSaw", 0 }, { "bPulse", 1 }, { "bWidth", 0.12f },
            { "bOctave", oneUp }, { "bLevel", 0.5f }, { "cutoff", 6000 }, { "envAmount", 0.2f }, { "filterDecay", 300 }, { "loudDecay", 1500 }, { "loudSustain", 0 },
            { "loudRelease", 120 }, { "touch", 0.1f } } },
        { "Church Organ", "Vintage Poly keys", { { "aSaw", 0 }, { "aPulse", 1 }, { "bSaw", 0 }, { "bPulse", 1 }, { "bOctave", twoUp }, { "bLevel", 0.5f },
            { "noise", 0.03f }, { "cutoff", 4500 }, { "envAmount", 0 }, { "loudAttack", 25 }, { "loudRelease", 200 }, { "touch", 0 }, { "vintage", 0.15f }, { "aWidth", 0.3f } } },
        { "Dulcimer", "Vintage Poly keys", { { "aSaw", 1 }, { "bTriangle", 1 }, { "bSaw", 0 }, { "bOctave", oneUp }, { "cutoff", 1200 }, { "resonance", 0.2f },
            { "envAmount", 0.5f }, { "filterDecay", 180 }, { "filterSustain", 0 }, { "loudDecay", 900 }, { "loudSustain", 0 }, { "loudRelease", 700 }, { "touch", 0.6f },
            { "width", 0.7f } } },
        { "Icicle Keys", "Vintage Poly keys", { { "aSaw", 0 }, { "aLevel", 0.7f }, { "bSaw", 0 }, { "bTriangle", 1 }, { "aPulse", 1 }, { "bLevel", 0 }, { "pmB", 0.5f },
            { "pmFreqA", 1 }, { "bTune", 7 }, { "bOctave", twoUp }, { "cutoff", 4500 }, { "envAmount", 0.1f }, { "loudDecay", 1300 }, { "loudSustain", 0 },
            { "loudRelease", 1100 }, { "touch", 0.5f } } },
        { "Kitchen Clav", "Vintage Poly keys", { { "aSaw", 0 }, { "aPulse", 1 }, { "aWidth", 0.2f }, { "bLevel", 0 }, { "cutoff", 800 }, { "resonance", 0.5f },
            { "envAmount", 0.5f }, { "filterDecay", 140 }, { "filterSustain", 0.1f }, { "loudDecay", 700 }, { "loudSustain", 0.1f }, { "loudRelease", 60 },
            { "touch", 0.7f } } },
        { "Reedy Harmonium", "Vintage Poly keys", { { "aSaw", 0 }, { "aPulse", 1 }, { "aWidth", 0.15f }, { "bPulse", 1 }, { "bSaw", 0 }, { "bWidth", 0.3f },
            { "bOctave", oneDown }, { "cutoff", 1500 }, { "resonance", 0.15f }, { "envAmount", 0 }, { "loudAttack", 60 }, { "loudRelease", 110 }, { "touch", 0.1f } } },
        { "Felt Hammer", "Vintage Poly keys", { { "aSaw", 0 }, { "aPulse", 0.8f }, { "aLevel", 0.5f }, { "bSaw", 0.5f }, { "bTriangle", 1 }, { "cutoff", 350 },
            { "envAmount", 0.45f }, { "filterDecay", 700 }, { "filterSustain", 0 }, { "loudDecay", 2600 }, { "loudSustain", 0 }, { "loudRelease", 300 }, { "touch", 0.8f },
            { "keyTrack", trackFull } } },
        { "Resonant Rain", "Vintage Poly keys", { { "cutoff", 500 }, { "resonance", 0.8f }, { "envAmount", 0.5f }, { "filterDecay", 120 }, { "filterSustain", 0 },
            { "loudDecay", 700 }, { "loudSustain", 0 }, { "loudRelease", 700 }, { "width", 1 }, { "vintage", 0.7f }, { "touch", 0.5f } } },
        { "Late Night Chords", "Vintage Poly keys", { { "aPulse", 1 }, { "aSaw", 0 }, { "bTune", 0.05f }, { "cutoff", 700 }, { "resonance", 0.12f },
            { "envAmount", 0.25f }, { "filterDecay", 1000 }, { "filterSustain", 0.2f }, { "loudDecay", 1800 }, { "loudSustain", 0.5f }, { "loudRelease", 260 },
            { "touch", 0.5f } } },
        { "Koto Pluck", "Vintage Poly keys", { { "aSync", 1 }, { "aTune", 7 }, { "bLevel", 0.4f }, { "pmEnv", 0.25f }, { "pmFreqA", 1 }, { "filterDecay", 150 },
            { "filterSustain", 0 }, { "cutoff", 1800 }, { "envAmount", 0.3f }, { "loudDecay", 800 }, { "loudSustain", 0 }, { "loudRelease", 400 }, { "touch", 0.6f } } },

        { "Five String", "Vintage Poly basses", { { "aOctave", oneDown }, { "bOctave", oneDown }, { "bPulse", 1 }, { "bSaw", 0 }, { "cutoff", 350 }, { "resonance", 0.1f },
            { "envAmount", 0.35f }, { "filterDecay", 350 }, { "filterSustain", 0.25f }, { "loudDecay", 1200 }, { "loudSustain", 0.6f }, { "loudRelease", 80 },
            { "voicing", unison }, { "width", 0 } } },
        { "Triangle Sub", "Vintage Poly basses", { { "aLevel", 0 }, { "bLevel", 1 }, { "bSaw", 0 }, { "bTriangle", 1 }, { "bOctave", oneDown }, { "cutoff", 900 },
            { "envAmount", 0 }, { "loudRelease", 90 }, { "voicing", unison }, { "width", 0 }, { "vintage", 0.1f } } },
        { "Seventies Synth Bass", "Vintage Poly basses", { { "aOctave", oneDown }, { "bOctave", twoDown }, { "bTune", 0.06f }, { "cutoff", 280 }, { "resonance", 0.3f },
            { "envAmount", 0.45f }, { "filterDecay", 280 }, { "filterSustain", 0.1f }, { "loudDecay", 800 }, { "loudSustain", 0.6f }, { "loudRelease", 70 },
            { "voicing", unison }, { "width", 0.1f } } },
        { "Clicky Bass", "Vintage Poly basses", { { "aSaw", 0 }, { "aPulse", 1 }, { "aOctave", oneDown }, { "bOctave", oneDown }, { "noise", 0.1f }, { "cutoff", 160 },
            { "resonance", 0.2f }, { "envAmount", 0.65f }, { "filterDecay", 45 }, { "filterSustain", 0.1f }, { "loudDecay", 500 }, { "loudSustain", 0.4f },
            { "loudRelease", 50 }, { "width", 0 } } },
        { "Poly Mod Bass", "Vintage Poly basses", { { "aOctave", oneDown }, { "bOctave", oneDown }, { "bTriangle", 1 }, { "bSaw", 0 }, { "pmB", 0.4f }, { "pmEnv", 0.2f },
            { "pmFilter", 1 }, { "pmFreqA", 0 }, { "cutoff", 300 }, { "resonance", 0.25f }, { "envAmount", 0.35f }, { "filterDecay", 400 }, { "filterSustain", 0.2f },
            { "loudRelease", 90 }, { "voicing", unison } } },
        { "Big Slide", "Vintage Poly basses", { { "aOctave", oneDown }, { "bOctave", oneDown }, { "bTune", 0.13f }, { "voicing", unison }, { "glide", 150 },
            { "cutoff", 600 }, { "resonance", 0.15f }, { "envAmount", 0.2f }, { "loudRelease", 150 }, { "width", 0.4f } } },
        { "Hollow Pipe Bass", "Vintage Poly basses", { { "aSaw", 0 }, { "aPulse", 1 }, { "aOctave", oneDown }, { "bLevel", 0 }, { "cutoff", 500 }, { "resonance", 0.35f },
            { "envAmount", 0.15f }, { "filterDecay", 200 }, { "loudAttack", 10 }, { "loudRelease", 90 }, { "voicing", unison }, { "width", 0 } } },

        { "Geiger Counter", "Vintage Poly effects", { { "aLevel", 0 }, { "bLevel", 0 }, { "noise", 1 }, { "lfoShape", squareShape }, { "lfoNoise", 0.7f },
            { "lfoRate", 11 }, { "modBase", 0.8f }, { "wmFreqA", 0 }, { "wmFreqB", 0 }, { "wmFilter", 1 }, { "cutoff", 3000 }, { "resonance", 0.4f }, { "envAmount", 0 },
            { "loudRelease", 80 } } },
        { "Falling Elevator", "Vintage Poly effects", { { "pmEnv", 1 }, { "pmFreqA", 1 }, { "bLevel", 0.4f }, { "filterAttack", 1 }, { "filterDecay", 4000 },
            { "filterSustain", 0 }, { "cutoff", 1500 }, { "envAmount", 0.3f }, { "loudDecay", 5000 }, { "loudSustain", 0.2f }, { "loudRelease", 1500 } } },
        { "Haunted Radio", "Vintage Poly effects", { { "bLow", 1 }, { "bKeys", 0 }, { "bLevel", 0 }, { "bOctave", twoUp }, { "pmB", 0.7f }, { "pmFreqA", 1 },
            { "pmWidthA", 1 }, { "aSaw", 0 }, { "aPulse", 1 }, { "cutoff", 2000 }, { "resonance", 0.4f }, { "envAmount", 0 }, { "loudAttack", 150 }, { "loudRelease", 600 } } },
        { "Broken Bells", "Vintage Poly effects", { { "aSaw", 0 }, { "aPulse", 1 }, { "bLevel", 0 }, { "bSaw", 0 }, { "bTriangle", 1 }, { "pmB", 0.9f }, { "pmFreqA", 1 },
            { "bTune", 6.3f }, { "bOctave", oneUp }, { "cutoff", 3500 }, { "envAmount", 0.1f }, { "loudDecay", 2200 }, { "loudSustain", 0 }, { "loudRelease", 1900 } } },
        { "Rising Panic", "Vintage Poly effects", { { "lfoShape", sawShape }, { "lfoRate", 2.5f }, { "modBase", 0.9f }, { "lfoAmount", 0.6f }, { "cutoff", 1800 },
            { "resonance", 0.3f }, { "envAmount", 0.3f }, { "filterAttack", 4000 }, { "loudAttack", 300 }, { "loudRelease", 400 } } },
        { "Underwater Engine", "Vintage Poly effects", { { "aOctave", twoDown }, { "bOctave", twoDown }, { "bTune", 0.5f }, { "noise", 0.3f }, { "lfoRate", 7 },
            { "modBase", 0.6f }, { "wmFreqA", 0 }, { "wmFreqB", 0 }, { "wmFilter", 1 }, { "cutoff", 300 }, { "resonance", 0.35f }, { "envAmount", 0 },
            { "loudAttack", 300 }, { "loudRelease", 900 } } },
        { "Sonar", "Vintage Poly effects", { { "aLevel", 0 }, { "bLevel", 1 }, { "bSaw", 0 }, { "bTriangle", 1 }, { "bOctave", oneUp }, { "cutoff", 1000 },
            { "resonance", 0.85f }, { "envAmount", 0.15f }, { "filterDecay", 40 }, { "loudDecay", 900 }, { "loudSustain", 0 }, { "loudRelease", 1200 } } },

        { "Frozen Fingers", "Vintage Poly keys", { { "aSaw", 0 }, { "aPulse", 1 }, { "aWidth", 0.35f }, { "bSaw", 0 }, { "bTriangle", 1 }, { "bOctave", twoUp },
            { "bLevel", 0.25f }, { "cutoff", 2000 }, { "resonance", 0.55f }, { "envAmount", 0.15f }, { "filterDecay", 600 }, { "loudDecay", 1600 },
            { "loudSustain", 0.2f }, { "loudRelease", 1200 }, { "touch", 0.4f } } },
        { "Cheap Keyboard", "Vintage Poly keys", { { "aSaw", 0 }, { "aPulse", 1 }, { "aWidth", 0.5f }, { "bLevel", 0 }, { "keyTrack", trackFull }, { "cutoff", 3000 },
            { "envAmount", 0 }, { "loudDecay", 1000 }, { "loudSustain", 0.3f }, { "loudRelease", 100 }, { "touch", 0 }, { "vintage", 0 }, { "width", 0 } } },

        { "Drifting Apart", "Vintage Poly pads", { { "bTune", 0.2f }, { "vintage", 1 }, { "width", 1 }, { "voicing", ten }, { "cutoff", 1300 }, { "envAmount", 0.05f },
            { "loudAttack", 650 }, { "loudRelease", 2200 } } },
        { "Shifting Glass", "Vintage Poly pads", { { "aSync", 1 }, { "bLevel", 0.2f }, { "lfoRate", 0.12f }, { "modBase", 0.45f }, { "wmFreqB", 0 }, { "cutoff", 1700 },
            { "resonance", 0.1f }, { "envAmount", 0.1f }, { "filterAttack", 800 }, { "loudAttack", 800 }, { "loudRelease", 2400 }, { "voicing", ten }, { "width", 0.9f } } },
        { "Humming Wires", "Vintage Poly pads", { { "aSaw", 0 }, { "aPulse", 1 }, { "aWidth", 0.4f }, { "bPulse", 1 }, { "bSaw", 0 }, { "bTune", 0.05f },
            { "bOctave", oneDown }, { "resonance", 0.7f }, { "cutoff", 550 }, { "envAmount", 0 }, { "keyTrack", trackFull }, { "loudAttack", 400 },
            { "loudRelease", 1300 }, { "noise", 0.05f } } },
    };
    return sounds;
}

} // namespace ek
