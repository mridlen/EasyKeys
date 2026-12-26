#include "Recorder.h"

namespace ek
{

namespace
{
constexpr int bytesPerFrame = 6;

void store (juce::uint8* at, float v) noexcept
{
    const auto i = juce::jlimit (-8388608, 8388607, juce::roundToInt (v * 8388607.0f));
    at[0] = (juce::uint8) (i & 0xff); at[1] = (juce::uint8) ((i >> 8) & 0xff); at[2] = (juce::uint8) ((i >> 16) & 0xff);
}

float fetch (const juce::uint8* at) noexcept
{
    auto i = (int) at[0] | ((int) at[1] << 8) | ((int) at[2] << 16);
    if ((i & 0x800000) != 0) i -= 0x1000000;
    return (float) i / 8388607.0f;
}
} // namespace

Recorder::Recorder() : juce::Thread ("Recorder")
{
    prepare (48000.0);
    startThread (juce::Thread::Priority::low);
}

Recorder::~Recorder()
{
    stop();
    stopThread (4000);
    const juce::ScopedLock sl (lock);
    drain();
    finishFile();
}

void Recorder::prepare (double sampleRate)
{
    const juce::ScopedLock sl (lock);
    if (sampleRate != rate || queue.getNumSamples() == 0)
    {
        if (recording.load()) { fileEnd = pushed.load(); recording = false; }
        drain();
        finishFile();
        rate = sampleRate;
        ringWritten = 0;
        const auto minutes = keepMinutes.load();
        ringFrames = (juce::int64) (minutes * 60.0 * rate);
        ring.assign ((size_t) (ringFrames * bytesPerFrame), 0);
        // Two seconds between the audio thread and the disk
        queue.setSize (2, (int) (rate * 2.0) + 1);
        for (int c = 0; c < 2; ++c) queued[c] = queue.getWritePointer (c);
        fifo.setTotalSize (queue.getNumSamples());
        fifo.reset();
        drained = pushed.load();
    }
}

std::unique_ptr<juce::AudioFormatWriter> Recorder::open (const juce::File& f, double rate, juce::String& problem)
{
    if (! f.getParentDirectory().createDirectory()) { problem = "Can't make the folder " + f.getParentDirectory().getFullPathName(); return nullptr; }
    f.deleteFile();
    auto stream = f.createOutputStream();
    if (stream == nullptr) { problem = "Can't write " + f.getFullPathName(); return nullptr; }
    std::unique_ptr<juce::OutputStream> s (stream.release());
    juce::FlacAudioFormat flac;
    auto w = flac.createWriterFor (s, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24));
    if (w == nullptr) problem = "Can't write FLAC to " + f.getFullPathName();
    return w;
}

bool Recorder::start (const juce::File& f)
{
    stop();
    juce::String why;
    double r;
    { const juce::ScopedLock sl (lock); r = rate; }
    auto w = open (f, r, why);
    const juce::ScopedLock sl (lock);
    if (w == nullptr) { trouble = why; return false; }
    drain();
    finishFile(); // one that was still being finished
    trouble = {};
    lost = 0; // what was lost before isn't missing from this one
    writer = std::move (w);
    recordingFile = f;
    fileStart = pushed.load();
    fileEnd = std::numeric_limits<juce::int64>::max();
    recording = active = true;
    notify();
    return true;
}

void Recorder::stop()
{
    const juce::ScopedLock sl (lock);
    if (! recording.load()) return;
    fileEnd = pushed.load();
    recording = false;
    active = keepMinutes.load() > 0;
    notify();
}

juce::File Recorder::file() const { const juce::ScopedLock sl (lock); return recordingFile; }

double Recorder::seconds() const
{
    const juce::ScopedLock sl (lock);
    const auto end = recording.load() ? pushed.load() : fileEnd;
    return recordingFile == juce::File() || end == std::numeric_limits<juce::int64>::max() ? 0.0 : (double) (end - fileStart) / rate;
}

void Recorder::keepLast (int minutes)
{
    const juce::ScopedLock sl (lock);
    minutes = juce::jlimit (0, 30, minutes);
    if (minutes == keepMinutes.load()) return;
    drain();
    keepMinutes = minutes;
    ringFrames = (juce::int64) (minutes * 60.0 * rate);
    ringWritten = 0;
    std::vector<juce::uint8> fresh ((size_t) (ringFrames * bytesPerFrame), 0);
    ring.swap (fresh); // the old memory is let go here, not on the audio thread
    active = recording.load() || minutes > 0;
    notify();
}

double Recorder::keptSeconds() const
{
    const juce::ScopedLock sl (lock);
    return (double) juce::jmin (ringWritten, ringFrames) / rate;
}

bool Recorder::saveKept (const juce::File& f)
{
    {
        const juce::ScopedLock sl (lock);
        if (ringFrames == 0 || ringWritten == 0 || saving.load()) return false;
        drain();
        const auto frames = juce::jmin (ringWritten, ringFrames);
        const auto first = ringWritten - frames;
        keptCopy.resize ((size_t) (frames * bytesPerFrame));
        const auto split = (size_t) ((first % ringFrames) * bytesPerFrame);
        const auto tail = juce::jmin (keptCopy.size(), ring.size() - split);
        std::memcpy (keptCopy.data(), ring.data() + split, tail);
        std::memcpy (keptCopy.data() + tail, ring.data(), keptCopy.size() - tail);
        keptTo = f;
        saving = true;
    }
    notify();
    return true;
}

