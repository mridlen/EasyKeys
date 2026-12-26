#include "PluginLink.h"
#include "../core/SystemUse.h"
#include "PluginWorker.h"

namespace ek
{

std::atomic<bool> PluginLink::patient { false };

void PluginPost::send (PluginMessage type, const juce::MemoryOutputStream& what)
{
    const auto n = (juce::uint32) what.getDataSize();
    const juce::ScopedLock l (lock);
    waiting.append (&n, 4);
    waiting.append (&type, 1);
    waiting.append (what.getData(), n);
}

void PluginPost::pump (const std::function<void (PluginMessage, juce::MemoryInputStream&)>& receive)
{
    {
        const juce::ScopedLock l (lock);
        if (const auto n = out.write (waiting.getData(), (juce::uint32) juce::jmin<size_t> (waiting.getSize(), PluginShared::Pipe::size)); n > 0) waiting.removeSection (0, n);
    }
    in.readAll (arrived);
    size_t at = 0;
    while (arrived.getSize() - at >= 5)
    {
        juce::uint32 n = 0;
        memcpy (&n, juce::addBytesToPointer (arrived.getData(), at), 4);
        if (n > longest) { arrived.reset(); return; } // a plugin has written where it shouldn't
        if (arrived.getSize() - at - 5 < n) break;
        const auto type = *static_cast<const PluginMessage*> (juce::addBytesToPointer (arrived.getData(), at + 4));
        juce::MemoryInputStream s (juce::addBytesToPointer (arrived.getData(), at + 5), n, false);
        receive (type, s);
        at += 5 + n;
    }
    if (at > 0) arrived.removeSection (0, at);
}

//==============================================================================
static juce::File folderForMemory()
{
   #if JUCE_LINUX
    if (const juce::File shm ("/dev/shm"); shm.isDirectory() && shm.hasWriteAccess()) return shm; // never goes to disk
   #endif
    return juce::File::getSpecialLocation (juce::File::tempDirectory);
}

PluginLink::PluginLink (const juce::PluginDescription& d, double sampleRate, int block, const juce::MemoryBlock& s)
    : Thread ("Plugin link"), name ("ek" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt64())), file (folderForMemory().getChildFile (name))
{
    owed.ensureSize (8192);
    if (file.create().wasOk())
    {
        {
            juce::FileOutputStream out (file);
            out.writeRepeatedByte (0, sizeof (PluginShared));
        }
        memory = std::make_unique<juce::MemoryMappedFile> (file, juce::MemoryMappedFile::readWrite);
    }
    if (memory != nullptr && memory->getData() != nullptr && memory->getSize() >= sizeof (PluginShared))
    {
        shared = static_cast<PluginShared*> (memory->getData());
        go = std::make_unique<Bell> (name + "a", true);
        done = std::make_unique<Bell> (name + "b", true);
        post = std::make_unique<PluginPost> (shared->toPlugin, shared->toHost);
    }
    if (shared == nullptr || ! go->isValid() || ! done->isValid())
    {
        problem = "There is no memory to share with it";
        current = State::failed;
        triggerAsyncUpdate();
        return;
    }

    juce::MemoryOutputStream m;
    m.writeString (d.createXml()->toString());
    m.writeInt64 ((juce::int64) s.getSize());
    m.write (s.getData(), s.getSize());
    post->send (PluginMessage::load, m);
    prepare (sampleRate, block);
    startThread();
}

PluginLink::~PluginLink()
{
    cancelPendingUpdate();
    if (shared != nullptr) { shared->quits = 1; if (go != nullptr && go->isValid()) go->ring(); }
    stopThread (5000);
    cancelPendingUpdate();
    for (auto* b : { go.get(), done.get() }) if (b != nullptr && b->isValid()) b->forgetName();
    memory = nullptr;
    file.deleteFile();
}

bool PluginLink::launch()
{
    SystemUse::processStarted();
    return process.start (juce::StringArray { PluginWorker::program().getFullPathName(), "--plugin-worker=" + file.getFullPathName() }, 0);
}

