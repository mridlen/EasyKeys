#include "MidiClock.h"
#include <thread>

namespace ek
{

MidiClock::MidiClock() : Thread ("MIDI clock") { startThread (juce::Thread::Priority::highest); }

MidiClock::~MidiClock() { stopThread (2000); }

//==============================================================================
juce::StringArray MidiClock::outputNames()
{
    juce::StringArray all;
    for (const auto& d : juce::MidiOutput::getAvailableDevices())
        if (! d.name.containsIgnoreCase ("Midi Through")) all.addIfNotAlreadyThere (d.name);
    return all;
}

void MidiClock::sendTo (const juce::StringArray& names)
{
    wanted = names;
    reopen();
}

juce::StringArray MidiClock::sendsTo() const { return wanted; }

void MidiClock::reopen()
{
    std::vector<std::unique_ptr<juce::MidiOutput>> now;
    for (const auto& d : juce::MidiOutput::getAvailableDevices())
        if (wanted.contains (d.name))
            if (auto o = juce::MidiOutput::openDevice (d.identifier)) now.push_back (std::move (o));
    {
        const std::scoped_lock l (outputsLock);
        outputs.swap (now);
    }
    notify(); // it sleeps while there is nowhere to send to. The old ones close here, outside the lock.
}

void MidiClock::heard (double beat, double tempo, bool trackPlays, double whenHeard) noexcept
{
    const juce::SpinLock::ScopedTryLockType l (heardLock);
    if (! l.isLocked()) return; // the next block says it again
    latest = { beat, tempo, whenHeard, trackPlays };
    hasHeard.store (true, std::memory_order_release);
}

void MidiClock::sendInstead (std::function<void (const juce::MidiMessage&)> f)
{
    {
        const std::scoped_lock l (outputsLock);
        instead = std::move (f);
    }
    notify();
}

void MidiClock::send (const juce::MidiMessage& m)
{
    const std::scoped_lock l (outputsLock);
    if (instead) { instead (m); return; }
    for (auto& o : outputs) o->sendMessageNow (m);
}

void MidiClock::run()
{
    constexpr auto tick = 1.0 / 24.0;
    auto nextTick = -1.0;
    auto wasPlaying = false;
    while (! threadShouldExit())
    {
        auto hasOutputs = false;
        {
            const std::scoped_lock l (outputsLock);
            hasOutputs = instead != nullptr || ! outputs.empty();
        }
        if (! hasOutputs || ! hasHeard.load (std::memory_order_acquire))
        {
            nextTick = -1.0;
            wasPlaying = false;
            wait (hasOutputs ? 20 : -1); // no song plays yet, or nobody listens
            continue;
        }

        Heard h;
        {
            const juce::SpinLock::ScopedLockType l (heardLock);
            h = latest;
        }
        const auto perMs = juce::jlimit (10.0, 400.0, h.tempo) / 60000.0;
        const auto now = juce::Time::getMillisecondCounterHiRes();
        const auto beat = h.beat + (now - h.when) * perMs; // as it is heard now

        // The backing track starts and stops whatever follows
        if (h.plays != wasPlaying)
        {
            wasPlaying = h.plays;
            if (! h.plays) send (juce::MidiMessage::midiStop());
            else if (beat < 0.25) // from its beginning, where the song's beat starts again
            {
                send (juce::MidiMessage::midiStart());
                nextTick = beat <= 0.0 ? 0.0 : std::ceil (beat / tick) * tick;
            }
            else
            {
                const auto sixteenth = juce::jmin (16383, (int) std::ceil (beat * 4.0));
                send (juce::MidiMessage::songPositionPointer (sixteenth));
                send (juce::MidiMessage::midiContinue());
                nextTick = sixteenth / 4.0;
            }
        }
        if (nextTick < 0.0 || std::abs (nextTick - beat) > 1.0) nextTick = std::ceil (beat / tick) * tick; // the first, or after a jump
        while (nextTick <= beat)
        {
            send (juce::MidiMessage::midiClock());
            nextTick += tick;
        }

        // Asleep until just before the next tick, then a little at a time
        const auto ms = (nextTick - beat) / perMs;
        if (ms > 3.0) wait ((int) ms - 2);
        else          std::this_thread::sleep_for (std::chrono::microseconds (200));
    }
}

//==============================================================================
bool MidiClock::received (const juce::MidiMessage& m, double now)
{
    if (m.isMidiClock())
    {
        if (! follows.load (std::memory_order_relaxed)) return true;
        if (ticksIn > 0 && now - tickTimes[(size_t) newest] > 1000.0) ticksIn = 0; // it stopped, and starts again
        newest = (newest + 1) % ticksKept;
        tickTimes[(size_t) newest] = now;
        ticksIn = juce::jmin (ticksIn + 1, ticksKept);
        if (ticksIn >= 24)
        {
            const auto oldest = (newest - (ticksIn - 1) + ticksKept) % ticksKept;
            const auto each = (now - tickTimes[(size_t) oldest]) / (ticksIn - 1);
            if (each > 0.0) followed = juce::jlimit (20.0, 400.0, 60000.0 / (each * 24.0));
        }
        lastTick = now;
        return true;
    }
    if (m.isSongPositionPointer()) return true;
    if (! follows.load (std::memory_order_relaxed)) return false; // a keyboard's own transport buttons, for the backing track
    if (m.isMidiStart()) ++startCount;
    return m.isMidiStart() || m.isMidiStop() || m.isMidiContinue();
}

double MidiClock::followedTempo() const
{
    if (! follows.load (std::memory_order_relaxed) || juce::Time::getMillisecondCounterHiRes() - lastTick.load() > 1000.0) return 0.0;
    return followed.load();
}

} // namespace ek
