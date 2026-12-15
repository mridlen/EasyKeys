#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

namespace ek
{

/** Records what is heard to FLAC files, and can always keep the last few minutes so that
    something good can be saved after it has happened. The audio thread only hands the sound
    over; a thread of its own writes it, so a slow disk never interrupts the music. */
class Recorder final : private juce::Thread
{
public:
    Recorder();
    ~Recorder() override;

    // Message thread
    void prepare (double sampleRate); // also from the audio device starting; a recording at another rate ends
    bool start (const juce::File&);   // false, with problem() saying why, when it can't be written
    void stop();                      // the file is finished in the background
    bool isRecording() const noexcept { return recording.load(); }
    juce::File file() const;          // being recorded, or recorded last
    double seconds() const;           // recorded so far, or in the last recording

    void keepLast (int minutes);      // 0 for not at all; what was kept goes
    int keepsMinutes() const noexcept { return keepMinutes.load(); }
    double keptSeconds() const;
    bool saveKept (const juce::File&); // up to this moment; written in the background
    bool isSaving() const noexcept { return saving.load(); }

    juce::String problem() const;     // the last thing that went wrong, or empty
    juce::File lastSaved() const;     // the last file that was finished, recording or kept
    int finishedCount() const noexcept { return finished.load(); } // goes up as each is finished

    /** Waits until everything handed over so far has been written, for tests. */
    void flush();

    // Audio thread
    void push (const float* left, const float* right, int n) noexcept;

private:
    void run() override;
    void drain(); // with the lock held
    void finishFile();
    static std::unique_ptr<juce::AudioFormatWriter> open (const juce::File&, double rate, juce::String& problem);

    mutable juce::CriticalSection lock;
    double rate = 48000.0;

    // Handed over by the audio thread
    juce::AbstractFifo fifo { 1 };
    juce::AudioBuffer<float> queue;
    float* queued[2] {}; // its channels, used directly: the buffer's own calls mark it as written, from both threads
    std::atomic<juce::int64> pushed { 0 }, lost { 0 };
    std::atomic<bool> active { false }, recording { false }, saving { false };

    // The writing thread
    juce::int64 drained = 0;
    juce::AudioBuffer<float> chunk { 2, 4096 };
    std::unique_ptr<juce::AudioFormatWriter> writer;
    juce::int64 fileStart = 0, fileEnd = std::numeric_limits<juce::int64>::max();
    juce::File recordingFile, savedFile;
    juce::String trouble;

    // The last minutes, as 24-bit pairs, three bytes each
    std::atomic<int> keepMinutes { 0 };
    std::vector<juce::uint8> ring;
    juce::int64 ringFrames = 0, ringWritten = 0;
    juce::File keptTo;
    std::vector<juce::uint8> keptCopy; // taken when asked, so that it ends at that moment
    std::atomic<int> finished { 0 };
};

} // namespace ek
