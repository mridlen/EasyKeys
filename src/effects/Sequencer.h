#pragma once

#include "../core/Module.h"
#include "../instruments/VocoderModule.h" // for VoiceFeed, which brings the song's clock

namespace ek
{

/** Plays a pattern of notes by itself, in time with the song, for as long as the song runs: a jam box for one sound.
    It goes between the arpeggiator and the instrument, and is saved with the sound. What the player plays goes over it.

    Every sound has one, and they share the song's beat, so that the drums of one and the bass of another go together. */
class Sequencer final : public Module
{
public:
    Sequencer();

    static constexpr int numPatterns = 4, maxSteps = 64, notesAtOnce = 8;

    struct Note
    {
        int note = 60;
        int velocity = 100; // 1 to 127
        int length = 1;     // in steps, 1 to 64
        int chance = 100;   // percent
        bool operator== (const Note&) const = default;
    };

    /** Patterns that come with it. "x" in a row is a hit, "X" a hard one, "o" a soft one and "?" one that comes now and then;
        a line names its notes, "-" carrying one on and "." being a rest, with "!" after one for an accent and "~" for a slide. */
    struct ReadyMade
    {
        const char* name;
        bool isBeat;
        int length, rate;   // rate: as the parameter counts them
        float swing;
        std::array<const char*, numPatterns> parts; // a beat, another, one with less and a fill; for a line only what there is
    };
    static const std::vector<ReadyMade>& readyMade();
    static const char* const* partNames(); // of a beat's four

    // Editing. Message thread, except that recording does it on the audio thread; each note is changed whole.
    std::vector<Note> notesAt (int pattern, int step) const;
    std::optional<Note> noteAt (int pattern, int step, int note) const;
    bool setNote (int pattern, int step, Note) noexcept; // in place of the same one; false if there is no room
    void removeNote (int pattern, int step, int note) noexcept;
    bool isAccent (int pattern, int step) const noexcept { return (flags (pattern, step) & accentFlag) != 0; }
    bool isSlide (int pattern, int step) const noexcept  { return (flags (pattern, step) & slideFlag) != 0; }
    void setAccent (int pattern, int step, bool on) noexcept { setFlag (pattern, step, accentFlag, on); }
    void setSlide (int pattern, int step, bool on) noexcept  { setFlag (pattern, step, slideFlag, on); }
    int patternLength (int pattern) const noexcept { return lengths[(size_t) juce::jlimit (0, numPatterns - 1, pattern)].load (std::memory_order_relaxed); }
    void setPatternLength (int pattern, int steps) noexcept;
    bool isEmpty (int pattern) const noexcept;
    void clear (int pattern) noexcept;
    void copy (int from, int to) noexcept;
    void use (const ReadyMade&, int part, int pattern); // one of its parts, with its speed and swing
    void useAll (const ReadyMade&);                     // A to D, starting from A
    /** All of it at once, for one that came with a sound: it goes again with the next sound unless it has been changed. */
    void bring (const ReadyMade&);
    bool isAsBrought() const noexcept { return cameWithSound && changeCount() == changesBrought; }
    void empty(); // off, as it first was

    int pattern() const noexcept { return choice->choiceIndex(); } // the one chosen, which plays from the next bar
    void choosePattern (int p) { choice->set ((float) p / (float) (numPatterns - 1)); }

    // For the screen
    bool isRunning() const noexcept   { return songRuns.load (std::memory_order_relaxed); } // the song's clock is
    int playingStep() const noexcept  { return shownStep.load (std::memory_order_relaxed); } // -1 when it isn't playing one
    int playingPattern() const noexcept { return shownPattern.load (std::memory_order_relaxed); }
    std::atomic<bool> recording { false }; // what is played goes into the pattern

    /** Sounds one note, as when it is drawn while nothing plays. */
    void audition (int note, int velocity) noexcept { auditioning = 0x8000 | juce::jlimit (0, 127, note) << 8 | juce::jlimit (1, 127, velocity); }

    /** The panel can't start the song itself. Whoever shows it takes what was asked for. */
    enum class Wish { none, play, stop };
    std::atomic<Wish> wish { Wish::none };

    /** What the keys are called on the instrument it plays, if they have names of their own, such as drums. */
    std::function<juce::String (int)> nameOfKey;
    std::function<std::vector<int>()> drumKeys; // lowest row first; empty for an instrument with notes

