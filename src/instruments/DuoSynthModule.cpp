#include "DuoSynthModule.h"
#include <numeric>

namespace ek
{

DuoSynthModule::DuoSynthModule() : Module ({ "duo", "Duophonic Synth", "Two keys at once, an oscillator for each, through one filter", 0xff7be0c3, true })
{
    for (int i = 0; i < 2; ++i)
    {
        const auto n = juce::String (i + 1), name = "Oscillator " + n + " ";
        octave[i] = &add (Param::choice ("octave" + n, name + "octave", { "2 down", "1 down", "Same", "1 up", "2 up" }, 2));
        wave[i] = &add (Param::choice ("wave" + n, name + "wave", { "Saw", "Pulse" }, 0));
        width[i] = &add (Param::percent ("width" + n, name + "pulse width", 0.0f));
        widthMod[i] = &add (Param::percent ("widthMod" + n, name + "width moved", 0.0f));
        widthBy[i] = &add (Param::choice ("widthBy" + n, name + "width moved by", { "LFO", "ADSR" }, 0));
        pitchA[i] = &add (Param::percent ("pitchA" + n, name + "pitch moved, first", 0.0f));
        pitchABy[i] = &add (Param::choice ("pitchABy" + n, name + "pitch moved first by", i == 0 ? juce::StringArray { "LFO, smooth", "LFO, square" }
                                                                                                  : juce::StringArray { "LFO, smooth", "Sample and hold's mixer" }, 0));
        pitchB[i] = &add (Param::percent ("pitchB" + n, name + "pitch moved, second", 0.0f));
        pitchBBy[i] = &add (Param::choice ("pitchBBy" + n, name + "pitch moved second by", { "Sample and hold", "ADSR" }, 1));
        level[i] = &add (Param::percent ("level" + n, name + "level", 0.8f));
    }
    tune = &add (Param::linear ("tune2", "Oscillator 2 tune", -12.0f, 12.0f, 0.06f, "st", 2));
    sync = &add (Param::toggle ("sync", "Oscillator 2 synced to 1", false));
    ring = &add (Param::percent ("ring", "Ring modulator", 0.0f));
    noise = &add (Param::percent ("noise", "Noise", 0.0f));
    noiseColour = &add (Param::choice ("noiseColour", "Noise colour", { "White", "Pink" }, 0));

    sampleA = &add (Param::percent ("sampleA", "Sample mixer, first", 0.0f));
    sampleABy = &add (Param::choice ("sampleABy", "Sample mixer first from", { "Oscillator 1's saw", "Oscillator 1's square" }, 0));
    sampleB = &add (Param::percent ("sampleB", "Sample mixer, second", 1.0f));
    sampleBBy = &add (Param::choice ("sampleBBy", "Sample mixer second from", { "Noise", "Oscillator 2's square" }, 0));
    sampleOn = &add (Param::choice ("sampleOn", "Sample taken", { "With the LFO", "With every key" }, 0));
    lag = &add (Param::percent ("lag", "Sample and hold lag", 0.0f));
    lfoRate = &add (Param::logarithmic ("lfoRate", "LFO speed", 0.1f, 30.0f, 5.0f, "Hz"));
    lfoFollow = &add (Param::choice ("lfoFollow", "LFO follows tempo", { "Off", "1/1", "1/2", "1/4", "1/4 triplet", "1/8", "1/8 triplet", "1/16", "1/16 triplet" }, 0));
    wheelPitch = &add (Param::percent ("wheelPitch", "Wheel to vibrato", 0.2f));

    filterType = &add (Param::choice ("filterType", "Filter", { "Early, 12 dB", "Middle, 24 dB", "Late, 24 dB" }, 1));
    cutoff = &add (Param::logarithmic ("cutoff", "Cutoff", 20.0f, 18000.0f, 1500.0f, "Hz"));
    resonance = &add (Param::percent ("resonance", "Resonance", 0.2f));
    highPass = &add (Param::logarithmic ("highPass", "High-pass", 16.0f, 8000.0f, 16.0f, "Hz"));
    keyFollow = &add (Param::percent ("keyFollow", "Key follow", 0.4f));
    filterMod = &add (Param::percent ("filterMod", "Filter moved", 0.0f));
    filterModBy = &add (Param::choice ("filterModBy", "Filter moved by", { "LFO", "Sample and hold", "Sample and hold's mixer" }, 0));
    envelope = &add (Param::percent ("envelope", "Envelope to filter", 0.35f));
    envelopeBy = &add (Param::choice ("envelopeBy", "Filter's envelope", { "ADSR", "AR" }, 0));

    adsr[0] = &add (Param::logarithmic ("attack", "Attack", 1.0f, 5000.0f, 2.0f, "ms"));
    adsr[1] = &add (Param::logarithmic ("decay", "Decay", 5.0f, 10000.0f, 400.0f, "ms"));
    adsr[2] = &add (Param::percent ("sustain", "Sustain", 0.5f));
    adsr[3] = &add (Param::logarithmic ("release", "Release", 5.0f, 10000.0f, 150.0f, "ms"));
    adsrStarts = &add (Param::choice ("adsrStarts", "ADSR starts", { "On new notes", "On every key", "With the LFO" }, 0));
    ar[0] = &add (Param::logarithmic ("arAttack", "AR attack", 1.0f, 5000.0f, 2.0f, "ms"));
    ar[1] = &add (Param::logarithmic ("arRelease", "AR release", 5.0f, 10000.0f, 150.0f, "ms"));
    arStarts = &add (Param::choice ("arStarts", "AR starts", { "With the keys", "With the LFO" }, 0));
    loudBy = &add (Param::choice ("loudBy", "Loudness follows", { "AR", "ADSR" }, 0));
    touch = &add (Param::percent ("touch", "Touch", 0.2f));
    volume = &add (Param::linear ("volume", "Volume", -24.0f, 12.0f, 0.0f, "dB", 1));

    twoNotes = &add (Param::toggle ("twoNotes", "Two keys play two notes", true));
    auto s = Param::logarithmic ("glide", "Glide", 2.0f, 2500.0f, 2.0f, "ms");
    s.toText = [f = s.toText] (float n) { return n <= 0.0f ? juce::String ("Off") : f (n); };
    glide = &add (std::move (s));
    bendRange = &add (Param::linear ("bendRange", "Bend range", 0.0f, 12.0f, 2.0f, "st", 0));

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

std::vector<Page> DuoSynthModule::panel()
{
    const auto one = [] (Control c, int span = 1) { Cell cell; cell.controls = { std::move (c) }; cell.span = span; return cell; };
    const auto two = [] (Control a, Control b) { Cell cell; cell.controls = { std::move (a), std::move (b) }; return cell; };
    const auto text = [] (const char* t) { Cell cell; cell.text = t; return cell; };
    const juce::StringArray octaves { "2 down", "1 down", "Same", "1 up", "2 up" };
    const auto line = [&] (const juce::String& n, Cell third, const juce::StringArray& firstBy, std::vector<Control> widthAndMore)
    {
        Cell by;
        by.controls = std::move (widthAndMore);
        return std::vector<Cell> { text (n == "1" ? "1" : "2"), two ({ "octave" + n, "", octaves }, { "wave" + n, "" }), std::move (third),
                                   one ({ "width" + n, "Width", {}, "wave" + n, 1 }), one ({ "widthMod" + n, "Moved", {}, "wave" + n, 1 }), std::move (by),
                                   one ({ "pitchA" + n, "Pitch" }), one ({ "pitchB" + n, "Pitch, 2nd" }),
                                   two ({ "pitchABy" + n, "", firstBy }, { "pitchBBy" + n, "", { "S & H", "ADSR" } }) };
    };
    const juce::StringArray widthBy2 { "LFO", "ADSR" };

    Section oscillators { "Oscillators, and sample and hold", 566.0f, {} }, mixer { "Mixer", 136.0f, {} }, filter { "Filter", 288.0f, {} };
    oscillators.ruled = true;
    oscillators.columns = { 32, 84, 56, 56, 56, 76, 56, 56, 78 };
    oscillators.grid = { line ("1", text ("-"), { "Sine", "Square" }, { { "widthBy1", "", widthBy2 } }),
                         line ("2", one ({ "tune2", "Tune" }), { "Sine", "S&H mix" }, { { "widthBy2", "", widthBy2 }, { "sync", "Sync" } }),
                         { text ("S&H"), two ({ "sampleABy", "", { "Saw 1", "Square 1" } }, { "sampleBBy", "", { "Noise", "Square 2" } }),
                           one ({ "sampleA", "First" }), one ({ "sampleB", "Second" }), one ({ "lag", "Lag" }), one ({ "sampleOn", "", { "LFO", "Keys" } }),
                           one ({ "lfoRate", "LFO speed" }), one ({ "wheelPitch", "Wheel" }), one ({ "lfoFollow", "", { "Free", "1/1", "1/2", "1/4", "1/4 T", "1/8", "1/8 T", "1/16", "1/16 T" } }) } };
    mixer.columns = { 60, 60 };
    mixer.grid = { { one ({ "level1", "Level 1" }), one ({ "level2", "Level 2" }) },
                   { one ({ "ring", "Ring" }), one ({ "noise", "Noise" }) },
                   { one ({ "noiseColour", "" }, 2) } };
    filter.columns = { 100, 57, 57, 57 };
    filter.grid = { { one ({ "filterType", "", { "Early 12", "Middle 24", "Late 24" } }), one ({ "cutoff", "Cutoff" }), one ({ "resonance", "Resonance" }), one ({ "highPass", "High-pass" }) },
                    { one ({ "filterModBy", "", { "LFO", "S & H", "S&H mix" } }), one ({ "filterMod", "Moved" }), one ({ "keyFollow", "Key follow" }), {} },
                    { one ({ "envelopeBy", "", { "ADSR", "AR" } }), one ({ "envelope", "Envelope" }), {}, {} } };

    Section contour { "ADSR", 356.0f, {} }, loud { "AR, and loudness", 370.0f, {} }, play { "Playing", 248.0f, {} };
    contour.columns = { 112, 57, 57, 57, 57 };
    contour.grid = { { one ({ "adsrStarts", "", { "New notes", "Every key", "LFO" } }), one ({ "attack", "Attack" }), one ({ "decay", "Decay" }), one ({ "sustain", "Sustain" }), one ({ "release", "Release" }) } };
    loud.columns = { 126, 57, 57, 57, 57 };
    loud.grid = { { two ({ "arStarts", "", { "Starts: keys", "Starts: LFO" } }, { "loudBy", "", { "Loud: AR", "Loud: ADSR" } }), one ({ "arAttack", "Attack" }), one ({ "arRelease", "Release" }),
                    one ({ "touch", "Touch" }), one ({ "volume", "Volume" }) } };
    play.columns = { 112, 60, 60 };
    play.grid = { { one ({ "twoNotes", "Two notes" }), one ({ "glide", "Glide" }), one ({ "bendRange", "Bend" }) } };

    return { { "Sound", { { oscillators, mixer, filter }, { contour, loud, play } } } };
}

//==============================================================================
void DuoSynthModule::Oscillator::next (float step, float width, float syncedAgo)
{
    saw = sawNext;
    pulse = pulseNext;
    turned = -1.0f;
    float sawFix = 0.0f, pulseFix = 0.0f;
    const auto jump = [] (float& before, float& after, float height, float ago)
    {
        ago = juce::jlimit (0.0f, 1.0f, ago);
        before += height * 0.5f * ago * ago;
        after -= height * 0.5f * (1.0f - ago) * (1.0f - ago);
    };
    // Goes on by `samples`, which end `ends` samples ago
    const auto go = [&] (float samples, float ends)
    {
        const auto from = phase;
        phase += step * samples;
        const auto ago = [&] (float place) { return ends + (phase - place) / step; };
        if (from < width && phase >= width) jump (pulse, pulseFix, -2.0f, ago (width));
        if (phase >= 1.0f)
        {
            turned = ago (1.0f);
            jump (saw, sawFix, 2.0f, turned);
            jump (pulse, pulseFix, 2.0f, turned);
            phase -= 1.0f;
            if (phase >= width) jump (pulse, pulseFix, -2.0f, ago (width));
        }
    };
    if (syncedAgo < 0.0f) go (1.0f, 0.0f);
    else
    {
        go (1.0f - syncedAgo, syncedAgo);
        jump (saw, sawFix, 2.0f * phase, syncedAgo);
        if (phase >= width) jump (pulse, pulseFix, 2.0f, syncedAgo);
        phase = 0.0f;
        go (syncedAgo, 0.0f);
    }
    sawNext = 1.0f - 2.0f * phase + sawFix;
    pulseNext = (phase < width ? 1.0f : -1.0f) + pulseFix;
}

float DuoSynthModule::random()
{
    seed = seed * 1664525u + 1013904223u;
    return (float) (juce::int32) seed * 4.6566129e-10f;
}

double DuoSynthModule::lfoBeats() const
{
    static constexpr double beats[] { 0.0, 4.0, 2.0, 1.0, 2.0 / 3.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0 };
    return beats[juce::jlimit (0, 8, lfoFollow->choiceIndex())];
}

//==============================================================================
void DuoSynthModule::prepareToPlay (double sr, int)
{
    rate = 2.0f * (float) sr;
    bend = wheel = 0.0f;
    pedal = false;
    fresh = true;
    reset();
}

void DuoSynthModule::reset()
{
    numHeld = 0;
    gate = sounding = adsrRising = arRising = sampleNow = false;
    adsrLevel = arLevel = 0.0f;
    osc = {};
    stages.fill (0.0f);
    history.fill (0.0f);
    pink.fill (0.0f);
    high = dc = dcOut = 0.0f;
    quiet = 1 << 20;
}

void DuoSynthModule::follow (bool pressed)
{
    if (numHeld == 0) { gate = false; return; } // the notes stay where they are while they fade
    int low = 127, top = 0;
    for (int i = 0; i < numHeld; ++i) { low = juce::jmin (low, held[(size_t) i].key); top = juce::jmax (top, held[(size_t) i].key); }
    if (! twoNotes->isOn()) low = top = held[(size_t) numHeld - 1].key; // then the newest key plays both
    goal = { (float) low, (float) top };
    if (! pressed) return;

    const auto isNew = ! gate;
    if (glide->get() <= 0.0f || ! sounding) note = goal;
    if (isNew || adsrStarts->choiceIndex() == everyKey)
    {
        adsrRising = true;
        velocity = (float) held[(size_t) numHeld - 1].velocity / 127.0f;
    }
    if (isNew)
    {
        arRising = true;
        // An envelope that the LFO starts begins with the key, unless it keeps to the song's beat
        if (lfoFollow->choiceIndex() == 0 && (adsrStarts->choiceIndex() == byLfo || arStarts->choiceIndex() == 1)) lfoTurn = 0.0;
    }
    sampleNow = true;
    gate = sounding = true;
}

void DuoSynthModule::handle (const juce::MidiMessage& m)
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
        follow (true);
    }
    else if (m.isNoteOff())
    {
        if (pedal) { for (auto& h : held) if (h.key == m.getNoteNumber()) h.down = false; return; }
        drop ([&] (const Held& h) { return h.key == m.getNoteNumber(); });
        follow (false);
    }
    else if (m.isSustainPedalOn()) pedal = true;
    else if (m.isSustainPedalOff())
    {
        pedal = false;
        drop ([] (const Held& h) { return ! h.down; });
        follow (false);
    }
    else if (m.isPitchWheel())         bend = (float) (m.getPitchWheelValue() - 8192) / 8192.0f;
    else if (m.isControllerOfType (1)) wheel = (float) m.getControllerValue() / 127.0f;
    else if (m.isAllNotesOff())        { numHeld = 0; gate = false; }
    else if (m.isAllSoundOff())        { pedal = false; reset(); }
}

void DuoSynthModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const auto total = buffer.getNumSamples();
    float* out[] { buffer.getWritePointer (0), buffer.getWritePointer (1) };

    enum { cutoffAt, resonanceAt, highAt, followAt, filterModAt, envelopeAt, tuneAt, width1, width2, widthMod1, widthMod2,
           pitchA1, pitchA2, pitchB1, pitchB2, level1, level2, ringAt, noiseAt, sampleAAt, sampleBAt, vibratoAt, saw1, saw2, numKnobs };
    static_assert (numKnobs <= 25);
    const auto depth = [] (Param* p) { return p->get() * p->get() * 24.0f; }; // fine near nothing, two octaves at the end
    const std::array<float, 25> set { std::log2 (cutoff->natural()), resonance->get(), std::log2 (highPass->natural()), keyFollow->get(), filterMod->get(), envelope->get(),
                                      tune->natural(), width[0]->get(), width[1]->get(), widthMod[0]->get(), widthMod[1]->get(),
                                      depth (pitchA[0]), depth (pitchA[1]), depth (pitchB[0]), depth (pitchB[1]), level[0]->get(), level[1]->get(), ring->get(), noise->get(),
                                      sampleA->get(), sampleB->get(), wheelPitch->get() * wheelPitch->get() * 12.0f,
                                      wave[0]->choiceIndex() == 0 ? 1.0f : 0.0f, wave[1]->choiceIndex() == 0 ? 1.0f : 0.0f, 0.0f };
    if (std::exchange (fresh, false)) now = set;

    const auto pi = juce::MathConstants<float>::pi;
    const auto stepOf = [this] (float ms) { return 1.0f - std::exp (-1.0f / (ms * 0.001f * rate)); };
    const auto knob = stepOf (12.0f), click = stepOf (1.5f);
    const auto slide = glide->get() <= 0.0f ? 1.0f : stepOf (glide->natural() / 3.0f);
    const auto attack = stepOf (adsr[0]->natural() / 1.466f), decay = stepOf (adsr[1]->natural() / 3.0f);
    const auto sustain = adsr[2]->get(), release = stepOf (adsr[3]->natural() / 4.6f);
    const auto arUp = stepOf (ar[0]->natural() / 1.466f), arDown = stepOf (ar[1]->natural() / 4.6f);
    const auto adsrByLfo = adsrStarts->choiceIndex() == byLfo, arByLfo = arStarts->choiceIndex() == 1;
    const auto type = filterType->choiceIndex(), filterBy = filterModBy->choiceIndex();
    const auto byAdsr = loudBy->choiceIndex() == 1, filterByAr = envelopeBy->choiceIndex() == 1, isPink = noiseColour->choiceIndex() == 1;
    const auto synced = sync->isOn(), onKeys = sampleOn->choiceIndex() == 1;
    const int byA[] { pitchABy[0]->choiceIndex(), pitchABy[1]->choiceIndex() }, byB[] { pitchBBy[0]->choiceIndex(), pitchBBy[1]->choiceIndex() },
              byW[] { widthBy[0]->choiceIndex(), widthBy[1]->choiceIndex() };
    const auto lagStep = lag->get() <= 0.0f ? stepOf (0.3f) : stepOf (1.0f + 600.0f * lag->get() * lag->get());
    const auto touchNow = touch->get(), range = bendRange->natural();
    const float octaves[] { 12.0f * (float) (octave[0]->choiceIndex() - 2), 12.0f * (float) (octave[1]->choiceIndex() - 2) };
    const auto gain = 0.4f * juce::Decibels::decibelsToGain (volume->natural());
    const auto blockDc = 1.0f - std::exp (-2.0f * pi * 10.0f / rate);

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

        if (sounding && ! gate && (byAdsr ? adsrLevel : arLevel) < 1.0e-5f) { sounding = false; stages.fill (0.0f); high = 0.0f; }
        quiet = sounding ? 0 : quiet + 1;
        if (quiet > taps && std::abs (dcOut) < 1.0e-6f)
        {
            dc = dcOut = 0.0f;
            if (! gate) adsrLevel = arLevel = 0.0f; // the one that isn't heard may still have been fading
            lfoTurn += 2.0 * lfoStep;
            lfoTurn -= std::floor (lfoTurn);
            out[0][i] = out[1][i] = 0.0f;
            continue;
        }
        for (size_t k = 0; k < now.size(); ++k) now[k] += (set[k] - now[k]) * knob;
        const auto resonant = juce::jlimit (0.0f, 1.0f, now[resonanceAt]);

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
                if (! onKeys) sampled = mixed;
                if (gate && adsrByLfo) adsrRising = true;
                if (gate && arByLfo) arRising = true;
            }
            if (std::exchange (sampleNow, false) && onKeys) sampled = mixed;
            const auto isHigh = lfoTurn < 0.5;
            const auto sine = std::sin (2.0f * pi * (float) lfoTurn);
            squareNow += ((isHigh ? 1.0f : -1.0f) - squareNow) * click;
            lagged += (sampled - lagged) * lagStep;

            struck += (velocity - struck) * click;
            // Started by the LFO, an envelope lets go again in the second half of each turn
            if (! (gate && (isHigh || ! adsrByLfo))) { adsrRising = false; adsrLevel -= adsrLevel * release; }
            else if (adsrRising)
            {
                adsrLevel += (1.3f - adsrLevel) * attack;
                if (adsrLevel >= 1.0f) { adsrLevel = 1.0f; adsrRising = false; }
            }
            else adsrLevel += (sustain - adsrLevel) * decay;
            if (! (gate && (isHigh || ! arByLfo))) { arRising = false; arLevel -= arLevel * arDown; }
            else if (arRising)
            {
                arLevel += (1.3f - arLevel) * arUp;
                if (arLevel >= 1.0f) { arLevel = 1.0f; arRising = false; }
            }
            else arLevel += (1.0f - arLevel) * click;

            float offset[2] {};
            for (size_t o = 0; o < 2; ++o)
            {
                note[o] += (goal[o] - note[o]) * slide;
                const auto first = byA[o] == 0 ? sine : o == 0 ? squareNow : mixed;
                const auto second = byB[o] == 0 ? lagged : adsrLevel;
                const auto pitch = note[o] + octaves[o] + (o == 1 ? now[tuneAt] : 0.0f) + bend * range + wheel * sine * now[vibratoAt]
                                 + now[pitchA1 + o] * first + now[pitchB1 + o] * second;
                const auto step = juce::jlimit (1.0e-6f, 0.25f, 440.0f * std::exp2 ((pitch - 69.0f) / 12.0f) / rate);
                const auto by = byW[o] == 0 ? 0.5f + 0.5f * sine : juce::jmin (1.0f, adsrLevel);
                const auto narrow = juce::jlimit (0.05f, 0.5f, 0.5f - 0.45f * now[width1 + o] - 0.45f * now[widthMod1 + o] * by);
                osc[o].next (step, narrow, o == 1 && synced ? osc[0].turned : -1.0f);
                offset[o] = std::exchange (offsetNext[o], 2.0f * narrow - 1.0f); // which goes out again, whatever the width
            }
            const auto white = random();
            pink[0] = 0.99765f * pink[0] + white * 0.0990460f;
            pink[1] = 0.96300f * pink[1] + white * 0.2965164f;
            pink[2] = 0.57000f * pink[2] + white * 1.0526913f;
            const auto hiss = isPink ? 0.22f * (pink[0] + pink[1] + pink[2] + white * 0.1848f) : 0.7f * white;

            mixed = now[sampleAAt] * (sampleABy->choiceIndex() == 0 ? osc[0].saw : osc[0].pulse) + now[sampleBAt] * (sampleBBy->choiceIndex() == 0 ? white : osc[1].pulse);

            float x = hiss * now[noiseAt] + 0.8f * osc[0].pulse * osc[1].pulse * now[ringAt];
            for (size_t o = 0; o < 2; ++o)
            {
                const auto centred = 0.8f * (osc[o].pulse - offset[o]);
                x += now[level1 + o] * (centred + (osc[o].saw - centred) * now[saw1 + o]);
            }

            const auto strength = 1.0f - touchNow * (1.0f - struck);
            const auto moved = filterBy == 0 ? sine : filterBy == 1 ? lagged : mixed;
            const auto octavesUp = now[cutoffAt] + now[envelopeAt] * (filterByAr ? arLevel : adsrLevel) * 7.0f * strength + now[filterModAt] * moved * 3.0f
                                 + now[followAt] * (note[0] + bend * range - 60.0f) / 12.0f;
            const auto g = std::tan (pi * juce::jlimit (16.0f, 0.2f * rate, std::exp2 (octavesUp)) / rate);
            const auto y = filterOnce (type, 0.45f * x, g, resonant);

            // The high-pass has no resonance, and comes after
            const auto hg = 1.0f - std::exp (-2.0f * pi * std::exp2 (now[highAt]) / rate);
            high += (y - high) * hg;
            const auto loudness = juce::jmin (1.0f, byAdsr ? adsrLevel : arLevel);
            sum[twice] = (y - high) * loudness * strength;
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

