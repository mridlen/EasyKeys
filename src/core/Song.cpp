#include "Song.h"
#include "../instruments/PlayerModule.h"

namespace ek
{

static_assert (VoiceFeed::max == Song::maxInputs);

Song::Song()
{
    controllers.fill (-1);
    order.reserve (maxLayouts);
    clear();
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

Layout& Song::publish (std::unique_ptr<Layout> l)
{
    for (size_t i = 0; i < owned.size(); ++i)
        if (owned[i] == nullptr)
        {
            owned[i] = std::move (l);
            visible[i] = owned[i].get();
            return *owned[i];
        }
    jassertfalse; // needs dozens of deleted layouts that all go on sounding
    return *shown;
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
    auto& l = publish (std::move (made));
    const auto at = indexOf (*shown) + 1;
    const juce::SpinLock::ScopedLockType lock (orderLock);
    order.insert (order.begin() + at, &l); // has room already, so nothing is allocated here
    return &l;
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
    for (auto& l : made) fresh.push_back (&publish (std::move (l)));
    auto* chosen = fresh[(size_t) juce::jlimit (0, (int) fresh.size() - 1, toSelect)];
    {
        const juce::SpinLock::ScopedLockType lock (orderLock);
        order.swap (fresh);
        active = chosen;
    }
    shown = chosen;
    for (auto* old : fresh) { old->keysplit.endLoops(); old->retiring = true; }
}

void Song::forEachControl (const std::function<void (Param&)>& f) const
{
    const auto all = [&] (const Module& m) { for (auto* p : m.params()) f (*p); };
    const auto chain = [&] (const Chain& c)
    {
        all (c.instrument());
        for (int i = 0; i < c.numEffects(); ++i) all (c.effectAt (i));
    };
    auto& s = const_cast<Song&> (*this);
    f (s.level);
    f (s.keysLevel);
    f (s.track.level);
    for (auto* l : order) f (l->level);
    for (auto* p : shown->keysplit.parts())
    {
        all (*p);
        chain (p->chain);
        if (p->chain.instrument().info.id == "player")
            for (int n = 0; n < 128; ++n)
                if (auto* k = p->chain.player().key (n); k != nullptr && k->file.isNotEmpty()) for (auto* x : k->params()) f (*x);
    }
    for (auto* in : liveInputs) { all (*in); chain (in->chain); }
}

void Song::clear()
{
    std::vector<std::unique_ptr<Layout>> one;
    one.push_back (make (nullptr));
    one.front()->name = "Layout 1";
    replaceAll (std::move (one), 0);
    while (! liveInputs.empty()) dropInput (*liveInputs.back());
    keysLevel.reset();
    level.reset();
    track.close();
    track.loop = false;
    track.level.reset();
    for (auto* p : { &level, &keysLevel, &track.level }) p->forget();
    name = {};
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
    const juce::String base = kind == AudioInput::Kind::voice ? "Voice" : kind == AudioInput::Kind::guitar ? "Guitar" : "Input";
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
    for (auto* l : order)
        for (auto* p : l->keysplit.parts())
            if (auto& v = p->chain.vocoder(); v.voice() > gone) v.setVoice (v.voice() - 1);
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
    for (auto* l : order)
    {
        auto* e = xml->createNewChildElement ("Layout");
        e->setAttribute ("name", l->name);
        saveLevel (*e, "level", l->level);
        e->addChildElement (l->keysplit.saveState().release());
    }
    track.save (*xml);
    for (auto* in : liveInputs) xml->addChildElement (in->saveState().release());
    return xml;
}

bool Song::loadState (const juce::XmlElement& xml, int toSelect)
{
    std::vector<std::unique_ptr<Layout>> made;
    const auto levelIn = [] (const juce::XmlElement& e, const char* id, const Param& p)
    {
        const auto v = (float) e.getDoubleAttribute (id, p.spec.defaultValue);
        return std::isfinite (v) ? v : p.spec.defaultValue;
    };

    if (xml.hasTagName ("Song"))
    {
        for (auto* e : xml.getChildWithTagNameIterator ("Layout"))
        {
            const auto* k = e->getChildByName ("Keysplit");
            auto l = k != nullptr && (int) made.size() < maxLayouts ? make (k) : nullptr;
            if (l == nullptr) return false;
            l->name = e->getStringAttribute ("name");
            l->level.set (levelIn (*e, "level", l->level));
            l->level.loadLearned (*e, "levelCc");
            made.push_back (std::move (l));
        }
    }
    else if (auto l = make (&xml))
    {
        l->name = "Layout 1";
        made.push_back (std::move (l));
    }
    if (made.empty()) return false;

    replaceAll (std::move (made), toSelect);

    std::vector<const juce::XmlElement*> saved;
    for (auto* e : xml.getChildWithTagNameIterator ("Module"))
        if (e->getStringAttribute ("id") == "audioInput" && (int) saved.size() < maxInputs) saved.push_back (e);
    if (! xml.hasTagName ("Song")) saved.clear();
    while (liveInputs.size() > saved.size()) dropInput (*liveInputs.back());
    for (size_t i = 0; i < saved.size(); ++i)
        if (auto* in = i < liveInputs.size() ? liveInputs[i] : reserveInput()) in->loadState (*saved[i]);
    level.set (levelIn (xml, "level", level));
    keysLevel.set (levelIn (xml, "keysLevel", keysLevel));
    level.loadLearned (xml, "levelCc");
    keysLevel.loadLearned (xml, "keysLevelCc");
    track.load (xml);
    name = xml.hasTagName ("Song") ? xml.getStringAttribute ("name") : juce::String();
    return true;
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
    for (auto* b : { &keys, &one }) b->setSize (2, block);
    jobs.resize ((size_t) (numSlots * Keysplit::maxJobs));
    track.prepare (rate, block);
    keysGain.reset (rate, 0.02);
    keysGain.setCurrentAndTargetValue (keysLevel.natural());
    gain.reset (rate, 0.02);
    gain.setCurrentAndTargetValue (level.natural());
    playing = nullptr;
    running = true;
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
        if (controllers[(size_t) c] >= 0) l.midi.addEvent (juce::MidiMessage::controllerEvent (1, c, controllers[(size_t) c]), at);
    l.midi.addEvent (juce::MidiMessage::pitchWheel (1, bend), at);
}

void Song::render (juce::AudioBuffer<float>& out, const juce::MidiBuffer& in, const AudioFeed& feed)
{
    out.clear();
    VoiceFeed voices;
    voices.live = inputsLive;
    for (auto& v : visibleInputs)
        if (auto* input = v.load(); input != nullptr && input->renderAdding (out, feed, voices.live))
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
    int count = 0;
    for (auto& v : visible)
        if (auto* l = v.load())
        {
            l->firstJob = count;
            l->numJobs = l->awake ? l->keysplit.gather (jobs.data() + count, n, l->midi, voices) : 0;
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
    gain.setTargetValue (level.natural());
    gain.applyGain (out, n);
    raise (peak, out.getMagnitude (0, n));
}

} // namespace ek
