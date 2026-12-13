#include "FmModule.h"

#include "msfa/dx7note.h"
#include "msfa/controllers.h"
#include "msfa/exp2.h"
#include "msfa/freqlut.h"
#include "msfa/lfo.h"
#include "msfa/pitchenv.h"
#include "msfa/porta.h"
#include "msfa/sin.h"

namespace ek
{

namespace
{
/** The engine's tables depend on the sample rate and are shared by every instance. */
void prepareTables (double sampleRate)
{
    static std::mutex lock;
    static double current = 0.0;
    const std::lock_guard<std::mutex> guard (lock);
    if (current == sampleRate) return; // others may be playing from them right now
    if (current == 0.0) { msfa::Exp2::init(); msfa::Tanh::init(); msfa::Sin::init(); }
    current = sampleRate;
    msfa::Freqlut::init (sampleRate);
    msfa::Lfo::init (sampleRate);
    msfa::PitchEnv::init (sampleRate);
    msfa::Env::init_sr (sampleRate);
    msfa::Porta::init_sr (sampleRate);
}

/** How operators are wired: who drives whom, worked out from the same table the engine uses. */
struct Wiring
{
    std::array<std::vector<int>, 7> drivenBy; // index: operator number 1 to 6
    std::array<bool, 7> heard {};
    int feedback = 0;
};

Wiring wiringOf (int algorithm)
{
    struct Table : msfa::FmCore { static int flags (int a, int op) { return algorithms[a].ops[op]; } };
    Wiring w;
    std::array<std::vector<int>, 3> bus;
    for (int i = 0; i < 6; ++i) // operator 6 first
    {
        const auto number = 6 - i, f = Table::flags (algorithm, i), in = (f >> 4) & 3, out = f & 3;
        if (in > 0) w.drivenBy[(size_t) number] = bus[(size_t) in];
        if ((f & msfa::FB_IN) != 0) w.feedback = number;
        if (out == 0) { w.heard[(size_t) number] = true; continue; }
        if ((f & msfa::OUT_BUS_ADD) == 0) bus[(size_t) out].clear();
        bus[(size_t) out].push_back (number);
    }
    return w;
}

const char* const operatorIds[] { "r1", "r2", "r3", "r4", "l1", "l2", "l3", "l4", "break", "left", "right", "leftCurve", "rightCurve",
                                  "rateScale", "ampMod", "velocity", "level", "fixed", "coarse", "fine", "detune" };
const char* const operatorNames[] { "Rate 1", "Rate 2", "Rate 3", "Rate 4", "Level 1", "Level 2", "Level 3", "Level 4", "Break point",
                                    "Left depth", "Right depth", "Left curve", "Right curve", "Rate scaling", "LFO to level", "Velocity",
                                    "Output level", "Fixed frequency", "Coarse", "Fine", "Detune" };
const char* const commonIds[] { "pr1", "pr2", "pr3", "pr4", "pl1", "pl2", "pl3", "pl4", "algorithm", "feedback", "keySync", "lfoSpeed",
                                "lfoDelay", "lfoPitch", "lfoLevel", "lfoSync", "lfoWave", "pitchSens", "transpose" };
const char* const commonNames[] { "Pitch rate 1", "Pitch rate 2", "Pitch rate 3", "Pitch rate 4", "Pitch level 1", "Pitch level 2",
                                  "Pitch level 3", "Pitch level 4", "Algorithm", "Feedback", "Key sync", "LFO speed", "LFO delay", "LFO to pitch",
                                  "LFO to level", "LFO key sync", "LFO wave", "Pitch sensitivity", "Transpose" };
}

struct FmModule::Engine
{
    struct Voice
    {
        std::unique_ptr<msfa::Dx7Note> note;
        int key = -1, velocity = 0, channel = 1;
        bool live = false, held = false, pedalled = false;
        juce::uint32 age = 0;
    };

    std::array<Voice, 32> voices;
    msfa::FmCore core;
    msfa::Controllers controllers;
    msfa::Lfo lfo;
    MTSClient* tuning = MTS_RegisterClient();
    std::array<juce::uint8, 156> raw {};
    std::array<bool, 17> pedal {};
    juce::uint32 clock = 0;

    // The engine works in steps of 64 samples. What a block didn't need waits here.
    std::array<float, msfa::N> ready {};
    int waiting = 0;
    juce::SmoothedValue<float> level { 1.0f };

