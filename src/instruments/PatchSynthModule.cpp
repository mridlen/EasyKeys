#include "PatchSynthModule.h"
#include <numeric>

namespace ek
{

const juce::StringArray& PatchSynthModule::sourceNames()
{
    static const juce::StringArray names { "Off", "ADSR", "AR", "VCO 1 saw", "VCO 1 square", "VCO 2 sine", "VCO 2 triangle", "VCO 2 saw", "VCO 2 pulse",
                                           "VCO 3 saw", "VCO 3 pulse", "Noise", "Ring", "Sample and hold", "Lag", "Filter", "Mod wheel", "Touch", "Pressure", "Key" };
    return names;
}

PatchSynthModule::Input PatchSynthModule::input (const juce::String& id, const juce::String& name, int from, float amount, bool percent)
{
    Input in;
    in.from = &add (Param::choice (id + "From", name + " from", sourceNames(), from));
    if (percent) in.amount = &add (Param::percent (id + "Amount", name + " amount", amount));
    else
    {
        auto a = Param::linear (id + "Amount", name + " amount", -100.0f, 100.0f, amount, "%");
        a.bipolar = true;
        in.amount = &add (std::move (a));
    }
    return in;
}

PatchSynthModule::PatchSynthModule() : Module ({ "patch", "Patch Synth", "Patch anything into anything with a switch on every input", 0xffd8c05a, true })
{
    for (int i = 0; i < 3; ++i)
    {
        auto& o = vco[(size_t) i];
        const auto id = "vco" + juce::String (i + 1), name = "VCO " + juce::String (i + 1);
        o.low = &add (Param::toggle (id + "Low", name + " slow, to sweep the others", false));
        o.keys = &add (Param::toggle (id + "Keys", name + " follows the keys", true));
        o.semi = &add (Param::linear (id + "Semi", name + " semitones", -36.0f, 36.0f, i == 2 ? -12.0f : 0.0f, "st"));
        o.fine = &add (Param::linear (id + "Fine", name + " fine tune", -50.0f, 50.0f, i == 1 ? 7.0f : i == 2 ? -5.0f : 0.0f, "ct"));
        o.width = &add (Param::percent (id + "Width", name + " pulse width", 0.5f));
        o.fm[0] = input (id + "Fm1", name + " pitch, first input", i == 0 ? adsr : none, 0.0f);
        o.fm[1] = input (id + "Fm2", name + " pitch, second input", i == 0 ? sampleHold : i == 1 ? adsr : none, 0.0f);
        o.pwm = input (id + "Pwm", name + " pulse width input", none, 0.0f);
    }
    static constexpr int mixFrom[] { vco1Saw, vco2Pulse, vco3Saw, noiseOut, ringOut };
    static constexpr float mixLevel[] { 0.8f, 0.6f, 0.0f, 0.0f, 0.0f };
    for (int i = 0; i < numMixer; ++i)
        mixer[(size_t) i] = input ("mix" + juce::String (i + 1), "Mixer " + juce::String (i + 1), mixFrom[i], mixLevel[i], true);
    noiseColour = &add (Param::choice ("noiseColour", "Noise", { "White", "Pink", "Low" }, 0));
    ringA = &add (Param::choice ("ringA", "Ring modulator first input", sourceNames(), vco1Square));
    ringB = &add (Param::choice ("ringB", "Ring modulator second input", sourceNames(), vco2Sine));
    shFrom = &add (Param::choice ("shFrom", "Sample and hold input", sourceNames(), noiseOut));
    shClock = &add (Param::choice ("shClock", "Sample and hold clock", { "Its own", "Each key" }, 0));
    shRate = &add (Param::logarithmic ("shRate", "Sample and hold speed", 0.2f, 50.0f, 6.0f, "Hz"));
    lagFrom = &add (Param::choice ("lagFrom", "Lag input", sourceNames(), sampleHold));
    lagTime = &add (Param::logarithmic ("lagTime", "Lag time", 1.0f, 3000.0f, 40.0f, "ms"));

    cutoff = &add (Param::logarithmic ("cutoff", "Cutoff", 20.0f, 18000.0f, 1500.0f, "Hz"));
    resonance = &add (Param::percent ("resonance", "Resonance", 0.15f));
    keyFollow = &add (Param::percent ("keyFollow", "Key follow", 0.5f));
    filterMod[0] = input ("filterMod1", "Filter cutoff, first input", adsr, 40.0f);
    filterMod[1] = input ("filterMod2", "Filter cutoff, second input", vco2Sine, 0.0f);
    vcaMod = input ("vca", "Amplifier input", adsr, 1.0f, true);
    vcaInitial = &add (Param::percent ("vcaInitial", "Amplifier open without input", 0.0f));

    adsrParams[0] = &add (Param::logarithmic ("adsrAttack", "ADSR attack", 0.5f, 10000.0f, 3.0f, "ms"));
    adsrParams[1] = &add (Param::logarithmic ("adsrDecay", "ADSR decay", 5.0f, 12000.0f, 500.0f, "ms"));
    adsrParams[2] = &add (Param::percent ("adsrSustain", "ADSR sustain", 0.6f));
    adsrParams[3] = &add (Param::logarithmic ("adsrRelease", "ADSR release", 5.0f, 12000.0f, 300.0f, "ms"));
    arAttack = &add (Param::logarithmic ("arAttack", "AR attack", 0.5f, 10000.0f, 50.0f, "ms"));
    arRelease = &add (Param::logarithmic ("arRelease", "AR release", 5.0f, 12000.0f, 500.0f, "ms"));

    mode = &add (Param::choice ("mode", "Voices", { "Chords", "One note", "Legato" }, 0));
    auto g = Param::logarithmic ("glide", "Glide", 2.0f, 2500.0f, 2.0f, "ms");
    g.toText = [f = g.toText] (float n) { return n <= 0.0f ? juce::String ("Off") : f (n); };
    glide = &add (std::move (g));
    bendRange = &add (Param::linear ("bendRange", "Pitch wheel range", 1.0f, 12.0f, 2.0f, "st"));
    width = &add (Param::percent ("width", "Width", 0.3f));
    reverbMix = &add (Param::percent ("reverb", "Spring reverb", 0.0f));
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

juce::StringArray PatchSynthModule::connections() const
{
    juce::StringArray lines;
    const auto& names = sourceNames();
    const auto add = [&] (const Input& in, const juce::String& to)
    {
        if (const auto f = in.from->choiceIndex(); f != none && std::abs (in.amount->natural()) > 0.001f)
            lines.add (names[f] + " to " + to + " (" + in.amount->spec.toText (in.amount->get()) + ")");
    };
    for (int i = 0; i < 3; ++i)
    {
        const auto& o = vco[(size_t) i];
        const auto name = "VCO " + juce::String (i + 1);
        add (o.fm[0], name + " pitch");
        add (o.fm[1], name + " pitch");
        add (o.pwm, name + " pulse width");
    }
    for (int i = 0; i < numMixer; ++i) add (mixer[(size_t) i], "the filter");
    add (filterMod[0], "the cutoff");
    add (filterMod[1], "the cutoff");
    add (vcaMod, "the amplifier");

    // The ring, sample and hold and lag, where what they make goes somewhere
    std::array<bool, numSources> used {};
    const auto mark = [&] (const Input& in) { if (std::abs (in.amount->natural()) > 0.001f) used[(size_t) in.from->choiceIndex()] = true; };
    for (const auto& o : vco) { mark (o.fm[0]); mark (o.fm[1]); mark (o.pwm); }
    for (const auto& m : mixer) mark (m);
    mark (filterMod[0]); mark (filterMod[1]); mark (vcaMod);
    for (int pass = 0; pass < 3; ++pass) // each can feed the others
    {
        if (used[lagOut]) used[(size_t) lagFrom->choiceIndex()] = true;
        if (used[sampleHold]) used[(size_t) shFrom->choiceIndex()] = true;
        if (used[ringOut]) { used[(size_t) ringA->choiceIndex()] = true; used[(size_t) ringB->choiceIndex()] = true; }
    }
    if (used[ringOut] && ringA->choiceIndex() != none && ringB->choiceIndex() != none) lines.add (names[ringA->choiceIndex()] + " times " + names[ringB->choiceIndex()] + " to Ring");
    if (used[sampleHold] && shFrom->choiceIndex() != none) lines.add (names[shFrom->choiceIndex()] + " to Sample and hold");
    if (used[lagOut] && lagFrom->choiceIndex() != none) lines.add (names[lagFrom->choiceIndex()] + " to Lag");
    return lines;
}

std::vector<Page> PatchSynthModule::panel()
{
    Graph wires;
    wires.type = Graph::Type::picture;
    wires.picture = [this] (juce::Graphics& g, juce::Rectangle<float> r)
    {
        const auto lines = connections();
        const auto accent = juce::Colour (info.accent);
        const auto columns = lines.size() > 8 ? 2 : 1;
        const auto perColumn = (lines.size() + columns - 1) / columns;
        const auto rowHeight = juce::jmin (20.0f, r.getHeight() / (float) juce::jmax (1, perColumn));
        g.setFont (juce::jmin (14.0f, rowHeight * 0.8f));
        for (int i = 0; i < lines.size(); ++i)
        {
            const auto column = i / juce::jmax (1, perColumn), row = i % juce::jmax (1, perColumn);
            const juce::Rectangle<float> at (r.getX() + r.getWidth() * (float) column / (float) columns, r.getY() + rowHeight * (float) row, r.getWidth() / (float) columns, rowHeight);
            g.setColour (accent);
            g.fillEllipse (at.getX() + 2.0f, at.getCentreY() - 3.0f, 6.0f, 6.0f);
            g.setColour (accent.withAlpha (0.85f));
            g.drawText (lines[i], at.withTrimmedLeft (14.0f), juce::Justification::centredLeft, true);
        }
        if (lines.isEmpty())
        {
            g.setColour (accent.withAlpha (0.6f));
            g.drawText ("Nothing is patched", r, juce::Justification::centred);
        }
    };
    for (auto* p : params()) wires.watched.add (p->spec.id);

    // Each input: its switch above, how much below
    using Lines = std::vector<std::vector<Control>>;
    const auto inputs = [] (std::vector<std::pair<juce::String, juce::String>> ids) -> Lines
    {
        Lines two (2);
        for (const auto& [id, label] : ids) { two[0].push_back ({ id + "From", "" }); two[1].push_back ({ id + "Amount", label }); }
        return two;
    };
    const auto oscillator = [&] (int i) -> Section
    {
        const auto id = "vco" + juce::String (i);
        Lines lines { { { id + "Low", "Slow" }, { id + "Keys", "Keys" } },
                      { { id + "Semi", "Semitones" }, { id + "Fine", "Fine" }, { id + "Width", "Pulse width" } } };
        for (auto& line : inputs ({ { id + "Fm1", "Into pitch" }, { id + "Fm2", "Into pitch" }, { id + "Pwm", "Into width" } })) lines.push_back (line);
        return { "VCO " + juce::String (i), 1.0f, lines };
    };
    const auto mixing = [&] (int from, int to)
    {
        std::vector<std::pair<juce::String, juce::String>> ids;
        for (int i = from; i <= to; ++i) ids.push_back ({ "mix" + juce::String (i), "Level" });
        return inputs (ids);
    };
    auto filter = inputs ({ { "filterMod1", "Into cutoff" }, { "filterMod2", "Into cutoff" } });
    filter.insert (filter.begin(), std::vector<Control> { { "cutoff", "Cutoff" }, { "resonance", "Resonance" }, { "keyFollow", "Key follow" } });
    auto amp = inputs ({ std::pair<juce::String, juce::String> { "vca", "Opens it" } });
    amp[1].push_back (Control { "vcaInitial", "Open alone" });
    amp.push_back (std::vector<Control> { { "reverb", "Spring" }, { "width", "Width" }, { "volume", "Volume" } });
    auto mixer = mixing (1, 3);
    for (auto& line : mixing (4, 5)) mixer.push_back (line);
    return {
        { "Oscillators", {
            { oscillator (1), oscillator (2), oscillator (3) } } },
        { "Filter and amplifier", {
            { { "Mixer: what goes into the filter", 1.2f, mixer },
              { "Filter", 1.0f, filter },
              { "Amplifier and out", 0.9f, amp } } } },
        { "Modulation", {
            { { "ADSR", 1.2f, { { { "adsrAttack", "Attack" }, { "adsrDecay", "Decay" }, { "adsrSustain", "Sustain" }, { "adsrRelease", "Release" } } } },
              { "AR", 0.6f, { { { "arAttack", "Attack" }, { "arRelease", "Release" } } } },
              { "Voices", 1.0f, { { { "mode", "" } }, { { "glide", "Glide" }, { "bendRange", "Pitch wheel" } } } } },
            { { "Sample and hold", 1.0f, { { { "shFrom", "" }, { "shClock", "Clock" } }, { { "shRate", "Speed" } } } },
              { "Lag", 0.7f, { { { "lagFrom", "" } }, { { "lagTime", "Time" } } } },
              { "Noise and ring", 1.0f, { { { "noiseColour", "" } }, { { "ringA", "" }, { "ringB", "times" } } } } } } },
        { "Patch", {
            { { "What goes where", 1.0f, {}, wires } } } }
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

float PatchSynthModule::Contour::next (bool gate)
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

float PatchSynthModule::random()
{
    seed = seed * 1664525u + 1013904223u;
    return (float) (juce::int32) seed * 4.6566129e-10f;
}

//==============================================================================
void PatchSynthModule::prepareToPlay (double sr, int)
{
    rate = 2.0f * (float) sr;
    bend = wheel = channelPressure = 0.0f;
    pedal = false;
    fresh = true;
    seed = 3;
    for (auto& v : voices)
    {
        v = {};
        for (auto& p : v.phase) p = 0.5f + 0.5f * random();
    }
    spring.setSampleRate (sr);
    reset();
}

void PatchSynthModule::reset()
{
    numHeld = 0;
    playing = mode->choiceIndex();
    for (auto& v : voices) rest (v);
    for (auto& h : history) h.fill (0.0f);
    dc.fill (0.0f);
    quiet = 1 << 20;
    spring.reset();
    springQuiet = 1 << 30;
}

void PatchSynthModule::rest (Voice& v)
{
    v.gate = v.sounding = false;
    v.adsrEnv.level = v.arEnv.level = 0.0f;
    v.stages.fill (0.0f);
    v.out.fill (0.0f);
    v.lagged = 0.0f;
}

void PatchSynthModule::start (Voice& v, int key, int strength, bool again)
{
    v.key = key;
    v.goal = (float) key;
    if (glide->natural() <= 2.0f) v.note = v.goal; // otherwise it glides from where it was
    if (! again) return;                            // legato: only the pitch moves
    v.velocity = (float) strength / 127.0f;
    v.pressure = 0.0f;
    v.adsrEnv.rising = v.arEnv.rising = true;
    v.fade = 1.0f;
    v.struck = true; // for a sample and hold clocked by the keys
    v.gate = v.sounding = true;
    v.age = ++strikes;
}

void PatchSynthModule::playKey (int key, int strength)
{
    // The same key again, else a resting voice, else the one that was let go or struck first
    auto* best = &voices[0];
    const auto rank = [key] (const Voice& v) { return v.sounding && v.key == key ? 0 : ! v.sounding ? 1 : ! v.gate ? 2 : 3; };
    for (auto& v : voices)
        if (const auto a = rank (v), b = rank (*best); a < b || (a == b && v.age < best->age)) best = &v;
    start (*best, key, strength, true);
}

void PatchSynthModule::releaseUnheld()
{
    for (auto& v : voices)
        if (v.gate && std::none_of (held.begin(), held.begin() + numHeld, [&] (const Held& h) { return h.key == v.key; })) v.gate = false;
}

void PatchSynthModule::toNewest (bool pressed)
{
    auto& v = voices[0];
    if (numHeld == 0) { v.gate = false; return; }
    const auto& newest = held[(size_t) numHeld - 1];
    const auto smooth = mode->choiceIndex() == legato && v.gate;
    if (pressed || v.key != newest.key || ! v.gate) start (v, newest.key, newest.velocity, ! smooth);
}

void PatchSynthModule::handle (const juce::MidiMessage& m)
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

void PatchSynthModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const auto total = buffer.getNumSamples();
    float* out[] { buffer.getWritePointer (0), buffer.getWritePointer (1) };

    if (const auto p = mode->choiceIndex(); p != playing)
    {
        playing = p;
        numHeld = 0;
        for (auto& v : voices) v.gate = false;
    }

    enum { cutoffAt, resonanceAt, initialAt };
    const std::array<float, 3> set { std::log2 (cutoff->natural()), resonance->get(), vcaInitial->get() };
    if (std::exchange (fresh, false)) now = set;

    const auto stepOf = [this] (float ms) { return 1.0f - std::exp (-1.0f / (juce::jmax (0.05f, ms) * 0.001f * rate)); };
    for (auto& v : voices)
    {
        v.adsrEnv.attack = stepOf (adsrParams[0]->natural() / 1.466f); // it aims beyond the top, and gets there in the time shown
        v.adsrEnv.decay = stepOf (adsrParams[1]->natural() / 3.0f);
        v.adsrEnv.sustain = adsrParams[2]->get();
        v.adsrEnv.release = stepOf (adsrParams[3]->natural() / 4.6f);
        v.arEnv.attack = stepOf (arAttack->natural() / 1.466f);
        v.arEnv.sustain = 1.0f;
        v.arEnv.decay = 0.0f;
        v.arEnv.release = stepOf (arRelease->natural() / 4.6f);
    }

    // Every input: where from, and how much
    struct Wire { int from; float amount; };
    const auto wire = [] (const Input& in, float scale, bool shaped)
    {
        const auto a = in.amount->natural() * (shaped ? 0.01f : 1.0f);
        return Wire { in.from->choiceIndex(), (shaped ? a * std::abs (a) : a) * scale }; // shaped: fine near nothing, wide at the ends
    };
    struct Osc { bool low, keys; float tune, width; Wire fm[2], pwm; };
    std::array<Osc, 3> oscs {};
    for (size_t i = 0; i < 3; ++i)
    {
        const auto& o = vco[i];
        oscs[i] = { o.low->isOn(), o.keys->isOn(), o.semi->natural() + o.fine->natural() * 0.01f, o.width->get(),
                    { wire (o.fm[0], 48.0f, true), wire (o.fm[1], 48.0f, true) }, wire (o.pwm, 0.45f, true) };
    }
    std::array<Wire, numMixer> mixing {};
    for (size_t i = 0; i < numMixer; ++i) mixing[i] = wire (mixer[i], 1.0f, false);
    const Wire cut[] { wire (filterMod[0], 8.0f, true), wire (filterMod[1], 8.0f, true) };
    const auto opening = wire (vcaMod, 1.0f, false);
    // Let go, a voice fades as the envelope that opens the amplifier does, or else as the ADSR; then it rests
    const auto byEnvelope = opening.from == ar || opening.from == adsr;
    const auto fading = stepOf ((opening.from == ar ? arRelease : adsrParams[3])->natural() / 4.6f);
    const auto ringFrom = ringA->choiceIndex(), ringWith = ringB->choiceIndex(), holdFrom = shFrom->choiceIndex(), slurred = lagFrom->choiceIndex();
    const auto byKeys = shClock->choiceIndex() == 1;
    const auto clockStep = shRate->natural() / rate;
    const auto slur = stepOf (lagTime->natural());
    const auto colour = noiseColour->choiceIndex();
    const auto track = keyFollow->get(), widthNow = width->get(), semis = bendRange->natural();

    const auto pi = juce::MathConstants<float>::pi, twoPi = 2.0f * pi;
    const auto knob = stepOf (12.0f);
    const auto slide = glide->natural() <= 2.0f ? 1.0f : stepOf (glide->natural() / 3.0f);
    const auto loud = 0.35f * juce::Decibels::decibelsToGain (volume->natural());
    const auto blockDc = 1.0f - std::exp (-2.0f * pi * 8.0f / rate);
    const auto redStep = 1.0f - std::exp (-twoPi * 300.0f / rate);

    auto event = midi.begin();
    for (int i = 0; i < total; ++i)
    {
        for (; event != midi.end() && (*event).samplePosition <= i; ++event) handle ((*event).getMessage());

        auto any = false;
        for (auto& v : voices)
        {
            if (v.sounding && ! v.gate && v.fade < 1.0e-5f) rest (v);
            any = any || v.sounding;
        }
        quiet = any ? 0 : quiet + 1;
        if (quiet > taps)
        {
            dc.fill (0.0f);
            out[0][i] = out[1][i] = 0.0f;
            continue;
        }
        for (size_t k = 0; k < now.size(); ++k) now[k] += (set[k] - now[k]) * knob;

        float sums[2][2] {};
        for (int twice = 0; twice < 2; ++twice)
        {
            for (int k = 0; k < numVoices; ++k)
            {
                auto& v = voices[(size_t) k];
                if (! v.sounding) continue;
                auto& s = v.out; // a source not yet worked out this moment gives what it gave the moment before
                const auto in = [&s] (const Wire& w) { return w.from == none ? 0.0f : s[(size_t) w.from] * w.amount; };
                v.note += (v.goal - v.note) * slide;

                s[adsr] = v.adsrEnv.next (v.gate);
                s[ar] = v.arEnv.next (v.gate);
                s[modWheel] = wheel;
                s[touch] = v.velocity;
                s[pressure] = juce::jmax (channelPressure, v.pressure);
                s[keyOut] = (v.note - 60.0f) / 24.0f;

                // Sample and hold, on its own clock or on each key; then the lag, slurring what it is given
                v.clockPhase += clockStep;
                const auto tick = byKeys ? std::exchange (v.struck, false) : v.clockPhase >= 1.0f;
                if (v.clockPhase >= 1.0f) v.clockPhase -= 1.0f;
                if (tick && holdFrom != none) s[sampleHold] = s[(size_t) holdFrom];
                if (slurred != none) v.lagged += (s[(size_t) slurred] - v.lagged) * slur;
                s[lagOut] = v.lagged;

                // Three oscillators
                for (size_t o = 0; o < 3; ++o)
                {
                    const auto& c = oscs[o];
                    const auto pitch = (c.keys ? v.note + bend * semis : 60.0f) + c.tune + in (c.fm[0]) + in (c.fm[1]);
                    const auto hz = 440.0f * std::exp2 ((pitch - 69.0f) / 12.0f) / (c.low ? 128.0f : 1.0f);
                    const auto step = juce::jlimit (1.0e-8f, 0.24f, hz / rate);
                    auto& phase = v.phase[o];
                    phase += step;
                    if (phase >= 1.0f) phase -= 1.0f;
                    const auto w = juce::jlimit (0.05f, 0.95f, c.width + in (c.pwm));
                    if (o == 0)      { s[vco1Saw] = saw (phase, step); s[vco1Square] = pulse (phase, 0.5f, step); }
                    else if (o == 1) { s[vco2Sine] = std::sin (twoPi * phase); s[vco2Triangle] = 1.0f - 4.0f * std::abs (phase - 0.5f);
                                       s[vco2Saw] = saw (phase, step); s[vco2Pulse] = pulse (phase, w, step); }
                    else             { s[vco3Saw] = saw (phase, step); s[vco3Pulse] = pulse (phase, w, step); }
                }

                // Noise: white, pink, or low and rumbling
                const auto white = random();
                if (colour == 1)
                {
                    v.pink[0] = 0.99765f * v.pink[0] + white * 0.0990460f;
                    v.pink[1] = 0.96300f * v.pink[1] + white * 0.2965164f;
                    v.pink[2] = 0.57000f * v.pink[2] + white * 1.0526913f;
                    s[noiseOut] = 0.25f * (v.pink[0] + v.pink[1] + v.pink[2] + white * 0.1848f);
                }
                else if (colour == 2) { v.red += (white - v.red) * redStep; s[noiseOut] = 4.0f * v.red; }
                else s[noiseOut] = white;
                s[ringOut] = ringFrom == none || ringWith == none ? 0.0f : s[(size_t) ringFrom] * s[(size_t) ringWith];

                // The mixer into the filter: four poles, solved together so that resonance stays in tune
                float x = 0.0f;
                for (const auto& m : mixing) x += in (m);
                const auto octaves = now[cutoffAt] + track * (v.note - 60.0f) / 12.0f + in (cut[0]) + in (cut[1]);
                const auto k4 = 4.2f * std::pow (now[resonanceAt], 0.9f);
                const auto g = std::tan (pi * juce::jlimit (20.0f, 0.2f * rate, std::exp2 (octaves)) / rate);
                const auto G = g / (1.0f + g);
                const auto S = (G * G * G * v.stages[0] + G * G * v.stages[1] + G * v.stages[2] + v.stages[3]) / (1.0f + g);
                auto y = std::tanh ((0.5f * (1.0f + 0.5f * k4) * x - k4 * S) / (1.0f + k4 * G * G * G * G));
                for (auto& st : v.stages)
                {
                    const auto vv = G * (y - st);
                    y = vv + st;
                    st = y + vv;
                }
                s[filterOut] = y;

                // The amplifier, opened by whatever is patched into it
                if (! v.gate) v.fade -= v.fade * fading;
                const auto gain = juce::jlimit (0.0f, 1.0f, now[initialAt] + in (opening)) * (byEnvelope && now[initialAt] <= 0.0f ? 1.0f : v.fade);
                const auto heard = y * gain;
                const auto place = 0.5f * ((float) k / 2.5f - 1.0f);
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

    // A spring: short, bright and a little metallic
    if (const auto amount = reverbMix->get(); amount > 0.0f)
    {
        const auto coming = buffer.getMagnitude (0, total);
        if (coming > 1.0e-6f) springQuiet = 0;
        if (springQuiet < (int) (getSampleRate() * 4.0))
        {
            juce::Reverb::Parameters p;
            p.roomSize = 0.45f;
            p.damping = 0.2f;
            p.wetLevel = 0.7f * amount;
            p.dryLevel = 1.0f - 0.4f * amount;
            p.width = 0.6f;
            spring.setParameters (p);
            spring.processStereo (out[0], out[1], total);
            if (coming <= 1.0e-6f && buffer.getMagnitude (0, total) < 1.0e-6f) springQuiet += total;
        }
        else spring.reset();
    }
    else if (springQuiet < (1 << 30)) { spring.reset(); springQuiet = 1 << 30; }
}

//==============================================================================
const std::vector<PatchSynthSound>& patchSynthSounds()
{
    enum { none, adsr, ar, vco1Saw, vco1Square, vco2Sine, vco2Triangle, vco2Saw, vco2Pulse, vco3Saw, vco3Pulse,
           noiseOut, ringOut, sampleHold, lagOut, filterOut, modWheel, touch, pressure, keyOut };
    enum { chords, oneNote, legato };
    enum { white, pink, low };
    enum { ownClock, eachKey };
    static const std::vector<PatchSynthSound> sounds {
        // Basses and leads
        { "Patched Bass", "Patch Synth basses", { { "vco1Semi", -12 }, { "vco2Semi", -12 }, { "vco3Semi", -24 }, { "mix3Amount", 0.5f }, { "cutoff", 300 }, { "resonance", 0.3f },
            { "filterMod1Amount", 55 }, { "adsrDecay", 250 }, { "adsrSustain", 0.3f }, { "adsrRelease", 90 }, { "mode", oneNote }, { "volume", 5 } } },
        { "Three VCO Lead", "Patch Synth leads", { { "mix3Amount", 0.6f }, { "vco3Semi", 12 }, { "vco3Fine", 4 }, { "cutoff", 2000 }, { "resonance", 0.25f }, { "filterMod1Amount", 40 },
            { "vco1Fm1From", modWheel }, { "vco1Fm1Amount", 0 }, { "vco2Fm1From", none }, { "mode", legato }, { "glide", 50 }, { "volume", -3 } } },
        { "Vibrato Lead", "Patch Synth leads", { { "vco3Low", 1 }, { "vco3Keys", 0 }, { "vco3Semi", 12 }, { "vco1Fm1From", vco3Saw + 0 }, { "vco1Fm1Amount", 0 }, { "vco1Fm2From", vco2Sine },
            { "vco1Fm2Amount", 0 }, { "vco2Fm1From", vco3Pulse }, { "vco2Fm1Amount", 0 }, { "vco2Fm2From", none }, { "mix2From", vco2Sine }, { "mix2Amount", 0.6f },
            { "cutoff", 2500 }, { "filterMod1Amount", 25 }, { "mode", legato }, { "glide", 30 }, { "volume", -2 } } },
        { "Whistle Lead", "Patch Synth leads", { { "mix1Amount", 0 }, { "mix2From", vco2Triangle }, { "mix2Amount", 1 }, { "vco2Fm2From", vco3Saw }, { "vco2Fm2Amount", 4 },
            { "vco3Low", 1 }, { "vco3Keys", 0 }, { "vco3Semi", 14 }, { "cutoff", 4000 }, { "filterMod1Amount", 10 }, { "mode", legato }, { "glide", 80 }, { "reverb", 0.3f },
            { "volume", 1 } } },

        // Effects: the semi-modular's own
        { "Robot Chatter", "Patch Synth effects", { { "vco1Fm2Amount", 35 }, { "shRate", 12 }, { "lagTime", 8 }, { "vco1Fm1From", lagOut }, { "vco1Fm1Amount", 15 },
            { "mix1From", vco1Square }, { "mix2Amount", 0 }, { "cutoff", 2500 }, { "resonance", 0.4f }, { "filterMod1Amount", 0 }, { "mode", oneNote }, { "volume", -1 } } },
        { "Sample And Hold Bubbles", "Patch Synth effects", { { "vco1Fm2Amount", 0 }, { "filterMod2From", sampleHold }, { "filterMod2Amount", 55 }, { "shRate", 8 }, { "cutoff", 700 },
            { "resonance", 0.75f }, { "filterMod1Amount", 0 }, { "mix2Amount", 0 }, { "reverb", 0.35f }, { "volume", 2 } } },
        { "Laser Zap", "Patch Synth effects", { { "vco1Fm1From", ar }, { "vco1Fm1Amount", 70 }, { "arAttack", 0.5f }, { "arRelease", 180 }, { "vcaFrom", ar }, { "mix2Amount", 0 },
            { "mix1From", vco1Square }, { "cutoff", 6000 }, { "filterMod1Amount", 0 }, { "mode", oneNote }, { "volume", -2 } } },
        { "Siren", "Patch Synth effects", { { "vco3Low", 1 }, { "vco3Keys", 0 }, { "vco3Semi", -12 }, { "vco1Fm1From", vco3Pulse }, { "vco1Fm1Amount", 0 }, { "vco1Fm2From", vco2Triangle },
            { "vco2Low", 1 }, { "vco2Keys", 0 }, { "vco2Semi", -24 }, { "vco1Fm2Amount", 35 }, { "mix2Amount", 0 }, { "cutoff", 3000 }, { "filterMod1Amount", 0 },
            { "mode", oneNote }, { "volume", 2 } } },
        { "Wind", "Patch Synth effects", { { "mix1Amount", 0 }, { "mix2Amount", 0 }, { "mix4Amount", 1 }, { "noiseColour", pink }, { "cutoff", 600 }, { "resonance", 0.7f },
            { "filterMod1Amount", 0 }, { "filterMod2From", lagOut }, { "filterMod2Amount", 50 }, { "lagFrom", sampleHold }, { "lagTime", 900 }, { "shRate", 0.7f },
            { "adsrAttack", 800 }, { "adsrRelease", 1500 }, { "reverb", 0.4f }, { "volume", 4 } } },
        { "Thunder", "Patch Synth effects", { { "mix1Amount", 0 }, { "mix2Amount", 0 }, { "mix4Amount", 1 }, { "noiseColour", low }, { "cutoff", 120 }, { "resonance", 0.3f },
            { "filterMod1From", ar }, { "filterMod1Amount", 45 }, { "arAttack", 5 }, { "arRelease", 2500 }, { "vcaFrom", ar }, { "reverb", 0.6f }, { "volume", 8 } } },
        { "Bird Song", "Patch Synth effects", { { "mix1Amount", 0 }, { "mix2From", vco2Sine }, { "mix2Amount", 1 }, { "vco2Semi", 24 }, { "vco2Fm1From", ar }, { "vco2Fm1Amount", 30 },
            { "vco2Fm2From", vco3Pulse }, { "vco2Fm2Amount", 12 }, { "vco3Low", 1 }, { "vco3Keys", 0 }, { "vco3Semi", 24 }, { "arAttack", 40 }, { "arRelease", 300 },
            { "vcaFrom", ar }, { "cutoff", 9000 }, { "filterMod1Amount", 0 }, { "reverb", 0.4f }, { "volume", -3 } } },

        // Bells, ring and metal
        { "Ring Bells", "Patch Synth bells", { { "mix1Amount", 0 }, { "mix2Amount", 0 }, { "mix5Amount", 1 }, { "ringA", vco2Sine }, { "ringB", vco3Saw + 0 }, { "vco3Semi", 17 },
            { "vco3Fine", 30 }, { "cutoff", 6000 }, { "filterMod1Amount", 0 }, { "adsrDecay", 2500 }, { "adsrSustain", 0 }, { "adsrRelease", 1500 }, { "reverb", 0.3f }, { "volume", 4 } } },
        { "Metal Gong", "Patch Synth bells", { { "mix1Amount", 0 }, { "mix2Amount", 0 }, { "mix5Amount", 1 }, { "ringA", vco1Square }, { "ringB", vco2Pulse }, { "vco2Semi", 6 }, { "vco2Fine", 40 },
            { "cutoff", 2500 }, { "resonance", 0.4f }, { "filterMod1Amount", 30 }, { "adsrAttack", 2 }, { "adsrDecay", 4000 }, { "adsrSustain", 0 }, { "adsrRelease", 3000 },
            { "reverb", 0.4f }, { "volume", 1 } } },
        { "Clang", "Patch Synth bells", { { "vco1Fm1From", vco2Sine }, { "vco1Fm1Amount", 40 }, { "vco2Semi", 11 }, { "mix2Amount", 0 }, { "cutoff", 4000 }, { "filterMod1Amount", 25 },
            { "adsrDecay", 900 }, { "adsrSustain", 0 }, { "adsrRelease", 600 }, { "volume", 9 } } },

        // Keys, brass and pads
        { "Patch Brass", "Patch Synth brass", { { "mix3Amount", 0.4f }, { "cutoff", 600 }, { "filterMod1Amount", 50 }, { "adsrAttack", 60 }, { "adsrDecay", 700 }, { "adsrSustain", 0.6f },
            { "vcaFrom", adsr }, { "volume", 0 } } },
        { "Pluck Keys", "Patch Synth keys", { { "cutoff", 400 }, { "resonance", 0.25f }, { "filterMod1Amount", 60 }, { "adsrDecay", 600 }, { "adsrSustain", 0 }, { "adsrRelease", 400 },
            { "volume", 9 } } },
        { "Slow Sweep Pad", "Patch Synth pads", { { "mix3Amount", 0.5f }, { "vco3Fine", 9 }, { "cutoff", 500 }, { "resonance", 0.35f }, { "filterMod1Amount", 0 }, { "filterMod2From", lagOut },
            { "filterMod2Amount", 30 }, { "lagFrom", sampleHold }, { "lagTime", 2500 }, { "shRate", 0.3f }, { "adsrAttack", 900 }, { "adsrRelease", 2000 }, { "width", 0.8f },
            { "reverb", 0.4f }, { "volume", 0 } } },
        { "Pressure Pad", "Patch Synth pads", { { "mix3Amount", 0.5f }, { "cutoff", 400 }, { "filterMod1Amount", 15 }, { "filterMod2From", pressure }, { "filterMod2Amount", 55 },
            { "vco1Fm2From", modWheel }, { "vco1Fm2Amount", 0 }, { "adsrAttack", 500 }, { "adsrRelease", 1500 }, { "width", 0.8f }, { "volume", 3 } } },
        { "Touch Keys", "Patch Synth keys", { { "cutoff", 300 }, { "filterMod1Amount", 35 }, { "filterMod2From", touch }, { "filterMod2Amount", 55 }, { "vcaFrom", adsr }, { "adsrDecay", 1200 },
            { "adsrSustain", 0.2f }, { "adsrRelease", 300 }, { "volume", 4 } } },

        // More of each
        { "Synced Growl Bass", "Patch Synth basses", { { "vco1Semi", -12 }, { "vco2Semi", -24 }, { "vco2Fine", 0 }, { "mix2From", vco2Pulse }, { "mix2Amount", 0.6f }, { "vco1Fm1From", vco2Sine }, { "vco1Fm1Amount", 12 }, { "cutoff", 450 }, { "resonance", 0.35f }, { "filterMod1Amount", 45 }, { "adsrDecay", 400 },
            { "adsrSustain", 0.4f }, { "adsrRelease", 80 }, { "mode", oneNote }, { "volume", 3 } } },
        { "Round Patch Bass", "Patch Synth basses", { { "mix1Amount", 0 }, { "mix2From", vco2Triangle }, { "mix2Amount", 1 }, { "vco2Semi", -12 }, { "vco2Fine", 0 }, { "mix3From", vco3Pulse }, { "mix3Amount", 0.35f }, { "vco3Semi", -24 }, { "cutoff", 500 }, { "resonance", 0.1f }, { "filterMod1Amount", 25 }, { "adsrDecay", 300 },
            { "adsrSustain", 0.5f }, { "adsrRelease", 90 }, { "mode", oneNote }, { "volume", 5 } } },
        { "Fifth Patch Lead", "Patch Synth leads", { { "vco2Semi", 7 }, { "vco2Fine", 3 }, { "mix2Amount", 0.6f }, { "cutoff", 1600 }, { "resonance", 0.3f }, { "filterMod1Amount", 45 }, { "adsrDecay", 700 }, { "adsrSustain", 0.5f }, { "mode", legato }, { "glide", 60 }, { "reverb", 0.2f }, { "volume", -1 } } },
        { "Nasal Lead", "Patch Synth leads", { { "mix1Amount", 0 }, { "mix2From", vco2Pulse }, { "vco2Width", 0.15f }, { "vco2Fine", 0 }, { "mix2Amount", 1 }, { "cutoff", 2600 }, { "resonance", 0.35f }, { "filterMod1Amount", 20 }, { "adsrAttack", 15 }, { "mode", legato }, { "glide", 45 }, { "volume", 2 } } },

        { "Gargling Drain", "Patch Synth effects", { { "vco1Fm2Amount", 0 }, { "filterMod2From", sampleHold }, { "filterMod2Amount", 70 }, { "shRate", 22 }, { "cutoff", 350 }, { "resonance", 0.85f }, { "filterMod1Amount", 0 }, { "mix1From", vco1Square }, { "vco1Semi", -24 }, { "mix2Amount", 0 }, { "volume", 4 } } },
        { "Space Whale", "Patch Synth effects", { { "mix1Amount", 0 }, { "mix2From", vco2Sine }, { "mix2Amount", 1 }, { "vco2Fm1From", lagOut }, { "vco2Fm1Amount", 45 }, { "vco2Fm2From", none }, { "lagFrom", sampleHold }, { "lagTime", 1200 }, { "shRate", 0.6f }, { "cutoff", 2500 }, { "filterMod1Amount", 0 }, { "adsrAttack", 500 },
            { "adsrRelease", 2000 }, { "mode", oneNote }, { "reverb", 0.6f }, { "volume", 1 } } },
        { "Geiger Counter", "Patch Synth effects", { { "mix1Amount", 0 }, { "mix2Amount", 0 }, { "mix4Amount", 1 }, { "noiseColour", white }, { "filterMod1Amount", 0 }, { "filterMod2From", sampleHold }, { "filterMod2Amount", 80 }, { "shRate", 18 }, { "cutoff", 900 }, { "resonance", 0.6f }, { "mode", oneNote }, { "volume", 8 } } },

        { "Copper Bowl", "Patch Synth bells", { { "mix1Amount", 0 }, { "mix2From", vco2Sine }, { "mix2Amount", 0.5f }, { "vco2Fine", 0 }, { "mix5Amount", 0.8f }, { "ringA", vco2Sine }, { "ringB", vco1Square }, { "vco1Semi", 19 }, { "vco1Fine", 22 }, { "cutoff", 5000 }, { "filterMod1Amount", 0 }, { "adsrAttack", 4 }, { "adsrDecay", 5000 },
            { "adsrSustain", 0 }, { "adsrRelease", 3000 }, { "reverb", 0.4f }, { "volume", 2 } } },
        { "Plucked Wire", "Patch Synth keys", { { "vco2Semi", 12 }, { "vco2Fine", 4 }, { "mix2Amount", 0.4f }, { "cutoff", 400 }, { "resonance", 0.3f }, { "filterMod1Amount", 60 }, { "adsrAttack", 0.5f }, { "adsrDecay", 600 }, { "adsrSustain", 0 }, { "adsrRelease", 400 }, { "reverb", 0.2f }, { "volume", 5 } } },
        { "Square Dance", "Patch Synth keys", { { "mix1From", vco1Square }, { "mix2From", vco2Pulse }, { "vco2Width", 0.3f }, { "vco2Semi", 12 }, { "mix2Amount", 0.4f }, { "cutoff", 1100 }, { "resonance", 0.15f }, { "filterMod1Amount", 35 }, { "adsrDecay", 900 }, { "adsrSustain", 0.15f }, { "adsrRelease", 250 }, { "volume", 5 } } },
        { "Slow Patch Brass", "Patch Synth brass", { { "mix3Amount", 0.5f }, { "vco3Semi", 0 }, { "cutoff", 400 }, { "resonance", 0.1f }, { "filterMod1Amount", 55 }, { "adsrAttack", 220 }, { "adsrDecay", 1500 }, { "adsrSustain", 0.6f }, { "adsrRelease", 500 }, { "reverb", 0.25f }, { "volume", 1 } } },
        { "Triangle Mist", "Patch Synth pads", { { "mix1Amount", 0.25f }, { "mix2From", vco2Triangle }, { "mix2Amount", 0.9f }, { "vco2Fine", 8 }, { "mix4Amount", 0.06f }, { "noiseColour", pink }, { "cutoff", 1200 }, { "resonance", 0.1f }, { "filterMod1Amount", 10 }, { "adsrAttack", 900 }, { "adsrDecay", 2000 }, { "adsrSustain", 0.9f },
            { "adsrRelease", 2500 }, { "width", 0.7f }, { "reverb", 0.45f }, { "volume", 2 } } },

        { "Pulse Patch Bass", "Patch Synth basses", { { "vco1Semi", -12 }, { "vco2Semi", -12 }, { "mix1From", vco1Square }, { "mix2From", vco2Pulse },
            { "vco2Width", 0.25f }, { "cutoff", 350 }, { "resonance", 0.25f }, { "filterMod1Amount", 45 }, { "adsrDecay", 200 }, { "adsrSustain", 0.25f },
            { "adsrRelease", 70 }, { "mode", oneNote } } },
        { "Two Octave Bass", "Patch Synth basses", { { "vco1Semi", -24 }, { "vco2Semi", -12 }, { "mix1From", vco1Square }, { "mix2Amount", 0.4f }, { "cutoff", 750 },
            { "filterMod1Amount", 35 }, { "adsrDecay", 320 }, { "adsrSustain", 0.2f }, { "adsrRelease", 80 }, { "mode", oneNote } } },
        { "Filter FM Bass", "Patch Synth basses", { { "vco1Semi", -12 }, { "vco2Semi", -12 }, { "vco2Fine", 0 }, { "mix2Amount", 0 }, { "filterMod2From", vco2Sine },
            { "filterMod2Amount", 45 }, { "cutoff", 750 }, { "resonance", 0.4f }, { "filterMod1Amount", 40 }, { "adsrDecay", 260 }, { "adsrSustain", 0.3f },
            { "adsrRelease", 80 }, { "mode", oneNote }, { "mix1Amount", 1 } } },
        { "Dirty Ring Bass", "Patch Synth basses", { { "vco1Semi", -12 }, { "vco2Semi", -5 }, { "mix5Amount", 0.8f }, { "mix1Amount", 0.8f }, { "mix2Amount", 0 },
            { "cutoff", 900 }, { "filterMod1Amount", 30 }, { "adsrDecay", 180 }, { "adsrSustain", 0.35f }, { "adsrRelease", 60 }, { "mode", oneNote } } },
        { "Walking Patch", "Patch Synth basses", { { "vco1Semi", -12 }, { "mix1From", vco1Saw }, { "mix2From", vco2Triangle }, { "vco2Semi", -12 }, { "vco2Fine", 0 },
            { "cutoff", 250 }, { "resonance", 0.1f }, { "filterMod1From", ar }, { "filterMod1Amount", 40 }, { "arAttack", 1 }, { "arRelease", 200 }, { "adsrDecay", 700 },
            { "adsrSustain", 0.3f }, { "adsrRelease", 90 }, { "mode", legato }, { "glide", 30 } } },
        { "Lagging Bass", "Patch Synth basses", { { "vco1Semi", -12 }, { "vco2Semi", -12 }, { "lagFrom", adsr }, { "lagTime", 120 }, { "filterMod1From", lagOut },
            { "filterMod1Amount", 60 }, { "cutoff", 380 }, { "resonance", 0.35f }, { "adsrDecay", 250 }, { "adsrSustain", 0.3f }, { "adsrRelease", 120 },
            { "mode", oneNote } } },
        { "Three Fifths Bass", "Patch Synth basses", { { "vco1Semi", -12 }, { "vco2Semi", -5 }, { "vco2Fine", 0 }, { "vco3Semi", -24 }, { "mix3Amount", 0.6f },
            { "mix2Amount", 0.4f }, { "cutoff", 420 }, { "resonance", 0.2f }, { "filterMod1Amount", 40 }, { "adsrDecay", 300 }, { "adsrSustain", 0.25f },
            { "adsrRelease", 80 }, { "mode", oneNote } } },

        { "Sine Shaped Lead", "Patch Synth leads", { { "mix1Amount", 0 }, { "mix2From", vco2Sine }, { "mix2Amount", 0.9f }, { "vco2Fine", 0 }, { "mix5Amount", 0.3f },
            { "ringA", vco2Sine }, { "ringB", vco1Square }, { "cutoff", 5000 }, { "filterMod1Amount", 0 }, { "mode", legato }, { "glide", 70 }, { "adsrRelease", 180 } } },
        { "Wide Pulse Lead", "Patch Synth leads", { { "mix1Amount", 0 }, { "mix2From", vco2Pulse }, { "mix2Amount", 0.8f }, { "vco2PwmFrom", vco3Saw },
            { "vco2PwmAmount", 35 }, { "vco3Low", 1 }, { "vco3Keys", 0 }, { "vco3Semi", -12 }, { "cutoff", 3000 }, { "resonance", 0.2f }, { "filterMod1Amount", 20 },
            { "mode", legato }, { "glide", 45 } } },
        { "Audio Rate Lead", "Patch Synth leads", { { "vco1Fm1From", vco2Sine }, { "vco1Fm1Amount", 12 }, { "vco2Semi", 12 }, { "vco2Fine", 0 }, { "mix2Amount", 0 },
            { "mix1From", vco1Saw }, { "cutoff", 3500 }, { "resonance", 0.2f }, { "filterMod1Amount", 25 }, { "mode", legato }, { "glide", 40 } } },
        { "Rising Bend Lead", "Patch Synth leads", { { "vco1Fm1From", adsr }, { "vco1Fm1Amount", 0 }, { "vco2Fm2From", ar }, { "vco2Fm2Amount", 12 }, { "arAttack", 300 },
            { "arRelease", 200 }, { "mix1Amount", 0.6f }, { "mix2Amount", 0.6f }, { "cutoff", 2600 }, { "resonance", 0.25f }, { "filterMod1Amount", 25 },
            { "mode", oneNote }, { "glide", 20 } } },
        { "Noisy Reed", "Patch Synth leads", { { "mix4Amount", 0.12f }, { "noiseColour", pink }, { "mix1From", vco1Square }, { "vco1Width", 0.15f }, { "mix2Amount", 0 },
            { "cutoff", 1800 }, { "resonance", 0.35f }, { "filterMod1Amount", 20 }, { "adsrAttack", 40 }, { "adsrRelease", 130 }, { "mode", legato }, { "glide", 20 } } },
        { "Octave Trio", "Patch Synth leads", { { "vco2Semi", 12 }, { "vco3Semi", -12 }, { "mix2Amount", 0.4f }, { "mix3Amount", 0.5f }, { "cutoff", 1800 },
            { "resonance", 0.4f }, { "filterMod1Amount", 45 }, { "adsrDecay", 700 }, { "adsrSustain", 0.35f }, { "mode", legato }, { "glide", 55 } } },
        { "Pressure Growl", "Patch Synth leads", { { "filterMod2From", vco3Saw }, { "filterMod2Amount", 20 }, { "vco3Low", 1 }, { "vco3Keys", 0 }, { "vco3Semi", 36 },
            { "vco2PwmFrom", pressure }, { "vco2PwmAmount", 60 }, { "cutoff", 1500 }, { "resonance", 0.4f }, { "filterMod1Amount", 30 }, { "mode", legato }, { "glide", 40 } } },
        { "Portamento Patch", "Patch Synth leads", { { "glide", 320 }, { "mode", legato }, { "mix1From", vco1Saw }, { "mix2From", vco2Saw }, { "vco2Semi", 0 },
            { "vco2Fine", 12 }, { "cutoff", 2200 }, { "resonance", 0.15f }, { "filterMod1Amount", 15 }, { "adsrRelease", 350 }, { "reverb", 0.3f } } },
        { "Clipped Trumpet", "Patch Synth leads", { { "mix1From", vco1Saw }, { "mix2Amount", 0 }, { "cutoff", 500 }, { "resonance", 0.1f }, { "filterMod1From", ar },
            { "filterMod1Amount", 50 }, { "arAttack", 60 }, { "arRelease", 400 }, { "adsrAttack", 25 }, { "adsrRelease", 110 }, { "mode", legato }, { "glide", 10 } } },

        { "Three Drifting Saws", "Patch Synth pads", { { "vco2Fine", 11 }, { "vco3Semi", 0 }, { "vco3Fine", -9 }, { "mix2From", vco2Saw }, { "mix3Amount", 0.6f },
            { "cutoff", 900 }, { "filterMod1Amount", 20 }, { "adsrAttack", 900 }, { "adsrDecay", 3000 }, { "adsrRelease", 2500 }, { "width", 0.8f }, { "reverb", 0.4f } } },
        { "Sample Hold Clouds", "Patch Synth pads", { { "filterMod2From", lagOut }, { "filterMod2Amount", 35 }, { "lagFrom", sampleHold }, { "lagTime", 700 },
            { "shRate", 1.5f }, { "cutoff", 1000 }, { "resonance", 0.35f }, { "filterMod1Amount", 0 }, { "adsrAttack", 700 }, { "adsrRelease", 2200 }, { "width", 0.9f },
            { "reverb", 0.45f } } },
        { "Hollow Moon", "Patch Synth pads", { { "mix1From", vco1Square }, { "mix2From", vco2Triangle }, { "vco2Semi", 12 }, { "mix2Amount", 0.5f }, { "cutoff", 800 },
            { "resonance", 0.2f }, { "filterMod1Amount", 10 }, { "adsrAttack", 600 }, { "adsrRelease", 1900 }, { "width", 0.7f }, { "reverb", 0.35f } } },
        { "Slow Ring Pad", "Patch Synth pads", { { "vco2Semi", 7 }, { "vco2Fine", 3 }, { "mix5Amount", 0.5f }, { "mix1Amount", 0.4f }, { "mix2Amount", 0.3f },
            { "cutoff", 1500 }, { "filterMod1Amount", 0 }, { "adsrAttack", 1200 }, { "adsrRelease", 3000 }, { "width", 0.9f }, { "reverb", 0.5f } } },
        { "Breathing Pulse Pad", "Patch Synth pads", { { "mix1Amount", 0 }, { "mix2From", vco2Pulse }, { "mix2Amount", 0.8f }, { "vco2PwmFrom", vco3Pulse },
            { "vco2PwmAmount", 0 }, { "vco1PwmFrom", vco3Saw }, { "vco1PwmAmount", 40 }, { "mix1From", vco1Square }, { "mix3Amount", 0 }, { "vco3Low", 1 },
            { "vco3Keys", 0 }, { "vco3Semi", -24 }, { "cutoff", 1300 }, { "filterMod1Amount", 10 }, { "adsrAttack", 500 }, { "adsrRelease", 1600 }, { "width", 0.8f } } },
        { "Pink Horizon", "Patch Synth pads", { { "mix4Amount", 0.4f }, { "noiseColour", pink }, { "mix1Amount", 0.6f }, { "mix2Amount", 0.4f }, { "cutoff", 600 },
            { "resonance", 0.5f }, { "filterMod1Amount", 20 }, { "adsrAttack", 1500 }, { "adsrDecay", 4000 }, { "adsrRelease", 3000 }, { "width", 0.9f }, { "reverb", 0.5f } } },
        { "Fifth Harbor", "Patch Synth pads", { { "vco2Semi", 7 }, { "vco2Fine", 0 }, { "mix2From", vco2Saw }, { "mix2Amount", 0.4f }, { "cutoff", 700 },
            { "filterMod1From", ar }, { "filterMod1Amount", 30 }, { "arAttack", 3000 }, { "arRelease", 3000 }, { "adsrAttack", 700 }, { "adsrRelease", 2200 },
            { "width", 0.7f }, { "reverb", 0.4f } } },
        { "Glass Wind Pad", "Patch Synth pads", { { "mix1Amount", 0 }, { "mix2From", vco2Sine }, { "mix2Amount", 0.8f }, { "vco2Semi", 12 }, { "mix4Amount", 0.3f },
            { "cutoff", 2500 }, { "resonance", 0.7f }, { "filterMod1Amount", 0 }, { "filterMod2From", lagOut }, { "filterMod2Amount", 20 }, { "lagTime", 1200 },
            { "shRate", 0.8f }, { "adsrAttack", 900 }, { "adsrRelease", 2800 }, { "reverb", 0.5f } } },

        { "Triangle Keys", "Patch Synth keys", { { "mix1Amount", 0 }, { "mix2From", vco2Triangle }, { "mix2Amount", 1 }, { "vco2Fine", 0 }, { "cutoff", 1500 },
            { "filterMod1Amount", 35 }, { "adsrDecay", 900 }, { "adsrSustain", 0 }, { "adsrRelease", 350 }, { "width", 0.4f } } },
        { "Patch Clav", "Patch Synth keys", { { "mix1From", vco1Square }, { "vco1Width", 0.15f }, { "mix2Amount", 0 }, { "cutoff", 700 }, { "resonance", 0.45f },
            { "filterMod1Amount", 55 }, { "adsrDecay", 220 }, { "adsrSustain", 0.05f }, { "adsrRelease", 60 } } },
        { "Tremolo Patch Piano", "Patch Synth keys", { { "vcaFrom", adsr }, { "filterMod2From", vco3Saw }, { "filterMod2Amount", 0 }, { "vco3Low", 1 }, { "vco3Keys", 0 },
            { "vco3Semi", 0 }, { "mix1Amount", 0.4f }, { "mix2From", vco2Sine }, { "mix2Amount", 0.8f }, { "vco2Fine", 0 }, { "cutoff", 1200 }, { "filterMod1Amount", 35 },
            { "adsrDecay", 1800 }, { "adsrSustain", 0 }, { "adsrRelease", 300 } } },
        { "Rubber Vibes", "Patch Synth keys", { { "mix1Amount", 0 }, { "mix2From", vco2Sine }, { "mix2Amount", 1 }, { "vco2Semi", 12 }, { "vco2Fine", 0 },
            { "mix5Amount", 0.2f }, { "vco1Semi", 24 }, { "cutoff", 4000 }, { "filterMod1Amount", 0 }, { "adsrDecay", 1600 }, { "adsrSustain", 0 },
            { "adsrRelease", 1300 }, { "reverb", 0.4f } } },
        { "Dampened Harp", "Patch Synth keys", { { "mix1From", vco1Saw }, { "mix2From", vco2Triangle }, { "vco2Semi", 12 }, { "mix2Amount", 0.5f }, { "cutoff", 400 },
            { "resonance", 0.25f }, { "filterMod1Amount", 60 }, { "adsrDecay", 450 }, { "adsrSustain", 0 }, { "adsrRelease", 450 }, { "reverb", 0.3f } } },
        { "Reed Cabinet", "Patch Synth keys", { { "mix1From", vco1Square }, { "vco1Width", 0.3f }, { "mix2From", vco2Pulse }, { "vco2Width", 0.2f }, { "vco2Semi", 12 },
            { "vco2Fine", 0 }, { "mix2Amount", 0.4f }, { "cutoff", 2500 }, { "filterMod1Amount", 0 }, { "adsrAttack", 20 }, { "adsrSustain", 1 }, { "adsrRelease", 90 } } },
        { "Sync Of Hands", "Patch Synth keys", { { "mix1From", vco1Saw }, { "mix2From", vco2Saw }, { "vco2Semi", 19 }, { "vco2Fine", 0 }, { "mix2Amount", 0.3f },
            { "cutoff", 1000 }, { "filterMod1Amount", 45 }, { "adsrDecay", 700 }, { "adsrSustain", 0 }, { "adsrRelease", 500 }, { "width", 0.6f } } },
        { "Wire Zither", "Patch Synth keys", { { "vco1Fm1From", vco2Sine }, { "vco1Fm1Amount", 20 }, { "vco2Semi", 19 }, { "vco2Fine", 0 }, { "mix2Amount", 0 },
            { "cutoff", 3500 }, { "filterMod1Amount", 30 }, { "adsrDecay", 1100 }, { "adsrSustain", 0 }, { "adsrRelease", 900 }, { "reverb", 0.35f } } },
        { "Damp Cellar Keys", "Patch Synth keys", { { "mix1From", vco1Square }, { "mix2Amount", 0.3f }, { "mix4Amount", 0.05f }, { "noiseColour", low }, { "cutoff", 300 },
            { "resonance", 0.55f }, { "filterMod1Amount", 45 }, { "adsrDecay", 350 }, { "adsrSustain", 0.05f }, { "adsrRelease", 250 }, { "reverb", 0.5f } } },

        { "Tin Lid", "Patch Synth bells", { { "ringA", vco1Square }, { "ringB", vco2Pulse }, { "vco2Semi", 17 }, { "vco2Fine", 25 }, { "mix1Amount", 0 },
            { "mix2Amount", 0 }, { "mix5Amount", 1 }, { "cutoff", 6000 }, { "filterMod1Amount", 0 }, { "adsrDecay", 450 }, { "adsrSustain", 0 }, { "adsrRelease", 400 } } },
        { "FM Chimes", "Patch Synth bells", { { "vco1Low", 0 }, { "vco2Fm1From", vco3Pulse }, { "vco2Fm1Amount", 30 }, { "vco3Semi", 17 }, { "vco3Fine", 18 },
            { "mix1Amount", 0 }, { "mix2From", vco2Sine }, { "mix2Amount", 1 }, { "vco2Semi", 12 }, { "cutoff", 9000 }, { "filterMod1Amount", 0 }, { "adsrDecay", 2000 },
            { "adsrSustain", 0 }, { "adsrRelease", 1800 }, { "reverb", 0.5f } } },
        { "Slow Gamelan", "Patch Synth bells", { { "vco2Fm1From", vco1Saw }, { "vco2Fm1Amount", 8 }, { "vco1Semi", 8 }, { "vco1Fine", 30 }, { "mix1Amount", 0 },
            { "mix2From", vco2Sine }, { "mix2Amount", 1 }, { "vco2Fine", 0 }, { "cutoff", 5000 }, { "filterMod1Amount", 0 }, { "adsrDecay", 2800 }, { "adsrSustain", 0 },
            { "adsrRelease", 2000 }, { "width", 0.6f }, { "reverb", 0.4f } } },
        { "Pinged Filter", "Patch Synth bells", { { "mix1Amount", 0 }, { "mix2Amount", 0 }, { "mix4Amount", 0.6f }, { "cutoff", 520 }, { "keyFollow", 1 },
            { "resonance", 0.98f }, { "filterMod1From", ar }, { "filterMod1Amount", 8 }, { "arAttack", 0.5f }, { "arRelease", 60 }, { "adsrDecay", 700 },
            { "adsrSustain", 0 }, { "adsrRelease", 700 }, { "reverb", 0.4f } } },
        { "Cracked Cymbal", "Patch Synth bells", { { "ringA", vco1Square }, { "ringB", vco2Pulse }, { "vco1Semi", 29 }, { "vco2Semi", 34 }, { "vco2Fine", 37 },
            { "mix1Amount", 0 }, { "mix2Amount", 0 }, { "mix4Amount", 0.3f }, { "mix5Amount", 0.9f }, { "cutoff", 9000 }, { "filterMod1Amount", 0 }, { "adsrDecay", 1200 },
            { "adsrSustain", 0 }, { "adsrRelease", 1000 } } },
        { "Bronze Bowl", "Patch Synth bells", { { "ringA", vco3Pulse }, { "ringB", vco2Sine }, { "vco2Semi", 5 }, { "vco2Fine", 14 }, { "vco3Semi", 0 },
            { "mix1Amount", 0 }, { "mix2From", vco2Sine }, { "mix2Amount", 0.5f }, { "mix5Amount", 0.7f }, { "cutoff", 2500 }, { "filterMod1Amount", 0 },
            { "adsrAttack", 60 }, { "adsrDecay", 5000 }, { "adsrSustain", 0 }, { "adsrRelease", 4000 }, { "reverb", 0.5f } } },

        { "Brassy Fifths", "Patch Synth brass", { { "vco2Semi", 7 }, { "vco2Fine", 0 }, { "mix2From", vco2Saw }, { "mix2Amount", 0.5f }, { "cutoff", 600 },
            { "filterMod1Amount", 50 }, { "adsrAttack", 40 }, { "adsrDecay", 700 }, { "adsrSustain", 0.6f }, { "adsrRelease", 200 } } },
        { "Section Swell", "Patch Synth brass", { { "vco2Fine", 10 }, { "vco3Semi", 0 }, { "mix2From", vco2Saw }, { "mix3Amount", 0.5f }, { "cutoff", 400 },
            { "filterMod1From", ar }, { "filterMod1Amount", 60 }, { "arAttack", 900 }, { "arRelease", 900 }, { "adsrAttack", 100 }, { "adsrRelease", 400 },
            { "width", 0.6f } } },
        { "Low Horns Patch", "Patch Synth brass", { { "vco1Semi", -12 }, { "vco2Semi", -12 }, { "mix2From", vco2Saw }, { "cutoff", 350 }, { "filterMod1Amount", 45 },
            { "adsrAttack", 90 }, { "adsrDecay", 900 }, { "adsrSustain", 0.6f }, { "adsrRelease", 260 } } },
        { "Barking Horns", "Patch Synth brass", { { "vco2Fine", 8 }, { "mix2From", vco2Saw }, { "cutoff", 450 }, { "resonance", 0.35f }, { "filterMod1Amount", 65 },
            { "adsrAttack", 12 }, { "adsrDecay", 180 }, { "adsrSustain", 0.35f }, { "adsrRelease", 90 }, { "filterMod2From", touch }, { "filterMod2Amount", 20 } } },

        { "Stepped Cascade", "Patch Synth sequences", { { "vco1Fm2From", sampleHold }, { "vco1Fm2Amount", 14 }, { "vco2Fm1From", sampleHold }, { "vco2Fm1Amount", 14 },
            { "shRate", 7 }, { "cutoff", 1500 }, { "resonance", 0.4f }, { "filterMod1Amount", 20 }, { "adsrRelease", 200 }, { "reverb", 0.25f } } },
        { "Saw Through The Gate", "Patch Synth sequences", { { "shFrom", vco3Saw }, { "shRate", 9 }, { "vco3Low", 1 }, { "vco3Keys", 0 }, { "vco3Semi", -20 },
            { "vco1Fm2From", sampleHold }, { "vco1Fm2Amount", 25 }, { "vco2Fm1From", sampleHold }, { "vco2Fm1Amount", 25 }, { "cutoff", 2000 }, { "resonance", 0.3f },
            { "filterMod1Amount", 0 }, { "mode", oneNote } } },
        { "Random Filter Arp", "Patch Synth sequences", { { "filterMod2From", sampleHold }, { "filterMod2Amount", 40 }, { "shClock", eachKey }, { "cutoff", 900 },
            { "resonance", 0.55f }, { "filterMod1Amount", 30 }, { "adsrDecay", 180 }, { "adsrSustain", 0 }, { "adsrRelease", 160 }, { "width", 0.6f } } },
        { "Pulse Gate Patch", "Patch Synth sequences", { { "vcaFrom", vco3Pulse }, { "vco3Low", 1 }, { "vco3Keys", 0 }, { "vco3Semi", 8 }, { "vcaInitial", 0 },
            { "cutoff", 2200 }, { "filterMod1Amount", 20 }, { "resonance", 0.3f }, { "adsrRelease", 60 }, { "vco3Width", 0.3f } } },
        { "Chance Of Pitch", "Patch Synth sequences", { { "vco1Fm2From", sampleHold }, { "vco1Fm2Amount", 8 }, { "vco2Fm1From", sampleHold }, { "vco2Fm1Amount", -8 },
            { "shClock", eachKey }, { "cutoff", 1800 }, { "filterMod1Amount", 40 }, { "adsrDecay", 300 }, { "adsrSustain", 0 }, { "adsrRelease", 300 }, { "reverb", 0.3f } } },
        { "Dripping Sequence", "Patch Synth sequences", { { "mix1Amount", 0 }, { "mix2From", vco2Sine }, { "mix2Amount", 1 }, { "vco2Semi", 12 }, { "vco2Fm1From", ar },
            { "vco2Fm1Amount", 10 }, { "arAttack", 0.5f }, { "arRelease", 50 }, { "cutoff", 6000 }, { "filterMod1Amount", 0 }, { "adsrDecay", 150 }, { "adsrSustain", 0 },
            { "adsrRelease", 200 }, { "reverb", 0.4f } } },
        { "Ladder Climber", "Patch Synth sequences", { { "shFrom", vco3Pulse }, { "vco3Low", 1 }, { "vco3Keys", 0 }, { "vco3Semi", -14 }, { "shRate", 5 },
            { "filterMod2From", sampleHold }, { "filterMod2Amount", 45 }, { "vco2Semi", 7 }, { "vco2Fine", 0 }, { "mix2Amount", 0.4f }, { "cutoff", 700 },
            { "resonance", 0.6f }, { "filterMod1Amount", 10 } } },

        { "Dying Battery", "Patch Synth effects", { { "vco1Fm1From", adsr }, { "vco1Fm1Amount", 40 }, { "vco2Fm2From", adsr }, { "vco2Fm2Amount", 38 },
            { "adsrAttack", 1 }, { "adsrDecay", 5000 }, { "adsrSustain", 0 }, { "adsrRelease", 1500 }, { "vcaFrom", adsr }, { "cutoff", 3000 }, { "filterMod1Amount", 20 },
            { "mix4Amount", 0.05f } } },
        { "Distant Artillery", "Patch Synth effects", { { "mix1Amount", 0 }, { "mix2Amount", 0 }, { "mix4Amount", 1 }, { "noiseColour", low }, { "cutoff", 90 },
            { "resonance", 0.6f }, { "filterMod1From", adsr }, { "filterMod1Amount", 50 }, { "adsrDecay", 700 }, { "adsrSustain", 0 }, { "adsrRelease", 1500 },
            { "reverb", 0.8f } } },
        { "Dolphin Radio", "Patch Synth effects", { { "mix1Amount", 0 }, { "mix2From", vco2Sine }, { "mix2Amount", 1 }, { "vco2Semi", 24 }, { "vco2Fm1From", lagOut },
            { "vco2Fm1Amount", 40 }, { "lagTime", 60 }, { "shRate", 5 }, { "cutoff", 9000 }, { "filterMod1Amount", 0 }, { "reverb", 0.5f } } },
        { "Machine Heartbeat", "Patch Synth effects", { { "mix1Amount", 0 }, { "mix2From", vco2Sine }, { "mix2Amount", 1 }, { "vco2Semi", -24 },
            { "vco2Fm1From", vco3Saw }, { "vco2Fm1Amount", 30 }, { "vco3Low", 1 }, { "vco3Keys", 0 }, { "vco3Semi", -12 }, { "vcaFrom", adsr }, { "cutoff", 800 },
            { "filterMod1Amount", 0 }, { "mode", oneNote }, { "reverb", 0.2f } } },
        { "Broken Teleprinter", "Patch Synth effects", { { "shRate", 24 }, { "vcaFrom", sampleHold }, { "vcaInitial", 0 }, { "vco1Fm2From", sampleHold },
            { "vco1Fm2Amount", 20 }, { "mix1From", vco1Square }, { "mix2Amount", 0 }, { "cutoff", 4000 }, { "resonance", 0.3f }, { "filterMod1Amount", 0 },
            { "mode", oneNote } } },
        { "Ghost In The Cable", "Patch Synth effects", { { "vco1Fm1From", vco2Sine }, { "vco1Fm1Amount", 45 }, { "vco2Low", 1 }, { "vco2Keys", 0 }, { "vco2Semi", 12 },
            { "vco1Fm2Amount", 0 }, { "mix2Amount", 0 }, { "mix1From", vco1Square }, { "filterMod2From", lagOut }, { "filterMod2Amount", 40 }, { "lagTime", 300 },
            { "cutoff", 900 }, { "resonance", 0.6f }, { "filterMod1Amount", 0 }, { "adsrAttack", 300 }, { "adsrRelease", 1200 }, { "reverb", 0.5f } } },
        { "Spinning Coin", "Patch Synth effects", { { "ringA", vco3Pulse }, { "ringB", vco2Sine }, { "vco2Semi", 24 }, { "vco3Low", 1 }, { "vco3Keys", 0 },
            { "vco3Semi", 30 }, { "vco3Fm1From", adsr }, { "vco3Fm1Amount", -40 }, { "mix1Amount", 0 }, { "mix2Amount", 0 }, { "mix5Amount", 1 }, { "cutoff", 9000 },
            { "filterMod1Amount", 0 }, { "adsrAttack", 2500 }, { "adsrSustain", 1 }, { "adsrRelease", 200 } } },
        { "Jungle Night", "Patch Synth effects", { { "mix1Amount", 0 }, { "mix2Amount", 0.4f }, { "mix2From", vco2Sine }, { "vco2Semi", 30 },
            { "vco2Fm1From", sampleHold }, { "vco2Fm1Amount", 15 }, { "vco2Fm2From", vco3Pulse }, { "vco2Fm2Amount", 10 }, { "vco3Low", 1 }, { "vco3Keys", 0 },
            { "vco3Semi", 24 }, { "mix4Amount", 0.15f }, { "shRate", 3 }, { "cutoff", 5000 }, { "filterMod1Amount", 0 }, { "adsrAttack", 400 }, { "adsrRelease", 1500 },
            { "reverb", 0.45f } } },
        { "Feedback Loop", "Patch Synth effects", { { "filterMod2From", filterOut }, { "filterMod2Amount", 60 }, { "vco1Fm1From", filterOut }, { "vco1Fm1Amount", 12 },
            { "cutoff", 700 }, { "resonance", 0.7f }, { "filterMod1Amount", 20 }, { "mix2Amount", 0.3f }, { "mode", oneNote }, { "adsrRelease", 500 }, { "reverb", 0.3f } } },

        { "Harmonic Screamer", "Patch Synth leads", { { "vco1Semi", 0 }, { "vco2Semi", 19 }, { "vco2Fine", 0 }, { "mix2From", vco2Saw }, { "mix2Amount", 0.4f },
            { "cutoff", 1200 }, { "resonance", 0.75f }, { "filterMod1From", ar }, { "filterMod1Amount", 45 }, { "arAttack", 200 }, { "arRelease", 700 },
            { "mode", legato }, { "glide", 50 } } },
        { "Two Against One", "Patch Synth leads", { { "vco2Semi", 3 }, { "vco2Fine", 0 }, { "vco3Semi", 0 }, { "mix1Amount", 0.6f }, { "mix2From", vco2Pulse },
            { "mix2Amount", 0.5f }, { "mix3From", vco3Saw }, { "mix3Amount", 0.4f }, { "cutoff", 2400 }, { "resonance", 0.2f }, { "filterMod1Amount", 30 },
            { "mode", oneNote }, { "glide", 25 } } },

        { "Metal Fog", "Patch Synth pads", { { "ringA", vco1Square }, { "ringB", vco3Pulse }, { "vco3Semi", 9 }, { "vco3Fine", 21 }, { "mix5Amount", 0.5f },
            { "mix1Amount", 0.2f }, { "mix2Amount", 0.2f }, { "noiseColour", pink }, { "mix4Amount", 0.1f }, { "cutoff", 1200 }, { "resonance", 0.3f },
            { "filterMod1Amount", 15 }, { "adsrAttack", 1400 }, { "adsrRelease", 3500 }, { "width", 1 }, { "reverb", 0.6f } } },

        { "Buzzing Banjo", "Patch Synth keys", { { "mix1From", vco1Square }, { "vco1Width", 0.08f }, { "mix2From", vco2Saw }, { "vco2Fine", 4 }, { "mix2Amount", 0.4f },
            { "cutoff", 2500 }, { "filterMod1Amount", 35 }, { "adsrDecay", 260 }, { "adsrSustain", 0 }, { "adsrRelease", 140 } } },
        { "Soft Square Organ", "Patch Synth keys", { { "mix1From", vco1Square }, { "mix2From", vco2Sine }, { "vco2Semi", 12 }, { "vco2Fine", 0 }, { "mix2Amount", 0.6f },
            { "cutoff", 1400 }, { "filterMod1Amount", 0 }, { "adsrSustain", 1 }, { "adsrRelease", 80 }, { "reverb", 0.2f } } },

        { "Wandering Lead", "Patch Synth leads", { { "filterMod2From", lagOut }, { "filterMod2Amount", 40 }, { "shRate", 4 }, { "lagTime", 120 }, { "cutoff", 1300 },
            { "resonance", 0.5f }, { "filterMod1Amount", 15 }, { "mode", legato }, { "glide", 60 }, { "vco2Fine", 10 } } },
        { "Reversed Attack", "Patch Synth leads", { { "arAttack", 700 }, { "arRelease", 50 }, { "vcaFrom", ar }, { "filterMod1From", ar }, { "filterMod1Amount", 50 },
            { "cutoff", 500 }, { "resonance", 0.3f }, { "mode", oneNote }, { "vco2Fine", 9 } } },

        { "Kick Me Bass", "Patch Synth basses", { { "vco1Semi", -12 }, { "vco2Semi", -12 }, { "vco2Fm1From", ar }, { "vco2Fm1Amount", 25 }, { "vco1Fm1From", ar },
            { "vco1Fm1Amount", 25 }, { "arAttack", 0.5f }, { "arRelease", 60 }, { "mix1Amount", 0.5f }, { "mix2From", vco2Sine }, { "mix2Amount", 0.9f },
            { "cutoff", 700 }, { "filterMod1Amount", 20 }, { "adsrDecay", 500 }, { "adsrSustain", 0.3f }, { "adsrRelease", 90 }, { "mode", oneNote } } },

        { "Rusty Gate", "Patch Synth effects", { { "vco1Fm1From", lagOut }, { "vco1Fm1Amount", 30 }, { "lagTime", 250 }, { "shRate", 3 }, { "ringA", vco1Square },
            { "ringB", vco2Sine }, { "vco2Semi", 15 }, { "mix1Amount", 0 }, { "mix2Amount", 0 }, { "mix5Amount", 1 }, { "cutoff", 2500 }, { "resonance", 0.6f },
            { "filterMod1Amount", 0 }, { "adsrAttack", 80 }, { "adsrRelease", 400 }, { "reverb", 0.35f } } },
        { "Slot Machine", "Patch Synth effects", { { "shRate", 15 }, { "vco2Fm1From", sampleHold }, { "vco2Fm1Amount", 30 }, { "mix1Amount", 0 },
            { "mix2From", vco2Pulse }, { "mix2Amount", 0.8f }, { "vco2Semi", 12 }, { "vcaFrom", adsr }, { "cutoff", 5000 }, { "filterMod1Amount", 0 },
            { "adsrDecay", 1500 }, { "adsrSustain", 0 }, { "adsrRelease", 600 }, { "reverb", 0.2f } } },
    };
    return sounds;
}

} // namespace ek