/** The three filters, in turn: two poles that stay clean until they sing; a ladder of four that is driven at its
    input and loses its bass to the resonance; and four gentler ones that keep their bass. */
float DuoSynthModule::filterOnce (int type, float x, float g, float resonant)
{
    if (type == twoPole)
    {
        const auto k = 2.0f - 2.02f * std::pow (resonant, 0.7f);
        const auto a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
        const auto v3 = x - stages[1];
        const auto v1 = a1 * stages[0] + a2 * v3, v2 = stages[1] + a2 * stages[0] + a3 * v3;
        stages[0] = 2.0f * std::tanh (0.5f * (2.0f * v1 - stages[0])); // what keeps it from singing ever louder
        stages[1] = 2.0f * v2 - stages[1];
        stages[2] = stages[3] = 0.0f;
        return v2;
    }
    const auto isLadder = type == ladder;
    const auto k = (isLadder ? 4.25f : 4.1f) * std::pow (resonant, 0.9f);
    const auto G = g / (1.0f + g);
    const auto S = (G * G * G * stages[0] + G * G * stages[1] + G * stages[2] + stages[3]) / (1.0f + g);
    const auto keep = isLadder ? 1.0f + 0.35f * k : 1.0f + 0.9f * k; // of the bass that resonance takes away
    auto y = isLadder ? std::tanh (1.3f * (keep * x - k * S) / (1.0f + k * G * G * G * G)) / 1.3f
                      : keep * x / (1.0f + k * G * G * G * G) - 1.2f * std::tanh (k * S / (1.0f + k * G * G * G * G) / 1.2f);
    for (auto& st : stages)
    {
        const auto v = G * (y - st);
        y = v + st;
        st = y + v;
    }
    return y;
}

