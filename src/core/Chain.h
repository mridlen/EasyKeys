#pragma once

#include "Module.h"

namespace ek
{
class ObxfModule;

/** An instrument followed by effects, in an order the player can change while playing. */
class Chain
{
public:
    Chain();

    Module& instrument() const noexcept                 { return *modules.front(); }
    ObxfModule& synth() const noexcept;
    int numEffects() const noexcept                     { return (int) modules.size() - 1; }
    Module& effectAt (int position) const;
    void moveEffect (int from, int to);

    /** Clears the buffer and fills it with the chain's output. Audio thread. */
    void render (juce::AudioBuffer<float>&, juce::MidiBuffer&);
    void prepare (double sampleRate, int maxBlock);

    std::unique_ptr<juce::XmlElement> saveState() const;
    void loadState (const juce::XmlElement&);

private:
    // The order is packed into one word, a byte for each slot, so that the audio thread
    // always sees a complete order.
    static int slot (juce::uint64 order, int position) { return (int) ((order >> (8 * position)) & 0xff); }
    void setOrder (const std::vector<int>&);
    std::vector<int> getOrder() const;

    std::vector<std::unique_ptr<Module>> modules; // [0] is the instrument
    std::atomic<juce::uint64> order { 0 };

    // Reordering swaps what each effect hears from one sample to the next, so the output
    // dips to silence around the change.
    juce::uint64 playingOrder = 0;
    juce::SmoothedValue<float> duck { 1.0f };
};

} // namespace ek
