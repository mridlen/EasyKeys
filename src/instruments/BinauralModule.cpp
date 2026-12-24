#include "BinauralModule.h"
#include "Samples.h"
#include <numeric>

namespace ek
{

static const juce::StringArray sourceNames { "Osc 2", "LFO 2", "Envelope 1", "Touch", "Pressure", "Expression", "Ribbon", "Key" };
static const juce::StringArray targetNames { "LFO 1 speed", "Cross mod", "Wave", "Mix", "High-pass", "Low-pass", "Resonance", "Env 1 decay" };

/** The digital waves: two places from each row of the Wavetable Synth's, but for its first, which has the plain ones. */
static constexpr float digitalPlaces[] { 0.2f, 0.8f };
static juce::StringArray digitalNames()
{
    juce::StringArray names;
    for (int r = 1; r < wavetableNames().size(); ++r)
        for (int k = 1; k <= 2; ++k) names.add (wavetableNames()[r] + " " + juce::String (k));
    names.addArray ({ "Your own, first", "Your own, last" });
    return names;
}
static int numDigital() { return 2 * (wavetableNames().size() - 1); } // before the player's own

BinauralModule::BinauralModule()
    : Module ({ "binaural", "Binaural Poly", "A synth for each ear in every voice, and seven oscillators in one", 0xffff9ad5, true }),
      basic (wavetables()[0]), tables (wavetables())
{
    wave1 = &add (Param::choice ("wave1", "Oscillator 1 wave", { "Sine", "Saw", "Square", "Triangle", "Noise", "Digital" }, saw));
    range1 = &add (Param::choice ("range1", "Oscillator 1 range", { "64'", "32'", "16'", "8'", "4'", "2'" }, 3));
    super = &add (Param::choice ("super", "Super", { "Off", "Half", "Full" }, 2));
    detune = &add (Param::percent ("detune", "Super detune", 0.3f));
    waveA = &add (Param::choice ("waveA", "Digital wave A", digitalNames(), 0));
    waveB = &add (Param::choice ("waveB", "Digital wave B", digitalNames(), 1));
    morph = &add (Param::percent ("morph", "Wave, towards the next", 0.0f));
    morphBy = &add (Param::choice ("morphBy", "Wave and width moved by", { "Hand", "LFO 1", "Envelope 1" }, 0));

    wave2 = &add (Param::choice ("wave2", "Oscillator 2 wave", { "Sine", "Saw", "Square", "Triangle", "Noise", "Pulse" }, saw));
    range2 = &add (Param::choice ("range2", "Oscillator 2 range", { "LFO", "32'", "16'", "8'", "4'", "2'" }, 3));
    tune2 = &add (Param::linear ("tune2", "Oscillator 2 tune", -7.0f, 7.0f, 0.05f, "st", 2));
    width = &add (Param::percent ("width", "Pulse width", 0.0f));
    relation = &add (Param::choice ("relation", "Oscillator 2 is", { "Itself", "Ringing with 1", "Synced to 1" }, 0));
    noiseColour = &add (Param::choice ("noiseColour", "Oscillator 2 noise", { "White", "Pink", "Blue" }, 0));
    subWave = &add (Param::choice ("subWave", "Sub oscillator", { "Square", "Sine" }, 1));
    subLevel = &add (Param::percent ("subLevel", "Sub level", 0.0f));
    cross = &add (Param::percent ("cross", "Cross modulation", 0.0f));
    mix = &add (Param::percent ("mix", "Mix, 1 to 2", 0.35f));

    pitchLfo = &add (Param::percent ("pitchLfo", "LFO 1 to pitch", 0.0f));
    pitchEnv = &add (Param::linear ("pitchEnv", "Envelope 1 to pitch", -48.0f, 48.0f, 0.0f, "st", 1));
    pitchTo = &add (Param::choice ("pitchTo", "Pitch moves", { "Oscillator 1", "Both", "Oscillator 2" }, 1));

    drive = &add (Param::choice ("drive", "Filter drive", { "Clean", "Warm", "Driven" }, 0));
    highPass = &add (Param::logarithmic ("highPass", "High-pass", 16.0f, 6000.0f, 16.0f, "Hz"));
    cutoff = &add (Param::logarithmic ("cutoff", "Cutoff", 20.0f, 18000.0f, 3500.0f, "Hz"));
    resonance = &add (Param::percent ("resonance", "Resonance", 0.1f));
    envelope = &add (Param::linear ("envelope", "Envelope to filter", -100.0f, 100.0f, 20.0f, "%"));
    envelopeBy = &add (Param::choice ("envelopeBy", "Filter's envelope", { "Envelope 1", "Both", "Envelope 2" }, 0));
    filterLfo = &add (Param::percent ("filterLfo", "LFO 1 to filter", 0.0f));
    filterOsc = &add (Param::percent ("filterOsc", "Oscillator 2 to filter", 0.0f));
    keyFollow = &add (Param::choice ("keyFollow", "Filter follows the keys", { "Off", "Half", "Fully" }, 1));

    ampBy = &add (Param::choice ("ampBy", "Loudness follows", { "Envelope 2", "The key", "The key, softly" }, 0));
    ampLfo = &add (Param::percent ("ampLfo", "LFO 1 to loudness", 0.0f));
    ampOsc = &add (Param::percent ("ampOsc", "Oscillator 2 to loudness", 0.0f));
    touch = &add (Param::percent ("touch", "Touch", 0.4f));

    wait1 = &add (Param::linear ("wait1", "Envelope 1 waits", 0.0f, 5000.0f, 0.0f, "ms"));
    attack1 = &add (Param::logarithmic ("attack1", "Envelope 1 attack", 1.0f, 10000.0f, 2.0f, "ms"));
    top1 = &add (Param::linear ("top1", "Envelope 1 stays up", 0.0f, 5000.0f, 0.0f, "ms"));
    decay1 = &add (Param::logarithmic ("decay1", "Envelope 1 decay", 2.0f, 10000.0f, 600.0f, "ms"));
    sustain1 = &add (Param::percent ("sustain1", "Envelope 1 sustain", 0.3f));
    release1 = &add (Param::logarithmic ("release1", "Envelope 1 release", 2.0f, 10000.0f, 400.0f, "ms"));
    mode1 = &add (Param::choice ("mode1", "Envelope 1 goes", { "Once", "Upside down", "Round and round" }, 0));
    keys1 = &add (Param::toggle ("keys1", "Envelope 1 is faster on high keys", false));
    attack2 = &add (Param::logarithmic ("attack2", "Envelope 2 attack", 1.0f, 10000.0f, 3.0f, "ms"));
    top2 = &add (Param::linear ("top2", "Envelope 2 stays up", 0.0f, 5000.0f, 0.0f, "ms"));
    decay2 = &add (Param::logarithmic ("decay2", "Envelope 2 decay", 2.0f, 10000.0f, 800.0f, "ms"));
    sustain2 = &add (Param::percent ("sustain2", "Envelope 2 sustain", 0.8f));
    release2 = &add (Param::logarithmic ("release2", "Envelope 2 release", 2.0f, 10000.0f, 300.0f, "ms"));

    lfoShape = &add (Param::choice ("lfoShape", "LFO 1 shape", { "Triangle", "Falling", "Random", "Square", "Sine" }, 0));
    lfoRange = &add (Param::choice ("lfoRange", "LFO 1 goes", { "Slowly", "Audible", "With keys" }, 0));
    auto s = Param::logarithmic ("lfoRate", "LFO 1 speed", 0.03f, 40.0f, 0.8f, "Hz");
    s.toText = [this, slow = s.toText] (float n)
    {
        const auto how = lfoRange->choiceIndex();
        if (how == 0) return slow (n);
        if (how == 2) return juce::String (std::exp2 (8.0f * (n - 0.5f)), 2) + " x";
        const auto hz = 20.0f * std::pow (600.0f, n);
        return hz >= 1000.0f ? juce::String (hz / 1000.0f, 1) + " kHz" : juce::String (juce::roundToInt (hz)) + " Hz";
    };
    lfoRate = &add (std::move (s));
    lfoFollow = &add (Param::choice ("lfoFollow", "LFO 1 follows tempo", { "Off", "4/1", "2/1", "1/1", "1/2", "1/4", "1/4 triplet", "1/8", "1/8 triplet", "1/16", "1/16 triplet" }, 0));
    lfoDelay = &add (Param::linear ("lfoDelay", "LFO 1 comes in over", 0.0f, 5000.0f, 0.0f, "ms"));
    lfoPhase = &add (Param::percent ("lfoPhase", "LFO 1, left to right", 0.25f));
    lfoMode = &add (Param::choice ("lfoMode", "LFO 1 starts", { "Freely", "Each key", "Once" }, 0));
    lfoLevel = &add (Param::percent ("lfoLevel", "LFO 1 heard", 0.0f));

    lfo2Shape = &add (Param::choice ("lfo2Shape", "LFO 2 shape", { "Sine", "Falling", "Random", "Square", "Rising", "Random, smooth" }, 0));
    lfo2Rate = &add (Param::logarithmic ("lfo2Rate", "LFO 2 speed", 0.05f, 40.0f, 5.5f, "Hz"));
    lfo2Delay = &add (Param::linear ("lfo2Delay", "LFO 2 comes in over", 0.0f, 5000.0f, 0.0f, "ms"));
    lfo2Pitch = &add (Param::percent ("lfo2Pitch", "LFO 2 to pitch", 0.0f));
    lfo2Filter = &add (Param::percent ("lfo2Filter", "LFO 2 to filter", 0.0f));
    lfo2Amp = &add (Param::percent ("lfo2Amp", "LFO 2 to loudness", 0.0f));
    lfo2Wheel = &add (Param::percent ("lfo2Wheel", "Wheel to vibrato", 0.35f));

    for (int from = 0; from < numSources; ++from)
        for (int to = 0; to < numTargets; ++to)
            matrix[from][to] = &add (Param::linear (matrixId (from, to), sourceNames[from] + " to " + targetNames[to], -100.0f, 100.0f, 0.0f, "%"));

    modeParam = &add (Param::choice ("mode", "Voices", { "Chords", "Chords, cut short", "One note", "One note, joined" }, 0));
    unison = &add (Param::choice ("unison", "Unison", { "Off", "Two", "Many", "Octaves", "Fifth and octave" }, 0));
    unisonDetune = &add (Param::percent ("unisonDetune", "Unison apart", 0.25f));
    binaural = &add (Param::toggle ("binaural", "Binaural", true));
    spread = &add (Param::percent ("spread", "Voices spread", 0.3f));
    drift = &add (Param::percent ("drift", "Drift", 0.15f));
    auto g = Param::logarithmic ("glide", "Glide", 2.0f, 3000.0f, 2.0f, "ms");
    g.toText = [f = g.toText] (float n) { return n <= 0.0f ? juce::String ("Off") : f (n); };
    glide = &add (std::move (g));
    bendRange = &add (Param::linear ("bendRange", "Bend range", 0.0f, 12.0f, 2.0f, "st"));
    ribbon = &add (Param::balance ("ribbon", "Ribbon"));
    ribbonRange = &add (Param::linear ("ribbonRange", "Ribbon bends by", 0.0f, 24.0f, 7.0f, "st"));
    chorus = &add (Param::choice ("chorus", "Chorus", { "Off", "I", "II", "I and II" }, 0));
    volume = &add (Param::linear ("volume", "Volume", -24.0f, 12.0f, 0.0f, "dB", 1));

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

bool BinauralModule::playsOwn() const
{
    return wave1->choiceIndex() == digital && (waveA->choiceIndex() >= numDigital() || waveB->choiceIndex() >= numDigital());
}

juce::String BinauralModule::status() const
{
    if (! playsOwn()) return {};
    if (file.isEmpty()) return asksFor();
    if (ownWaves.load() == nullptr) return "\"" + SampleStore::nameOfOwn (file) + "\" is missing from your recordings";
    return "Your own: " + SampleStore::nameOfOwn (file);
}

void BinauralModule::setOwn (const juce::String& f)
{
    if (f == file && (f.isEmpty() || ownWaves.load() != nullptr)) return;
    if (f != file) { file = f; touched(); }
    double sampleRate = 0;
    const auto samples = Recording::ownAsItIs (file, sampleRate);
    const auto isThere = samples.size() >= 16;
    const auto* before = ownWaves.load();
    const auto* used = inUse.load (std::memory_order_acquire);
    std::erase_if (kept, [&] (const auto& k) { return k.get() != before && k.get() != used; });
    if (isThere) kept.push_back (std::make_unique<const Wavetable> (wavetableFrom (samples, sampleRate)));
    ownWaves.store (isThere ? kept.back().get() : nullptr, std::memory_order_release);
}

void BinauralModule::saveExtra (juce::XmlElement& xml) const
{
    xml.setAttribute ("waves", waveA->spec.steps);
    if (file.isNotEmpty()) xml.createNewChildElement ("Recording")->setAttribute ("file", file);
}

void BinauralModule::loadExtra (const juce::XmlElement& xml)
{
    // Saved before the player's own were on the lists: the same wave is at another place on a longer one
    if (const auto before = xml.getIntAttribute ("waves", numDigital()); before > 1 && before != waveA->spec.steps)
        for (auto* p : { waveA, waveB })
            if (auto* e = xml.getChildByAttribute ("id", p->spec.id))
                if (const auto value = e->getDoubleAttribute ("value"); std::isfinite (value))
                    p->set ((float) juce::jlimit (0, p->spec.steps - 1, juce::roundToInt (value * (before - 1))) / (float) (p->spec.steps - 1));
    const auto* e = xml.getChildByName ("Recording");
    setOwn (e != nullptr ? e->getStringAttribute ("file") : juce::String());
}

std::vector<Page> BinauralModule::panel()
{
    Graph board;
    board.type = Graph::Type::matrix;
    board.heardColumn = false;
    board.rowNameWidth = 92.0f;
    board.rowNames = sourceNames;
    board.columnNames = targetNames;
    for (int from = 0; from < numSources; ++from)
        for (int to = 0; to < numTargets; ++to) board.cells.add (matrixId (from, to));
    board.watched = board.cells;

    Graph strip;
    strip.type = Graph::Type::picture;
    strip.dragX = "ribbon";
    strip.springsBack = true;
    strip.watched = { "ribbon" };
    strip.picture = [this] (juce::Graphics& g, juce::Rectangle<float> r)
    {
        const auto accent = juce::Colour (info.accent);
        g.setColour (accent.withAlpha (0.15f));
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (accent.withAlpha (0.4f));
        g.drawVerticalLine ((int) r.getCentreX(), r.getY(), r.getBottom());
        g.setColour (accent);
        g.fillRoundedRectangle (r.getX() + ribbon->get() * r.getWidth() - 4.0f, r.getY(), 8.0f, r.getHeight(), 4.0f);
    };

    // What LFO 1 does on the left and on the right
    Graph ears;
    ears.type = Graph::Type::picture;
    ears.dragX = "lfoPhase";
    ears.watched = { "lfoPhase", "lfoShape", "binaural" };
    ears.picture = [this] (juce::Graphics& g, juce::Rectangle<float> r)
    {
        const auto accent = juce::Colour (info.accent);
        for (int ear = 1; ear >= 0; --ear)
        {
            juce::Path path;
            for (int i = 0; i <= 120; ++i)
            {
                const auto turn = (float) i / 60.0f + (ear == 1 && binaural->isOn() ? lfoPhase->get() : 0.0f);
                static constexpr float steps[] { 0.4f, -0.7f, 0.9f, -0.2f };
                const auto v = shapeOf (lfoShape->choiceIndex(), turn - std::floor (turn), steps[(int) turn & 3]);
                const juce::Point<float> at { r.getX() + r.getWidth() * (float) i / 120.0f, r.getCentreY() - v * 0.42f * r.getHeight() };
                if (i == 0) path.startNewSubPath (at); else path.lineTo (at);
            }
            g.setColour (accent.withAlpha (ear == 0 ? 1.0f : 0.45f));
            g.strokePath (path, juce::PathStrokeType (2.0f));
        }
    };

    return {
        { "Sound", {
            { { "Oscillator 1: seven in one", 1.25f, { { { "wave1", "" }, { "range1", "" }, { "super", "" } }, { { "waveA", "" }, { "waveB", "" } },
                                                      { { "detune", "Detune" }, { "morph", "Wave" }, { "cross", "Cross mod" }, { "mix", "Mix 1-2" } } } },
              { "Oscillator 2", 1.25f, { { { "wave2", "" }, { "range2", "" }, { "relation", "" } }, { { "noiseColour", "" }, { "subWave", "" }, { "morphBy", "" } },
                                        { { "tune2", "Tune" }, { "width", "Width" }, { "subLevel", "Sub" } } } } },
            { { "Filter", 2.0f, { { { "drive", "" }, { "envelopeBy", "" }, { "keyFollow", "" } },
                                  { { "highPass", "High-pass" }, { "cutoff", "Cutoff" }, { "resonance", "Resonance" }, { "envelope", "Envelope" }, { "filterLfo", "LFO 1" }, { "filterOsc", "Osc 2" } } } },
              { "Loudness", 1.2f, { { { "ampBy", "" }, { "chorus", "" } }, { { "touch", "Touch" }, { "ampLfo", "LFO 1" }, { "ampOsc", "Osc 2" }, { "volume", "Volume" } } } } } } },
        { "Movement", {
            { { "Envelope 1", 1.2f, { { { "mode1", "" }, { "keys1", "Keys" } }, { { "wait1", "Waits" }, { "attack1", "Attack" }, { "top1", "Stays" }, { "decay1", "Decay" }, { "sustain1", "Sustain" }, { "release1", "Release" } } } },
              { "Envelope 2", 1.0f, { {}, { { "attack2", "Attack" }, { "top2", "Stays" }, { "decay2", "Decay" }, { "sustain2", "Sustain" }, { "release2", "Release" } } } } },
            { { "LFO 1: bright in the left ear, dim in the right", 1.7f, { { { "lfoShape", "" }, { "lfoRange", "" }, { "lfoMode", "" }, { "lfoFollow", "" } },
                                                        { { "lfoRate", "Speed" }, { "lfoDelay", "Comes in" }, { "lfoPhase", "Left-right" }, { "lfoLevel", "Heard" } } }, ears },
              { "LFO 2, and pitch", 1.2f, { { { "lfo2Shape", "" }, { "pitchTo", "" } }, { { "lfo2Rate", "Speed" }, { "lfo2Delay", "Comes in" }, { "lfo2Pitch", "Pitch" }, { "lfo2Filter", "Filter" }, { "lfo2Amp", "Loudness" } },
                                            { { "lfo2Wheel", "Wheel" }, { "pitchLfo", "LFO 1" }, { "pitchEnv", "Env 1" } } } } } } },
        { "Matrix", { { { "Down the side what moves, across what is moved. Drag up for more, down for the other way", 1.0f, {}, board } } } },
        { "Voices", {
            { { "Ribbon: touch anywhere and slide", 1.0f, { { { "ribbonRange", "Bends by" }, { "bendRange", "Pitch wheel" } } }, strip } },
            { { "Voices", 1.0f, { { { "mode", "" }, { "unison", "" }, { "binaural", "Binaural" } }, { { "unisonDetune", "Apart" }, { "spread", "Spread" }, { "drift", "Drift" }, { "glide", "Glide" } } } } } } }
    };
}

//==============================================================================
float BinauralModule::Contour::next (bool gate, const Times& t) noexcept
{
    if (! gate) { stage = idle; return level -= level * t.release; }
    switch (stage)
    {
        case waiting: level -= level * 0.002f; if ((left -= 1.0f) <= 0.0f) stage = rising; break;
        case rising:
            level += (1.25f - level) * t.attack;
            if (level >= 1.0f) { level = 1.0f; stage = staying; left = t.top; }
            break;
        case staying: if ((left -= 1.0f) <= 0.0f) stage = falling; break;
        case falling:
            level += (t.sustain - level) * t.decay;
            if (t.loops && level - t.sustain < 0.03f * (1.0f - t.sustain) + 1.0e-4f) stage = rising;
            break;
        default: level -= level * t.release; break; // never struck
    }
    return level;
}

float BinauralModule::random() noexcept
{
    seed = seed * 1664525u + 1013904223u;
    return (float) (juce::int32) seed * 4.6566129e-10f;
}

double BinauralModule::lfoBeats() const
{
    static constexpr double beats[] { 0.0, 16.0, 8.0, 4.0, 2.0, 1.0, 2.0 / 3.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0 };
    return beats[juce::jlimit (0, 10, lfoFollow->choiceIndex())];
}

float BinauralModule::shapeOf (int shape, float t, float step) noexcept
{
    switch (shape)
    {
        case 0:  return 1.0f - 4.0f * std::abs (t < 0.75f ? t - 0.25f : t - 1.25f);
        case 1:  return 1.0f - 2.0f * t;
        case 2:  return step;
        case 3:  return t < 0.5f ? 1.0f : -1.0f;
        default: return std::sin (juce::MathConstants<float>::twoPi * t);
    }
}

int BinauralModule::stackSize() const noexcept
{
    const auto isMono = mode == oneNote || mode == joined;
    switch (unison->choiceIndex())
    {
        case 1:  return 2;
        case 2:  return isMono ? numVoices : 4;
        case 3:  return isMono ? 6 : 2;
        case 4:  return isMono ? 6 : 3;
        default: return 1;
    }
}

float BinauralModule::offsetOf (int which) const noexcept
{
    const auto kind = unison->choiceIndex();
    static constexpr float fifths[] { 0.0f, 7.0f, 12.0f };
    return kind == 3 ? 12.0f * (float) (which % 2) : kind == 4 ? fifths[which % 3] : 0.0f;
}

//==============================================================================
void BinauralModule::prepareToPlay (double sr, int)
{
    rate = 2.0f * (float) sr;
    bend = wheel = channelPressure = expression = 0.0f;
    pedal = false;
    fresh = true;
    seed = 3; // the same voices every time, so a sound is the same each time it is played
    int n = 0;
    for (auto& v : voices)
    {
        v = {};
        for (auto& p : v.phase) p = 0.5f + 0.5f * random();
        v.pitchDrift = random();
        v.cutoffDrift = random();
        v.timeDrift = random();
        v.place = (n % 2 == 0 ? -1.0f : 1.0f) * (1.0f - 0.1f * (float) (n / 2));
        ++n;
    }
    for (auto& c : chorusLine) c.assign ((size_t) chorusSize, 0.0f);
    reset();
}

void BinauralModule::reset()
{
    numHeld = 0;
    for (auto& v : voices) rest (v);
    for (auto& h : history) h.fill (0.0f);
    for (auto& c : chorusLine) std::fill (c.begin(), c.end(), 0.0f);
    dc.fill (0.0f);
    quiet = 1 << 20;
}

void BinauralModule::rest (Voice& v)
{
    v.gate = v.sounding = false;
    v.one.level = v.two.level = v.gateLevel = 0.0f;
    v.one.stage = v.two.stage = Contour::idle;
    v.squeeze = 0.0f;
    v.moved.fill (0.0f);
    for (auto& s : v.sides) { s.osc2 = {}; s.before = s.last2 = s.high = 0.0f; s.stages.fill (0.0f); }
}

void BinauralModule::start (Voice& v, int key, int strength, float offset, bool afresh)
{
    v.key = key;
    v.goal = (float) key;
    v.offset = offset;
    if (glide->get() <= 0.0f || v.age == 0) v.note = v.goal; // otherwise each voice glides from where it was
    v.age = ++strikes;
    if (afresh)
    {
        v.velocity = (float) strength / 127.0f;
        v.pressure = 0.0f;
        v.since = 0.0f;
        v.one.stage = Contour::waiting;
        v.one.left = wait1->natural() * 0.001f * rate;
        v.two.stage = Contour::waiting;
        v.two.left = 0.0f;
        const auto isFree = lfoMode->choiceIndex() == 0;
        v.lfoTurn = isFree ? freeTurn + (lfoBeats() > 0.0 ? 0.0 : 0.5 + 0.5 * (double) v.cutoffDrift) : 0.0;
        v.lfoTurn -= std::floor (v.lfoTurn);
        v.lfoWas = { 2.0, 2.0 }; // draws a new random step
        if (! v.sounding)
        {
            rest (v);
            v.one.stage = v.two.stage = Contour::waiting;
            v.subTurn = 0.0f;
            v.tick = 0;
            if (super->choiceIndex() == 1) v.phase.fill (0.0f); // all from the same place, for a punch
        }
    }
    v.gate = v.sounding = true;
}

void BinauralModule::playKey (int key, int strength)
{
    for (auto& v : voices) if (v.sounding && v.key == key) v.gate = false; // struck again: its voices are the first to go
    const auto count = juce::jmin (stackSize(), numVoices);
    std::array<bool, numVoices> taken {};
    for (int k = 0; k < count; ++k)
    {
        // The same key again, else a resting voice, else the one that was let go or struck first
        int best = -1;
        const auto rank = [key] (const Voice& v) { return v.sounding && v.key == key && ! v.gate ? 0 : ! v.sounding ? 1 : ! v.gate ? 2 : 3; };
        for (int i = 0; i < numVoices; ++i)
        {
            if (taken[(size_t) i]) continue;
            if (best < 0) { best = i; continue; }
            const auto &v = voices[(size_t) i], &b = voices[(size_t) best];
            if (rank (v) < rank (b) || (rank (v) == rank (b) && v.age < b.age)) best = i;
        }
        taken[(size_t) best] = true;
        start (voices[(size_t) best], key, strength, offsetOf (k), true);
    }
}

void BinauralModule::playOne (int key, int strength, bool struck)
{
    const auto count = juce::jmin (stackSize(), numVoices);
    for (int k = 0; k < count; ++k)
    {
        auto& v = voices[(size_t) k];
        start (v, key, strength, offsetOf (k), ! v.gate || (struck && mode == oneNote));
    }
    for (int k = count; k < numVoices; ++k) voices[(size_t) k].gate = false;
}

void BinauralModule::releaseUnheld()
{
    if (mode == oneNote || mode == joined)
    {
        if (numHeld == 0) { for (auto& v : voices) v.gate = false; return; }
        const auto& newest = held[(size_t) numHeld - 1];
        if (voices[0].key != newest.key || ! voices[0].gate) playOne (newest.key, newest.velocity, false);
        return;
    }
    for (auto& v : voices)
        if (v.gate && std::none_of (held.begin(), held.begin() + numHeld, [&] (const Held& h) { return h.key == v.key; })) v.gate = false;
}

void BinauralModule::handle (const juce::MidiMessage& m)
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
        if (mode == oneNote || mode == joined) return playOne (m.getNoteNumber(), m.getVelocity(), true);
        playKey (m.getNoteNumber(), m.getVelocity());
        releaseUnheld();
    }
    else if (m.isNoteOff())
    {
        if (pedal) { for (auto& h : held) if (h.key == m.getNoteNumber()) h.down = false; return; }
        drop ([&] (const Held& h) { return h.key == m.getNoteNumber(); });
        releaseUnheld();
    }
    else if (m.isSustainPedalOn()) pedal = true;
    else if (m.isSustainPedalOff())
    {
        pedal = false;
        drop ([] (const Held& h) { return ! h.down; });
        releaseUnheld();
    }
    else if (m.isPitchWheel())          bend = (float) (m.getPitchWheelValue() - 8192) / 8192.0f;
    else if (m.isControllerOfType (1))  wheel = (float) m.getControllerValue() / 127.0f;
    else if (m.isControllerOfType (11)) expression = (float) m.getControllerValue() / 127.0f;
    else if (m.isChannelPressure())     channelPressure = (float) m.getChannelPressureValue() / 127.0f;
    else if (m.isAftertouch())
    {
        for (auto& v : voices) if (v.gate && v.key == m.getNoteNumber()) v.pressure = (float) m.getAfterTouchValue() / 127.0f;
    }
    else if (m.isAllNotesOff())         { numHeld = 0; for (auto& v : voices) v.gate = false; }
    else if (m.isAllSoundOff())         { pedal = false; reset(); }
}