    Engine()
    {
        const auto standard = std::make_shared<msfa::TuningState>();
        for (auto& v : voices) v.note = std::make_unique<msfa::Dx7Note> (standard, tuning);
        auto& c = controllers;
        c.core = &core;
        c.pitch_range_up = c.pitch_range_dn = 2;
        c.pitch_step = 0;
        c.masterTune = 0;
        c.mpeEnabled = false;
        c.portamento_enable_cc = c.portamento_gliss_cc = false;
        c.portamento_cc = 0;
        c.wheel.range = 60;
        c.wheel.pitch = true;
        centre();
    }
    ~Engine() { MTS_DeregisterClient (tuning); }

    void centre()
    {
        controllers.pitch_cc = 0x2000;
        controllers.modwheel_cc = controllers.aftertouch_cc = controllers.breath_cc = controllers.foot_cc = 0;
        controllers.refresh();
    }

    void silence()
    {
        for (auto& v : voices) { v.live = v.held = v.pedalled = false; v.note->oscSync(); }
        pedal.fill (false);
        waiting = 0;
    }

    void start (int key, int channel, int velocity)
    {
        bool any = false;
        Voice* best = nullptr;
        const auto worth = [] (const Voice& v) { return ! v.live ? 2 : ! v.held && ! v.pedalled ? 1 : 0; };
        for (auto& v : voices)
        {
            any |= v.live && v.held;
            if (v.live && v.channel == channel && v.key == key && v.held) release (v); // struck again
            if (best == nullptr || worth (v) > worth (*best) || (worth (v) == worth (*best) && v.age < best->age)) best = &v;
        }
        if (! any) lfo.keydown();

        auto& v = *best;
        const auto wasLive = v.live;
        v.key = key; v.channel = channel; v.age = ++clock;
        v.velocity = juce::jmax (1, juce::roundToInt ((float) velocity * 100.0f / 127.0f)); // a DX7's keys send up to about 100
        v.live = v.held = true;
        v.pedalled = false;
        v.note->init (raw.data(), transposed (key), v.velocity, channel, &controllers);
        if (raw[136] != 0 && ! wasLive) v.note->oscSync();
    }

    int transposed (int key) const { return juce::jlimit (0, 127, key + raw[144] - 24); }
    void release (Voice& v) { v.held = v.pedalled = false; v.note->keyup(); }

    void handle (const juce::MidiMessage& m)
    {
        const auto ch = juce::jlimit (1, 16, m.getChannel());
        if (m.isNoteOn()) start (m.getNoteNumber(), ch, m.getVelocity());
        else if (m.isNoteOff())
        {
            for (auto& v : voices)
                if (v.live && v.held && v.channel == ch && v.key == m.getNoteNumber())
                {
                    if (pedal[(size_t) ch]) { v.held = false; v.pedalled = true; }
                    else release (v);
                }
        }
        else if (m.isControllerOfType (64))
        {
            pedal[(size_t) ch] = m.getControllerValue() >= 64;
            if (! pedal[(size_t) ch]) for (auto& v : voices) if (v.live && v.pedalled && v.channel == ch) release (v);
        }
        else if (m.isControllerOfType (1)) { controllers.modwheel_cc = m.getControllerValue(); controllers.refresh(); }
        else if (m.isPitchWheel())         controllers.pitch_cc = m.getPitchWheelValue();
        else if (m.isAllSoundOff())        silence();
        else if (m.isAllNotesOff())
        {
            pedal.fill (false);
            for (auto& v : voices) if (v.live) release (v);
        }
    }

    void update (const std::array<juce::uint8, 156>& wanted)
    {
        if (wanted == raw) return;
        const auto lfoChanged = ! std::equal (wanted.begin() + 137, wanted.begin() + 143, raw.begin() + 137);
        raw = wanted;
        if (lfoChanged) lfo.reset (raw.data() + 137);
        for (auto& v : voices) if (v.live) v.note->update (raw.data(), transposed (v.key), v.velocity, v.channel);
    }

