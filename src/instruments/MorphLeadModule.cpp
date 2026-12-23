#include "MorphLeadModule.h"
#include <complex>
#include <numeric>

namespace ek
{

namespace
{
    enum Morph { mCutoff, mResonance, mEnv, mDrive, mFm, mPitch2, mMix, mWidth, mAttack, mDecay, mLfoRate, mLfoAmount };
    struct MorphInfo { const char *id, *name, *label; };
    constexpr MorphInfo morphInfo[MorphLeadModule::numMorphs] {
        { "morphCutoff", "Morph: cutoff", "Cutoff" },           { "morphResonance", "Morph: resonance", "Resonance" },
        { "morphEnv", "Morph: filter envelope", "Envelope" },   { "morphDrive", "Morph: drive", "Drive" },
        { "morphFm", "Morph: FM", "FM" },                       { "morphPitch2", "Morph: oscillator 2 pitch", "Osc 2 pitch" },
        { "morphMix", "Morph: mix", "Mix" },                    { "morphWidth", "Morph: pulse width", "Pulse width" },
        { "morphAttack", "Morph: loudness attack", "Attack" },  { "morphDecay", "Morph: loudness decay", "Decay" },
        { "morphLfoRate", "Morph: LFO speed", "LFO speed" },    { "morphLfoAmount", "Morph: LFO amount", "LFO amount" },
    };
}

MorphLeadModule::MorphLeadModule() : Module ({ "morph", "Morph Lead", "Two oscillators with sync and FM, and a morph that moves many knobs at once", 0xffec5b52, true })
{
    wave1 = &add (Param::choice ("wave1", "Oscillator 1 wave", { "Saw", "Pulse", "Triangle", "Sine" }, 0));
    pulseWidth = &add (Param::percent ("pulseWidth", "Pulse width", 0.5f));
    wave2 = &add (Param::choice ("wave2", "Oscillator 2 wave", { "Saw", "Pulse", "Triangle", "Sine", "Noise" }, 0));
    semi2 = &add (Param::linear ("semi2", "Oscillator 2 semitones", -24.0f, 48.0f, 0.0f, "st"));
    fine2 = &add (Param::linear ("fine2", "Oscillator 2 fine tune", -50.0f, 50.0f, 7.0f, "ct"));
    sync = &add (Param::toggle ("sync", "Oscillator 2 follows 1 (sync)", false));
    keys2 = &add (Param::toggle ("keys2", "Oscillator 2 follows the keys", true));
    fm = &add (Param::percent ("fm", "FM: oscillator 1 bends 2", 0.0f));
    mix = &add (Param::percent ("mix", "Mix of the two", 0.4f));
    noise = &add (Param::percent ("noise", "Noise", 0.0f));

    modAttack = &add (Param::logarithmic ("modAttack", "Mod envelope attack", 0.5f, 5000.0f, 0.5f, "ms"));
    modDecay = &add (Param::logarithmic ("modDecay", "Mod envelope decay", 5.0f, 8000.0f, 300.0f, "ms"));
    auto amount = Param::linear ("modAmount", "Mod envelope amount", -100.0f, 100.0f, 0.0f, "%");
    amount.bipolar = true;
    modAmount = &add (std::move (amount));
    modTo = &add (Param::choice ("modTo", "Mod envelope moves", { "Oscillator 2 pitch", "FM", "Pulse width" }, 0));

    filterType = &add (Param::choice ("filterType", "Filter", { "Low 12 dB", "Low 24 dB", "High-pass", "Band-pass", "Notch" }, 1));
    cutoff = &add (Param::logarithmic ("cutoff", "Cutoff", 20.0f, 18000.0f, 2000.0f, "Hz"));
    resonance = &add (Param::percent ("resonance", "Resonance", 0.2f));
    auto env = Param::linear ("filterEnv", "Filter envelope", -100.0f, 100.0f, 40.0f, "%");
    env.bipolar = true;
    filterEnvAmount = &add (std::move (env));
    keyTrack = &add (Param::choice ("keyTrack", "Key follow", { "Off", "1/3", "2/3", "Full" }, 2));
    filterTouch = &add (Param::percent ("filterTouch", "Filter envelope follows touch", 0.3f));
    drive = &add (Param::percent ("drive", "Drive", 0.0f));
    const auto contourOf = [this] (Param** to, const juce::String& id, const juce::String& name, float a, float d, float s, float r)
    {
        to[0] = &add (Param::logarithmic (id + "Attack", name + " attack", 0.5f, 10000.0f, a, "ms"));
        to[1] = &add (Param::logarithmic (id + "Decay", name + " decay", 5.0f, 12000.0f, d, "ms"));
        to[2] = &add (Param::percent (id + "Sustain", name + " sustain", s));
        to[3] = &add (Param::logarithmic (id + "Release", name + " release", 5.0f, 12000.0f, r, "ms"));
    };
    contourOf (filterAdsr, "filter", "Filter", 0.5f, 400.0f, 0.3f, 200.0f);
    contourOf (loudAdsr, "loud", "Loudness", 0.5f, 400.0f, 1.0f, 150.0f);
    loudTouch = &add (Param::percent ("loudTouch", "Louder when struck harder", 0.3f));

    lfoShape = &add (Param::choice ("lfoShape", "LFO shape", { "Triangle", "Saw", "Square", "Random", "Smooth random" }, 0));
    lfoRate = &add (Param::logarithmic ("lfoRate", "LFO speed", 0.05f, 40.0f, 4.0f, "Hz"));
    lfoFollow = &add (Param::choice ("lfoFollow", "LFO follows tempo", { "Off", "1/1", "1/2", "1/4", "1/4 triplet", "1/8", "1/8 triplet", "1/16", "1/16 triplet" }, 0));
    lfoAmount = &add (Param::percent ("lfoAmount", "LFO amount", 0.0f));
    lfoTo = &add (Param::choice ("lfoTo", "LFO moves", { "Pitch", "Oscillator 2 pitch", "Filter", "Pulse width", "FM", "Volume" }, 2));
    vibrato = &add (Param::percent ("vibrato", "Vibrato", 0.0f));
    vibratoRate = &add (Param::logarithmic ("vibratoRate", "Vibrato speed", 1.0f, 12.0f, 5.5f, "Hz"));
    vibratoDelay = &add (Param::linear ("vibratoDelay", "Vibrato comes in after", 0.0f, 3000.0f, 300.0f, "ms"));

    mode = &add (Param::choice ("mode", "Voices", { "Chords", "One note", "Legato" }, 0));
    unison = &add (Param::toggle ("unison", "Unison: three voices to a key", false));
    unisonDetune = &add (Param::percent ("unisonDetune", "Unison detune", 0.3f));
    auto g = Param::logarithmic ("glide", "Glide", 2.0f, 2500.0f, 2.0f, "ms");
    g.toText = [f = g.toText] (float n) { return n <= 0.0f ? juce::String ("Off") : f (n); };
    glide = &add (std::move (g));
    bendRange = &add (Param::linear ("bendRange", "Pitch wheel range", 1.0f, 12.0f, 2.0f, "st"));
    width = &add (Param::percent ("width", "Width", 0.4f));
    volume = &add (Param::linear ("volume", "Volume", -24.0f, 12.0f, 0.0f, "dB", 1));

    morphFrom = &add (Param::choice ("morphFrom", "Morph comes from", { "Mod wheel", "Touch", "Pressure", "Wheel or pressure" }, 0));
    for (int i = 0; i < numMorphs; ++i)
    {
        auto m = Param::linear (morphInfo[i].id, morphInfo[i].name, -100.0f, 100.0f, 0.0f, "%");
        m.bipolar = true;
        morphs[i] = &add (std::move (m));
    }
    transpose = &add (Param::linear ("transpose", "Both oscillators", -24.0f, 24.0f, 0.0f, "st"));
    ring = &add (Param::toggle ("ring", "Oscillator 2 is multiplied by 1 (ring)", false));
    fmBack = &add (Param::toggle ("fmBack", "FM the other way: oscillator 2 bends 1", false));

    impulse = &add (Param::choice ("impulse", "Impulse", { "Off", "1", "2", "3", "1 and 2", "1 and 3", "2 and 3", "All three" }, 0));
    learnImpulse = &add (Param::toggle ("learnImpulse", "Knobs moved now are the impulse's", false));
    jassert (params().size() <= (size_t) mostParams);
    for (auto& i : impulses) i.fill (-1.0f);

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
static float dampingOf (float resonance) { return 2.0f - 1.95f * juce::jlimit (0.0f, 1.0f, resonance); }

std::vector<Page> MorphLeadModule::panel()
{
    Graph filter;
    filter.type = Graph::Type::curve;
    filter.curve = [this] (float x)
    {
        const auto hz = 20.0f * std::pow (900.0f, x);
        const std::complex<float> s (0.0f, hz / cutoff->natural());
        std::complex<float> h;
        if (const auto type = filterType->choiceIndex(); type == low24)
        {
            const auto k = juce::jmin (3.9f, feedbackOf (resonance->get()));
            const auto one = 1.0f + s;
            h = (1.0f + 0.5f * k) / (one * one * one * one + k);
        }
        else
        {
            const auto k = dampingOf (resonance->get());
            const auto d = s * s + k * s + 1.0f;
            h = (type == low12 ? 1.0f : type == high ? s * s : type == band ? k * s : s * s + 1.0f) / d * (0.4f + 0.3f * k);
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
    auto loudKnobs = knobs ("loud");
    loudKnobs.push_back ({ "loudTouch", "Touch" });
    const auto morphKnobs = [] (int from, int to)
    {
        std::vector<Control> line;
        for (int i = from; i < to; ++i) line.push_back ({ morphInfo[i].id, morphInfo[i].label });
        return line;
    };
    return {
        { "Sound", {
            { { "Oscillator 1", 0.9f, { { { "wave1", "" } }, {}, { { "pulseWidth", "Pulse width" }, { "transpose", "Transpose" } } } },
              { "Oscillator 2", 1.2f, { { { "wave2", "" }, { "sync", "Sync" }, { "keys2", "Keys" } }, { { "ring", "Ring" }, { "fmBack", "FM from 2 to 1" } }, { { "semi2", "Semitones" }, { "fine2", "Fine" } } } },
              { "Mod envelope", 1.1f, { { { "modTo", "" } }, {}, { { "modAttack", "Attack" }, { "modDecay", "Decay" }, { "modAmount", "Amount" } } } },
              { "Mixer", 1.0f, { {}, {}, { { "fm", "FM" }, { "mix", "Mix" }, { "noise", "Noise" } } } } },
            { { "Filter", 1.5f, { { { "filterType", "" }, { "keyTrack", "Key follow" } },
                                  { { "cutoff", "Cutoff" }, { "resonance", "Resonance" }, { "filterEnv", "Envelope" }, { "filterTouch", "Touch" }, { "drive", "Drive" } } }, filter },
              { "Filter envelope", 1.0f, { knobs ("filter") }, envelopeGraph ("filter") },
              { "Loudness envelope", 1.2f, { loudKnobs }, envelopeGraph ("loud") } } } },
        { "Movement", {
            { { "LFO", 1.3f, { { { "lfoShape", "" }, { "lfoFollow", "Tempo" }, { "lfoTo", "To" } }, {}, { { "lfoRate", "Speed" }, { "lfoAmount", "Amount" } } } },
              { "Vibrato", 1.0f, { {}, {}, { { "vibrato", "Depth" }, { "vibratoRate", "Speed" }, { "vibratoDelay", "Comes in" } } } } },
            { { "Voices", 1.0f, { { { "mode", "" }, { "unison", "Unison" } },
                                  { { "unisonDetune", "Detune" }, { "glide", "Glide" }, { "bendRange", "Pitch wheel" }, { "width", "Width" }, { "volume", "Volume" } } } } } } },
        { "Morph", {
            { { "Morph: one gesture moves every knob below, each as far as it is set", 0.8f, { { { "morphFrom", "" } } } },
              { "Filter", 1.0f, { morphKnobs (mCutoff, mFm) } } },
            { { "Oscillators", 1.0f, { morphKnobs (mFm, mAttack) } },
              { "Envelope and LFO", 1.0f, { morphKnobs (mAttack, numMorphs) } } },
            { { "Impulse: other places for some knobs, at the press of a button; let a pedal learn it", 1.0f, { { { "impulse", "" }, { "learnImpulse", "Set it: choose one, move knobs" } } } } } } }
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

static float triangle (float phase) { return 1.0f - 4.0f * std::abs (phase - 0.5f); }

float MorphLeadModule::Contour::next (bool gate)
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

float MorphLeadModule::random()
{
    seed = seed * 1664525u + 1013904223u;
    return (float) (juce::int32) seed * 4.6566129e-10f;
}

double MorphLeadModule::lfoBeats() const
{
    static constexpr double beats[] { 0.0, 4.0, 2.0, 1.0, 2.0 / 3.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0 };
    return beats[juce::jlimit (0, 8, lfoFollow->choiceIndex())];
}

//==============================================================================
void MorphLeadModule::prepareToPlay (double sr, int)
{
    rate = 2.0f * (float) sr;
    bend = wheel = channelPressure = 0.0f;
    pedal = false;
    fresh = true;
    seed = 11;
    for (auto& v : voices)
    {
        v = {};
        v.phase1 = 0.5f + 0.5f * random();
        v.phase2 = 0.5f + 0.5f * random();
    }
    reset();
}

void MorphLeadModule::setImpulses (const std::vector<Settings>& all)
{
    const juce::SpinLock::ScopedLockType l (impulseLock);
    for (auto& i : impulses) i.fill (-1.0f);
    for (size_t n = 0; n < all.size() && n < impulses.size(); ++n)
        for (const auto& [id, value] : all[n])
            for (size_t k = 0; k < params().size(); ++k)
                if (params()[k]->spec.id == id) impulses[n][k] = juce::jlimit (0.0f, 1.0f, positionOf (*params()[k], value));
    touched();
}

float MorphLeadModule::impulseValue (int n, const Param& p) const
{
    const juce::SpinLock::ScopedLockType l (impulseLock);
    for (size_t k = 0; k < params().size(); ++k) if (params()[k] == &p) return impulses[(size_t) juce::jlimit (0, numImpulses - 1, n)][k];
    return -1.0f;
}

void MorphLeadModule::replacing()
{
    const juce::SpinLock::ScopedLockType l (impulseLock);
    loading = true;
    pressed = 0;
    wasLearning = false;
    for (auto& i : impulses) i.fill (-1.0f);
}

void MorphLeadModule::replaced()
{
    const juce::SpinLock::ScopedLockType l (impulseLock);
    loading = false;
}

void MorphLeadModule::followImpulse()
{
    const juce::SpinLock::ScopedTryLockType l (impulseLock);
    if (! l.isLocked() || loading) return;
    const auto want = impulse->choiceIndex();
    const auto learns = learnImpulse->isOn(), stopped = wasLearning && ! learns;
    wasLearning = learns;
    if (want == pressed && ! stopped) return;
    const auto& all = params();
    const auto isOurs = [&] (size_t k) { return all[k] == impulse || all[k] == learnImpulse; };
    if (pressed > 0)
    {
        auto& set = impulses[(size_t) pressed - 1];
        if (learns || stopped)
            for (size_t k = 0; k < all.size(); ++k) if (! isOurs (k)) set[k] = std::abs (all[k]->get() - before[k]) > 1.0e-6f ? all[k]->get() : -1.0f;
        if (want == pressed) return;
        for (size_t k = 0; k < all.size(); ++k) if (set[k] >= 0.0f) all[k]->set (before[k]);
    }
    pressed = want;
    if (pressed == 0) return;
    const auto& set = impulses[(size_t) pressed - 1];
    for (size_t k = 0; k < all.size(); ++k)
    {
        before[k] = all[k]->get();
        if (set[k] >= 0.0f) all[k]->set (set[k]);
    }
}

void MorphLeadModule::saveExtra (juce::XmlElement& xml) const
{
    const juce::SpinLock::ScopedLockType l (impulseLock);
    const auto& all = params();
    for (size_t n = 0; n < impulses.size(); ++n)
    {
        juce::XmlElement* to = nullptr;
        for (size_t k = 0; k < all.size(); ++k)
            if (impulses[n][k] >= 0.0f)
            {
                if (to == nullptr) { to = xml.createNewChildElement ("Impulse"); to->setAttribute ("number", (int) n + 1); }
                auto* e = to->createNewChildElement ("Set");
                e->setAttribute ("id", all[k]->spec.id);
                e->setAttribute ("value", impulses[n][k]);
            }
    }
    // While one is on, what is saved as the sound's own is what the knobs go back to
    if (pressed > 0)
        for (size_t k = 0; k < all.size(); ++k)
            if (impulses[(size_t) pressed - 1][k] >= 0.0f)
                if (auto* e = xml.getChildByAttribute ("id", all[k]->spec.id)) e->setAttribute ("value", before[k]);
}

void MorphLeadModule::loadExtra (const juce::XmlElement& xml)
{
    const juce::SpinLock::ScopedLockType l (impulseLock);
    for (auto* i : xml.getChildWithTagNameIterator ("Impulse"))
        if (const auto n = i->getIntAttribute ("number"); n >= 1 && n <= numImpulses)
            for (auto* e : i->getChildWithTagNameIterator ("Set"))
                for (size_t k = 0; k < params().size(); ++k)
                    if (params()[k] != impulse && params()[k] != learnImpulse && params()[k]->spec.id == e->getStringAttribute ("id"))
                        if (const auto v = (float) e->getDoubleAttribute ("value", -1.0); std::isfinite (v)) impulses[(size_t) n - 1][k] = juce::jmin (1.0f, v);
}

void MorphLeadModule::reset()
{
    numHeld = 0;
    playing = mode->choiceIndex() + (unison->isOn() ? 8 : 0);
    for (auto& v : voices) rest (v);
    for (auto& h : history) h.fill (0.0f);
    dc.fill (0.0f);
    quiet = 1 << 20;
}

void MorphLeadModule::rest (Voice& v)
{
    v.gate = v.sounding = false;
    v.filterEnv.level = v.loudEnv.level = v.modEnv.level = 0.0f;
    v.stages.fill (0.0f);
    v.previous2 = 0.0f;
}

void MorphLeadModule::start (Voice& v, int key, int strength, bool again)
{
    const auto noGlide = glide->natural() <= 2.0f;
    v.key = key;
    v.goal = (float) key;
    if (noGlide) v.note = v.goal; // otherwise it glides from where it was
    if (! again) return;          // legato: only the pitch moves
    v.velocity = (float) strength / 127.0f;
    v.pressure = 0.0f;
    if (! v.sounding) v.since = 0.0f;
    v.filterEnv.rising = v.loudEnv.rising = v.modEnv.rising = true;
    v.modEnv.level = 0.0f;
    v.gate = v.sounding = true;
    v.age = ++strikes;
}

void MorphLeadModule::playKey (int key, int strength)
{
    // For each voice of a unison: the same key again, else a resting voice, else the one that was let go or struck first
    const auto n = stack();
    std::array<Voice*, 3> chosen {};
    for (int c = 0; c < n; ++c)
    {
        Voice* best = nullptr;
        const auto rank = [key] (const Voice& v) { return v.sounding && v.key == key ? 0 : ! v.sounding ? 1 : ! v.gate ? 2 : 3; };
        for (auto& v : voices)
        {
            if (std::find (chosen.begin(), chosen.begin() + c, &v) != chosen.begin() + c) continue;
            if (best == nullptr) { best = &v; continue; }
            if (const auto a = rank (v), b = rank (*best); a < b || (a == b && v.age < best->age)) best = &v;
        }
        chosen[(size_t) c] = best;
        best->detune = n == 1 ? 0.0f : (float) c - 1.0f;
        best->place = n == 1 ? 0.0f : (float) c - 1.0f;
        start (*best, key, strength, true);
    }
}

void MorphLeadModule::releaseUnheld()
{
    for (auto& v : voices)
        if (v.gate && std::none_of (held.begin(), held.begin() + numHeld, [&] (const Held& h) { return h.key == v.key; })) v.gate = false;
}

void MorphLeadModule::toNewest (bool pressed)
{
    // One note at a time, on the first voices: the newest key held
    const auto n = stack();
    if (numHeld == 0) { for (auto& v : voices) v.gate = false; return; }
    const auto& newest = held[(size_t) numHeld - 1];
    for (int c = 0; c < n; ++c)
    {
        auto& v = voices[(size_t) c];
        v.detune = v.place = n == 1 ? 0.0f : (float) c - 1.0f;
        const auto smooth = mode->choiceIndex() == legato && v.gate;
        if (pressed || v.key != newest.key || ! v.gate) start (v, newest.key, newest.velocity, ! smooth);
    }
}

void MorphLeadModule::handle (const juce::MidiMessage& m)
{
    const auto drop = [this] (auto gone)
    {
        const auto end = std::remove_if (held.begin(), held.begin() + numHeld, gone);
        numHeld = (int) (end - held.begin());
    };
    const auto chords = mode->choiceIndex() == poly;
    if (m.isNoteOn())
    {
        drop ([&] (const Held& h) { return h.key == m.getNoteNumber(); });
        if (numHeld == (int) held.size()) drop ([first = held[0].key] (const Held& h) { return h.key == first; });
        held[(size_t) numHeld++] = { m.getNoteNumber(), m.getVelocity(), true };
        if (chords) { playKey (m.getNoteNumber(), m.getVelocity()); releaseUnheld(); }
        else        toNewest (true);
    }
    else if (m.isNoteOff())
    {
        if (pedal) { for (auto& h : held) if (h.key == m.getNoteNumber()) h.down = false; return; }
        drop ([&] (const Held& h) { return h.key == m.getNoteNumber(); });
        if (chords) releaseUnheld(); else toNewest (false);
    }
    else if (m.isSustainPedalOn()) pedal = true;
    else if (m.isSustainPedalOff())
    {
        pedal = false;
        drop ([] (const Held& h) { return ! h.down; });
        if (chords) releaseUnheld(); else toNewest (false);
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

void MorphLeadModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const auto total = buffer.getNumSamples();
    float* out[] { buffer.getWritePointer (0), buffer.getWritePointer (1) };
    followImpulse();

    // A new way of playing starts afresh: the voices fade as they would when let go
    if (const auto p = mode->choiceIndex() + (unison->isOn() ? 8 : 0); p != playing)
    {
        playing = p;
        numHeld = 0;
        for (auto& v : voices) v.gate = false;
    }

    enum { cutoffAt, resonanceAt, envAt, fmAt, mixAt, widthAt, driveAt, pitch2At };
    const std::array<float, 8> set { std::log2 (cutoff->natural()), resonance->get(), filterEnvAmount->natural() * 0.01f, fm->get(), mix->get(), pulseWidth->get(),
                                     drive->get(), semi2->natural() + fine2->natural() * 0.01f };
    if (std::exchange (fresh, false)) now = set;

    std::array<float, numMorphs> depth {};
    for (int i = 0; i < numMorphs; ++i) depth[(size_t) i] = morphs[i]->natural() * 0.01f;
    const auto from = morphFrom->choiceIndex();
    const auto morphOf = [&] (const Voice& v)
    {
        const auto pressure = juce::jmax (channelPressure, v.pressure);
        return from == 0 ? wheel : from == 1 ? v.velocity : from == 2 ? pressure : juce::jmax (wheel, pressure);
    };

    const auto stepOf = [this] (float ms) { return 1.0f - std::exp (-1.0f / (juce::jmax (0.05f, ms) * 0.001f * rate)); };
    for (auto& v : voices)
    {
        const auto m = morphOf (v);
        v.filterEnv.attack = stepOf (filterAdsr[0]->natural() / 1.466f);
        v.filterEnv.decay = stepOf (filterAdsr[1]->natural() / 3.0f);
        v.filterEnv.sustain = filterAdsr[2]->get();
        v.filterEnv.release = stepOf (filterAdsr[3]->natural() / 4.6f);
        v.loudEnv.attack = stepOf (loudAdsr[0]->natural() * std::exp2 (4.0f * m * depth[mAttack]) / 1.466f); // it aims beyond the top, and gets there in the time shown
        v.loudEnv.decay = stepOf (loudAdsr[1]->natural() * std::exp2 (4.0f * m * depth[mDecay]) / 3.0f);
        v.loudEnv.sustain = loudAdsr[2]->get();
        v.loudEnv.release = stepOf (loudAdsr[3]->natural() / 4.6f);
        v.modEnv.attack = stepOf (modAttack->natural() / 1.466f);
        v.modEnv.decay = v.modEnv.release = stepOf (modDecay->natural() / 3.0f);
        v.modEnv.sustain = 0.0f;
    }

    const auto pi = juce::MathConstants<float>::pi, twoPi = 2.0f * pi;
    const auto knob = stepOf (12.0f), lfoEase = stepOf (1.5f);
    const auto slide = glide->natural() <= 2.0f ? 1.0f : stepOf (glide->natural() / 3.0f);
    const auto n = stack();
    const auto loud = 0.4f * juce::Decibels::decibelsToGain (volume->natural()) * (n == 3 ? 0.6f : 1.0f);
    const auto blockDc = 1.0f - std::exp (-2.0f * pi * 8.0f / rate);
    const auto shape1 = wave1->choiceIndex(), shape2 = wave2->choiceIndex(), type = filterType->choiceIndex();
    const auto syncOn = sync->isOn() && shape2 != 4, keysOn = keys2->isOn();
    const auto modAmountNow = modAmount->natural() * 0.01f, noiseNow = noise->get();
    const auto modTarget = modTo->choiceIndex(), lfoTarget = lfoTo->choiceIndex();
    const auto track = (float) keyTrack->choiceIndex() / 3.0f, touchFilter = filterTouch->get(), touchLoud = loudTouch->get();
    const auto lfoShapeNow = lfoShape->choiceIndex();
    const auto vibratoDepth = vibrato->get() * vibrato->get();
    const auto vibratoStep = (double) vibratoRate->natural() / (double) rate;
    const auto delay = vibratoDelay->natural() * 0.001f;
    const auto spread = unisonDetune->get() * unisonDetune->get() * 0.5f, widthNow = width->get();
    const auto semis = bendRange->natural(), shift = transpose->natural();
    const auto ringOn = ring->isOn(), fmFrom2 = fmBack->isOn();

    // The LFO's speed can only follow what all voices share: the wheel or the keyboard's pressure
    const auto shared = from == 0 ? wheel : from == 2 ? channelPressure : from == 3 ? juce::jmax (wheel, channelPressure) : 0.0f;
    const auto sr = (double) rate;
    const auto beats = lfoBeats(), tempo = juce::jmax (1.0, clock.tempo.load (std::memory_order_relaxed));
    const auto beat = clock.beat.load (std::memory_order_relaxed);
    const auto lfoStep = (beats > 0.0 ? tempo / 60.0 / beats / sr : (double) lfoRate->natural() / sr) * std::exp2 (3.0 * shared * depth[mLfoRate]);
    const auto beatStep = tempo / 60.0 / sr;
    const auto locked = beats > 0.0 && beat >= 0.0;

    const auto wave = [] (int shape, float phase, float width, float step)
    {
        return shape == 0 ? saw (phase, step) : shape == 1 ? pulse (phase, width, step) : shape == 2 ? triangle (phase) : std::sin (2.0f * juce::MathConstants<float>::pi * phase);
    };
    const auto plain2 = [shape2] (float phase, float width)
    {
        return shape2 == 0 ? 1.0f - 2.0f * phase : shape2 == 1 ? plainPulse (phase, width) : shape2 == 2 ? triangle (phase) : std::sin (2.0f * juce::MathConstants<float>::pi * phase);
    };

    auto event = midi.begin();
    for (int i = 0; i < total; ++i)
    {
        for (; event != midi.end() && (*event).samplePosition <= i; ++event) handle ((*event).getMessage());

        auto any = false;
        for (auto& v : voices)
        {
            if (v.sounding && ! v.gate && v.loudEnv.level < 1.0e-5f) rest (v);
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
            if (lfoTurn >= 1.0 || lfoTurn < before - 0.5) { lfoFrom = lfoHeld; lfoHeld = random(); } // a new random step each time round
            lfoTurn -= std::floor (lfoTurn);
            const auto t = (float) lfoTurn;
            const float shapes[] { triangle (t), 1.0f - 2.0f * t, t < 0.5f ? 1.0f : -1.0f, lfoHeld, lfoFrom + (lfoHeld - lfoFrom) * t * t * (3.0f - 2.0f * t) };
            lfoSmooth += (shapes[juce::jlimit (0, 4, lfoShapeNow)] - lfoSmooth) * lfoEase;
            vibratoTurn += vibratoStep;
            vibratoTurn -= std::floor (vibratoTurn);
            const auto shake = std::sin (twoPi * (float) vibratoTurn) * vibratoDepth;

            for (int k = 0; k < numVoices; ++k)
            {
                auto& v = voices[(size_t) k];
                if (! v.sounding) continue;
                const auto m = morphOf (v);
                v.note += (v.goal - v.note) * slide;
                v.since += 1.0f / rate;
                const auto lfo = lfoSmooth * juce::jlimit (0.0f, 1.0f, lfoAmount->get() + m * depth[mLfoAmount]);
                const auto modEnvNow = v.modEnv.next (v.gate) * modAmountNow;
                const auto fade = delay <= 0.001f ? 1.0f : juce::jmin (1.0f, v.since / delay);
                const auto played = v.note + bend * semis + shake * fade + v.detune * spread + (lfoTarget == 0 ? lfo * 12.0f : 0.0f);
                const auto pitch = played + shift; // what the oscillators play; the filter follows the keys

                // Oscillator 1, which leads; then 2, which can follow it round and be bent by it
                const auto step1 = juce::jlimit (1.0e-7f, 0.25f, 440.0f * std::exp2 ((pitch - 69.0f) / 12.0f) / rate);
                v.phase1 += step1;
                const auto wrapped = v.phase1 >= 1.0f;
                if (wrapped) v.phase1 -= 1.0f;
                const auto pw = juce::jlimit (0.05f, 0.95f, now[widthAt] + m * depth[mWidth] * 0.45f + (modTarget == 2 ? 0.45f * modEnvNow : 0.0f) + (lfoTarget == 3 ? 0.45f * lfo : 0.0f));

                const auto pitch2 = (keysOn ? pitch : 60.0f + bend * semis + shift) + now[pitch2At] + 24.0f * m * depth[mPitch2]
                                  + (modTarget == 0 ? 24.0f * modEnvNow : 0.0f) + (lfoTarget == 1 ? lfo * 12.0f : 0.0f);
                const auto step2 = juce::jlimit (1.0e-7f, 0.25f, 440.0f * std::exp2 ((pitch2 - 69.0f) / 12.0f) / rate);
                const auto fmNow = juce::jlimit (0.0f, 1.0f, now[fmAt] + m * depth[mFm] + (modTarget == 1 ? modEnvNow : 0.0f) + (lfoTarget == 4 ? lfo : 0.0f));
                const auto push = fmNow * fmNow * 1.5f; // how far, in turns, one pushes the other along
                auto at1 = v.phase1;
                if (fmFrom2) { at1 += push * v.previous2; at1 -= std::floor (at1); }
                const auto o1 = wave (shape1, at1, pw, step1);
                const auto bent = fmFrom2 ? 0.0f : push * o1;
                const auto at2 = [bent] (float p) { p += bent; return p - std::floor (p); };
                v.phase2 += step2;
                if (v.phase2 >= 1.0f) v.phase2 -= 1.0f;
                float o2;
                if (shape2 == 4) o2 = random();
                else if (syncOn && wrapped)
                {
                    // Started again when 1 came round, part of a sample ago; the jump is smoothed on both sides of it
                    const auto since = juce::jlimit (0.0f, 1.0f, v.phase1 / step1);
                    auto before2 = v.phase2 - since * step2;
                    if (before2 < 0.0f) before2 += 1.0f;
                    v.phase2 = since * step2;
                    const auto jump = plain2 (at2 (0.0f), pw) - plain2 (at2 (before2), pw);
                    v.previous2 += 0.5f * jump * since * since;
                    o2 = plain2 (at2 (v.phase2), pw) - 0.5f * jump * (1.0f - since) * (1.0f - since);
                }
                else o2 = wave (shape2, at2 (v.phase2), pw, step2);
                auto heard2 = std::exchange (v.previous2, o2);
                if (ringOn) heard2 *= o1;

                const auto mixNow = juce::jlimit (0.0f, 1.0f, now[mixAt] + m * depth[mMix]);
                const auto x = (1.0f - mixNow) * o1 + mixNow * heard2 + noiseNow * random() * 0.7f;

                // The filter, swept by its envelope, the keys, the LFO and the morph
                const auto fEnv = v.filterEnv.next (v.gate);
                const auto envNow = juce::jlimit (-1.0f, 1.0f, now[envAt] + m * depth[mEnv]) * (1.0f - touchFilter * (1.0f - v.velocity));
                const auto octaves = now[cutoffAt] + 5.0f * m * depth[mCutoff] + envNow * fEnv * 7.0f + track * (played - 60.0f) / 12.0f + (lfoTarget == 2 ? lfo * 4.0f : 0.0f);
                const auto res = juce::jlimit (0.0f, 1.0f, now[resonanceAt] + m * depth[mResonance]);
                float y;
                if (type == low24)
                {
                    // Four poles, solved together so that resonance stays in tune however high it is turned
                    const auto k4 = feedbackOf (res);
                    const auto g = std::tan (pi * juce::jlimit (20.0f, 0.2f * rate, std::exp2 (octaves)) / rate);
                    const auto G = g / (1.0f + g);
                    const auto S = (G * G * G * v.stages[0] + G * G * v.stages[1] + G * v.stages[2] + v.stages[3]) / (1.0f + g);
                    y = std::tanh ((0.5f * (1.0f + 0.5f * k4) * x - k4 * S) / (1.0f + k4 * G * G * G * G));
                    for (auto& st : v.stages)
                    {
                        const auto vv = G * (y - st);
                        y = vv + st;
                        st = y + vv;
                    }
                }
                else
                {
                    // Two poles, any of four ways out
                    const auto g = std::tan (pi * juce::jlimit (20.0f, 0.45f * rate, std::exp2 (octaves)) / rate);
                    const auto damping = dampingOf (res);
                    const auto a1 = 1.0f / (1.0f + g * (g + damping)), a2 = g * a1, a3 = g * a2;
                    const auto in = std::tanh (0.7f * x);
                    const auto v3 = in - v.stages[1];
                    const auto v1 = a1 * v.stages[0] + a2 * v3;
                    const auto v2 = v.stages[1] + a2 * v.stages[0] + a3 * v3;
                    v.stages[0] = 2.0f * v1 - v.stages[0];
                    v.stages[1] = 2.0f * v2 - v.stages[1];
                    y = (type == low12 ? v2 : type == high ? in - damping * v1 - v2 : type == band ? damping * v1 : in - damping * v1) * (0.4f + 0.3f * damping);
                }
                if (const auto d = juce::jlimit (0.0f, 1.0f, now[driveAt] + m * depth[mDrive]); d > 0.0f)
                    y = std::tanh (y * (1.0f + 8.0f * d)) / (1.0f + 2.5f * d);

                const auto level = v.loudEnv.next (v.gate) * (1.0f - touchLoud * (1.0f - v.velocity)) * (lfoTarget == 5 ? 1.0f - 0.5f * (lfo + std::abs (lfo)) : 1.0f);
                const auto heard = y * level;
                const auto place = n == 3 ? v.place : 0.25f * ((float) (k % 4) / 1.5f - 1.0f);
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
const std::vector<MorphLeadSound>& morphLeadSounds()
{
    enum { sawWave, pulseWave, triangleWave, sineWave };
    enum { noiseWave = 4 };
    enum { toPitch2, toFm, toWidth };
    enum { low12, low24, high, band, notch };
    enum { chords, oneNote, legato };
    enum { byWheel, byTouch, byPressure, byEither };
    enum { lfoPitch, lfoPitch2, lfoFilter, lfoWidth, lfoFm, lfoVolume };
    enum { triangleShape, sawShape, squareShape, randomShape, smoothShape };
    enum { off, whole, half, quarter, quarterT, eighth, eighthT, sixteenth, sixteenthT };
    static const std::vector<MorphLeadSound> sounds {
        // Leads
        { "Sync Scream", "Morph Lead leads", { { "sync", 1 }, { "semi2", 12 }, { "fine2", 0 }, { "mix", 0.8f }, { "modTo", toPitch2 }, { "modAmount", 60 }, { "modDecay", 600 },
            { "cutoff", 4000 }, { "filterEnv", 20 }, { "mode", legato }, { "glide", 40 }, { "vibrato", 0.3f }, { "morphPitch2", 50 }, { "volume", -3 } } },
        { "Classic Lead", "Morph Lead leads", { { "fine2", 9 }, { "cutoff", 2500 }, { "resonance", 0.3f }, { "filterEnv", 35 }, { "mode", legato }, { "glide", 30 },
            { "vibrato", 0.35f }, { "morphCutoff", 40 }, { "morphResonance", 30 }, { "volume", 0 } } },
        { "FM Bell Lead", "Morph Lead leads", { { "wave1", sineWave }, { "wave2", sineWave }, { "semi2", 19 }, { "fm", 0.45f }, { "mix", 1 }, { "modTo", toFm }, { "modAmount", 50 },
            { "modDecay", 500 }, { "filterType", low12 }, { "cutoff", 6000 }, { "filterEnv", 0 }, { "mode", oneNote }, { "morphFm", 50 }, { "volume", -1 } } },
        { "Unison Lead", "Morph Lead leads", { { "unison", 1 }, { "unisonDetune", 0.45f }, { "fine2", 12 }, { "cutoff", 3000 }, { "resonance", 0.2f }, { "filterEnv", 25 },
            { "mode", legato }, { "glide", 50 }, { "width", 0.8f }, { "morphCutoff", 35 }, { "morphDrive", 60 }, { "volume", 0 } } },
        { "Square Whistle", "Morph Lead leads", { { "wave1", pulseWave }, { "wave2", pulseWave }, { "pulseWidth", 0.3f }, { "semi2", 12 }, { "fine2", 3 }, { "mix", 0.3f },
            { "filterType", low12 }, { "cutoff", 2500 }, { "filterEnv", 15 }, { "mode", legato }, { "glide", 70 }, { "vibrato", 0.3f }, { "vibratoDelay", 500 },
            { "morphWidth", -50 }, { "volume", -2 } } },
        { "Pressure Lead", "Morph Lead leads", { { "sync", 1 }, { "semi2", 7 }, { "mix", 0.7f }, { "cutoff", 1800 }, { "resonance", 0.35f }, { "filterEnv", 20 }, { "mode", legato },
            { "morphFrom", byEither }, { "morphCutoff", 45 }, { "morphPitch2", 30 }, { "morphLfoAmount", 25 }, { "lfoTo", lfoPitch }, { "lfoRate", 5.5f }, { "volume", 0 } } },

        // Basses
        { "Punch Bass", "Morph Lead basses", { { "semi2", -12 }, { "fine2", 5 }, { "mix", 0.5f }, { "cutoff", 300 }, { "resonance", 0.3f }, { "filterEnv", 55 }, { "filterDecay", 220 },
            { "filterSustain", 0 }, { "loudRelease", 60 }, { "mode", oneNote }, { "morphCutoff", 30 }, { "morphDrive", 50 }, { "volume", 0 } } },
        { "FM Bass", "Morph Lead basses", { { "wave1", sineWave }, { "wave2", sawWave }, { "semi2", 0 }, { "fine2", 0 }, { "fm", 0.35f }, { "mix", 1 }, { "modTo", toFm }, { "modAmount", 40 },
            { "modDecay", 150 }, { "filterType", low12 }, { "cutoff", 900 }, { "filterEnv", 30 }, { "filterDecay", 250 }, { "filterSustain", 0.2f }, { "loudRelease", 60 },
            { "mode", oneNote }, { "morphFm", 40 }, { "volume", 0 } } },
        { "Sync Bass", "Morph Lead basses", { { "sync", 1 }, { "semi2", 5 }, { "mix", 0.7f }, { "modTo", toPitch2 }, { "modAmount", 35 }, { "modDecay", 180 }, { "cutoff", 600 },
            { "resonance", 0.25f }, { "filterEnv", 40 }, { "filterDecay", 300 }, { "filterSustain", 0.1f }, { "loudRelease", 60 }, { "mode", oneNote }, { "drive", 0.3f }, { "volume", -2 } } },
        { "Rubber Bass", "Morph Lead basses", { { "wave1", pulseWave }, { "wave2", triangleWave }, { "semi2", -12 }, { "fine2", 0 }, { "mix", 0.5f }, { "filterType", low24 }, { "cutoff", 180 },
            { "resonance", 0.6f }, { "filterEnv", 50 }, { "filterDecay", 160 }, { "filterSustain", 0 }, { "loudRelease", 70 }, { "mode", legato }, { "glide", 60 }, { "volume", 4 } } },

        // Pads and strings
        { "Morph Pad", "Morph Lead pads", { { "fine2", 10 }, { "cutoff", 800 }, { "resonance", 0.2f }, { "filterEnv", 15 }, { "filterAttack", 900 }, { "loudAttack", 500 },
            { "loudRelease", 1500 }, { "lfoTo", lfoWidth }, { "wave1", pulseWave }, { "lfoAmount", 0.3f }, { "lfoRate", 0.6f }, { "morphCutoff", 50 }, { "morphAttack", -60 },
            { "width", 0.8f }, { "volume", 1 } } },
        { "Unison Strings", "Morph Lead pads", { { "unison", 1 }, { "unisonDetune", 0.35f }, { "fine2", 6 }, { "cutoff", 2500 }, { "filterEnv", 5 }, { "loudAttack", 350 },
            { "loudRelease", 900 }, { "width", 0.9f }, { "vibrato", 0.15f }, { "morphCutoff", 30 }, { "volume", 0 } } },
        { "Notch Sweep Pad", "Morph Lead pads", { { "filterType", notch }, { "cutoff", 400 }, { "resonance", 0.5f }, { "filterEnv", 0 }, { "lfoTo", lfoFilter }, { "lfoAmount", 0.5f },
            { "lfoRate", 0.25f }, { "lfoShape", triangleShape }, { "loudAttack", 600 }, { "loudRelease", 1800 }, { "width", 0.8f }, { "volume", 1 } } },
        { "Glass Pad", "Morph Lead pads", { { "wave1", triangleWave }, { "wave2", sineWave }, { "semi2", 12 }, { "fm", 0.25f }, { "mix", 0.4f }, { "filterType", low12 }, { "cutoff", 5000 },
            { "filterEnv", 0 }, { "loudAttack", 400 }, { "loudRelease", 2000 }, { "morphFm", 40 }, { "width", 0.8f }, { "volume", 1 } } },

        // Brass and stabs
        { "Hard Brass", "Morph Lead brass", { { "fine2", 8 }, { "cutoff", 700 }, { "resonance", 0.15f }, { "filterEnv", 50 }, { "filterAttack", 40 }, { "filterDecay", 500 },
            { "filterSustain", 0.4f }, { "loudAttack", 15 }, { "loudRelease", 200 }, { "morphFrom", byTouch }, { "morphCutoff", 35 }, { "morphEnv", 30 }, { "volume", 0 } } },
        { "Unison Stab", "Morph Lead brass", { { "unison", 1 }, { "unisonDetune", 0.5f }, { "semi2", 7 }, { "fine2", 0 }, { "mix", 0.5f }, { "cutoff", 900 }, { "resonance", 0.3f }, { "filterEnv", 50 },
            { "filterDecay", 300 }, { "filterSustain", 0 }, { "loudDecay", 500 }, { "loudSustain", 0.2f }, { "loudRelease", 120 }, { "width", 0.9f }, { "volume", 9 } } },
        { "Band Brass", "Morph Lead brass", { { "filterType", band }, { "cutoff", 900 }, { "resonance", 0.35f }, { "filterEnv", 40 }, { "filterAttack", 60 }, { "filterDecay", 700 },
            { "filterSustain", 0.5f }, { "loudAttack", 20 }, { "morphCutoff", 40 }, { "volume", 6 } } },

        // Keys and plucks
        { "Pluck", "Morph Lead keys", { { "fine2", 6 }, { "cutoff", 400 }, { "resonance", 0.3f }, { "filterEnv", 60 }, { "filterDecay", 250 }, { "filterSustain", 0 }, { "loudDecay", 900 },
            { "loudSustain", 0 }, { "loudRelease", 400 }, { "morphFrom", byTouch }, { "morphDecay", 60 }, { "morphCutoff", 30 }, { "volume", 4 } } },
        { "Clavi Pulse", "Morph Lead keys", { { "wave1", pulseWave }, { "pulseWidth", 0.15f }, { "mix", 0 }, { "filterType", high }, { "cutoff", 300 }, { "resonance", 0.3f }, { "filterEnv", 20 },
            { "filterDecay", 200 }, { "filterSustain", 0 }, { "loudDecay", 500 }, { "loudSustain", 0.2f }, { "loudRelease", 100 }, { "morphWidth", 40 }, { "volume", 6 } } },
        { "FM Piano", "Morph Lead keys", { { "wave1", sineWave }, { "wave2", sineWave }, { "semi2", 12 }, { "fm", 0.3f }, { "mix", 0.6f }, { "modTo", toFm }, { "modAmount", 40 },
            { "modDecay", 600 }, { "filterType", low12 }, { "cutoff", 6000 }, { "filterEnv", 0 }, { "loudDecay", 2500 }, { "loudSustain", 0 }, { "loudRelease", 500 },
            { "morphFrom", byTouch }, { "morphFm", 50 }, { "volume", 4 } } },

        // Effects
        { "Random Bleeps", "Morph Lead effects", { { "wave1", pulseWave }, { "sync", 1 }, { "semi2", 12 }, { "mix", 0.7f }, { "lfoTo", lfoPitch2 }, { "lfoShape", randomShape },
            { "lfoAmount", 0.6f }, { "lfoFollow", sixteenth }, { "cutoff", 3000 }, { "filterEnv", 0 }, { "volume", -1 } } },
        { "Wobble Lead", "Morph Lead effects", { { "unison", 1 }, { "unisonDetune", 0.3f }, { "cutoff", 400 }, { "resonance", 0.5f }, { "filterEnv", 0 }, { "lfoTo", lfoFilter }, { "lfoAmount", 0.6f },
            { "lfoFollow", eighth }, { "lfoShape", triangleShape }, { "drive", 0.4f }, { "mode", legato }, { "morphLfoRate", 60 }, { "volume", 0 } } },

        // More of each
        { "Reverse FM Lead", "Morph Lead leads", { { "wave1", sawWave }, { "wave2", triangleWave }, { "fmBack", 1 }, { "fm", 0.35f }, { "semi2", 12 }, { "fine2", 0 }, { "mix", 0.15f }, { "modTo", toFm }, { "modAmount", 35 }, { "modDecay", 400 }, { "cutoff", 4500 }, { "filterEnv", 15 }, { "mode", legato },
            { "glide", 35 }, { "vibrato", 0.3f }, { "morphFm", 50 }, { "volume", -1 } } },
        { "Ring Lead", "Morph Lead leads", { { "ring", 1 }, { "wave1", pulseWave }, { "wave2", triangleWave }, { "semi2", 7 }, { "fine2", 0 }, { "mix", 0.55f }, { "cutoff", 3200 }, { "resonance", 0.25f }, { "filterEnv", 20 }, { "mode", legato }, { "glide", 45 }, { "morphPitch2", 50 }, { "volume", 0 } } },
        { "Octave Duo", "Morph Lead leads", { { "wave1", pulseWave }, { "pulseWidth", 0.4f }, { "wave2", sawWave }, { "semi2", 12 }, { "fine2", 4 }, { "mix", 0.4f }, { "cutoff", 2800 }, { "resonance", 0.15f }, { "filterEnv", 25 }, { "mode", oneNote }, { "glide", 25 }, { "vibrato", 0.25f },
            { "morphCutoff", 35 }, { "morphMix", 40 }, { "volume", -1 } } },
        { "Driven Solo", "Morph Lead leads", { { "fine2", 6 }, { "cutoff", 1600 }, { "resonance", 0.4f }, { "drive", 0.6f }, { "filterEnv", 35 }, { "filterDecay", 700 }, { "mode", legato }, { "glide", 55 }, { "vibrato", 0.35f }, { "vibratoDelay", 450 }, { "morphResonance", 30 }, { "morphCutoff", 30 }, { "volume", 0 } } },
        { "Touch Sync", "Morph Lead leads", { { "sync", 1 }, { "semi2", 3 }, { "fine2", 0 }, { "mix", 0.85f }, { "wave2", pulseWave }, { "pulseWidth", 0.35f }, { "modTo", toPitch2 }, { "modAmount", 45 }, { "modDecay", 250 }, { "cutoff", 3000 }, { "filterEnv", 20 }, { "mode", oneNote }, { "morphFrom", byTouch },
            { "morphPitch2", 60 }, { "morphCutoff", 20 }, { "volume", -1 } } },

        { "Octave Down Bass", "Morph Lead basses", { { "transpose", -12 }, { "fine2", 8 }, { "cutoff", 260 }, { "resonance", 0.2f }, { "filterEnv", 50 }, { "filterDecay", 350 }, { "filterSustain", 0.15f }, { "loudRelease", 80 }, { "mode", oneNote }, { "morphCutoff", 35 }, { "volume", 3 } } },
        { "Ring Bass", "Morph Lead basses", { { "ring", 1 }, { "transpose", -12 }, { "wave2", pulseWave }, { "semi2", 12 }, { "fine2", 3 }, { "mix", 0.4f }, { "cutoff", 500 }, { "resonance", 0.3f }, { "filterEnv", 40 }, { "filterDecay", 200 }, { "filterSustain", 0.1f }, { "loudRelease", 60 }, { "mode", oneNote },
            { "morphMix", 40 }, { "volume", 2 } } },
        { "Drum And Bass", "Morph Lead basses", { { "transpose", -12 }, { "unison", 1 }, { "unisonDetune", 0.55f }, { "fine2", 14 }, { "filterType", low12 }, { "cutoff", 550 }, { "resonance", 0.15f }, { "filterEnv", 5 }, { "lfoTo", lfoFilter }, { "lfoRate", 0.25f }, { "lfoAmount", 0.15f }, { "mode", legato }, { "glide", 45 },
            { "width", 0.3f }, { "drive", 0.35f }, { "morphCutoff", 45 }, { "volume", 1 } } },
        { "Hollow FM Bass", "Morph Lead basses", { { "transpose", -12 }, { "wave1", sineWave }, { "wave2", sineWave }, { "fmBack", 1 }, { "fm", 0.4f }, { "semi2", 0 }, { "fine2", 0 }, { "mix", 0.2f }, { "modTo", toFm }, { "modAmount", 35 }, { "modDecay", 200 }, { "cutoff", 3000 }, { "filterEnv", 0 }, { "loudDecay", 1500 },
            { "loudSustain", 0.6f }, { "loudRelease", 80 }, { "mode", oneNote }, { "morphFm", 40 }, { "volume", 1 } } },

        { "Hollow Pad", "Morph Lead pads", { { "wave1", pulseWave }, { "wave2", pulseWave }, { "fine2", 9 }, { "cutoff", 900 }, { "resonance", 0.1f }, { "filterEnv", 10 }, { "filterAttack", 1200 }, { "lfoTo", lfoWidth }, { "lfoRate", 0.4f }, { "lfoAmount", 0.5f }, { "loudAttack", 600 }, { "loudRelease", 2000 },
            { "width", 0.8f }, { "morphCutoff", 35 }, { "volume", 3 } } },
        { "Noise Tide", "Morph Lead pads", { { "fine2", 8 }, { "noise", 0.3f }, { "filterType", band }, { "cutoff", 900 }, { "resonance", 0.4f }, { "filterEnv", 0 }, { "lfoTo", lfoFilter }, { "lfoRate", 0.12f }, { "lfoAmount", 0.4f }, { "loudAttack", 900 }, { "loudRelease", 2500 }, { "width", 0.8f },
            { "morphResonance", 40 }, { "volume", 6 } } },
        { "Opening Strings", "Morph Lead pads", { { "unison", 1 }, { "unisonDetune", 0.4f }, { "fine2", 11 }, { "cutoff", 1600 }, { "resonance", 0.08f }, { "filterEnv", 10 }, { "filterAttack", 500 }, { "loudAttack", 300 }, { "loudRelease", 1100 }, { "width", 0.9f }, { "morphCutoff", 40 }, { "volume", -1 } } },
        { "Fifths Pad", "Morph Lead pads", { { "semi2", 7 }, { "fine2", 5 }, { "mix", 0.4f }, { "cutoff", 700 }, { "resonance", 0.25f }, { "filterEnv", 25 }, { "filterAttack", 1800 }, { "filterDecay", 4000 }, { "filterSustain", 0.5f }, { "loudAttack", 700 }, { "loudRelease", 2200 }, { "width", 0.7f }, { "morphMix", 30 },
            { "morphCutoff", 25 }, { "volume", 3 } } },

        { "Ring Chimes", "Morph Lead keys", { { "ring", 1 }, { "wave1", sineWave }, { "wave2", sineWave }, { "semi2", 18 }, { "fine2", 30 }, { "mix", 0.65f }, { "filterType", low12 }, { "cutoff", 9000 }, { "filterEnv", 0 }, { "loudDecay", 2600 }, { "loudSustain", 0 }, { "loudRelease", 1800 }, { "loudTouch", 0.6f },
            { "width", 0.6f }, { "morphPitch2", 30 }, { "volume", 5 } } },
        { "Velocity Keys", "Morph Lead keys", { { "wave1", triangleWave }, { "wave2", pulseWave }, { "pulseWidth", 0.25f }, { "fine2", 4 }, { "mix", 0.35f }, { "cutoff", 900 }, { "resonance", 0.1f }, { "filterEnv", 25 }, { "filterDecay", 800 }, { "filterSustain", 0.1f }, { "loudDecay", 2200 }, { "loudSustain", 0.1f },
            { "loudRelease", 350 }, { "loudTouch", 0.6f }, { "morphFrom", byTouch }, { "morphCutoff", 35 }, { "morphEnv", 25 }, { "volume", 6 } } },
        { "Sharp Pluck", "Morph Lead keys", { { "wave2", pulseWave }, { "pulseWidth", 0.2f }, { "semi2", 12 }, { "fine2", 5 }, { "mix", 0.35f }, { "cutoff", 450 }, { "resonance", 0.35f }, { "filterEnv", 60 }, { "filterDecay", 180 }, { "filterSustain", 0 }, { "loudDecay", 700 }, { "loudSustain", 0 }, { "loudRelease", 500 },
            { "loudTouch", 0.5f }, { "width", 0.6f }, { "morphDecay", 40 }, { "volume", 9 } } },

        { "Computer Talk", "Morph Lead effects", { { "sync", 1 }, { "semi2", 12 }, { "mix", 0.9f }, { "lfoShape", randomShape }, { "lfoRate", 9 }, { "lfoTo", lfoPitch2 }, { "lfoAmount", 0.8f }, { "cutoff", 4000 }, { "resonance", 0.3f }, { "filterEnv", 0 }, { "mode", oneNote }, { "morphLfoRate", 50 }, { "volume", 0 } } },
        { "Steam Engine", "Morph Lead effects", { { "wave2", noiseWave }, { "mix", 0.9f }, { "filterType", band }, { "cutoff", 1400 }, { "resonance", 0.5f }, { "filterEnv", 0 }, { "keyTrack", 3 }, { "lfoTo", lfoVolume }, { "lfoShape", sawShape }, { "lfoFollow", eighth }, { "lfoAmount", 0.9f }, { "loudRelease", 300 },
            { "morphCutoff", 50 }, { "volume", 8 } } },

        { "Northern Star", "Morph Lead leads", { { "fine2", 11 }, { "unison", 1 }, { "unisonDetune", 0.25f }, { "cutoff", 3800 }, { "resonance", 0.25f },
            { "filterEnv", 20 }, { "mode", legato }, { "glide", 45 }, { "vibrato", 0.25f }, { "vibratoDelay", 400 }, { "morphCutoff", 30 }, { "morphMix", 40 } } },
        { "Fifth Column", "Morph Lead leads", { { "semi2", 7 }, { "fine2", 0 }, { "mix", 0.45f }, { "cutoff", 2200 }, { "resonance", 0.3f }, { "filterEnv", 35 },
            { "filterDecay", 500 }, { "mode", oneNote }, { "glide", 25 }, { "morphPitch2", 21 }, { "morphCutoff", 20 } } },
        { "Sine Whistler", "Morph Lead leads", { { "wave1", sineWave }, { "mix", 0 }, { "filterType", low12 }, { "cutoff", 6000 }, { "filterEnv", 0 },
            { "loudAttack", 30 }, { "loudRelease", 220 }, { "mode", legato }, { "glide", 100 }, { "vibrato", 0.35f }, { "vibratoRate", 5.9f }, { "morphFm", 0 },
            { "morphLfoAmount", 0 }, { "morphDrive", 60 } } },
        { "Howling Dog", "Morph Lead leads", { { "wave1", pulseWave }, { "pulseWidth", 0.2f }, { "filterType", band }, { "cutoff", 1400 }, { "resonance", 0.55f },
            { "filterEnv", 45 }, { "filterAttack", 90 }, { "filterDecay", 500 }, { "mode", legato }, { "glide", 130 }, { "morphCutoff", 45 }, { "morphResonance", 20 } } },
        { "Noise Edge Lead", "Morph Lead leads", { { "noise", 0.35f }, { "semi2", 12 }, { "mix", 0.35f }, { "cutoff", 2600 }, { "resonance", 0.4f }, { "filterEnv", 30 },
            { "drive", 0.5f }, { "mode", oneNote }, { "glide", 20 }, { "morphDrive", 50 }, { "morphCutoff", 30 } } },
        { "Chirping FM", "Morph Lead leads", { { "wave1", triangleWave }, { "wave2", sineWave }, { "semi2", 24 }, { "fm", 0.2f }, { "mix", 1 }, { "modTo", toFm },
            { "modAmount", 80 }, { "modDecay", 60 }, { "filterType", low12 }, { "cutoff", 8000 }, { "filterEnv", 0 }, { "mode", oneNote }, { "morphFm", 40 } } },
        { "Slow Sync Lead", "Morph Lead leads", { { "sync", 1 }, { "semi2", 3 }, { "mix", 0.9f }, { "lfoTo", lfoPitch2 }, { "lfoAmount", 0.45f }, { "lfoRate", 0.3f },
            { "cutoff", 5000 }, { "filterEnv", 10 }, { "mode", legato }, { "glide", 60 }, { "vibrato", 0.15f }, { "morphLfoRate", 60 } } },
        { "Pulse Bender", "Morph Lead leads", { { "wave1", pulseWave }, { "wave2", pulseWave }, { "pulseWidth", 0.15f }, { "fine2", 8 }, { "lfoTo", lfoWidth },
            { "lfoAmount", 0.5f }, { "lfoRate", 0.8f }, { "cutoff", 3500 }, { "filterEnv", 15 }, { "mode", legato }, { "glide", 40 }, { "morphWidth", 60 },
            { "morphLfoRate", 40 } } },
        { "Resonant Yodel", "Morph Lead leads", { { "cutoff", 700 }, { "resonance", 0.8f }, { "filterEnv", 40 }, { "filterAttack", 60 }, { "filterDecay", 250 },
            { "filterSustain", 0.5f }, { "keyTrack", 3 }, { "mode", legato }, { "glide", 80 }, { "morphCutoff", 40 }, { "morphEnv", -40 } } },
        { "Stadium Square", "Morph Lead leads", { { "wave1", pulseWave }, { "wave2", sawWave }, { "semi2", -12 }, { "mix", 0.45f }, { "unison", 1 },
            { "unisonDetune", 0.35f }, { "cutoff", 4500 }, { "filterEnv", 20 }, { "mode", legato }, { "glide", 35 }, { "morphMix", -40 }, { "morphCutoff", 30 } } },
        { "Feedback Tones", "Morph Lead leads", { { "fmBack", 1 }, { "fm", 0.3f }, { "wave1", sawWave }, { "wave2", sineWave }, { "semi2", 12 }, { "mix", 0.3f },
            { "cutoff", 2500 }, { "resonance", 0.35f }, { "filterEnv", 20 }, { "mode", legato }, { "glide", 50 }, { "morphFm", 45 } } },
        { "Highpass Hornet", "Morph Lead leads", { { "filterType", high }, { "cutoff", 900 }, { "resonance", 0.5f }, { "filterEnv", -30 }, { "filterDecay", 300 },
            { "semi2", 12 }, { "fine2", 10 }, { "mix", 0.5f }, { "unison", 1 }, { "mode", oneNote }, { "morphCutoff", 35 } } },

        { "Stockholm Bass", "Morph Lead basses", { { "semi2", -12 }, { "mix", 0.5f }, { "cutoff", 220 }, { "resonance", 0.45f }, { "filterEnv", 50 },
            { "filterDecay", 160 }, { "filterSustain", 0.05f }, { "loudDecay", 500 }, { "loudSustain", 0.6f }, { "loudRelease", 50 }, { "mode", oneNote },
            { "morphResonance", 30 }, { "morphCutoff", 25 } } },
        { "Deep Sine Bass", "Morph Lead basses", { { "wave1", sineWave }, { "wave2", triangleWave }, { "semi2", -12 }, { "fine2", 0 }, { "mix", 0.5f }, { "cutoff", 900 },
            { "filterEnv", 10 }, { "transpose", -12 }, { "loudRelease", 80 }, { "mode", legato }, { "glide", 60 }, { "morphDrive", 70 } } },
        { "Notched Bass", "Morph Lead basses", { { "filterType", notch }, { "cutoff", 500 }, { "resonance", 0.5f }, { "filterEnv", 45 }, { "filterDecay", 350 },
            { "semi2", -12 }, { "mix", 0.45f }, { "transpose", -12 }, { "loudRelease", 70 }, { "mode", oneNote }, { "drive", 0.3f }, { "morphCutoff", 40 } } },
        { "Dirty Fifth Bass", "Morph Lead basses", { { "semi2", -5 }, { "fine2", 0 }, { "mix", 0.45f }, { "transpose", -12 }, { "drive", 0.8f }, { "cutoff", 500 },
            { "resonance", 0.2f }, { "filterEnv", 30 }, { "filterDecay", 280 }, { "loudRelease", 60 }, { "mode", oneNote }, { "morphDrive", -60 }, { "morphCutoff", 30 } } },
        { "Reese Morph", "Morph Lead basses", { { "transpose", -12 }, { "fine2", 28 }, { "mix", 0.5f }, { "cutoff", 700 }, { "resonance", 0.15f }, { "filterEnv", 0 },
            { "filterSustain", 1 }, { "unison", 1 }, { "unisonDetune", 0.5f }, { "mode", legato }, { "glide", 60 }, { "loudRelease", 120 }, { "morphCutoff", 40 },
            { "morphResonance", 30 } } },
        { "Click Pluck Bass", "Morph Lead basses", { { "wave1", pulseWave }, { "pulseWidth", 0.35f }, { "transpose", -12 }, { "semi2", 24 }, { "mix", 0.12f },
            { "cutoff", 180 }, { "filterEnv", 70 }, { "filterDecay", 70 }, { "filterSustain", 0 }, { "loudDecay", 300 }, { "loudSustain", 0.2f }, { "loudRelease", 40 },
            { "mode", oneNote }, { "morphDecay", 50 } } },
        { "Wobble Morph Bass", "Morph Lead basses", { { "transpose", -12 }, { "semi2", -12 }, { "mix", 0.4f }, { "cutoff", 350 }, { "resonance", 0.4f },
            { "lfoTo", lfoFilter }, { "lfoAmount", 0.55f }, { "lfoFollow", eighth }, { "filterEnv", 0 }, { "mode", legato }, { "glide", 50 }, { "drive", 0.4f },
            { "morphLfoRate", 40 }, { "morphCutoff", 20 } } },
        { "Rubber Tongue", "Morph Lead basses", { { "wave1", pulseWave }, { "wave2", pulseWave }, { "pulseWidth", 0.5f }, { "transpose", -12 }, { "filterType", band },
            { "cutoff", 350 }, { "resonance", 0.5f }, { "filterEnv", 45 }, { "filterAttack", 25 }, { "filterDecay", 180 }, { "filterSustain", 0.2f },
            { "loudRelease", 60 }, { "mode", oneNote }, { "morphWidth", 50 }, { "morphCutoff", 25 } } },
        { "Hoover Bass", "Morph Lead basses", { { "transpose", -12 }, { "unison", 1 }, { "unisonDetune", 0.8f }, { "wave1", pulseWave }, { "wave2", sawWave },
            { "lfoTo", lfoWidth }, { "lfoAmount", 0.6f }, { "lfoRate", 3 }, { "cutoff", 2200 }, { "filterEnv", 10 }, { "mode", legato }, { "glide", 130 },
            { "morphPitch2", 24 } } },

        { "Arctic Pad", "Morph Lead pads", { { "wave1", triangleWave }, { "wave2", pulseWave }, { "semi2", 12 }, { "fine2", 9 }, { "mix", 0.4f }, { "pulseWidth", 0.2f },
            { "cutoff", 1600 }, { "filterEnv", 20 }, { "filterAttack", 2000 }, { "filterDecay", 5000 }, { "loudAttack", 900 }, { "loudRelease", 3000 }, { "width", 0.9f },
            { "morphCutoff", 40 }, { "morphMix", 30 } } },
        { "Bandpass Clouds", "Morph Lead pads", { { "filterType", band }, { "cutoff", 800 }, { "resonance", 0.3f }, { "fine2", 14 }, { "mix", 0.5f },
            { "lfoTo", lfoFilter }, { "lfoShape", smoothShape }, { "lfoAmount", 0.35f }, { "lfoRate", 0.4f }, { "loudAttack", 700 }, { "loudRelease", 2200 },
            { "width", 1 }, { "morphCutoff", 35 } } },
        { "Warm Winter Pad", "Morph Lead pads", { { "fine2", 8 }, { "mix", 0.5f }, { "cutoff", 600 }, { "resonance", 0.1f }, { "filterEnv", 25 }, { "filterAttack", 900 },
            { "filterDecay", 3000 }, { "loudAttack", 450 }, { "loudRelease", 1500 }, { "width", 0.7f }, { "morphCutoff", 45 }, { "morphAttack", -50 } } },
        { "Choir Loft", "Morph Lead pads", { { "wave1", pulseWave }, { "wave2", pulseWave }, { "pulseWidth", 0.1f }, { "fine2", 10 }, { "filterType", band },
            { "cutoff", 1000 }, { "resonance", 0.15f }, { "lfoTo", lfoPitch }, { "lfoAmount", 0.04f }, { "lfoRate", 5 }, { "loudAttack", 350 }, { "loudRelease", 1200 },
            { "width", 0.8f }, { "noise", 0.08f }, { "morphCutoff", 35 } } },
        { "Ring Mist", "Morph Lead pads", { { "ring", 1 }, { "wave1", sineWave }, { "wave2", triangleWave }, { "semi2", 19 }, { "mix", 0.45f }, { "cutoff", 2500 },
            { "filterEnv", 0 }, { "loudAttack", 1000 }, { "loudRelease", 3000 }, { "width", 1 }, { "lfoTo", lfoPitch2 }, { "lfoAmount", 0.08f }, { "lfoRate", 0.2f },
            { "morphPitch2", 15 }, { "morphMix", 40 } } },
        { "Slow Pulse Pad", "Morph Lead pads", { { "wave1", pulseWave }, { "wave2", pulseWave }, { "fine2", 12 }, { "lfoTo", lfoWidth }, { "lfoAmount", 0.7f },
            { "lfoRate", 0.35f }, { "cutoff", 1800 }, { "filterEnv", 10 }, { "loudAttack", 600 }, { "loudRelease", 1800 }, { "width", 0.8f }, { "morphLfoRate", 30 },
            { "morphCutoff", 30 } } },
        { "Sunrise Morph", "Morph Lead pads", { { "unison", 1 }, { "unisonDetune", 0.4f }, { "fine2", 13 }, { "cutoff", 300 }, { "filterEnv", 55 },
            { "filterAttack", 5000 }, { "filterDecay", 8000 }, { "filterSustain", 0.7f }, { "loudAttack", 1200 }, { "loudRelease", 3000 }, { "width", 1 },
            { "morphCutoff", 50 } } },
        { "Pressing Down", "Morph Lead pads", { { "cutoff", 500 }, { "resonance", 0.2f }, { "fine2", 9 }, { "filterEnv", 10 }, { "loudAttack", 400 },
            { "loudRelease", 1500 }, { "width", 0.7f }, { "morphFrom", byPressure }, { "morphCutoff", 60 }, { "morphLfoAmount", 30 }, { "lfoTo", lfoFilter },
            { "lfoRate", 4.5f }, { "morphMix", 20 } } },

        { "Soft Horn Morph", "Morph Lead brass", { { "fine2", 5 }, { "cutoff", 380 }, { "filterEnv", 40 }, { "filterAttack", 90 }, { "filterDecay", 900 },
            { "filterSustain", 0.5f }, { "loudAttack", 50 }, { "loudRelease", 250 }, { "morphCutoff", 45 }, { "vibrato", 0.1f }, { "vibratoDelay", 700 } } },
        { "Octave Brass", "Morph Lead brass", { { "semi2", 12 }, { "fine2", 6 }, { "mix", 0.35f }, { "cutoff", 800 }, { "filterEnv", 45 }, { "filterAttack", 20 },
            { "filterDecay", 350 }, { "filterSustain", 0.4f }, { "loudAttack", 8 }, { "loudRelease", 140 }, { "morphEnv", 40 } } },
        { "Funky Horns", "Morph Lead brass", { { "fine2", 8 }, { "cutoff", 600 }, { "resonance", 0.15f }, { "filterEnv", 55 }, { "filterAttack", 12 },
            { "filterDecay", 160 }, { "filterSustain", 0.2f }, { "loudDecay", 300 }, { "loudSustain", 0.5f }, { "loudRelease", 70 }, { "filterTouch", 0.8f },
            { "morphPitch2", -12 } } },
        { "Fanfare In Fifths", "Morph Lead brass", { { "semi2", 7 }, { "fine2", 0 }, { "mix", 0.4f }, { "cutoff", 900 }, { "filterEnv", 40 }, { "filterAttack", 35 },
            { "filterDecay", 800 }, { "filterSustain", 0.5f }, { "loudAttack", 15 }, { "loudRelease", 220 }, { "morphMix", -40 }, { "morphCutoff", 30 } } },

        { "Velvet Rhodes", "Morph Lead keys", { { "wave1", sineWave }, { "wave2", sineWave }, { "fine2", 0 }, { "fm", 0.12f }, { "mix", 0.7f }, { "modTo", toFm },
            { "modAmount", 25 }, { "modDecay", 700 }, { "filterType", low12 }, { "cutoff", 3000 }, { "filterEnv", 10 }, { "loudDecay", 2500 }, { "loudSustain", 0.1f },
            { "loudRelease", 260 }, { "loudTouch", 0.7f }, { "morphFm", 30 } } },
        { "Digital Harpsi", "Morph Lead keys", { { "wave1", pulseWave }, { "pulseWidth", 0.1f }, { "wave2", sawWave }, { "semi2", 12 }, { "mix", 0.45f },
            { "filterType", high }, { "cutoff", 300 }, { "filterEnv", 0 }, { "loudDecay", 900 }, { "loudSustain", 0 }, { "loudRelease", 150 }, { "morphMix", 40 } } },
        { "Woodblock Keys", "Morph Lead keys", { { "wave1", sineWave }, { "wave2", sineWave }, { "semi2", 31 }, { "fm", 0.5f }, { "mix", 0.7f }, { "modTo", toFm },
            { "modAmount", 70 }, { "modDecay", 40 }, { "filterType", low12 }, { "cutoff", 4000 }, { "filterEnv", 0 }, { "loudDecay", 260 }, { "loudSustain", 0 },
            { "loudRelease", 200 }, { "loudTouch", 0.6f }, { "morphPitch2", -20 } } },
        { "Morning Organ", "Morph Lead keys", { { "wave1", triangleWave }, { "wave2", triangleWave }, { "semi2", 12 }, { "fine2", 0 }, { "mix", 0.5f },
            { "filterType", low12 }, { "cutoff", 4000 }, { "filterEnv", 0 }, { "loudRelease", 80 }, { "loudTouch", 0 }, { "lfoTo", lfoPitch }, { "lfoRate", 6.4f },
            { "morphLfoAmount", 12 }, { "morphMix", 45 } } },
        { "Muted Strat", "Morph Lead keys", { { "wave1", pulseWave }, { "pulseWidth", 0.25f }, { "fine2", 4 }, { "mix", 0.4f }, { "cutoff", 500 }, { "resonance", 0.25f },
            { "filterEnv", 45 }, { "filterDecay", 80 }, { "filterSustain", 0 }, { "loudDecay", 260 }, { "loudSustain", 0 }, { "loudRelease", 80 }, { "loudTouch", 0.6f },
            { "morphDecay", 60 }, { "morphCutoff", 20 } } },
        { "Glockenspiel Morph", "Morph Lead keys", { { "wave1", sineWave }, { "wave2", sineWave }, { "semi2", 29 }, { "fine2", -20 }, { "fm", 0.3f }, { "mix", 0.6f },
            { "transpose", 12 }, { "filterType", low12 }, { "cutoff", 12000 }, { "filterEnv", 0 }, { "loudDecay", 1400 }, { "loudSustain", 0 }, { "loudRelease", 1400 },
            { "loudTouch", 0.5f }, { "morphFm", 30 } } },
        { "Pluck Of Fifths", "Morph Lead keys", { { "semi2", 7 }, { "fine2", 0 }, { "mix", 0.4f }, { "cutoff", 700 }, { "resonance", 0.35f }, { "filterEnv", 50 },
            { "filterDecay", 180 }, { "filterSustain", 0 }, { "loudDecay", 700 }, { "loudSustain", 0 }, { "loudRelease", 600 }, { "width", 0.8f }, { "morphDecay", 50 },
            { "morphCutoff", 30 } } },
        { "Bell Tower Morph", "Morph Lead keys", { { "ring", 1 }, { "wave1", sineWave }, { "wave2", sineWave }, { "semi2", 17 }, { "fine2", 30 }, { "mix", 0.6f },
            { "cutoff", 7000 }, { "filterEnv", 0 }, { "loudDecay", 3500 }, { "loudSustain", 0 }, { "loudRelease", 3000 }, { "loudTouch", 0.5f }, { "morphPitch2", 12 },
            { "transpose", 0 } } },
        { "Funky Clav Morph", "Morph Lead keys", { { "wave1", pulseWave }, { "pulseWidth", 0.2f }, { "wave2", pulseWave }, { "fine2", 2 }, { "filterType", band },
            { "cutoff", 900 }, { "resonance", 0.45f }, { "filterEnv", 45 }, { "filterDecay", 120 }, { "filterSustain", 0.1f }, { "loudDecay", 800 },
            { "loudSustain", 0.1f }, { "loudRelease", 50 }, { "loudTouch", 0.7f }, { "filterTouch", 0.8f }, { "morphCutoff", 40 } } },

        { "Sleepless City", "Morph Lead effects", { { "noise", 0.3f }, { "sync", 1 }, { "semi2", 10 }, { "lfoTo", lfoPitch2 }, { "lfoShape", smoothShape },
            { "lfoAmount", 0.8f }, { "lfoRate", 1.2f }, { "filterType", band }, { "cutoff", 1500 }, { "resonance", 0.35f }, { "loudAttack", 600 }, { "loudRelease", 1800 },
            { "morphLfoRate", 60 } } },
        { "Telegraph", "Morph Lead effects", { { "wave1", pulseWave }, { "mix", 0 }, { "lfoTo", lfoVolume }, { "lfoShape", squareShape }, { "lfoAmount", 1 },
            { "lfoRate", 9 }, { "cutoff", 4000 }, { "filterEnv", 0 }, { "mode", oneNote }, { "loudRelease", 30 }, { "morphLfoRate", 40 } } },
        { "Zap Gun", "Morph Lead effects", { { "wave1", sineWave }, { "wave2", sineWave }, { "sync", 0 }, { "fine2", 0 }, { "mix", 1 }, { "modTo", toPitch2 },
            { "modAmount", 100 }, { "modDecay", 200 }, { "cutoff", 9000 }, { "filterEnv", 0 }, { "loudDecay", 350 }, { "loudSustain", 0 }, { "loudRelease", 200 },
            { "morphDecay", 60 } } },
        { "Cracked Bell", "Morph Lead effects", { { "wave1", sineWave }, { "wave2", pulseWave }, { "ring", 1 }, { "semi2", 14 }, { "fine2", 45 }, { "mix", 0.7f },
            { "fm", 0.25f }, { "cutoff", 5000 }, { "filterEnv", 0 }, { "loudDecay", 1800 }, { "loudSustain", 0 }, { "loudRelease", 1500 }, { "morphFm", 50 } } },
        { "Rocket Motor", "Morph Lead effects", { { "wave2", noiseWave }, { "mix", 0.85f }, { "transpose", -24 }, { "filterType", low24 }, { "cutoff", 250 },
            { "resonance", 0.4f }, { "filterEnv", 40 }, { "filterAttack", 3000 }, { "filterDecay", 8000 }, { "filterSustain", 0.8f }, { "drive", 0.6f },
            { "loudAttack", 500 }, { "loudRelease", 2500 }, { "morphCutoff", 40 } } },
        { "Bubble Machine", "Morph Lead effects", { { "wave1", sineWave }, { "mix", 0 }, { "lfoTo", lfoPitch }, { "lfoShape", randomShape }, { "lfoAmount", 0.8f },
            { "lfoRate", 11 }, { "filterType", low12 }, { "cutoff", 2500 }, { "filterEnv", 20 }, { "mode", oneNote }, { "glide", 25 }, { "loudRelease", 120 },
            { "morphLfoRate", 50 } } },
        { "Zombie Radio", "Morph Lead effects", { { "fm", 0.6f }, { "wave1", pulseWave }, { "wave2", sineWave }, { "semi2", -7 }, { "keys2", 0 }, { "mix", 0.9f },
            { "filterType", band }, { "cutoff", 1200 }, { "resonance", 0.5f }, { "lfoTo", lfoFm }, { "lfoShape", smoothShape }, { "lfoAmount", 0.5f }, { "lfoRate", 2 },
            { "loudAttack", 80 }, { "loudRelease", 400 }, { "morphFm", 40 } } },

        { "Tick Tock", "Morph Lead sequences", { { "wave1", pulseWave }, { "pulseWidth", 0.3f }, { "mix", 0 }, { "cutoff", 900 }, { "resonance", 0.6f },
            { "filterEnv", 50 }, { "filterDecay", 60 }, { "filterSustain", 0 }, { "loudDecay", 230 }, { "loudSustain", 0 }, { "loudRelease", 60 }, { "mode", oneNote },
            { "morphDecay", 60 }, { "morphCutoff", 40 } } },
        { "Metal Steps", "Morph Lead sequences", { { "wave1", sineWave }, { "wave2", sineWave }, { "semi2", 18 }, { "fine2", 20 }, { "fm", 0.55f }, { "mix", 0.8f },
            { "modTo", toFm }, { "modAmount", 40 }, { "modDecay", 90 }, { "filterType", low12 }, { "cutoff", 5000 }, { "filterEnv", 0 }, { "loudDecay", 200 },
            { "loudSustain", 0 }, { "loudRelease", 120 }, { "mode", oneNote }, { "morphFm", 40 }, { "morphPitch2", -18 } } },
        { "Random Colors", "Morph Lead sequences", { { "lfoTo", lfoFilter }, { "lfoShape", randomShape }, { "lfoFollow", sixteenth }, { "lfoAmount", 0.6f },
            { "cutoff", 900 }, { "resonance", 0.55f }, { "filterEnv", 15 }, { "loudRelease", 120 }, { "fine2", 5 }, { "mode", oneNote }, { "morphLfoAmount", -60 },
            { "morphResonance", 25 } } },
        { "Dotted Sync", "Morph Lead sequences", { { "sync", 1 }, { "semi2", 14 }, { "mix", 1 }, { "modTo", toPitch2 }, { "modAmount", 45 }, { "modDecay", 120 },
            { "cutoff", 3000 }, { "resonance", 0.2f }, { "filterEnv", 20 }, { "filterDecay", 150 }, { "loudDecay", 260 }, { "loudSustain", 0 }, { "loudRelease", 180 },
            { "morphPitch2", 40 } } },
        { "Trance Gate Morph", "Morph Lead sequences", { { "lfoTo", lfoVolume }, { "lfoShape", squareShape }, { "lfoFollow", sixteenth }, { "lfoAmount", 0.9f },
            { "unison", 1 }, { "unisonDetune", 0.4f }, { "fine2", 12 }, { "cutoff", 3000 }, { "filterEnv", 10 }, { "loudRelease", 400 }, { "width", 0.9f },
            { "morphCutoff", -50 } } },
        { "Night Bus Arp", "Morph Lead sequences", { { "wave1", triangleWave }, { "wave2", pulseWave }, { "pulseWidth", 0.2f }, { "semi2", 12 }, { "mix", 0.3f },
            { "cutoff", 1200 }, { "resonance", 0.4f }, { "filterEnv", 40 }, { "filterDecay", 130 }, { "filterSustain", 0 }, { "loudDecay", 380 }, { "loudSustain", 0 },
            { "loudRelease", 320 }, { "width", 0.7f }, { "morphMix", 40 }, { "morphCutoff", 30 } } },

        { "Late Bloomer", "Morph Lead leads", { { "cutoff", 1200 }, { "resonance", 0.3f }, { "filterEnv", 30 }, { "vibrato", 0.45f }, { "vibratoRate", 6.2f },
            { "vibratoDelay", 900 }, { "wave1", pulseWave }, { "pulseWidth", 0.35f }, { "fine2", 6 }, { "mix", 0.5f }, { "drive", 0.35f }, { "mode", legato },
            { "glide", 65 }, { "morphCutoff", 45 }, { "morphDrive", 40 } } },
        { "Hollow Twelve", "Morph Lead leads", { { "wave1", pulseWave }, { "pulseWidth", 0.5f }, { "wave2", triangleWave }, { "semi2", 19 }, { "fine2", 0 },
            { "mix", 0.4f }, { "filterType", low12 }, { "cutoff", 3000 }, { "filterEnv", 10 }, { "mode", legato }, { "glide", 20 }, { "loudAttack", 12 },
            { "morphMix", 50 }, { "vibrato", 0.2f } } },

        { "Tape Reel Bass", "Morph Lead basses", { { "wave1", triangleWave }, { "wave2", pulseWave }, { "pulseWidth", 0.4f }, { "transpose", -12 }, { "fine2", 4 },
            { "mix", 0.4f }, { "filterType", low12 }, { "cutoff", 450 }, { "filterEnv", 35 }, { "filterDecay", 420 }, { "filterSustain", 0.15f }, { "drive", 0.25f },
            { "loudDecay", 900 }, { "loudSustain", 0.5f }, { "loudRelease", 70 }, { "mode", oneNote }, { "morphCutoff", 30 } } },

        { "Whispering Walls", "Morph Lead pads", { { "noise", 0.7f }, { "mix", 0.3f }, { "fine2", 10 }, { "filterType", band }, { "cutoff", 1500 }, { "resonance", 0.45f },
            { "lfoTo", lfoFilter }, { "lfoShape", smoothShape }, { "lfoRate", 0.7f }, { "lfoAmount", 0.4f }, { "loudAttack", 1100 }, { "loudRelease", 2600 },
            { "width", 1 }, { "morphCutoff", -40 } } },
        { "Detuned Harmonium", "Morph Lead pads", { { "wave1", pulseWave }, { "pulseWidth", 0.12f }, { "wave2", pulseWave }, { "fine2", -11 }, { "mix", 0.5f },
            { "filterType", low12 }, { "cutoff", 2000 }, { "filterEnv", 0 }, { "loudAttack", 80 }, { "loudRelease", 180 }, { "loudTouch", 0.1f }, { "lfoTo", lfoVolume },
            { "lfoAmount", 0.12f }, { "lfoRate", 5 }, { "width", 0.5f }, { "morphLfoAmount", 30 }, { "morphCutoff", 30 } } },
    };
    return sounds;
}

} // namespace ek
