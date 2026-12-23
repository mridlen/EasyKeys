#include "BassLineModule.h"
#include <complex>
#include <numeric>

namespace ek
{

BassLineModule::BassLineModule() : Module ({ "bassline", "Bass Line", "One squelchy voice for acid lines, with slide and accent", 0xffd4e157, true })
{
    wave = &add (Param::choice ("wave", "Wave", { "Saw", "Square" }, 0));
    octave = &add (Param::choice ("octave", "Octave", { "2 down", "1 down", "Same", "1 up", "2 up" }, 2));
    tune = &add (Param::linear ("tune", "Tune", -12.0f, 12.0f, 0.0f, "st", 2));
    sub = &add (Param::percent ("sub", "Sub", 0.0f));
    cutoff = &add (Param::logarithmic ("cutoff", "Cutoff", 40.0f, 8000.0f, 500.0f, "Hz"));
    resonance = &add (Param::percent ("resonance", "Resonance", 0.6f));
    envMod = &add (Param::percent ("envMod", "Envelope", 0.5f));
    decay = &add (Param::logarithmic ("decay", "Decay", 120.0f, 3000.0f, 600.0f, "ms"));
    accent = &add (Param::percent ("accent", "Accent", 0.6f));
    accentFrom = &add (Param::linear ("accentFrom", "Accent when struck harder than", 1.0f, 127.0f, 100.0f, "", 0));
    slideTime = &add (Param::logarithmic ("slide", "Slide time", 10.0f, 500.0f, 60.0f, "ms"));
    auto s = Param::logarithmic ("loudDecay", "Loudness decay", 100.0f, 10000.0f, 4000.0f, "ms");
    s.toText = [f = s.toText, ms = s.toNatural] (float n) { return ms (n) >= 9999.0f ? juce::String ("Holds") : f (n); };
    loudDecay = &add (std::move (s));
    drive = &add (Param::percent ("drive", "Drive", 0.0f));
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

static float feedbackOf (float resonance) { return 4.15f * std::pow (juce::jlimit (0.0f, 1.0f, resonance), 0.8f); }

std::vector<Page> BassLineModule::panel()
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
    return {
        { "Sound", {
            { { "Oscillator", 0.8f, { { { "wave", "" } }, { { "octave", "" } }, { { "tune", "Tune" }, { "sub", "Sub" } } } },
              { "Filter: the mod wheel opens it", 1.4f, { { { "cutoff", "Cutoff" }, { "resonance", "Resonance" }, { "envMod", "Envelope" }, { "decay", "Decay" } } }, filter } },
            { { "Accent: strike hard. Slide: hold one key and press the next", 1.4f,
                { { { "accent", "Accent" }, { "accentFrom", "Accent from" }, { "slide", "Slide time" } } } },
              { "Loudness", 1.0f, { { { "loudDecay", "Decay" }, { "drive", "Drive" }, { "volume", "Volume" } } } } } } }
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

//==============================================================================
void BassLineModule::prepareToPlay (double sr, int)
{
    rate = 2.0f * (float) sr;
    bend = wheel = 0.0f;
    pedal = false;
    fresh = true;
    reset();
}

void BassLineModule::reset()
{
    numHeld = 0;
    gate = sounding = accented = false;
    filterEnv = loud = accentEnv = sweep = accentNow = 0.0f;
    stages.fill (0.0f);
    history.fill (0.0f);
    dc = dcOut = 0.0f;
    quiet = 1 << 20;
}

void BassLineModule::strike (int key, int velocity, bool slides)
{
    goal = (float) key;
    accented = velocity >= juce::roundToInt (accentFrom->natural());
    if (slides && sounding) return; // the note glides there, and nothing starts again
    note = goal;
    filterEnv = 1.0f;
    if (accented) accentEnv = 1.0f;
    gate = sounding = true;
    loudGoal = 1.0f;
}

void BassLineModule::toNewest (bool pressed)
{
    if (numHeld == 0) { gate = false; return; }
    const auto& newest = held[(size_t) numHeld - 1];
    if (pressed) strike (newest.key, newest.velocity, numHeld > 1 && gate);
    else         goal = (float) newest.key; // back to a key still held, sliding
}

void BassLineModule::handle (const juce::MidiMessage& m)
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
    else if (m.isPitchWheel())         bend = (float) (m.getPitchWheelValue() - 8192) / 8192.0f * 2.0f;
    else if (m.isControllerOfType (1)) wheel = (float) m.getControllerValue() / 127.0f;
    else if (m.isAllNotesOff())        { numHeld = 0; gate = false; }
    else if (m.isAllSoundOff())        { pedal = false; reset(); }
}

void BassLineModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const auto total = buffer.getNumSamples();
    float* out[] { buffer.getWritePointer (0), buffer.getWritePointer (1) };

    enum { cutoffAt, resonanceAt, envAt, accentAt, driveAt, subAt, tuneAt, wheelAt };
    const std::array<float, 8> set { std::log2 (cutoff->natural()), resonance->get(), envMod->get(), accent->get(), drive->get(), sub->get(),
                                     tune->natural() + 12.0f * (float) (octave->choiceIndex() - 2), wheel };
    if (std::exchange (fresh, false)) now = set;

    const auto pi = juce::MathConstants<float>::pi;
    const auto stepOf = [this] (float ms) { return 1.0f - std::exp (-1.0f / (ms * 0.001f * rate)); };
    const auto knob = stepOf (12.0f);
    const auto slide = stepOf (slideTime->natural() / 3.0f);
    const auto plainDecay = stepOf (decay->natural() / 4.6f), accentDecay = stepOf (200.0f / 4.6f);
    const auto attack = stepOf (1.5f), release = stepOf (8.0f / 4.6f);
    const auto fade = loudDecay->natural() >= 9999.0f ? 0.0f : stepOf (loudDecay->natural() / 4.6f);
    const auto squares = wave->choiceIndex() == 1;
    const auto gain = 0.45f * juce::Decibels::decibelsToGain (volume->natural());
    const auto blockDc = 1.0f - std::exp (-2.0f * pi * 10.0f / rate);

    auto event = midi.begin();
    for (int i = 0; i < total; ++i)
    {
        for (; event != midi.end() && (*event).samplePosition <= i; ++event) handle ((*event).getMessage());

        if (sounding && ! gate && loud < 1.0e-5f) { sounding = false; stages.fill (0.0f); }
        quiet = sounding ? 0 : quiet + 1;
        if (quiet > taps && std::abs (dcOut) < 1.0e-6f)
        {
            dc = dcOut = 0.0f;
            out[0][i] = out[1][i] = 0.0f;
            continue;
        }

        auto wheelGoal = set;
        wheelGoal[wheelAt] = wheel;
        for (size_t k = 0; k < now.size(); ++k) now[k] += (wheelGoal[k] - now[k]) * knob;

        // A hard-struck note: its own short, bright envelope, which also charges up over accents in a row
        // more and more slowly with more resonance, so that a run of them climbs.
        const auto res = now[resonanceAt];
        const auto charge = stepOf (25.0f + 160.0f * res);
        const auto k = feedbackOf (res);
        const auto boost = now[accentAt] * (0.9f * accentEnv + 1.4f * sweep);

        float sum[2] {};
        for (int half = 0; half < 2; ++half)
        {
            note += (goal - note) * slide;
            accentNow += ((accented && sounding ? now[accentAt] : 0.0f) - accentNow) * attack;
            filterEnv -= filterEnv * (accented ? accentDecay : plainDecay);
            accentEnv -= accentEnv * accentDecay;
            sweep += (accentEnv - sweep) * charge;
            if (gate && loudGoal > 0.0f)
            {
                loud += (1.02f - loud) * attack;
                if (loud >= 1.0f) { loud = 1.0f; loudGoal = 0.0f; }
            }
            else if (gate) loud -= loud * fade;
            else           loud -= loud * release;

            const auto hz = 440.0f * std::exp2 ((note + now[tuneAt] + bend - 69.0f) / 12.0f);
            const auto step = juce::jlimit (1.0e-7f, 0.25f, hz / rate);
            phase += step;
            if (phase >= 1.0f) phase -= 1.0f;
            subPhase += 0.5f * step;
            if (subPhase >= 1.0f) subPhase -= 1.0f;
            const auto x = (squares ? square (phase, step) : saw (phase, step)) + now[subAt] * square (subPhase, 0.5f * step);

            // Four poles, solved together so that resonance stays in tune however high it is turned
            const auto octaves = now[cutoffAt] + now[envAt] * filterEnv * 4.5f * (accented ? 0.6f : 1.0f) + boost * 2.2f + now[wheelAt] * 3.0f;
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

            const auto d = 1.0f + 9.0f * now[driveAt];
            const auto shaped = std::tanh (y * d) / (0.6f + 0.4f * d);
            sum[half] = shaped * loud * (1.0f + 0.8f * accentNow);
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
const std::vector<BassLineSound>& bassLineSounds()
{
    enum { saw, square };
    enum { twoDown, oneDown, same, oneUp, twoUp };
    static const std::vector<BassLineSound> sounds {
        // Acid
        { "Classic Acid", "Bass Line acid", { { "cutoff", 400 }, { "resonance", 0.72f }, { "envMod", 0.55f }, { "decay", 500 } } },
        { "Squelch", "Bass Line acid", { { "cutoff", 250 }, { "resonance", 0.85f }, { "envMod", 0.75f }, { "decay", 300 }, { "accent", 0.8f } } },
        { "Rubber Acid", "Bass Line acid", { { "wave", square }, { "cutoff", 350 }, { "resonance", 0.65f }, { "envMod", 0.5f }, { "decay", 700 } } },
        { "Screamer", "Bass Line acid", { { "cutoff", 600 }, { "resonance", 0.9f }, { "envMod", 0.6f }, { "decay", 400 }, { "drive", 0.7f }, { "volume", -3 } } },
        { "Hypnotic", "Bass Line acid", { { "cutoff", 180 }, { "resonance", 0.8f }, { "envMod", 0.4f }, { "decay", 1600 }, { "accent", 0.4f } } },
        { "Warehouse", "Bass Line acid", { { "wave", square }, { "cutoff", 300 }, { "resonance", 0.75f }, { "envMod", 0.65f }, { "decay", 350 }, { "drive", 0.4f } } },
        { "Liquid Acid", "Bass Line acid", { { "cutoff", 450 }, { "resonance", 0.78f }, { "envMod", 0.45f }, { "decay", 900 }, { "slide", 140 } } },
        { "Night Drive", "Bass Line acid", { { "cutoff", 220 }, { "resonance", 0.6f }, { "envMod", 0.7f }, { "decay", 450 }, { "drive", 0.25f }, { "accent", 0.9f } } },

        // Basses
        { "Round Bass", "Bass Line basses", { { "cutoff", 380 }, { "resonance", 0.15f }, { "envMod", 0.25f }, { "decay", 600 }, { "sub", 0.4f }, { "volume", 2 } } },
        { "Deep Sub Line", "Bass Line basses", { { "wave", square }, { "octave", oneDown }, { "cutoff", 220 }, { "resonance", 0.2f }, { "envMod", 0.2f }, { "sub", 0.5f },
            { "volume", 3 } } },
        { "Pluck Bass", "Bass Line basses", { { "cutoff", 200 }, { "resonance", 0.4f }, { "envMod", 0.7f }, { "decay", 220 }, { "loudDecay", 900 }, { "volume", 3 } } },
        { "Electro Bass", "Bass Line basses", { { "wave", square }, { "cutoff", 500 }, { "resonance", 0.35f }, { "envMod", 0.45f }, { "decay", 300 }, { "drive", 0.3f } } },
        { "Funky Square", "Bass Line basses", { { "wave", square }, { "cutoff", 700 }, { "resonance", 0.5f }, { "envMod", 0.35f }, { "decay", 250 }, { "accent", 0.7f },
            { "slide", 40 } } },

        // Leads
        { "Acid Lead", "Bass Line leads", { { "octave", oneUp }, { "cutoff", 700 }, { "resonance", 0.75f }, { "envMod", 0.5f }, { "decay", 600 }, { "drive", 0.3f }, { "volume", -2 } } },
        { "Squeal Lead", "Bass Line leads", { { "octave", oneUp }, { "cutoff", 1200 }, { "resonance", 0.92f }, { "envMod", 0.3f }, { "decay", 1200 }, { "slide", 90 },
            { "volume", -4 } } },
        { "Distorted Lead", "Bass Line leads", { { "octave", oneUp }, { "wave", square }, { "cutoff", 900 }, { "resonance", 0.6f }, { "envMod", 0.4f }, { "drive", 0.85f },
            { "volume", -4 } } },

        // More of each
        { "Long Squelch", "Bass Line acid", { { "cutoff", 200 }, { "resonance", 0.88f }, { "envMod", 0.6f }, { "decay", 1300 }, { "accent", 0.7f } } },
        { "Tight Acid", "Bass Line acid", { { "cutoff", 320 }, { "resonance", 0.7f }, { "envMod", 0.8f }, { "decay", 160 }, { "loudDecay", 700 }, { "accent", 0.8f }, { "volume", 2 } } },
        { "Hollow Acid", "Bass Line acid", { { "wave", square }, { "cutoff", 260 }, { "resonance", 0.85f }, { "envMod", 0.45f }, { "decay", 800 }, { "slide", 90 } } },
        { "Furnace", "Bass Line acid", { { "wave", square }, { "cutoff", 420 }, { "resonance", 0.82f }, { "envMod", 0.7f }, { "decay", 450 }, { "drive", 0.9f }, { "accent", 0.8f }, { "volume", -3 } } },
        { "Slippery", "Bass Line acid", { { "cutoff", 380 }, { "resonance", 0.75f }, { "envMod", 0.5f }, { "decay", 550 }, { "slide", 280 }, { "accent", 0.5f } } },
        { "Dry Acid", "Bass Line acid", { { "cutoff", 650 }, { "resonance", 0.5f }, { "envMod", 0.35f }, { "decay", 280 }, { "accent", 0.9f } } },
        { "Muted Line", "Bass Line basses", { { "cutoff", 170 }, { "resonance", 0.25f }, { "envMod", 0.35f }, { "decay", 180 }, { "sub", 0.3f }, { "loudDecay", 500 }, { "volume", 5 } } },
        { "Organ Bass", "Bass Line basses", { { "wave", square }, { "cutoff", 600 }, { "resonance", 0.05f }, { "envMod", 0.08f }, { "sub", 0.45f }, { "accent", 0.2f }, { "loudDecay", 10000 }, { "volume", 1 } } },
        { "House Bass", "Bass Line basses", { { "cutoff", 300 }, { "resonance", 0.3f }, { "envMod", 0.55f }, { "decay", 260 }, { "sub", 0.55f }, { "drive", 0.2f }, { "loudDecay", 1500 }, { "volume", 2 } } },
        { "Heavy Saw Bass", "Bass Line basses", { { "octave", oneDown }, { "cutoff", 800 }, { "resonance", 0.2f }, { "envMod", 0.25f }, { "decay", 500 }, { "sub", 0.3f }, { "drive", 0.6f }, { "volume", -1 } } },
        { "Deep Slide", "Bass Line basses", { { "octave", oneDown }, { "wave", square }, { "cutoff", 260 }, { "resonance", 0.35f }, { "envMod", 0.3f }, { "decay", 900 }, { "sub", 0.4f }, { "slide", 220 }, { "volume", 3 } } },
        { "Singing Line", "Bass Line leads", { { "octave", oneUp }, { "wave", square }, { "cutoff", 800 }, { "resonance", 0.8f }, { "envMod", 0.25f }, { "decay", 1800 }, { "slide", 120 }, { "volume", -2 } } },
        { "Siren Line", "Bass Line leads", { { "octave", twoUp }, { "cutoff", 900 }, { "resonance", 0.7f }, { "envMod", 0.45f }, { "decay", 900 }, { "slide", 200 }, { "volume", -2 } } },
        { "Chip Lead", "Bass Line leads", { { "octave", oneUp }, { "wave", square }, { "cutoff", 4500 }, { "resonance", 0.1f }, { "envMod", 0.1f }, { "accent", 0.3f }, { "loudDecay", 6000 }, { "volume", -3 } } },

        { "Sour Lemon", "Bass Line acid", { { "cutoff", 300 }, { "resonance", 0.95f }, { "envMod", 0.5f }, { "decay", 220 }, { "accent", 0.9f }, { "slide", 45 } } },
        { "Midnight Train", "Bass Line acid", { { "wave", square }, { "octave", oneDown }, { "cutoff", 260 }, { "resonance", 0.7f }, { "envMod", 0.6f }, { "decay", 800 },
            { "drive", 0.2f }, { "accent", 0.5f } } },
        { "Melting Wax", "Bass Line acid", { { "cutoff", 700 }, { "resonance", 0.8f }, { "envMod", 0.3f }, { "decay", 2400 }, { "slide", 220 }, { "accent", 0.3f } } },
        { "Broken Speaker", "Bass Line acid", { { "cutoff", 380 }, { "resonance", 0.6f }, { "envMod", 0.55f }, { "decay", 420 }, { "drive", 1 }, { "accent", 0.7f } } },
        { "Quick Sand", "Bass Line acid", { { "wave", square }, { "cutoff", 160 }, { "resonance", 0.88f }, { "envMod", 0.85f }, { "decay", 160 }, { "accent", 0.5f },
            { "loudDecay", 500 } } },
        { "Peak Hour", "Bass Line acid", { { "cutoff", 520 }, { "resonance", 0.86f }, { "envMod", 0.7f }, { "decay", 650 }, { "drive", 0.5f }, { "accent", 1 },
            { "sub", 0.2f } } },
        { "Backroom", "Bass Line acid", { { "cutoff", 140 }, { "resonance", 0.55f }, { "envMod", 0.45f }, { "decay", 300 }, { "accent", 0.6f }, { "sub", 0.4f } } },
        { "Acid Rain", "Bass Line acid", { { "octave", oneUp }, { "cutoff", 450 }, { "resonance", 0.82f }, { "envMod", 0.6f }, { "decay", 260 }, { "accent", 0.8f },
            { "drive", 0.1f } } },

        { "Plain Square", "Bass Line basses", { { "wave", square }, { "cutoff", 500 }, { "resonance", 0.1f }, { "envMod", 0.15f }, { "decay", 500 }, { "accent", 0.3f } } },
        { "Long Pedal", "Bass Line basses", { { "octave", oneDown }, { "cutoff", 350 }, { "resonance", 0.1f }, { "envMod", 0.1f }, { "decay", 2500 },
            { "loudDecay", 10000 }, { "sub", 0.5f }, { "accent", 0.2f } } },
        { "Dancing Shoes", "Bass Line basses", { { "cutoff", 220 }, { "resonance", 0.4f }, { "envMod", 0.6f }, { "decay", 180 }, { "loudDecay", 350 }, { "accent", 0.7f },
            { "sub", 0.3f } } },
        { "Gritty Floor", "Bass Line basses", { { "wave", square }, { "octave", oneDown }, { "cutoff", 420 }, { "resonance", 0.35f }, { "envMod", 0.4f }, { "decay", 350 },
            { "drive", 0.75f }, { "sub", 0.3f } } },
        { "Thumb Line", "Bass Line basses", { { "cutoff", 130 }, { "resonance", 0.25f }, { "envMod", 0.75f }, { "decay", 130 }, { "loudDecay", 700 }, { "accent", 0.8f } } },
        { "Sub Runner", "Bass Line basses", { { "wave", square }, { "octave", oneDown }, { "cutoff", 160 }, { "resonance", 0.15f }, { "envMod", 0.2f }, { "decay", 250 },
            { "sub", 1 }, { "accent", 0.4f } } },

        { "Wailing Line", "Bass Line leads", { { "octave", oneUp }, { "cutoff", 900 }, { "resonance", 0.92f }, { "envMod", 0.4f }, { "decay", 1800 }, { "slide", 180 },
            { "accent", 0.6f } } },
        { "Hollow Lead", "Bass Line leads", { { "wave", square }, { "octave", oneUp }, { "cutoff", 1500 }, { "resonance", 0.4f }, { "envMod", 0.3f }, { "decay", 900 },
            { "slide", 90 }, { "accent", 0.4f } } },
        { "Fuzz Whistle", "Bass Line leads", { { "wave", square }, { "octave", twoUp }, { "cutoff", 1200 }, { "resonance", 0.9f }, { "envMod", 0.35f }, { "decay", 700 },
            { "drive", 0.6f }, { "slide", 110 } } },
        { "Bright Saw Line", "Bass Line leads", { { "octave", oneUp }, { "cutoff", 4000 }, { "resonance", 0.2f }, { "envMod", 0.2f }, { "decay", 1200 }, { "slide", 70 },
            { "accent", 0.5f } } },

        { "Pinched Pluck", "Bass Line plucks", { { "cutoff", 200 }, { "resonance", 0.7f }, { "envMod", 0.95f }, { "decay", 120 }, { "loudDecay", 180 }, { "accent", 0.5f } } },
        { "Square Drops", "Bass Line plucks", { { "wave", square }, { "octave", oneUp }, { "cutoff", 300 }, { "resonance", 0.75f }, { "envMod", 0.7f }, { "decay", 140 },
            { "loudDecay", 300 }, { "accent", 0.6f } } },
        { "Dull Thud Line", "Bass Line plucks", { { "cutoff", 110 }, { "resonance", 0.3f }, { "envMod", 0.4f }, { "decay", 150 }, { "loudDecay", 220 }, { "sub", 0.6f },
            { "accent", 0.5f } } },
        { "Echo Bait", "Bass Line plucks", { { "octave", oneUp }, { "cutoff", 600 }, { "resonance", 0.55f }, { "envMod", 0.6f }, { "decay", 200 }, { "loudDecay", 260 },
            { "accent", 0.8f }, { "drive", 0.15f } } },
    };
    return sounds;
}

} // namespace ek
