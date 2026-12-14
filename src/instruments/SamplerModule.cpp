#include "SamplerModule.h"
#include "Samples.h"

namespace ek
{

struct SamplerModule::Engine
{
    struct Voice : SampleVoice
    {
        int note = 0, channel = 0, velocity = 0;
        bool held = false, pedalled = false;
        juce::uint32 age = 0;
    };

    static constexpr int polyphony = 64;
    std::array<Voice, polyphony + 16> voices; // the spares let a stolen voice fade out
    juce::SharedResourcePointer<SampleStore> store;
    const SampleBank* bank = nullptr; // as the audio thread last saw it
    std::array<bool, 17> pedal {};
    std::array<int, 128> turn {}; // how often each key has been played
    juce::uint32 clock = 0;
    float bend = 0.0f, modWheel = 0.0f;
    double rate = 48000.0, phase = 0.0;
    float lowL = 0.0f, lowR = 0.0f, split = 0.1f;
    juce::SmoothedValue<float> low, high, side, level, sway;

    /** Multiplier per sample that falls by 60 dB in this time. */
    float falling (float seconds) const { return SampleVoice::falling (seconds, rate); }

    void free (Voice& v) { v.free(); }
    void fade (Voice& v, float seconds) { v.fallBy = juce::jmin (v.fallBy, falling (seconds)); v.held = v.pedalled = false; }
    static bool leaving (const Voice& v) { return ! v.held && ! v.pedalled; }

    void start (const SampleZone& z, int note, int channel, int velocity, float db, float attackSeconds, float cents)
    {
        int sounding = 0;
        Voice *spare = nullptr, *oldest = nullptr;
        for (auto& v : voices)
        {
            if (v.zone == nullptr) { if (spare == nullptr) spare = &v; continue; }
            if (v.fallBy < stealFall) continue; // already on its way out
            ++sounding;
            // Voices whose key is up go before those still held
            if (oldest == nullptr || std::pair (! leaving (v), v.age) < std::pair (! leaving (*oldest), oldest->age)) oldest = &v;
        }
        if (sounding >= polyphony && oldest != nullptr) { fade (*oldest, 0.02f); }
        if (spare == nullptr) return;

        auto& v = *spare;
        v = {};
        v.begin (*store, z);
        v.step = z.rate / rate * std::exp2 (((note - z.root) * 100.0 + z.tune + cents) / 1200.0);
        v.gain = juce::Decibels::decibelsToGain (z.gain + db);
        v.riseBy = attackSeconds > 0.002f ? 1.0f / (float) (attackSeconds * rate) : 1.0f;
        v.rise = attackSeconds > 0.002f ? 0.0f : 1.0f;
        v.note = note; v.channel = channel; v.velocity = velocity;
        v.age = ++clock;
    }

    float stealFall = 0.0f;

    void render (Voice& v, float* l, float* r, int n) { v.render (l, r, n, std::exp2 (bend * 2.0 / 12.0), 1.0f, 1.0f, 1.0f, 1.0f); }
};

//==============================================================================
SamplerModule::SamplerModule()
    : Module ({ "sampler", "Sampler", "Recordings of real instruments", 0xff8fc7ff, true }), engine (std::make_unique<Engine>())
{
    dynamics = &add (Param::percent ("dynamics", "Dynamics", 0.5f));
    auto t = Param::linear ("tone", "Tone", -12.0f, 12.0f, 0.0f, "dB", 1);
    t.bipolar = true;
    tone = &add (t);
    width = &add (Param::linear ("width", "Stereo width", 0.0f, 150.0f, 100.0f, "%"));
    attack = &add (Param::logarithmic ("attack", "Attack", 1.0f, 3000.0f, 1.0f, "ms"));
    release = &add (Param::logarithmic ("release", "Release", 50.0f, 8000.0f, 600.0f, "ms"));
    keyNoise = &add (Param::percent ("keyNoise", "Key noise", 0.5f));
    auto c = Param::linear ("tune", "Fine tune", -50.0f, 50.0f, 0.0f, "ct");
    c.bipolar = true;
    tune = &add (c);
    depth = &add (Param::percent ("tremDepth", "Tremolo depth", 0.0f));
    speed = &add (Param::logarithmic ("tremSpeed", "Tremolo speed", 0.5f, 12.0f, 4.5f, "Hz"));
    volume = &add (Param::linear ("volume", "Volume", -24.0f, 12.0f, 0.0f, "dB", 1));
}

SamplerModule::~SamplerModule() { for (auto& v : engine->voices) engine->free (v); }

void SamplerModule::setBank (const juce::String& id)
{
    wanted = id.isEmpty() ? nullptr : engine->store->get (id);
}

juce::String SamplerModule::status() const
{
    const auto* b = wanted.load();
    if (b == nullptr || b->state() == SampleBank::State::ready) return {};
    return b->state() == SampleBank::State::loading ? "Loading..." : "The recordings for this sound aren't installed";
}

Module::Remedy SamplerModule::remedy() const
{
    const auto* b = wanted.load();
    return b != nullptr && b->state() == SampleBank::State::missing ? Remedy::getSamples : Remedy::none;
}

juce::String SamplerModule::madeBy() const
{
    const auto* b = wanted.load();
    return b != nullptr && b->state() == SampleBank::State::ready ? b->madeBy() : juce::String();
}

void SamplerModule::saveExtra (juce::XmlElement& xml) const
{
    if (const auto* b = wanted.load()) xml.setAttribute ("bank", b->id);
}

void SamplerModule::loadExtra (const juce::XmlElement& xml) { setBank (xml.getStringAttribute ("bank")); }

float SamplerModule::loudnessAt (float velocity) const { return (dynamics->get() - 0.5f) * 48.0f * (velocity - 1.0f); }

void SamplerModule::reset()
{
    for (auto& v : engine->voices) engine->free (v);
    engine->pedal.fill (false);
}

void SamplerModule::prepareToPlay (double sampleRate, int)
{
    auto& e = *engine;
    reset();
    e.rate = sampleRate;
    e.stealFall = e.falling (0.025f);
    e.split = 1.0f - (float) std::exp (-juce::MathConstants<double>::twoPi * 900.0 / sampleRate);
    e.lowL = e.lowR = 0.0f;
    for (auto* s : { &e.low, &e.high, &e.side, &e.level, &e.sway }) s->reset (sampleRate, 0.02);
    e.low.setCurrentAndTargetValue (1.0f);
    e.high.setCurrentAndTargetValue (1.0f);
    e.side.setCurrentAndTargetValue (1.0f);
    e.level.setCurrentAndTargetValue (1.0f);
}

void SamplerModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    auto& e = *engine;
    const auto total = buffer.getNumSamples();
    buffer.clear();
    auto* l = buffer.getWritePointer (0);
    auto* r = buffer.getWritePointer (1);