    void renderStep()
    {
        ready.fill (0.0f);
        const auto lfoValue = lfo.getsample(), lfoDelay = lfo.getdelay();
        const auto retune = MTS_HasMaster (tuning);
        for (auto& v : voices)
        {
            if (! v.live) continue;
            if (retune) v.note->updateBasePitches();
            msfa::AlignedBuf<int32_t, msfa::N> out;
            std::fill_n (out.get(), msfa::N, 0);
            v.note->compute (out.get(), lfoValue, lfoDelay, &controllers);
            for (size_t i = 0; i < ready.size(); ++i) ready[i] += (float) out.get()[i] * (1.0f / (float) (1 << 28));
            if (! v.held && ! v.pedalled && ! v.note->isPlaying()) v.live = false;
        }
    }
};

//==============================================================================
FmModule::FmModule()
    : Module ({ "fm", "FM Digital", "DX7-style synth", 0xffb79bff, true }), engine (std::make_unique<Engine>())
{
    bright = &add (Param::linear ("bright", "Brightness", -24.0f, 24.0f, 0.0f, {}));
    attack = &add (Param::linear ("attack", "Attack", 0.0f, 70.0f, 0.0f, {}));
    release = &add (Param::linear ("release", "Release", -40.0f, 40.0f, 0.0f, {}));
    volume = &add (Param::linear ("volume", "Volume", -24.0f, 12.0f, 0.0f, "dB", 1));

    const DxVoice init;
    const auto addValue = [&] (int index, juce::String id, juce::String name)
    {
        const auto limit = DxVoice::limitOf (index);
        Param::Spec s;
        s.id = std::move (id);
        s.name = std::move (name);
        s.defaultValue = (float) init.data[(size_t) index] / (float) limit;
        s.steps = limit + 1;
        s.kind = limit == 1 ? Param::Kind::toggle : Param::Kind::continuous;
        s.toNatural = [limit] (float n) { return std::round (n * (float) limit); };
        s.toText = [limit, f = s.toNatural] (float n) { return limit == 1 ? juce::String (f (n) > 0.5f ? "On" : "Off") : juce::String ((int) f (n)); };

        const auto within = index < 126 ? index % DxVoice::operatorSize : -1;
        const auto show = [&s] (auto text) { s.toText = [text, f = s.toNatural] (float n) -> juce::String { return text ((int) f (n)); }; };
        const auto shifted = [&] (int by) { s.bipolar = true; show ([by] (int v) { return (v > by ? "+" : "") + juce::String (v - by); }); };
        if (within == 11 || within == 12)
        {
            s.kind = Param::Kind::choice;
            show ([] (int v) { return juce::StringArray { "-Lin", "-Exp", "+Exp", "+Lin" }[v]; });
        }
        if (within == 8)  show ([] (int v) { return juce::MidiMessage::getMidiNoteName (juce::jlimit (0, 127, v + 21), true, true, 4); });
        if (within == 20) shifted (7);
        if (index == 144) shifted (24);
        if (index >= 130 && index <= 133) shifted (50);
        if (index == 134) show ([] (int v) { return juce::String (v + 1); });
        if (index == 142)
        {
            s.kind = Param::Kind::choice;
            show ([] (int v) { return juce::StringArray { "Triangle", "Saw down", "Saw up", "Square", "Sine", "Random" }[v]; });
        }
        if (within == 18 || within == 19) // both show the frequency they add up to
        {
            const auto at = index - within;
            s.toText = [this, at, within, limit] (float n)
            {
                const auto v = (int) std::round (n * (float) limit);
                const auto coarse = within == 18 ? v : (int) values[(size_t) at + 18]->natural();
                const auto fine = within == 19 ? v : values[(size_t) at + 19] == nullptr ? 0 : (int) values[(size_t) at + 19]->natural();
                if (values[(size_t) at + 17]->isOn()) return juce::String (std::pow (10.0, (coarse & 3) + fine * 0.01), 1) + " Hz";
                return juce::String ((coarse == 0 ? 0.5 : coarse) * (1.0 + fine * 0.01), 2) + "x";
            };
        }
        values[(size_t) index] = &add (std::move (s));
    };

    for (int n = 1; n <= 6; ++n)
    {
        const auto prefix = "op" + juce::String (n);
        on[(size_t) n - 1] = &add (Param::toggle (prefix + "on", "Operator " + juce::String (n), true));
        for (int i = 0; i < DxVoice::operatorSize; ++i)
            addValue (DxVoice::operatorAt (n) + i, prefix + operatorIds[i], "Op " + juce::String (n) + " " + operatorNames[i]);
    }
    for (int i = 126; i < 145; ++i) addValue (i, commonIds[i - 126], commonNames[i - 126]);
}

FmModule::~FmModule() = default;

void FmModule::load (const DxVoice& v, float volumeInDb)
{
    for (auto* p : { bright, attack, release, volume }) p->reset();
    volume->set ((volumeInDb + 24.0f) / 36.0f);
    for (auto* p : on) p->reset();
    for (int i = 0; i < 145; ++i) values[(size_t) i]->set ((float) v.data[(size_t) i] / (float) DxVoice::limitOf (i));
}

DxVoice FmModule::voice() const
{
    DxVoice v;
    for (size_t i = 0; i < 145; ++i) v.data[i] = (juce::uint8) values[i]->natural();
    return v;
}

void FmModule::fillRaw (juce::uint8* to) const
{
    for (size_t i = 0; i < 145; ++i) to[i] = (juce::uint8) values[i]->natural();
    std::fill (to + 145, to + 156, (juce::uint8) 0);

    const auto shift = [to] (int index, float by) { to[index] = (juce::uint8) juce::jlimit (0, 99, juce::roundToInt ((float) to[index] + by)); };
    for (int n = 1; n <= 6; ++n)
    {
        const auto at = DxVoice::operatorAt (n);
        if (on[(size_t) n - 1]->isOn()) to[155] |= (juce::uint8) (1 << (6 - n));
        const auto heard = msfa::FmCore::isCarrier (to[134], 6 - n);
        if (! heard && to[at + 16] > 0) shift (at + 16, bright->natural());
        shift (at, -attack->natural());
        shift (at + 3, -release->natural());
    }
}

void FmModule::prepareToPlay (double sampleRate, int)
{
    prepareTables (sampleRate);
    auto& e = *engine;
    e.silence();
    e.centre();
    fillRaw (e.raw.data());
    e.lfo.reset (e.raw.data() + 137);
    e.lfo.keydown();
    e.level.reset (sampleRate, 0.02);
    e.level.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (volume->natural()));
}

