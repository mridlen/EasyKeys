#include "ObxfModule.h"

#include <complex>

#include "SynthEngine.h"
#include "EngineBindings.h"
#include "ParameterList.h"

namespace ek
{
namespace PID = SynthParam::ID;

struct ObxfModule::Engine
{
    SynthEngine synth;

    struct Link { Param* param; void (*apply) (SynthEngine&, float); float last; };
    std::vector<Link> links;

    // The modulation matrix is several words wide, so it is handed to the audio thread
    // under a lock the audio thread only ever tries.
    juce::SpinLock matrixLock;
    VoiceMatrix pendingMatrix;
    bool matrixChanged = false;

    double ppq = 0.0;
    bool started = false;

    /** Passes on only the parameters that moved since the last block. */
    void applyChanges (bool all)
    {
        for (auto& l : links)
        {
            const auto v = l.param->get();
            if (all || v != l.last)
            {
                l.last = v;
                l.apply (synth, v);
            }
        }

        const juce::SpinLock::ScopedTryLockType lock (matrixLock);
        if (lock.isLocked() && matrixChanged)
        {
            synth.getMotherboard()->voiceMatrix = pendingMatrix;
            synth.getMotherboard()->recalculateAllMatrices();
            matrixChanged = false;
        }
    }

    void setMatrix (const VoiceMatrix& m)
    {
        const juce::SpinLock::ScopedLockType lock (matrixLock);
        pendingMatrix = m;
        matrixChanged = true;
    }

    void handle (const juce::MidiMessage& m)
    {
        const auto channel = (int8_t) (m.getChannel() - 1);

        if (m.isNoteOn())               synth.processNoteOn (m.getNoteNumber(), m.getFloatVelocity(), channel);
        else if (m.isNoteOff())         synth.processNoteOff (m.getNoteNumber(), m.getFloatVelocity(), channel);
        else if (m.isPitchWheel())      synth.processPitchWheel ((float) (m.getPitchWheelValue() - 8192) / 8192.0f);
        else if (m.isSustainPedalOn())  synth.sustainOn();
        else if (m.isSustainPedalOff()) synth.sustainOff();
        else if (m.isAllSoundOff())     { synth.sustainOff(); synth.allSoundOff(); }
        else if (m.isAllNotesOff())     { synth.sustainOff(); synth.allNotesOff(); }
        else if (m.isControllerOfType (1)) synth.processModWheel ((float) m.getControllerValue() / 127.0f);
    }
};

static Param::Spec specFor (const ParameterInfo& info)
{
    const auto meta = info.meta;
    Param::Spec s;
    s.id = info.ID;
    s.name = meta.name;
    s.defaultValue = meta.naturalToNormalized01 (meta.defaultVal);
    s.bipolar = meta.minVal < 0.0f && meta.maxVal == -meta.minVal;

    // Upstream's on/off parameters are integers with two values
    if (meta.type == pmd::BOOL || (meta.type == pmd::INT && meta.maxVal - meta.minVal == 1.0f))
    {
        s.kind = Param::Kind::toggle;
        s.steps = 2;
    }
    else if (meta.type == pmd::INT)
    {
        s.steps = (int) (meta.maxVal - meta.minVal) + 1;
        const bool isLfoRoute = meta.displayScale == pmd::UNORDERED_MAP && s.steps == 3
                                && s.id.startsWith ("LFO");
        s.kind = isLfoRoute ? Param::Kind::toggle
                            : meta.displayScale == pmd::UNORDERED_MAP ? Param::Kind::choice
                                                                      : Param::Kind::continuous;
    }

    const bool isInt = meta.type != pmd::FLOAT;
    s.toNatural = [meta, isInt] (float n)
    {
        const auto v = meta.minVal + juce::jlimit (0.0f, 1.0f, n) * (meta.maxVal - meta.minVal);
        return isInt ? std::round (v) : v;
    };
    s.toText = [meta, toNatural = s.toNatural] (float n)
    {
        const auto text = meta.valueToString (toNatural (n));
        return text ? juce::String (juce::CharPointer_UTF8 (text->c_str())) : juce::String();
    };
    return s;
}

ObxfModule::ObxfModule()
    : Module ({ "obxf", "OB Analog", "Analog polysynth", 0xffffb547, true }),
      engine (std::make_unique<Engine>())
{
    for (const auto& info : ParameterList)
    {
        auto spec = specFor (info);

        // A tempo-synced LFO shows a note length in place of a frequency.
        for (auto [rate, sync] : { std::pair { PID::LFO1Rate, PID::LFO1TempoSync },
                                   std::pair { PID::LFO2Rate, PID::LFO2TempoSync } })
            if (spec.id == juce::String (rate))
                spec.toText = [this, plain = spec.toText, id = juce::String (sync)] (float n) -> juce::String
                {
                    if (! param (id).isOn()) return plain (n);
                    return syncedRateNames[(size_t) (n * (float) (syncedRatesCount - 1))];
                };

        add (std::move (spec));
    }

    for (const auto& b : obxf::getEngineBindings())
    {
        auto* p = findParam (b.id);
        jassert (p != nullptr);
        if (p != nullptr)
            engine->links.push_back ({ p, b.apply, -1.0f });
    }
}

ObxfModule::~ObxfModule() = default;

void ObxfModule::prepareToPlay (double sampleRate, int)
{
    engine->synth.setSampleRate ((float) sampleRate);
    engine->applyChanges (true);
}

void ObxfModule::reset()
{
    engine->synth.sustainOff();
    engine->synth.allSoundOff();
}

void ObxfModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    auto& e = *engine;
    const auto total = buffer.getNumSamples();
    buffer.clear();

