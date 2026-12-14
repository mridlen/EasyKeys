#include "Samples.h"
#include <juce_cryptography/juce_cryptography.h>

namespace ek
{

static constexpr double secondsInMemory = 0.4;

SampleBank::SampleBank (juce::String i, juce::File f) : id (std::move (i)) { lookIn (std::move (f)); }

void SampleBank::lookIn (juce::File f)
{
    if (loader.joinable()) loader.join(); // has ended, or it wouldn't be missing
    folder = std::move (f);
    if (folder == juce::File()) { current = State::missing; return; }
    current = State::loading;
    loader = std::thread ([this] { load(); });
}

SampleBank::~SampleBank()
{
    cancelled = true;
    if (loader.joinable()) loader.join();
}

void SampleBank::load()
{
    const auto xml = juce::parseXMLIfTagMatches (folder.getChildFile ("bank.xml"), "Bank");
    if (xml == nullptr) { current = State::missing; return; }

    const auto bankGain = (float) xml->getDoubleAttribute ("gain");
    by = xml->getStringAttribute ("by");
    const auto touch = xml->getBoolAttribute ("touch");
    juce::FlacAudioFormat flac;
    for (auto* e : xml->getChildWithTagNameIterator ("Zone"))
    {
        if (cancelled) return;
        SampleZone z;
        z.file = folder.getChildFile (e->getStringAttribute ("file"));
        z.root = e->getIntAttribute ("root", 60);
        z.low = e->getIntAttribute ("low");
        z.high = e->getIntAttribute ("high", 127);
        z.soft = e->getIntAttribute ("soft", 1);
        z.hard = e->getIntAttribute ("hard", 127);
        z.tune = (float) e->getDoubleAttribute ("tune");
        z.gain = bankGain + (float) e->getDoubleAttribute ("gain");
        z.onRelease = e->getStringAttribute ("on") == "release";
        z.touch = touch && ! z.onRelease;
        z.undamped = e->getBoolAttribute ("undamped");
        z.turns = juce::jmax (1, e->getIntAttribute ("turns", 1));
        z.turn = e->getIntAttribute ("turn");

        auto in = z.file.createInputStream();
        const std::unique_ptr<juce::AudioFormatReader> reader (in == nullptr ? nullptr : flac.createReaderFor (in.release(), true));
        if (reader == nullptr || reader->lengthInSamples < 8 || reader->lengthInSamples > 1 << 30 || reader->sampleRate <= 0) continue;
        z.rate = reader->sampleRate;
        z.length = (int) reader->lengthInSamples;

        const auto n = juce::jmin (z.length, (int) (secondsInMemory * z.rate));
        const auto from = e->getIntAttribute ("loopStart"), to = e->getIntAttribute ("loopEnd");
        if (from >= 0 && to - from > 256 && to <= z.length && to > n) // the start is played from memory, so it can't turn back there
        {
            z.loopStart = from;
            z.loopEnd = to;
            z.length = SampleZone::endless;
        }
        std::vector<int> l ((size_t) n), r ((size_t) n);
        int* const channels[] { l.data(), r.data() };
        if (! reader->read (channels, 2, 0, n, true)) continue;
        z.start.resize ((size_t) n * 2);
        for (size_t i = 0; i < (size_t) n; ++i)
        {
            z.start[2 * i] = (juce::int16) (l[i] >> 16);
            z.start[2 * i + 1] = (juce::int16) (r[i] >> 16);
        }
        zones.push_back (std::move (z));
    }
    current.store (zones.empty() ? State::missing : State::ready, std::memory_order_release);
}

const SampleZone* SampleBank::find (int note, int velocity, bool onRelease, int turn) const noexcept
{
    for (const auto& z : zones)
        if (z.onRelease == onRelease && note >= z.low && note <= z.high && velocity >= z.soft && velocity <= z.hard
            && (z.turns == 1 || turn % z.turns == z.turn)) return &z;
    return nullptr;
}

size_t SampleBank::bytesInMemory() const
{
    size_t n = 0;
    if (state() == State::ready) for (const auto& z : zones) n += z.start.size() * sizeof (juce::int16);
    return n;
}

//==============================================================================
void SampleVoice::begin (SampleStore& store, const SampleZone& z)
{
    zone = &z;
    stream = z.length > z.loaded() ? store.stream (z) : nullptr;
}

void SampleVoice::free()
{
    if (stream != nullptr) stream->release();
    stream = nullptr;
    zone = nullptr;
}

float SampleVoice::falling (float seconds, double rate) { return (float) std::exp (-6.9078 / (juce::jmax (0.001f, seconds) * rate)); }

void SampleVoice::render (float* l, float* r, int n, double ratio, float left, float right, float leftTo, float rightTo)
{
    const auto& z = *zone;
    const auto by = step * ratio;
    const auto leftBy = (leftTo - left) / (float) n, rightBy = (rightTo - right) / (float) n;
    const auto loaded = z.loaded();
    const auto last = pos + by * n + 3.0;

    auto end = (juce::int64) (stream != nullptr ? stream->available() : loaded);
    if (SampleStore::patient && stream != nullptr)
        while ((end = stream->available()) < z.length && (double) end <= last) juce::Thread::sleep (1);

    // Short of data, whether at the end of the recording or because the disk is late,
    // a voice fades over what it has rather than stopping dead.
    const bool runsOut = last >= (double) end;
    const auto fadeFrames = runsOut ? (float) juce::jmax (1.0, juce::jmin ((double) n, ((double) end - 3.0 - pos) / by)) : 1.0f;

    const auto at = [&] (juce::int64 i) -> const juce::int16*
    {
        if (i < loaded) return z.start.data() + 2 * (size_t) juce::jmax<juce::int64> (0, i);
        return stream->frame (i);
    };

    constexpr auto scale = 1.0f / 32768.0f;
    for (int i = 0; i < n; ++i)
    {
        const auto whole = (juce::int64) pos;
        if (whole + 2 >= end) break;
        const auto t = (float) (pos - (double) whole);
        const auto *a = at (whole - 1), *b = at (whole), *c = at (whole + 1), *d = at (whole + 2);
        const auto between = [t] (float y0, float y1, float y2, float y3) // cubic Hermite
        {
            const auto c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
            return ((c3 * t + c2) * t + c1) * t + y1;
        };
        auto g = gain * rise * fall * scale;
        if (runsOut) g *= juce::jmax (0.0f, 1.0f - (float) i / fadeFrames);
        l[i] += g * (left + leftBy * (float) i) * between (a[0], b[0], c[0], d[0]);
        r[i] += g * (right + rightBy * (float) i) * between (a[1], b[1], c[1], d[1]);
        rise = juce::jmin (1.0f, rise + riseBy);
        fall *= fallBy;
        pos += by;
    }

    if (runsOut || fall < 1.0e-4f) free();
    else if (stream != nullptr)    stream->consumed (juce::jmax<juce::int64> (loaded, (juce::int64) pos - 2));
}

//==============================================================================
std::atomic<bool> SampleStore::patient { false };

SampleStore::SampleStore() : Thread ("Sample streaming")
{
    for (auto& s : streams) s.ring.resize ((size_t) SampleStream::frames * 2);
}

SampleStore::~SampleStore() { stopThread (4000); }

juce::File SampleStore::onlyIn;

juce::File SampleStore::downloadFolder()
{
    if (onlyIn != juce::File()) return onlyIn;
    if (const auto chosen = juce::SystemStats::getEnvironmentVariable ("EASYKEYS_SAMPLES", {}); chosen.isNotEmpty()) return juce::File (chosen);
   #if JUCE_LINUX || JUCE_BSD
    return juce::File ("~/.local/share/EasyKeys/samples");
   #elif JUCE_MAC
    return juce::File ("~/Library/Application Support/EasyKeys/samples");
   #else
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("EasyKeys/samples");
   #endif
}

std::vector<juce::File> SampleStore::folders()
{
    if (onlyIn != juce::File()) return { onlyIn };
    const auto program = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getLinkedTarget().getParentDirectory();
    return { downloadFolder(),
            #if JUCE_LINUX || JUCE_BSD
             juce::File ("~/.local/share/EasyKeys/samples"),
             program.getSiblingFile ("share/EasyKeys/samples"), // installed for everyone
            #elif JUCE_MAC
             juce::File ("~/Library/Application Support/EasyKeys/samples"),
             program.getSiblingFile ("Resources/samples"),
            #else
             juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("EasyKeys/samples"),
            #endif
             program.getChildFile ("samples") };
}

juce::File SampleStore::folderFor (const juce::String& id)
{
    for (const auto& p : folders())
        if (p.getChildFile (id).getChildFile ("bank.xml").existsAsFile()) return p.getChildFile (id);
    return {};
}

void SampleStore::lookAgain()
{
    for (auto& b : banks)
        if (b->state() == SampleBank::State::missing) b->lookIn (folderFor (b->id));
}

bool SampleStore::isUsing (const juce::String& pack) const
{
    return std::any_of (banks.begin(), banks.end(), [&] (auto& b) { return b->state() != SampleBank::State::missing && (b->id == pack || b->id.startsWith (pack + "/")); });
}

const SampleBank* SampleStore::get (const juce::String& id)
{
    for (const auto& b : banks) if (b->id == id) return b.get();
    if (! isThreadRunning()) startThread (Priority::high);
    banks.push_back (std::make_unique<SampleBank> (id, folderFor (id)));
    return banks.back().get();
}

juce::File SampleStore::ownFolder()
{
    if (onlyIn != juce::File()) return onlyIn.getChildFile ("My recordings");
   #if JUCE_LINUX || JUCE_BSD
    return juce::File ("~/.local/share/EasyKeys/My recordings");
   #elif JUCE_MAC
    return juce::File ("~/Library/Application Support/EasyKeys/My recordings");
   #else
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("EasyKeys/My recordings");
   #endif
}

juce::String SampleStore::nameOfOwn (const juce::String& file) { return file.upToLastOccurrenceOf ("-", false, false); }

const OwnSample* SampleStore::own (const juce::String& name)
{
    if (const auto it = ownSamples.find (name); it != ownSamples.end()) return it->second.get();
    if (juce::File::createLegalFileName (name) != name) return nullptr; // a song from somewhere else can't point just anywhere

    auto s = std::make_unique<OwnSample>();
    s->file = name;
    auto& z = s->once;
    z.file = ownFolder().getChildFile (name);
    auto in = z.file.createInputStream();
    const std::unique_ptr<juce::AudioFormatReader> reader (in == nullptr ? nullptr : flac.createReaderFor (in.release(), true));
    if (reader == nullptr || reader->lengthInSamples < 8 || reader->lengthInSamples > 1 << 30 || reader->sampleRate <= 0) return nullptr;
    z.rate = reader->sampleRate;
    z.length = (int) reader->lengthInSamples;
    const auto n = juce::jmin (z.length, (int) (secondsInMemory * z.rate));
    std::vector<int> l ((size_t) n), r ((size_t) n);
    int* const channels[] { l.data(), r.data() };
    if (! reader->read (channels, 2, 0, n, true)) return nullptr;
    z.start.resize ((size_t) n * 2);
    for (size_t i = 0; i < (size_t) n; ++i)
    {
        z.start[2 * i] = (juce::int16) (l[i] >> 16);
        z.start[2 * i + 1] = (juce::int16) (r[i] >> 16);
    }

    auto& loop = s->looped = z;
    loop.loopStart = 0;
    loop.loopEnd = z.length;
    loop.length = SampleZone::endless;
    // What is in memory has to last until the disk has been read, so a short one is repeated there
    while (loop.loaded() < (int) (secondsInMemory * z.rate)) loop.start.insert (loop.start.end(), z.start.begin(), z.start.end());

    if (! isThreadRunning()) startThread (Priority::high);
    return (ownSamples[name] = std::move (s)).get();
}

juce::Result SampleStore::import (const juce::File& source, juce::String& name, const std::function<bool()>& isCancelled)
{
    using R = juce::Result;
    const auto called = source.getFileName().quoted();
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (source));
    if (reader == nullptr || reader->numChannels == 0 || reader->sampleRate <= 0) return R::fail (called + " isn't audio that EasyKeys can read");
    if (reader->lengthInSamples < 8) return R::fail (called + " is empty");
    if ((double) reader->lengthInSamples > 1800.0 * reader->sampleRate) return R::fail (called + " is longer than half an hour");