void PluginLink::run()
{
    const auto end = [this] (State s) { current = s; triggerAsyncUpdate(); };
    if (! launch()) { problem = "It couldn't be started"; end (State::failed); return; }

    auto beat = (juce::uint32) 0;
    auto lastSeen = juce::Time::getMillisecondCounter();
    auto isAttached = false;
    auto answered = (juce::uint32) 0;
    auto lastAnswer = lastSeen;
    while (! threadShouldExit())
    {
        ++shared->hostBeat;
        post->pump ([this] (PluginMessage type, juce::MemoryInputStream& in)
        {
            {
                const juce::ScopedLock l (lock);
                arrived.push_back ({ type, {} });
                in.readIntoMemoryBlock (arrived.back().data);
            }
            triggerAsyncUpdate();
        });
        if (! isAttached && shared->isAttached != 0)
        {
            isAttached = true;
           #if ! JUCE_WINDOWS
            file.deleteFile(); // both have it now, and nothing is left behind whatever happens
           #endif
            go->forgetName();
            done->forgetName();
        }

        const auto now = juce::Time::getMillisecondCounter();
        if (const auto b = shared->pluginBeat.load(); b != beat) { beat = b; lastSeen = now; }
        // Some take long to load. After that its own thread counts, which only stops along with everything else in it.
        // Its sound may hang while that goes on, so a block that is never answered counts too.
        const auto a = shared->answered.load();
        if (a != answered || a == shared->asked.load() || shared->ready.load() != wanted.load()) { answered = a; lastAnswer = now; }
        if (! process.isRunning() || now - lastSeen > 20000 || now - lastAnswer > 3000)
        {
            end (State::stopped);
            break;
        }
        wait (isAttached && current == State::running ? 10 : 4);
    }
    if (! process.waitForProcessToFinish (shared->quits != 0 ? 200 : 0)) process.kill();
    process.waitForProcessToFinish (1000); // or it would stay in the system's list
}

void PluginLink::handleAsyncUpdate()
{
    std::vector<Arrived> now;
    {
        const juce::ScopedLock l (lock);
        now.swap (arrived);
    }
    for (const auto& a : now)
    {
        juce::MemoryInputStream in (a.data, false);
        switch (a.type)
        {
            case PluginMessage::loaded:
            {
                std::vector<Control> all;
                for (auto n = juce::jlimit (0, 100000, in.readInt()); --n >= 0 && ! in.isExhausted();)
                {
                    Control c;
                    c.id = in.readString(); c.name = in.readString(); c.text = in.readString();
                    c.value = in.readFloat(); c.defaultValue = in.readFloat(); c.steps = in.readInt();
                    all.push_back (std::move (c));
                }
                hasWindow = in.readBool();
                if (current == State::starting) current = State::running; // only now, so that what it has is known when it plays
                if (onLoaded) onLoaded (all);
                break;
            }
            case PluginMessage::parameter:
            {
                const auto i = in.readInt();
                const auto v = in.readFloat();
                const auto t = in.readString();
                if (onControl) onControl (i, v, t, in.readBool());
                break;
            }
            case PluginMessage::state: if (onState) onState (a.data); break;
            case PluginMessage::failed: problem = in.readString(); current = State::failed; break;
            case PluginMessage::windowClosed: if (onWindowClosed) onWindowClosed(); break;
            case PluginMessage::load: case PluginMessage::prepare: case PluginMessage::showWindow: break; // only go the other way
        }
    }
    if ((current == State::failed || current == State::stopped) && onEnded) onEnded();
}

void PluginLink::prepare (double sampleRate, int block)
{
    if (post == nullptr) return;
    rate = sampleRate;
    const auto n = wanted.load() + 1;
    wanted = n;
    juce::MemoryOutputStream m;
    m.writeInt ((int) n);
    m.writeDouble (sampleRate);
    m.writeInt (juce::jlimit (1, PluginShared::maxFrames, block));
    post->send (PluginMessage::prepare, m);
}

void PluginLink::setControl (int index, float value)
{
    if (post == nullptr) return;
    juce::MemoryOutputStream m;
    m.writeInt (index);
    m.writeFloat (value);
    post->send (PluginMessage::parameter, m);
}

