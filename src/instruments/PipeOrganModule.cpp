#include "PipeOrganModule.h"
#include "AeolusData.h"
#include "aeolus/engine.h"

namespace ek
{

/** What the organ has, read from its description, and once it is chosen, the engine that plays it. The engine
    and its stops are large, so a part that never plays the organ never makes them. */
struct PipeOrganModule::Organ
{
    struct Division
    {
        juce::String name;
        juce::StringArray stopNames, linkNames;
        std::vector<Param*> stops, couplers;
        Param *tremulant = nullptr, *swell = nullptr;
    };
    std::vector<Division> divisions;
    Param *keys = nullptr, *volume = nullptr, *roomSize = nullptr; // at hand, as looking them up by name takes memory

    struct Running
    {
        aeolus::Engine engine;
        std::vector<std::unique_ptr<juce::AudioParameterFloat>> gains; // the engine reads each division's level from one
        struct Division
        {
            aeolus::Division* division = nullptr;
            std::vector<int> stopAt, linkAt; // ours, by name, to the engine's
            std::vector<char> stopsOn, couplersOn;  // as last given to the engine
            int tremulantOn = -1;
            float gain = -1.0f;
        };
        std::vector<Division> divisions;
    };
    juce::CriticalSection making; // the message thread makes it, as the device thread may prepare it
    std::unique_ptr<Running> running;
    std::atomic<Running*> live { nullptr }; // what the audio thread plays, once it is made and ready
    double rate = 0.0;
    int block = 0;

    // Audio thread
    std::array<bool, 128> held {}, sustained {};
    bool sustain = false, fresh = true;
    float expression = 1.0f, level = 1.0f;
    int playsOn = -1;
    juce::Reverb room;
    Silence quiet { Silence::most }, roomQuiet { Silence::most };
};

static juce::String plainName (const juce::String& s) { return s.replace ("\n", " ").trim(); }

PipeOrganModule::PipeOrganModule()
    : Module ({ "pipe", "Pipe Organ", "Three manuals and a pedal of real stops, by additive synthesis", 0xffc9a86a, true }),
      organ (std::make_unique<Organ>())
{
    // The organ as described, without making it yet
    const auto described = juce::JSON::parse (juce::String::fromUTF8 (AeolusData::default_organ_json, AeolusData::default_organ_jsonSize));
    juce::StringArray divisions;
    if (const auto* list = described["divisions"].getArray())
        for (const auto& v : *list)
        {
            Organ::Division ours;
            ours.name = v["name"].toString();
            const auto d = (int) organ->divisions.size();
            if (const auto* stops = v["stops"].getArray())
                for (const auto& stop : *stops)
                {
                    ours.stopNames.add (stop["name"].toString());
                    ours.stops.push_back (&add (Param::toggle (stopId (d, (int) ours.stops.size()), ours.name + ": " + plainName (stop["name"].toString()), false)));
                }
            if (const auto* links = v["link"].getArray())
                for (const auto& link : *links)
                {
                    ours.linkNames.add (link.toString());
                    ours.couplers.push_back (&add (Param::toggle ("couple" + juce::String (d) + "_" + juce::String ((int) ours.couplers.size()), link.toString() + " to " + ours.name, false)));
                }
            if ((bool) v["tremulant"]) ours.tremulant = &add (Param::toggle ("tremulant" + juce::String (d), ours.name + " tremulant", false));
            if ((bool) v["swell"]) ours.swell = &add (Param::percent ("swell" + juce::String (d), ours.name + " swell box", 1.0f));
            divisions.add (ours.name);
            organ->divisions.push_back (std::move (ours));
        }
    jassert (organ->divisions.size() == 4);
    // One division to a part: a keysplit puts the pedal under the left hand, and each keyboard can have its own
    organ->keys = &add (Param::choice ("keys", "The keys play", divisions, juce::jmax (0, divisions.indexOf ("Manual I"))));
    organ->roomSize = &add (Param::choice ("room", "Room", { "Dry", "Chapel", "Church", "Cathedral" }, 2));
    organ->volume = &add (Param::linear ("volume", "Volume", -24.0f, 12.0f, 0.0f, "dB", 1));
}

PipeOrganModule::~PipeOrganModule()
{
    organ->live.store (nullptr);
}

void PipeOrganModule::chosen()
{
    const juce::ScopedLock lock (organ->making);
    if (organ->running != nullptr) return;
    auto r = std::make_unique<Organ::Running>(); // the first one makes every stop, once for all
    auto& e = r->engine;
    e.setMIDIControlChannelsMask (0); // no stops, sequencer or volume by MIDI: the panel has them
    e.setMIDISwellChannelsMask (0);
    e.enableLimiter (true);
    for (const auto& ours : organ->divisions)
    {
        Organ::Running::Division d;
        d.division = e.getDivisionByName (ours.name);
        jassert (d.division != nullptr);
        auto gain = std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "gain" + juce::String ((int) r->gains.size()), 1 }, ours.name, 0.0f, 1.0f, 0.5f);
        if (d.division != nullptr)
        {
            d.division->cancelAllLinks();
            d.division->setParamGain (gain.get());
            for (const auto& name : ours.stopNames)
            {
                auto at = -1;
                for (int s = 0; s < d.division->getStopsCount() && at < 0; ++s) if (d.division->getStopByIndex (s).getName() == name) at = s;
                if (at >= 0) d.division->enableStop (at, false);
                d.stopAt.push_back (at);
            }
            for (const auto& name : ours.linkNames)
            {
                auto at = -1;
                for (int l = 0; l < d.division->getLinksCount() && at < 0; ++l) if (d.division->getLinkByIndex (l).division->getName() == name) at = l;
                d.linkAt.push_back (at);
            }
            d.stopsOn.assign (d.stopAt.size(), -1); // here, not on the audio thread
            d.couplersOn.assign (d.linkAt.size(), -1);
        }
        r->gains.push_back (std::move (gain));
        r->divisions.push_back (std::move (d));
    }
    if (organ->rate > 0.0) e.prepareToPlay ((float) organ->rate, organ->block);
    organ->running = std::move (r);
    organ->live.store (organ->running.get(), std::memory_order_release);
}

