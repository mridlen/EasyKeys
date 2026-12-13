#pragma once

#include "../core/Module.h"

namespace ek
{

/** What the sound card delivers for one block. Channels may be missing. */
struct AudioFeed
{
    const float* const* channels = nullptr;
    int count = 0;

    const float* channel (int i) const { return i >= 0 && i < count ? channels[i] : nullptr; }
};

/** First in the chain of an audio input: picks the socket, then gain, low cut, gate and
    compressor. It takes the place an instrument has in other chains. */
class InputModule final : public Module
{
public:
    static constexpr int numMono = 8, numPairs = 4;

    InputModule();

    std::vector<Page> panel() override;
    juce::String status() const override;

    int source() const;       // 0 to 7 for one socket, then pairs
    void setSource (int);
    float takePeak() { return peak.exchange (0.0f); } // after the gain, before the rest

    void listenTo (const AudioFeed& f) { feed = f; } // before each block. Audio thread.
    void prepareToPlay (double sampleRate, int maxBlock) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    void reset() override;

private:
    float compressed (float db) const; // level out for level in

    Param *input, *gain, *lowCut, *gate, *comp;
    AudioFeed feed;
    std::atomic<int> connected { -1 }; // sockets there are; -1 until sound has run
    std::atomic<float> peak { 0.0f };

    // Audio thread
    int playing = 0;
    juce::SmoothedValue<float> level, duck, amount;
    float cut = 20.0f;
    float s1[2] {}, s2[2] {};             // low cut
    float heard = 0.0f, opening = 1.0f;   // gate
    int hold = 0;
    bool open = true;
    float loudness = 0.0f;                // compressor
};

} // namespace ek