void FmModule::reset() { engine->silence(); }

void FmModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    auto& e = *engine;
    std::array<juce::uint8, 156> wanted;
    fillRaw (wanted.data());
    e.update (wanted);
    e.level.setTargetValue (juce::Decibels::decibelsToGain (volume->natural()));

    const auto total = buffer.getNumSamples();
    auto* out = buffer.getWritePointer (0);
    auto event = midi.cbegin();
    for (int i = 0; i < total;)
    {
        if (e.waiting == 0)
        {
            for (; event != midi.cend() && (*event).samplePosition <= i; ++event) e.handle ((*event).getMessage());
            e.renderStep();
            e.waiting = msfa::N;
        }
        const auto n = juce::jmin (e.waiting, total - i);
        for (int k = 0; k < n; ++k) out[i + k] = e.ready[(size_t) (msfa::N - e.waiting + k)] * e.level.getNextValue();
        e.waiting -= n;
        i += n;
    }
    for (; event != midi.cend(); ++event) e.handle ((*event).getMessage()); // heard from the next step on
    buffer.copyFrom (1, 0, buffer, 0, 0, total);
}

//==============================================================================
/** Two cycles of the sound once it has settled, worked out in the plainest way. */
float FmModule::waveAt (float x) const
{
    std::array<juce::uint8, 156> raw;
    fillRaw (raw.data());
    const auto w = wiringOf (raw[134]);
    std::array<float, 7> out {};
    float sum = 0.0f;
    int heard = 0;
    for (int n = 6; n >= 1; --n)
    {
        const auto* o = raw.data() + DxVoice::operatorAt (n);
        if ((raw[155] & (1 << (6 - n))) == 0 || o[16] == 0) continue;
        const auto ratio = o[17] != 0 ? 1.0f : (o[18] == 0 ? 0.5f : (float) o[18]) * (1.0f + (float) o[19] * 0.01f);
        const auto top = (float) juce::jmax (o[4], o[5], o[6]);
        const auto db = 0.75f * ((float) o[16] - 99.0f + top - 99.0f);
        float phase = juce::MathConstants<float>::twoPi * 2.0f * x * ratio;
        for (const auto m : w.drivenBy[(size_t) n]) phase += 12.0f * out[(size_t) m];
        out[(size_t) n] = std::sin (phase) * juce::Decibels::decibelsToGain (db);
        if (w.heard[(size_t) n]) { sum += out[(size_t) n]; ++heard; }
    }
    return 0.5f + 0.45f * juce::jlimit (-1.0f, 1.0f, sum / (float) juce::jmax (1, heard) * 1.4f);
}