void PluginLink::showWindow()
{
    if (post != nullptr) post->send (PluginMessage::showWindow, {});
}

void PluginLink::setState (const juce::MemoryBlock& s)
{
    if (post == nullptr) return;
    juce::MemoryOutputStream m;
    m.write (s.getData(), s.getSize());
    post->send (PluginMessage::state, m);
}

//==============================================================================
bool PluginLink::answer (double seconds) noexcept
{
    const auto end = juce::Time::getMillisecondCounterHiRes() + seconds * 1000.0;
    while (shared->answered.load (std::memory_order_acquire) != number)
    {
        const auto left = (end - juce::Time::getMillisecondCounterHiRes()) * 0.001;
        if (left <= 0.0 || current.load() != State::running) return false;
        done->wait (juce::jmin (left, 0.25)); // may still ring for an earlier block, so it looks again
    }
    return true;
}

void PluginLink::render (juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midi, bool keepsInput, SongTime song) noexcept
{
    const auto total = buffer.getNumSamples();
    if (current.load() != State::running)
    {
        if (! keepsInput) buffer.clear();
        owed.clear();
        return;
    }
    for (int from = 0; from < total; from += PluginShared::maxFrames)
    {
        const auto n = juce::jmin (total - from, PluginShared::maxFrames);
        auto *l = buffer.getWritePointer (0, from), *r = buffer.getWritePointer (1, from);

        // Notes that it can't be told about now come later. Were they left out, one could sound for ever.
        const auto keep = [&] (int at) { for (const auto e : midi) if (e.samplePosition >= from && e.samplePosition < from + n && owed.data.size() < 7000) owed.addEvent (e.getMessage(), at); };
        const auto isReady = shared->ready.load (std::memory_order_acquire) == wanted.load();
        const auto seconds = patient ? 10.0 : 0.7 * n / rate.load();
        if (! isReady || (isLate && ! answer (patient ? 10.0 : 0.0)))
        {
            keep (0);
            if (keepsInput) continue;
            juce::FloatVectorOperations::clear (l, n);
            juce::FloatVectorOperations::clear (r, n);
            continue;
        }
        isLate = false;

        auto* to = shared->midi;
        const auto put = [&] (const juce::MidiMessage& m, int at)
        {
            const auto size = m.getRawDataSize();
            if (to + 8 + size > shared->midi + PluginShared::maxMidi) return;
            memcpy (to, &at, 4);
            memcpy (to + 4, &size, 4);
            memcpy (to + 8, m.getRawData(), (size_t) size);
            to += 8 + size;
        };
        for (const auto e : owed) put (e.getMessage(), 0);
        owed.clear();
        for (const auto e : midi) if (e.samplePosition >= from && e.samplePosition < from + n) put (e.getMessage(), e.samplePosition - from);

        shared->midiBytes = (int) (to - shared->midi);
        shared->frames = n;
        shared->tempo = song.tempo;
        shared->beat = song.beat < 0.0 ? -1.0 : song.beat + from / rate.load() * song.tempo / 60.0;
        shared->beatsInBar = song.beatsInBar;
        shared->resets.store (resets.load(), std::memory_order_relaxed);
        juce::FloatVectorOperations::copy (shared->audio[0], l, n);
        juce::FloatVectorOperations::copy (shared->audio[1], r, n);
        shared->asked.store (++number, std::memory_order_release);
        go->ring();
        isLate = ! answer (seconds);
        if (isLate)
        {
            if (keepsInput) continue;
            juce::FloatVectorOperations::clear (l, n);
            juce::FloatVectorOperations::clear (r, n);
            continue;
        }
        for (int ch = 0; ch < 2; ++ch)
        {
            auto* d = ch == 0 ? l : r;
            for (int i = 0; i < n; ++i) // nothing it makes may hurt what comes after it
            {
                const auto v = shared->audio[ch][i];
                d[i] = std::isfinite (v) ? juce::jlimit (-8.0f, 8.0f, v) : 0.0f;
            }
        }
    }
}

} // namespace ek
