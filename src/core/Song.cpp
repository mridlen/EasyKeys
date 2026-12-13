#include "Song.h"

namespace ek
{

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
    if ((int) order.size() >= maxLayouts) return nullptr;
    const auto state = toCopy != nullptr ? toCopy->keysplit.saveState() : nullptr;
    auto made = make (state.get());
    if (made == nullptr) return nullptr;

    made->name = unusedName();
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
    for (auto* old : fresh) old->retiring = true;
}

void Song::clear()
{
    std::vector<std::unique_ptr<Layout>> one;
    one.push_back (make (nullptr));
    one.front()->name = "Layout 1";
    replaceAll (std::move (one), 0);
    name = {};
}

//==============================================================================
std::unique_ptr<juce::XmlElement> Song::saveState() const
{
    auto xml = std::make_unique<juce::XmlElement> ("Song");
    xml->setAttribute ("format", 1);
    xml->setAttribute ("name", name);
    for (auto* l : order)
    {
        auto* e = xml->createNewChildElement ("Layout");
        e->setAttribute ("name", l->name);
        e->addChildElement (l->keysplit.saveState().release());
    }
    return xml;
}

bool Song::loadState (const juce::XmlElement& xml, int toSelect)
{
    std::vector<std::unique_ptr<Layout>> made;

    if (xml.hasTagName ("Song"))
    {
        for (auto* e : xml.getChildWithTagNameIterator ("Layout"))
        {
            const auto* k = e->getChildByName ("Keysplit");
            auto l = k != nullptr && (int) made.size() < maxLayouts ? make (k) : nullptr;
            if (l == nullptr) return false;
            l->name = e->getStringAttribute ("name");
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
            l->awake = false;
        }
    playing = nullptr;
    running = true;
}

void Song::stopped()
{
    running = false;
    for (auto& l : owned)
        if (l != nullptr) l->keysplit.stopped();
}

void Song::activate (Layout& l, int at)
{
    playing = &l;
    l.quietFor = 0;
    if (l.awake) return; // still ringing from before, and so up to date
    l.awake = true;

    // The wheels and pedals may have moved while it slept
    for (int c = 0; c < 120; ++c) // those above are commands, not positions
        if (controllers[(size_t) c] >= 0) l.midi.addEvent (juce::MidiMessage::controllerEvent (1, c, controllers[(size_t) c]), at);
    l.midi.addEvent (juce::MidiMessage::pitchWheel (1, bend), at);
}

void Song::render (juce::AudioBuffer<float>& out, const juce::MidiBuffer& in)
{
    out.clear();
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

    for (auto& v : visible)
    {
        auto* l = v.load();
        if (l == nullptr) continue;

        if (l->awake)
        {
            const auto loudest = l->keysplit.renderAdding (out, l->midi);
            if (l == playing || loudest > 1.0e-5f || pedalDown || l->keysplit.isKeyHeld())
                l->quietFor = 0;
            else if ((l->quietFor += n) > (int) (rate * 3.5)) // longer than any gap between echoes
                l->awake = false;
        }
        if (! l->awake && l != playing && l->retiring) v = nullptr; // nothing may touch it after here
    }
}

} // namespace ek