juce::String Recorder::problem() const { const juce::ScopedLock sl (lock); return trouble; }
juce::File Recorder::lastSaved() const { const juce::ScopedLock sl (lock); return savedFile; }

void Recorder::flush()
{
    for (int i = 0; i < 400; ++i)
    {
        {
            const juce::ScopedLock sl (lock);
            drain();
            if (! saving.load() && (writer == nullptr || recording.load())) return;
        }
        notify();
        juce::Thread::sleep (5);
    }
}

//==============================================================================
void Recorder::push (const float* l, const float* r, int n) noexcept
{
    if (! active.load (std::memory_order_relaxed)) return;
    if (fifo.getFreeSpace() < n) { lost += n; return; } // the disk is behind; better a gap than a stall
    const auto w = fifo.write (n);
    using V = juce::FloatVectorOperations;
    if (w.blockSize1 > 0) { V::copy (queued[0] + w.startIndex1, l, w.blockSize1); V::copy (queued[1] + w.startIndex1, r, w.blockSize1); }
    if (w.blockSize2 > 0) { V::copy (queued[0] + w.startIndex2, l + w.blockSize1, w.blockSize2); V::copy (queued[1] + w.startIndex2, r + w.blockSize1, w.blockSize2); }
    pushed.fetch_add (n, std::memory_order_release);
}

void Recorder::drain()
{
    for (;;)
    {
        const auto ready = juce::jmin (fifo.getNumReady(), chunk.getNumSamples());
        if (ready <= 0) break;
        const auto rd = fifo.read (ready);
        for (int c = 0; c < 2; ++c)
        {
            if (rd.blockSize1 > 0) chunk.copyFrom (c, 0, queued[c] + rd.startIndex1, rd.blockSize1);
            if (rd.blockSize2 > 0) chunk.copyFrom (c, rd.blockSize1, queued[c] + rd.startIndex2, rd.blockSize2);
        }

        // To the file, only what came between start and stop
        if (writer != nullptr)
        {
            const auto from = juce::jlimit<juce::int64> (0, ready, fileStart - drained);
            const auto to = juce::jlimit<juce::int64> (0, ready, fileEnd - drained);
            if (to > from)
            {
                const float* chans[] { chunk.getReadPointer (0) + from, chunk.getReadPointer (1) + from };
                if (! writer->writeFromFloatArrays (chans, 2, (int) (to - from))) trouble = "The disk is full, or the file can't be written";
            }
        }
        if (ringFrames > 0)
            for (int i = 0; i < ready; ++i)
            {
                auto* at = ring.data() + (size_t) ((ringWritten++ % ringFrames) * bytesPerFrame);
                store (at, chunk.getSample (0, i));
                store (at + 3, chunk.getSample (1, i));
            }
        drained += ready;
    }
    if (writer != nullptr && drained >= fileEnd) finishFile();
}

void Recorder::finishFile()
{
    if (writer == nullptr) return;
    writer.reset(); // writes what is left and closes it
    savedFile = recordingFile;
    if (const auto l = lost.exchange (0); l > 0)
        trouble = juce::String (l / rate, 1) + " seconds are missing from it, as the disk was too slow";
    ++finished;
}

void Recorder::run()
{
    while (! threadShouldExit())
    {
        auto hasWork = true;
        {
            const juce::ScopedLock sl (lock);
            hasWork = active.load() || writer != nullptr || saving.load();
        }
        wait (hasWork ? 40 : -1); // asleep until there is something to write
        if (threadShouldExit()) break;
        juce::File to;
        std::vector<juce::uint8> copy;
        juce::int64 frames = 0;
        {
            const juce::ScopedLock sl (lock);
            drain();
            if (saving.load() && keptTo != juce::File())
            {
                to = keptTo;
                keptTo = juce::File();
                copy.swap (keptCopy);
                frames = (juce::int64) copy.size() / bytesPerFrame;
            }
        }
        if (to == juce::File()) continue;

        juce::String why;
        double r;
        { const juce::ScopedLock sl (lock); r = rate; }
        if (auto w = open (to, r, why))
        {
            juce::AudioBuffer<float> part (2, 8192);
            for (juce::int64 done = 0; done < frames && ! threadShouldExit();)
            {
                const auto n = (int) juce::jmin<juce::int64> (part.getNumSamples(), frames - done);
                for (int i = 0; i < n; ++i)
                {
                    const auto* at = copy.data() + (size_t) ((done + i) * bytesPerFrame);
                    part.setSample (0, i, fetch (at));
                    part.setSample (1, i, fetch (at + 3));
                }
                if (! w->writeFromAudioSampleBuffer (part, 0, n)) { why = "The disk is full, or the file can't be written"; break; }
                done += n;
                const juce::ScopedLock sl (lock);
                drain(); // the music goes on meanwhile
            }
        }
        const juce::ScopedLock sl (lock);
        if (why.isNotEmpty()) trouble = why;
        else { savedFile = to; ++finished; }
        saving = false;
    }
}

} // namespace ek
