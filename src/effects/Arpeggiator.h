#pragma once

#include "../core/Module.h"
#include "../core/StepsDue.h"
#include "../instruments/VocoderModule.h" // for VoiceFeed, which brings the song's clock

namespace ek
{

/** Plays the keys that are held one after another, in time with the song. It goes before the
    instrument of a sound, and is saved with it.

    The first note plays as the key goes down, so that nothing waits; the others fall on the
    song's beat, which the click and every other arpeggiator share. */
class Arpeggiator final : public Module
{
public:
    Arpeggiator();

    static constexpr int maxKeys = 32;

    //==============================================================================
    /** The player's own pattern: a grid of steps against the notes held, lowest first. A row past
        the notes that are held goes round them again an octave up, so one key can play a pattern too. */
    static constexpr int maxSteps = 64, rows = 8, patternMode = 6;
    struct Step
    {
        int notes = 0;      // a bit for each row
        int loudness = 100; // percent of how hard the key was played, 10 to 150
        bool tie = false;   // its notes hold on into the next step
        int octave = 0;     // -2 to 2
        int chance = 100;   // percent
        bool slide = false;  // its notes last until the next ones have begun, which a synth of one note glides between
        bool accent = false; // as hard as a key can be struck
        bool operator== (const Step&) const = default;
    };
    struct ReadyMade { juce::String name; int length; std::vector<Step> steps; };

    Step getStep (int index) const;
    void setStep (int index, Step); // message thread, as are the two below
    int patternLength() const { return steps->choiceIndex() + 1; }
    void setPatternLength (int);
    void usePattern (const ReadyMade&); // and switches to it, unless the order already goes to its rhythm
    bool usesPattern() const { return mode->choiceIndex() == patternMode || rhythm->isOn(); }
    static const std::vector<ReadyMade>& readyMade(); // the first is what it starts with
    int playingStep() const noexcept { return shown.load (std::memory_order_relaxed); } // -1 when it is not playing one

    /** What the other orders would play for C, E and G. */
    void draw (juce::Graphics&, juce::Rectangle<float>);

    std::vector<Page> panel() override;
    void prepareToPlay (double sampleRate, int maxBlock) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
    using AudioProcessor::processBlock;

    /** Replaces the keys in the buffer with the notes of the pattern, or passes them on while it is
        switched off. Audio thread. */
    void run (juce::MidiBuffer&, int samples, const VoiceFeed&);
    bool isUntouched() const; // off, as it first was
    bool isBusy() const noexcept override { return numKeys > 0 && wasOn; } // goes on without a key, when held

    /** Which notes it plays, and in what order, for keys in the order they were struck. For the
        picture, and tests. */
    static std::vector<std::vector<int>> pattern (std::vector<int> keys, int mode, int octaves, int steps);

private:
    struct Key { int note = 0; juce::uint8 velocity = 100; bool isDown = false, isPedalled = false; };

    void take (const juce::MidiMessage&, int at, juce::MidiBuffer& out);
    void start (int at, juce::MidiBuffer& out);
    /** joining: plays the first step again for a key of the same chord that came a moment after
        the first, changing only the notes that differ. */
    void playStep (int at, juce::MidiBuffer& out, bool joining = false);
    void playPatternStep (int at, juce::MidiBuffer& out, bool joining);
    void sound (const std::array<bool, 128>& next, const std::array<juce::uint8, 128>& loudness, int at, juce::MidiBuffer&, bool keep, bool overlap = false);
    void saveExtra (juce::XmlElement&) const override;
    void loadExtra (const juce::XmlElement&) override;
    static juce::uint32 pack (const Step&) noexcept;
    static Step unpack (juce::uint32) noexcept;
    bool isFirstPattern() const;
    void endNotes (int at, juce::MidiBuffer& out);
    void removeKey (int index);
    void releaseUp(); // what is no longer held by a finger, the pedal or Hold
    double stepLength() const; // in beats
    double stepTime (juce::int64 k) const; // where step k falls, in beats, with swing

    Param *mode, *rate, *octaves, *length, *swing, *hold, *steps, *rhythm;
    std::array<std::atomic<juce::uint32>, maxSteps> cells {}; // packed steps, so that the audio thread reads each whole
    std::atomic<int> shown { -1 };

    // Audio thread
    std::array<Key, maxKeys> keys {};
    int numKeys = 0;
    bool wasOn = false, pedalDown = false;
    int pedalChannel = 1;
    std::array<bool, 128> sounding {};
    int numSounding = 0;
    int offIn = -1; // samples from the start of the block until the notes end; -1 for no end set
    juce::int64 lastStep = 0, step = 0, orderStep = 0; // the last: how many notes of the order a rhythm has played
    double ownBeat = 0.0; // without a song
    StepsDue due;
    double tempoNow = 120.0, beatsPerSample = 0.0, beatNow = 0.0; // in this block, at its start
    int lastPick = -1;
    bool holding = false; // Hold is on, and the layout is the one played
    bool tiedOn = false;  // what sounds was tied into the next step
    bool slidOn = false;  // or slides into it
    juce::int64 clock = 0, firstAt = 0; // in samples, for keys of a chord that arrive one after another
    int startAt = -1; // a first key came, and the pattern starts once the others at the same moment are in
    juce::Random random { 7 };
    juce::MidiBuffer out;
};

} // namespace ek
