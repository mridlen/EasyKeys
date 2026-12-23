#include "LadderModule.h"
#include <numeric>

namespace ek
{

LadderModule::LadderModule() : Module ({ "ladder", "3-Osc Analog", "Classic 70s style: fat basses, leads and chords", 0xff7fb2ff, true })
{
    for (int i = 0; i < 3; ++i)
    {
        const auto n = juce::String (i + 1);
        range[i] = &add (Param::choice ("range" + n, "Oscillator " + n + " range", { "Slow", "32'", "16'", "8'", "4'", "2'" }, 3));
        wave[i] = &add (Param::choice ("wave" + n, "Oscillator " + n + " wave", { "Triangle", "Shark", "Saw", "Square", "Wide pulse", "Narrow pulse", "Variable" }, 2));
        if (i > 0) tune[i] = &add (Param::linear ("tune" + n, "Oscillator " + n + " tune", -7.0f, 7.0f, i == 1 ? 0.06f : -0.05f, "st", 2));
        level[i] = &add (Param::percent ("level" + n, "Oscillator " + n + " level", i == 0 ? 0.8f : 0.6f));
    }
    follow3 = &add (Param::toggle ("follow3", "Oscillator 3 follows keys", true));
    noise = &add (Param::percent ("noise", "Noise", 0.0f));
    noiseColour = &add (Param::choice ("noiseColour", "Noise colour", { "White", "Pink" }, 0));
    feedback = &add (Param::percent ("feedback", "Growl", 0.0f));

    cutoff = &add (Param::logarithmic ("cutoff", "Cutoff", 20.0f, 18000.0f, 900.0f, "Hz"));
    resonance = &add (Param::percent ("resonance", "Resonance", 0.2f));
    contour = &add (Param::percent ("contour", "Envelope", 0.4f));
    track = &add (Param::percent ("track", "Key track", 0.35f));
    const auto contourOf = [this] (Param** to, const juce::String& id, const juce::String& name, float a, float d, float s, float r)
    {
        to[0] = &add (Param::logarithmic (id + "Attack", name + " attack", 1.0f, 8000.0f, a, "ms"));
        to[1] = &add (Param::logarithmic (id + "Decay", name + " decay", 5.0f, 12000.0f, d, "ms"));
        to[2] = &add (Param::percent (id + "Sustain", name + " sustain", s));
        to[3] = &add (Param::logarithmic (id + "Release", name + " release", 5.0f, 12000.0f, r, "ms"));
    };
    contourOf (filterAdsr, "filter", "Filter", 2.0f, 500.0f, 0.3f, 200.0f);
    contourOf (loudAdsr, "loud", "Loudness", 2.0f, 600.0f, 0.8f, 120.0f);

    voiceMode = &add (Param::choice ("voices", "Voices", { "One note", "Unison", "Chords" }, 0));
    spread = &add (Param::percent ("spread", "Spread", 0.4f));
    auto s = Param::logarithmic ("glide", "Glide", 2.0f, 2500.0f, 2.0f, "ms");
    s.toText = [f = s.toText] (float n) { return n <= 0.0f ? juce::String ("Off") : f (n); };
    glide = &add (std::move (s));
    priority = &add (Param::choice ("priority", "When more keys are down", { "Newest key", "Lowest key", "Highest key" }, 0));
    retrigger = &add (Param::toggle ("retrigger", "Restart envelopes with every key", false));

    modSource = &add (Param::choice ("modSource", "Movement from", { "LFO", "Oscillator 3", "Noise", "Sample and hold" }, 0));
    lfoRate = &add (Param::logarithmic ("lfoRate", "LFO speed", 0.1f, 30.0f, 5.5f, "Hz"));
    lfoShape = &add (Param::choice ("lfoShape", "LFO shape", { "Smooth", "Square" }, 0));
    modPitch = &add (Param::percent ("modPitch", "To pitch", 0.2f));
    modFilter = &add (Param::percent ("modFilter", "To filter", 0.0f));
    modBase = &add (Param::percent ("modBase", "Without wheel", 0.0f));
    touch = &add (Param::percent ("touch", "Touch", 0.3f));
    drift = &add (Param::percent ("drift", "Drift", 0.3f));
    volume = &add (Param::linear ("volume", "Volume", -24.0f, 12.0f, 0.0f, "dB", 1));

    sync = &add (Param::toggle ("sync", "Oscillator 2 synced to 1", false));
    fm = &add (Param::percent ("fm", "Oscillator 3 to 1 FM", 0.0f));
    for (int i = 0; i < 3; ++i)
        sweep[i] = &add (Param::percent ("sweep" + juce::String (i + 1), "Oscillator " + juce::String (i + 1) + " variable wave", 0.33f));
    filterMode = &add (Param::choice ("filterMode", "Filters", { "One low-pass", "Two low-pass, in stereo", "High-pass into low-pass" }, 0));
    spacing = &add (Param::linear ("spacing", "Filter spacing", -3.0f, 3.0f, 0.0f, "oct", 2));
    slope = &add (Param::choice ("slope", "Filter slope", { "24 dB", "18 dB", "12 dB", "6 dB" }, 0));
    bus2Source = &add (Param::choice ("bus2Source", "Second bus from", { "Off", "LFO", "Oscillator 3", "Noise", "Sample and hold", "Filter envelope" }, 0));
    bus2To = &add (Param::choice ("bus2To", "Second bus to", { "Pitch", "Oscillator 2", "Oscillator 3", "Filter", "Variable wave", "LFO speed" }, 0));
    bus2Amount = &add (Param::percent ("bus2Amount", "Second bus amount", 0.5f));
    rings = &add (Param::toggle ("rings", "The filter rings louder at full resonance", false));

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

std::vector<Page> LadderModule::panel()
{
    const auto one = [] (Control c) { Cell cell; cell.controls = { std::move (c) }; return cell; };
    const auto two = [] (Control a, Control b) { Cell cell; cell.controls = { std::move (a), std::move (b) }; return cell; };
    const auto text = [] (const char* t) { Cell cell; cell.text = t; return cell; };
    const auto envelope = [] (const juce::String& id, const juce::String& name)
    {
        Cell cell;
        cell.text = name;
        cell.span = 2;
        cell.graph.type = Graph::Type::envelope;
        cell.graph.adsr = { id + "Attack", id + "Decay", id + "Sustain", id + "Release" };
        cell.graph.watched = cell.graph.adsr;
        return cell;
    };
    const juce::StringArray waves { "Triangle", "Shark", "Saw", "Square", "Wide", "Narrow", "Variable" };
    const auto wave = [&] (const juce::String& n) { return one ({ "wave" + n, "", waves }); };
    const auto sweep = [&] (const juce::String& n) { return one ({ "sweep" + n, "Variable", {}, "wave" + n, waves.indexOf ("Variable") }); };

    // As on the classic: a line for each oscillator, and the sound going from left to right
    Section oscillators { "Oscillators", 416.0f, {} }, mixer { "Mixer", 158.0f, {} }, filter { "Filter and envelopes", 416.0f, {} };
    oscillators.ruled = true;
    oscillators.columns = { 18, 78, 62, 102, 62, 72 };
    oscillators.grid = {
        { text ("1"), one ({ "range1", "" }), text ("-"), wave ("1"), sweep ("1"), {} },
        { text ("2"), one ({ "range2", "" }), one ({ "tune2", "Tune" }), wave ("2"), sweep ("2"), one ({ "sync", "Sync" }) },
        { text ("3"), two ({ "range3", "" }, { "follow3", "Keys" }), one ({ "tune3", "Tune" }), wave ("3"), sweep ("3"), one ({ "fm", "FM to 1" }) } };
    mixer.columns = { 58, 84 };
    mixer.corner = { "rings", "Loud ring" };
    mixer.grid = { { one ({ "level1", "Level 1" }), one ({ "noise", "Noise" }) },
                   { one ({ "level2", "Level 2" }), one ({ "noiseColour", "" }) },
                   { one ({ "level3", "Level 3" }), one ({ "feedback", "Growl" }) } };
    filter.columns = { 106, 58, 59, 59, 59, 59 };
    filter.corner = { "retrigger", "Restart every key" };
    filter.grid = {
        { two ({ "filterMode", "", { "1 low-pass", "2, stereo", "Band" } }, { "slope", "", { "24 dB", "18 dB", "12 dB", "6 dB" } }), one ({ "spacing", "Spacing" }),
          one ({ "cutoff", "Cutoff" }), one ({ "resonance", "Resonance" }), one ({ "contour", "Envelope" }), one ({ "track", "Key track" }) },
        { envelope ("filter", "Filter envelope"), one ({ "filterAttack", "Attack" }), one ({ "filterDecay", "Decay" }), one ({ "filterSustain", "Sustain" }), one ({ "filterRelease", "Release" }) },
        { envelope ("loud", "Loudness envelope"), one ({ "loudAttack", "Attack" }), one ({ "loudDecay", "Decay" }), one ({ "loudSustain", "Sustain" }), one ({ "loudRelease", "Release" }) } };

    Section movement { "Movement, with the mod wheel", 358.0f, {} }, second { "Second movement", 186.0f, {} }, voicing { "Voices", 310.0f, {} }, output { "Output", 128.0f, {} };
    movement.columns = { 110, 58, 58, 58, 58 };
    movement.grid = { { two ({ "modSource", "", { "LFO", "Osc 3", "Noise", "S & H" } }, { "lfoShape", "", { "Smooth", "Square" } }),
                        one ({ "lfoRate", "LFO speed" }), one ({ "modPitch", "To pitch" }), one ({ "modFilter", "To filter" }), one ({ "modBase", "No wheel" }) } };
    second.columns = { 110, 60 };
    second.grid = { { two ({ "bus2Source", "", { "Off", "LFO", "Osc 3", "Noise", "S & H", "Filter env" } },
                           { "bus2To", "", { "Pitch", "Osc 2", "Osc 3", "Filter", "Variable", "LFO speed" } }), one ({ "bus2Amount", "Amount" }) } };
    voicing.columns = { 117, 59, 59, 59 };
    voicing.grid = { { two ({ "voices", "", { "One note", "Unison", "Chords" } }, { "priority", "", { "Newest key", "Lowest key", "Highest key" } }),
                       one ({ "spread", "Spread" }), one ({ "glide", "Glide" }), one ({ "touch", "Touch" }) } };
    output.columns = { 56, 56 };
    output.grid = { { one ({ "drift", "Drift" }), one ({ "volume", "Volume" }) } };

    return { { "Sound", { { oscillators, mixer, filter }, { movement, second, voicing, output } } } };
}

//==============================================================================
/** A falling ramp and a triangle, without the sharp corners that would fold back as whistles. */
static float saw (float phase, float step)
{
    auto x = 1.0f - 2.0f * phase;
    if (phase < step)             { const auto t = phase / step;          x -= 1.0f - t * (2.0f - t); }
    else if (phase > 1.0f - step) { const auto t = (phase - 1.0f) / step; x += 1.0f + t * (2.0f + t); }
    return x;
}

static float triangle (float phase, float step)
{
    const auto round = [step] (float away) // how near a corner is, either side of it
    {
        const auto t = 1.0f - std::abs (away) / step;
        return t > 0.0f ? 8.0f * step * t * t * t / 6.0f : 0.0f;
    };
    return 1.0f - 4.0f * std::abs (phase - 0.5f) + round (phase < 0.5f ? phase : phase - 1.0f) - round (phase - 0.5f);
}

static float pulse (float phase, float step, float width)
{
    auto other = phase + 1.0f - width;
    if (other >= 1.0f) other -= 1.0f;
    return saw (phase, step) - saw (other, step);
}

/** Triangle at 0, saw at a third, square at two thirds and a narrow pulse at the end, each giving way to the next. */
static float variable (float phase, float step, float at)
{
    at = juce::jlimit (0.0f, 1.0f, at) * 3.0f;
    if (at < 1.0f) return triangle (phase, step) * (1.0f - at) + saw (phase, step) * at;
    if (at < 2.0f) return saw (phase, step) * (2.0f - at) + 0.8f * pulse (phase, step, 0.5f) * (at - 1.0f);
    return 0.85f * pulse (phase, step, 0.5f - 0.44f * (at - 2.0f));
}

static float shape (int wave, float phase, float step, float sweep)
{
    switch (wave)
    {
        case 0:  return triangle (phase, step);
        case 1:  return 0.5f * (triangle (phase, step) + saw (phase, step));
        case 2:  return saw (phase, step);
        case 3:  return 0.8f * pulse (phase, step, 0.5f);
        case 4:  return 0.8f * pulse (phase, step, 0.3f);
        case 6:  return variable (phase, step, sweep);
        default: return 0.9f * pulse (phase, step, 0.12f);
    }
}

float LadderModule::Oscillator::next (float step, float fadeStep)
{
    // jlimit lets NaN through, and a phase that isn't a number would stay that way and silence the voice for good
    step = std::isfinite (step) ? juce::jlimit (1.0e-7f, 0.25f, step) : 1.0e-7f;
    if (! std::isfinite (phase)) phase = 0.0f; // seen once, on Linux with gcc 13; it would silence the voice for good
    phase += step;
    if (phase >= 1.0f) phase -= 1.0f;
    last = shape (wave, phase, step, sweep);
    if (changed < 1.0f)
    {
        last = shape (before, phase, step, sweep) * (1.0f - changed) + last * changed;
        changed = juce::jmin (1.0f, changed + fadeStep);
    }
    return last;
}

float LadderModule::Contour::next (bool gate)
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

float LadderModule::Ladder::next (float in, float g, float k, int poles, float room)
{
    // What the last stage will give depends on what goes in, which depends on that. Solved as
    // if nothing were bent, and then the input is bent, as it is by the first transistors.
    const auto h = 1.0f / (1.0f + g), G = g * h;
    const auto rest = h * (s[3] + G * (s[2] + G * (s[1] + G * s[0])));
    const auto u = (in - k * rest) / (1.0f + k * G * G * G * G);
    auto x = room == 1.0f ? std::tanh (u) : room * std::tanh (u / room), heard = 0.0f;
    for (size_t i = 0; i < s.size(); ++i)
    {
        auto& z = s[i];
        const auto v = (x - z) * G;
        x = v + z;
        z = x + v;
        if ((int) i == poles - 1) heard = x;
    }
    return heard;
}

float LadderModule::HighPass::next (float in, float g)
{
    // Two one-pole high-passes in a row, as the Voyager's high-pass has them
    const auto G = g / (1.0f + g);
    auto low = (in - a) * G + a;
    a = low + (in - a) * G;
    const auto first = in - low;
    low = (first - b) * G + b;
    b = low + (first - b) * G;
    return first - low;
}

//==============================================================================
void LadderModule::prepareToPlay (double sr, int)
{
    rate = 2.0f * (float) sr;
    bend = wheel = 0.0f;
    pedal = false;
    fresh = true;
    mode = voiceMode->choiceIndex();
    for (size_t v = 0; v < voices.size(); ++v)
    {
        voices[v] = {};
        for (size_t i = 0; i < 3; ++i)
        {
            // Voices that started together would sound like one
            auto& o = voices[v].oscillators[i];
            o.phase = std::fmod (0.31f * (float) i + 0.618f * (float) v, 1.0f);
            o.drift = 0.7f * std::sin (2.3f * (float) (3 * v + i + 1));
            o.wave = o.before = wave[i]->choiceIndex();
        }
    }
    reset();
}

void LadderModule::reset()
{
    numHeld = 0;
    for (auto& v : voices) rest (v);
    for (auto& h : history) h.fill (0.0f);
    dc.fill (0.0f);
    quiet = 1 << 20;
}

void LadderModule::rest (Voice& v)
{
    v.gate = v.sounding = false;
    v.filterContour.level = v.loudContour.level = 0.0f;
    v.ladder = v.second = {};
    v.highPass = {};
    v.fedBack = 0.0f;
    for (auto& o : v.oscillators)
        if (! std::isfinite (o.phase) || ! std::isfinite (o.last) || ! std::isfinite (o.drift)) o.phase = o.last = o.drift = 0.0f;
}

void LadderModule::start (Voice& v, int key, int strength)
{
    v.key = key;
    v.goal = (float) key;
    v.velocity = (float) strength / 127.0f;
    if (! v.sounding)
    {
        v.note = glide->get() <= 0.0f ? v.goal : lastNote;
        v.struck = v.velocity;
    }
    v.filterContour.rising = v.loudContour.rising = true;
    v.gate = v.sounding = true;
    v.age = ++strikes;
}

void LadderModule::playKey (int key, int strength)
{
    // The same key again, else a resting voice, else the one that was let go or struck first
    auto* best = &voices[0];
    const auto rank = [key] (const Voice& v) { return v.sounding && v.key == key ? 0 : ! v.sounding ? 1 : ! v.gate ? 2 : 3; };
    for (auto& v : voices)
        if (const auto a = rank (v), b = rank (*best); a < b || (a == b && v.age < best->age)) best = &v;
    start (*best, key, strength);
    lastNote = (float) key;
}

void LadderModule::releaseUnheld()
{
    for (auto& v : voices)
        if (v.gate && std::none_of (held.begin(), held.begin() + numHeld, [&] (const Held& h) { return h.key == v.key; })) v.gate = false;
}

void LadderModule::pickNote (bool pressed)
{
    if (numHeld == 0) { for (auto& v : voices) v.gate = false; return; }
    const auto* best = &held[(size_t) numHeld - 1];
    if (const auto p = priority->choiceIndex(); p > 0)
        for (int i = 0; i < numHeld; ++i)
            if (const auto& h = held[(size_t) i]; p == 1 ? h.key < best->key : h.key > best->key) best = &h;

    for (int i = 0; i < (mode == unison ? unisonVoices : 1); ++i)
    {
        auto& v = voices[(size_t) i];
        const auto changed = (float) best->key != v.goal;
        if (pressed && (! v.gate || (retrigger->isOn() && changed))) start (v, best->key, best->velocity);
        v.key = best->key;
        v.goal = (float) best->key;
    }
    lastNote = (float) best->key;
}

void LadderModule::handle (const juce::MidiMessage& m)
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

void LadderModule::updateContours()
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

void LadderModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const auto total = buffer.getNumSamples();
    float* out[] { buffer.getWritePointer (0), buffer.getWritePointer (1) };

    if (const auto m = voiceMode->choiceIndex(); m != mode)
    {
        mode = m;
        numHeld = 0;
        for (auto& v : voices) v.gate = false; // they fade as they would when let go
    }
    const auto wide = mode == oneNote ? 0.0f : spread->get();
    for (size_t i = 0; i < voices.size(); ++i)
    {
        static constexpr float tunes[] { -0.21f, 0.17f, -0.07f, 0.1f }, places[] { -0.9f, 0.9f, 0.35f, -0.35f, 0.6f, -0.6f, 0.1f, -0.1f };
        auto& v = voices[i];
        v.detune = mode == unison && i < unisonVoices ? tunes[i] * wide * 1.4f : 0.0f;
        const auto angle = juce::MathConstants<float>::pi * 0.25f * (1.0f + wide * places[i]), share = mode == oneNote ? 1.0f : mode == unison ? 0.55f : 0.7f;
        v.left = 1.41421356f * share * std::cos (angle);
        v.right = 1.41421356f * share * std::sin (angle);
    }

    updateContours();
    const auto b2 = bus2Amount->get(), room = rings->isOn() ? 2.8f : 1.0f; // how far the filter goes before it bends: as loud as it can ring by itself. It starts at once then, too
    const std::array<float, 20> set { level[0]->get(), level[1]->get(), level[2]->get(), noise->get(), feedback->get(),
                                      std::log2 (cutoff->natural()), resonance->get(), contour->get(), track->get(),
                                      modPitch->get() * modPitch->get() * 12.0f, modFilter->get() * 3.0f, modBase->get(),
                                      tune[1]->natural(), tune[2]->natural(),
                                      fm->get() * fm->get() * 4.0f, spacing->natural(), b2,
                                      sweep[0]->get(), sweep[1]->get(), sweep[2]->get() };
    if (std::exchange (fresh, false)) now = set;
    static constexpr float octaves[] { -72.0f, -24.0f, -12.0f, 0.0f, 12.0f, 24.0f };
    float shift[3];
    for (size_t i = 0; i < 3; ++i)
    {
        shift[i] = octaves[range[i]->choiceIndex()];
        for (auto& v : voices)
        {
            auto& o = v.oscillators[i];
            const auto w = wave[i]->choiceIndex();
            if (! v.sounding) { o.wave = w; o.changed = 1.0f; }
            else if (w != o.wave && o.changed >= 1.0f) { o.before = o.wave; o.wave = w; o.changed = 0.0f; }
        }
    }
    const auto pi = juce::MathConstants<float>::pi;
    const auto fade = 1.0f / (0.006f * rate), knob = 1.0f - std::exp (-2.0f / (0.012f * rate));
    const auto slide = glide->get() <= 0.0f ? 1.0f : 1.0f - std::exp (-4.0f / (glide->natural() * 0.001f * 0.5f * rate));
    const auto source = modSource->choiceIndex();
    const auto filters = filterMode->choiceIndex(), poles = 4 - slope->choiceIndex(), syncs = sync->isOn() ? 1 : 0;
    const auto from2 = bus2Source->choiceIndex(), to2 = bus2To->choiceIndex();
    const auto square = lfoShape->choiceIndex() == 1, isPink = noiseColour->choiceIndex() == 1, follows = follow3->isOn();
    const auto lfoStep = lfoRate->natural() / (0.5f * rate), touchNow = touch->get(), driftNow = drift->get() * 0.09f;
    const auto loud = 0.42f * juce::Decibels::decibelsToGain (volume->natural());
    const auto wander = std::sqrt (2.0f / rate), forget = 2.0f / rate, blockDc = 1.0f - std::exp (-2.0f * pi * 8.0f * 2.0f / rate);

    auto event = midi.begin();
    for (int i = 0; i < total; ++i)
    {
        for (; event != midi.end() && (*event).samplePosition <= i; ++event) handle ((*event).getMessage());

        for (size_t k = 0; k < now.size(); ++k) now[k] += (set[k] - now[k]) * knob;
        // The second bus may speed the LFO up or slow it down, from what all voices share
        const auto shared2 = from2 == 1 ? std::sin (2.0f * pi * lfo) : from2 == 3 || from2 == 4 ? held3 : 0.0f;
        lfo += lfoStep * (to2 == 5 && from2 > 0 ? std::exp2 (3.0f * now[16] * shared2) : 1.0f);
        if (lfo >= 1.0f)
        {
            lfo -= std::floor (lfo);
            seed = seed * 1664525u + 1013904223u;
            held3 = (float) (juce::int32) seed * 4.6566129e-10f;
        }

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

        // Shared by all voices.
        const auto lfoNow = square ? (lfo < 0.5f ? 1.0f : -1.0f) : std::sin (2.0f * pi * lfo);
        const auto amount = juce::jmin (1.0f, now[11] + wheel);
        float white[2], hiss[2], slow = 0.0f;
        for (int half = 0; half < 2; ++half)
        {
            seed = seed * 1664525u + 1013904223u;
            white[half] = (float) (juce::int32) seed * 4.6566129e-10f;
            // Three slow filters add up to about three decibels an octave
            pink[0] = 0.99765f * pink[0] + white[half] * 0.0990460f;
            pink[1] = 0.96300f * pink[1] + white[half] * 0.2965164f;
            pink[2] = 0.57000f * pink[2] + white[half] * 1.0526913f;
            slow = 0.35f * (pink[0] + pink[1]);
            hiss[half] = isPink ? 0.35f * (pink[0] + pink[1] + pink[2] + white[half] * 0.1848f) : white[half];
        }

        float sums[2][2] {};
        for (auto& v : voices)
        {
            if (! v.sounding) continue;
            v.note += (v.goal - v.note) * slide;
            v.struck += (v.velocity - v.struck) * knob * 4.0f;
            const auto moving = amount * (source == 0 ? lfoNow : source == 1 ? v.oscillators[2].last : source == 2 ? slow : held3);
            // The second bus, always on
            const auto bus = from2 == 0 ? 0.0f
                           : now[16] * (from2 == 1 ? lfoNow : from2 == 2 ? v.oscillators[2].last : from2 == 3 ? slow : from2 == 4 ? held3 : v.filterContour.level);
            const auto base = v.note + v.detune + bend - 69.0f + (to2 == 0 ? bus * now[16] * 12.0f : 0.0f);

            float step[3];
            for (size_t o = 0; o < 3; ++o)
            {
                auto& osc = v.oscillators[o];
                seed = seed * 1664525u + 1013904223u;
                osc.drift += (float) (juce::int32) seed * 4.6566129e-10f * wander - osc.drift * forget;
                auto pitch = (o == 2 && ! follows ? 60.0f - 69.0f : base) + shift[o] + osc.drift * driftNow;
                if (o > 0) pitch += now[11 + o];
                if ((to2 == 1 && o == 1) || (to2 == 2 && o == 2)) pitch += bus * now[16] * 12.0f;
                v.oscillators[o].sweep = juce::jlimit (0.0f, 1.0f, now[17 + o] + (to2 == 4 ? bus : 0.0f));
                if (o < 2 || source != 1) pitch += moving * now[9]; // a source doesn't move itself
                step[o] = 440.0f * std::exp2 (pitch / 12.0f) / rate;
            }
            const auto octave = now[5] + v.filterContour.level * (1.0f - touchNow * 0.6f * (1.0f - v.struck)) * now[7] * 8.0f
                              + now[8] * (v.note + bend - 60.0f) / 12.0f + moving * now[10] + (to2 == 3 ? bus * 3.0f : 0.0f);
            const auto cut = [&] (float o) { return std::tan (pi * juce::jlimit (10.0f, 0.22f * rate, std::exp2 (o)) / rate); };
            // Side by side, the two are spaced either way of the cutoff; a high-pass sits two octaves below the low-pass, moved by spacing
            const auto g = cut (filters == twoLowPass ? octave - 0.5f * now[15] : octave);
            const auto g2 = filters == twoLowPass ? cut (octave + 0.5f * now[15]) : filters == highAndLow ? cut (octave - 2.0f + now[15]) : 0.0f;
            const auto k = (room > 1.0f ? 5.2f : 4.6f) * now[6], strength = 1.0f - touchNow * (1.0f - v.struck);

            for (int half = 0; half < 2; ++half)
            {
                auto mix = 0.0f;
                {
                    // Linear FM from oscillator 3, and oscillator 2 starting over with each cycle of oscillator 1
                    auto& o1 = v.oscillators[0];
                    auto& o2 = v.oscillators[1];
                    const auto step1 = now[14] > 0.0f ? juce::jmax (1.0e-7f, step[0] * (1.0f + now[14] * v.oscillators[2].last)) : step[0];
                    mix += o1.next (step1, fade) * now[0];
                    if (syncs != 0 && o1.phase < step1) o2.phase = juce::jlimit (0.0f, 0.999f, o1.phase / step1 * step[1]) - step[1];
                    mix += o2.next (step[1], fade) * now[1];
                    mix += v.oscillators[2].next (step[2], fade) * now[2];
                }
                mix += hiss[half] * now[3] * 0.8f;
                mix = 0.55f * mix + v.fedBack * now[4] * 2.2f; // the output into the mixer, as with a cable from the headphones

                v.filterContour.next (v.gate);
                const auto in = mix * (1.0f + 0.5f * k) + white[half] * (room > 1.0f ? 2.0e-3f : 1.0e-5f); // most of the bass stays when it resonates
                float y = 0.0f, y2 = 0.0f;
                if (filters == twoLowPass)
                {
                    y = v.ladder.next (in, g, k, poles, room);
                    y2 = v.second.next (in, g2, k, poles, room);
                }
                else
                {
                    y = y2 = v.ladder.next (filters == highAndLow ? v.highPass.next (in, g2) : in, g, k, poles, room);
                }
                const auto gain = v.loudContour.next (v.gate) * strength;
                v.fedBack = std::tanh (0.75f * (y + y2) * gain);
                sums[0][half] += y * gain * v.left;
                sums[1][half] += y2 * gain * v.right;
            }
        }

        at = (at + 2) & 63;
        for (size_t ch = 0; ch < 2; ++ch)
        {
            auto& h = history[ch];
            h[(size_t) ((at - 1) & 63)] = sums[ch][0];
            h[(size_t) at] = sums[ch][1];
            float sum = 0.0f;
            for (int t = 0; t < taps; ++t) sum += kernel[(size_t) t] * h[(size_t) ((at - t) & 63)];
            dc[ch] += (sum - dc[ch]) * blockDc;
            out[ch][i] = (sum - dc[ch]) * loud;
        }
    }
    for (; event != midi.end(); ++event) handle ((*event).getMessage());
}

//==============================================================================
const std::vector<LadderSound>& ladderSounds()
{
    enum { slow, ft32, ft16, ft8, ft4, ft2 };
    enum { tri, shark, sawtooth, square, wide, narrow, variableWave };
    enum { busOff, busLfo, busOsc3, busNoise, busHold, busEnvelope };
    enum { toPitch, toOsc2, toOsc3, toFilter, toWave, toLfo };
    static const std::vector<LadderSound> sounds {
        { "Fat Bass", "3-Osc basses", { { "range1", ft16 }, { "range2", ft16 }, { "range3", ft32 }, { "cutoff", 220 }, { "resonance", 0.25f }, { "contour", 0.38f },
            { "filterDecay", 450 }, { "filterSustain", 0.15f }, { "loudSustain", 0.85f }, { "loudRelease", 80 } } },
        { "Round Bass", "3-Osc basses", { { "range1", ft16 }, { "wave1", tri }, { "range2", ft16 }, { "wave2", square }, { "level2", 0.4f }, { "level3", 0 }, { "cutoff", 260 },
            { "resonance", 0.1f }, { "contour", 0.22f }, { "filterDecay", 300 }, { "filterSustain", 0.1f }, { "volume", 5 } } },
        { "Funk Bass", "3-Osc basses", { { "range1", ft16 }, { "wave1", square }, { "range2", ft16 }, { "level3", 0 }, { "cutoff", 180 }, { "resonance", 0.6f }, { "contour", 0.5f },
            { "filterDecay", 230 }, { "filterSustain", 0.05f }, { "loudDecay", 500 }, { "loudSustain", 0.5f }, { "loudRelease", 60 }, { "touch", 0.5f }, { "retrigger", 1 }, { "volume", 4 } } },
        { "Growling Bass", "3-Osc basses", { { "range1", ft16 }, { "range2", ft32 }, { "wave2", wide }, { "range3", ft16 }, { "feedback", 0.7f }, { "cutoff", 320 }, { "resonance", 0.35f },
            { "contour", 0.35f }, { "filterDecay", 700 }, { "filterSustain", 0.3f } } },
        { "Deep Sub", "3-Osc basses", { { "range1", ft16 }, { "wave1", tri }, { "range2", ft32 }, { "wave2", tri }, { "level2", 0.5f }, { "level3", 0 }, { "cutoff", 400 }, { "contour", 0 },
            { "resonance", 0 }, { "loudAttack", 6 }, { "loudSustain", 1 }, { "volume", 3 } } },
        { "Pedal Organ Bass", "3-Osc basses", { { "range1", ft32 }, { "wave1", square }, { "range2", ft16 }, { "wave2", tri }, { "range3", ft8 }, { "wave3", tri }, { "level3", 0.3f }, { "cutoff", 600 },
            { "contour", 0.08f }, { "resonance", 0.05f }, { "loudSustain", 1 }, { "volume", 1 } } },

        { "Classic Lead", "3-Osc leads", { { "cutoff", 1400 }, { "resonance", 0.3f }, { "contour", 0.3f }, { "filterDecay", 900 }, { "filterSustain", 0.5f }, { "glide", 60 }, { "loudSustain", 0.9f },
            { "loudRelease", 180 } } },
        { "Solo Square", "3-Osc leads", { { "wave1", square }, { "wave2", square }, { "level2", 0.5f }, { "level3", 0 }, { "cutoff", 1800 }, { "resonance", 0.15f }, { "contour", 0.15f },
            { "glide", 90 }, { "loudSustain", 1 }, { "modPitch", 0.22f }, { "volume", 1 } } },
        { "Wide Fifths", "3-Osc leads", { { "tune3", 7 }, { "level3", 0.7f }, { "cutoff", 1600 }, { "resonance", 0.25f }, { "contour", 0.3f }, { "filterSustain", 0.45f }, { "glide", 45 } } },
        { "Brass Solo", "3-Osc leads", { { "range3", ft16 }, { "cutoff", 420 }, { "resonance", 0.12f }, { "contour", 0.42f }, { "filterAttack", 70 }, { "filterDecay", 900 }, { "filterSustain", 0.6f },
            { "loudAttack", 25 }, { "loudSustain", 0.95f }, { "touch", 0.5f }, { "volume", 2 } } },
        { "Soft Flute", "3-Osc leads", { { "wave1", tri }, { "level2", 0 }, { "level3", 0 }, { "noise", 0.04f }, { "noiseColour", 1 }, { "cutoff", 1300 }, { "contour", 0.12f }, { "resonance", 0 },
            { "filterAttack", 40 }, { "loudAttack", 45 }, { "loudSustain", 1 }, { "modBase", 0.15f }, { "modPitch", 0.2f }, { "volume", 6 } } },
        { "Singing Filter", "3-Osc leads", { { "wave1", tri }, { "level1", 0.12f }, { "level2", 0 }, { "level3", 0 }, { "cutoff", 523 }, { "resonance", 1 }, { "track", 1 }, { "contour", 0 },
            { "glide", 120 }, { "loudAttack", 30 }, { "loudSustain", 1 }, { "modPitch", 0 }, { "modFilter", 0.02f }, { "volume", 7 } } },
        { "Screamer", "3-Osc leads", { { "range2", ft4 }, { "feedback", 0.9f }, { "cutoff", 1500 }, { "resonance", 0.55f }, { "contour", 0.35f }, { "filterSustain", 0.6f }, { "glide", 50 } } },
        { "Quick Pluck", "3-Osc leads", { { "wave2", narrow }, { "range3", ft4 }, { "level3", 0.3f }, { "cutoff", 300 }, { "resonance", 0.4f }, { "contour", 0.55f }, { "filterDecay", 180 }, { "filterSustain", 0 },
            { "loudDecay", 450 }, { "loudSustain", 0 }, { "loudRelease", 250 }, { "retrigger", 1 }, { "touch", 0.5f }, { "volume", 6 } } },

        { "Wall of Saws", "3-Osc leads", { { "voices", 1 }, { "spread", 0.7f }, { "range3", ft4 }, { "level3", 0.35f }, { "cutoff", 2600 }, { "resonance", 0.15f }, { "contour", 0.25f }, { "filterSustain", 0.6f },
            { "glide", 50 }, { "loudSustain", 0.95f }, { "loudRelease", 220 }, { "volume", -1 } } },
        { "Enormous Bass", "3-Osc basses", { { "voices", 1 }, { "spread", 0.3f }, { "range1", ft16 }, { "range2", ft16 }, { "wave2", square }, { "range3", ft32 }, { "cutoff", 240 }, { "resonance", 0.25f },
            { "contour", 0.4f }, { "filterDecay", 600 }, { "filterSustain", 0.2f }, { "loudRelease", 90 } } },

        { "Warm Chords", "3-Osc chords", { { "voices", 2 }, { "spread", 0.5f }, { "range3", ft16 }, { "level3", 0.35f }, { "cutoff", 700 }, { "resonance", 0.1f }, { "contour", 0.25f }, { "filterDecay", 1200 },
            { "filterSustain", 0.35f }, { "loudAttack", 15 }, { "loudRelease", 350 } } },
        { "Slow Pad", "3-Osc chords", { { "voices", 2 }, { "spread", 0.9f }, { "wave2", wide }, { "range3", ft4 }, { "level3", 0.2f }, { "cutoff", 420 }, { "resonance", 0.15f }, { "contour", 0.3f }, { "filterAttack", 1500 },
            { "filterDecay", 4000 }, { "filterSustain", 0.6f }, { "filterRelease", 1500 }, { "loudAttack", 500 }, { "loudSustain", 1 }, { "loudRelease", 1600 }, { "drift", 0.7f }, { "touch", 0.15f }, { "volume", 2 } } },
        { "Brass Section", "3-Osc chords", { { "voices", 2 }, { "spread", 0.6f }, { "level3", 0.5f }, { "cutoff", 350 }, { "resonance", 0.08f }, { "contour", 0.45f }, { "filterAttack", 45 }, { "filterDecay", 700 },
            { "filterSustain", 0.6f }, { "loudAttack", 12 }, { "loudSustain", 0.9f }, { "loudRelease", 160 }, { "touch", 0.55f } } },
        { "Analog Keys", "3-Osc chords", { { "voices", 2 }, { "wave1", narrow }, { "wave2", tri }, { "level3", 0 }, { "cutoff", 650 }, { "resonance", 0.15f }, { "contour", 0.35f }, { "filterDecay", 600 }, { "filterSustain", 0.1f },
            { "loudDecay", 1800 }, { "loudSustain", 0.2f }, { "loudRelease", 250 }, { "touch", 0.65f }, { "volume", 6 } } },
        { "Glassy Plucks", "3-Osc chords", { { "voices", 2 }, { "spread", 0.8f }, { "wave1", shark }, { "wave2", shark }, { "range3", ft2 }, { "wave3", tri }, { "level3", 0.2f }, { "cutoff", 400 }, { "resonance", 0.45f },
            { "contour", 0.5f }, { "filterDecay", 260 }, { "filterSustain", 0 }, { "loudDecay", 900 }, { "loudSustain", 0 }, { "loudRelease", 700 }, { "touch", 0.5f }, { "volume", 8 } } },

        { "Metal Bark", "3-Osc effects", { { "range3", ft2 }, { "tune3", 4.3f }, { "level3", 0 }, { "modSource", 1 }, { "modBase", 0.6f }, { "modPitch", 0 }, { "modFilter", 0.8f }, { "cutoff", 700 }, { "resonance", 0.5f },
            { "contour", 0.35f }, { "filterSustain", 0.2f } } },
        { "Wobble", "3-Osc effects", { { "range1", ft16 }, { "range2", ft16 }, { "cutoff", 500 }, { "resonance", 0.45f }, { "contour", 0 }, { "lfoRate", 3 }, { "modBase", 0.7f }, { "modPitch", 0 }, { "modFilter", 0.7f },
            { "loudSustain", 1 } } },
        { "Wind", "3-Osc effects", { { "level1", 0 }, { "level2", 0 }, { "level3", 0 }, { "noise", 1 }, { "noiseColour", 1 }, { "cutoff", 700 }, { "resonance", 0.85f }, { "contour", 0 }, { "track", 1 }, { "modSource", 2 }, { "modBase", 0.3f },
            { "modFilter", 0.4f }, { "modPitch", 0 }, { "loudAttack", 600 }, { "loudSustain", 1 }, { "loudRelease", 1200 }, { "volume", 4 } } },
        { "Drum Tom", "3-Osc effects", { { "level1", 0.1f }, { "wave1", tri }, { "level2", 0 }, { "level3", 0 }, { "noise", 0.1f }, { "cutoff", 90 }, { "resonance", 1 }, { "track", 1 }, { "contour", 0.22f }, { "filterDecay", 160 },
            { "filterSustain", 0 }, { "loudDecay", 500 }, { "loudSustain", 0 }, { "loudRelease", 400 }, { "retrigger", 1 }, { "volume", 9 } } },

        // More of each
        { "Dub Bass", "3-Osc basses", { { "range1", ft16 }, { "wave1", tri }, { "range2", ft32 }, { "wave2", shark }, { "level2", 0.45f }, { "level3", 0 }, { "cutoff", 190 }, { "resonance", 0.15f }, { "contour", 0.12f },
            { "filterDecay", 250 }, { "filterSustain", 0.2f }, { "loudAttack", 4 }, { "loudSustain", 1 }, { "loudRelease", 140 }, { "volume", 6 } } },
        { "Picked Bass", "3-Osc basses", { { "range1", ft16 }, { "range2", ft16 }, { "wave2", narrow }, { "level2", 0.5f }, { "level3", 0 }, { "noise", 0.05f }, { "cutoff", 260 }, { "resonance", 0.2f }, { "contour", 0.5f },
            { "filterDecay", 120 }, { "filterSustain", 0.08f }, { "loudDecay", 900 }, { "loudSustain", 0.35f }, { "loudRelease", 70 }, { "retrigger", 1 }, { "touch", 0.6f }, { "volume", 5 } } },
        { "Octave Drive", "3-Osc basses", { { "range1", ft16 }, { "range2", ft8 }, { "level2", 0.45f }, { "range3", ft32 }, { "wave3", square }, { "feedback", 0.5f }, { "cutoff", 480 }, { "resonance", 0.3f }, { "contour", 0.4f },
            { "filterDecay", 350 }, { "filterSustain", 0.25f }, { "loudSustain", 0.9f }, { "loudRelease", 70 } } },
        { "Slow Opening Bass", "3-Osc basses", { { "range1", ft16 }, { "range2", ft16 }, { "wave2", wide }, { "range3", ft32 }, { "wave3", tri }, { "cutoff", 150 }, { "resonance", 0.4f }, { "contour", 0.45f }, { "filterAttack", 350 },
            { "filterDecay", 1500 }, { "filterSustain", 0.35f }, { "loudSustain", 0.95f }, { "loudRelease", 120 }, { "volume", 3 } } },
        { "Nasal Bass", "3-Osc basses", { { "range1", ft16 }, { "wave1", narrow }, { "range2", ft16 }, { "wave2", narrow }, { "tune2", 0.12f }, { "range3", ft32 }, { "wave3", square }, { "level3", 0.5f }, { "cutoff", 700 }, { "resonance", 0.35f },
            { "contour", 0.25f }, { "filterDecay", 500 }, { "filterSustain", 0.3f }, { "loudRelease", 80 }, { "volume", 3 } } },
        { "Whale Bass", "3-Osc basses", { { "voices", 1 }, { "spread", 0.15f }, { "range1", ft32 }, { "range2", ft16 }, { "wave2", tri }, { "range3", ft32 }, { "wave3", square }, { "cutoff", 160 }, { "resonance", 0.3f }, { "contour", 0.3f },
            { "filterDecay", 900 }, { "filterSustain", 0.3f }, { "glide", 110 }, { "loudSustain", 1 }, { "loudRelease", 200 }, { "volume", 4 } } },

        { "Progressive Lead", "3-Osc leads", { { "range2", ft8 }, { "tune2", 0.09f }, { "range3", ft16 }, { "level3", 0.4f }, { "cutoff", 2200 }, { "resonance", 0.35f }, { "contour", 0.35f }, { "filterDecay", 1400 }, { "filterSustain", 0.35f },
            { "glide", 85 }, { "loudSustain", 0.95f }, { "loudRelease", 260 }, { "modPitch", 0.25f } } },
        { "Reed Lead", "3-Osc leads", { { "wave1", narrow }, { "wave2", wide }, { "level2", 0.35f }, { "level3", 0 }, { "cutoff", 1500 }, { "resonance", 0.2f }, { "contour", 0.2f }, { "filterAttack", 30 }, { "filterSustain", 0.6f },
            { "loudAttack", 25 }, { "loudSustain", 1 }, { "modBase", 0.12f }, { "modPitch", 0.2f }, { "volume", 4 } } },
        { "Octave Stack", "3-Osc leads", { { "range1", ft16 }, { "range2", ft8 }, { "range3", ft4 }, { "level3", 0.5f }, { "wave3", square }, { "cutoff", 1900 }, { "resonance", 0.2f }, { "contour", 0.25f }, { "filterSustain", 0.5f },
            { "glide", 35 }, { "loudSustain", 0.95f }, { "loudRelease", 150 } } },
        { "Crying Lead", "3-Osc leads", { { "wave1", shark }, { "wave2", sawtooth }, { "level2", 0.35f }, { "level3", 0 }, { "cutoff", 750 }, { "resonance", 0.72f }, { "track", 0.8f }, { "contour", 0.3f }, { "filterAttack", 120 },
            { "filterDecay", 900 }, { "filterSustain", 0.3f }, { "glide", 130 }, { "loudSustain", 1 }, { "loudRelease", 300 }, { "modPitch", 0.3f }, { "volume", 3 } } },
        { "Minor Third Lead", "3-Osc leads", { { "tune3", 3 }, { "level3", 0.6f }, { "wave3", square }, { "cutoff", 1300 }, { "resonance", 0.3f }, { "contour", 0.35f }, { "filterDecay", 600 }, { "filterSustain", 0.4f }, { "loudRelease", 180 } } },
        { "Fast Sequence", "3-Osc leads", { { "range2", ft16 }, { "wave2", square }, { "level2", 0.5f }, { "level3", 0 }, { "cutoff", 350 }, { "resonance", 0.5f }, { "contour", 0.45f }, { "filterDecay", 140 }, { "filterSustain", 0.05f },
            { "loudDecay", 260 }, { "loudSustain", 0.2f }, { "loudRelease", 90 }, { "retrigger", 1 }, { "touch", 0.5f }, { "volume", 6 } } },

        { "Dark Strings", "3-Osc chords", { { "voices", 2 }, { "spread", 0.8f }, { "range3", ft16 }, { "wave3", sawtooth }, { "level3", 0.4f }, { "cutoff", 950 }, { "resonance", 0.05f }, { "contour", 0.12f }, { "filterAttack", 600 },
            { "filterSustain", 0.8f }, { "loudAttack", 280 }, { "loudSustain", 1 }, { "loudRelease", 900 }, { "drift", 0.6f }, { "touch", 0.2f }, { "volume", 1 } } },
        { "Hollow Chords", "3-Osc chords", { { "voices", 2 }, { "spread", 0.5f }, { "wave1", square }, { "wave2", tri }, { "range2", ft4 }, { "level2", 0.4f }, { "level3", 0 }, { "cutoff", 900 }, { "resonance", 0.2f }, { "contour", 0.2f },
            { "filterDecay", 1500 }, { "filterSustain", 0.3f }, { "loudAttack", 20 }, { "loudRelease", 500 }, { "volume", 3 } } },
        { "Stab Chords", "3-Osc chords", { { "voices", 2 }, { "spread", 0.6f }, { "range3", ft4 }, { "level3", 0.35f }, { "cutoff", 450 }, { "resonance", 0.3f }, { "contour", 0.5f }, { "filterDecay", 220 }, { "filterSustain", 0.05f },
            { "loudDecay", 500 }, { "loudSustain", 0.15f }, { "loudRelease", 220 }, { "touch", 0.5f }, { "volume", 5.5f } } },
        { "Drawbar Chords", "3-Osc chords", { { "voices", 2 }, { "spread", 0.2f }, { "range1", ft16 }, { "wave1", tri }, { "range2", ft8 }, { "wave2", tri }, { "range3", ft4 }, { "wave3", tri }, { "cutoff", 3500 }, { "resonance", 0 }, { "contour", 0.05f },
            { "loudAttack", 3 }, { "loudSustain", 1 }, { "loudRelease", 60 }, { "touch", 0 }, { "modBase", 0.1f }, { "lfoRate", 6.5f }, { "volume", 1 } } },

        { "Siren", "3-Osc effects", { { "level2", 0 }, { "level3", 0 }, { "wave1", square }, { "cutoff", 2200 }, { "resonance", 0.3f }, { "contour", 0 }, { "lfoRate", 0.5f }, { "modBase", 0.8f }, { "modPitch", 0.85f }, { "loudAttack", 80 },
            { "loudSustain", 1 }, { "loudRelease", 600 }, { "volume", 2 } } },
        { "Broken Radio", "3-Osc effects", { { "range3", slow }, { "wave3", shark }, { "level3", 0 }, { "follow3", 0 }, { "modSource", 1 }, { "modBase", 0.7f }, { "modPitch", 0.1f }, { "modFilter", 0.7f }, { "noise", 0.35f }, { "level2", 0.2f },
            { "cutoff", 1100 }, { "resonance", 0.6f }, { "contour", 0.1f }, { "loudSustain", 1 }, { "loudRelease", 400 } } },
        { "Surf", "3-Osc effects", { { "level1", 0 }, { "level2", 0 }, { "level3", 0 }, { "noise", 1 }, { "cutoff", 1600 }, { "resonance", 0.1f }, { "contour", 0.1f }, { "track", 0.6f }, { "lfoRate", 0.15f }, { "modBase", 0.6f }, { "modPitch", 0 },
            { "modFilter", 0.6f }, { "loudAttack", 1200 }, { "loudSustain", 1 }, { "loudRelease", 2500 }, { "volume", 12 } } },
        // Sync, FM, the variable wave, the two filters and the second bus
        { "Sync Sweep Lead", "3-Osc leads", { { "sync", 1 }, { "range2", ft4 }, { "level1", 0 }, { "level2", 0.8f }, { "level3", 0 }, { "bus2Source", busEnvelope },
            { "bus2To", toOsc2 }, { "bus2Amount", 0.75f }, { "cutoff", 2400 }, { "resonance", 0.2f }, { "contour", 0.3f }, { "filterDecay", 900 }, { "filterSustain", 0.2f } } },
        { "Twin Filter Chords", "3-Osc chords", { { "voices", 2 }, { "spread", 0.5f }, { "filterMode", 1 }, { "spacing", 1.2f }, { "resonance", 0.55f }, { "cutoff", 700 },
            { "contour", 0.35f }, { "bus2Source", busLfo }, { "bus2To", toFilter }, { "bus2Amount", 0.3f }, { "lfoRate", 0.3f }, { "loudRelease", 500 } } },
        { "Variable Wave Pad", "3-Osc chords", { { "voices", 2 }, { "spread", 0.8f }, { "wave1", variableWave }, { "wave2", variableWave }, { "sweep1", 0.2f }, { "sweep2", 0.7f },
            { "level3", 0 }, { "bus2Source", busLfo }, { "bus2To", toWave }, { "bus2Amount", 0.45f }, { "lfoRate", 0.4f }, { "cutoff", 1500 }, { "contour", 0.15f },
            { "filterAttack", 600 }, { "filterSustain", 0.6f }, { "loudAttack", 400 }, { "loudSustain", 1 }, { "loudRelease", 900 } } },
        { "FM Clang", "3-Osc effects", { { "fm", 0.6f }, { "wave1", tri }, { "range3", ft4 }, { "wave3", tri }, { "tune3", 0.4f }, { "level2", 0 }, { "level3", 0 },
            { "cutoff", 4000 }, { "contour", 0.2f }, { "filterSustain", 0 }, { "loudDecay", 900 }, { "loudSustain", 0 }, { "loudRelease", 700 }, { "volume", 3 } } },
        { "Band Pluck", "3-Osc leads", { { "filterMode", 2 }, { "slope", 2 }, { "cutoff", 900 }, { "resonance", 0.5f }, { "contour", 0.5f }, { "filterDecay", 250 },
            { "filterSustain", 0 }, { "loudDecay", 600 }, { "loudSustain", 0.1f }, { "loudRelease", 200 }, { "volume", 4 } } },
        { "Random Bleeps", "3-Osc effects", { { "modSource", 3 }, { "modBase", 1 }, { "modFilter", 0.6f }, { "modPitch", 0 }, { "lfoRate", 8 }, { "cutoff", 600 },
            { "resonance", 0.7f }, { "contour", 0.1f }, { "loudSustain", 1 } } },

        { "Taxi Bass", "3-Osc basses", { { "range1", ft32 }, { "range2", ft16 }, { "range3", ft16 }, { "wave1", square }, { "wave2", shark }, { "level3", 0.3f },
            { "cutoff", 380 }, { "resonance", 0.1f }, { "contour", 0.25f }, { "filterDecay", 300 }, { "filterSustain", 0.2f }, { "loudDecay", 900 },
            { "loudSustain", 0.5f }, { "loudRelease", 80 } } },
        { "Sliding Doors", "3-Osc basses", { { "range1", ft16 }, { "wave1", narrow }, { "range2", ft16 }, { "wave2", narrow }, { "tune2", 0.12f }, { "level3", 0 },
            { "cutoff", 650 }, { "resonance", 0.45f }, { "contour", 0.3f }, { "filterDecay", 350 }, { "glide", 160 }, { "loudRelease", 140 } } },
        { "Bubble Bass", "3-Osc basses", { { "range1", ft16 }, { "wave1", tri }, { "level2", 0 }, { "level3", 0 }, { "cutoff", 260 }, { "resonance", 0.7f },
            { "contour", 0.6f }, { "filterDecay", 180 }, { "filterSustain", 0 }, { "loudDecay", 300 }, { "loudSustain", 0.35f }, { "retrigger", 1 }, { "level1", 1 } } },
        { "Rust Bass", "3-Osc basses", { { "range1", ft16 }, { "range2", ft16 }, { "tune2", -0.14f }, { "range3", ft32 }, { "wave3", square }, { "feedback", 0.75f },
            { "cutoff", 520 }, { "resonance", 0.15f }, { "contour", 0.3f }, { "filterDecay", 700 }, { "loudSustain", 1 } } },
        { "Hollow Log", "3-Osc basses", { { "range1", ft16 }, { "wave1", square }, { "range2", ft8 }, { "wave2", tri }, { "level2", 0.6f }, { "level3", 0 },
            { "filterMode", 2 }, { "spacing", -1 }, { "cutoff", 500 }, { "resonance", 0.35f }, { "contour", 0.3f }, { "filterDecay", 220 }, { "filterSustain", 0.1f },
            { "loudDecay", 500 }, { "loudSustain", 0.2f } } },
        { "Synced Slap", "3-Osc basses", { { "range1", ft16 }, { "sync", 1 }, { "range2", ft8 }, { "level1", 0.4f }, { "level2", 0.9f }, { "level3", 0 },
            { "bus2Source", busEnvelope }, { "bus2To", toOsc2 }, { "bus2Amount", 0.6f }, { "cutoff", 900 }, { "contour", 0.45f }, { "filterDecay", 170 },
            { "filterSustain", 0.05f }, { "loudDecay", 700 }, { "loudSustain", 0.4f }, { "retrigger", 1 } } },
        { "Slope Of Six", "3-Osc basses", { { "range1", ft16 }, { "range2", ft16 }, { "tune2", 0.1f }, { "range3", ft8 }, { "level3", 0.25f }, { "slope", 3 },
            { "cutoff", 160 }, { "resonance", 0 }, { "contour", 0.35f }, { "filterDecay", 600 }, { "filterSustain", 0.3f }, { "loudSustain", 0.9f } } },
        { "Two Speakers Bass", "3-Osc basses", { { "voices", 1 }, { "spread", 0.4f }, { "range1", ft16 }, { "range2", ft16 }, { "range3", ft32 }, { "level3", 0.7f },
            { "filterMode", 1 }, { "spacing", 0.8f }, { "cutoff", 300 }, { "resonance", 0.35f }, { "contour", 0.4f }, { "filterDecay", 260 }, { "filterSustain", 0.15f } } },
        { "Fifth Below", "3-Osc basses", { { "range1", ft16 }, { "range2", ft16 }, { "tune2", -5 }, { "level2", 0.5f }, { "range3", ft32 }, { "level3", 0.4f },
            { "cutoff", 480 }, { "resonance", 0.2f }, { "contour", 0.3f }, { "filterDecay", 420 }, { "filterSustain", 0.25f } } },
        { "Slow Magma", "3-Osc basses", { { "range1", ft32 }, { "range2", ft32 }, { "tune2", 0.09f }, { "wave3", wide }, { "range3", ft16 }, { "tune3", -0.07f },
            { "cutoff", 180 }, { "resonance", 0.4f }, { "contour", 0.1f }, { "bus2Source", busLfo }, { "bus2To", toFilter }, { "bus2Amount", 0.35f }, { "lfoRate", 0.2f },
            { "glide", 200 }, { "loudSustain", 1 }, { "loudRelease", 400 } } },

        { "Copper Lead", "3-Osc leads", { { "wave1", shark }, { "wave2", shark }, { "tune2", 0.07f }, { "range3", ft16 }, { "wave3", square }, { "level3", 0.3f },
            { "cutoff", 1400 }, { "resonance", 0.3f }, { "contour", 0.35f }, { "filterDecay", 700 }, { "glide", 45 }, { "modBase", 0.05f } } },
        { "Third Eye", "3-Osc leads", { { "tune2", 4 }, { "level2", 0.5f }, { "tune3", 7 }, { "level3", 0.45f }, { "cutoff", 1600 }, { "resonance", 0.25f },
            { "contour", 0.3f }, { "filterDecay", 900 }, { "glide", 60 }, { "loudSustain", 1 }, { "loudRelease", 250 } } },
        { "Theremin Ghost", "3-Osc leads", { { "wave1", tri }, { "level2", 0 }, { "level3", 0 }, { "cutoff", 2600 }, { "resonance", 0 }, { "contour", 0 },
            { "loudAttack", 90 }, { "loudSustain", 1 }, { "loudRelease", 300 }, { "glide", 260 }, { "modBase", 0.14f }, { "lfoRate", 6.2f }, { "touch", 0.1f } } },
        { "Razor Blade", "3-Osc leads", { { "wave1", narrow }, { "wave2", narrow }, { "tune2", 0.15f }, { "range3", ft4 }, { "wave3", sawtooth }, { "level3", 0.35f },
            { "cutoff", 4500 }, { "resonance", 0.4f }, { "contour", 0.2f }, { "filterDecay", 300 }, { "track", 0.7f } } },
        { "Whistling Kettle", "3-Osc leads", { { "level1", 0 }, { "level2", 0 }, { "level3", 0 }, { "noise", 0.6f }, { "noiseColour", 1 }, { "cutoff", 440 },
            { "track", 1 }, { "resonance", 0.96f }, { "rings", 1 }, { "contour", 0.02f }, { "loudAttack", 60 }, { "loudSustain", 1 }, { "loudRelease", 220 },
            { "glide", 90 }, { "modBase", 0.08f } } },
        { "Steam Organ Solo", "3-Osc leads", { { "wave1", square }, { "range2", ft4 }, { "wave2", square }, { "level2", 0.4f }, { "range3", ft2 }, { "wave3", square },
            { "level3", 0.2f }, { "cutoff", 3500 }, { "contour", 0.05f }, { "noise", 0.06f }, { "loudAttack", 12 }, { "loudSustain", 1 }, { "loudRelease", 70 },
            { "modBase", 0.12f }, { "lfoRate", 6.8f } } },
        { "Bent Metal Lead", "3-Osc leads", { { "fm", 0.25f }, { "wave1", tri }, { "range3", ft4 }, { "wave3", sawtooth }, { "tune3", 0.02f }, { "level3", 0 },
            { "level2", 0.3f }, { "cutoff", 2000 }, { "resonance", 0.3f }, { "contour", 0.35f }, { "filterDecay", 600 }, { "glide", 50 } } },
        { "Howling Sync", "3-Osc leads", { { "sync", 1 }, { "range2", ft4 }, { "level1", 0 }, { "level2", 0.9f }, { "level3", 0 }, { "bus2Source", busLfo },
            { "bus2To", toOsc2 }, { "bus2Amount", 0.7f }, { "lfoRate", 3.2f }, { "cutoff", 3800 }, { "resonance", 0.45f }, { "contour", 0.1f }, { "glide", 70 },
            { "loudSustain", 1 } } },
        { "Trumpet Tune", "3-Osc leads", { { "wave1", sawtooth }, { "wave2", shark }, { "tune2", 0.03f }, { "level3", 0 }, { "cutoff", 600 }, { "resonance", 0.12f },
            { "contour", 0.42f }, { "filterAttack", 70 }, { "filterDecay", 500 }, { "filterSustain", 0.6f }, { "loudAttack", 25 }, { "loudSustain", 0.95f },
            { "loudRelease", 120 }, { "modBase", 0.04f } } },
        { "Whole Band Lead", "3-Osc leads", { { "voices", 1 }, { "spread", 0.7f }, { "range2", ft8 }, { "tune2", 0.11f }, { "range3", ft4 }, { "tune3", -0.08f },
            { "cutoff", 2800 }, { "resonance", 0.15f }, { "contour", 0.3f }, { "filterDecay", 1200 }, { "filterSustain", 0.5f }, { "glide", 35 }, { "loudSustain", 1 },
            { "loudRelease", 280 } } },
        { "Quacking Solo", "3-Osc leads", { { "wave1", square }, { "wave2", narrow }, { "range2", ft16 }, { "level3", 0 }, { "filterMode", 2 }, { "spacing", 0.7f },
            { "cutoff", 700 }, { "resonance", 0.6f }, { "contour", 0.45f }, { "filterAttack", 35 }, { "filterDecay", 180 }, { "filterSustain", 0.25f }, { "glide", 30 },
            { "retrigger", 1 } } },
        { "Sixties Space", "3-Osc leads", { { "range1", ft4 }, { "wave1", square }, { "level2", 0 }, { "level3", 0 }, { "cutoff", 1800 }, { "resonance", 0.2f },
            { "contour", 0.1f }, { "loudAttack", 30 }, { "loudSustain", 1 }, { "loudRelease", 180 }, { "glide", 190 }, { "modBase", 0.2f }, { "lfoRate", 5.8f } } },
        { "Low Slung Solo", "3-Osc leads", { { "range1", ft16 }, { "range2", ft16 }, { "wave2", wide }, { "tune2", 0.08f }, { "range3", ft8 }, { "tune3", 0.03f },
            { "level3", 0.5f }, { "slope", 1 }, { "cutoff", 1100 }, { "resonance", 0.5f }, { "contour", 0.4f }, { "filterDecay", 1600 }, { "filterSustain", 0.2f },
            { "glide", 100 }, { "feedback", 0.3f } } },

        { "Leather Chords", "3-Osc chords", { { "voices", 2 }, { "spread", 0.35f }, { "wave1", wide }, { "wave2", wide }, { "tune2", 0.07f }, { "level3", 0 },
            { "cutoff", 700 }, { "resonance", 0.1f }, { "contour", 0.3f }, { "filterDecay", 900 }, { "filterSustain", 0.3f }, { "loudDecay", 1500 },
            { "loudSustain", 0.5f }, { "loudRelease", 220 } } },
        { "Cathedral Triangles", "3-Osc chords", { { "voices", 2 }, { "spread", 0.9f }, { "wave1", tri }, { "range1", ft16 }, { "wave2", tri }, { "range3", ft4 },
            { "wave3", shark }, { "level3", 0.3f }, { "cutoff", 2200 }, { "contour", 0 }, { "loudAttack", 700 }, { "loudSustain", 1 }, { "loudRelease", 2200 },
            { "modBase", 0.04f }, { "lfoRate", 4.5f } } },
        { "Pump Organ", "3-Osc chords", { { "voices", 2 }, { "spread", 0.25f }, { "wave1", narrow }, { "wave2", square }, { "range3", ft16 }, { "wave3", narrow },
            { "level3", 0.3f }, { "cutoff", 1900 }, { "contour", 0 }, { "resonance", 0.05f }, { "noise", 0.03f }, { "loudAttack", 45 }, { "loudSustain", 1 },
            { "loudRelease", 90 }, { "touch", 0.1f } } },
        { "Picked Harp", "3-Osc chords", { { "voices", 2 }, { "spread", 0.7f }, { "wave1", shark }, { "range2", ft4 }, { "wave2", tri }, { "level2", 0.35f },
            { "level3", 0 }, { "cutoff", 900 }, { "contour", 0.45f }, { "filterDecay", 350 }, { "filterSustain", 0 }, { "loudDecay", 1400 }, { "loudSustain", 0 },
            { "loudRelease", 900 }, { "touch", 0.6f } } },
        { "Nylon Dream", "3-Osc chords", { { "voices", 2 }, { "spread", 0.5f }, { "wave1", variableWave }, { "sweep1", 0.15f }, { "wave2", tri }, { "level2", 0.5f },
            { "level3", 0 }, { "slope", 2 }, { "cutoff", 500 }, { "resonance", 0.2f }, { "contour", 0.4f }, { "filterDecay", 280 }, { "filterSustain", 0.05f },
            { "loudDecay", 1100 }, { "loudSustain", 0.05f }, { "loudRelease", 350 }, { "touch", 0.55f } } },
        { "Slow Tide Chords", "3-Osc chords", { { "voices", 2 }, { "spread", 0.8f }, { "tune2", 0.12f }, { "range3", ft16 }, { "level3", 0.5f }, { "cutoff", 350 },
            { "resonance", 0.3f }, { "contour", 0.35f }, { "filterAttack", 2500 }, { "filterDecay", 5000 }, { "filterSustain", 0.4f }, { "loudAttack", 900 },
            { "loudSustain", 1 }, { "loudRelease", 2500 }, { "filterRelease", 2500 } } },
        { "Fifty Guitars", "3-Osc chords", { { "voices", 2 }, { "spread", 0.6f }, { "wave1", narrow }, { "wave2", narrow }, { "tune2", 0.14f }, { "range3", ft4 },
            { "wave3", narrow }, { "level3", 0.3f }, { "cutoff", 2800 }, { "contour", 0.2f }, { "filterDecay", 240 }, { "filterSustain", 0.3f }, { "loudDecay", 900 },
            { "loudSustain", 0.15f }, { "loudRelease", 160 }, { "feedback", 0.4f } } },
        { "Trembling Leaves", "3-Osc chords", { { "voices", 2 }, { "spread", 0.9f }, { "wave1", square }, { "tune2", 0.1f }, { "level3", 0 }, { "noise", 0.08f },
            { "modBase", 0.45f }, { "modPitch", 0 }, { "modFilter", 0.6f }, { "lfoRate", 7.5f }, { "cutoff", 1300 }, { "contour", 0.05f }, { "loudAttack", 350 },
            { "loudSustain", 1 }, { "loudRelease", 900 } } },
        { "Fourths In Fog", "3-Osc chords", { { "voices", 2 }, { "spread", 0.7f }, { "tune2", 5 }, { "level2", 0.45f }, { "level3", 0 }, { "cutoff", 800 },
            { "resonance", 0.2f }, { "contour", 0.15f }, { "filterAttack", 500 }, { "filterSustain", 0.7f }, { "loudAttack", 250 }, { "loudSustain", 1 },
            { "loudRelease", 1300 }, { "slope", 1 } } },
        { "Highpass Haze", "3-Osc chords", { { "voices", 2 }, { "spread", 0.9f }, { "filterMode", 2 }, { "spacing", -2 }, { "cutoff", 1300 }, { "resonance", 0.25f },
            { "tune2", 0.15f }, { "tune3", -0.13f }, { "contour", 0.1f }, { "bus2Source", busLfo }, { "bus2To", toFilter }, { "bus2Amount", 0.25f }, { "lfoRate", 0.15f },
            { "loudAttack", 600 }, { "loudSustain", 1 }, { "loudRelease", 1600 } } },
        { "Broken Clock Bells", "3-Osc chords", { { "voices", 2 }, { "spread", 0.8f }, { "fm", 0.45f }, { "wave1", tri }, { "range3", ft4 }, { "wave3", tri },
            { "tune3", 3.1f }, { "level3", 0 }, { "level2", 0 }, { "cutoff", 5000 }, { "contour", 0 }, { "loudDecay", 1800 }, { "loudSustain", 0 },
            { "loudRelease", 1500 }, { "touch", 0.5f } } },
        { "Snap Brass Chords", "3-Osc chords", { { "voices", 2 }, { "spread", 0.4f }, { "tune2", 0.06f }, { "range3", ft16 }, { "level3", 0.3f }, { "cutoff", 420 },
            { "resonance", 0.15f }, { "contour", 0.5f }, { "filterAttack", 18 }, { "filterDecay", 260 }, { "filterSustain", 0.25f }, { "loudDecay", 400 },
            { "loudSustain", 0.6f }, { "loudRelease", 100 } } },

        { "Clockwork Sequence", "3-Osc sequences", { { "wave1", square }, { "wave2", sawtooth }, { "tune2", 0.02f }, { "range3", ft16 }, { "level3", 0.4f },
            { "cutoff", 500 }, { "resonance", 0.4f }, { "contour", 0.45f }, { "filterDecay", 110 }, { "filterSustain", 0 }, { "loudDecay", 160 }, { "loudSustain", 0 },
            { "loudRelease", 60 }, { "retrigger", 1 } } },
        { "Berlin Night", "3-Osc sequences", { { "range1", ft16 }, { "range2", ft8 }, { "level2", 0.5f }, { "range3", ft16 }, { "tune3", 0.08f }, { "cutoff", 500 },
            { "resonance", 0.55f }, { "contour", 0.35f }, { "filterDecay", 180 }, { "filterSustain", 0.05f }, { "loudDecay", 330 }, { "loudSustain", 0.05f },
            { "loudRelease", 120 }, { "retrigger", 1 } } },
        { "Glass Marbles", "3-Osc sequences", { { "wave1", tri }, { "range1", ft4 }, { "range2", ft2 }, { "wave2", tri }, { "level2", 0.25f }, { "level3", 0 },
            { "cutoff", 2600 }, { "resonance", 0.5f }, { "contour", 0.3f }, { "filterDecay", 90 }, { "filterSustain", 0 }, { "loudDecay", 450 }, { "loudSustain", 0 },
            { "loudRelease", 200 }, { "retrigger", 1 }, { "track", 0.8f } } },
        { "Random Filter Run", "3-Osc sequences", { { "modSource", 3 }, { "modBase", 0.6f }, { "modPitch", 0 }, { "modFilter", 0.75f }, { "lfoRate", 8 },
            { "cutoff", 700 }, { "resonance", 0.6f }, { "contour", 0.2f }, { "filterDecay", 200 }, { "loudDecay", 300 }, { "loudSustain", 0.6f }, { "retrigger", 1 } } },
        { "Wooden Teeth", "3-Osc sequences", { { "wave1", narrow }, { "range2", ft16 }, { "wave2", tri }, { "level3", 0 }, { "cutoff", 300 }, { "resonance", 0.3f },
            { "contour", 0.65f }, { "filterDecay", 45 }, { "filterSustain", 0 }, { "loudDecay", 180 }, { "loudSustain", 0 }, { "loudRelease", 50 }, { "retrigger", 1 }, { "level1", 1 } } },

        { "Landing Craft", "3-Osc effects", { { "level3", 0 }, { "wave1", square }, { "wave2", square }, { "tune2", 0.4f }, { "modBase", 0.6f }, { "modPitch", 0.5f },
            { "lfoRate", 12 }, { "bus2Source", busLfo }, { "bus2To", toFilter }, { "bus2Amount", 0.4f }, { "cutoff", 900 }, { "resonance", 0.6f }, { "contour", 0.4f },
            { "filterAttack", 1500 }, { "filterDecay", 3000 }, { "loudAttack", 400 }, { "loudSustain", 1 }, { "loudRelease", 1500 } } },
        { "Dripping Cave", "3-Osc effects", { { "level1", 0 }, { "level2", 0 }, { "level3", 0 }, { "noise", 0.1f }, { "cutoff", 700 }, { "track", 1 }, { "resonance", 1 },
            { "rings", 1 }, { "contour", 0.55f }, { "filterDecay", 60 }, { "filterSustain", 0 }, { "loudDecay", 180 }, { "loudSustain", 0 }, { "loudRelease", 160 },
            { "retrigger", 1 } } },
        { "Steam Train", "3-Osc effects", { { "level1", 0 }, { "level2", 0 }, { "level3", 0 }, { "noise", 1 }, { "modSource", 0 }, { "lfoShape", 1 }, { "lfoRate", 4 },
            { "modBase", 0.6f }, { "modPitch", 0 }, { "modFilter", 0.6f }, { "cutoff", 1700 }, { "resonance", 0.15f }, { "contour", 0 }, { "loudSustain", 1 },
            { "loudRelease", 200 } } },
        { "Angry Wasps", "3-Osc effects", { { "tune2", 0.9f }, { "tune3", -0.8f }, { "noise", 0.05f }, { "modSource", 2 }, { "modBase", 0.35f }, { "modPitch", 0.5f },
            { "modFilter", 0.2f }, { "cutoff", 3000 }, { "resonance", 0.35f }, { "contour", 0 }, { "loudAttack", 50 }, { "loudSustain", 1 }, { "loudRelease", 150 } } },
        { "Kick Drum", "3-Osc effects", { { "wave1", shark }, { "range1", ft32 }, { "level2", 0 }, { "level3", 0 }, { "bus2Source", busEnvelope }, { "bus2To", toPitch },
            { "bus2Amount", 0.8f }, { "cutoff", 1500 }, { "contour", 0 }, { "filterDecay", 60 }, { "filterSustain", 0 }, { "loudDecay", 420 }, { "loudSustain", 0 },
            { "loudRelease", 120 }, { "retrigger", 1 }, { "level1", 1 } } },
        { "Old Telephone", "3-Osc effects", { { "wave1", square }, { "tune2", 3.2f }, { "wave2", square }, { "level3", 0 }, { "filterMode", 2 }, { "spacing", 0.5f },
            { "cutoff", 1500 }, { "lfoShape", 1 }, { "lfoRate", 14 }, { "modBase", 0.6f }, { "modPitch", 0.12f }, { "modFilter", 0.3f }, { "contour", 0 },
            { "loudSustain", 1 }, { "loudRelease", 40 } } },
        { "Falling Star", "3-Osc effects", { { "wave1", tri }, { "wave2", tri }, { "range1", ft2 }, { "range2", ft2 }, { "tune2", 0.2f }, { "level3", 0 },
            { "bus2Source", busEnvelope }, { "bus2To", toPitch }, { "bus2Amount", 0.7f }, { "filterDecay", 1800 }, { "filterSustain", 0 }, { "cutoff", 5000 },
            { "contour", 0 }, { "loudDecay", 2000 }, { "loudSustain", 0 }, { "loudRelease", 1500 } } },

        { "Kalimba Box", "3-Osc keys", { { "voices", 2 }, { "spread", 0.6f }, { "wave1", tri }, { "range1", ft4 }, { "range2", ft2 }, { "wave2", tri }, { "tune2", 4.2f },
            { "level2", 0.2f }, { "level3", 0 }, { "noise", 0.05f }, { "cutoff", 1500 }, { "contour", 0.3f }, { "filterDecay", 60 }, { "filterSustain", 0 },
            { "loudDecay", 700 }, { "loudSustain", 0 }, { "loudRelease", 600 }, { "touch", 0.6f } } },
        { "Dusty Upright", "3-Osc keys", { { "voices", 2 }, { "spread", 0.4f }, { "wave1", shark }, { "wave2", shark }, { "tune2", 0.04f }, { "range3", ft4 },
            { "wave3", tri }, { "level3", 0.15f }, { "noiseColour", 1 }, { "noise", 0.03f }, { "cutoff", 500 }, { "resonance", 0.05f }, { "contour", 0.45f },
            { "filterDecay", 800 }, { "filterSustain", 0 }, { "loudDecay", 2400 }, { "loudSustain", 0 }, { "loudRelease", 260 }, { "touch", 0.7f } } },
        { "Quiet Reeds", "3-Osc keys", { { "voices", 2 }, { "spread", 0.4f }, { "wave1", narrow }, { "range1", ft8 }, { "wave2", narrow }, { "tune2", 0.05f },
            { "range3", ft16 }, { "wave3", tri }, { "level3", 0.6f }, { "slope", 3 }, { "cutoff", 900 }, { "contour", 0.08f }, { "loudAttack", 30 }, { "loudSustain", 1 },
            { "loudRelease", 130 }, { "modBase", 0.05f }, { "touch", 0.5f } } },
    };
    return sounds;
}

} // namespace ek
