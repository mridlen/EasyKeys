#pragma once

#include <semaphore>
#include <juce_audio_formats/juce_audio_formats.h>
#include "Param.h"

namespace ek
{

/** A recording that plays along with the song, read from disk a little ahead of time.

    The ring that holds what comes next belongs to one thread at a time. Normally the reading
    thread writes ahead of where the audio thread reads. To jump, the audio thread fades out and
    hands the whole ring over; it gets it back with the new place in it. */
class BackingTrack final : private juce::Thread
{
public:
    BackingTrack();
    ~BackingTrack() override;

    // Message thread
    juce::Result open (const juce::File&); // stopped, at the start. Keeps the file's name even if it can't be read.
    void close();
    const juce::File& file() const noexcept { return source; }
    bool exists() const noexcept            { return source != juce::File(); }
    const juce::String& problem() const noexcept { return trouble; } // why it can't play; usually empty
    void save (juce::XmlElement& parent) const;
    void load (const juce::XmlElement& parent);
    juce::AudioFormatManager formats;

    // Any thread
    void play()            { if (usable) { playing = true; bell.release(); } }
    void pause()           { playing = false; }
    void seek (double seconds);
    bool isPlaying() const { return playing; }
    double position() const { return shown; } // in seconds
    double length() const   { return seconds; }
    std::atomic<bool> loop { false };
    /** Where the song's first beat is, in seconds, if it isn't simply where the playing starts: a recording may begin with
        silence or a pickup. Below 0 when nobody has said. */
    std::atomic<double> firstBeat { -1.0 };
    Param level { Param::fader ("track", "Backing track") };
    float takePeak() { return peak.exchange (0.0f); }

    void prepare (double sampleRate, int maxBlock); // before the audio thread runs
    void renderAdding (juce::AudioBuffer<float>&);  // audio thread

    /** For rendering faster than real time: waits for the disk. */
    static std::atomic<bool> patient;

private:
    void run() override;
    void restart();
    bool readMore(); // false if there was nothing to do
    void finish();

    juce::File source;
    juce::String trouble;

    std::atomic<bool> playing { false }, usable { false };
    std::atomic<double> shown { 0.0 }, seconds { 0.0 }, target { 0.0 }, deviceRate { 48000.0 };
    std::atomic<juce::uint32> wanted { 0 }; // counts jumps
    std::atomic<float> peak { 0.0f };

    juce::CriticalSection openLock; // between the message and reading threads
    std::unique_ptr<juce::AudioFormatReader> opened;
    bool isNew = false;

    std::counting_semaphore<> bell { 0 }; // wakes the reading thread. Ringing it never waits, so the audio thread may.

    // Who has what is below: the reading thread while it is `theirs`, otherwise both as described
    enum { ours, theirs };
    std::atomic<int> turn { ours };
    static constexpr int ringSize = 1 << 16;
    juce::AudioBuffer<float> ring { 2, ringSize };
    std::atomic<juce::int64> written { 0 }, read { 0 };
    juce::int64 frames = 0;                  // in the file
    double origin = 0.0, ratio = 1.0, fileRate = 48000.0; // where the ring starts, and frames of the file for each one played

    // Reading thread
    std::unique_ptr<juce::AudioFormatReader> reader;
    juce::int64 next = 0;
    juce::AudioBuffer<float> waiting, converted;
    int numWaiting = 0, toSkip = 0;
    bool ended = false;
    std::array<juce::WindowedSincInterpolator, 2> converters;

    // Audio thread
    juce::uint32 served = 0;
    juce::int64 played = 0, lap = 0;
    juce::SmoothedValue<float> gate, gain;
};

} // namespace ek