    /** Whether the sound also plays from the keyboard, and to change that, from the panel. Whoever shows it sets them. */
    std::function<bool()> playsFromKeyboard;
    std::function<void (bool)> playFromKeyboard;

    /** How far its notes are moved. A drum machine's never are, as they would be other drums. */
    int transposed() const noexcept { return forDrums.load (std::memory_order_relaxed) ? 0 : juce::roundToInt (transpose->natural()); }
    void transposeBy (int semitones) { transpose->set (positionOf (*transpose, juce::jlimit (-24.0f, 24.0f, (float) (semitones + juce::roundToInt (transpose->natural()))))); }
    std::atomic<bool> forDrums { false };

    std::vector<Page> panel() override;
    void prepareToPlay (double sampleRate, int maxBlock) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
    using AudioProcessor::processBlock;

    /** Hears whether the song runs, also while the sound sleeps, and says whether there is something to play. Audio thread. */
    bool listen (const VoiceFeed&) noexcept;
    /** Adds its notes to what is played. Audio thread. */
    void run (juce::MidiBuffer&, int samples, const VoiceFeed&);
    bool isBusy() const noexcept override;
    bool isUntouched() const;

    static double stepBeats (int rate); // how long a step is

private:
    static constexpr juce::uint8 accentFlag = 1, slideFlag = 2;
    static juce::uint32 pack (const Note&) noexcept;
    static Note unpack (juce::uint32) noexcept;
    std::atomic<juce::uint32>& cell (int pattern, int step, int slot) noexcept { return cells[(size_t) ((pattern * maxSteps + step) * notesAtOnce + slot)]; }
    const std::atomic<juce::uint32>& cell (int pattern, int step, int slot) const noexcept { return cells[(size_t) ((pattern * maxSteps + step) * notesAtOnce + slot)]; }
    static bool isPlace (int pattern, int step) noexcept { return juce::isPositiveAndBelow (pattern, numPatterns) && juce::isPositiveAndBelow (step, maxSteps); }
    juce::uint8 flags (int pattern, int step) const noexcept { return isPlace (pattern, step) ? marks[(size_t) (pattern * maxSteps + step)].load (std::memory_order_relaxed) : (juce::uint8) 0; }
    void setFlag (int pattern, int step, juce::uint8 which, bool on) noexcept;
    void saveExtra (juce::XmlElement&) const override;
    void loadExtra (const juce::XmlElement&) override;

    // Audio thread
    struct Sounding { int note = 0; double end = 0.0; bool slides = false; };
    void take (const juce::MidiMessage&, int at);
    void playStep (juce::int64 k, int at);
    void strike (int note, int velocity, double end, bool slides, int at);
    void endAt (int index, int at); // one of its notes
    void endAll (int at);
    void record (int note, int velocity, double beat);
    double stepTime (juce::int64 k) const noexcept; // in beats, with swing
    bool startsBar (juce::int64 k) const noexcept;

    Param *choice, *rate, *gate, *swing, *change, *transpose;
    std::array<std::atomic<juce::uint32>, numPatterns * maxSteps * notesAtOnce> cells {}; // 0 for none
    std::array<std::atomic<juce::uint8>, numPatterns * maxSteps> marks {};
    std::array<std::atomic<int>, numPatterns> lengths {};
    std::atomic<bool> songRuns { false };
    std::atomic<int> shownStep { -1 }, shownPattern { 0 }, auditioning { 0 };
    juce::uint32 changesBrought = 0;

    std::array<Sounding, 48> on {};
    int numOn = 0;
    std::array<juce::uint8, 128> held {}, kept {}; // the player's keys: the channel of each that is down, or that the pedal holds
    bool pedalDown = false, pedalIsOurs = false;
    bool wasPlaying = false;
    int playing = 0;                               // the pattern
    juce::int64 lastStep = 0, origin = 0;          // the step of the song's beat that the pattern began on
    double beatNow = 0.0, beatsPerSample = 0.0, expected = 0.0, len = 0.25, late = 0.0;
    int barBeats = 4;
    struct Take { juce::int64 step = -1; int index = 0, pattern = 0, note = 0; }; // a note being recorded, while its key is down
    std::array<Take, 128> takes {};
    std::array<juce::int64, 128> skip {};          // the step where a note was played by hand just before
    juce::Random random { 11 };
    juce::MidiBuffer out;
};

} // namespace ek
