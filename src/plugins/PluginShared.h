#pragma once

#include "Bell.h"

namespace ek
{

/** The memory that EasyKeys and the program running one plugin have in common. It begins as zeros.

    Sound is made in turns: EasyKeys puts a block and its notes here, raises `asked` and rings. The
    other makes the sound in place, sets `answered` to the same and rings back. */
struct PluginShared
{
    static constexpr int maxFrames = 2048, maxMidi = 1 << 15;

    /** Messages of any length from one to the other. One thread at each end. */
    struct Pipe
    {
        static constexpr juce::uint32 size = 1 << 17;
        std::atomic<juce::uint32> written, read;
        juce::uint8 data[size];

        juce::uint32 write (const void* from, juce::uint32 n) noexcept // as much as fits
        {
            const auto w = written.load (std::memory_order_relaxed);
            n = juce::jmin (n, size - (w - read.load (std::memory_order_acquire)));
            for (juce::uint32 i = 0; i < n; ++i) data[(w + i) % size] = static_cast<const juce::uint8*> (from)[i];
            written.store (w + n, std::memory_order_release);
            return n;
        }

        void readAll (juce::MemoryBlock& to)
        {
            const auto r = read.load (std::memory_order_relaxed), n = juce::jmin (size, written.load (std::memory_order_acquire) - r);
            if (n == 0) return;
            const auto at = to.getSize();
            to.setSize (at + n);
            for (juce::uint32 i = 0; i < n; ++i) static_cast<juce::uint8*> (to.getData())[at + i] = data[(r + i) % size];
            read.store (r + n, std::memory_order_release);
        }
    };
    Pipe toPlugin, toHost;

    std::atomic<juce::uint32> hostBeat, pluginBeat; // go up for as long as each is alive
    std::atomic<juce::uint32> isAttached, quits;

    std::atomic<juce::uint32> ready; // the number of the last preparation that is done
    std::atomic<juce::uint32> asked, answered, resets;
    int frames, midiBytes;
    double tempo, beat; // of the song, where the block begins; the beat is below 0 when there is no song
    int beatsInBar;
    float audio[2][maxFrames];
    juce::uint8 midi[maxMidi]; // for each: time (4 bytes), length (4 bytes), and the message

    static_assert (std::atomic<juce::uint32>::is_always_lock_free);
};

/** What is sent through the pipes: the length, one of these, and whatever belongs to it. */
enum class PluginMessage : juce::uint8 { load, prepare, parameter, state, loaded, failed, showWindow, windowClosed };

/** Puts messages in a queue and through a pipe, and takes out what comes the other way. */
class PluginPost final
{
public:
    PluginPost (PluginShared::Pipe& o, PluginShared::Pipe& i) : out (o), in (i) {}

    void send (PluginMessage, const juce::MemoryOutputStream& what); // any thread

    /** Moves everything along. Always from the same thread. */
    void pump (const std::function<void (PluginMessage, juce::MemoryInputStream&)>& receive);

private:
    static constexpr juce::uint32 longest = 1u << 28;
    PluginShared::Pipe &out, &in;
    juce::CriticalSection lock;
    juce::MemoryBlock waiting, arrived;
};

} // namespace ek