    e.applyChanges (false);
    e.synth.getMotherboard()->tuning.updateMTSESPStatus (false, false);

    constexpr auto bpm = 120.0; // until songs, and with them a tempo, exist
    e.synth.setPlayHead ((float) bpm, (float) e.ppq, ! e.started);
    e.started = true;
    e.ppq += total * bpm / (60.0 * getSampleRate());

    auto* l = buffer.getWritePointer (0);
    auto* r = buffer.getWritePointer (1);
    int pos = 0;

    for (const auto event : midi)
    {
        const auto at = juce::jlimit (pos, total, event.samplePosition);
        if (at > pos)
            e.synth.processBlock (l + pos, r + pos, at - pos);
        pos = at;
        e.handle (event.getMessage());
    }

    if (pos < total)
        e.synth.processBlock (l + pos, r + pos, total - pos);
}

//==============================================================================
void ObxfModule::saveExtra (juce::XmlElement& xml) const
{
    const juce::SpinLock::ScopedLockType lock (engine->matrixLock);
    xml.addChildElement (engine->pendingMatrix.toElement().release());
}

void ObxfModule::loadExtra (const juce::XmlElement& xml)
{
    VoiceMatrix m;
    m.fromElement (xml.getChildByName ("VoiceMatrix"));
    engine->setMatrix (m);
}

bool ObxfModule::loadFxp (const void* data, size_t size)
{
    // An .fxp "opaque chunk" preset is a 60 byte big-endian header and then plugin data.
    constexpr size_t headerSize = 60;
    const auto* bytes = static_cast<const char*> (data);
    if (size <= headerSize || std::memcmp (bytes, "CcnK", 4) != 0 || std::memcmp (bytes + 8, "FPCh", 4) != 0)
        return false;

    const auto chunkSize = juce::ByteOrder::bigEndianInt (bytes + 56);
    if (chunkSize > size - headerSize)
        return false;

    const auto xml = getXmlFromBinary (bytes + headerSize, (int) chunkSize);
    if (xml == nullptr || ! xml->hasTagName ("OB-Xf"))
        return false;

    // Versions are written as dates, so they compare as text.
    const bool oldUnison = xml->getStringAttribute ("ob-xf_version").compare ("2025-12-13") < 0;

    for (auto* p : params())
    {
        const auto& id = p->spec.id;
        auto v = (float) xml->getDoubleAttribute (id, p->spec.defaultValue);

        if (oldUnison && id == juce::String (PID::UnisonVoices) && xml->hasAttribute (id))
            v = std::round (v * (MAX_PANNINGS - 1)) / (float) (MAX_VOICES - 1);

        p->set (std::isfinite (v) ? v : p->spec.defaultValue);
    }

    loadExtra (*xml);
    return true;
}

