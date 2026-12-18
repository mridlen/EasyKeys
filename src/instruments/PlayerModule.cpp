#include "PlayerModule.h"
#include "Samples.h"

namespace ek
{

static Param::Spec bipolar (Param::Spec s) { s.bipolar = true; return s; }

PlayerModule::Key::Key()
    : level (bipolar (Param::linear ("level", "Level", -24.0f, 24.0f, 0.0f, "dB", 1))),
      pan (Param::balance ("pan", "Pan")),
      tune (bipolar (Param::linear ("tune", "Tune", -24.0f, 24.0f, 0.0f, "st", 2))),
      fade (Param::logarithmic ("fade", "Fade out", 5.0f, 10000.0f, 60.0f, "ms")),
      mode (Param::choice ("mode", "How it plays", { "To the end", "While held", "Loop while held", "Loop on/off" }, 0)),
      group (Param::choice ("group", "Cuts off the others in group", { "None", "1", "2", "3", "4", "5", "6", "7", "8" }, 0))
{
}

//==============================================================================
struct PlayerModule::Engine
{
    struct Voice : SampleVoice
    {
        const OwnSample* sample = nullptr;
        int note = 0, mode = 0, group = 0;
        float left = 0.0f, right = 0.0f, strength = 1.0f;
        bool held = false, pedalled = false, isLeaving = false;
        juce::uint32 age = 0;
    };

    static constexpr int polyphony = 32;
    std::array<Voice, polyphony + 12> voices; // the spares let others fade out
    juce::SharedResourcePointer<SampleStore> store;
    double rate = 48000.0;
    juce::uint32 clock = 0;
    bool pedal = false;
    float bend = 0.0f;
    juce::SmoothedValue<float> level;

    void fade (Voice& v, float seconds)
    {
        v.fallBy = juce::jmin (v.fallBy, SampleVoice::falling (seconds, rate));
        v.held = v.pedalled = false;
        v.isLeaving = true;
    }

    static std::pair<float, float> gains (Key& k)
    {
        const auto g = juce::Decibels::decibelsToGain (k.level.natural()), p = k.pan.natural();
        return { g * juce::jmin (1.0f, 1.0f - p), g * juce::jmin (1.0f, 1.0f + p) };
    }

    double stepOf (const Voice& v, Key& k) const { return v.zone->rate / rate * std::exp2 ((k.tune.natural() + bend * 2.0f) / 12.0); }

    void start (Key& k, const OwnSample& s, int note, float strength, int mode)
    {
        Voice *spare = nullptr, *oldest = nullptr;
        int sounding = 0;
        for (auto& v : voices)
        {
            if (v.zone == nullptr) { if (spare == nullptr) spare = &v; continue; }
            if (v.isLeaving) continue;
            ++sounding;
            if (oldest == nullptr || v.age < oldest->age) oldest = &v;
        }
        if (sounding >= polyphony && oldest != nullptr) fade (*oldest, 0.02f);
        if (spare == nullptr) return;

        auto& v = *spare;
        v = {};
        v.begin (*store, mode == loopWhileHeld || mode == loopOnOff ? s.looped : s.once);
        v.sample = &s;
        v.note = note;
        v.mode = mode;
        v.group = k.group.choiceIndex();
        v.strength = strength;
        std::tie (v.left, v.right) = gains (k);
        v.step = stepOf (v, k);
        v.held = true;
        v.age = ++clock;
    }
};

/** Copies files one by one. The thread only lives as long as there are any. */
struct PlayerModule::Importer final : juce::Thread
{
    struct Job { juce::File source; int note; };
    struct Result { juce::String file, problem; int note; };

    explicit Importer (PlayerModule& m) : Thread ("Sample import"), module (m) {}
    ~Importer() override { stopThread (20000); }

    void run() override
    {
        while (! threadShouldExit())
        {
            Job job;
            {
                const juce::ScopedLock l (lock);
                if (jobs.empty()) return;
                job = jobs.front();
            }
            juce::String file;
            const auto result = SampleStore::import (job.source, file, [this] { return threadShouldExit(); });
            const juce::ScopedLock l (lock);
            jobs.erase (jobs.begin());
            if (threadShouldExit()) return;
            results.push_back ({ file, result.getErrorMessage(), job.note });
            module.triggerAsyncUpdate();
        }
    }

