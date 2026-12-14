#pragma once

#include "../core/Module.h"

namespace ek
{
class SampleBank;

/** Plays recordings of real instruments, streamed from disk. */
class SamplerModule final : public Module
{
public:
    SamplerModule();
    ~SamplerModule() override;

    std::vector<Page> panel() override;
    juce::String status() const override;
    Remedy remedy() const override;
    juce::String madeBy() const override;

    /** Which instrument to play, by the name of its folder. Message thread. */
    void setBank (const juce::String& id);
    const SampleBank* bank() const noexcept { return wanted.load(); }

    int voicesPlaying() const noexcept { return playing.load(); }

    void prepareToPlay (double sampleRate, int maxBlock) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    void reset() override; // silence

protected:
    void saveExtra (juce::XmlElement&) const override;
    void loadExtra (const juce::XmlElement&) override;

private:
    float loudnessAt (float velocity) const; // dB to add to the recording
    struct Engine;
    std::unique_ptr<Engine> engine;
    std::atomic<const SampleBank*> wanted { nullptr };
    std::atomic<int> playing { 0 };
    Param *dynamics, *tone, *width, *attack, *release, *keyNoise, *tune, *depth, *speed, *volume;
};

} // namespace ek
