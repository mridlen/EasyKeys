#include "Chain.h"
#include "../effects/Effects.h"
#include "../effects/InputModule.h"
#include "../effects/Rotary.h"
#include "../instruments/FmModule.h"
#include "../instruments/LadderModule.h"
#include "../instruments/ObxfModule.h"
#include "../instruments/OrganModule.h"
#include "../instruments/SamplerModule.h"
#include "../instruments/VocoderModule.h"

namespace ek
{

Chain::Chain (Source source)
{
    if (source == Source::audioInput)
    {
        instruments.push_back (std::make_unique<InputModule>());
    }
    else
    {
        instruments.push_back (std::make_unique<ObxfModule>());
        instruments.push_back (std::make_unique<SamplerModule>());
        instruments.push_back (std::make_unique<FmModule>());
        instruments.push_back (std::make_unique<VocoderModule>());
        instruments.push_back (std::make_unique<OrganModule>());
        instruments.push_back (std::make_unique<LadderModule>());
    }

    effects.push_back (createDrive());
    effects.push_back (createEq());
    effects.push_back (createChorus());
    effects.push_back (createRotary());
    effects.push_back (createDelay());
    effects.push_back (createReverb());
    for (auto& e : effects) e->enabled = source == Source::instrument && e->info.id == "reverb";

    std::vector<int> natural;
    for (int i = 0; i < numEffects(); ++i) natural.push_back (i);
    setOrder (natural);
    playingOrder = order;
}

ObxfModule& Chain::synth() const noexcept      { return static_cast<ObxfModule&> (*instruments[0]); }
SamplerModule& Chain::sampler() const noexcept { return static_cast<SamplerModule&> (*instruments[1]); }
FmModule& Chain::fm() const noexcept           { return static_cast<FmModule&> (*instruments[2]); }
VocoderModule& Chain::vocoder() const noexcept { return static_cast<VocoderModule&> (*instruments[3]); }
OrganModule& Chain::organ() const noexcept     { return static_cast<OrganModule&> (*instruments[4]); }
LadderModule& Chain::ladder() const noexcept     { return static_cast<LadderModule&> (*instruments[5]); }
InputModule& Chain::input() const noexcept     { return static_cast<InputModule&> (*instruments[0]); }

void Chain::use (Module& m)
{
    for (size_t i = 0; i < instruments.size(); ++i)
        if (instruments[i].get() == &m) current = (int) i;
}

Module& Chain::effectAt (int position) const { return *effects[(size_t) slot (order, position)]; }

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
    for (auto* group : { &instruments, &effects })
        for (auto& m : *group) m->prepare (sampleRate, maxBlock);
    duck.reset (sampleRate, 0.008);
    duck.setCurrentAndTargetValue (1.0f);
    playingOrder = order;
    playingInstrument = current;
}

void Chain::render (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) { render (buffer, midi, {}); }

void Chain::render (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi, const VoiceFeed& voices, float* dry)
{
    const auto wantedOrder = order.load();
    const auto wantedInstrument = current.load();
    const auto settled = [&] { return wantedOrder == playingOrder && wantedInstrument == playingInstrument; };
    if (! settled() && duck.getTargetValue() == 1.0f)
    {
        duck.setTargetValue (0.0f);
    }
    else if (! settled() && ! duck.isSmoothing())
    {
        if (wantedInstrument != playingInstrument) instruments[(size_t) playingInstrument]->reset(); // or it would resume where it left off
        playingOrder = wantedOrder;
        playingInstrument = wantedInstrument;
    }
    if (settled() && duck.getTargetValue() == 0.0f)
        duck.setTargetValue (1.0f);

    buffer.clear();
    auto& source = *instruments[(size_t) playingInstrument];
    if (source.info.id == "vocoder") static_cast<VocoderModule&> (source).listenTo (voices);
    source.process (buffer, midi);
    if (duck.isSmoothing())
    {
        auto ramp = duck; // what goes into the effects must be seamless too: they remember it
        ramp.applyGain (buffer, buffer.getNumSamples());
    }
    if (dry != nullptr)
        for (int i = 0; i < buffer.getNumSamples(); ++i) dry[i] = 0.5f * (buffer.getSample (0, i) + buffer.getSample (1, i));
    for (int i = 0; i < numEffects(); ++i)
        effects[(size_t) slot (playingOrder, i)]->process (buffer, midi);

    duck.applyGain (buffer, buffer.getNumSamples());
}

/** Where the rotary speaker belongs when nobody has moved it: right after the chorus. */
int Chain::rotaryHome (const std::vector<int>& v) const
{
    for (size_t i = 0; i < v.size(); ++i)
        if (effects[(size_t) v[i]]->info.id == "chorus") return (int) i + 1;
    return (int) v.size();
}

/** It came later than the other effects. While it is untouched it isn't written, so that older
    songs and sounds still match their files. */
static bool isUntouched (const Module& m)
{
    const auto& all = m.params();
    return ! m.enabled && std::all_of (all.begin(), all.end(), [] (auto* p) { return p->get() == p->spec.defaultValue; });
}

std::unique_ptr<juce::XmlElement> Chain::saveState() const
{
    auto xml = std::make_unique<juce::XmlElement> ("Chain");
    xml->setAttribute ("format", 1);
    xml->addChildElement (instrument().saveState().release());
    const auto now = getOrder();
    const auto home = rotaryHome (now);
    for (int i = 0; i < numEffects(); ++i)
        if (const auto& m = *effects[(size_t) now[(size_t) i]]; m.info.id != "rotary" || i != home || ! isUntouched (m))
            xml->addChildElement (m.saveState().release());
    return xml;
}

void Chain::loadState (const juce::XmlElement& xml)
{
    std::vector<int> newOrder;
    for (auto* e : xml.getChildWithTagNameIterator ("Module"))
    {
        const auto id = e->getStringAttribute ("id");
        for (auto& m : instruments)
            if (m->info.id == id) { m->loadState (*e); use (*m); }
        for (int i = 0; i < numEffects(); ++i)
            if (effects[(size_t) i]->info.id == id && std::find (newOrder.begin(), newOrder.end(), i) == newOrder.end())
            {
                effects[(size_t) i]->loadState (*e);
                newOrder.push_back (i);
            }
    }

    // Effects the file doesn't know about go to the end, switched off
    int rotary = -1;
    for (int i = 0; i < numEffects(); ++i)
        if (std::find (newOrder.begin(), newOrder.end(), i) == newOrder.end())
        {
            auto& m = *effects[(size_t) i];
            m.enabled = false;
            if (m.info.id != "rotary") { newOrder.push_back (i); continue; }
            for (auto* p : m.params()) p->reset();
            rotary = i;
        }
    if (rotary >= 0) newOrder.insert (newOrder.begin() + rotaryHome (newOrder), rotary);
    setOrder (newOrder);
}

} // namespace ek
