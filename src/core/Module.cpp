#include "Module.h"

namespace ek
{

Module::Module (ModuleInfo i)
    : AudioProcessor (i.isInstrument
                          ? BusesProperties().withOutput ("Out", juce::AudioChannelSet::stereo())
                          : BusesProperties().withInput ("In", juce::AudioChannelSet::stereo())
                                             .withOutput ("Out", juce::AudioChannelSet::stereo())),
      info (std::move (i))
{
}

Param& Module::add (Param::Spec spec)
{
    auto* p = new Param (std::move (spec));
    addParameter (p); // takes ownership
    p->changes = &changes;
    paramList.push_back (p);
    paramMap[p->spec.id] = p;
    return *p;
}

Param* Module::findParam (const juce::String& id) const
{
    const auto it = paramMap.find (id);
    return it != paramMap.end() ? it->second : nullptr;
}

Param& Module::param (const juce::String& id) const
{
    auto* p = findParam (id);
    jassert (p != nullptr);
    return *p;
}

float Module::positionOf (const Param& p, float value)
{
    if (p.isDiscrete()) return value / (float) (p.spec.steps - 1);
    float lo = 0.0f, hi = 1.0f;
    for (int i = 0; i < 24; ++i) { const auto mid = 0.5f * (lo + hi); (p.spec.toNatural (mid) < value ? lo : hi) = mid; }
    return value <= p.spec.toNatural (0.0f) ? 0.0f : hi;
}

void Module::apply (const Settings& settings)
{
    replacing();
    for (auto* p : params()) p->reset();
    for (const auto& [id, value] : settings) { auto& p = param (id); p.set (positionOf (p, value)); }
    replaced();
}

void Module::prepare (double sampleRate, int maxBlock)
{
    setRateAndBufferSizeDetails (sampleRate, maxBlock);
    dry.setSize (2, maxBlock, false, false, true);
    wet.reset (sampleRate, 0.02);
    wet.setCurrentAndTargetValue (enabled ? 1.0f : 0.0f);
    prepareToPlay (sampleRate, maxBlock);
}

void Module::process (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    wet.setTargetValue (enabled.load (std::memory_order_relaxed) ? 1.0f : 0.0f);

    if (! wet.isSmoothing())
    {
        if (wet.getTargetValue() > 0.0f)
            processBlock (buffer, midi);
        else if (info.isInstrument)
            buffer.clear();
        return;
    }

    if (wet.getCurrentValue() == 0.0f && ! info.isInstrument)
        reset(); // coming back on: drop tails from before it was switched off

    const auto n = buffer.getNumSamples();
    for (int ch = 0; ch < 2; ++ch)
        if (info.isInstrument) dry.clear (ch, 0, n);
        else                   dry.copyFrom (ch, 0, buffer, ch, 0, n);

    // Fade the input as well as the output. Otherwise a delay line that starts out empty
    // would play the moment of switching on as a hard edge, later, and at full level.
    if (! info.isInstrument)
    {
        auto ramp = wet;
        ramp.applyGain (buffer, n);
    }

    processBlock (buffer, midi);

    auto* l = buffer.getWritePointer (0);
    auto* r = buffer.getWritePointer (1);
    for (int i = 0; i < n; ++i)
    {
        const auto w = wet.getNextValue();
        l[i] = dry.getSample (0, i) + w * (l[i] - dry.getSample (0, i));
        r[i] = dry.getSample (1, i) + w * (r[i] - dry.getSample (1, i));
    }
}

std::unique_ptr<juce::XmlElement> Module::saveState() const
{
    auto xml = std::make_unique<juce::XmlElement> ("Module");
    xml->setAttribute ("id", info.id);
    xml->setAttribute ("enabled", enabled.load());
    if (cameWithSound) xml->setAttribute ("withSound", true);
    onOff.saveLearned (*xml, "onCc");
    for (auto* p : paramList)
    {
        auto* e = xml->createNewChildElement ("Param");
        e->setAttribute ("id", p->spec.id);
        e->setAttribute ("value", p->get());
        p->saveLearned (*e, "cc");
    }
    saveExtra (*xml);
    return xml;
}

void Module::loadState (const juce::XmlElement& xml, bool keepsLearned)
{
    // Start from defaults so that a parameter added in a later version, and therefore
    // missing from the file, does not keep the previous sound's value.
    std::unordered_map<juce::String, float> values;
    keepsLearned = keepsLearned && ! xml.hasAttribute ("onCc");
    replacing();
    for (auto* e : xml.getChildWithTagNameIterator ("Param"))
    {
        values[e->getStringAttribute ("id")] = (float) e->getDoubleAttribute ("value");
        keepsLearned = keepsLearned && ! e->hasAttribute ("cc");
    }

    for (auto* p : paramList)
    {
        const auto it = values.find (p->spec.id);
        p->set (it != values.end() && std::isfinite (it->second) ? it->second : p->spec.defaultValue);
    }

    if (! keepsLearned)
    {
        forgetLearned();
        for (auto* e : xml.getChildWithTagNameIterator ("Param"))
            if (auto* p = findParam (e->getStringAttribute ("id"))) p->loadLearned (*e, "cc");
        onOff.loadLearned (xml, "onCc");
    }

    enabled = xml.getBoolAttribute ("enabled", true);
    cameWithSound = xml.getBoolAttribute ("withSound", false);
    loadExtra (xml);
    replaced();
    ++changes;
}

void Module::getStateInformation (juce::MemoryBlock& block)
{
    copyXmlToBinary (*saveState(), block);
}

void Module::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        loadState (*xml);
}

} // namespace ek