    if (const auto* b = wanted.load(); b != e.bank)
    {
        for (auto& v : e.voices) if (v.zone != nullptr) e.fade (v, 0.05f);
        e.bank = b;
    }
    const auto ready = e.bank != nullptr && e.bank->state() == SampleBank::State::ready;
    const auto releaseSeconds = release->natural() * 0.001f;

    const auto letGo = [&] (Engine::Voice& v)
    {
        v.held = v.pedalled = false;
        v.fallBy = juce::jmin (v.fallBy, e.falling (v.zone->undamped ? juce::jmax (6.0f, releaseSeconds) : releaseSeconds));
        if (! ready || keyNoise->get() <= 0.0f) return;
        // Quieter the longer the note has been dying away, as the strings have less to stop
        const auto seconds = (float) (v.pos / v.zone->rate);
        if (const auto* z = e.bank->find (v.note, v.velocity, true))
            e.start (*z, v.note, 0, v.velocity,
                     juce::Decibels::gainToDecibels (keyNoise->get() * 2.0f) - 2.0f * seconds - 20.0f * (1.0f - (float) v.velocity / 127.0f), 0.0f, 0.0f);
    };

    const auto handle = [&] (const juce::MidiMessage& m)
    {
        const auto ch = juce::jlimit (0, 16, m.getChannel());
        if (m.isNoteOn())
        {
            for (auto& v : e.voices) // striking a string again ends what it was playing
                if (v.zone != nullptr && v.channel == ch && v.note == m.getNoteNumber() && ! v.zone->onRelease) e.fade (v, 0.35f);
            if (! ready) return;
            const auto velocity = juce::jlimit (1, 127, (int) m.getVelocity());
            if (const auto* z = e.bank->find (m.getNoteNumber(), velocity, false, e.turn[(size_t) m.getNoteNumber()]++ & 0xffff))
            {
                // Recordings that are louder the harder the key was struck only need the steps
                // between one and the next evened out
                const auto within = z->touch ? 30.0f * std::log10 ((float) velocity / 127.0f)
                                             : 0.2f * ((float) velocity - 0.5f * (float) (z->soft + z->hard));
                const auto before = e.clock;
                e.start (*z, m.getNoteNumber(), ch, velocity, loudnessAt ((float) velocity / 127.0f) + within, attack->natural() * 0.001f, tune->natural());
                if (e.clock != before)
                    for (auto& v : e.voices) if (v.zone != nullptr && v.age == e.clock) v.held = true;
            }
        }
        else if (m.isNoteOff())
        {
            for (size_t i = 0; i < e.voices.size(); ++i)
            {
                auto& v = e.voices[i];
                if (v.zone == nullptr || ! v.held || v.channel != ch || v.note != m.getNoteNumber()) continue;
                if (e.pedal[(size_t) ch]) { v.held = false; v.pedalled = true; }
                else letGo (v);
            }
        }
        else if (m.isControllerOfType (64))
        {
            const auto down = m.getControllerValue() >= 64;
            e.pedal[(size_t) ch] = down;
            if (! down) for (auto& v : e.voices) if (v.zone != nullptr && v.pedalled && v.channel == ch) letGo (v);
        }
        else if (m.isControllerOfType (1)) e.modWheel = (float) m.getControllerValue() / 127.0f;
        else if (m.isPitchWheel())         e.bend = (float) (m.getPitchWheelValue() - 8192) / 8192.0f;
        else if (m.isAllSoundOff() || m.isAllNotesOff())
        {
            e.pedal.fill (false);
            for (auto& v : e.voices)
                if (v.zone != nullptr) e.fade (v, m.isAllSoundOff() ? 0.02f : releaseSeconds);
        }
    };