/** One wave of a row, with a curve between its points. */
static float readWave (const float* a, int size, float phase) noexcept
{
    const auto p = phase * (float) size;
    const auto i = juce::jlimit (0, size - 1, (int) p);
    const auto t = p - (float) i;
    const auto* y = a + i; // begins one before the wave
    const auto c1 = 0.5f * (y[2] - y[0]), c2 = y[0] - 2.5f * y[1] + 2.0f * y[2] - 0.5f * y[3], c3 = 0.5f * (y[3] - y[0]) + 1.5f * (y[1] - y[2]);
    return ((c3 * t + c2) * t + c1) * t + y[1];
}

void BinauralModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const auto total = buffer.getNumSamples();
    float* out[] { buffer.getWritePointer (0), buffer.getWritePointer (1) };

    if (const auto wanted = modeParam->choiceIndex(); wanted != mode)
    {
        mode = wanted;
        numHeld = 0;
        for (auto& v : voices) v.gate = false;
    }

    enum { cutoffAt, resonanceAt, highAt, mixAt, morphAt, crossAt, envelopeAt, widthAt, subAt, lfoLevelAt, ribbonAt, volumeAt };
    const std::array<float, numKnobs> set { std::log2 (cutoff->natural()), resonance->get(), std::log2 (highPass->natural()), mix->get(), morph->get(), cross->get(),
                                            envelope->natural() * 0.07f, width->get(), subLevel->get(), lfoLevel->get(), ribbon->natural(),
                                            juce::Decibels::decibelsToGain (volume->natural()) };
    if (std::exchange (fresh, false)) now = set;

    const auto pi = juce::MathConstants<float>::pi;
    const auto stepOf = [this] (float ms) { return 1.0f - std::exp (-1.0f / (juce::jmax (0.05f, ms) * 0.001f * rate)); };
    const auto knob = stepOf (12.0f), ease = stepOf (20.0f), click = stepOf (1.0f);
    const auto slide = glide->get() <= 0.0f ? 1.0f : stepOf (glide->natural() / 3.0f);

    const auto msOf = [] (const Param* p) { return p->natural(); };
    Contour::Times one, two;
    one.attack = stepOf (msOf (attack1) / 1.61f);
    one.top = msOf (top1) * 0.001f * rate;
    one.sustain = sustain1->get();
    one.release = stepOf (msOf (release1) / 4.6f);
    one.loops = mode1->choiceIndex() == 2;
    const auto decayMs = msOf (decay1) / (one.loops ? 3.5f : 3.0f);
    two.attack = stepOf (msOf (attack2) / 1.61f);
    two.top = msOf (top2) * 0.001f * rate;
    two.decay = stepOf (msOf (decay2) / 3.0f);
    two.sustain = sustain2->get();
    two.release = stepOf (mode == chordsCut ? juce::jmin (60.0f, msOf (release2)) / 4.6f : msOf (release2) / 4.6f);
    const auto upsideDown = mode1->choiceIndex() == 1, byKeys = keys1->isOn();
    const auto gateBy = ampBy->choiceIndex();
    const auto gateUp = stepOf (gateBy == 2 ? 25.0f : 1.0f), gateDown = stepOf (gateBy == 2 ? 60.0f : 2.0f);

    // The waves of oscillator 1: null for noise
    struct Source1 { const Wavetable* table; int frame; };
    const auto* ownNow = ownWaves.load (std::memory_order_acquire);
    inUse.store (ownNow, std::memory_order_release);
    const auto numWaveSets = 2 * ((int) tables.size() - 1);
    const auto digitalAt = [&] (const Param* p) -> Source1
    {
        const auto i = p->choiceIndex();
        if (i >= numWaveSets) return ownNow != nullptr ? Source1 { ownNow, i - numWaveSets } : Source1 { &basic, 0 }; // a sine until there is one
        return { &tables[(size_t) juce::jmin ((int) tables.size() - 1, 1 + i / 2)], juce::roundToInt (digitalPlaces[i % 2] * (float) (Wavetable::frames - 1)) };
    };
    const auto sourceAt = [&] (int w) -> Source1
    {
        static constexpr int frames[] { 0, 32, 47, 16 }; // sine, saw, square and triangle in the row of plain ones
        if (w == noise) return { nullptr, 0 };
        if (w >= digital) return digitalAt (waveA);
        return { &basic, frames[w] };
    };
    const auto w1 = wave1->choiceIndex();
    const auto first = sourceAt (w1), second = w1 == digital ? digitalAt (waveB) : sourceAt (w1 + 1);
    const auto superNow = super->choiceIndex();
    const auto apart = (superNow == 1 ? 0.5f : 1.0f) * detune->get() * detune->get();
    const auto sister = superNow == 0 ? 0.0f : superNow == 1 ? 0.55f : 0.85f;
    const auto stackLevel = 1.0f / std::sqrt (1.0f + 3.0f * sister * sister);
    const auto octave1 = 12.0f * (float) (range1->choiceIndex() - 3);
    const auto w2 = wave2->choiceIndex(), relate = relation->choiceIndex(), colour = noiseColour->choiceIndex(), range2Now = range2->choiceIndex();
    const auto osc2Slow = range2Now == 0;
    const auto octave2 = 12.0f * (float) (range2Now - 3), tuning2 = tune2->natural();
    const auto subSquare = subWave->choiceIndex() == 0;

    const auto deepPitch = 12.0f * pitchLfo->get() * pitchLfo->get(), envPitch = pitchEnv->natural();
    const auto to = pitchTo->choiceIndex();
    const auto moved1 = to != 2 ? 1.0f : 0.0f, moved2 = to != 0 ? 1.0f : 0.0f;
    const auto by = morphBy->choiceIndex(), envBy = envelopeBy->choiceIndex(), driven = drive->choiceIndex();
    const auto follow = 0.5f * (float) keyFollow->choiceIndex();
    const auto toFilter = 4.0f * filterLfo->get(), oscToFilter = 4.0f * filterOsc->get(), toAmp = ampLfo->get(), oscToAmp = ampOsc->get(), touchNow = touch->get();
    const auto driveBy = driven == 0 ? 0.6f : driven == 1 ? 1.3f : 3.2f, driveGain = driven == 0 ? 1.0f / 0.6f : driven == 1 ? 0.95f : 0.62f;
    const auto semis = bendRange->natural(), ribbonBy = ribbonRange->natural();

    const auto shape = lfoShape->choiceIndex(), lfoGoes = lfoRange->choiceIndex(), lfoStarts = lfoMode->choiceIndex();
    const auto lfoNorm = lfoRate->get(), lfoIn = 1.0f / juce::jmax (1.0f, lfoDelay->natural() * 0.001f * rate);
    const auto isPair = binaural->isOn();
    const auto phaseApart = isPair ? lfoPhase->get() : 0.0f;
    const auto ears = isPair ? 2 : 1;
    const auto beats = lfoGoes == 0 ? lfoBeats() : 0.0;
    const auto tempo = juce::jmax (1.0, clock.tempo.load (std::memory_order_relaxed));
    const auto beat = clock.beat.load (std::memory_order_relaxed);
    const auto lfoHz = beats > 0.0 ? tempo / 60.0 / beats : lfoGoes == 0 ? (double) lfoRate->natural() : 20.0 * std::pow (600.0, (double) lfoNorm);
    const auto locked = beats > 0.0 && beat >= 0.0 && lfoStarts == 0;
    const auto lfoRatio = std::exp2 (8.0f * (lfoNorm - 0.5f));

    const auto shape2 = lfo2Shape->choiceIndex();
    const auto lfo2Step = (double) lfo2Rate->natural() / rate;
    const auto lfo2In = 1.0f / juce::jmax (1.0f, lfo2Delay->natural() * 0.001f * rate);
    const auto pitch2 = 2.0f * lfo2Pitch->get() * lfo2Pitch->get(), byWheel = 2.0f * lfo2Wheel->get() * lfo2Wheel->get(), filter2 = 3.0f * lfo2Filter->get(), amp2 = lfo2Amp->get();

    float board[numSources][numTargets];
    std::array<float, numTargets> osc2Moves {};
    auto anyOsc2 = false;
    for (int from = 0; from < numSources; ++from)
        for (int t = 0; t < numTargets; ++t)
        {
            const auto x = matrix[from][t]->natural() * 0.01f;
            board[from][t] = std::abs (x) < 0.004f ? 0.0f : x;
        }
    for (size_t t = 0; t < numTargets; ++t) { osc2Moves[t] = board[byOsc2][t]; anyOsc2 = anyOsc2 || osc2Moves[t] != 0.0f; }

    const auto age = drift->get(), wide = spread->get(), stackApart = unisonDetune->get() * unisonDetune->get() * 0.6f;
    const auto stack = stackSize();
    const auto stackGain = 1.0f / std::sqrt ((float) stack);
    const auto fastFilter = oscToFilter > 0.0f || lfoGoes != 0 || osc2Moves[toLow] != 0.0f || osc2Moves[toResonance] != 0.0f;
    const auto blockDc = 1.0f - std::exp (-2.0f * pi * 8.0f / rate * 2.0f);
    const auto chorusNow = chorus->choiceIndex();
    if (chorusNow > 0) chorusKind = chorusNow;

    static constexpr float places[numSisters] { -0.11002313f, 0.10745242f, -0.06288439f, 0.06216538f, -0.01952356f, 0.01991221f }; // about as the classic stacks have them
    constexpr juce::uint32 every = 8; // samples between looks at what moves slowly

    auto event = midi.begin();
    for (int i = 0; i < total; ++i)
    {
        for (; event != midi.end() && (*event).samplePosition <= i; ++event) handle ((*event).getMessage());

        auto any = false;
        for (auto& v : voices)
        {
            if (v.sounding && ! v.gate && (gateBy == 0 ? v.two.level : v.gateLevel) < 1.0e-5f) rest (v);
            any = any || v.sounding;
        }
        quiet = any ? 0 : quiet + 1;
        if (quiet > chorusSize && std::abs (dc[0]) + std::abs (dc[1]) < 1.0e-6f)
        {
            dc.fill (0.0f);
            freeTurn += 2.0 * lfoHz / rate;
            freeTurn -= std::floor (freeTurn);
            now = set;
            out[0][i] = out[1][i] = 0.0f;
            continue;
        }
        for (size_t k = 0; k < now.size(); ++k) now[k] += (set[k] - now[k]) * knob;
        ribbonNow = now[ribbonAt];

        float sums[2][2] {};
        for (int twice = 0; twice < 2; ++twice)
        {
            freeTurn += lfoHz / rate;
            if (locked)
            {
                auto off = std::fmod ((beat + (2 * i + twice) * tempo / 60.0 / rate) / beats, 1.0) - freeTurn;
                off -= std::round (off);
                freeTurn += off * 0.001;
            }
            freeTurn -= std::floor (freeTurn);
            lfo2Turn += lfo2Step;
            if (lfo2Turn >= 1.0) { lfo2Turn -= 1.0; lfo2From = lfo2Held; lfo2Held = random(); }
            const auto t2 = (float) lfo2Turn;
            const float shapes2[] { std::sin (2.0f * pi * t2), 1.0f - 2.0f * t2, lfo2Held, t2 < 0.5f ? 1.0f : -1.0f, 2.0f * t2 - 1.0f,
                                    lfo2From + (lfo2Held - lfo2From) * t2 * t2 * (3.0f - 2.0f * t2) };
            lfo2Smooth += (shapes2[juce::jlimit (0, 5, shape2)] - lfo2Smooth) * click;

            for (int n = 0; n < numVoices; ++n)
            {
                auto& v = voices[(size_t) n];
                if (! v.sounding) continue;
                v.note += (v.goal - v.note) * slide;
                v.since += 1.0f;
                v.squeeze += (juce::jmax (channelPressure, v.pressure) - v.squeeze) * ease;
                const auto wobble = lfo2Smooth * juce::jmin (1.0f, v.since * lfo2In);

                const auto isDue = v.tick++ % every == 0;
                if (isDue)
                {
                    const float from[numSources] { 0.0f, wobble, v.one.level, v.velocity, v.squeeze, expression, ribbonNow, (v.goal - 60.0f) / 36.0f };
                    for (size_t t = 0; t < numTargets; ++t)
                    {
                        v.moved[t] = 0.0f;
                        for (size_t k = 1; k < numSources; ++k) v.moved[t] += board[k][t] * from[k];
                    }
                }
                auto moved = v.moved;
                if (anyOsc2) for (size_t t = 0; t < numTargets; ++t) moved[t] += osc2Moves[t] * v.sides[0].last2;

                if (isDue)
                {
                    const auto faster = (byKeys ? std::exp2 ((v.goal - 60.0f) / 12.0f) : 1.0f) * std::exp2 (0.4f * age * v.timeDrift);
                    // More decay is a longer one
                    v.decayStep = stepOf (decayMs / faster * std::exp2 (4.0f * moved[toDecay]));
                    v.highStep = 1.0f - std::exp (-2.0f * pi * juce::jlimit (5.0f, 12000.0f, std::exp2 (now[highAt] + 5.0f * moved[toHigh])) / rate);
                }
                one.decay = v.decayStep;
                const auto env1 = v.one.next (v.gate, one), env2 = v.two.next (v.gate, two);
                const auto swept = upsideDown ? -env1 : env1;
                v.gateLevel += ((v.gate ? 1.0f : 0.0f) - v.gateLevel) * (v.gate ? gateUp : gateDown);

                const auto pitch = v.note + v.offset + bend * semis + ribbonNow * ribbonBy + (pitch2 + wheel * byWheel) * wobble + 0.15f * age * v.pitchDrift
                                 + (stack > 1 ? stackApart * v.place : 0.0f);

                // LFO 1, somewhere else in its turn for the other ear
                const auto stepNow = (lfoGoes == 2 ? 440.0 * std::exp2 ((pitch - 69.0f) / 12.0f) * lfoRatio : lfoHz) * (moved[toLfoSpeed] == 0.0f ? 1.0 : (double) std::exp2 (4.0f * moved[toLfoSpeed])) / rate;
                v.lfoTurn += juce::jlimit (0.0, 0.45, stepNow);
                if (lfoStarts == 2) v.lfoTurn = juce::jmin (v.lfoTurn, 0.99999);
                else v.lfoTurn -= std::floor (v.lfoTurn);
                if (locked) v.lfoTurn = freeTurn;
                const auto fade = juce::jmin (1.0f, v.since * lfoIn);
                for (int e = 0; e < ears; ++e)
                {
                    auto turn = v.lfoTurn + (e == 1 ? (double) phaseApart : 0.0);
                    turn -= std::floor (turn);
                    if (turn < v.lfoWas[(size_t) e] - 0.5) v.lfoHeld[(size_t) e] = e == 1 && phaseApart < 0.01f ? v.lfoHeld[0] : random();
                    v.lfoWas[(size_t) e] = turn;
                    const auto x = shapeOf (shape, (float) turn, v.lfoHeld[(size_t) e]) * fade;
                    v.lfo[(size_t) e] += (x - v.lfo[(size_t) e]) * (lfoGoes == 0 ? click : 1.0f);
                }

                if (isDue)
                {
                    // The stack: where each sister is
                    for (size_t k = 0; k < numSisters; ++k) v.ratio[k] = 1.0f + places[k] * apart;
                    v.ratio[numSisters] = 1.0f;
                    for (size_t e = 0; e < 2; ++e)
                    {
                        const auto lfo = v.lfo[isPair ? e : 0];
                        v.base2[e] = osc2Slow ? 2.0f * std::exp2 ((tuning2 + moved2 * (deepPitch * lfo + envPitch * swept)) / 1.75f) / rate
                                              : 440.0f * std::exp2 ((pitch + octave2 + tuning2 + moved2 * (deepPitch * lfo + envPitch * swept) - 69.0f) / 12.0f) / rate;
                    }
                    v.base1 = 440.0f * std::exp2 ((pitch + octave1 + moved1 * (deepPitch * v.lfo[0] + envPitch * swept) - 69.0f) / 12.0f) / rate;
                    v.level1 = Wavetable::levelFor (v.base1 * (now[crossAt] > 0.02f && relate != 2 ? 2.0f : 1.0f));
                }

                const auto crossed = juce::jlimit (0.0f, 1.0f, now[crossAt] + moved[toCross]);
                const auto bends = crossed > 0.0f && relate != 2;
                const auto deep = 3.0f * crossed * crossed;
                auto step1 = v.base1;
                if (bends) step1 *= std::exp2 (deep * 0.5f * (v.sides[0].last2 + v.sides[isPair ? 1 : 0].last2));
                step1 = juce::jlimit (1.0e-7f, 0.4f, step1);

                // Oscillator 1
                const auto movedWave = by == 1 ? now[morphAt] * (0.5f + 0.5f * v.lfo[0]) : by == 2 ? now[morphAt] * (upsideDown ? 1.0f - env1 : env1) : now[morphAt];
                const auto blend = juce::jlimit (0.0f, 1.0f, movedWave + moved[toWave]);
                const auto size = Wavetable::size (v.level1);
                const auto* a = first.table != nullptr ? first.table->data[(size_t) v.level1].data() + first.frame * (size + 3) : nullptr;
                const auto* b = second.table != nullptr ? second.table->data[(size_t) v.level1].data() + second.frame * (size + 3) : nullptr;
                const auto read = [&] (float phase)
                {
                    const auto x = blend >= 0.999f ? 0.0f : a != nullptr ? readWave (a, size, phase) : 0.0f;
                    const auto y = blend <= 0.001f ? 0.0f : b != nullptr ? readWave (b, size, phase) : 0.0f;
                    return x + blend * (y - x);
                };
                auto turned = -1.0f; // how long ago the middle one came round, for sync
                float stackOut[2] {};
                for (size_t k = 0; k <= numSisters; ++k)
                {
                    const auto isMiddle = k == numSisters;
                    if (! isMiddle && superNow == 0) continue;
                    auto& p = v.phase[k];
                    const auto step = step1 * v.ratio[k];
                    p += step;
                    if (p >= 1.0f) { p -= 1.0f; if (isMiddle) turned = juce::jlimit (0.0f, 1.0f, p / step); }
                    const auto x = read (p);
                    if (isMiddle) { stackOut[0] += x; stackOut[1] += x; }
                    else if (isPair) stackOut[k & 1] += sister * x;
                    else { stackOut[0] += 0.707f * sister * x; }
                }
                const auto isNoisy1 = (a == nullptr && blend < 0.999f) || (b == nullptr && blend > 0.001f);

                // The sub oscillator, an octave under the second
                v.subTurn += 0.5f * juce::jlimit (1.0e-7f, 0.25f, v.base2[0]);
                if (v.subTurn >= 1.0f) v.subTurn -= 1.0f;
                auto sub = std::sin (2.0f * pi * v.subTurn);
                if (subSquare) sub = 0.7f * std::tanh (sub * juce::jmin (40.0f, 0.05f / juce::jmax (1.0e-5f, v.base2[0]))); // its edges no sharper than they can be

                const auto mixed = juce::jlimit (0.0f, 1.0f, now[mixAt] + 0.5f * moved[toMix]);
                const auto gain1 = std::cos (0.5f * pi * mixed), gain2 = std::sin (0.5f * pi * mixed);
                const auto hard = 1.0f - touchNow * (1.0f - v.velocity);

                for (int e = 0; e < ears; ++e)
                {
                    auto& s = v.sides[(size_t) e];
                    const auto lfo = v.lfo[(size_t) e];
                    auto x1 = stackOut[e] * stackLevel;
                    if (isNoisy1) x1 += 0.33f * random() * (a == nullptr ? (b == nullptr ? 1.0f : 1.0f - blend) : blend);

                    // Oscillator 2
                    auto step2 = v.base2[(size_t) e];
                    if (crossed > 0.0f && relate == 2) step2 *= std::exp2 (deep * 2.0f * x1);
                    step2 = juce::jlimit (1.0e-7f, 0.25f, step2);
                    const auto swing = by == 1 ? 0.5f + 0.5f * lfo : by == 2 ? env1 : 0.0f;
                    const auto narrow = w2 == square ? 0.5f : juce::jlimit (0.03f, 0.5f, 0.5f - 0.46f * now[widthAt] * (by == 0 ? 1.0f : swing));
                    s.before = s.osc2.phase;
                    s.osc2.next (step2, narrow, relate == 2 ? turned : -1.0f);
                    float x2 = 0.0f;
                    switch (w2)
                    {
                        case sine:     x2 = std::sin (2.0f * pi * s.before); break;
                        case saw:      x2 = s.osc2.saw; break;
                        case triangle: x2 = 1.0f - 4.0f * std::abs (s.before - 0.5f); break;
                        case noise:
                        {
                            const auto white = random();
                            s.tint += (white - s.tint) * 0.08f;
                            x2 = colour == 0 ? white : colour == 1 ? 3.2f * s.tint + 0.15f * white : 1.1f * (white - s.tint);
                            break;
                        }
                        default: x2 = 0.7f * (s.osc2.pulse - (2.0f * narrow - 1.0f)); break;
                    }
                    s.last2 = juce::jlimit (-1.5f, 1.5f, x2);
                    const auto heard2 = relate == 1 ? 1.8f * x1 * x2 : osc2Slow ? 0.0f : 0.57f * x2;
                    auto x = gain1 * x1 + gain2 * heard2 + 0.5f * now[subAt] * sub + 0.4f * now[lfoLevelAt] * (lfoGoes == 0 ? 0.0f : lfo);

                    if (isDue || fastFilter)
                    {
                        const auto env = envBy == 0 ? swept : envBy == 1 ? 0.5f * (swept + env2) : env2;
                        const auto octaves = now[cutoffAt] + now[envelopeAt] * env + toFilter * lfo + filter2 * wobble + oscToFilter * s.last2 + 5.0f * moved[toLow]
                                           + follow * (pitch - 60.0f) / 12.0f + 0.35f * age * v.cutoffDrift;
                        const auto g = std::tan (pi * juce::jlimit (16.0f, 0.2f * rate, std::exp2 (octaves)) / rate);
                        s.g = g / (1.0f + g);
                        s.k = 4.15f * std::pow (juce::jlimit (0.0f, 1.0f, now[resonanceAt] + moved[toResonance]), 0.9f);
                    }
                    // A high-pass without resonance, then four poles that sing at the top
                    s.high += (x - s.high) * v.highStep;
                    x -= s.high;

                    const auto G = s.g, k = s.k;
                    auto& st = s.stages;
                    const auto S = (1.0f - G) * (G * G * G * st[0] + G * G * st[1] + G * st[2] + st[3]);
                    const auto keep = 1.0f + (driven == 1 ? 0.75f : 0.45f) * k; // of the bass that resonance takes away
                    auto y = std::tanh (driveBy * (keep * x - k * S) / (1.0f + k * G * G * G * G)) / driveBy;
                    for (auto& z : st)
                    {
                        const auto d = G * (y - z);
                        y = d + z;
                        z = y + d;
                    }
                    y *= driveGain * (driven == 0 ? 0.6f : 1.0f);

                    const auto loud = (gateBy == 0 ? env2 : v.gateLevel) * (1.0f - toAmp * 0.5f * (1.0f - lfo)) * (1.0f - amp2 * 0.5f * (1.0f - wobble))
                                    * (oscToAmp > 0.0f ? 1.0f - oscToAmp * 0.5f * (1.0f - s.last2) : 1.0f);
                    y *= loud * hard * stackGain;
                    if (isPair)
                    {
                        // Each ear keeps its own, a little louder on the side where the voice is placed
                        sums[e][twice] += y * (1.0f + 0.5f * wide * v.place * (e == 0 ? -1.0f : 1.0f));
                    }
                    else
                    {
                        const auto angle = 0.25f * pi * (1.0f + wide * v.place);
                        sums[0][twice] += y * 1.41421356f * std::cos (angle);
                        sums[1][twice] += y * 1.41421356f * std::sin (angle);
                    }
                }
            }
        }

        at = (at + 2) & 63;
        float dry[2];
        for (size_t ch = 0; ch < 2; ++ch)
        {
            auto& h = history[ch];
            h[(size_t) ((at - 1) & 63)] = sums[ch][0];
            h[(size_t) at] = sums[ch][1];
            float sum = 0.0f;
            for (int tap = 0; tap < taps; ++tap) sum += kernel[(size_t) tap] * h[(size_t) ((at - tap) & 63)];
            dc[ch] += (sum - dc[ch]) * blockDc;
            dry[ch] = sum - dc[ch];
        }

        // The chorus: each ear hears itself again a few milliseconds late, now more and now less
        chorusWet += ((chorusNow > 0 ? 1.0f : 0.0f) - chorusWet) * knob;
        chorusAt = (chorusAt + 1) & (chorusSize - 1);
        for (size_t ch = 0; ch < 2; ++ch) chorusLine[ch][(size_t) chorusAt] = dry[ch];
        if (chorusWet > 1.0e-4f)
        {
            const auto sr = 0.5 * (double) rate;
            chorusTurn += (chorusKind == 1 ? 0.45 : chorusKind == 2 ? 0.85 : 0.6) / sr;
            chorusFast += 5.6 / sr;
            chorusTurn -= std::floor (chorusTurn);
            chorusFast -= std::floor (chorusFast);
            const auto slow = std::sin (2.0f * pi * (float) chorusTurn), quick = std::sin (2.0f * pi * (float) chorusFast);
            float wet[2];
            for (size_t ch = 0; ch < 2; ++ch)
            {
                const auto turn = ch == 0 ? 1.0f : -1.0f;
                const auto ms = juce::jlimit (0.5f, 30.0f, chorusKind == 1 ? 5.0f + 1.6f * slow * turn : chorusKind == 2 ? 6.0f + 2.4f * slow * turn : 7.0f + turn * (2.4f * slow + 0.35f * quick));
                const auto back = juce::jmin ((float) chorusSize - 4.0f, ms * 0.001f * (float) sr);
                const auto whole = (int) back;
                const auto part = back - (float) whole;
                const auto& line = chorusLine[ch];
                const auto y0 = line[(size_t) ((chorusAt - whole) & (chorusSize - 1))], y1 = line[(size_t) ((chorusAt - whole - 1) & (chorusSize - 1))];
                wet[ch] = y0 + part * (y1 - y0);
            }
            const auto amount = chorusWet * 0.7f;
            for (size_t ch = 0; ch < 2; ++ch) dry[ch] = dry[ch] * (1.0f - 0.25f * chorusWet) + amount * wet[ch];
        }
        for (size_t ch = 0; ch < 2; ++ch) out[ch][i] = 0.5f * dry[ch] * now[volumeAt];
    }
    for (; event != midi.end(); ++event) handle ((*event).getMessage());
}

