#pragma once

#include "DxVoice.h"
#include "../core/Module.h"

namespace ek
{

/** Six-operator FM synth that plays DX7 sounds, built on the msfa engine from Dexed. */
class FmModule final : public Module
{
public:
    FmModule();
    ~FmModule() override;

    std::vector<Page> panel() override;
    juce::String madeBy() const override { return "msfa by Raph Levien and Dexed by Pascal Gauthier"; }

    void load (const DxVoice&, float volumeInDb = 0.0f); // replaces every setting
    DxVoice voice() const;      // as set, without the performance controls

    void prepareToPlay (double sampleRate, int maxBlock) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    void reset() override; // silence

private:
    void fillRaw (juce::uint8* to) const; // 156 values for the engine, performance controls included
    float waveAt (float x) const;
    float envelopeAt (const juce::String& prefix, float x) const;
    void drawAlgorithm (juce::Graphics&, juce::Rectangle<float>) const;

    struct Engine;
    std::unique_ptr<Engine> engine;
    std::array<Param*, 145> values {}; // in DX7 order
    std::array<Param*, 6> on {};       // operator 1 first
    Param *bright, *attack, *release, *volume;
};

} // namespace ek
