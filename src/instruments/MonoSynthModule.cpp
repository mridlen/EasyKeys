#include "MonoSynthModule.h"
#include <complex>
#include <numeric>

namespace ek
{

MonoSynthModule::MonoSynthModule() : Module ({ "mono", "Mono Synth", "One bright oscillator with a sub, for basses, leads and zaps", 0xff6ec6ff, true })
{
    octave = &add (Param::choice ("octave", "Octave", { "2 down", "1 down", "Same", "1 up", "2 up" }, 2));
    tune = &add (Param::linear ("tune", "Tune", -12.0f, 12.0f, 0.0f, "st", 2));
    pulseWidth = &add (Param::percent ("pulseWidth", "Pulse width", 0.0f));
    pwmBy = &add (Param::choice ("pwmBy", "Pulse width moved by", { "The knob", "The LFO", "The envelope" }, 0));
    sawLevel = &add (Param::percent ("saw", "Saw", 1.0f));
    pulseLevel = &add (Param::percent ("pulse", "Pulse", 0.0f));
    subLevel = &add (Param::percent ("sub", "Sub", 0.0f));
    subType = &add (Param::choice ("subType", "Sub", { "1 octave down", "2 octaves down", "2 down, narrow" }, 0));
    noiseLevel = &add (Param::percent ("noise", "Noise", 0.0f));

    cutoff = &add (Param::logarithmic ("cutoff", "Cutoff", 30.0f, 16000.0f, 2500.0f, "Hz"));
    resonance = &add (Param::percent ("resonance", "Resonance", 0.15f));
    envelope = &add (Param::percent ("envelope", "Envelope", 0.3f));
    lfoFilter = &add (Param::percent ("lfoFilter", "LFO to filter", 0.0f));
    keyFollow = &add (Param::percent ("keyFollow", "Key follow", 0.5f));

    adsr[0] = &add (Param::logarithmic ("attack", "Attack", 1.0f, 5000.0f, 2.0f, "ms"));
    adsr[1] = &add (Param::logarithmic ("decay", "Decay", 5.0f, 10000.0f, 400.0f, "ms"));
    adsr[2] = &add (Param::percent ("sustain", "Sustain", 0.6f));
    adsr[3] = &add (Param::logarithmic ("release", "Release", 5.0f, 10000.0f, 150.0f, "ms"));
    trigger = &add (Param::choice ("trigger", "Envelope starts", { "On new notes", "On every key", "With the LFO" }, 0));
    loudBy = &add (Param::choice ("loudBy", "Loudness follows", { "The envelope", "The key" }, 0));
    touch = &add (Param::percent ("touch", "Touch", 0.2f));
    volume = &add (Param::linear ("volume", "Volume", -24.0f, 12.0f, 0.0f, "dB", 1));

    lfoShape = &add (Param::choice ("lfoShape", "LFO shape", { "Triangle", "Square", "Random", "Noise" }, 0));
    lfoRate = &add (Param::logarithmic ("lfoRate", "LFO speed", 0.1f, 30.0f, 5.0f, "Hz"));
    lfoFollow = &add (Param::choice ("lfoFollow", "LFO follows tempo", { "Off", "1/1", "1/2", "1/4", "1/4 triplet", "1/8", "1/8 triplet", "1/16", "1/16 triplet" }, 0));
    lfoPitch = &add (Param::percent ("lfoPitch", "To pitch", 0.15f));
    modBase = &add (Param::percent ("modBase", "Without wheel", 0.0f));
    glideMode = &add (Param::choice ("glideMode", "Glide", { "Off", "On", "Only joined notes" }, 0));
    glideTime = &add (Param::logarithmic ("glideTime", "Glide time", 5.0f, 2000.0f, 120.0f, "ms"));
    bendRange = &add (Param::linear ("bendRange", "Bend range", 0.0f, 12.0f, 2.0f, "st", 0));
    bendFilter = &add (Param::percent ("bendFilter", "Bend to filter", 0.0f));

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

std::vector<Page> MonoSynthModule::panel()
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
    Graph contour;
    contour.type = Graph::Type::envelope;
    contour.adsr = { "attack", "decay", "sustain", "release" };
    contour.watched = contour.adsr;
    return {
        { "Sound", {
            { { "Oscillator", 0.8f, { { { "octave", "" } }, { { "pwmBy", "Width by" } }, { { "tune", "Tune" }, { "pulseWidth", "Pulse width" } } } },
              { "Mixer", 1.1f, { { { "subType", "" } }, {}, { { "saw", "Saw" }, { "pulse", "Pulse" }, { "sub", "Sub" }, { "noise", "Noise" } } } },
              { "Filter", 1.5f, { { { "cutoff", "Cutoff" }, { "resonance", "Resonance" }, { "envelope", "Envelope" }, { "lfoFilter", "LFO" }, { "keyFollow", "Key follow" } } }, filter } },
            { { "Envelope", 1.0f, { { { "attack", "Attack" }, { "decay", "Decay" }, { "sustain", "Sustain" }, { "release", "Release" } } }, contour },
              { "Envelope and loudness", 1.25f, { { { "trigger", "Starts" }, { "loudBy", "Loudness" } }, { { "touch", "Touch" }, { "volume", "Volume" } } } } } } },
        { "Movement", {
            { { "LFO: the mod wheel brings it in, or it is always there", 1.0f,
                { { { "lfoShape", "" }, { "lfoFollow", "Tempo" } }, { { "lfoRate", "Speed" }, { "lfoPitch", "To pitch" }, { "modBase", "Without wheel" } } } } },
            { { "Glide and bend", 1.0f, { { { "glideMode", "" } }, { { "glideTime", "Glide time" }, { "bendRange", "Bend range" }, { "bendFilter", "Bend to filter" } } } } } } }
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

float MonoSynthModule::random()
{
    seed = seed * 1664525u + 1013904223u;
    return (float) (juce::int32) seed * 4.6566129e-10f;
}

double MonoSynthModule::lfoBeats() const
{
    static constexpr double beats[] { 0.0, 4.0, 2.0, 1.0, 2.0 / 3.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0 };
    return beats[juce::jlimit (0, 8, lfoFollow->choiceIndex())];
}

//==============================================================================
void MonoSynthModule::prepareToPlay (double sr, int)
{
    rate = 2.0f * (float) sr;
    bend = wheel = 0.0f;
    pedal = false;
    fresh = true;
    reset();
}

void MonoSynthModule::reset()
{
    numHeld = 0;
    gate = sounding = rising = false;
    env = gateLevel = 0.0f;
    stages.fill (0.0f);
    history.fill (0.0f);
    dc = dcOut = 0.0f;
    quiet = 1 << 20;
}

void MonoSynthModule::toNewest (bool pressed)
{
    if (numHeld == 0) { gate = false; return; }
    const auto& newest = held[(size_t) numHeld - 1];
    const auto joined = numHeld > 1 && gate;
    const auto mode = glideMode->choiceIndex();
    goal = (float) newest.key;
    if (pressed)
    {
        const auto glides = sounding && (mode == glideOn || (mode == glideLegato && joined));
        if (! glides) note = goal;
        if (! joined || trigger->choiceIndex() == everyKey)
        {
            rising = true;
            velocity = (float) newest.velocity / 127.0f;
        }
        gate = sounding = true;
    }
    else if (mode == glideOff) note = goal; // back to a key still held
}

void MonoSynthModule::handle (const juce::MidiMessage& m)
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
        toNewest (true);
    }
    else if (m.isNoteOff())
    {
        if (pedal) { for (auto& h : held) if (h.key == m.getNoteNumber()) h.down = false; return; }
        drop ([&] (const Held& h) { return h.key == m.getNoteNumber(); });
        toNewest (false);
    }
    else if (m.isSustainPedalOn()) pedal = true;
    else if (m.isSustainPedalOff())
    {
        pedal = false;
        drop ([] (const Held& h) { return ! h.down; });
        toNewest (false);
    }
    else if (m.isPitchWheel())         bend = (float) (m.getPitchWheelValue() - 8192) / 8192.0f;
    else if (m.isControllerOfType (1)) wheel = (float) m.getControllerValue() / 127.0f;
    else if (m.isAllNotesOff())        { numHeld = 0; gate = false; }
    else if (m.isAllSoundOff())        { pedal = false; reset(); }
}

void MonoSynthModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const auto total = buffer.getNumSamples();
    float* out[] { buffer.getWritePointer (0), buffer.getWritePointer (1) };

