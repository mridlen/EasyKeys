#pragma once

#include "Module.h"

namespace ek
{
class ObxfModule;
class SamplerModule;
class FmModule;
class InputModule;
class VocoderModule;
class OrganModule;
class LadderModule;
struct VoiceFeed;

/** An instrument or audio input followed by effects, in an order the player can change while playing. */
class Chain
{
public:
    enum class Source { instrument, audioInput };
    explicit Chain (Source = Source::instrument);

    /** The instrument that is in use. The others stay ready, with their own settings. */
    Module& instrument() const noexcept                 { return *instruments[(size_t) current.load()]; }
    ObxfModule& synth() const noexcept;
    SamplerModule& sampler() const noexcept;
    FmModule& fm() const noexcept;
    VocoderModule& vocoder() const noexcept;
    OrganModule& organ() const noexcept;
    LadderModule& ladder() const noexcept;
    InputModule& input() const noexcept; // the only one there is in a chain for an audio input
    void use (Module& instrument);

    int numEffects() const noexcept                     { return (int) effects.size(); }
    Module& effectAt (int position) const;
    void moveEffect (int from, int to);

    /** Clears the buffer and fills it with the chain's output. The vocoder hears `voices`. What
        there is before the effects goes to `dry`, in mono, if that is given. Audio thread. */
    void render (juce::AudioBuffer<float>&, juce::MidiBuffer&, const VoiceFeed& voices, float* dry = nullptr);
    void render (juce::AudioBuffer<float>&, juce::MidiBuffer&); // with nobody singing
    void prepare (double sampleRate, int maxBlock);

    std::unique_ptr<juce::XmlElement> saveState() const;
    void loadState (const juce::XmlElement&);

private:
    // The order is packed into one word, a byte for each slot, so that the audio thread
    // always sees a complete order.
    static int slot (juce::uint64 order, int position) { return (int) ((order >> (8 * position)) & 0xff); }
    void setOrder (const std::vector<int>&);
    std::vector<int> getOrder() const;
    int rotaryHome (const std::vector<int>& order) const;

    std::vector<std::unique_ptr<Module>> instruments, effects;
    std::atomic<int> current { 0 };
    std::atomic<juce::uint64> order { 0 };

    // Reordering swaps what each effect hears from one sample to the next, and so does
    // changing the instrument, so the output dips to silence around the change.
    juce::uint64 playingOrder = 0;
    int playingInstrument = 0;
    juce::SmoothedValue<float> duck { 1.0f };
};

} // namespace ek
