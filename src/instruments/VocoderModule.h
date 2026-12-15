#pragma once

#include "../core/Module.h"

namespace ek
{

/** The song's audio inputs as an instrument can listen to them: after gain, gate and compressor,
    before any effects, and whether or not they are muted in the mixer. */
struct VoiceFeed
{
    static constexpr int max = 4;
    std::array<const float*, max> signal {}; // in the song's order, one block each
    int count = 0;
    bool live = false; // signals are missing while inputs are switched off

    // The song's clock at the start of the block, for arpeggiators. Without a song the beat is below 0.
    double tempo = 120.0, beat = -1.0;
    bool isPlayed = true; // false for a layout that has been switched away from, and only rings out
};

/** Gives the keys the words of an audio input. Both the voice and a small synth go through a
    row of narrow filters; how loud the voice is in each sets how loud the synth is there. */
class VocoderModule final : public Module
{
public:
    static constexpr int maxBands = 24, numVoices = 12;

    VocoderModule();

    std::vector<Page> panel() override;
    juce::String status() const override;
    Remedy remedy() const override;

    int voice() const { return input->choiceIndex(); } // which of the song's inputs
    void setVoice (int i) { input->set ((float) i / (float) (VoiceFeed::max - 1)); }

    void listenTo (const VoiceFeed& f) { feed = f; } // before each block. Audio thread.
    void prepareToPlay (double sampleRate, int maxBlock) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    void reset() override; // silence

private:
    using Bands = std::array<float, maxBands>;

    /** Two band-pass filters in a row for every band. */
    struct Filters
    {
        Bands a1 {}, a2 {}, a3 {}, peak {};
        void tune (int band, float hz, float q, float sampleRate);
    };
    struct Memory
    {
        Bands s1 {}, s2 {}, s3 {}, s4 {};
        void run (const Filters&, float in, Bands& out, int count);
    };
    struct Note
    {
        int key = -1, channel = 0;
        bool down = false, pedalled = false;
        juce::uint32 age = 0;
        float level = 0.0f, loudness = 0.0f;
        std::array<float, 4> phase {}; // centre, left, right, an octave below
    };

    void handle (const juce::MidiMessage&);
    void playNotes (float* left, float* right, int n);
    void setBands (int count);
    void tuneSynth();
    void drawBands (juce::Graphics&, juce::Rectangle<float>) const;
    static int bandsFor (int choice) { return choice == 0 ? 10 : choice == 1 ? 16 : 24; }

    Param *input, *bands, *smooth, *formant, *consonants, *shape, *thick, *low, *breath, *bright, *attack, *release, *volume;
    std::atomic<int> heard { -1 }; // inputs there are, times two, plus one if they are live; -1 until sound has run
    std::array<std::atomic<float>, maxBands> shown {};
    std::atomic<int> numShown { 16 };

    // Audio thread
    VoiceFeed feed;
    float rate = 48000.0f;
    int count = 16;
    float quality = 1.0f;
    Bands hz {}, gain {}, rise {}, follow {}, level {};
    Filters hearing, speaking;
    Memory ear, mouthL, mouthR;
    std::array<Note, numVoices> notes;
    juce::uint32 clock = 0;
    bool pedal = false;
    float bend = 0.0f, wheel = 0.0f, vibrato = 0.0f;
    float shift = 0.0f, tilt = 0.5f;                    // as the filters are tuned now
    float shapeNow = 0.0f, thickNow = 0.0f, lowNow = 0.0f, breathNow = 0.0f, hissNow = 0.0f; // gliding to the knobs
    float hiss1 = 0.0f, hiss2 = 0.0f, presence = 0.0f;
    juce::uint32 seed = 1;
    juce::SmoothedValue<float> duck, loud;
};

/** A sound for it. Settings are normalised; the rest keep their defaults. */
struct VocoderSound
{
    const char* name;
    std::vector<std::pair<const char*, float>> settings;
};
const std::vector<VocoderSound>& vocoderSounds();

} // namespace ek
