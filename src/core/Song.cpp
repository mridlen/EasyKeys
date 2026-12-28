#include "Song.h"
#include "SavedFormat.h"
#include "../effects/Pedalboard.h"
#include <bit>
#include "../effects/Arpeggiator.h"
#include "../effects/Sequencer.h"
#include "../effects/VocoderEffect.h"

namespace ek
{

static_assert (VoiceFeed::max == Song::maxInputs);

Song::Song()
{
    controllers.fill (-1);
    order.reserve (maxLayouts);
    clear();
}

Param::Spec Song::tempoSpec (const Param& decimal)
{
    auto toNatural = [&decimal] (float n)
    {
        const auto bpm = 40.0f + juce::jlimit (0.0f, 1.0f, n) * 200.0f;
        return decimal.isOn() ? std::round (bpm * 10.0f) / 10.0f : std::round (bpm);
    };
    return { "tempo", "Tempo", 80.0f / 200.0f, Param::Kind::continuous, 201, false, toNatural,
             [toNatural, &decimal] (float n) { return (decimal.isOn() ? juce::String (toNatural (n), 1) : juce::String ((int) toNatural (n))) + " BPM"; } };
}

int Song::indexOf (const Layout& l) const
{
    const auto it = std::find (order.begin(), order.end(), &l);
    return it == order.end() ? -1 : (int) (it - order.begin());
}

juce::String Song::unusedName() const
{
    for (int i = 1;; ++i)
    {
        const auto candidate = "Layout " + juce::String (i);
        if (std::none_of (order.begin(), order.end(), [&] (auto* l) { return l->name == candidate; })) return candidate;
    }
}

//==============================================================================
std::unique_ptr<Layout> Song::make (const juce::XmlElement* state) const
{
    auto l = std::make_unique<Layout>();
    if (state != nullptr && ! l->keysplit.loadState (*state)) return nullptr;
    l->midi.ensureSize (4096);
    if (rate > 0.0)
    {
        l->keysplit.prepare (rate, block);
        l->keysplit.settle();
        l->gain.reset (rate, 0.02);
    }
    return l;
}

Layout* Song::publish (std::unique_ptr<Layout> l)
{
    for (size_t i = 0; i < owned.size(); ++i)
        if (owned[i] == nullptr)
        {
            owned[i] = std::move (l);
            visible[i] = owned[i].get();
            return owned[i].get();
        }
    return nullptr; // needs dozens of deleted layouts that all go on sounding
}

void Song::freeRetired()
{
    for (size_t i = 0; i < owned.size(); ++i)
    {
        if (owned[i] == nullptr || ! owned[i]->retiring) continue;
        if (! running) visible[i] = nullptr;
        if (visible[i] == nullptr) owned[i] = nullptr;
    }
}

int Song::room() const
{
    auto n = maxSounds;
    for (auto* l : order) n -= (int) l->keysplit.parts().size();
    return n;
}

int Song::numLoaded() const
{
    return (int) std::count_if (owned.begin(), owned.end(), [] (auto& l) { return l != nullptr; });
}

bool Song::sync()
{
    freeRetired();
    auto* now = active.load();
    if (now == shown) return false;
    shown = now;
    return true;
}

void Song::select (Layout& l)
{
    if (indexOf (l) < 0) return;
    shown = &l;
    active = &l;
}

Layout* Song::addLayout (const Layout* toCopy)
{
    if ((int) order.size() >= maxLayouts || room() < (toCopy != nullptr ? (int) toCopy->keysplit.parts().size() : 1)) return nullptr;
    const auto state = toCopy != nullptr ? toCopy->keysplit.saveState() : nullptr;
    auto made = make (state.get());
    if (made == nullptr) return nullptr;

    made->name = unusedName();
    if (toCopy != nullptr) made->level.set (toCopy->level.get());
    auto* l = publish (std::move (made));
    if (l == nullptr) return nullptr;
    const auto at = indexOf (*shown) + 1;
    const juce::SpinLock::ScopedLockType lock (orderLock);
    order.insert (order.begin() + at, l); // has room already, so nothing is allocated here
    return l;
}

void Song::removeLayout (Layout& l)
{
    const auto i = indexOf (l);
    if (i < 0 || order.size() == 1) return;
    auto* neighbour = order[(size_t) (i > 0 ? i - 1 : 1)];
    {
        const juce::SpinLock::ScopedLockType lock (orderLock);
        order.erase (order.begin() + i);
        if (active == &l) active = neighbour;
    }
    if (shown == &l) shown = active;
    l.keysplit.endLoops();
    l.retiring = true;
}

void Song::moveLayout (Layout& l, int to)
{
    const auto from = indexOf (l);
    if (from < 0 || ! juce::isPositiveAndBelow (to, (int) order.size())) return;
    const juce::SpinLock::ScopedLockType lock (orderLock);
    order.erase (order.begin() + from);
    order.insert (order.begin() + to, &l);
}

void Song::replaceAll (std::vector<std::unique_ptr<Layout>> made, int toSelect)
{
    std::vector<Layout*> fresh;
    fresh.reserve (maxLayouts);
    for (auto& l : made)
        if (auto* p = publish (std::move (l))) fresh.push_back (p);
    if (fresh.empty()) return;
    auto* chosen = fresh[(size_t) juce::jlimit (0, (int) fresh.size() - 1, toSelect)];
    {
        const juce::SpinLock::ScopedLockType lock (orderLock);
        order.swap (fresh);
        active = chosen;
    }
    shown = chosen;
    for (auto* old : fresh) { old->keysplit.endLoops(); old->retiring = true; }
}

void Song::forEachModule (const std::function<void (Module&)>& f) const
{
    const auto chain = [&] (const Chain& c)
    {
        if (auto* a = c.arpeggiator()) f (*a);
        if (auto* q = c.sequencer()) f (*q);
        f (c.instrument());
        for (int i = 0; i < c.numEffects(); ++i)
        {
            f (c.effectAt (i));
            for (auto* m : c.effectAt (i).inner()) f (*m);
        }
    };
    for (auto* p : shown->keysplit.parts()) chain (p->chain);
    for (auto* in : liveInputs) chain (in->chain);
    chain (mix);
}

void Song::forEachControl (const std::function<void (Param&)>& f) const
{
    const auto all = [&] (const Module& m)
    {
        for (auto* p : m.params()) f (*p);
        for (auto* p : m.extraParams()) f (*p);
    };
    const auto chain = [&] (const Chain& c)
    {
        if (auto* a = c.arpeggiator()) all (*a);
        if (auto* q = c.sequencer()) all (*q);
        all (c.instrument());
        for (int i = 0; i < c.numEffects(); ++i)
        {
            all (c.effectAt (i));
            for (auto* m : c.effectAt (i).inner()) all (*m);
        }
    };
    auto& s = const_cast<Song&> (*this);
    f (s.level);
    f (s.keysLevel);
    f (s.track.level);
    for (auto* p : { &s.tempo, &s.decimalTempo, &s.beatsInBar, &s.click, &s.clickLevel }) f (*p);
    for (auto* l : order) f (l->level);
    for (auto* p : shown->keysplit.parts())
    {
        all (*p);
        chain (p->chain);
    }
    for (auto* in : liveInputs) { all (*in); chain (in->chain); }
    chain (mix);
}

void Song::claimPresses()
{
    std::array<juce::uint64, 64> bits {};
    const auto claim = [&bits] (const Param& p)
    {
        const auto code = p.learned.code;
        if (code < 0 || ! Param::isPress (code)) return;
        const auto isNote = Param::isNote (code);
        const auto channel = code / 256 - (isNote ? Param::noteChannels : Param::programChannels) - 1, number = code % 256 & 127;
        bits[(size_t) ((isNote ? 0 : 32) + channel * 2 + number / 64)] |= juce::uint64 (1) << (number % 64);
    };
    forEachModule ([&] (Module& m)
    {
        claim (m.onOff);
        const auto* board = dynamic_cast<Pedalboard*> (&m);
        if (board == nullptr) return;
        for (auto* p : board->extraParams()) claim (*p);
        if (board->takesPrograms()) std::fill (bits.begin() + 32, bits.end(), ~juce::uint64 (0));
    });
    for (size_t i = 0; i < bits.size(); ++i) claimed[i].store (bits[i], std::memory_order_relaxed);
}

bool Song::isClaimed (const juce::MidiMessage& m) const noexcept
{
    const auto isNote = m.isNoteOn(); // one that comes up always may, as the key may have been down before
    if (! isNote && ! m.isProgramChange()) return false;
    const auto number = isNote ? m.getNoteNumber() : m.getProgramChangeNumber();
    const auto bits = claimed[(size_t) ((isNote ? 0 : 32) + (m.getChannel() - 1) * 2 + number / 64)].load (std::memory_order_relaxed);
    return ((bits >> (number % 64)) & 1) != 0;
}

void Song::clear()
{
    std::vector<std::unique_ptr<Layout>> one;
    one.push_back (make (nullptr));
    one.front()->name = "Layout 1";
    replaceAll (std::move (one), 0);
    while (! liveInputs.empty()) dropInput (*liveInputs.back());
    mix.loadState (juce::XmlElement ("Chain")); // none
    keysLevel.reset();
    level.reset();
    track.close();
    track.loop = false;
    track.level.reset();
    for (auto* p : { &decimalTempo, &tempo, &beatsInBar, &click, &clickLevel }) p->reset();
    for (auto* p : { &level, &keysLevel, &track.level, &decimalTempo, &tempo, &beatsInBar, &click, &clickLevel }) p->forget();
    name = {};
    notes = {};
}

//==============================================================================
AudioInput* Song::reserveInput()
{
    if ((int) liveInputs.size() >= maxInputs) return nullptr;
    for (size_t i = 0; i < inputPool.size(); ++i)
    {
        auto& p = inputPool[i];
        if (p != nullptr && p->state != AudioInput::State::free) continue;
        if (p == nullptr) p = std::make_unique<AudioInput>();
        else              p->loadState (*AudioInput().saveState()); // back to factory settings
        if (rate > 0.0) p->prepare (rate, block);
        visibleInputs[i] = p.get();
        p->state = AudioInput::State::live;
        liveInputs.push_back (p.get());
        numberInputs();
        return p.get();
    }
    return nullptr; // only if many were removed within the last few milliseconds
}

AudioInput* Song::addInput (AudioInput::Kind kind)
{
    const juce::String base = kind == AudioInput::Kind::voice ? "Voice" : kind == AudioInput::Kind::guitar ? "Guitar" : kind == AudioInput::Kind::bass ? "Bass" : "Input";
    const auto taken = [this] (auto test) { return std::any_of (liveInputs.begin(), liveInputs.end(), test); };
    auto name = base;
    for (int i = 2; taken ([&] (auto* in) { return in->name == name; }); ++i) name = base + " " + juce::String (i);
    int source = 0;
    while (source < InputModule::numMono - 1 && taken ([&] (auto* in) { return in->chain.input().source() == source; })) ++source;

    inputsLive = false; // whatever is plugged in, the player gets to check its level first
    auto* in = reserveInput();
    if (in == nullptr) return nullptr;
    in->name = name;
    in->chain.input().setSource (source);
    in->setUp (kind);
    return in;
}

void Song::numberInputs()
{
    for (size_t i = 0; i < liveInputs.size(); ++i) liveInputs[i]->position = (int) i;
}

void Song::removeInput (AudioInput& in)
{
    const auto it = std::find (liveInputs.begin(), liveInputs.end(), &in);
    if (it == liveInputs.end()) return;
    const auto gone = (int) (it - liveInputs.begin());
    dropInput (in);
    const auto effects = [gone] (const Chain& c)
    {
        for (int i = 0; i < c.numEffects(); ++i)
            if (auto* v = dynamic_cast<VocoderEffect*> (&c.effectAt (i)); v != nullptr && v->voice() > gone) v->setVoice (v->voice() - 1);
    };
    for (auto* l : order)
        for (auto* p : l->keysplit.parts())
        {
            if (auto* v = p->chain.vocoderIfMade(); v != nullptr && v->voice() > gone) v->setVoice (v->voice() - 1);
            effects (p->chain);
        }
    effects (mix);
}

void Song::dropInput (AudioInput& in)
{
    const auto it = std::find (liveInputs.begin(), liveInputs.end(), &in);
    if (it == liveInputs.end()) return;
    liveInputs.erase (it);
    in.position = -1;
    numberInputs();
    in.state = AudioInput::State::retiring;
    if (! running) in.state = AudioInput::State::free;
}

//==============================================================================
std::unique_ptr<juce::XmlElement> Song::saveState() const
{
    auto xml = std::make_unique<juce::XmlElement> ("Song");
    xml->setAttribute ("format", 1);
    xml->setAttribute ("name", name);
    // Only what differs from the default, so that songs from before the mixer still compare equal
    const auto saveLevel = [] (juce::XmlElement& e, const char* id, const Param& p)
    {
        if (p.get() != p.spec.defaultValue) e.setAttribute (id, p.get());
        p.saveLearned (e, juce::String (id) + "Cc");
    };
    saveLevel (*xml, "level", level);
    saveLevel (*xml, "keysLevel", keysLevel);
    saveLevel (*xml, "decimalTempo", decimalTempo);
    saveLevel (*xml, "tempo", tempo);
    saveLevel (*xml, "beatsInBar", beatsInBar);
    saveLevel (*xml, "click", click);
    saveLevel (*xml, "clickLevel", clickLevel);
    for (auto* l : order)
    {
        auto* e = xml->createNewChildElement ("Layout");
        e->setAttribute ("name", l->name);
        saveLevel (*e, "level", l->level);
        e->addChildElement (l->keysplit.saveState().release());
    }
    track.save (*xml);
    if (notes.isNotEmpty()) xml->createNewChildElement ("Notes")->addTextElement (notes);
    for (auto* in : liveInputs) xml->addChildElement (in->saveState().release());
    if (mix.numEffects() > 0) xml->createNewChildElement ("Mix")->addChildElement (mix.saveState().release());
    return xml;
}

static float levelIn (const juce::XmlElement& e, const char* id, const Param& p)
{
    const auto v = (float) e.getDoubleAttribute (id, p.spec.defaultValue);
    return std::isfinite (v) ? v : p.spec.defaultValue;
}

juce::uint64 Song::edits() const
{
    juce::uint64 h = 0xcbf29ce484222325ull;
    const auto add = [&h] (juce::uint64 v) { h = (h ^ v) * 0x100000001b3ull; h ^= h >> 29; };
    const auto addText = [&] (const juce::String& s) { add ((juce::uint64) s.hashCode64()); };
    const auto addParam = [&] (const Param& p) { add (std::bit_cast<juce::uint32> (p.get())); add ((juce::uint64) (p.learned.code + 1) * 2 + (p.learned.isLatching ? 1 : 0)); };
    addText (name);
    addText (notes);
    for (auto* p : { &level, &keysLevel, &decimalTempo, &tempo, &beatsInBar, &click, &clickLevel, &track.level }) addParam (*p);
    addText (track.file().getFullPathName());
    add (track.loop ? 1 : 0);
    add (std::bit_cast<juce::uint64> (track.firstBeat.load()));
    for (auto* l : order)
    {
        addText (l->name);
        addText (l->keysplit.name);
        addParam (l->level);
        for (auto* p : l->keysplit.parts())
        {
            add ((juce::uint64) (juce::pointer_sized_uint) p);
            add (p->changeCount());
            addText (p->soundName); addText (p->soundCategory); addText (p->link);
            add ((juce::uint64) (p->colour + 1));
            add (p->isRange() ? 0 : p->chain.edits());
        }
        add (1); // where a layout ends
    }
    for (auto* in : liveInputs) { add (in->changeCount()); addText (in->name); add (in->chain.edits()); }
    add (mix.edits());
    return h;
}

bool Song::loadState (const juce::XmlElement& xml, int toSelect)
{
    return switchTo (spare (xml), toSelect) != nullptr; // and the one before is let go
}

//==============================================================================
std::unique_ptr<Song::Spare> Song::spare (const juce::XmlElement& xml)
{
    std::unique_ptr<Spare> s (new Spare (*this));
    s->state = std::make_unique<juce::XmlElement> (xml);
    const auto isSong = xml.hasTagName ("Song");
    if (isSong)
        for (auto* e : s->state->getChildWithTagNameIterator ("Layout"))
        {
            s->states.push_back (e);
            if (const auto* k = e->getChildByName ("Keysplit")) s->parts += k->getNumChildElements();
        }
    else
    {
        s->states.push_back (s->state.get());
        s->parts = xml.hasTagName ("Keysplit") ? xml.getNumChildElements() : 1;
    }
    s->failed = s->states.empty() || (int) s->states.size() > maxLayouts || saved::isNewer (xml);
    return s;
}

bool Song::build (Spare& s)
{
    jassert (&s.song == this);
    if (s.isReady()) return true;
    const auto* e = s.states[s.next++];
    const auto isSong = s.state->hasTagName ("Song");
    const auto* k = isSong ? e->getChildByName ("Keysplit") : e;
    auto l = k != nullptr ? make (k) : nullptr;
    if (l != nullptr && isSong)
    {
        l->name = e->getStringAttribute ("name");
        l->level.set (levelIn (*e, "level", l->level));
        l->level.loadLearned (*e, "levelCc");
    }
    else if (l != nullptr)
        l->name = "Layout 1";
    auto* p = l != nullptr ? publish (std::move (l)) : nullptr;
    if (p == nullptr) s.failed = true;
    else              s.layouts.push_back (p);
    return s.isReady();
}

Song::Spare::~Spare()
{
    for (auto* l : layouts) { l->keysplit.endLoops(); l->retiring = true; }
}

std::unique_ptr<Song::Spare> Song::switchTo (std::unique_ptr<Spare> s, int toSelect)
{
    if (s == nullptr) return nullptr;
    while (! build (*s)) {}
    if (s->failed || s->layouts.empty()) return nullptr;

    std::unique_ptr<Spare> old (new Spare (*this));
    old->state = saveState();
    old->layouts = order;
    old->parts = maxSounds - room();

    std::vector<Layout*> fresh;
    fresh.reserve (maxLayouts); // so that nothing is allocated when they are swapped
    fresh = s->layouts;
    s->layouts.clear(); // the song's now
    auto* chosen = fresh[(size_t) juce::jlimit (0, (int) fresh.size() - 1, toSelect)];
    {
        const juce::SpinLock::ScopedLockType lock (orderLock);
        order.swap (fresh);
        active = chosen;
    }
    shown = chosen;
    for (auto* l : old->layouts) l->keysplit.endLoops();
    loadRest (*s->state);
    return old;
}

void Song::loadRest (const juce::XmlElement& xml)
{
    std::vector<const juce::XmlElement*> saved;
    for (auto* e : xml.getChildWithTagNameIterator ("Module"))
        if (e->getStringAttribute ("id") == "audioInput" && (int) saved.size() < maxInputs) saved.push_back (e);
    if (! xml.hasTagName ("Song")) saved.clear();
    while (liveInputs.size() > saved.size()) dropInput (*liveInputs.back());
    for (size_t i = 0; i < saved.size(); ++i)
        if (auto* in = i < liveInputs.size() ? liveInputs[i] : reserveInput()) in->loadState (*saved[i]);
    const auto* effects = xml.hasTagName ("Song") ? xml.getChildByName ("Mix") : nullptr;
    if (effects != nullptr) effects = effects->getChildByName ("Chain");
    mix.loadState (effects != nullptr ? *effects : juce::XmlElement ("Chain"));
    level.set (levelIn (xml, "level", level));
    keysLevel.set (levelIn (xml, "keysLevel", keysLevel));
    level.loadLearned (xml, "levelCc");
    keysLevel.loadLearned (xml, "keysLevelCc");
    for (auto [id, p] : { std::pair<const char*, Param*> { "decimalTempo", &decimalTempo }, { "tempo", &tempo }, { "beatsInBar", &beatsInBar }, { "click", &click }, { "clickLevel", &clickLevel } })
    {
        p->set (levelIn (xml, id, *p));
        p->loadLearned (xml, juce::String (id) + "Cc");
    }
    track.load (xml);
    name = xml.hasTagName ("Song") ? xml.getStringAttribute ("name") : juce::String();
    const auto* n = xml.hasTagName ("Song") ? xml.getChildByName ("Notes") : nullptr;
    notes = n != nullptr ? n->getAllSubText() : juce::String();
}

//==============================================================================
void Song::prepare (double sampleRate, int maxBlock)
{
    rate = sampleRate;
    block = maxBlock;
    freeRetired(); // not running, so this takes all of them
    for (auto& l : owned)
        if (l != nullptr)
        {
            l->keysplit.prepare (rate, block);
            l->keysplit.settle();
            l->gain.reset (rate, 0.02);
            l->awake = false;
        }
    for (auto& in : inputPool)
        if (in != nullptr) in->prepare (rate, block);
    mix.prepare (rate, block);
    for (auto* b : { &keys, &one }) b->setSize (2, block);
    forInputs.ensureSize (4096);
    jobs.resize ((size_t) (numSlots * Keysplit::maxJobs));
    track.prepare (rate, block);
    keysGain.reset (rate, 0.02);
    keysGain.setCurrentAndTargetValue (keysLevel.natural());
    gain.reset (rate, 0.02);
    gain.setCurrentAndTargetValue (level.natural());
    playing = nullptr;
    running = true;
}

void Song::followDaw (double bpm, double quarterNotes, bool plays) noexcept
{
    followsDaw = true;
    dawTempo = juce::jlimit (10.0, 999.0, bpm);
    dawPlays = plays;
    if (plays && std::isfinite (quarterNotes)) beat = quarterNotes; // stopped, the beat goes on by itself, for arpeggiators
}

void Song::startClock() noexcept
{
    if (! track.isPlaying()) startBeat(); // the beat first, so that it starts from it; a backing track that plays has its own
    clockRuns = true;
}

void Song::stopped()
{
    running = false;
    for (auto& l : owned)
        if (l != nullptr) l->keysplit.stopped();
    for (auto& in : inputPool)
        if (in != nullptr && in->state == AudioInput::State::retiring) in->state = AudioInput::State::free;
}

void Song::activate (Layout& l, int at)
{
    playing = &l;
    l.quietFor = 0;
    if (l.awake) return; // still ringing from before, and so up to date
    l.awake = true;
    l.gain.setCurrentAndTargetValue (l.level.natural());

    // The wheels and pedals may have moved while it slept
    for (int c = 0; c < 120; ++c) // those above are commands, not positions
        if (controllers[(size_t) c] >= 0 && Part::isPosition (c)) l.midi.addEvent (juce::MidiMessage::controllerEvent (1, c, controllers[(size_t) c]), at);
    l.midi.addEvent (juce::MidiMessage::pitchWheel (1, bend), at);
}

void Song::render (juce::AudioBuffer<float>& out, const juce::MidiBuffer& in, const AudioFeed& feed, juce::AudioBuffer<float>* clicks)
{
    out.clear();
    if (clicks != nullptr) clicks->clear();
    VoiceFeed voices;
    voices.live = inputsLive;
    const auto trackPlays = track.isPlaying();
    if (trackPlays && ! trackWasPlaying && track.position() < 0.05) beat = 0.0; // its first beat is the song's
    if (const auto first = track.firstBeat.load (std::memory_order_relaxed); trackPlays && ! followsDaw && first >= 0.0)
    {
        // Where the first beat is has been said, so the beat goes with the recording, wherever it is played from. A little off
        // is let be, as the place is told in blocks.
        const auto perSecond = tempoNow() / 60.0, there = (track.position() - first) * perSecond;
        if (! trackWasPlaying || std::abs (beat - there) > 0.004 * perSecond) beat = there;
    }
    trackWasPlaying = trackPlays;
    const auto started = clockRuns.load() || dawPlays; // before the beat, which Start sets first
    if (beatStarts.exchange (false)) beat = 0.0;
    runs = trackPlays || started;
    voices.tempo = tempoNow();
    voices.beat = beat;
    voices.beatsInBar = beatsInBar.choiceIndex() + 2;
    voices.runs = runs;
    forInputs.clear();
    for (const auto e : in)
        if (e.numBytes == 3 && (e.data[0] & 0xf0) == 0xb0 && e.data[1] < 120 && e.data[1] != 64) forInputs.addEvent (e.data, 3, e.samplePosition);
    for (auto& v : visibleInputs)
        if (auto* input = v.load(); input != nullptr && input->renderAdding (out, feed, voices.live, voices, forInputs))
            if (const auto i = input->position.load(); i >= 0)
            {
                voices.count = juce::jmax (voices.count, i + 1);
                if (voices.live) voices.signal[(size_t) i] = input->dry();
            }

    for (auto& v : visible)
        if (auto* l = v.load()) l->midi.clear();

    const auto changeProgram = [this]
    {
        if (pendingProgram < 0) return;
        const juce::SpinLock::ScopedTryLockType lock (orderLock);
        if (! lock.isLocked()) return;
        if (juce::isPositiveAndBelow (pendingProgram, (int) order.size())) active = order[(size_t) pendingProgram];
        pendingProgram = -1;
    };
    const auto follow = [this] (int at) { if (auto* l = active.load(); l != playing) activate (*l, at); };

    changeProgram();
    follow (0);

    for (const auto e : in)
    {
        const auto m = e.getMessage();
        if (isClaimed (m)) continue;
        if (m.isProgramChange())
        {
            pendingProgram = m.getProgramChangeNumber();
            changeProgram();
            follow (e.samplePosition);
            continue;
        }
        if (m.isMidiStart() || m.isMidiContinue() || m.isMidiStop())
        {
            if (m.isMidiStart()) track.seek (0.0);
            if (m.isMidiStop()) track.pause(); else track.play();
            continue;
        }
        if (m.isController())      controllers[(size_t) m.getControllerNumber()] = m.getControllerValue();
        else if (m.isPitchWheel()) bend = m.getPitchWheelValue();

        if (m.isNoteOn())
            playing->midi.addEvent (m, e.samplePosition);
        else
            for (auto& v : visible) // the others still need to hear about keys and pedals coming up
                if (auto* l = v.load(); l != nullptr && l->awake) l->midi.addEvent (m, e.samplePosition);
    }

    const auto n = out.getNumSamples();
    const auto pedalDown = controllers[64] >= 64;
    juce::AudioBuffer<float> all (keys.getArrayOfWritePointers(), 2, n), mine (one.getArrayOfWritePointers(), 2, n);
    all.clear();
    const auto raise = [] (std::atomic<float>& peak, float to) { if (to > peak.load (std::memory_order_relaxed)) peak = to; };

    // Every sound of every layout is made by itself, on whatever core is free, and then they
    // are mixed here in a fixed order
    auto ringing = voices; // for layouts that have been switched away from
    ringing.isPlayed = false;
    int count = 0;
    for (auto& v : visible)
        if (auto* l = v.load())
        {
            l->firstJob = count;
            l->numJobs = l->awake ? l->keysplit.gather (jobs.data() + count, n, l->midi, l == playing ? voices : ringing) : 0;
            count += l->numJobs;
        }
    const auto work = [] (void* all, int i) { static_cast<PartJob*> (all)[i].run(); };
    if (crew != nullptr) crew->run (count, work, jobs.data());
    else                 for (int i = 0; i < count; ++i) work (jobs.data(), i);

    for (auto& v : visible)
    {
        auto* l = v.load();
        if (l == nullptr) continue;

        if (l->awake)
        {
            mine.clear();
            const auto loudest = Keysplit::mix (jobs.data() + l->firstJob, l->numJobs, mine);
            l->gain.setTargetValue (l->level.natural());
            l->gain.applyGain (mine, n);
            raise (l->peak, mine.getMagnitude (0, n));
            for (int ch = 0; ch < 2; ++ch) all.addFrom (ch, 0, mine, ch, 0, n);
            if (l == playing || loudest > 1.0e-5f || pedalDown || l->keysplit.isKeyHeld())
                l->quietFor = 0;
            else if ((l->quietFor += n) > (int) (rate * 3.5)) // longer than any gap between echoes
                l->awake = false;
        }
        if (! l->awake && l != playing && l->retiring) v = nullptr; // nothing may touch it after here
    }

    keysGain.setTargetValue (keysLevel.natural());
    keysGain.applyGain (all, n);
    raise (keysPeak, all.getMagnitude (0, n));
    for (int ch = 0; ch < 2; ++ch) out.addFrom (ch, 0, all, ch, 0, n);
    track.renderAdding (out);
    if (! mix.isIdle()) mix.render (out, forInputs, voices);
    gain.setTargetValue (level.natural());
    gain.applyGain (out, n);
    const auto beatsPerSample = voices.tempo / 60.0 / rate;
    if (click.isOn() || clicksForTake || clickLeft > 0) addClick (clicks != nullptr ? *clicks : out, n, beatsPerSample); // not changed by the song's volume
    clicksDue.played (beat, n, beatsPerSample);
    beat += n * beatsPerSample;
    shownBeat.store (beat, std::memory_order_relaxed);
    raise (peak, out.getMagnitude (0, n));
}

void Song::addClick (juce::AudioBuffer<float>& out, int n, double beatsPerSample)
{
    const auto bar = beatsInBar.choiceIndex() + 2;
    const auto volume = clickLevel.natural();
    const auto from = clicksDue.after (beat, beatsPerSample);
    auto next = std::floor (from) + 1.0; // the first that is due
    auto nextAt = juce::jmax (0, (int) std::ceil ((next - beat) / beatsPerSample - 1.0e-6));
    auto* l = out.getWritePointer (0);
    auto* r = out.getWritePointer (1);
    const auto fall = (float) (1.0 / (0.012 * rate));
    for (int i = 0; i < n; ++i)
    {
        if (i == nextAt)
        {
            if (click.isOn() || clicksForTake)
            {
                const auto first = (juce::int64) next % bar == 0; // higher, on the first beat of a bar
                clickPitch = (first ? 1760.0f : 1175.0f) / (float) rate;
                clickLoudness = first ? 0.5f : 0.32f;
                clickLeft = (int) (0.06 * rate);
                clickDone = 0;
            }
            next += 1.0;
            nextAt = (int) std::ceil ((next - beat) / beatsPerSample - 1.0e-6);
        }
        if (clickLeft <= 0) continue;
        const auto t = (float) clickDone++;
        const auto s = clickLoudness * volume * std::exp (-t * fall) * std::sin (juce::MathConstants<float>::twoPi * clickPitch * t);
        l[i] += s;
        r[i] += s;
        --clickLeft;
    }
}

} // namespace ek
