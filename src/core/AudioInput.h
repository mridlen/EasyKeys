#pragma once

#include "Chain.h"
#include "../effects/InputModule.h"
#include "../instruments/VocoderModule.h" // VoiceFeed, for the clock

namespace ek
{

/** A microphone, guitar or other live source: its own chain of effects, and a channel in the
    song's mixer. It belongs to the song, so it carries on when the layout changes. */
class AudioInput final : public Module
{
public:
    enum class Kind { voice, guitar, other, bass };

    AudioInput();

    Chain chain { Chain::Source::audioInput };
    juce::String name; // message thread only

    void setUp (Kind); // a starting point

    float takePeak() { return peak.exchange (0.0f); }

    std::vector<Page> panel() override { return {}; }
    void prepareToPlay (double, int) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
    using AudioProcessor::processBlock;

protected:
    void saveExtra (juce::XmlElement&) const override;
    void loadExtra (const juce::XmlElement&) override;

private:
    friend class Song;

    // As for the parts of a keysplit: retiring -> free on the audio thread, once faded out
    enum class State { free, live, retiring };
    std::atomic<State> state { State::free };

    /** False if it is free. Otherwise dry() is then what a vocoder hears. */
    bool renderAdding (juce::AudioBuffer<float>& out, const AudioFeed&, bool live, const VoiceFeed& clock, juce::MidiBuffer& controllers); // clock: the song's tempo and beat
    const float* dry() const { return buffer.getReadPointer (2); }
    std::atomic<int> position { -1 }; // among the song's inputs

    Param *level, *pan, *mute;
    juce::AudioBuffer<float> buffer;
    juce::SmoothedValue<float> left, right;
    std::atomic<float> peak { 0.0f };
};

} // namespace ek
