#pragma once

#include <thread>
#include <juce_audio_formats/juce_audio_formats.h>

namespace ek
{

/** One recording and the keys and velocities it is for. */
struct SampleZone
{
    juce::File file;
    int root = 60, low = 0, high = 127, soft = 1, hard = 127;
    float tune = 0.0f;      // cents
    float gain = 0.0f;      // dB
    bool onRelease = false; // the sound of letting a key go
    bool touch = false;     // recorded at full level whatever the velocity
    bool undamped = false;  // rings on after the key is let go
    int turn = 0, turns = 1; // where there are several recordings of the same thing, to be played by turns
    int loopStart = 0, loopEnd = 0; // in frames, for a sound that lasts as long as its key is held

    double rate = 48000.0;
    static constexpr int endless = std::numeric_limits<int>::max();
    int length = 0;                 // frames to play, endless when it loops
    std::vector<juce::int16> start; // the first moments, stereo interleaved, always in memory
    int loaded() const noexcept { return (int) start.size() / 2; }
};

/** A sampled instrument: a folder of recordings and a bank.xml that describes them. Only the
    start of each recording is kept in memory, enough to play while the rest is fetched. */
class SampleBank
{
public:
    SampleBank (juce::String id, juce::File folder);
    ~SampleBank();

    enum class State { loading, ready, missing };
    State state() const noexcept { return current.load (std::memory_order_acquire); }

    const juce::String id;

    /** Only once ready. Null where the instrument has no such key. */
    const SampleZone* find (int note, int velocity, bool onRelease, int turn = 0) const noexcept;
    size_t bytesInMemory() const;
    const juce::String& madeBy() const noexcept { return by; }

private:
    void load();

    const juce::File folder;
    std::vector<SampleZone> zones;
    juce::String by;
    std::atomic<State> current { State::loading };
    std::atomic<bool> cancelled { false };
    std::thread loader;
};

/** The part of a recording that is being played, read from disk ahead of time.

    Passed back and forth between the audio thread, which claims and releases it, and the
    reading thread, which fills it. */
class SampleStream
{
public:
    static constexpr int frames = 1 << 15;

    /** Frames from before `upTo` are no longer needed. Audio thread. */
    void consumed (juce::int64 upTo) noexcept { read.store (upTo, std::memory_order_release); }
    juce::int64 available() const noexcept    { return written.load (std::memory_order_acquire); }
    const juce::int16* frame (juce::int64 i) const noexcept { return ring.data() + 2 * (size_t) (i & (frames - 1)); }
    void release() noexcept { state.store (ending, std::memory_order_release); }

private:
    friend class SampleStore;
    enum { free, claimed, active, ending };
    std::atomic<int> state { free };
    const SampleZone* zone = nullptr;
    std::atomic<juce::int64> written { 0 }, read { 0 };
    std::vector<juce::int16> ring;
    std::unique_ptr<juce::AudioFormatReader> reader; // reading thread only
};

/** Every sample bank in use and the thread that streams them. Shared by all samplers, through
    juce::SharedResourcePointer, so that layouts with the same piano hold it only once. */
class SampleStore final : private juce::Thread
{
public:
    SampleStore();
    ~SampleStore() override;

    /** Starts loading the bank if it isn't yet. Message thread. */
    const SampleBank* get (const juce::String& id);

    /** Null when too much is playing already. Audio thread. */
    SampleStream* stream (const SampleZone&) noexcept;

    static bool isInstalled (const juce::String& id) { return folderFor (id) != juce::File(); }

    /** For rendering faster than real time: waits for the disk instead of dropping notes. */
    static std::atomic<bool> patient;

private:
    static juce::File folderFor (const juce::String& id);
    void run() override;
    void fill (SampleStream&);

    std::vector<std::unique_ptr<SampleBank>> banks;
    std::array<SampleStream, 128> streams;
    juce::FlacAudioFormat flac;
    std::vector<int> left, right; // scratch for the reading thread
};

} // namespace ek