    enum { cutoffAt, resonanceAt, envelopeAt, lfoFilterAt, followAt, sawAt, pulseAt, subAt, noiseAt, widthAt, tuneAt, pitchAt };
    const std::array<float, 12> set { std::log2 (cutoff->natural()), resonance->get(), envelope->get(), lfoFilter->get(), keyFollow->get(),
                                      sawLevel->get(), pulseLevel->get(), subLevel->get(), noiseLevel->get(), pulseWidth->get(),
                                      tune->natural() + 12.0f * (float) (octave->choiceIndex() - 2), lfoPitch->get() * lfoPitch->get() * 12.0f };
    if (std::exchange (fresh, false)) now = set;

    const auto pi = juce::MathConstants<float>::pi;
    const auto stepOf = [this] (float ms) { return 1.0f - std::exp (-1.0f / (ms * 0.001f * rate)); };
    const auto knob = stepOf (12.0f);
    const auto slide = stepOf (glideTime->natural() / 3.0f);
    const auto attack = stepOf (adsr[0]->natural() / 1.466f), decay = stepOf (adsr[1]->natural() / 3.0f);
    const auto sustain = adsr[2]->get(), release = stepOf (adsr[3]->natural() / 4.6f);
    const auto click = stepOf (1.5f);
    const auto byKey = loudBy->choiceIndex() == 1, lfoStarts = trigger->choiceIndex() == byLfo;
    const auto pwm = pwmBy->choiceIndex(), kind = subType->choiceIndex(), lfoKind = lfoShape->choiceIndex();
    const auto touchNow = touch->get(), range = bendRange->natural(), bendToFilter = bendFilter->get() * 2.0f;
    const auto gain = 0.4f * juce::Decibels::decibelsToGain (volume->natural());
    const auto blockDc = 1.0f - std::exp (-2.0f * pi * 10.0f / rate);
    const auto lfoEase = stepOf (1.5f);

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

