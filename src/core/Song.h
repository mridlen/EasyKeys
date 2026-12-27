#pragma once

#include "AudioInput.h"
#include "BackingTrack.h"
#include "Crew.h"
#include "Keysplit.h"
#include "StepsDue.h"

namespace ek
{

/** One setup within a song, such as its verse or its solo. */
class Layout final
{
public:
    juce::String name; // message thread only
    Keysplit keysplit;
    Param level { Param::fader ("level", "Level") }; // in the song's mixer
    float takePeak() { return peak.exchange (0.0f); }

private:
    friend class Song;

    std::atomic<bool> retiring { false };

    // Audio thread
    bool awake = false;
    int quietFor = 0;
    juce::SmoothedValue<float> gain;
    std::atomic<float> peak { 0.0f };
    juce::MidiBuffer midi;
    int firstJob = 0, numJobs = 0;
};

/** Layouts to step through while performing, audio inputs that play along with all of them,
    and the mixer for both.

    Every layout is loaded and ready, so switching is immediate. Keys that are down when it
    happens keep the sound they were played with until they are let go, and echoes ring out.
    A layout that has gone silent costs nothing until it is needed again. */
class Song final
{
public:
    static constexpr int maxLayouts = 16, maxInputs = 4;
    int maxSounds = 256; // in all of them together, at about 2.5 MB each. Tests make do with fewer.

    Song();

    juce::String name; // empty until it has been saved. Message thread only.
    juce::String notes; // lyrics, chords, cues: shown while playing. Message thread only.

    const std::vector<Layout*>& layouts() const noexcept { return order; }

    /** The layout on show. A keyboard can switch layouts by itself, on the audio thread; that
        is only seen here after sync(), so this never changes in the middle of something. */
    Layout& current() const noexcept { return *shown; }
    int indexOf (const Layout&) const;
    int room() const; // how many more sounds fit
    int numLoaded() const; // layouts in memory, with those that are still ringing out
    bool sync(); // true if the keyboard has switched. Call often; also frees what has faded out.

    void select (Layout&);

    /** Goes after the current layout, but doesn't select it. Null when the song is full. */
    Layout* addLayout (const Layout* toCopy = nullptr);
    void removeLayout (Layout&); // the last one stays
    void moveLayout (Layout&, int newIndex);

    const std::vector<AudioInput*>& inputs() const noexcept { return liveInputs; }
    AudioInput* addInput (AudioInput::Kind); // null when there are as many as fit
    void removeInput (AudioInput&); // vocoders go on listening to the input they did

    /** Inputs are only heard while this is on. Not saved: a microphone near the speakers can
        howl, so it is for the player to say when. */
    std::atomic<bool> inputsLive { false };

    /** Effects on everything together: the layouts, the inputs and the backing track, but not the click. They come before the
        song's volume, so that it doesn't change how hard a compressor works. None in a new song. */
    Chain mix { Chain::Source::mix };

    BackingTrack track; // started by the player, or by a keyboard with transport buttons

    Param level { Param::fader ("song", "Song volume") }; // everything, to even out one song against the next
    float takePeak() { return peak.exchange (0.0f); }

    Param keysLevel { Param::fader ("keys", "Keys") }; // every layout
    float takeKeysPeak() { return keysPeak.exchange (0.0f); }

    /** The song's beat, which the click and every arpeggiator follow. It starts again with the
        backing track, when that is started from the beginning. */
    Param decimalTempo { Param::toggle ("decimalTempo", "Decimal BPM", false) }; // the tempo in tenths, not in whole beats a minute
    Param tempo { tempoSpec (decimalTempo) };
    void setTempo (double bpm) { tempo.set ((float) ((bpm - 40.0) / 200.0)); }
    Param beatsInBar { Param::choice ("beatsInBar", "Beats in a bar", { "2", "3", "4", "5", "6", "7" }, 2) };
    Param click { Param::toggle ("click", "Click", false) };
    Param clickLevel { Param::fader ("clickLevel", "Click volume") };
    double beatNow() const noexcept { return shownBeat.load (std::memory_order_relaxed); } // for the screen

    /** Starts the beat again from the first of a bar, at the next block. Any thread. */
    void startBeat() noexcept { beatStarts = true; }
    /** Start and Stop for what follows the MIDI clock, without a backing track. Start the beat first. */
    std::atomic<bool> clockRuns { false };
    void startClock() noexcept; // Play: the sequencers of every sound, from their first step
    void stopClock() noexcept { clockRuns = false; }
    /** Sounds the click while a pattern is recorded, whether it is on or not. */
    std::atomic<bool> clicksForTake { false };
    /** Whether whatever follows the clock should be playing: the backing track, or Start. Audio thread. */
    bool transportRuns() const noexcept { return runs; }

    /** In a DAW: its tempo and position, from the next block on, instead of the song's own. While it
        plays, the beat is its beat, and what follows the clock plays too. Audio thread. */
    void followDaw (double bpm, double quarterNotes, bool plays) noexcept;
    void stopFollowingDaw() noexcept { followsDaw = dawPlays = false; }
    double tempoNow() const noexcept { return followsDaw ? dawTempo : (double) tempo.natural(); } // audio thread
    static Param::Spec tempoSpec (const Param& decimal); // 40 to 240 beats a minute

    /** Everything that a controller on the player's keyboard may move at this moment: the mixer, the
        inputs, the effects on the mix, and the sounds of the current layout but not of the others. Message thread. */
    void forEachModule (const std::function<void (Module&)>&) const; // of the layout on show, the inputs, and the mix
    void forEachControl (const std::function<void (Param&)>&) const;