/** The four rates and levels as a line: three stages with the key down, then one after. */
float FmModule::envelopeAt (const juce::String& prefix, float x) const
{
    const auto get = [&] (const char* id, int i) { return param (prefix + id + juce::String (i)).natural(); };
    const auto pitch = prefix == "p";
    float from = get ("l", 4), start = 0.0f;
    for (int i = 1; i <= 4; ++i)
    {
        if (i == 4) // held at level 3 until the key comes up
        {
            if (x < juce::jmax (start, 0.74f)) return from / 99.0f;
            start = juce::jmax (start, 0.74f);
        }
        const auto to = get ("l", i);
        const auto length = 0.01f + 0.23f * std::pow (1.0f - get ("r", i) / 99.0f, pitch ? 1.0f : 1.3f);
        if (x < start + length) return (from + (to - from) * (x - start) / length) / 99.0f;
        start += length;
        from = to;
    }
    return from / 99.0f;
}

void FmModule::drawAlgorithm (juce::Graphics& g, juce::Rectangle<float> area) const
{
    const auto w = wiringOf ((int) param ("algorithm").natural());

    // Each operator stands above the first one it drives. Widths are counted in boxes.
    std::array<std::vector<int>, 7> above;
    std::array<bool, 7> placed {};
    std::array<juce::Point<float>, 7> at {};
    float depth = 0.0f, across = 0.0f;
    for (int n = 1; n <= 6; ++n)
        for (const auto m : w.drivenBy[(size_t) n])
            if (! placed[(size_t) m]) { placed[(size_t) m] = true; above[(size_t) n].push_back (m); }

    const std::function<float (int, float, float)> place = [&] (int n, float x, float y)
    {
        depth = juce::jmax (depth, y);
        auto width = 0.0f;
        for (const auto m : above[(size_t) n]) width += place (m, x + width, y + 1.0f);
        width = juce::jmax (1.0f, width);
        at[(size_t) n] = { x + width * 0.5f, y };
        return width;
    };
    for (int n = 1; n <= 6; ++n)
        if (w.heard[(size_t) n]) across += place (n, across, 0.0f);
    for (int n = 1; n <= 6; ++n) // drives several: stand in their middle
    {
        float x = 0.0f;
        int count = 0;
        for (int t = 1; t <= 6; ++t)
            for (const auto m : w.drivenBy[(size_t) t]) if (m == n) { x += at[(size_t) t].x; ++count; }
        if (count > 1) at[(size_t) n].x = x / (float) count;
    }

    const auto cell = juce::jmin (area.getWidth() / (across + 0.5f), area.getHeight() / (depth + 1.4f), 58.0f);
    const auto size = cell * 0.62f;
    const auto centre = [&] (int n)
    {
        return juce::Point<float> (area.getCentreX() + (at[(size_t) n].x - across * 0.5f) * cell,
                                   area.getCentreY() + (depth * 0.5f - at[(size_t) n].y) * cell);
    };

    const auto accent = juce::Colour (info.accent);
    g.setColour (accent.withAlpha (0.6f));
    for (int n = 1; n <= 6; ++n)
        for (const auto m : w.drivenBy[(size_t) n]) g.drawLine ({ centre (m), centre (n) }, 1.8f);
    if (w.feedback > 0)
    {
        const auto c = centre (w.feedback);
        const auto s = size * 0.5f, o = size * 0.28f;
        juce::Path p;
        p.startNewSubPath (c.x, c.y - s);
        p.lineTo (c.x, c.y - s - o);
        p.lineTo (c.x + s + o, c.y - s - o);
        p.lineTo (c.x + s + o, c.y);
        p.lineTo (c.x + s, c.y);
        g.strokePath (p, juce::PathStrokeType (1.8f));
    }
    g.setFont (juce::FontOptions (size * 0.62f, juce::Font::bold));
    for (int n = 1; n <= 6; ++n)
    {
        const auto box = juce::Rectangle<float> (size, size).withCentre (centre (n));
        const auto active = on[(size_t) n - 1]->isOn() && param ("op" + juce::String (n) + "level").get() > 0.0f;
        g.setColour (w.heard[(size_t) n] ? accent.withAlpha (active ? 1.0f : 0.3f) : juce::Colour (0xff1d3039));
        g.fillRoundedRectangle (box, 4.0f);
        g.setColour (accent.withAlpha (active ? 1.0f : 0.3f));
        g.drawRoundedRectangle (box, 4.0f, 1.5f);
        g.setColour (w.heard[(size_t) n] ? juce::Colour (0xff0e171c) : juce::Colours::white.withAlpha (active ? 0.9f : 0.35f));
        g.drawText (juce::String (n), box, juce::Justification::centred);
    }
}