//==============================================================================
// Pictures of the sound for the panel. These are idealised textbook responses, not
// measurements of the engine.

float ObxfModule::filterResponse (float x) const
{
    using C = std::complex<float>;
    const auto hz = 20.0f * std::pow (1000.0f, x);
    const auto cutoff = 440.0f * std::exp2 (param (PID::FilterCutoff).natural() / 12.0f);
    const C s (0.0f, hz / cutoff), one (1.0f, 0.0f);
    const auto res = param (PID::FilterResonance).get();
    const auto mode = param (PID::FilterMode).get();
    const auto pole = one + s;
    C h;

    if (param (PID::Filter4PoleMode).isOn())
    {
        const auto p2 = pole * pole, p3 = p2 * pole, p4 = p3 * pole;
        if (param (PID::Filter4PoleXpander).isOn())
        {
            switch (param (PID::FilterXpanderMode).choiceIndex())
            {
                case 0:  h = one / p4; break;
                case 1:  h = one / p3; break;
                case 2:  h = one / p2; break;
                case 3:  h = one / pole; break;
                case 4:  h = s * s * s / p3; break;
                case 5:  h = s * s / p2; break;
                case 6:  h = s / pole; break;
                case 7:  h = 4.0f * s * s / p4; break;
                case 8:  h = 2.0f * s / p2; break;
                case 9:  h = (one + s * s) / p2; break;
                case 10: h = (one - s) * (one - s) * (one - s) / p3; break;
                case 11: h = s * s / p3; break;
                case 12: h = s * s * s / p4; break;
                case 13: h = (one + s * s) / p3; break;
                default: h = (one - s) * (one - s) * (one - s) / p4; break;
            }
        }
        else
        {
            h = std::pow (pole, mode * 3.0f) / p4; // morphs from 4 poles to 1
        }
        h *= p4 / (p4 + 3.9f * res);
    }
    else
    {
        const auto den = s * s + 2.0f * juce::jmax (0.03f, 1.0f - res) * s + one;
        const auto lp = one / den, hp = s * s / den, bp = 2.0f * s / den;
        const auto middle = param (PID::Filter2PoleBPBlend).isOn() ? bp : lp + hp;
        h = mode < 0.5f ? lp + (middle - lp) * (mode * 2.0f) : middle + (hp - middle) * (mode * 2.0f - 1.0f);
    }

    const auto db = juce::Decibels::gainToDecibels (std::abs (h), -60.0f);
    return juce::jmap (juce::jlimit (-48.0f, 24.0f, db), -48.0f, 24.0f, 0.0f, 1.0f);
}

float ObxfModule::lfoShape (const juce::String& prefix, float x) const
{
    const auto cycles = x * 2.0f;
    const auto t = cycles - std::floor (cycles);
    const auto blend = [&] (const char* name) { return param (prefix + name).get() * 2.0f - 1.0f; };
    const auto width = 0.5f + 0.45f * param (prefix + "PW").get();
    const auto w1 = blend ("Wave1"), w2 = blend ("Wave2"), w3 = blend ("Wave3");

    const auto sine = std::sin (juce::MathConstants<float>::twoPi * t);
    const auto tri = 1.0f - 4.0f * std::abs (std::fmod (t + 0.25f, 1.0f) - 0.5f);
    const auto pulse = t < width ? 1.0f : -1.0f;
    const auto saw = 2.0f * t - 1.0f;

    static constexpr float random[] { 0.35f, -0.7f, 0.85f, -0.2f, 0.55f, -0.9f, 0.1f, 0.7f, -0.45f, 0.35f };
    const auto at = x * 8.0f;
    const auto i = juce::jmin (7, (int) at);
    const auto hold = random[i], glide = random[i] + (at - (float) i) * (random[i + 1] - random[i]);

    const auto y = (w1 < 0 ? sine * -w1 : tri * w1) + (w2 < 0 ? pulse * -w2 : saw * w2)
                 + (w3 < 0 ? hold * -w3 : glide * w3);
    return 0.5f + 0.42f * juce::jlimit (-1.15f, 1.15f, y);
}

