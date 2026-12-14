#pragma once

#include "AudioInput.h"
#include "BackingTrack.h"
#include "Crew.h"
#include "Keysplit.h"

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
    int maxSounds = 256; // in all of them together, at nearly 4 MB each. Tests make do with fewer.

    Song();

    juce::String name; // empty until it has been saved. Message thread only.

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

    BackingTrack track; // started by the player, or by a keyboard with transport buttons

    Param level { Param::fader ("song", "Song volume") }; // everything, to even out one song against the next
    float takePeak() { return peak.exchange (0.0f); }

    Param keysLevel { Param::fader ("keys", "Keys") }; // every layout
    float takeKeysPeak() { return keysPeak.exchange (0.0f); }

    /** Everything that a controller on the player's keyboard may move at this moment: the mixer, the
        inputs, and the sounds of the current layout but not of the others. Message thread. */
    void forEachControl (const std::function<void (Param&)>&) const;

    /** Clears the buffer and fills it with the mix. MIDI program changes pick a layout by its
        position. Audio thread. */
    void render (juce::AudioBuffer<float>&, const juce::MidiBuffer&, const AudioFeed& = {});
    void prepare (double sampleRate, int maxBlock);
    void stopped();

    /** The sounds of a song are shared out among these. Without them one thread does it all,
        with exactly the same result. Set while there is no sound. */
    Crew* crew = nullptr;

    std::unique_ptr<juce::XmlElement> saveState() const;
    /** Also reads a lone keysplit or chain, as earlier versions saved. Returns false, having
        changed nothing, if any of it can't be read. */
    bool loadState (const juce::XmlElement&, int layoutToSelect = 0);
    void clear(); // back to one layout with the default sound

private:
    std::unique_ptr<Layout> make (const juce::XmlElement* keysplitState) const;
    Layout& publish (std::unique_ptr<Layout>);
    void replaceAll (std::vector<std::unique_ptr<Layout>>, int toSelect);
    void freeRetired();
    juce::String unusedName() const;
    void activate (Layout&, int samplePosition);
    AudioInput* reserveInput();
    void dropInput (AudioInput&);
    void numberInputs();

    // The audio thread clears the visible pointer of a retiring layout once it has rung out.
    // After that it never looks at it again, and the message thread deletes it.
    static constexpr int numSlots = maxLayouts * 4;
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

    // Audio thread
    std::vector<PartJob> jobs; // of every layout that is awake
    Layout* playing = nullptr;
    int pendingProgram = -1;
    std::array<int, 128> controllers; // as last sent, on any channel; -1 if never
    int bend = 8192;
    juce::AudioBuffer<float> keys, one;
    juce::SmoothedValue<float> keysGain, gain;
    std::atomic<float> keysPeak { 0.0f }, peak { 0.0f };

    double rate = 0.0;
    int block = 0;
    std::atomic<bool> running { false };
};

} // namespace ek