    const auto folder = ownFolder();
    const auto stem = juce::File::createLegalFileName (source.getFileNameWithoutExtension()).trim().substring (0, 80);
    name = (stem.isEmpty() ? "Recording" : stem) + "-" + juce::SHA256 (source).toHexString().substring (0, 12) + ".flac";
    const auto place = folder.getChildFile (name);
    if (place.existsAsFile()) return R::ok();
    if (! folder.createDirectory()) return R::fail ("Can't write to " + folder.getFullPathName());

    // Numbers with a fraction may go beyond what FLAC can hold. Those are turned down to fit.
    auto gain = 1.0f;
    if (reader->usesFloatingPointData)
    {
        float a = 0, b = 0, c = 0, d = 0;
        reader->readMaxLevels (0, reader->lengthInSamples, a, b, c, d);
        if (const auto peak = juce::jmax (std::abs (a), std::abs (b), std::abs (c), std::abs (d)); peak > 0.999f && std::isfinite (peak)) gain = 0.999f / peak;
    }

    juce::TemporaryFile temp (place); // put in place only once it is complete
    {
        std::unique_ptr<juce::OutputStream> out = temp.getFile().createOutputStream();
        if (out == nullptr) return R::fail ("Can't write to " + folder.getFullPathName());
        const auto channels = juce::jmin (2, (int) reader->numChannels);
        const auto writer = juce::FlacAudioFormat().createWriterFor (out, juce::AudioFormatWriterOptions{}.withSampleRate (reader->sampleRate).withNumChannels (channels)
                                                                              .withBitsPerSample (reader->bitsPerSample <= 16 && ! reader->usesFloatingPointData ? 16 : 24));
        if (writer == nullptr) return R::fail (called + " has an unusual sample rate");
        juce::AudioBuffer<float> b (channels, 65536);
        for (juce::int64 at = 0; at < reader->lengthInSamples; at += b.getNumSamples())
        {
            if (isCancelled()) return R::fail ("Cancelled");
            const auto n = (int) juce::jmin<juce::int64> (b.getNumSamples(), reader->lengthInSamples - at);
            if (! reader->read (&b, 0, n, at, true, true)) return R::fail (called + " can't be read to the end");
            b.applyGain (0, n, gain);
            if (! writer->writeFromAudioSampleBuffer (b, 0, n)) return R::fail ("There isn't enough space on the disk");
        }
    }
    return temp.overwriteTargetFileWithTemporary() ? R::ok() : R::fail ("Can't write to " + folder.getFullPathName());
}