    const auto render = [&] (int from, int to)
    {
        if (to > from) for (auto& v : e.voices) if (v.zone != nullptr) e.render (v, l + from, r + from, to - from);
    };

    int pos = 0;
    for (const auto event : midi)
    {
        const auto at = juce::jlimit (pos, total, event.samplePosition);
        render (pos, at);
        pos = at;
        handle (event.getMessage());
    }
    render (pos, total);

    e.low.setTargetValue (juce::Decibels::decibelsToGain (-0.5f * tone->natural()));
    e.high.setTargetValue (juce::Decibels::decibelsToGain (0.5f * tone->natural()));
    e.side.setTargetValue (width->natural() * 0.01f);
    e.level.setTargetValue (juce::Decibels::decibelsToGain (volume->natural()));
    e.sway.setTargetValue (juce::jmin (1.0f, depth->get() + e.modWheel));
    const auto turn = juce::MathConstants<double>::twoPi * speed->natural() / e.rate;

    for (int i = 0; i < total; ++i)
    {
        e.lowL += e.split * (l[i] - e.lowL);
        e.lowR += e.split * (r[i] - e.lowR);
        const auto gl = e.low.getNextValue(), gh = e.high.getNextValue(), g = e.level.getNextValue();
        const auto x = gl * e.lowL + gh * (l[i] - e.lowL), y = gl * e.lowR + gh * (r[i] - e.lowR);
        const auto mid = 0.5f * (x + y), side = 0.5f * (x - y) * e.side.getNextValue();
        const auto sway = 0.5f * e.sway.getNextValue(), s = sway > 0.0f ? (float) std::sin (e.phase) : 0.0f;
        l[i] = g * (mid + side) * (1.0f - sway + sway * s); // from one side to the other
        r[i] = g * (mid - side) * (1.0f - sway - sway * s);
        e.phase += turn;
    }
    e.phase = std::fmod (e.phase, juce::MathConstants<double>::twoPi);

    int count = 0;
    for (const auto& v : e.voices) count += v.zone != nullptr;
    playing.store (count, std::memory_order_relaxed);
}

//==============================================================================
std::vector<Page> SamplerModule::panel()
{
    Graph touch;
    touch.type = Graph::Type::curve;
    touch.curve = [this] (float x) { return juce::jlimit (0.0f, 1.0f, 1.0f + (36.0f * (x - 1.0f) + loudnessAt (x)) / 60.0f); };
    touch.dragY = "dynamics";
    touch.watched = { "dynamics" };

    Graph colour;
    colour.type = Graph::Type::curve;
    colour.bipolar = true;
    colour.curve = [this] (float x)
    {
        const auto f = 20.0f * std::pow (1000.0f, x) / 900.0f, t = tone->natural() * 0.5f;
        const auto a = juce::Decibels::decibelsToGain (-t), b = juce::Decibels::decibelsToGain (t);
        return 0.5f + juce::Decibels::gainToDecibels (std::sqrt ((a * a + b * b * f * f) / (1.0f + f * f))) / 24.0f;
    };
    colour.dragY = "tone";
    colour.watched = { "tone" };

    Graph sway;
    sway.type = Graph::Type::curve;
    sway.bipolar = true;
    sway.curve = [this] (float x) { return 0.5f + 0.45f * depth->get() * std::sin (juce::MathConstants<float>::twoPi * speed->natural() * x); };
    sway.dragX = "tremSpeed";
    sway.dragY = "tremDepth";
    sway.watched = { "tremSpeed", "tremDepth" };

    return { { "Sound",
               { { { "Touch", 1.0f, { { { "dynamics", "Dynamics" } } }, touch },
                   { "Tone", 1.3f, { { { "tone", "Tone" }, { "width", "Width" } } }, colour },
                   { "Tremolo", 1.3f, { { { "tremSpeed", "Speed" }, { "tremDepth", "Depth" } } }, sway } },
                 { { "Note", 3.0f, { { { "attack", "Attack" }, { "release", "Release" }, { "keyNoise", "Key noise" } } } },
                   { "Output", 2.0f, { { { "tune", "Fine tune" }, { "volume", "Volume" } } } } } } } };
}

} // namespace ek
