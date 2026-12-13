#pragma once

#include "../core/Module.h"

namespace ek
{

/** Analog polysynth in the Oberheim OB-X / OB-Xa tradition, built on the OB-Xf engine. */
class ObxfModule final : public Module
{
public:
    ObxfModule();
    ~ObxfModule() override;

    std::vector<Page> panel() override;
    juce::String madeBy() const override { return "OB-Xf by the Surge Synth Team"; }

    /** Loads the contents of an OB-Xf .fxp file. Returns false, changing nothing, if the
        data isn't one. */
    bool loadFxp (const void* data, size_t size);

    void prepareToPlay (double sampleRate, int maxBlock) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    void reset() override; // silence

protected:
    void saveExtra (juce::XmlElement&) const override;
    void loadExtra (const juce::XmlElement&) override;

private:
    float filterResponse (float x) const;
    float lfoShape (const juce::String& prefix, float x) const;

    struct Engine;
    std::unique_ptr<Engine> engine;
};

} // namespace ek