    /** Finds out which notes and program changes are for a pedal's or a scene's switch, so that they don't also play or
        pick a layout. Message thread, now and then. */
    void claimPresses();

    /** Clears the buffer and fills it with the mix. MIDI program changes pick a layout by its
        position. Audio thread. */
    /** clicks: where the click goes, so that it can be left out of recordings; without it, it is added in. */
    void render (juce::AudioBuffer<float>&, const juce::MidiBuffer&, const AudioFeed& = {}, juce::AudioBuffer<float>* clicks = nullptr);
    void prepare (double sampleRate, int maxBlock);
    void stopped();

    /** The sounds of a song are shared out among these. Without them one thread does it all,
        with exactly the same result. Set while there is no sound. */
    Crew* crew = nullptr;

    std::unique_ptr<juce::XmlElement> saveState() const;
    /** Another number after nearly any change to what saveState() gives, and much quicker. Not quite any: a plugin may keep things
        to itself. So look at the state itself too, now and then. Message thread. */
    juce::uint64 edits() const;
    /** Also reads a lone keysplit or chain, as earlier versions saved. Returns false, having
        changed nothing, if any of it can't be read. */
    bool loadState (const juce::XmlElement&, int layoutToSelect = 0);
    void clear(); // back to one layout with the default sound

    /** Another song, made ready while this one plays, so that switching to it is immediate. Its
        layouts are made one at a time, and sleep until it is switched to. Let go of it before
        the song. Message thread. */
    class Spare final
    {
    public:
        ~Spare();
        bool isReady() const noexcept { return failed || next >= states.size(); }
        bool hasFailed() const noexcept { return failed; }
        int sounds() const noexcept { return parts; } // in all its layouts

    private:
        friend class Song;
        explicit Spare (Song& s) : song (s) {}
        Song& song;
        std::unique_ptr<juce::XmlElement> state;
        std::vector<const juce::XmlElement*> states; // of its layouts, within that
        std::vector<Layout*> layouts;
        size_t next = 0;
        int parts = 0;
        bool failed = false;
    };

    std::unique_ptr<Spare> spare (const juce::XmlElement& songState); // reads it, as loadState() does
    bool build (Spare&); // makes one more of its layouts. True once all are made, or one couldn't be.

    /** Switches to it, first making what isn't made yet, and gives back the song that played until
        now, as a spare to return to. Keys that are down keep the sound they were played with, and
        echoes ring out, as when switching layouts. Null, with nothing changed, if it couldn't be read. */
    std::unique_ptr<Spare> switchTo (std::unique_ptr<Spare>, int layoutToSelect = 0);

private:
    std::unique_ptr<Layout> make (const juce::XmlElement* keysplitState) const;
    Layout* publish (std::unique_ptr<Layout>); // null when there is no room left
    void replaceAll (std::vector<std::unique_ptr<Layout>>, int toSelect);
    void freeRetired();
    juce::String unusedName() const;
    void activate (Layout&, int samplePosition);
    void loadRest (const juce::XmlElement&); // all but the layouts
    AudioInput* reserveInput();
    void dropInput (AudioInput&);
    void numberInputs();
    void addClick (juce::AudioBuffer<float>&, int samples, double beatsPerSample);

    // The audio thread clears the visible pointer of a retiring layout once it has rung out.
    // After that it never looks at it again, and the message thread deletes it. Room for the
    // song, the next and the last in a set, and those still ringing.
    static constexpr int numSlots = maxLayouts * 6;
    std::array<std::unique_ptr<Layout>, numSlots> owned;
    std::array<std::atomic<Layout*>, numSlots> visible {};

    // Kept for reuse and never deleted, like the parts of a keysplit
    std::array<std::unique_ptr<AudioInput>, maxInputs * 2> inputPool;
    std::array<std::atomic<AudioInput*>, maxInputs * 2> visibleInputs {};
    std::vector<AudioInput*> liveInputs;

    // Held for a few instructions at a time. The audio thread only ever tries it, when a
    // program change arrives, and tries again in the next block if that fails.
    juce::SpinLock orderLock;
    std::vector<Layout*> order;
    std::atomic<Layout*> active { nullptr };
    Layout* shown = nullptr;

    std::array<std::atomic<juce::uint64>, 64> claimed {}; // a bit for each note of each channel, and then for each program
    bool isClaimed (const juce::MidiMessage&) const noexcept;

    // Audio thread
    juce::MidiBuffer forInputs; // wheels and pedals, which an input's effects can follow too
    std::vector<PartJob> jobs; // of every layout that is awake
    Layout* playing = nullptr;
    int pendingProgram = -1;
    std::array<int, 128> controllers; // as last sent, on any channel; -1 if never
    int bend = 8192;
    juce::AudioBuffer<float> keys, one;
    juce::SmoothedValue<float> keysGain, gain;
    std::atomic<float> keysPeak { 0.0f }, peak { 0.0f };
    double beat = 0.0;
    StepsDue clicksDue;
    std::atomic<double> shownBeat { 0.0 };
    std::atomic<bool> beatStarts { false };
    bool runs = false;
    bool followsDaw = false, dawPlays = false;
    double dawTempo = 120.0;
    bool trackWasPlaying = false;
    int clickLeft = 0, clickDone = 0;
    float clickPitch = 0.0f, clickLoudness = 0.0f;

    double rate = 0.0;
    int block = 0;
    std::atomic<bool> running { false };
};

} // namespace ek