std::vector<Page> FmModule::panel()
{
    Graph algorithm;
    algorithm.type = Graph::Type::picture;
    algorithm.picture = [this] (juce::Graphics& g, juce::Rectangle<float> r) { drawAlgorithm (g, r); };
    algorithm.dragX = "algorithm";
    algorithm.watched = { "algorithm" };

    Graph wave;
    wave.type = Graph::Type::curve;
    wave.bipolar = true;
    wave.curve = [this] (float x) { return waveAt (x); };
    wave.dragY = "bright";
    wave.watched = { "algorithm", "bright" };

    std::vector<Page> pages;
    for (int n = 1; n <= 6; ++n)
    {
        const auto p = "op" + juce::String (n);
        algorithm.watched.addArray ({ p + "on", p + "level" });
        wave.watched.addArray ({ p + "on", p + "level", p + "coarse", p + "fine" });

        Graph envelope;
        envelope.type = Graph::Type::curve;
        envelope.curve = [this, p] (float x) { return envelopeAt (p, x); };
        for (const auto* id : { "r1", "r2", "r3", "r4", "l1", "l2", "l3", "l4" }) envelope.watched.add (p + id);

        pages.push_back ({ "Op " + juce::String (n),
            { { { "Frequency", 3.0f, { { { p + "coarse", "Coarse" }, { p + "fine", "Fine" }, { p + "detune", "Detune" } }, { { p + "fixed", "Fixed" } } } },
                { "Level", 3.0f, { { { p + "level", "Level" }, { p + "velocity", "Velocity" }, { p + "ampMod", "LFO" } }, { { p + "on", "On" } } } },
                { "Across the keyboard", 4.4f,
                  { { { p + "break", "Break point" }, { p + "left", "Left" }, { p + "right", "Right" }, { p + "rateScale", "Faster up" } },
                    { { p + "leftCurve", "" }, { p + "rightCurve", "" } } } } },
              { { "Envelope", 1.0f,
                  { { { p + "r1", "Rate 1" }, { p + "l1", "Level 1" }, { p + "r2", "Rate 2" }, { p + "l2", "Level 2" },
                      { p + "r3", "Rate 3" }, { p + "l3", "Level 3" }, { p + "r4", "Release" }, { p + "l4", "Level 4" } } },
                  envelope } } } });
    }

    Graph pitch;
    pitch.type = Graph::Type::curve;
    pitch.bipolar = true;
    pitch.curve = [this] (float x) { return envelopeAt ("p", x); };
    for (const auto* id : { "pr1", "pr2", "pr3", "pr4", "pl1", "pl2", "pl3", "pl4" }) pitch.watched.add (id);

    pages.insert (pages.begin(), { "Sound",
        { { { "Algorithm", 1.0f, { { { "algorithm", "Algorithm" }, { "feedback", "Feedback" } } }, algorithm },
            { "Character", 1.0f, { { { "bright", "Brightness" }, { "attack", "Slower attack" }, { "release", "Release" } } }, wave } },
          { { "Output", 1.0f, { { { "transpose", "Transpose" }, { "volume", "Volume" } } } } } } });
    pages.push_back ({ "LFO",
        { { { "LFO", 1.0f,
              { { { "lfoSpeed", "Speed" }, { "lfoDelay", "Delay" }, { "lfoPitch", "To pitch" }, { "lfoLevel", "To level" }, { "pitchSens", "Pitch range" } },
                { { "lfoWave", "" }, { "lfoSync", "Restart with key" }, { "keySync", "Sync operators" } } } } },
          { { "Pitch envelope", 1.0f,
              { { { "pr1", "Rate 1" }, { "pl1", "Level 1" }, { "pr2", "Rate 2" }, { "pl2", "Level 2" },
                  { "pr3", "Rate 3" }, { "pl3", "Level 3" }, { "pr4", "Release" }, { "pl4", "Level 4" } } },
              pitch } } } });
    return pages;
}

} // namespace ek
