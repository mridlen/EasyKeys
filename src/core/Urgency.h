#pragma once

#include <juce_core/juce_core.h>

namespace ek
{

/** Lets the threads that make the sound go before other programs.

    macOS and Windows arrange this by themselves. On Linux an ordinary program has to ask a
    service called RealtimeKit, which takes too long to do while there is sound. So threads
    sign up here, which takes no time, and another thread does the asking for them.

    Linux kills a program if such a thread goes on for too long without a pause, as it could
    when there is more to play than the computer can manage. Before it comes to that they all
    step back to being ordinary threads, and ask again a little later. */
class Urgency final : private juce::Thread
{
public:
    Urgency();
    ~Urgency() override;

    static void join() noexcept;  // the calling thread, from here on. Safe while there is sound.
    static void leave() noexcept; // before it ends
    static void leave (int id) noexcept;
    static int currentThread() noexcept;

    /** True when some of them go first and others don't: those should not wait for these. */
    static bool isUneven() noexcept;

    enum class State { unknown, granted, refused };
    static State state() noexcept; // unknown while there is no sound, and on other systems

private:
    void run() override;
};

} // namespace ek