        if (sounding && ! gate && env < 1.0e-5f && gateLevel < 1.0e-5f) { sounding = false; stages.fill (0.0f); }
        quiet = sounding ? 0 : quiet + 1;
        if (quiet > taps && std::abs (dcOut) < 1.0e-6f)
        {
            dc = dcOut = 0.0f;
            out[0][i] = out[1][i] = 0.0f;
            continue;
        }
        for (size_t k = 0; k < now.size(); ++k) now[k] += (set[k] - now[k]) * knob;
        const auto k = feedbackOf (now[resonanceAt]);
        const auto amount = juce::jmin (1.0f, modBase->get() + wheel);

        float sum[2] {};
        for (int twice = 0; twice < 2; ++twice)
        {
            const auto before = lfoTurn;
            lfoTurn += lfoStep;
            if (locked)
            {
                auto off = std::fmod ((beat + (i + 0.5 * twice) * 2.0 * beatStep) / beats, 1.0) - lfoTurn;
                off -= std::round (off);
                lfoTurn += off * 0.001;
            }
            lfoTurn -= std::floor (lfoTurn);
            if (lfoTurn < before - 0.5)
            {
                lfoHeld = random(); // a new step for random, once a turn
                if (lfoStarts && gate) rising = true; // and the envelope again, for trills
            }
            const auto t = (float) lfoTurn;
            const auto lfoRaw = lfoKind == 0 ? 1.0f - 4.0f * std::abs (t - 0.5f) : lfoKind == 1 ? (t < 0.5f ? 1.0f : -1.0f) : lfoKind == 2 ? lfoHeld : random();
            lfoSmooth += (lfoRaw - lfoSmooth) * (lfoKind == 3 ? 1.0f : lfoEase);

            note += (goal - note) * slide;
            struck += (velocity - struck) * click;
            if (! gate)  { rising = false; env -= env * release; }
            else if (rising)
            {
                env += (1.3f - env) * attack;
                if (env >= 1.0f) { env = 1.0f; rising = false; }
            }
            else env += (sustain - env) * decay;
            gateLevel += ((gate ? 1.0f : 0.0f) - gateLevel) * click;

            const auto pitch = note + now[tuneAt] + bend * range + amount * lfoSmooth * now[pitchAt];
            const auto hz = 440.0f * std::exp2 ((pitch - 69.0f) / 12.0f);
            const auto step = juce::jlimit (1.0e-7f, 0.25f, hz / rate);
            phase += step;
            if (phase >= 1.0f) phase -= 1.0f;
            half += 0.5f * step;
            if (half >= 1.0f) half -= 1.0f;
            quarter += 0.25f * step;
            if (quarter >= 1.0f) quarter -= 1.0f;

            const auto by = pwm == 0 ? 1.0f : pwm == 1 ? 0.5f + 0.5f * lfoSmooth : juce::jmin (1.0f, env);
            const auto width = 0.5f - 0.45f * now[widthAt] * by;
            const auto subWave = kind == 0 ? pulse (half, 0.5f, 0.5f * step) : pulse (quarter, kind == 1 ? 0.5f : 0.25f, 0.25f * step);
            const auto x = saw (phase, step) * now[sawAt] + pulse (phase, width, step) * now[pulseAt] + subWave * now[subAt] + random() * now[noiseAt] * 0.7f;

            // Four poles, solved together so that resonance stays in tune however high it is turned
            const auto strength = 1.0f - touchNow * (1.0f - struck);
            const auto octaves = now[cutoffAt] + now[envelopeAt] * env * 7.0f * strength + now[lfoFilterAt] * lfoSmooth * 3.0f
                               + now[followAt] * (pitch - 60.0f) / 12.0f + bend * bendToFilter;
            const auto g = std::tan (pi * juce::jlimit (20.0f, 0.2f * rate, std::exp2 (octaves)) / rate);
            const auto G = g / (1.0f + g);
            const auto S = (G * G * G * stages[0] + G * G * stages[1] + G * stages[2] + stages[3]) / (1.0f + g);
            const auto u = std::tanh ((0.5f * (1.0f + 0.5f * k) * x - k * S) / (1.0f + k * G * G * G * G));
            auto y = u;
            for (auto& st : stages)
            {
                const auto v = G * (y - st);
                y = v + st;
                st = y + v;
            }
            sum[twice] = y * (byKey ? gateLevel : juce::jmin (1.0f, env)) * strength;
        }
        at = (at + 2) & 63;
        history[(size_t) ((at - 1) & 63)] = sum[0];
        history[(size_t) at] = sum[1];
        float filtered = 0.0f;
        for (int tap = 0; tap < taps; ++tap) filtered += kernel[(size_t) tap] * history[(size_t) ((at - tap) & 63)];
        dc += (filtered - dc) * blockDc;
        dcOut = filtered - dc;
        out[0][i] = out[1][i] = dcOut * gain;
    }
    for (; event != midi.end(); ++event) handle ((*event).getMessage());
}