SampleStream* SampleStore::stream (const SampleZone& z) noexcept
{
    for (auto& s : streams)
    {
        int expected = SampleStream::free;
        if (! s.state.compare_exchange_strong (expected, SampleStream::claimed, std::memory_order_acquire)) continue;
        s.zone = &z;
        s.written.store (z.loaded(), std::memory_order_relaxed);
        s.read.store (z.loaded(), std::memory_order_relaxed);
        s.state.store (SampleStream::active, std::memory_order_release);
        return &s;
    }
    return nullptr;
}

void SampleStore::run()
{
    constexpr int worthwhile = 4096;
    while (! threadShouldExit())
    {
        // Whoever is closest to running out goes first
        SampleStream* neediest = nullptr;
        auto least = std::numeric_limits<juce::int64>::max();
        for (auto& s : streams)
        {
            const auto state = s.state.load (std::memory_order_acquire);
            if (state == SampleStream::ending)
            {
                s.reader = nullptr;
                s.state.store (SampleStream::free, std::memory_order_release);
            }
            if (state != SampleStream::active) continue;
            const auto w = s.written.load (std::memory_order_relaxed);
            const auto ahead = w - s.read.load (std::memory_order_acquire);
            if (w >= s.zone->length || ahead > SampleStream::frames - worthwhile || ahead >= least) continue;
            least = ahead;
            neediest = &s;
        }
        // Polled, because waking a thread isn't safe to do from the audio thread. There is
        // far more in memory than this takes.
        if (neediest != nullptr) fill (*neediest);
        else                     wait (4);
    }
}