//==============================================================================
const std::vector<DuoSynthSound>& duoSynthSounds()
{
    enum { twoDown, oneDown, same, oneUp, twoUp };
    enum { saw, pulse };
    enum { sineLfo, squareLfo };                 // pitchABy1
    enum { sineToo, sampleMix };                 // pitchABy2
    enum { bySample, byAdsr };                   // pitchBBy
    enum { widthLfo, widthAdsr };
    enum { early, middle, late };
    enum { modLfo, modSample, modMix };          // filterModBy
    enum { envAdsr, envAr };
    enum { newNotes, everyKey, withLfo };
    enum { loudAr, loudAdsr };
    enum { off, whole, half, quarter, quarterT, eighth, eighthT, sixteenth, sixteenthT };
    static const std::vector<DuoSynthSound> sounds {
        // Two notes at once
        { "Two Key Lead", "Duophonic Synth duets", { { "wave1", saw }, { "wave2", pulse }, { "width2", 0.3f }, { "cutoff", 1800 }, { "resonance", 0.25f }, { "envelope", 0.25f }, { "sustain", 0.6f }, { "arRelease", 220 }, { "glide", 60 } } },
        { "Fifths Apart", "Duophonic Synth duets", { { "cutoff", 1200 }, { "resonance", 0.35f }, { "envelope", 0.35f }, { "decay", 700 }, { "sustain", 0.4f }, { "arAttack", 15 }, { "arRelease", 350 }, { "glide", 110 }, { "filterType", late } } },
        { "Soft Duet", "Duophonic Synth duets", { { "wave1", pulse }, { "wave2", pulse }, { "widthMod1", 0.6f }, { "widthMod2", 0.5f }, { "lfoRate", 0.7f }, { "cutoff", 900 }, { "resonance", 0.1f }, { "envelope", 0.2f }, { "arAttack", 90 }, { "arRelease", 700 }, { "volume", 2 } } },
        { "Bright Pair", "Duophonic Synth duets", { { "octave2", oneUp }, { "wave1", pulse }, { "width1", 0.4f }, { "cutoff", 3200 }, { "envelope", 0.2f }, { "sustain", 0.7f }, { "arRelease", 180 }, { "filterType", early }, { "volume", -1 } } },
        { "Ring Duet", "Duophonic Synth duets", { { "level1", 0.25f }, { "level2", 0.25f }, { "ring", 0.9f }, { "wave1", pulse }, { "wave2", pulse }, { "cutoff", 2600 }, { "envelope", 0.25f }, { "decay", 900 }, { "sustain", 0.4f }, { "arRelease", 500 } } },

        // Leads
        { "Sync Lead", "Duophonic Synth leads", { { "sync", 1 }, { "level1", 0.2f }, { "tune2", 7 }, { "pitchB2", 0.75f }, { "pitchBBy2", byAdsr }, { "decay", 800 }, { "sustain", 0.25f }, { "cutoff", 5000 }, { "envelope", 0.15f }, { "arRelease", 200 }, { "twoNotes", 0 }, { "glide", 40 }, { "volume", 1 } } },
        { "Screaming Sync", "Duophonic Synth leads", { { "sync", 1 }, { "level1", 0 }, { "level2", 1 }, { "octave2", oneUp }, { "pitchA2", 0.45f }, { "lfoRate", 0.4f }, { "resonance", 0.4f }, { "cutoff", 3500 }, { "envelope", 0.2f }, { "arRelease", 250 }, { "twoNotes", 0 }, { "volume", 3 } } },
        { "Whistle and Glide", "Duophonic Synth leads", { { "level1", 0.3f }, { "level2", 0 }, { "octave1", oneUp }, { "filterType", early }, { "cutoff", 520 }, { "resonance", 0.92f }, { "keyFollow", 1 }, { "envelope", 0.1f }, { "sustain", 0.9f }, { "arAttack", 25 }, { "arRelease", 300 }, { "glide", 140 }, { "wheelPitch", 0.3f }, { "twoNotes", 0 }, { "volume", 2 } } },
        { "Fusion Solo", "Duophonic Synth leads", { { "wave2", pulse }, { "width2", 0.6f }, { "tune2", 0.1f }, { "cutoff", 1300 }, { "resonance", 0.45f }, { "envelope", 0.35f }, { "decay", 350 }, { "sustain", 0.5f }, { "arRelease", 160 }, { "glide", 70 }, { "twoNotes", 0 } } },
        { "Nasal Reed", "Duophonic Synth leads", { { "wave1", pulse }, { "wave2", pulse }, { "width1", 0.85f }, { "width2", 0.75f }, { "octave2", oneDown }, { "highPass", 350 }, { "cutoff", 3000 }, { "envelope", 0.1f }, { "arAttack", 30 }, { "arRelease", 150 }, { "volume", 6 } } },

        // Basses
        { "Round Duo Bass", "Duophonic Synth basses", { { "octave1", oneDown }, { "octave2", oneDown }, { "cutoff", 260 }, { "resonance", 0.2f }, { "envelope", 0.35f }, { "decay", 280 }, { "sustain", 0.3f }, { "arRelease", 60 }, { "twoNotes", 0 }, { "volume", 3 } } },
        { "Funk Snap", "Duophonic Synth basses", { { "octave1", oneDown }, { "octave2", oneDown }, { "wave2", pulse }, { "filterType", early }, { "cutoff", 200 }, { "resonance", 0.6f }, { "envelope", 0.55f }, { "decay", 160 }, { "sustain", 0.1f }, { "arRelease", 50 }, { "adsrStarts", everyKey }, { "twoNotes", 0 }, { "volume", 2 } } },
        { "Sync Bass", "Duophonic Synth basses", { { "octave1", oneDown }, { "octave2", oneDown }, { "sync", 1 }, { "level1", 0.5f }, { "tune2", 5 }, { "pitchB2", 0.6f }, { "decay", 220 }, { "sustain", 0.1f }, { "cutoff", 1100 }, { "envelope", 0.25f }, { "arRelease", 60 }, { "twoNotes", 0 }, { "volume", 1 } } },
        { "Rubber Ladder", "Duophonic Synth basses", { { "octave1", oneDown }, { "octave2", twoDown }, { "wave1", pulse }, { "wave2", pulse }, { "width1", 0.3f }, { "cutoff", 180 }, { "resonance", 0.55f }, { "envelope", 0.5f }, { "decay", 240 }, { "sustain", 0.2f }, { "arRelease", 70 }, { "glide", 50 }, { "twoNotes", 0 }, { "volume", 5 } } },
        { "Growling Low", "Duophonic Synth basses", { { "octave1", oneDown }, { "octave2", oneDown }, { "cutoff", 420 }, { "resonance", 0.4f }, { "filterMod", 0.35f }, { "lfoRate", 22 }, { "envelope", 0.25f }, { "sustain", 0.6f }, { "arRelease", 80 }, { "twoNotes", 0 }, { "volume", 2 } } },

        // Plucks and sequences
        { "Random Steps", "Duophonic Synth sequences", { { "filterMod", 0.55f }, { "filterModBy", modSample }, { "lfoFollow", sixteenth }, { "cutoff", 900 }, { "resonance", 0.65f }, { "envelope", 0 }, { "arRelease", 300 }, { "filterType", late } } },
        { "Repeating Echo", "Duophonic Synth sequences", { { "adsrStarts", withLfo }, { "loudBy", loudAdsr }, { "lfoFollow", eighth }, { "attack", 2 }, { "decay", 160 }, { "sustain", 0 }, { "release", 90 }, { "cutoff", 700 }, { "resonance", 0.4f }, { "envelope", 0.4f }, { "volume", 7 } } },
        { "Tiny Pluck", "Duophonic Synth sequences", { { "wave1", pulse }, { "width1", 0.4f }, { "octave2", oneUp }, { "adsrStarts", everyKey }, { "loudBy", loudAdsr }, { "decay", 200 }, { "sustain", 0 }, { "release", 160 }, { "cutoff", 600 }, { "resonance", 0.3f }, { "envelope", 0.5f }, { "volume", 7 } } },
        { "Random Melody", "Duophonic Synth sequences", { { "pitchB1", 0.6f }, { "pitchBBy1", bySample }, { "pitchB2", 0.6f }, { "pitchBBy2", bySample }, { "lfoFollow", sixteenth }, { "adsrStarts", withLfo }, { "loudBy", loudAdsr }, { "decay", 120 }, { "sustain", 0.1f }, { "release", 80 }, { "cutoff", 1500 }, { "resonance", 0.3f }, { "volume", 6 } } },
        { "Metal Tick", "Duophonic Synth sequences", { { "level1", 0 }, { "level2", 0 }, { "ring", 1 }, { "octave2", twoUp }, { "tune2", 4.3f }, { "adsrStarts", everyKey }, { "loudBy", loudAdsr }, { "decay", 260 }, { "sustain", 0 }, { "release", 220 }, { "cutoff", 6000 }, { "envelope", 0.1f }, { "volume", 8 } } },

        // Effects
        { "Siren Wheel", "Duophonic Synth effects", { { "pitchA1", 0.5f }, { "pitchA2", 0.5f }, { "lfoRate", 0.5f }, { "cutoff", 2400 }, { "envelope", 0.1f }, { "arRelease", 600 } } },
        { "Two Tone Alarm", "Duophonic Synth effects", { { "wave1", pulse }, { "level2", 0 }, { "pitchA1", 0.42f }, { "pitchABy1", squareLfo }, { "lfoRate", 2 }, { "cutoff", 4000 }, { "arRelease", 80 }, { "volume", 1 } } },
        { "Breaking Glass", "Duophonic Synth effects", { { "level1", 0.2f }, { "level2", 0.2f }, { "ring", 0.8f }, { "noise", 0.15f }, { "octave1", twoUp }, { "octave2", twoUp }, { "tune2", 6.4f }, { "pitchA2", 0.7f }, { "pitchABy2", sampleMix }, { "highPass", 900 }, { "cutoff", 9000 }, { "loudBy", loudAdsr }, { "decay", 700 }, { "sustain", 0 }, { "release", 600 }, { "volume", 9 } } },
        { "Surf and Gulls", "Duophonic Synth effects", { { "level1", 0 }, { "level2", 0 }, { "noise", 1 }, { "noiseColour", 1 }, { "cutoff", 700 }, { "resonance", 0.3f }, { "filterMod", 0.45f }, { "lfoRate", 0.15f }, { "envelope", 0 }, { "arAttack", 1200 }, { "arRelease", 1800 }, { "volume", 8 } } },
        { "Rough Radio", "Duophonic Synth effects", { { "level1", 0.5f }, { "level2", 0.6f }, { "pitchA2", 0.5f }, { "pitchABy2", sampleMix }, { "sampleA", 0.8f }, { "sampleB", 0.15f }, { "filterType", early }, { "highPass", 400 }, { "cutoff", 2200 }, { "resonance", 0.5f }, { "arRelease", 200 }, { "volume", 2 } } },
    };
    return sounds;
}

} // namespace ek