    PlayerModule& module;
    juce::CriticalSection lock;
    std::vector<Job> jobs;
    std::vector<Result> results;
};

//==============================================================================
PlayerModule::PlayerModule()
    : Module ({ "player", "Sample Player", "Your own recordings, one on each key", 0xff7fe0b0, true }), engine (std::make_unique<Engine>()),
      importer (std::make_unique<Importer> (*this))
{
    touch = &add (Param::percent ("touch", "Touch", 0.5f));
    volume = &add (Param::linear ("volume", "Volume", -24.0f, 12.0f, 0.0f, "dB", 1));
}

PlayerModule::~PlayerModule()
{
    importer = nullptr;
    cancelPendingUpdate();
    for (auto& v : engine->voices) v.free();
}

PlayerModule::Key& PlayerModule::provide (int note)
{
    auto& k = owned[(size_t) note];
    if (k == nullptr)
    {
        k = std::make_unique<Key>();
        for (auto* p : k->params()) follow (*p);
        keys[(size_t) note] = k.get();
    }
    return *k;
}

void PlayerModule::put (int note, const juce::String& file)
{
    auto& k = provide (note);
    k.file = file;
    k.sample = file.isEmpty() ? nullptr : engine->store->own (file);
    touched();
}

void PlayerModule::remove (int note)
{
    auto* k = key (note);
    if (k == nullptr) return;
    put (note, {});
    for (auto* p : k->params()) { p->reset(); p->forget(); }
}

void PlayerModule::copy (int from, int to)
{
    if (! isUsed (from) || ! juce::isPositiveAndBelow (to, 128) || from == to) return;
    auto &a = *key (from), &b = provide (to);
    for (size_t i = 0; i < a.params().size(); ++i) b.params()[i]->set (a.params()[i]->get());
    put (to, a.file);
}

void PlayerModule::move (int from, int to)
{
    if (! isUsed (from) || ! juce::isPositiveAndBelow (to, 128) || from == to) return;
    auto &a = *key (from), &b = provide (to);
    for (size_t i = 0; i < a.params().size(); ++i)
    {
        auto &x = *a.params()[i], &y = *b.params()[i];
        const auto value = x.get();
        const auto learned = x.learned;
        x.set (y.get());
        x.learned = y.learned;
        y.set (value);
        y.learned = learned;
    }
    const auto file = a.file;
    put (from, juce::String (b.file));
    put (to, file);
}

void PlayerModule::clear()
{
    {
        const juce::ScopedLock l (importer->lock);
        if (importer->jobs.size() > 1) importer->jobs.resize (1); // the one it is busy with
        for (auto& j : importer->jobs) j.note = -1; // goes nowhere
        importer->results.clear();
    }
    problem = {};
    for (int n = 0; n < 128; ++n) remove (n);
}

juce::String PlayerModule::nameOf (int note) const { return isUsed (note) ? SampleStore::nameOfOwn (key (note)->file) : juce::String(); }

std::vector<Param*> PlayerModule::extraParams() const
{
    std::vector<Param*> v;
    for (int n = 0; n < 128; ++n) if (isUsed (n)) for (auto* p : key (n)->params()) v.push_back (p);
    return v;
}

bool PlayerModule::canRead (const juce::File& f) { return f.isDirectory() || f.hasFileExtension ("wav;aif;aiff;flac;ogg;mp3"); }

void PlayerModule::import (const juce::Array<juce::File>& chosen, int note)
{
    juce::Array<juce::File> files;
    for (const auto& f : chosen)
    {
        if (! f.isDirectory()) { files.add (f); continue; }
        auto inside = f.findChildFiles (juce::File::findFiles, false, "*");
        inside.removeIf ([] (const juce::File& x) { return ! canRead (x); });
        inside.sort();
        files.addArray (inside);
    }
    problem = {};
    {
        const juce::ScopedLock l (importer->lock);
        auto isTaken = [&] (int n) { return isUsed (n) || std::any_of (importer->jobs.begin(), importer->jobs.end(), [n] (auto& j) { return j.note == n; }); };
        auto n = note;
        for (const auto& f : files)
        {
            if (f != files.getFirst()) while (n < 128 && isTaken (n)) ++n;
            if (n > 127) { problem = "There were more files than free keys"; break; }
            importer->jobs.push_back ({ f, n++ });
        }
    }
    if (! importer->isThreadRunning()) importer->startThread (juce::Thread::Priority::low);
}

bool PlayerModule::isImporting() const
{
    // Until what was copied has been put on its key too, which happens a moment later on the message thread
    const juce::ScopedLock l (importer->lock);
    return ! importer->jobs.empty() || ! importer->results.empty();
}

void PlayerModule::handleAsyncUpdate()
{
    std::vector<Importer::Result> done;
    bool more = false;
    {
        const juce::ScopedLock l (importer->lock);
        done.swap (importer->results);
        more = ! importer->jobs.empty();
    }
    for (const auto& r : done)
    {
        if (r.problem.isNotEmpty()) problem = r.problem;
        else if (r.note >= 0)       put (r.note, r.file);
    }
    if (more && ! importer->isThreadRunning()) importer->startThread (juce::Thread::Priority::low); // it was just leaving when they came
}

juce::String PlayerModule::status() const
{
    if (isImporting()) return "Copying...";
    if (problem.isNotEmpty()) return problem;
    int missing = 0;
    for (int n = 0; n < 128; ++n) missing += isUsed (n) && key (n)->sample == nullptr;
    return missing == 0 ? juce::String() : juce::String (missing) + (missing == 1 ? " recording is missing" : " recordings are missing");
}

void PlayerModule::saveExtra (juce::XmlElement& xml) const
{
    for (int n = 0; n < 128; ++n)
    {
        if (! isUsed (n)) continue;
        auto* e = xml.createNewChildElement ("Key");
        e->setAttribute ("note", n);
        e->setAttribute ("file", key (n)->file);
        for (auto* p : key (n)->params()) { e->setAttribute (p->spec.id, p->get()); p->saveLearned (*e, p->spec.id + "Cc"); }
    }
}

void PlayerModule::loadExtra (const juce::XmlElement& xml)
{
    clear();
    for (auto* e : xml.getChildWithTagNameIterator ("Key"))
    {
        const auto n = e->getIntAttribute ("note", -1);
        const auto file = e->getStringAttribute ("file");
        if (! juce::isPositiveAndBelow (n, 128) || file.isEmpty()) continue;
        for (auto* p : provide (n).params())
        {
            p->loadLearned (*e, p->spec.id + "Cc");
            if (const auto v = (float) e->getDoubleAttribute (p->spec.id, p->spec.defaultValue); std::isfinite (v)) p->set (v);
        }
        put (n, file);
    }
}

//==============================================================================
void PlayerModule::reset()
{
    for (auto& v : engine->voices) v.free();
    for (auto& l : lit) l = false;
    engine->pedal = false;
    playing = 0;
}

void PlayerModule::prepareToPlay (double sampleRate, int)
{
    reset();
    engine->rate = sampleRate;
    engine->bend = 0.0f;
    engine->level.reset (sampleRate, 0.02);
    engine->level.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (volume->natural()));
}

void PlayerModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    auto& e = *engine;
    const auto total = buffer.getNumSamples();
    buffer.clear();
    auto *l = buffer.getWritePointer (0), *r = buffer.getWritePointer (1);

    const auto isHeldKind = [] (const Engine::Voice& v) { return v.mode == whileHeld || v.mode == loopWhileHeld; };
    const auto letGo = [&] (Engine::Voice& v)
    {
        auto* k = keys[(size_t) v.note].load();
        e.fade (v, k != nullptr ? k->fade.natural() * 0.001f : 0.06f);
    };
    const auto strikeKey = [&] (int note, float velocity, bool once)
    {
        auto* k = keys[(size_t) note].load();
        const auto* s = k != nullptr ? k->sample.load() : nullptr;
        if (s == nullptr) return;
        const auto mode = once ? (int) toTheEnd : k->mode.choiceIndex();
        const auto group = k->group.choiceIndex();
        auto stops = false;
        for (auto& v : e.voices)
        {
            if (v.zone == nullptr || v.isLeaving) continue;
            if (v.note == note)
            {
                if (mode == loopOnOff && v.mode == loopOnOff) { letGo (v); stops = true; }
                else                                          e.fade (v, 0.015f);
            }
            else if (group > 0 && v.group == group) e.fade (v, 0.015f);
        }
        if (! stops) e.start (*k, *s, note, juce::Decibels::decibelsToGain (touch->get() * 48.0f * (velocity - 1.0f)), mode);
    };
    const auto handle = [&] (const juce::MidiMessage& m)
    {
        if (m.isNoteOn())
        {
            lastPlayed = m.getNoteNumber();
            strikeKey (m.getNoteNumber(), m.getFloatVelocity(), false);
        }
        else if (m.isNoteOff())
        {
            for (auto& v : e.voices)
            {
                if (v.zone == nullptr || v.note != m.getNoteNumber() || ! v.held || ! isHeldKind (v)) continue;
                if (e.pedal) { v.held = false; v.pedalled = true; }
                else         letGo (v);
            }
        }
        else if (m.isControllerOfType (64))
        {
            e.pedal = m.getControllerValue() >= 64;
            if (! e.pedal) for (auto& v : e.voices) if (v.zone != nullptr && v.pedalled) letGo (v);
        }
        else if (m.isPitchWheel()) e.bend = (float) (m.getPitchWheelValue() - 8192) / 8192.0f;
        else if (m.isAllSoundOff() || m.isAllNotesOff())
        {
            e.pedal = false;
            for (auto& v : e.voices) if (v.zone != nullptr) e.fade (v, m.isAllSoundOff() ? 0.02f : 0.1f);
        }
    };
    const auto render = [&] (int from, int to)
    {
        if (to <= from) return;
        for (auto& v : e.voices)
        {
            if (v.zone == nullptr) continue;
            auto& k = *keys[(size_t) v.note].load();
            if (k.sample.load() != v.sample && ! v.isLeaving) e.fade (v, 0.02f); // something else has been put on its key
            auto [a, b] = v.isLeaving ? std::pair (v.left, v.right) : Engine::gains (k);
            const auto reach = juce::jmin (1.0f, (float) (to - from) / (float) (0.01 * e.rate)); // no steps while a knob is turned
            a = v.left + (a - v.left) * reach;
            b = v.right + (b - v.right) * reach;
            v.step = e.stepOf (v, k);
            v.gain = v.strength;
            v.render (l + from, r + from, to - from, 1.0, v.left, v.right, a, b);
            v.left = a;
            v.right = b;
        }
    };

    if (loopsEnd.exchange (false))
        for (auto& v : e.voices)
        {
            if (v.zone == nullptr || v.isLeaving) continue;
            if (v.mode == loopOnOff)     letGo (v);
            else if (v.mode == toTheEnd) e.fade (v, 6.0f); // most are over before that is noticed
        }
    if (const auto n = isUnheard ? -1 : struck.exchange (-1); n >= 128)
    {
        for (auto& v : e.voices) if (v.zone != nullptr && v.note == n - 128 && ! v.isLeaving) e.fade (v, 0.05f);
    }
    else if (n >= 0) strikeKey (n, 0.8f, true);

    int pos = 0;
    for (const auto event : midi)
    {
        const auto at = juce::jlimit (pos, total, event.samplePosition);
        render (pos, at);
        pos = at;
        handle (event.getMessage());
    }
    render (pos, total);

    e.level.setTargetValue (juce::Decibels::decibelsToGain (volume->natural()));
    e.level.applyGain (buffer, total);

    int count = 0;
    std::array<bool, 128> now {};
    for (const auto& v : e.voices) if (v.zone != nullptr) { ++count; now[(size_t) v.note] = now[(size_t) v.note] || ! v.isLeaving; }
    for (size_t i = 0; i < now.size(); ++i) if (lit[i].load (std::memory_order_relaxed) != now[i]) lit[i].store (now[i], std::memory_order_relaxed);
    playing.store (count, std::memory_order_relaxed);
}

} // namespace ek