void SampleStore::fill (SampleStream& s)
{
    const auto& z = *s.zone;
    const auto from = s.written.load (std::memory_order_relaxed);
    const auto isShortLoop = z.loopEnd > 0 && z.loopStart == 0 && z.loaded() % z.loopEnd == 0; // all of it is in memory
    if (s.reader == nullptr && ! isShortLoop)
        if (auto in = z.file.createInputStream()) s.reader.reset (flac.createReaderFor (in.release(), true));

    const auto room = SampleStream::frames - (from - s.read.load (std::memory_order_acquire));
    const auto n = (int) juce::jmin<juce::int64> (room, 8192, z.length - from);
    left.assign ((size_t) n, 0);
    right.assign ((size_t) n, 0);
    int* const channels[] { left.data(), right.data() };
    for (int done = 0; done < n && s.reader != nullptr;) // on failure it plays as silence
    {
        auto at = from + done;
        auto part = n - done;
        if (z.loopEnd > 0)
        {
            if (at >= z.loopEnd) at = z.loopStart + (at - z.loopEnd) % (z.loopEnd - z.loopStart);
            part = (int) juce::jmin<juce::int64> (part, z.loopEnd - at);
        }
        int* const to[] { channels[0] + done, channels[1] + done };
        s.reader->read (to, 2, at, part, true);
        done += part;
    }

    for (int i = 0; i < n; ++i)
    {
        if (isShortLoop)
        {
            const auto* m = z.start.data() + 2 * (size_t) ((from + i) % z.loaded());
            left[(size_t) i] = m[0] * 65536;
            right[(size_t) i] = m[1] * 65536;
        }
        auto* f = s.ring.data() + 2 * (size_t) ((from + i) & (SampleStream::frames - 1));
        f[0] = (juce::int16) (left[(size_t) i] >> 16);
        f[1] = (juce::int16) (right[(size_t) i] >> 16);
    }
    s.written.store (from + n, std::memory_order_release);
}

} // namespace ek
