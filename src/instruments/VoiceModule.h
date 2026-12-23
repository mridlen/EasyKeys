#pragma once

#include "../core/Module.h"
#include "Speech.h"

namespace ek
{

/** A computer voice of the old school: words are turned into the sounds of English by rules, and each sound is made
    by a buzz and a hiss through the resonances of a throat and mouth. The keys sing it, a syllable for each, or say
    all of it. Nothing is recorded and nothing is learned from anybody's voice. */
class VoiceModule final : public Module
{
public:
    static constexpr int numVoices = 8, mostSyllables = 512, firstResetKey = 21, numResetKeys = 88;

    VoiceModule();

    std::vector<Page> panel() override;

    void prepareToPlay (double sampleRate, int maxBlock) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    void reset() override; // silence
    bool isBusy() const noexcept override; // it may be between two words

    /** What it sings. Message thread. */
    void setWords (const juce::String&);
    juce::String words() const { return text; }
    static constexpr int mostLetters = 4000;

    /** Which syllable the next key sings. */
    int nextSyllable() const noexcept { return shownNext.load (std::memory_order_relaxed); }

protected:
    void saveExtra (juce::XmlElement&) const override;
    void loadExtra (const juce::XmlElement&) override;

private:
    /** Where the mouth is, how much of the voice and how much noise there is. */
    struct Mouth
    {
        float f1 = 500, f2 = 1500, f3 = 2500, voice = 0, breath = 0, hiss = 0, hissHz = 5000, hissWidth = 3000, nose = 0;
    };
    struct Step { Mouth goal; float ms = 0, quick = 12; bool holds = false; float lift = 0.0f; }; // quick: how fast it gets there, in ms
    struct Resonance
    {
        float a = 1, b = 0, c = 0, y1 = 0, y2 = 0;
        void set (float hz, float width, float rate);
        float next (float x) { const auto y = a * x + b * y1 + c * y2; y2 = y1; y1 = y; return y; }
    };
    static constexpr int mostSteps = 48, singers = 5, chunk = 16;
    struct Singer
    {
        float phase = 0, apart = 0, drift = 0, last = 0, low = 0, left = 0.7f, right = 0.7f;
        Resonance throat[6];
    };
    struct Voice
    {
        std::array<Step, mostSteps> steps;
        int numSteps = 0, at = 0, key = -1;
        float left = 0;                 // of this step, in samples
        bool down = false, sounding = false, speaking = false, held = false;
        juce::int64 since = 0;
        Mouth now;
        float pitch = 60, to = 60, velocity = 0.8f, loud = 0, lift = 0, liftNow = 0;
        float vibratoAge = 0;
        speech::Syllable syllable;
        std::array<Singer, singers> singer;
        Resonance hiss, hiss2;
        int nextToSay = 0;              // which syllable comes after the steps there are, when speaking
        float said = 0;                 // how far the phrase has got, for its melody
    };

    struct Script { std::vector<speech::Syllable> syllables; };

    void handle (const juce::MidiMessage&);
    void noteOn (int key, float velocity);
    void letGo (Voice&);
    void startOver();
    void begin (Voice&, const speech::Syllable&, bool joined);
    void speakOn (Voice&);
    void addStep (Voice&, const Step&);
    void addSound (Voice&, speech::Sound, const speech::Syllable&, float speed);
    Mouth mouthFor (speech::Sound, bool end) const;
    void render (Voice&, float* l, float* r, int n);
    float random();

    Param *mode, *play, *size, *speed, *crisp, *natural, *finish, *breath, *tension, *glide, *vibrato, *vibratoRate, *vibratoDelay,
          *choir, *spread, *attack, *release, *bendRange, *wheelTo, *resetKey, *startAgain, *volume;

    juce::String text;
    std::vector<speech::Syllable> forPanel; // message thread
    juce::SpinLock scriptLock;
    std::unique_ptr<Script> script, waiting; // the audio thread's, and what the message thread has for it
    bool isNew = false;

    // Audio thread
    std::array<Voice, numVoices> voices;
    float rate = 48000, bend = 0, wheel = 0, lfo = 0;
    int next = 0, lastSyllable = 0;
    juce::int64 clockNow = 0, lastStart = -1000000;
    bool pedal = false, wasStartAgain = false;
    juce::uint32 seed = 3;
    juce::SmoothedValue<float> loud;
    std::atomic<int> shownNext { 0 }, sounding { 0 };
};

struct VoiceSound { const char *name, *category, *words; Module::Settings settings; };
const std::vector<VoiceSound>& voiceSounds();

} // namespace ek
