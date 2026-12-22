#pragma once

#include "../instruments/VocoderModule.h"

namespace ek
{

/** Gives the sound that goes through it the words of one of the song's audio inputs. */
class VocoderEffect final : public Module
{
public:
    static constexpr int maxBands = 40;

    VocoderEffect();

    std::vector<Page> panel() override;
    std::vector<FactoryPreset> factoryPresets() const override;
    juce::String status() const override;
    Remedy remedy() const override;

    int voice() const { return input->choiceIndex(); } // which of the song's inputs
    void setVoice (int i) { input->set ((float) i / (float) (VoiceFeed::max - 1)); }

    /** Before each block. An input's own effects don't hear the other inputs. Audio thread. */
    void listenTo (const VoiceFeed& f, bool isAfterKeys) { feed = f; afterKeys = isAfterKeys; }
    void prepareToPlay (double sampleRate, int maxBlock) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    void reset() override;

private:
    static constexpr int chunk = 16; // samples between updates of slow things
    using Bank = VocoderBands<maxBands>;
    static int bandsFor (int choice) { return choice == 0 ? 10 : choice == 1 ? 16 : choice == 2 ? 24 : 40; }
    void setBands (int count);
    void evenOut (float amount);

    Param *input, *bands, *smooth, *formant, *consonants, *even, *bright, *volume, *mix;
    std::atomic<int> heard { -1 }; // as for the Vocoder
    std::atomic<bool> afterKeys { true };
    std::array<std::atomic<float>, maxBands> shown {};
    std::atomic<int> numShown { 24 };

    // Audio thread
    VoiceFeed feed;
    float rate = 48000.0f;
    Bank bank;
    Bank::Bands loudness {}, balance {}, wanted {}; // of the sound that sings, in each band; and what evens it out
    float hissNow = 0.0f, hiss1 = 0.0f, hiss2 = 0.0f, presence = 0.0f;
    juce::uint32 seed = 1;
    juce::SmoothedValue<float> duck, loud, blend, there; // there: 1 while there is a voice at all
};

} // namespace ek