int PipeOrganModule::numDivisions() const noexcept { return (int) organ->divisions.size(); }
int PipeOrganModule::numStops (int d) const noexcept { return (int) organ->divisions[(size_t) d].stops.size(); }
int PipeOrganModule::voicesSounding() const noexcept
{
    const auto* r = organ->live.load (std::memory_order_acquire);
    return r == nullptr ? 0 : r->engine.getVoiceCount();
}
bool PipeOrganModule::isBusy() const noexcept { return organ->quiet < (int) (getSampleRate() * 0.5) || organ->roomQuiet < (int) (getSampleRate() * 4.0); }

std::vector<Page> PipeOrganModule::panel()
{
    std::vector<Page> pages;
    for (const auto& ours : organ->divisions)
    {
        std::vector<std::vector<Control>> lines;
        for (size_t s = 0; s < ours.stops.size(); ++s)
        {
            if (s % 5 == 0) lines.emplace_back();
            lines.back().push_back ({ ours.stops[s]->spec.id, plainName (ours.stopNames[(int) s]) });
        }
        std::vector<std::vector<Control>> more;
        std::vector<Control> line;
        for (size_t l = 0; l < ours.couplers.size(); ++l)
            line.push_back ({ ours.couplers[l]->spec.id, ours.linkNames[(int) l] });
        if (! line.empty()) more.push_back (std::move (line));
        line.clear();
        if (ours.tremulant != nullptr) more.push_back (std::vector<Control> { Control { ours.tremulant->spec.id, "Tremulant" } });
        if (ours.swell != nullptr) more.push_back (std::vector<Control> { Control { ours.swell->spec.id, "Swell box" } }); // a knob, on a line of its own
        std::vector<Section> row { { "Stops", 3.0f, lines } };
        if (! more.empty()) row.push_back ({ ours.couplers.empty() ? juce::String ("Expression") : juce::String ("Couplers: bring in"), 1.0f, more });
        pages.push_back ({ ours.name, { row } });
    }
    // The console first: what the keys play
    pages.insert (pages.begin(), Page { "Console", { { { "Keys", 1.0f, { { { "keys", "" } } } },
                                                       { "Room and level", 1.0f, { { { "room", "" } }, { { "volume", "Volume" } } } } } } });
    return pages;
}

//==============================================================================
void PipeOrganModule::prepareToPlay (double sr, int maxBlock)
{
    {
        const juce::ScopedLock lock (organ->making);
        organ->rate = sr;
        organ->block = maxBlock;
        if (organ->running != nullptr) organ->running->engine.prepareToPlay ((float) sr, maxBlock);
    }
    organ->room.setSampleRate (sr);
    organ->level = juce::Decibels::decibelsToGain (organ->volume->natural());
    organ->fresh = true;
    reset();
}