std::vector<Page> ObxfModule::panel()
{
    Graph filter;
    filter.type = Graph::Type::curve;
    filter.curve = [this] (float x) { return filterResponse (x); };
    filter.dragX = PID::FilterCutoff;
    filter.dragY = PID::FilterResonance;
    filter.watched = { PID::FilterCutoff, PID::FilterResonance, PID::FilterMode, PID::Filter4PoleMode,
                       PID::Filter2PoleBPBlend, PID::Filter4PoleXpander, PID::FilterXpanderMode };

    const auto envelope = [] (juce::StringArray ids)
    {
        Graph g;
        g.type = Graph::Type::envelope;
        g.adsr = ids;
        g.watched = ids;
        return g;
    };

    const auto lfo = [this] (const juce::String& n)
    {
        const auto p = "LFO" + n;
        Graph g;
        g.type = Graph::Type::curve;
        g.bipolar = true;
        g.curve = [this, p] (float x) { return lfoShape (p, x); };
        g.watched = { p + "Wave1", p + "Wave2", p + "Wave3", p + "PW" };
        return g;
    };

    return {
        { "Sound",
          { { { "Oscillator 1", 2.0f,
                { { { PID::Osc1Pitch, "Pitch" }, { PID::Osc1Vol, "Level" } },
                  { { PID::Osc1SawWave, "Saw" }, { PID::Osc1PulseWave, "Pulse" } } } },
              { "Oscillator 2", 3.0f,
                { { { PID::Osc2Pitch, "Pitch" }, { PID::Osc2Detune, "Detune" }, { PID::Osc2Vol, "Level" } },
                  { { PID::Osc2SawWave, "Saw" }, { PID::Osc2PulseWave, "Pulse" }, { PID::Osc2Keytrack, "Key track" } } } },
              { "Shape", 4.0f,
                { { { PID::OscPW, "Width" }, { PID::Osc2PWOffset, "Osc 2 width" },
                    { PID::OscCrossmod, "Cross mod" }, { PID::OscBrightness, "Brightness" } },
                  { { PID::OscSync, "Hard sync" } } } },
              { "Noise & ring", 2.4f,
                { { { PID::NoiseVol, "Noise" }, { PID::RingModVol, "Ring mod" } },
                  { { PID::NoiseColor, "" } } } } },
            { { "Filter", 5.0f,
                { { { PID::FilterCutoff, "Cutoff" }, { PID::FilterResonance, "Resonance" },
                    { PID::FilterEnvAmount, "Envelope" }, { PID::FilterKeyTrack, "Key track" },
                    { PID::FilterMode, "Mode" } },
                  { { PID::Filter4PoleMode, "4-pole" }, { PID::Filter2PolePush, "Push" },
                    { PID::Filter2PoleBPBlend, "Band" }, { PID::Filter4PoleXpander, "Xpander" },
                    { PID::FilterXpanderMode, "" } } },
                filter },
              { "Filter envelope", 4.0f,
                { { { PID::FilterEnvAttack, "Attack" }, { PID::FilterEnvDecay, "Decay" },
                    { PID::FilterEnvSustain, "Sustain" }, { PID::FilterEnvRelease, "Release" },
                    { PID::VelToFilterEnv, "Velocity" } },
                  { { PID::FilterEnvInvert, "Invert" } } },
                envelope ({ PID::FilterEnvAttack, PID::FilterEnvDecay, PID::FilterEnvSustain, PID::FilterEnvRelease }) },
              { "Loudness envelope", 4.0f,
                { { { PID::AmpEnvAttack, "Attack" }, { PID::AmpEnvDecay, "Decay" },
                    { PID::AmpEnvSustain, "Sustain" }, { PID::AmpEnvRelease, "Release" },
                    { PID::VelToAmpEnv, "Velocity" } },
                  {} },
                envelope ({ PID::AmpEnvAttack, PID::AmpEnvDecay, PID::AmpEnvSustain, PID::AmpEnvRelease }) } } } },

        { "Movement",
          { { { "LFO 1 (shared)", 1.0f,
                { { { PID::LFO1Rate, "Rate" }, { PID::LFO1ModAmount1, "Pitch/filter" }, { PID::LFO1ModAmount2, "Width/level" },
                    { PID::LFO1Wave1, "Sine-tri" }, { PID::LFO1Wave2, "Pulse-saw" }, { PID::LFO1Wave3, "Random" },
                    { PID::LFO1PW, "Width" } },
                  { { PID::LFO1TempoSync, "Sync" }, { PID::LFO1ToOsc1Pitch, "Osc 1" }, { PID::LFO1ToOsc2Pitch, "Osc 2" },
                    { PID::LFO1ToFilterCutoff, "Filter" }, { PID::LFO1ToOsc1PW, "PW 1" }, { PID::LFO1ToOsc2PW, "PW 2" },
                    { PID::LFO1ToVolume, "Level" } } },
                lfo ("1") },
              { "LFO 2 (per voice)", 1.0f,
                { { { PID::LFO2Rate, "Rate" }, { PID::LFO2ModAmount1, "Pitch/filter" }, { PID::LFO2ModAmount2, "Width/level" },
                    { PID::LFO2Wave1, "Sine-tri" }, { PID::LFO2Wave2, "Pulse-saw" }, { PID::LFO2Wave3, "Random" },
                    { PID::LFO2PW, "Width" } },
                  { { PID::LFO2TempoSync, "Sync" }, { PID::LFO2ToOsc1Pitch, "Osc 1" }, { PID::LFO2ToOsc2Pitch, "Osc 2" },
                    { PID::LFO2ToFilterCutoff, "Filter" }, { PID::LFO2ToOsc1PW, "PW 1" }, { PID::LFO2ToOsc2PW, "PW 2" },
                    { PID::LFO2ToVolume, "Level" } } },
                lfo ("2") } },
            { { "Filter envelope to pitch", 1.0f,
                { { { PID::EnvToPitchAmount, "Amount" } },
                  { { PID::EnvToPitchBothOscs, "Both oscs" }, { PID::EnvToPitchInvert, "Invert" } } } },
              { "Filter envelope to width", 1.0f,
                { { { PID::EnvToPWAmount, "Amount" } },
                  { { PID::EnvToPWBothOscs, "Both oscs" }, { PID::EnvToPWInvert, "Invert" } } } },
              { "Envelope curves", 1.0f,
                { { { PID::FilterEnvAttackCurve, "Filter attack" }, { PID::AmpEnvAttackCurve, "Loud. attack" } }, {} } },
              { "Vibrato (mod wheel)", 1.0f,
                { { { PID::VibratoRate, "Rate" } }, { { PID::VibratoWave, "Square" } } } } } } },

        { "Voices",
          { { { "Unison", 2.0f,
                { { { PID::UnisonVoices, "Voices" }, { PID::UnisonDetune, "Detune" } }, { { PID::Unison, "Unison" } } } },
              { "Glide & bend", 3.0f,
                { { { PID::Portamento, "Glide" }, { PID::BendUpRange, "Bend up" }, { PID::BendDownRange, "Bend down" } },
                  { { PID::BendOsc2Only, "Osc 2 only" } } } },
              { "Playing", 4.0f,
                { { { PID::Polyphony, "Polyphony" } },
                  { { PID::NotePriority, "Priority" } },
                  { { PID::EnvLegatoMode, "Legato" } },
                  { { PID::VoiceReassign, "Reuse voices" }, { PID::HQMode, "High quality" } } } },
              { "Tuning & level", 3.0f,
                { { { PID::Transpose, "Transpose" }, { PID::Tune, "Fine tune" }, { PID::Volume, "Level" } }, {} } } },
            { { "Analog drift", 4.0f,
                { { { PID::FilterSlop, "Filter" }, { PID::EnvelopeSlop, "Envelopes" },
                    { PID::PortamentoSlop, "Glide" }, { PID::LevelSlop, "Level" } } } },
              { "Voice panning", 8.0f,
                { { { PID::PanVoice1, "1" }, { PID::PanVoice2, "2" }, { PID::PanVoice3, "3" }, { PID::PanVoice4, "4" },
                    { PID::PanVoice5, "5" }, { PID::PanVoice6, "6" }, { PID::PanVoice7, "7" }, { PID::PanVoice8, "8" } } } } } } }
    };
}

} // namespace ek
