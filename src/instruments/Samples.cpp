#include "Samples.h"

namespace ek
{

static constexpr double secondsInMemory = 0.4;

SampleBank::SampleBank (juce::String i, juce::File f) : id (std::move (i)), folder (std::move (f))
{
    if (folder == juce::File()) current = State::missing;
    else                        loader = std::thread ([this] { load(); });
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
std::atomic<bool> SampleStore::patient { false };

SampleStore::SampleStore() : Thread ("Sample streaming")
{
    for (auto& s : streams) s.ring.resize ((size_t) SampleStream::frames * 2);
}

SampleStore::~SampleStore() { stopThread (4000); }

juce::File SampleStore::folderFor (const juce::String& id)
{
    using F = juce::File;
    const auto program = F::getSpecialLocation (F::currentExecutableFile).getLinkedTarget().getParentDirectory();
    const F places[] {
        juce::SystemStats::getEnvironmentVariable ("EASYKEYS_SAMPLES", {}).isNotEmpty()
            ? F (juce::SystemStats::getEnvironmentVariable ("EASYKEYS_SAMPLES", {})) : F(),
       #if JUCE_LINUX || JUCE_BSD
        F ("~/.local/share/EasyKeys/samples"),
        program.getSiblingFile ("share/EasyKeys/samples"), // installed for everyone
       #elif JUCE_MAC
        program.getSiblingFile ("Resources/samples"),
        F ("~/Library/Application Support/EasyKeys/samples"),
       #else
        F::getSpecialLocation (F::userApplicationDataDirectory).getChildFile ("EasyKeys/samples"),
       #endif
        program.getChildFile ("samples") };

    for (const auto& p : places)
        if (p != F() && p.getChildFile (id).getChildFile ("bank.xml").existsAsFile()) return p.getChildFile (id);
    return {};
}

const SampleBank* SampleStore::get (const juce::String& id)
{
    for (const auto& b : banks) if (b->id == id) return b.get();
    if (! isThreadRunning()) startThread (Priority::high);
    banks.push_back (std::make_unique<SampleBank> (id, folderFor (id)));
    return banks.back().get();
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
    if (s.reader == nullptr)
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
        auto* f = s.ring.data() + 2 * (size_t) ((from + i) & (SampleStream::frames - 1));
        f[0] = (juce::int16) (left[(size_t) i] >> 16);
        f[1] = (juce::int16) (right[(size_t) i] >> 16);
    }
    s.written.store (from + n, std::memory_order_release);
}

} // namespace ek