void PipeOrganModule::reset()
{
    // Silence now: every key let go, and every pipe that still speaks stopped rather than left to die away
    if (auto* r = organ->live.load (std::memory_order_acquire))
    {
        r->engine.allNotesOff();
        for (auto& d : r->divisions)
            if (d.division != nullptr)
            {
                auto& voices = d.division->getActiveVoices();
                for (auto* v = voices.first(); v != nullptr;)
                {
                    auto* next = voices.removeAndReturnNext (v);
                    v->resetAndReturnToPool();
                    v = next;
                }
            }
    }
    organ->quiet = 1 << 30;
    organ->held.fill (false);
    organ->sustained.fill (false);
    organ->sustain = false;
    organ->room.reset();
    organ->roomQuiet = 1 << 30;
}

void PipeOrganModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    auto& o = *organ;
    const auto total = buffer.getNumSamples();
    auto* running = o.live.load (std::memory_order_acquire);
    if (running == nullptr) // not chosen yet
    {
        buffer.clear();
        return;
    }
    auto& e = running->engine;
    const auto force = std::exchange (o.fresh, false) || o.playsOn < 0;

    // The console, as set: given to the engine only where it changed
    const auto keys = o.keys->choiceIndex();
    if (force || keys != o.playsOn)
    {
        // What sounds is let go where it was played, before the keys move to another division
        for (int key = 0; key < 128; ++key)
            if (o.held[(size_t) key] || o.sustained[(size_t) key]) e.noteOff (key, 1);
        o.held.fill (false);
        o.sustained.fill (false);
        o.playsOn = keys;
        for (int d = 0; d < (int) o.divisions.size(); ++d)
            if (auto* division = running->divisions[(size_t) d].division)
                division->setMIDIChannelsMask (d == keys ? 1 : 1 << 15); // channel 1 the keys, 16 never played
    }
    for (size_t i = 0; i < o.divisions.size(); ++i)
    {
        const auto& ours = o.divisions[i];
        auto& d = running->divisions[i];
        if (d.division == nullptr) continue;
        for (size_t s = 0; s < ours.stops.size(); ++s)
            if (const char on = ours.stops[s]->isOn(); (force || d.stopsOn[s] != on) && d.stopAt[s] >= 0)
            {
                d.stopsOn[s] = on;
                d.division->enableStop (d.stopAt[s], on);
            }
        for (size_t l = 0; l < ours.couplers.size(); ++l)
            if (const char on = ours.couplers[l]->isOn(); (force || d.couplersOn[l] != on) && d.linkAt[l] >= 0)
            {
                d.couplersOn[l] = on;
                d.division->enableLink (d.linkAt[l], on);
            }
        if (ours.tremulant != nullptr)
            if (const int on = ours.tremulant->isOn(); force || on != d.tremulantOn) { d.tremulantOn = on; d.division->setTremulantEnabled (on); }
        const auto gain = 0.5f * (ours.swell == nullptr ? 1.0f : 0.15f + 0.85f * ours.swell->get() * o.expression);
        if (force || gain != d.gain) { d.gain = gain; *running->gains[i] = gain; }
    }
    e.setVolume (0.5f); // the engine's own level stops at +6 dB: the panel's is applied after it

    const auto keyOn = [&] (int key)
    {
        if (o.held[(size_t) key] || o.sustained[(size_t) key]) e.noteOff (key, 1);
        o.held[(size_t) key] = true;
        o.sustained[(size_t) key] = false;
        e.noteOn (key, 1);
    };
    const auto keyOff = [&] (int key)
    {
        if (! o.held[(size_t) key]) return;
        o.held[(size_t) key] = false;
        if (o.sustain) { o.sustained[(size_t) key] = true; return; }
        e.noteOff (key, 1);
    };
    const auto handle = [&] (const juce::MidiMessage& m)
    {
        if (m.isNoteOn()) keyOn (m.getNoteNumber());
        else if (m.isNoteOff()) keyOff (m.getNoteNumber());
        else if (m.isSustainPedalOn()) o.sustain = true;
        else if (m.isSustainPedalOff())
        {
            o.sustain = false;
            for (int key = 0; key < 128; ++key)
                if (std::exchange (o.sustained[(size_t) key], false)) e.noteOff (key, 1);
        }
        else if (m.isControllerOfType (11)) o.expression = (float) m.getControllerValue() / 127.0f;
        else if (m.isAllNotesOff() || m.isAllSoundOff())
        {
            for (int key = 0; key < 128; ++key)
                if (o.held[(size_t) key] || o.sustained[(size_t) key]) e.noteOff (key, 1);
            o.held.fill (false);
            o.sustained.fill (false);
            o.sustain = false;
            if (m.isAllSoundOff()) e.allNotesOff();
        }
    };

    // Played in pieces between the events, so that each key speaks when it was pressed
    float* out[] { buffer.getWritePointer (0), buffer.getWritePointer (1) };
    auto done = 0;
    const auto playTo = [&] (int to)
    {
        if (to <= done) return;
        const auto anyone = e.getVoiceCount() > 0;
        o.quiet = anyone ? 0 : o.quiet + (to - done);
        if (o.quiet > (int) (0.1 * getSampleRate())) // no pipe speaking, and the resampler emptied: the engine sleeps too
            for (auto* ch : out) juce::FloatVectorOperations::clear (ch + done, to - done);
        else
            e.process (out[0] + done, out[1] + done, to - done);
        done = to;
    };
    for (const auto meta : midi)
    {
        playTo (juce::jlimit (0, total, meta.samplePosition));
        handle (meta.getMessage());
    }
    playTo (total);
    for (int ch = 2; ch < buffer.getNumChannels(); ++ch) buffer.clear (ch, 0, total);
    buffer.applyGainRamp (0, 0, total, o.level, juce::Decibels::decibelsToGain (organ->volume->natural()));
    buffer.applyGainRamp (1, 0, total, o.level, juce::Decibels::decibelsToGain (organ->volume->natural()));
    o.level = juce::Decibels::decibelsToGain (organ->volume->natural());

    // The room: EasyKeys' own reverb, in place of the impulse responses
    if (const auto room = o.roomSize->choiceIndex(); room > 0)
    {
        const auto coming = buffer.getMagnitude (0, total);
        if (coming > 1.0e-6f) o.roomQuiet = 0;
        if (o.roomQuiet < (int) (getSampleRate() * (2.0 + 2.0 * room)))
        {
            static constexpr float size[] { 0.0f, 0.55f, 0.75f, 0.9f }, wet[] { 0.0f, 0.2f, 0.28f, 0.35f };
            juce::Reverb::Parameters p;
            p.roomSize = size[room];
            p.damping = 0.45f;
            p.wetLevel = wet[room];
            p.dryLevel = 1.0f - 0.5f * wet[room];
            p.width = 1.0f;
            o.room.setParameters (p);
            o.room.processStereo (out[0], out[1], total);
            if (coming <= 1.0e-6f) o.roomQuiet += total;
            if (o.roomQuiet >= (int) (getSampleRate() * (2.0 + 2.0 * room))) o.room.reset();
        }
    }
    else if (o.roomQuiet < (1 << 30)) { o.room.reset(); o.roomQuiet = 1 << 30; }
}

