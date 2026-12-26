#include "AudioInput.h"
#include "../instruments/VocoderModule.h"

namespace ek
{

AudioInput::AudioInput() : Module ({ "audioInput", "Audio input", {}, 0xff6fdcb4, true })
{
    level = &add (Param::fader ("level", "Level"));
    pan = &add (Param::balance ("pan", "Pan"));
    mute = &add (Param::toggle ("mute", "Mute", false));
}

void AudioInput::setUp (Kind kind)
{
    auto& in = chain.input();
    const auto effect = [this] (const juce::String& id) -> Module*
    {
        for (int i = 0; i < chain.numEffects(); ++i) if (chain.effectAt (i).info.id == id) return &chain.effectAt (i);
        return nullptr;
    };
    if (kind == Kind::other) return;
    if (kind == Kind::guitar || kind == Kind::bass)
    {
        // Something to play through at once: a board of pedals into an amplifier
        while (chain.numEffects() > 0) chain.removeEffect (0);
        const auto isBass = kind == Kind::bass;
        auto& board = *chain.addEffect ("pedalboard", 0);
        for (const auto& p : board.factoryPresets()) if (p.name == (isBass ? "Bass, Everyday" : "First Board")) board.applyPreset (p);
        auto& amp = *chain.addEffect ("amp", 1);
        for (const auto& p : amp.factoryPresets()) if (p.name == (isBass ? "Clean Bass" : "Chiming Combo")) amp.applyPreset (p);
        chain.addEffect ("limiter", 2);
        return;
    }
    in.param ("comp").set (0.4f);
    in.param ("lowCut").set (0.55f); // about 100 Hz, below any voice
    if (auto* r = effect ("reverb"))
    {
        r->param ("mix").set (0.18f);
        r->enabled = true;
    }
}

void AudioInput::prepareToPlay (double sampleRate, int maxBlock)
{
    chain.prepare (sampleRate, maxBlock);
    buffer.setSize (3, maxBlock);
    for (auto* s : { &left, &right })
    {
        s->reset (sampleRate, 0.02);
        s->setCurrentAndTargetValue (0.0f);
    }
}

bool AudioInput::renderAdding (juce::AudioBuffer<float>& out, const AudioFeed& feed, bool isLive, const VoiceFeed& songClock, juce::MidiBuffer& controllers)
{
    VoiceFeed clockFeed; // only the clock: an input's own effects don't listen to the others
    clockFeed.tempo = songClock.tempo;
    clockFeed.beat = songClock.beat;
    const auto now = state.load();
    if (now == State::free) return false;

    const auto gain = now == State::live && isLive && ! mute->isOn() ? level->natural() : 0.0f;
    const auto p = pan->natural();
    left.setTargetValue (gain * juce::jmin (1.0f, 1.0f - p));
    right.setTargetValue (gain * juce::jmin (1.0f, 1.0f + p));

    if (now == State::retiring && ! left.isSmoothing() && ! right.isSmoothing())
    {
        state = State::free; // nothing may touch this input after here
        return false;
    }

    // Runs even while it can't be heard, so that its level can be set beforehand
    const auto n = out.getNumSamples();
    juce::AudioBuffer<float> view (buffer.getArrayOfWritePointers(), 2, n);
    chain.input().listenTo (feed);
    chain.render (view, controllers, clockFeed, buffer.getWritePointer (2));
    left.applyGain (view.getWritePointer (0), n);
    right.applyGain (view.getWritePointer (1), n);

    const auto loudest = view.getMagnitude (0, n);
    if (loudest > peak.load (std::memory_order_relaxed)) peak = loudest;
    for (int ch = 0; ch < 2; ++ch) out.addFrom (ch, 0, view, ch, 0, n);
    return true;
}

void AudioInput::saveExtra (juce::XmlElement& xml) const
{
    xml.setAttribute ("name", name);
    xml.addChildElement (chain.saveState().release());
}

void AudioInput::loadExtra (const juce::XmlElement& xml)
{
    name = xml.getStringAttribute ("name", "Input");
    if (auto* c = xml.getChildByName ("Chain")) chain.loadState (*c);
}

} // namespace ek
