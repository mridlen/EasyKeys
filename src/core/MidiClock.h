#pragma once

#include <juce_audio_devices/juce_audio_devices.h>
#include <mutex>

namespace ek
{

/** MIDI clock: the song's tempo sent to drum machines, sequencers and effects, 24 ticks to a beat and
    in time with what is heard, with Start, Stop and Continue as the backing track starts and stops. And
    the other way: the tempo of a clock that comes in, for the song to follow. */
class MidiClock final : private juce::Thread
{
public:
    MidiClock();
    ~MidiClock() override;

    //==========================================================================
    /** The MIDI outputs to send to, by name. Message thread. */
    void sendTo (const juce::StringArray& names);
    juce::StringArray sendsTo() const;
    void reopen(); // after devices come or go
    static juce::StringArray outputNames(); // those there are

    /** Called after each block: the beat at its end, and when that is heard, in milliseconds as
        juce::Time::getMillisecondCounterHiRes() counts. Audio thread. */
    void heard (double beat, double tempo, bool trackPlays, double whenHeard) noexcept;

    /** Where the ticks go, instead of the outputs: for the tests. */
    void sendInstead (std::function<void (const juce::MidiMessage&)>);

    //==========================================================================
    std::atomic<bool> follows { false };

    /** Clock from another device, and while it is followed its Start, Stop and Continue. True if it was one of them,
        which nothing else should hear. Not followed, those three are a keyboard's transport buttons. MIDI thread. */
    bool received (const juce::MidiMessage&, double now);

    /** The tempo of the clock that comes in, or 0 when none has come for a while. Any thread. */
    double followedTempo() const;
    /** How many times it was told to start. */
    juce::uint32 starts() const noexcept { return startCount.load(); }

private:
    void run() override;
    void send (const juce::MidiMessage&);

    struct Heard { double beat = 0.0, tempo = 120.0, when = 0.0; bool plays = false; };
    juce::SpinLock heardLock;
    Heard latest;
    std::atomic<bool> hasHeard { false };

    mutable std::mutex outputsLock;
    std::vector<std::unique_ptr<juce::MidiOutput>> outputs;
    juce::StringArray wanted;
    std::function<void (const juce::MidiMessage&)> instead;

    // Following
    static constexpr int ticksKept = 48;
    std::array<double, ticksKept> tickTimes {};
    int ticksIn = 0, newest = -1;
    std::atomic<double> followed { 0.0 }, lastTick { 0.0 };
    std::atomic<juce::uint32> startCount { 0 };
};

} // namespace ek