//==============================================================================
const std::vector<PipeOrganSound>& pipeOrganSounds()
{
    // Divisions: 0 Manual III (swell), 1 Manual II, 2 Manual I (great), 3 Pedal
    enum { III, II, I, P };
    static const std::vector<juce::String> ids = []
    {
        std::vector<juce::String> all;
        for (int d = 0; d < 4; ++d) for (int s = 0; s < 16; ++s) all.push_back (PipeOrganModule::stopId (d, s));
        return all;
    }();
    // Stop ids, kept as text for the lifetime of the program
    const auto on = [] (int division, int place) { return std::pair<const char*, float> { ids[(size_t) (division * 16 + place)].toRawUTF8(), 1.0f }; };
    enum { keysIII = 0, keysII = 1, keysI = 2, keysPedal = 3 };
    static const std::vector<PipeOrganSound> sounds {
        // Manual I, the great: principals and the full chorus
        { "Principal 8 and 4", "Pipe organs", { on (I, 1), on (I, 3) } },
        { "Principal Chorus", "Pipe organs", { on (I, 1), on (I, 3), on (I, 6), on (I, 8) , { "volume", -3 }} },
        { "Full Organ", "Pipe organs", { on (I, 0), on (I, 1), on (I, 3), on (I, 5), on (I, 6), on (I, 8), on (I, 9), on (I, 11), on (I, 12), { "couple2_0", 1 }, { "couple2_1", 1 },
            on (II, 0), on (II, 4), on (II, 7), on (II, 12), on (III, 0), on (III, 6), on (III, 9), on (III, 11), { "room", 3 }, { "volume", -6 } } },
        { "Trumpet Fanfare", "Pipe organs", { on (I, 1), on (I, 3), on (I, 11), on (I, 12), { "volume", -2 } } },
        { "Cornet Voluntary", "Pipe organs", { on (I, 10), { "volume", 0 } } },
        { "Harmonic Flute", "Pipe organs", { on (I, 2), { "volume", 3 } } },
        { "Sesquialtera Solo", "Pipe organs", { on (I, 2), on (I, 4), on (I, 7), { "volume", 1 } } },
        { "Chapel Hymn", "Pipe organs", { on (I, 1), on (I, 2), on (I, 3), { "couple2_0", 1 }, on (II, 3), { "room", 1 }, { "volume", -2 } } },

        // Manual II: flutes and mutations, as for Bach
        { "Gedackt and Rohr Flute", "Pipe organs", { { "keys", keysII }, on (II, 3), on (II, 5), { "room", 1 }, { "volume", 3 } } },
        { "Flutes 8, 4 and 2", "Pipe organs", { { "keys", keysII }, on (II, 3), on (II, 5), on (II, 8), { "volume", 2 } } },
        { "Cornet of Mutations", "Pipe organs", { { "keys", keysII }, on (II, 3), on (II, 5), on (II, 6), on (II, 8), on (II, 9), { "volume", 1 } } },
        { "Cromorne", "Pipe organs", { { "keys", keysII }, on (II, 13), on (II, 3), { "volume", 2 } } },
        { "Positive Plenum", "Pipe organs", { { "keys", keysII }, on (II, 0), on (II, 4), on (II, 7), on (II, 10), on (II, 12), { "volume", -3 } } },
        { "Quintadena", "Pipe organs", { { "keys", keysII }, on (II, 1), { "volume", 4 } } },

        // Manual III, the swell: strings, celeste and the soft reeds
        { "Voix Celeste", "Pipe organs", { { "keys", keysIII }, on (III, 3), on (III, 4), { "room", 3 }, { "volume", 9 } } },
        { "Strings with Tremulant", "Pipe organs", { { "keys", keysIII }, on (III, 3), on (III, 4), on (III, 5), { "tremulant0", 1 }, { "volume", 7 } } },
        { "Vox Humana", "Pipe organs", { { "keys", keysIII }, on (III, 1), on (III, 13), { "tremulant0", 1 }, { "volume", 8 } } },
        { "Oboe Solo", "Pipe organs", { { "keys", keysIII }, on (III, 12), on (III, 1), { "volume", 9 } } },
        { "Swell Reeds", "Pipe organs", { { "keys", keysIII }, on (III, 10), on (III, 11), on (III, 14), on (III, 0), on (III, 6), { "volume", 5 } } },
        { "Soft Stopped Diapason", "Pipe organs", { { "keys", keysIII }, on (III, 1), on (III, 7), { "swell0", 0.5f }, { "volume", 9 } } },
        { "Quiet Accompaniment", "Pipe organs", { { "keys", keysIII }, on (III, 1), on (III, 2), { "volume", 10 } } },

        // The pedal, for the left hand of a keysplit or a pedalboard of its own
        { "Pedal Bourdon 16 and Flute 8", "Pipe organs", { { "keys", keysPedal }, on (P, 1), on (P, 4), { "volume", 1 } } },
        { "Pedal Principals 16, 8 and 4", "Pipe organs", { { "keys", keysPedal }, on (P, 0), on (P, 2), on (P, 6), { "volume", 0 } } },
        { "Pedal Reeds", "Pipe organs", { { "keys", keysPedal }, on (P, 0), on (P, 9), on (P, 11), { "volume", -4 } } },
        { "Full Pedal with Bombarde 32", "Pipe organs", { { "keys", keysPedal }, on (P, 0), on (P, 1), on (P, 2), on (P, 7), on (P, 8), on (P, 9), { "couple3_0", 1 },
            on (I, 1), on (I, 3), { "room", 3 }, { "volume", -8 } } },
    };
    return sounds;
}

} // namespace ek
