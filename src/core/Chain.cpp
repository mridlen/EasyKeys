#include "Chain.h"
#include "../effects/Effects.h"
#include "../instruments/ObxfModule.h"

namespace ek
{

Chain::Chain()
{
    modules.push_back (std::make_unique<ObxfModule>());
    modules.push_back (createDrive());
    modules.push_back (createEq());
    modules.push_back (createChorus());
    modules.push_back (createDelay());
    modules.push_back (createReverb());

    for (size_t i = 1; i < modules.size(); ++i)
        modules[i]->enabled = modules[i]->info.id == "reverb";

    std::vector<int> natural;
    for (int i = 1; i <= numEffects(); ++i) natural.push_back (i);
    setOrder (natural);
    playingOrder = order;
}

ObxfModule& Chain::synth() const noexcept { return static_cast<ObxfModule&> (*modules.front()); }

Module& Chain::effectAt (int position) const { return *modules[(size_t) slot (order, position)]; }

std::vector<int> Chain::getOrder() const
{
    std::vector<int> v;
    for (int i = 0; i < numEffects(); ++i) v.push_back (slot (order, i));
    return v;
}

void Chain::setOrder (const std::vector<int>& v)
{
    juce::uint64 packed = 0;
    for (size_t i = 0; i < v.size(); ++i) packed |= (juce::uint64) v[i] << (8 * i);
    order = packed;
}

void Chain::moveEffect (int from, int to)
{
    auto v = getOrder();
    if (from == to || ! juce::isPositiveAndBelow (from, (int) v.size()) || ! juce::isPositiveAndBelow (to, (int) v.size()))
        return;
    const auto moved = v[(size_t) from];
    v.erase (v.begin() + from);
    v.insert (v.begin() + to, moved);
    setOrder (v);
}

void Chain::prepare (double sampleRate, int maxBlock)
{
    for (auto& m : modules) m->prepare (sampleRate, maxBlock);
    duck.reset (sampleRate, 0.008);
    duck.setCurrentAndTargetValue (1.0f);
    playingOrder = order;
}

void Chain::render (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const auto wanted = order.load();
    if (wanted != playingOrder && duck.getTargetValue() == 1.0f)
        duck.setTargetValue (0.0f);
    else if (wanted != playingOrder && ! duck.isSmoothing())
        playingOrder = wanted;
    if (wanted == playingOrder && duck.getTargetValue() == 0.0f)
        duck.setTargetValue (1.0f);

    buffer.clear();
    modules.front()->process (buffer, midi);
    if (duck.isSmoothing())
    {
        auto ramp = duck; // what goes into the effects must be seamless too: they remember it
        ramp.applyGain (buffer, buffer.getNumSamples());
    }
    for (int i = 0; i < numEffects(); ++i)
        modules[(size_t) slot (playingOrder, i)]->process (buffer, midi);

    duck.applyGain (buffer, buffer.getNumSamples());
}

std::unique_ptr<juce::XmlElement> Chain::saveState() const
{
    auto xml = std::make_unique<juce::XmlElement> ("Chain");
    xml->setAttribute ("format", 1);
    xml->addChildElement (instrument().saveState().release());
    for (int i = 0; i < numEffects(); ++i)
        xml->addChildElement (effectAt (i).saveState().release());
    return xml;
}

void Chain::loadState (const juce::XmlElement& xml)
{
    std::vector<int> newOrder;
    for (auto* e : xml.getChildWithTagNameIterator ("Module"))
        for (int i = 0; i < (int) modules.size(); ++i)
            if (modules[(size_t) i]->info.id == e->getStringAttribute ("id")
                && std::find (newOrder.begin(), newOrder.end(), i) == newOrder.end())
            {
                modules[(size_t) i]->loadState (*e);
                if (i > 0) newOrder.push_back (i);
            }

    // Effects the file doesn't know about go to the end, switched off
    for (int i = 1; i <= numEffects(); ++i)
        if (std::find (newOrder.begin(), newOrder.end(), i) == newOrder.end())
        {
            modules[(size_t) i]->enabled = false;
            newOrder.push_back (i);
        }
    setOrder (newOrder);
}

} // namespace ek