//==============================================================================
const std::vector<MonoSynthSound>& monoSynthSounds()
{
    enum { twoDown, oneDown, same, oneUp, twoUp };
    enum { byKnob, byLfo, byEnvelope };
    enum { subOne, subTwo, subNarrow };
    enum { newNotes, everyKey, withLfo };
    enum { tri, sq, rnd, noise };
    enum { off, whole, half, quarter, quarterT, eighth, eighthT, sixteenth, sixteenthT };
    enum { glideOff, glideOn, glideJoined };
    static const std::vector<MonoSynthSound> sounds {
        // Basses
        { "Classic Mono Bass", "Mono Synth basses", { { "octave", oneDown }, { "saw", 0.8f }, { "sub", 0.7f }, { "cutoff", 400 }, { "resonance", 0.25f }, { "envelope", 0.4f },
            { "decay", 300 }, { "sustain", 0.4f }, { "release", 60 }, { "keyFollow", 0.3f } } },
        { "Sub Pulse Bass", "Mono Synth basses", { { "octave", oneDown }, { "saw", 0 }, { "pulse", 0.8f }, { "pulseWidth", 0.4f }, { "sub", 0.9f }, { "subType", subTwo },
            { "cutoff", 300 }, { "envelope", 0.35f }, { "decay", 250 }, { "sustain", 0.3f }, { "release", 50 }, { "volume", 2 } } },
        { "Rubber Bass", "Mono Synth basses", { { "octave", oneDown }, { "saw", 0 }, { "pulse", 1 }, { "pulseWidth", 0.25f }, { "sub", 0.5f }, { "cutoff", 220 }, { "resonance", 0.5f },
            { "envelope", 0.5f }, { "decay", 220 }, { "sustain", 0.2f }, { "release", 80 }, { "glideMode", glideJoined }, { "glideTime", 60 }, { "volume", 2 } } },
        { "Synth Pop Bass", "Mono Synth basses", { { "octave", oneDown }, { "saw", 1 }, { "sub", 0.4f }, { "cutoff", 650 }, { "resonance", 0.35f }, { "envelope", 0.45f },
            { "decay", 180 }, { "sustain", 0.25f }, { "release", 40 }, { "trigger", everyKey } } },
        { "Deep Narrow Sub", "Mono Synth basses", { { "octave", oneDown }, { "saw", 0.3f }, { "sub", 1 }, { "subType", subNarrow }, { "cutoff", 260 }, { "envelope", 0.2f },
            { "sustain", 0.8f }, { "release", 70 }, { "volume", 2 } } },
        { "Gliding Bass", "Mono Synth basses", { { "octave", oneDown }, { "saw", 1 }, { "sub", 0.6f }, { "cutoff", 500 }, { "resonance", 0.4f }, { "envelope", 0.3f },
            { "decay", 500 }, { "sustain", 0.5f }, { "glideMode", glideOn }, { "glideTime", 90 } } },

        // Leads
        { "Bright Mono Lead", "Mono Synth leads", { { "saw", 1 }, { "pulse", 0.4f }, { "pulseWidth", 0.3f }, { "cutoff", 3000 }, { "resonance", 0.2f }, { "envelope", 0.25f },
            { "sustain", 0.7f }, { "release", 200 }, { "glideMode", glideJoined }, { "glideTime", 70 }, { "lfoPitch", 0.2f }, { "volume", -2 } } },
        { "Square Lead", "Mono Synth leads", { { "saw", 0 }, { "pulse", 1 }, { "cutoff", 2200 }, { "resonance", 0.15f }, { "envelope", 0.2f }, { "sustain", 0.8f },
            { "release", 180 }, { "lfoPitch", 0.2f }, { "volume", -1 } } },
        { "Moving Pulse Lead", "Mono Synth leads", { { "saw", 0 }, { "pulse", 1 }, { "pulseWidth", 0.8f }, { "pwmBy", byLfo }, { "lfoRate", 0.8f }, { "lfoPitch", 0 },
            { "cutoff", 2600 }, { "envelope", 0.2f }, { "sustain", 0.8f }, { "release", 250 }, { "volume", -1 } } },
        { "Whistle Lead", "Mono Synth leads", { { "octave", oneUp }, { "saw", 0.3f }, { "cutoff", 700 }, { "resonance", 0.85f }, { "envelope", 0.15f }, { "keyFollow", 1 },
            { "sustain", 0.9f }, { "release", 250 }, { "glideMode", glideJoined }, { "glideTime", 110 }, { "lfoPitch", 0.25f }, { "volume", 2 } } },
        { "Sweeping Lead", "Mono Synth leads", { { "saw", 1 }, { "pulse", 0.5f }, { "cutoff", 900 }, { "resonance", 0.6f }, { "envelope", 0.55f }, { "decay", 900 },
            { "sustain", 0.3f }, { "release", 200 }, { "volume", -2 } } },
        { "Soft Glide Lead", "Mono Synth leads", { { "saw", 0.6f }, { "pulse", 0.4f }, { "pulseWidth", 0.2f }, { "cutoff", 1400 }, { "envelope", 0.15f }, { "attack", 25 },
            { "sustain", 0.85f }, { "release", 350 }, { "glideMode", glideOn }, { "glideTime", 180 }, { "lfoPitch", 0.2f }, { "lfoRate", 5.5f } } },

        // Plucks and sequences
        { "Blip", "Mono Synth plucks", { { "saw", 0 }, { "pulse", 1 }, { "pulseWidth", 0.5f }, { "cutoff", 600 }, { "resonance", 0.3f }, { "envelope", 0.6f }, { "decay", 140 },
            { "sustain", 0 }, { "release", 120 }, { "trigger", everyKey }, { "volume", 4 } } },
        { "Bubbling Sequence", "Mono Synth plucks", { { "saw", 1 }, { "cutoff", 300 }, { "resonance", 0.7f }, { "envelope", 0.6f }, { "decay", 200 }, { "sustain", 0 },
            { "release", 150 }, { "trigger", everyKey }, { "volume", 4 } } },
        { "Pulse Pluck", "Mono Synth plucks", { { "saw", 0 }, { "pulse", 1 }, { "pulseWidth", 0.7f }, { "pwmBy", byEnvelope }, { "cutoff", 900 }, { "envelope", 0.4f },
            { "decay", 350 }, { "sustain", 0 }, { "release", 250 }, { "trigger", everyKey }, { "volume", 3 } } },
        { "Trill Gate", "Mono Synth plucks", { { "saw", 1 }, { "sub", 0.3f }, { "cutoff", 500 }, { "resonance", 0.4f }, { "envelope", 0.5f }, { "decay", 120 }, { "sustain", 0 },
            { "release", 100 }, { "trigger", withLfo }, { "lfoShape", sq }, { "lfoFollow", sixteenth }, { "lfoPitch", 0 }, { "volume", 4 } } },

        // Effects
        { "Laser Zap", "Mono Synth effects", { { "octave", oneUp }, { "saw", 0 }, { "pulse", 1 }, { "cutoff", 2000 }, { "resonance", 0.6f }, { "envelope", 0.6f }, { "decay", 150 },
            { "sustain", 0 }, { "release", 150 }, { "glideMode", glideOn }, { "glideTime", 400 }, { "volume", -2 } } },
        { "Random Burble", "Mono Synth effects", { { "saw", 1 }, { "cutoff", 600 }, { "resonance", 0.75f }, { "lfoFilter", 0.5f }, { "lfoShape", rnd }, { "lfoFollow", sixteenth },
            { "lfoPitch", 0 }, { "sustain", 0.9f }, { "release", 300 } } },
        { "Wind Noise", "Mono Synth effects", { { "saw", 0 }, { "noise", 1 }, { "cutoff", 1200 }, { "resonance", 0.7f }, { "keyFollow", 1 }, { "attack", 400 }, { "sustain", 1 },
            { "release", 1200 }, { "lfoFilter", 0.25f }, { "lfoRate", 0.3f }, { "lfoPitch", 0 }, { "modBase", 1 }, { "volume", 2 } } },
        { "Snare Burst", "Mono Synth effects", { { "saw", 0 }, { "pulse", 0.5f }, { "noise", 1 }, { "cutoff", 3000 }, { "resonance", 0.2f }, { "envelope", 0.3f }, { "decay", 160 },
            { "sustain", 0 }, { "release", 160 }, { "trigger", everyKey }, { "keyFollow", 0 }, { "volume", 3 } } },

        // More of each
        { "Snappy Bass", "Mono Synth basses", { { "octave", oneDown }, { "saw", 0.9f }, { "sub", 0.5f }, { "cutoff", 250 }, { "resonance", 0.3f }, { "envelope", 0.65f }, { "decay", 130 }, { "sustain", 0.1f }, { "release", 60 }, { "trigger", everyKey }, { "volume", 5 } } },
        { "Hollow Bass", "Mono Synth basses", { { "octave", oneDown }, { "saw", 0 }, { "pulse", 1 }, { "sub", 0.3f }, { "cutoff", 700 }, { "envelope", 0.15f }, { "sustain", 0.7f }, { "release", 70 }, { "keyFollow", 0.4f }, { "volume", 1 } } },
        { "Growl Bass", "Mono Synth basses", { { "octave", oneDown }, { "saw", 1 }, { "sub", 0.6f }, { "cutoff", 350 }, { "resonance", 0.45f }, { "envelope", 0.3f }, { "lfoFilter", 0.35f }, { "lfoShape", tri }, { "lfoRate", 24 }, { "lfoPitch", 0 },
            { "sustain", 0.7f }, { "release", 80 }, { "volume", 1 } } },
        { "Acid Cousin", "Mono Synth basses", { { "octave", oneDown }, { "saw", 1 }, { "cutoff", 280 }, { "resonance", 0.78f }, { "envelope", 0.5f }, { "decay", 260 }, { "sustain", 0.15f }, { "release", 60 }, { "glideMode", glideJoined }, { "glideTime", 70 }, { "volume", 3 } } },
        { "Moving Sub Bass", "Mono Synth basses", { { "octave", oneDown }, { "saw", 0 }, { "pulse", 0.9f }, { "pulseWidth", 0.7f }, { "pwmBy", byLfo }, { "lfoRate", 0.5f }, { "lfoPitch", 0 }, { "sub", 0.8f }, { "cutoff", 550 }, { "envelope", 0.2f }, { "sustain", 0.8f },
            { "release", 90 }, { "volume", 1 } } },

        { "Thin Reed", "Mono Synth leads", { { "saw", 0 }, { "pulse", 1 }, { "pulseWidth", 0.85f }, { "cutoff", 1800 }, { "resonance", 0.25f }, { "envelope", 0.15f }, { "attack", 30 }, { "sustain", 0.9f }, { "release", 180 }, { "lfoPitch", 0.15f }, { "modBase", 0.2f }, { "volume", 4 } } },
        { "Two Octave Lead", "Mono Synth leads", { { "octave", oneUp }, { "saw", 0.7f }, { "pulse", 0.4f }, { "sub", 0.6f }, { "subType", subTwo }, { "cutoff", 2400 }, { "resonance", 0.2f }, { "envelope", 0.2f }, { "sustain", 0.75f }, { "release", 180 },
            { "glideMode", glideJoined }, { "glideTime", 60 }, { "volume", -2 } } },
        { "Resonant Solo", "Mono Synth leads", { { "saw", 1 }, { "cutoff", 1100 }, { "resonance", 0.72f }, { "envelope", 0.25f }, { "decay", 700 }, { "sustain", 0.5f }, { "keyFollow", 1 }, { "release", 250 }, { "glideMode", glideJoined }, { "glideTime", 90 },
            { "bendFilter", 0.4f }, { "volume", 1 } } },
        { "Breathy Lead", "Mono Synth leads", { { "saw", 0.2f }, { "pulse", 0.6f }, { "noise", 0.2f }, { "cutoff", 1500 }, { "resonance", 0.3f }, { "envelope", 0.2f }, { "attack", 45 }, { "sustain", 0.85f }, { "release", 250 }, { "lfoPitch", 0.2f }, { "modBase", 0.15f }, { "volume", 2 } } },
        { "Fifth Interval", "Mono Synth leads", { { "tune", 7 }, { "saw", 0.8f }, { "sub", 0.5f }, { "cutoff", 1700 }, { "resonance", 0.3f }, { "envelope", 0.3f }, { "decay", 500 }, { "sustain", 0.55f }, { "release", 180 }, { "volume", -1 } } },

        { "Wooden Pluck", "Mono Synth plucks", { { "saw", 0 }, { "pulse", 1 }, { "pulseWidth", 0.1f }, { "cutoff", 350 }, { "resonance", 0.1f }, { "envelope", 0.5f }, { "decay", 90 }, { "sustain", 0 }, { "release", 90 }, { "trigger", everyKey }, { "keyFollow", 0.8f }, { "touch", 0.5f }, { "volume", 8 } } },
        { "Long Pluck", "Mono Synth plucks", { { "saw", 0.8f }, { "pulse", 0.4f }, { "pulseWidth", 0.4f }, { "cutoff", 450 }, { "resonance", 0.25f }, { "envelope", 0.6f }, { "decay", 700 }, { "sustain", 0 }, { "release", 500 }, { "trigger", everyKey }, { "volume", 3 } } },
        { "Octave Arp", "Mono Synth plucks", { { "octave", oneUp }, { "saw", 0.5f }, { "sub", 0.8f }, { "subType", subOne }, { "cutoff", 700 }, { "resonance", 0.35f }, { "envelope", 0.5f }, { "decay", 170 }, { "sustain", 0.05f }, { "release", 130 }, { "trigger", everyKey }, { "volume", 4 } } },
        { "Triplet Gate", "Mono Synth plucks", { { "saw", 0 }, { "pulse", 1 }, { "pulseWidth", 0.5f }, { "sub", 0.4f }, { "cutoff", 600 }, { "resonance", 0.3f }, { "envelope", 0.45f }, { "decay", 110 }, { "sustain", 0 }, { "release", 90 }, { "trigger", withLfo },
            { "lfoShape", sq }, { "lfoFollow", eighthT }, { "lfoPitch", 0 }, { "volume", 5 } } },

        { "Step Filter", "Mono Synth effects", { { "octave", oneDown }, { "saw", 1 }, { "sub", 0.5f }, { "cutoff", 450 }, { "resonance", 0.6f }, { "envelope", 0.1f }, { "lfoFilter", 0.45f }, { "lfoShape", sq }, { "lfoFollow", eighth }, { "lfoPitch", 0 }, { "sustain", 0.9f },
            { "release", 200 }, { "volume", 1 } } },
        { "Alarm", "Mono Synth effects", { { "saw", 0 }, { "pulse", 1 }, { "cutoff", 2500 }, { "lfoShape", sq }, { "lfoRate", 3 }, { "lfoPitch", 0.6f }, { "modBase", 1 }, { "sustain", 1 }, { "release", 80 }, { "envelope", 0.1f }, { "volume", -2 } } },
        { "Thunder", "Mono Synth effects", { { "octave", twoDown }, { "saw", 0 }, { "noise", 1 }, { "cutoff", 420 }, { "resonance", 0.2f }, { "envelope", 0.4f }, { "attack", 8 }, { "decay", 2500 }, { "sustain", 0 }, { "release", 2500 }, { "lfoShape", noise }, { "lfoFilter", 0.35f },
            { "lfoRate", 4 }, { "lfoPitch", 0 }, { "volume", 12 } } },

        { "Offbeat Bass", "Mono Synth basses", { { "octave", oneDown }, { "saw", 0.6f }, { "pulse", 0.6f }, { "pulseWidth", 0.5f }, { "sub", 0.4f }, { "cutoff", 420 },
            { "resonance", 0.35f }, { "envelope", 0.55f }, { "decay", 190 }, { "sustain", 0 }, { "release", 90 }, { "trigger", everyKey } } },
        { "Fretless Mono", "Mono Synth basses", { { "octave", oneDown }, { "saw", 0.3f }, { "pulse", 0 }, { "sub", 0.9f }, { "subType", subOne }, { "cutoff", 350 },
            { "resonance", 0.1f }, { "envelope", 0.25f }, { "attack", 25 }, { "decay", 500 }, { "sustain", 0.5f }, { "release", 90 }, { "glideMode", glideJoined },
            { "glideTime", 90 }, { "lfoPitch", 0.12f }, { "modBase", 0.15f } } },
        { "Industrial Bass", "Mono Synth basses", { { "octave", oneDown }, { "saw", 0.5f }, { "pulse", 0.9f }, { "pulseWidth", 0.7f }, { "noise", 0.2f }, { "sub", 0.6f },
            { "cutoff", 700 }, { "resonance", 0.5f }, { "envelope", 0.35f }, { "decay", 110 }, { "sustain", 0.3f }, { "release", 40 }, { "trigger", everyKey } } },
        { "Church Pedal", "Mono Synth basses", { { "octave", twoDown }, { "saw", 0 }, { "pulse", 0.7f }, { "sub", 0.8f }, { "subType", subOne }, { "cutoff", 450 },
            { "resonance", 0 }, { "envelope", 0 }, { "attack", 40 }, { "sustain", 1 }, { "release", 250 } } },

        { "Copper Wire", "Mono Synth leads", { { "saw", 0.7f }, { "pulse", 0.7f }, { "pulseWidth", 0.75f }, { "cutoff", 1500 }, { "resonance", 0.55f },
            { "envelope", 0.35f }, { "decay", 700 }, { "sustain", 0.3f }, { "release", 120 }, { "keyFollow", 0.8f }, { "glideMode", glideJoined }, { "glideTime", 60 } } },
        { "Goose Lead", "Mono Synth leads", { { "saw", 0 }, { "pulse", 0.9f }, { "pulseWidth", 0.6f }, { "cutoff", 700 }, { "resonance", 0.6f }, { "envelope", 0.45f },
            { "attack", 50 }, { "decay", 200 }, { "sustain", 0.4f }, { "release", 90 }, { "keyFollow", 0.7f }, { "trigger", everyKey } } },
        { "Slow Vibrato Solo", "Mono Synth leads", { { "saw", 0.8f }, { "sub", 0.3f }, { "cutoff", 1800 }, { "resonance", 0.2f }, { "envelope", 0.2f }, { "attack", 60 },
            { "sustain", 0.8f }, { "release", 300 }, { "lfoRate", 4.4f }, { "lfoPitch", 0.25f }, { "modBase", 0.35f }, { "glideMode", glideOn }, { "glideTime", 80 } } },
        { "Trumpet Mono", "Mono Synth leads", { { "saw", 0.9f }, { "cutoff", 500 }, { "resonance", 0.1f }, { "envelope", 0.5f }, { "attack", 45 }, { "decay", 350 },
            { "sustain", 0.6f }, { "release", 100 }, { "keyFollow", 0.8f }, { "lfoPitch", 0.12f }, { "modBase", 0.12f } } },
        { "Width Breather", "Mono Synth leads", { { "saw", 0 }, { "pulse", 0.9f }, { "pwmBy", byEnvelope }, { "pulseWidth", 0.9f }, { "cutoff", 4000 },
            { "resonance", 0.1f }, { "envelope", 0.1f }, { "attack", 400 }, { "decay", 1500 }, { "sustain", 0.3f }, { "release", 300 } } },
        { "Bird Whistle", "Mono Synth leads", { { "octave", twoUp }, { "saw", 0 }, { "pulse", 0.2f }, { "cutoff", 1500 }, { "resonance", 0.97f }, { "keyFollow", 1 },
            { "envelope", 0.1f }, { "attack", 20 }, { "sustain", 0.8f }, { "release", 120 }, { "lfoPitch", 0.4f }, { "lfoRate", 9 }, { "modBase", 0.4f },
            { "glideMode", glideOn }, { "glideTime", 40 } } },

        { "Square Bubbles", "Mono Synth plucks", { { "saw", 0 }, { "pulse", 0.8f }, { "cutoff", 550 }, { "resonance", 0.8f }, { "envelope", 0.6f }, { "decay", 150 },
            { "sustain", 0 }, { "release", 80 }, { "trigger", everyKey }, { "keyFollow", 0.6f } } },
        { "Rainy Window", "Mono Synth plucks", { { "octave", oneUp }, { "saw", 0.4f }, { "pulse", 0.4f }, { "cutoff", 1600 }, { "resonance", 0.6f }, { "envelope", 0.35f },
            { "decay", 90 }, { "sustain", 0 }, { "release", 200 }, { "trigger", withLfo }, { "lfoFollow", sixteenth }, { "lfoShape", rnd }, { "lfoFilter", 0.4f } } },
        { "Plucked Reed", "Mono Synth plucks", { { "saw", 0 }, { "pulse", 0.8f }, { "pulseWidth", 0.85f }, { "sub", 0.3f }, { "cutoff", 1000 }, { "envelope", 0.5f },
            { "decay", 420 }, { "sustain", 0.05f }, { "release", 220 }, { "trigger", everyKey }, { "touch", 0.5f } } },
        { "Half Note Pump", "Mono Synth plucks", { { "saw", 0.8f }, { "sub", 0.5f }, { "cutoff", 350 }, { "resonance", 0.4f }, { "envelope", 0.45f }, { "decay", 600 },
            { "sustain", 0 }, { "release", 150 }, { "trigger", withLfo }, { "lfoFollow", quarter } } },

        { "Radio Search", "Mono Synth effects", { { "saw", 0.3f }, { "pulse", 0.5f }, { "noise", 0.3f }, { "lfoShape", rnd }, { "lfoRate", 14 }, { "lfoPitch", 0.8f },
            { "modBase", 0.9f }, { "cutoff", 2500 }, { "resonance", 0.5f }, { "envelope", 0 }, { "sustain", 1 } } },
        { "Marching Drum", "Mono Synth effects", { { "octave", twoDown }, { "saw", 0 }, { "sub", 0.7f }, { "noise", 0.7f }, { "cutoff", 600 }, { "resonance", 0.4f },
            { "envelope", 0.6f }, { "decay", 220 }, { "sustain", 0 }, { "release", 120 }, { "trigger", everyKey }, { "keyFollow", 0 }, { "pulse", 0.8f } } },
        { "Hiccups", "Mono Synth effects", { { "saw", 0.7f }, { "cutoff", 500 }, { "resonance", 0.7f }, { "lfoShape", sq }, { "lfoRate", 6.5f }, { "lfoFilter", 0.5f },
            { "lfoPitch", 0.5f }, { "modBase", 0.5f }, { "envelope", 0.2f }, { "sustain", 0.7f }, { "release", 80 } } },
        { "Diving Plane", "Mono Synth effects", { { "octave", oneUp }, { "saw", 0.9f }, { "pulse", 0.4f }, { "glideMode", glideOn }, { "glideTime", 1800 },
            { "cutoff", 2500 }, { "resonance", 0.3f }, { "envelope", 0.1f }, { "sustain", 1 }, { "release", 900 } } },
    };
    return sounds;
}

} // namespace ek