//==============================================================================
const std::vector<BinauralSound>& binauralSounds()
{
    enum { sineW, sawW, squareW, triW, noiseW, digitalW };
    enum { pulseW = 5 };
    enum { off, half, full };
    enum { byHand, byLfo, byEnv };
    enum { itself, ring, sync };
    enum { osc1, both, osc2 };
    enum { clean, warm, hot };
    enum { ftOff, ft32, ft16, ft8, ft4, ft2 };
    enum { once, upside, round };
    enum { tri, falling, randomStep, squareL, sineL };
    enum { slowly, fast, withKeys };
    enum { free, everyKey, everyKeyOnce };
    enum { inChords, cut, single, singleJoined };
    enum { none, two, many, octs, fifthOct };
    enum { noChorus, one, twoC, oneAndTwo };
    // The matrix: m, the source (osc 2, LFO 2, envelope 1, touch, pressure, expression, ribbon, key), then the target
    // (LFO 1 speed, cross mod, wave, mix, high-pass, low-pass, resonance, envelope 1 decay)
    static const std::vector<BinauralSound> sounds {
        // Pads
        { "Between the Ears", "Binaural Poly pads", { { "detune", 0.45f }, { "cutoff", 1100 }, { "resonance", 0.2f }, { "filterLfo", 0.3f }, { "lfoRate", 0.2f }, { "lfoPhase", 0.5f }, { "attack2", 500 }, { "release2", 1800 }, { "attack1", 900 }, { "envelope", 15 }, { "wave2", pulseW }, { "width", 0.4f }, { "morphBy", byLfo }, { "m56", 40 } } },
        { "Twin Aurora", "Binaural Poly pads", { { "wave1", digitalW }, { "waveA", 14 }, { "waveB", 17 }, { "morph", 1 }, { "morphBy", byLfo }, { "lfoRate", 0.12f }, { "lfoPhase", 0.35f }, { "detune", 0.4f }, { "cutoff", 2600 }, { "mix", 0.25f }, { "range2", ft4 }, { "wave2", triW }, { "attack2", 900 }, { "release2", 2600 }, { "chorus", one }, { "m56", 35 }, { "volume", 2 } } },
        { "Wide Strings", "Binaural Poly pads", { { "detune", 0.5f }, { "wave2", pulseW }, { "width", 0.6f }, { "morphBy", byLfo }, { "lfoRate", 0.7f }, { "lfoPhase", 0.25f }, { "highPass", 180 }, { "cutoff", 4200 }, { "envelope", 5 }, { "attack2", 280 }, { "release2", 900 }, { "chorus", twoC }, { "lfo2Pitch", 0.2f }, { "lfo2Delay", 900 } } },
        { "Slow Orbit", "Binaural Poly pads", { { "wave1", triW }, { "morph", 0.15f }, { "detune", 0.6f }, { "wave2", sawW }, { "tune2", -0.08f }, { "cutoff", 700 }, { "resonance", 0.45f }, { "filterLfo", 0.5f }, { "lfoShape", sineL }, { "lfoRate", 0.09f }, { "lfoPhase", 0.5f }, { "ampLfo", 0.3f }, { "attack2", 1400 }, { "release2", 3200 }, { "chorus", oneAndTwo }, { "volume", 3 } } },
        { "Rising Tide", "Binaural Poly pads", { { "mode1", round }, { "attack1", 2500 }, { "decay1", 3500 }, { "sustain1", 0 }, { "envelope", 45 }, { "cutoff", 350 }, { "resonance", 0.3f }, { "detune", 0.5f }, { "attack2", 700 }, { "release2", 2500 }, { "mix", 0.4f }, { "range2", ft16 }, { "drift", 0.5f }, { "volume", 2 } } },

        // Poly synths and brass
        { "Seven Sister Brass", "Binaural Poly polys", { { "detune", 0.35f }, { "cutoff", 600 }, { "envelope", 42 }, { "attack1", 70 }, { "decay1", 900 }, { "sustain1", 0.5f }, { "attack2", 30 }, { "release2", 250 }, { "drive", warm }, { "m46", 25 }, { "lfo2Pitch", 0.12f }, { "lfo2Delay", 700 } } },
        { "Stereo Poly", "Binaural Poly polys", { { "super", half }, { "detune", 0.3f }, { "cutoff", 1500 }, { "envelope", 30 }, { "decay1", 500 }, { "sustain1", 0.2f }, { "resonance", 0.25f }, { "release2", 350 }, { "chorus", one }, { "filterLfo", 0.12f }, { "lfoPhase", 0.5f }, { "volume", -3 } } },
        { "Trance Halls", "Binaural Poly polys", { { "detune", 0.65f }, { "range2", ft4 }, { "mix", 0.3f }, { "cutoff", 5500 }, { "envelope", 15 }, { "highPass", 140 }, { "sustain2", 0.7f }, { "release2", 300 }, { "unison", two }, { "unisonDetune", 0.35f } } },
        { "Hollow Halves", "Binaural Poly polys", { { "wave1", squareW }, { "detune", 0.25f }, { "wave2", squareW }, { "tune2", 7 }, { "cutoff", 1300 }, { "envelope", 25 }, { "resonance", 0.3f }, { "decay1", 350 }, { "sustain1", 0.3f }, { "keyFollow", 2 }, { "release2", 280 }, { "chorus", one } } },
        { "Organ of Two Minds", "Binaural Poly polys", { { "wave1", sineW }, { "super", off }, { "wave2", sineW }, { "range2", ft4 }, { "tune2", 0 }, { "mix", 0.45f }, { "subLevel", 0.7f }, { "cutoff", 9000 }, { "envelope", 0 }, { "ampBy", 1 }, { "ampLfo", 0.35f }, { "lfoRate", 6.2f }, { "lfoPhase", 0.5f }, { "chorus", oneAndTwo }, { "volume", -1 } } },

        // Keys and bells
        { "Cross Bells", "Binaural Poly keys", { { "wave1", sineW }, { "super", half }, { "detune", 0.15f }, { "wave2", sineW }, { "range2", ft2 }, { "tune2", 3.4f }, { "cross", 0.45f }, { "mix", 0.15f }, { "cutoff", 9000 }, { "envelope", 0 }, { "decay2", 2500 }, { "sustain2", 0 }, { "release2", 1800 }, { "m42", 20 }, { "volume", -1 } } },
        { "Ring of Glass", "Binaural Poly keys", { { "wave1", triW }, { "super", half }, { "detune", 0.2f }, { "wave2", sineW }, { "range2", ft4 }, { "tune2", 4.1f }, { "relation", ring }, { "mix", 0.6f }, { "cutoff", 7000 }, { "decay2", 1900 }, { "sustain2", 0 }, { "release2", 1400 }, { "chorus", one }, { "volume", -3 } } },
        { "Digital Tines", "Binaural Poly keys", { { "wave1", digitalW }, { "waveA", 17 }, { "waveB", 4 }, { "morph", 0.5f }, { "morphBy", byEnv }, { "super", half }, { "detune", 0.15f }, { "mix", 0.3f }, { "wave2", sineW }, { "decay1", 250 }, { "sustain1", 0 }, { "cutoff", 3800 }, { "envelope", 20 }, { "decay2", 1600 }, { "sustain2", 0 }, { "release2", 350 }, { "m46", 25 }, { "volume", -1 } } },
        { "Split Clav", "Binaural Poly keys", { { "wave1", squareW }, { "super", half }, { "detune", 0.1f }, { "wave2", pulseW }, { "width", 0.8f }, { "mix", 0.55f }, { "highPass", 220 }, { "cutoff", 1400 }, { "resonance", 0.4f }, { "envelope", 35 }, { "decay1", 180 }, { "sustain1", 0.1f }, { "decay2", 700 }, { "sustain2", 0.1f }, { "release2", 60 }, { "m46", 40 }, { "volume", -2 } } },

        // Leads
        { "Robot Sync", "Binaural Poly leads", { { "wave2", sawW }, { "relation", sync }, { "pitchTo", osc2 }, { "pitchEnv", 26 }, { "decay1", 500 }, { "sustain1", 0.15f }, { "mix", 0.85f }, { "super", off }, { "cutoff", 7000 }, { "drive", warm }, { "mode", single }, { "envelope", 0 }, { "volume", 1 } } },
        { "Ribbon Lead", "Binaural Poly leads", { { "detune", 0.3f }, { "wave2", squareW }, { "range2", ft16 }, { "cutoff", 2600 }, { "resonance", 0.3f }, { "envelope", 20 }, { "drive", warm }, { "mode", singleJoined }, { "glide", 90 }, { "ribbonRange", 12 }, { "lfo2Pitch", 0.2f }, { "lfo2Delay", 700 } } },
        { "All Ten Voices", "Binaural Poly leads", { { "detune", 0.35f }, { "unison", many }, { "unisonDetune", 0.5f }, { "mode", single }, { "cutoff", 5000 }, { "envelope", 15 }, { "glide", 40 }, { "volume", 2 } } },
        { "Fifth and Octave", "Binaural Poly leads", { { "wave1", squareW }, { "super", half }, { "unison", fifthOct }, { "unisonDetune", 0.3f }, { "cutoff", 2400 }, { "envelope", 25 }, { "resonance", 0.25f }, { "mode", single }, { "glide", 30 }, { "drive", hot }, { "volume", 6 } } },

        // Basses
        { "Double Bass Line", "Binaural Poly basses", { { "range1", ft16 }, { "range2", ft16 }, { "super", half }, { "detune", 0.12f }, { "cutoff", 260 }, { "envelope", 45 }, { "decay1", 240 }, { "sustain1", 0.15f }, { "resonance", 0.35f }, { "drive", warm }, { "subLevel", 0.6f }, { "mode", single }, { "release2", 70 }, { "volume", 0 } } },
        { "Wide Reese", "Binaural Poly basses", { { "range1", ft16 }, { "range2", ft16 }, { "tune2", 0.22f }, { "detune", 0.45f }, { "mix", 0.45f }, { "cutoff", 520 }, { "resonance", 0.2f }, { "filterLfo", 0.25f }, { "lfoRate", 0.25f }, { "lfoPhase", 0.5f }, { "envelope", 0 }, { "drive", hot }, { "mode", singleJoined }, { "glide", 60 }, { "release2", 90 }, { "volume", 8 } } },
        { "Growl by Two", "Binaural Poly basses", { { "range1", ft16 }, { "wave2", sineW }, { "range2", ft16 }, { "filterOsc", 0.45f }, { "cutoff", 400 }, { "resonance", 0.4f }, { "envelope", 25 }, { "decay1", 400 }, { "drive", hot }, { "mode", single }, { "super", half }, { "detune", 0.1f }, { "mix", 0.2f }, { "release2", 60 }, { "volume", 6 } } },

        // Movement and effects
        { "Ping and Pong", "Binaural Poly movement", { { "ampLfo", 1 }, { "lfoShape", squareL }, { "lfoFollow", 7 }, { "lfoPhase", 0.5f }, { "detune", 0.4f }, { "cutoff", 2800 }, { "envelope", 10 }, { "release2", 250 }, { "volume", 2 } } },
        { "Random Ears", "Binaural Poly movement", { { "filterLfo", 0.7f }, { "lfoShape", randomStep }, { "lfoFollow", 9 }, { "lfoPhase", 0.5f }, { "cutoff", 900 }, { "resonance", 0.6f }, { "envelope", 0 }, { "super", half }, { "release2", 400 }, { "chorus", one }, { "volume", 2 } } },
        { "Audio Orbit", "Binaural Poly movement", { { "lfoRange", withKeys }, { "lfoShape", sineL }, { "lfoRate", 1.1f }, { "filterLfo", 0.45f }, { "lfoPhase", 0.25f }, { "cutoff", 1500 }, { "resonance", 0.3f }, { "m31", 15 }, { "decay1", 1500 }, { "sustain1", 0 }, { "super", off }, { "attack2", 40 }, { "release2", 600 }, { "volume", 2 } } },
        { "Breath Weather", "Binaural Poly movement", { { "wave1", noiseW }, { "wave2", noiseW }, { "noiseColour", 1 }, { "mix", 0.6f }, { "cutoff", 700 }, { "resonance", 0.75f }, { "keyFollow", 2 }, { "filterLfo", 0.35f }, { "lfoRate", 0.15f }, { "lfoPhase", 0.5f }, { "attack2", 1200 }, { "release2", 2500 }, { "volume", 7 } } },

        { "Head In Clouds", "Binaural Poly pads", { { "detune", 0.55f }, { "cutoff", 900 }, { "resonance", 0.15f }, { "filterLfo", 0.35f }, { "lfoShape", sineL },
            { "lfoRate", 0.15f }, { "lfoPhase", 0.5f }, { "attack2", 1100 }, { "release2", 3000 }, { "chorus", one }, { "wave2", triW }, { "range2", ft16 }, { "mix", 0.4f } } },
        { "Left Moon Right Moon", "Binaural Poly pads", { { "wave1", digitalW }, { "waveA", 8 }, { "waveB", 9 }, { "morph", 0.5f }, { "morphBy", byLfo },
            { "lfoRate", 0.07f }, { "lfoPhase", 0.5f }, { "detune", 0.3f }, { "cutoff", 3500 }, { "attack2", 1300 }, { "release2", 3500 }, { "chorus", twoC },
            { "wave2", sineW }, { "mix", 0.3f } } },
        { "Velvet Ears", "Binaural Poly pads", { { "wave1", squareW }, { "detune", 0.35f }, { "cutoff", 700 }, { "envelope", 15 }, { "attack1", 1200 }, { "decay1", 3000 },
            { "attack2", 600 }, { "release2", 2000 }, { "subLevel", 0.3f }, { "chorus", one } } },
        { "Highpass Dream", "Binaural Poly pads", { { "highPass", 700 }, { "cutoff", 9000 }, { "detune", 0.6f }, { "wave2", sawW }, { "range2", ft4 }, { "mix", 0.4f },
            { "filterLfo", 0.15f }, { "lfoRate", 0.3f }, { "attack2", 800 }, { "release2", 2600 }, { "chorus", oneAndTwo } } },
        { "Vowel Fields", "Binaural Poly pads", { { "wave1", digitalW }, { "waveA", 1 }, { "waveB", 15 }, { "morphBy", byLfo }, { "morph", 0.8f }, { "lfoRate", 0.11f },
            { "lfoPhase", 0.3f }, { "cutoff", 2200 }, { "detune", 0.45f }, { "attack2", 900 }, { "release2", 2500 }, { "m56", 30 } } },
        { "Dawn Chorus", "Binaural Poly pads", { { "attack1", 4000 }, { "decay1", 6000 }, { "envelope", 50 }, { "cutoff", 300 }, { "detune", 0.5f },
            { "resonance", 0.25f }, { "attack2", 1500 }, { "release2", 3500 }, { "chorus", twoC }, { "drift", 0.4f } } },
        { "Fifths Of Air", "Binaural Poly pads", { { "tune2", 7 }, { "wave2", triW }, { "mix", 0.45f }, { "detune", 0.4f }, { "cutoff", 1600 }, { "filterLfo", 0.2f },
            { "lfoRate", 0.18f }, { "lfoPhase", 0.5f }, { "attack2", 700 }, { "release2", 2400 } } },
        { "Noise Of Rain", "Binaural Poly pads", { { "noiseColour", 1 }, { "wave2", noiseW }, { "mix", 0.35f }, { "detune", 0.4f }, { "cutoff", 1300 },
            { "resonance", 0.4f }, { "filterLfo", 0.4f }, { "lfoShape", sineL }, { "lfoRate", 0.25f }, { "lfoPhase", 0.5f }, { "attack2", 1000 }, { "release2", 2800 } } },
        { "Warm Current", "Binaural Poly pads", { { "drive", warm }, { "detune", 0.4f }, { "cutoff", 500 }, { "envelope", 20 }, { "resonance", 0.1f }, { "attack1", 700 },
            { "attack2", 400 }, { "release2", 1500 }, { "subLevel", 0.4f }, { "spread", 0.6f } } },
        { "Glass Lungs", "Binaural Poly pads", { { "wave1", digitalW }, { "waveA", 18 }, { "waveB", 19 }, { "morph", 0.6f }, { "morphBy", byEnv }, { "attack1", 2500 },
            { "decay1", 4000 }, { "cutoff", 6000 }, { "envelope", 0 }, { "detune", 0.25f }, { "attack2", 1000 }, { "release2", 3200 }, { "chorus", one } } },

        { "Brass In Stereo", "Binaural Poly polys", { { "detune", 0.3f }, { "cutoff", 450 }, { "envelope", 50 }, { "attack1", 35 }, { "decay1", 500 },
            { "sustain1", 0.5f }, { "attack2", 12 }, { "release2", 200 }, { "lfoPhase", 0.5f }, { "filterLfo", 0.08f }, { "drive", warm } } },
        { "Square Room", "Binaural Poly polys", { { "wave1", squareW }, { "wave2", pulseW }, { "width", 0.3f }, { "tune2", 0.1f }, { "detune", 0.2f }, { "cutoff", 2000 },
            { "envelope", 25 }, { "decay1", 400 }, { "sustain1", 0.3f }, { "release2", 300 }, { "chorus", one } } },
        { "Soft Hammers", "Binaural Poly polys", { { "wave1", triW }, { "detune", 0.15f }, { "wave2", sineW }, { "range2", ft4 }, { "mix", 0.25f }, { "cutoff", 2500 },
            { "envelope", 20 }, { "decay1", 300 }, { "sustain1", 0 }, { "decay2", 1800 }, { "sustain2", 0.1f }, { "release2", 350 }, { "touch", 0.7f } } },
        { "Hot Chords", "Binaural Poly polys", { { "drive", hot }, { "detune", 0.35f }, { "cutoff", 1000 }, { "envelope", 40 }, { "decay1", 350 }, { "sustain1", 0.2f },
            { "resonance", 0.2f }, { "release2", 220 }, { "highPass", 90 } } },
        { "Sync Party", "Binaural Poly polys", { { "relation", sync }, { "wave2", sawW }, { "tune2", 5 }, { "pitchEnv", 14 }, { "pitchTo", osc2 }, { "decay1", 600 },
            { "sustain1", 0.1f }, { "detune", 0.2f }, { "mix", 0.7f }, { "cutoff", 4500 }, { "envelope", 10 }, { "release2", 260 } } },
        { "Funky Halves", "Binaural Poly polys", { { "super", off }, { "wave2", pulseW }, { "width", 0.35f }, { "cutoff", 700 }, { "resonance", 0.4f }, { "envelope", 50 },
            { "decay1", 180 }, { "sustain1", 0.05f }, { "decay2", 600 }, { "sustain2", 0.3f }, { "release2", 110 }, { "touch", 0.7f }, { "filterLfo", 0.1f },
            { "lfoPhase", 0.5f } } },
        { "Stadium Night", "Binaural Poly polys", { { "detune", 0.7f }, { "unison", many }, { "unisonDetune", 0.2f }, { "cutoff", 6000 }, { "envelope", 10 },
            { "release2", 500 }, { "highPass", 120 }, { "chorus", one }, { "attack2", 5 } } },
        { "Suspended Animation", "Binaural Poly polys", { { "tune2", 5 }, { "detune", 0.35f }, { "cutoff", 1300 }, { "envelope", 30 }, { "attack1", 200 },
            { "decay1", 1500 }, { "sustain1", 0.4f }, { "attack2", 60 }, { "release2", 900 }, { "chorus", twoC } } },
        { "Reed Pairs", "Binaural Poly polys", { { "super", off }, { "wave1", squareW }, { "wave2", pulseW }, { "width", 0.7f }, { "range2", ft16 }, { "highPass", 200 },
            { "cutoff", 2600 }, { "envelope", 0 }, { "attack2", 45 }, { "sustain2", 1 }, { "release2", 130 }, { "touch", 0.1f }, { "lfo2Amp", 0.1f } } },
        { "Accordion Street", "Binaural Poly polys", { { "super", half }, { "wave1", squareW }, { "detune", 0.5f }, { "wave2", pulseW }, { "width", 0.8f },
            { "range2", ft4 }, { "mix", 0.35f }, { "highPass", 250 }, { "cutoff", 4000 }, { "envelope", 0 }, { "attack2", 40 }, { "sustain2", 1 }, { "release2", 100 } } },

        { "Ear Candy Keys", "Binaural Poly keys", { { "super", half }, { "detune", 0.2f }, { "cutoff", 1100 }, { "resonance", 0.3f }, { "envelope", 35 },
            { "decay1", 250 }, { "sustain1", 0 }, { "decay2", 900 }, { "sustain2", 0.1f }, { "release2", 500 }, { "chorus", one }, { "touch", 0.6f } } },
        { "Dice Bells", "Binaural Poly keys", { { "relation", ring }, { "super", off }, { "wave1", sineW }, { "wave2", sineW }, { "tune2", 4.3f }, { "range2", ft4 },
            { "mix", 0.6f }, { "cutoff", 9000 }, { "envelope", 0 }, { "decay2", 1500 }, { "sustain2", 0 }, { "release2", 1500 }, { "lfo2Pitch", 0 } } },
        { "Wooden Ears", "Binaural Poly keys", { { "super", off }, { "wave1", triW }, { "wave2", sineW }, { "range2", ft2 }, { "mix", 0.25f }, { "cutoff", 2500 },
            { "envelope", 30 }, { "decay1", 60 }, { "sustain1", 0 }, { "decay2", 380 }, { "sustain2", 0 }, { "release2", 320 }, { "touch", 0.6f }, { "spread", 0.7f } } },
        { "Music For Two Boxes", "Binaural Poly keys", { { "super", off }, { "wave1", sineW }, { "wave2", triW }, { "range1", ft4 }, { "range2", ft2 }, { "mix", 0.2f },
            { "tune2", 0 }, { "cutoff", 9000 }, { "envelope", 0 }, { "decay2", 900 }, { "sustain2", 0 }, { "release2", 900 }, { "spread", 0.9f }, { "binaural", 1 },
            { "chorus", one } } },
        { "Digital Harpsichord", "Binaural Poly keys", { { "wave1", digitalW }, { "waveA", 12 }, { "waveB", 13 }, { "morph", 0.3f }, { "super", off }, { "wave2", pulseW },
            { "width", 0.85f }, { "range2", ft4 }, { "mix", 0.35f }, { "highPass", 220 }, { "cutoff", 9000 }, { "envelope", 0 }, { "decay2", 1100 }, { "sustain2", 0 },
            { "release2", 100 }, { "touch", 0.1f } } },
        { "Cross Mod Clavs", "Binaural Poly keys", { { "super", off }, { "cross", 0.25f }, { "wave2", pulseW }, { "width", 0.5f }, { "cutoff", 1400 },
            { "resonance", 0.35f }, { "envelope", 40 }, { "decay1", 160 }, { "sustain1", 0.05f }, { "decay2", 700 }, { "sustain2", 0 }, { "release2", 70 },
            { "touch", 0.7f } } },
        { "Suitcase For Two Ears", "Binaural Poly keys", { { "super", off }, { "wave1", sineW }, { "wave2", sineW }, { "range2", ft4 }, { "mix", 0.15f }, { "tune2", 0 },
            { "cutoff", 5000 }, { "envelope", 0 }, { "ampBy", byLfo }, { "ampLfo", 0.45f }, { "lfoShape", sineL }, { "lfoRate", 4.8f }, { "lfoPhase", 0.5f },
            { "decay2", 2500 }, { "sustain2", 0 }, { "release2", 300 }, { "touch", 0.6f }, { "drive", warm } } },
        { "Pipe And Mirror", "Binaural Poly keys", { { "super", off }, { "wave1", sineW }, { "wave2", squareW }, { "range2", ft4 }, { "mix", 0.25f }, { "tune2", 0.03f },
            { "highPass", 100 }, { "cutoff", 5000 }, { "envelope", 0 }, { "attack2", 20 }, { "sustain2", 1 }, { "release2", 180 }, { "touch", 0 } } },
        { "Frozen Harp", "Binaural Poly keys", { { "super", half }, { "detune", 0.25f }, { "wave1", digitalW }, { "waveA", 16 }, { "waveB", 17 }, { "morph", 1 },
            { "morphBy", byEnv }, { "decay1", 400 }, { "sustain1", 0 }, { "cutoff", 5000 }, { "envelope", 15 }, { "decay2", 1500 }, { "sustain2", 0 },
            { "release2", 1600 }, { "chorus", twoC }, { "spread", 0.8f } } },

        { "Stereo Screamer", "Binaural Poly leads", { { "relation", sync }, { "wave2", sawW }, { "tune2", 7 }, { "pitchEnv", 20 }, { "pitchTo", osc2 }, { "attack1", 60 },
            { "decay1", 1200 }, { "sustain1", 0.2f }, { "mix", 0.8f }, { "mode", singleJoined }, { "glide", 50 }, { "cutoff", 5000 }, { "drive", hot }, { "envelope", 10 } } },
        { "Seven Of One", "Binaural Poly leads", { { "super", full }, { "detune", 0.45f }, { "mode", singleJoined }, { "glide", 70 }, { "cutoff", 4500 },
            { "resonance", 0.2f }, { "envelope", 20 }, { "mix", 0.2f }, { "lfo2Pitch", 0.1f }, { "lfo2Delay", 400 } } },
        { "Ghostly Solo", "Binaural Poly leads", { { "super", off }, { "wave1", sineW }, { "mode", singleJoined }, { "glide", 180 }, { "cutoff", 9000 }, { "envelope", 0 },
            { "mix", 0 }, { "lfo2Pitch", 0.18f }, { "lfo2Rate", 5.8f }, { "lfo2Delay", 250 }, { "attack2", 50 }, { "release2", 400 }, { "chorus", one } } },
        { "Fifth Ear", "Binaural Poly leads", { { "super", half }, { "tune2", 7 }, { "mix", 0.45f }, { "mode", single }, { "glide", 25 }, { "cutoff", 3000 },
            { "resonance", 0.25f }, { "envelope", 30 }, { "decay1", 500 }, { "release2", 200 } } },
        { "Pressure Point", "Binaural Poly leads", { { "super", half }, { "detune", 0.25f }, { "cutoff", 1500 }, { "resonance", 0.35f }, { "envelope", 15 },
            { "mode", singleJoined }, { "glide", 45 }, { "m56", 60 }, { "lfo2Pitch", 0.05f }, { "wave2", pulseW }, { "width", 0.3f } } },
        { "Digital Snake", "Binaural Poly leads", { { "wave1", digitalW }, { "waveA", 6 }, { "waveB", 7 }, { "morphBy", byLfo }, { "morph", 1 }, { "lfoRate", 1.4f },
            { "lfoPhase", 0.2f }, { "super", off }, { "mode", singleJoined }, { "glide", 55 }, { "cutoff", 6000 }, { "envelope", 10 }, { "mix", 0.2f }, { "drive", warm } } },
        { "Growing Vibrato", "Binaural Poly leads", { { "super", off }, { "wave2", pulseW }, { "width", 0.4f }, { "tune2", 0.09f }, { "mode", singleJoined },
            { "glide", 35 }, { "cutoff", 2200 }, { "resonance", 0.3f }, { "envelope", 25 }, { "lfo2Pitch", 0.3f }, { "lfo2Delay", 1200 }, { "lfo2Rate", 6 } } },
        { "Ring Around The Head", "Binaural Poly leads", { { "relation", ring }, { "super", off }, { "wave1", sawW }, { "wave2", sineW }, { "tune2", 0.4f },
            { "mix", 0.6f }, { "mode", single }, { "cutoff", 5000 }, { "envelope", 10 }, { "lfoPhase", 0.5f }, { "filterLfo", 0.15f }, { "lfoRate", 2 } } },
        { "Crowded Lead", "Binaural Poly leads", { { "super", full }, { "detune", 0.8f }, { "unison", two }, { "unisonDetune", 0.5f }, { "mode", single },
            { "cutoff", 3500 }, { "envelope", 20 }, { "resonance", 0.15f }, { "highPass", 150 }, { "drive", warm } } },
        { "Whistle In Stereo", "Binaural Poly leads", { { "super", off }, { "wave1", triW }, { "range1", ft4 }, { "mix", 0 }, { "cutoff", 6000 }, { "resonance", 0.1f },
            { "envelope", 0 }, { "attack2", 25 }, { "release2", 220 }, { "mode", singleJoined }, { "glide", 60 }, { "ampBy", byLfo }, { "ampLfo", 0.2f },
            { "lfoRate", 5.6f }, { "lfoPhase", 0.5f } } },

        { "Dub Both Sides", "Binaural Poly basses", { { "super", off }, { "range1", ft16 }, { "range2", ft16 }, { "wave2", sineW }, { "mix", 0.5f }, { "cutoff", 350 },
            { "envelope", 20 }, { "decay1", 300 }, { "sustain1", 0.2f }, { "subLevel", 0.6f }, { "mode", single }, { "release2", 100 }, { "binaural", 0 } } },
        { "Split Reese", "Binaural Poly basses", { { "super", half }, { "detune", 0.6f }, { "range1", ft16 }, { "range2", ft16 }, { "mix", 0.4f }, { "tune2", 0.15f },
            { "cutoff", 650 }, { "resonance", 0.15f }, { "filterLfo", 0.25f }, { "lfoRate", 0.25f }, { "lfoPhase", 0.5f }, { "mode", singleJoined }, { "glide", 60 },
            { "release2", 120 } } },
        { "Acid In Both Ears", "Binaural Poly basses", { { "super", off }, { "range1", ft16 }, { "mix", 0 }, { "cutoff", 250 }, { "resonance", 0.75f }, { "envelope", 55 },
            { "decay1", 220 }, { "sustain1", 0 }, { "mode", singleJoined }, { "glide", 50 }, { "drive", hot }, { "release2", 70 }, { "lfoPhase", 0.5f },
            { "filterLfo", 0.08f } } },
        { "Hollow Double Bass", "Binaural Poly basses", { { "super", off }, { "wave1", squareW }, { "wave2", triW }, { "range1", ft16 }, { "range2", ft16 },
            { "mix", 0.5f }, { "cutoff", 500 }, { "envelope", 30 }, { "decay1", 260 }, { "sustain1", 0.1f }, { "decay2", 900 }, { "sustain2", 0.4f }, { "mode", single },
            { "release2", 90 } } },
        { "Snapping Turtle", "Binaural Poly basses", { { "super", off }, { "range1", ft16 }, { "range2", ft16 }, { "wave2", pulseW }, { "width", 0.4f }, { "cutoff", 180 },
            { "resonance", 0.4f }, { "envelope", 65 }, { "decay1", 80 }, { "sustain1", 0 }, { "mode", single }, { "release2", 60 }, { "drive", warm } } },
        { "Sub And Halo", "Binaural Poly basses", { { "super", full }, { "detune", 0.35f }, { "range1", ft16 }, { "subLevel", 1 }, { "highPass", 30 }, { "cutoff", 900 },
            { "envelope", 25 }, { "decay1", 350 }, { "sustain1", 0.3f }, { "mix", 0 }, { "mode", single }, { "release2", 100 } } },
        { "Digital Rumble", "Binaural Poly basses", { { "wave1", digitalW }, { "waveA", 4 }, { "waveB", 5 }, { "morphBy", byLfo }, { "morph", 1 }, { "lfoFollow", 4 },
            { "range1", ft16 }, { "super", off }, { "cutoff", 1200 }, { "resonance", 0.2f }, { "envelope", 0 }, { "subLevel", 0.6f }, { "mode", singleJoined },
            { "drive", hot }, { "release2", 80 } } },
        { "Slow Low Slide", "Binaural Poly basses", { { "super", half }, { "detune", 0.2f }, { "range1", ft16 }, { "range2", ft32 }, { "wave2", pulseW }, { "mix", 0.5f },
            { "mode", singleJoined }, { "glide", 260 }, { "cutoff", 700 }, { "envelope", 10 }, { "release2", 180 } } },
        { "Sync Low", "Binaural Poly basses", { { "relation", sync }, { "range1", ft16 }, { "range2", ft16 }, { "tune2", 4 }, { "pitchEnv", 12 }, { "pitchTo", osc2 },
            { "decay1", 180 }, { "sustain1", 0 }, { "mix", 0.7f }, { "super", off }, { "cutoff", 1800 }, { "envelope", 15 }, { "mode", single }, { "release2", 70 } } },

        { "Tennis Match", "Binaural Poly movement", { { "ampBy", byLfo }, { "ampLfo", 0.9f }, { "lfoShape", squareL }, { "lfoFollow", 4 }, { "lfoPhase", 0.5f },
            { "detune", 0.4f }, { "cutoff", 3000 }, { "release2", 500 }, { "chorus", one } } },
        { "Slow Rotation", "Binaural Poly movement", { { "filterLfo", 0.6f }, { "lfoShape", tri }, { "lfoFollow", 1 }, { "lfoPhase", 0.5f }, { "cutoff", 900 },
            { "resonance", 0.4f }, { "detune", 0.45f }, { "attack2", 250 }, { "release2", 1300 } } },
        { "Looping Hills", "Binaural Poly movement", { { "mode1", round }, { "attack1", 350 }, { "decay1", 450 }, { "sustain1", 0 }, { "envelope", 45 }, { "cutoff", 500 },
            { "resonance", 0.35f }, { "detune", 0.3f }, { "attack2", 100 }, { "release2", 900 } } },
        { "Falling Steps", "Binaural Poly movement", { { "lfoShape", falling }, { "lfoFollow", 6 }, { "filterLfo", 0.6f }, { "lfoPhase", 0.25f }, { "cutoff", 700 },
            { "resonance", 0.5f }, { "super", half }, { "detune", 0.3f }, { "release2", 400 } } },
        { "Shuffled Ears", "Binaural Poly movement", { { "lfoShape", randomStep }, { "lfoFollow", 8 }, { "ampBy", byLfo }, { "ampLfo", 0.6f }, { "filterLfo", 0.4f },
            { "lfoPhase", 0.4f }, { "cutoff", 1500 }, { "resonance", 0.3f }, { "detune", 0.35f }, { "release2", 350 } } },
        { "Morph Machine", "Binaural Poly movement", { { "wave1", digitalW }, { "waveA", 10 }, { "waveB", 20 }, { "morph", 1 }, { "morphBy", byLfo },
            { "lfoShape", squareL }, { "lfoFollow", 6 }, { "lfoPhase", 0.5f }, { "super", off }, { "cutoff", 5000 }, { "envelope", 0 }, { "release2", 300 },
            { "wave2", sawW }, { "mix", 0.25f } } },
        { "Spinning Coin Pad", "Binaural Poly movement", { { "lfoRange", fast }, { "lfoRate", 13 }, { "lfoPhase", 0.5f }, { "ampBy", byLfo }, { "ampLfo", 0.4f },
            { "detune", 0.4f }, { "cutoff", 2000 }, { "attack2", 500 }, { "release2", 1800 }, { "chorus", twoC } } },
        { "Late Vibrato Choir", "Binaural Poly movement", { { "super", full }, { "detune", 0.35f }, { "wave1", squareW }, { "lfo2Pitch", 0.15f }, { "lfo2Delay", 1500 },
            { "lfo2Amp", 0.15f }, { "highPass", 200 }, { "cutoff", 1800 }, { "attack2", 350 }, { "release2", 1100 }, { "chorus", one } } },
        { "Cross Winds", "Binaural Poly movement", { { "cross", 0.35f }, { "wave2", sineW }, { "tune2", 0.3f }, { "pitchLfo", 0.03f }, { "lfoRate", 0.2f },
            { "lfoPhase", 0.5f }, { "detune", 0.3f }, { "cutoff", 2200 }, { "filterLfo", 0.3f }, { "attack2", 500 }, { "release2", 2000 } } },

        { "Two Kettles", "Binaural Poly effects", { { "super", off }, { "wave1", noiseW }, { "mix", 0 }, { "cutoff", 1500 }, { "resonance", 0.95f }, { "keyFollow", full },
            { "envelope", 40 }, { "attack1", 3500 }, { "decay1", 3500 }, { "sustain1", 0.8f }, { "filterLfo", 0.06f }, { "lfoRate", 6 }, { "lfoPhase", 0.5f },
            { "attack2", 600 }, { "release2", 900 } } },
        { "Helicopter Head", "Binaural Poly effects", { { "wave1", noiseW }, { "super", off }, { "mix", 0 }, { "cutoff", 3000 }, { "resonance", 0.1f }, { "envelope", 0 },
            { "ampBy", byLfo }, { "ampLfo", 1 }, { "lfoShape", falling }, { "lfoRange", fast }, { "lfoRate", 10 }, { "lfoPhase", 0.5f }, { "attack2", 500 },
            { "release2", 1200 } } },
        { "Alien Tennis", "Binaural Poly effects", { { "pitchLfo", 0.5f }, { "lfoShape", randomStep }, { "lfoRate", 5 }, { "lfoPhase", 0.5f }, { "super", off },
            { "relation", ring }, { "tune2", 6 }, { "mix", 0.6f }, { "cutoff", 6000 }, { "envelope", 0 }, { "release2", 400 } } },
        { "Descending Craft", "Binaural Poly effects", { { "pitchEnv", -36 }, { "attack1", 5000 }, { "decay1", 5000 }, { "sustain1", 1 }, { "detune", 0.6f },
            { "noiseColour", 2 }, { "cutoff", 2500 }, { "resonance", 0.4f }, { "envelope", 20 }, { "filterLfo", 0.2f }, { "lfoRate", 7 }, { "attack2", 300 },
            { "release2", 2000 } } },
        { "Broken Headphones", "Binaural Poly effects", { { "ampBy", byLfo }, { "ampLfo", 1 }, { "lfoShape", randomStep }, { "lfoRate", 9 }, { "lfoPhase", 0.35f },
            { "highPass", 500 }, { "cutoff", 3500 }, { "resonance", 0.3f }, { "drive", hot }, { "envelope", 0 }, { "release2", 100 } } },
        { "Ear To The Hive", "Binaural Poly effects", { { "super", full }, { "detune", 1 }, { "highPass", 600 }, { "cutoff", 2500 }, { "resonance", 0.4f },
            { "pitchLfo", 0.03f }, { "lfoRange", fast }, { "lfoRate", 18 }, { "lfoPhase", 0.5f }, { "attack2", 300 }, { "release2", 700 } } },
        { "Ping From The Deep", "Binaural Poly effects", { { "super", off }, { "wave1", sineW }, { "range1", ft4 }, { "mix", 0 }, { "cutoff", 5000 }, { "envelope", 0 },
            { "decay2", 1800 }, { "sustain2", 0 }, { "release2", 2500 }, { "ampBy", byLfo }, { "ampLfo", 0.6f }, { "lfoRate", 2.5f }, { "lfoPhase", 0.5f },
            { "chorus", oneAndTwo } } },

        { "Night Train Horns", "Binaural Poly brass", { { "detune", 0.35f }, { "range2", ft16 }, { "mix", 0.4f }, { "cutoff", 380 }, { "envelope", 45 }, { "attack1", 90 },
            { "decay1", 1200 }, { "sustain1", 0.5f }, { "attack2", 40 }, { "release2", 320 }, { "lfo2Pitch", 0.06f }, { "lfo2Delay", 900 } } },
        { "Bright Pair Brass", "Binaural Poly brass", { { "super", half }, { "detune", 0.25f }, { "cutoff", 900 }, { "envelope", 45 }, { "attack1", 20 },
            { "decay1", 300 }, { "sustain1", 0.4f }, { "attack2", 6 }, { "release2", 150 }, { "highPass", 120 }, { "touch", 0.6f } } },
        { "Fifth Avenue Horns", "Binaural Poly brass", { { "super", half }, { "tune2", 7 }, { "mix", 0.35f }, { "detune", 0.25f }, { "cutoff", 600 }, { "envelope", 45 },
            { "attack1", 45 }, { "decay1", 600 }, { "sustain1", 0.5f }, { "attack2", 18 }, { "release2", 220 } } },
        { "Swelling Brass", "Binaural Poly brass", { { "super", full }, { "detune", 0.4f }, { "cutoff", 300 }, { "envelope", 55 }, { "attack1", 1200 }, { "decay1", 2500 },
            { "sustain1", 0.6f }, { "attack2", 200 }, { "release2", 700 }, { "drive", warm } } },

        { "Opposite Plucks", "Binaural Poly plucks", { { "super", half }, { "detune", 0.3f }, { "cutoff", 500 }, { "resonance", 0.4f }, { "envelope", 55 },
            { "decay1", 120 }, { "sustain1", 0 }, { "decay2", 420 }, { "sustain2", 0 }, { "release2", 350 }, { "filterLfo", 0.2f }, { "lfoShape", randomStep },
            { "lfoRate", 6 }, { "lfoPhase", 0.5f } } },
        { "Wet Strings", "Binaural Poly plucks", { { "super", full }, { "detune", 0.5f }, { "cutoff", 1500 }, { "envelope", 35 }, { "decay1", 280 }, { "sustain1", 0 },
            { "decay2", 1000 }, { "sustain2", 0 }, { "release2", 1100 }, { "chorus", oneAndTwo }, { "spread", 0.8f } } },
        { "Square Pebbles", "Binaural Poly plucks", { { "super", off }, { "wave1", squareW }, { "cutoff", 700 }, { "resonance", 0.55f }, { "envelope", 45 },
            { "decay1", 70 }, { "sustain1", 0 }, { "decay2", 220 }, { "sustain2", 0 }, { "release2", 200 }, { "mix", 0 }, { "spread", 0.9f } } },
        { "Digital Kalimba", "Binaural Poly plucks", { { "wave1", digitalW }, { "waveA", 2 }, { "waveB", 3 }, { "morph", 0.4f }, { "morphBy", byEnv }, { "decay1", 80 },
            { "sustain1", 0 }, { "super", off }, { "cutoff", 5000 }, { "envelope", 10 }, { "decay2", 650 }, { "sustain2", 0 }, { "release2", 600 }, { "mix", 0.15f },
            { "wave2", sineW }, { "range2", ft2 } } },

        { "Twelve String Ears", "Binaural Poly polys", { { "super", half }, { "detune", 0.2f }, { "range2", ft4 }, { "mix", 0.4f }, { "tune2", 0.06f },
            { "highPass", 180 }, { "cutoff", 3500 }, { "envelope", 20 }, { "decay1", 350 }, { "sustain1", 0 }, { "decay2", 1300 }, { "sustain2", 0 }, { "release2", 700 },
            { "spread", 0.8f }, { "chorus", one } } },
        { "Low Fog Chords", "Binaural Poly polys", { { "range1", ft16 }, { "detune", 0.45f }, { "cutoff", 400 }, { "resonance", 0.2f }, { "envelope", 20 },
            { "decay1", 1500 }, { "sustain1", 0.3f }, { "attack2", 40 }, { "release2", 900 }, { "chorus", twoC }, { "subLevel", 0.3f } } },

        { "Half Speed Siren", "Binaural Poly leads", { { "super", half }, { "detune", 0.3f }, { "pitchLfo", 0.08f }, { "lfoShape", tri }, { "lfoRate", 0.7f },
            { "lfoPhase", 0.15f }, { "mode", single }, { "cutoff", 3500 }, { "resonance", 0.35f }, { "envelope", 10 }, { "release2", 300 } } },
    };
    return sounds;
}

} // namespace ek
