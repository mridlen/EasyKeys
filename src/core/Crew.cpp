#include "Crew.h"
#include <thread>
#if JUCE_LINUX || JUCE_BSD
 #include <pthread.h>
#endif
#if JUCE_INTEL
 #include <immintrin.h>
#endif

namespace ek
{

struct Crew::Helper final : juce::Thread
{
    explicit Helper (Crew& c) : Thread ("Audio helper"), crew (c) {}
    void run() override { crew.help(); }
    Crew& crew;
};

Crew::Crew() = default;
Crew::~Crew() { stop(); }

/** Waiting for helpers that were put aside for other programs would be worse than doing
    everything alone. That can only happen when the audio thread has a privilege they lack. */
static bool isCallerUrgent()
{
   #if JUCE_LINUX || JUCE_BSD
    int policy = 0;
    sched_param p {};
    return pthread_getschedparam (pthread_self(), &policy, &p) == 0 && policy != SCHED_OTHER;
   #else
    return true;
   #endif
}

static void breathe()
{
   #if JUCE_INTEL
    _mm_pause();
   #elif defined (__aarch64__) || defined (__arm64__)
    __asm__ __volatile__ ("yield");
   #endif
}

int Crew::sensibleSize()
{
    return juce::jlimit (0, 3, juce::SystemStats::getNumPhysicalCpus() - 1);
}

void Crew::start (int wanted, double sampleRate, int block)
{
    stop();
    urgent = true;
    for (int i = 0; i < wanted; ++i)
    {
        auto h = std::make_unique<Helper> (*this);
        const auto options = juce::Thread::RealtimeOptions{}.withPriority (8).withApproximateAudioProcessingTime (block, sampleRate);
        if (! h->startRealtimeThread (options))
        {
            urgent = false;
            if (! h->startThread (juce::Thread::Priority::highest)) continue;
        }
        helpers.push_back (std::move (h));
    }
}

void Crew::stop()
{
    leaving = true;
    bell.release ((std::ptrdiff_t) helpers.size());
    for (auto& h : helpers) h->stopThread (-1);
    helpers.clear();
    while (bell.try_acquire()) {}
    leaving = false;
}

bool Crew::takeOne (juce::uint32 mine)
{
    auto t = ticket.load (std::memory_order_acquire);
    for (;;)
    {
        const auto count = (int) ((t >> 16) & 0xffff), next = (int) (t & 0xffff);
        if ((juce::uint32) (t >> 32) != mine || next >= count) return false;
        if (! ticket.compare_exchange_weak (t, t + 1, std::memory_order_acq_rel, std::memory_order_acquire)) continue;
        work (context, next); // the round can't end before this is done, so these stay as they are
        unfinished.fetch_sub (1, std::memory_order_acq_rel);
        return true;
    }
}

void Crew::help()
{
    const juce::ScopedNoDenormals noDenormals;
    for (;;)
    {
        bell.acquire();
        if (leaving) return;
        const auto mine = (juce::uint32) (ticket.load (std::memory_order_acquire) >> 32);
        while (takeOne (mine)) {}
    }
}

void Crew::run (int count, Work w, void* c)
{
    jassert (count < 0xffff);
    if (count < 2 || helpers.empty() || (! urgent && isCallerUrgent()))
    {
        for (int i = 0; i < count; ++i) w (c, i);
        return;
    }
    work = w;
    context = c;
    unfinished.store (count, std::memory_order_relaxed);
    ticket.store (pack (++round, count, 0), std::memory_order_release);
    bell.release (juce::jmin (count - 1, size()));

    while (takeOne (round)) {}
    for (int spins = 0; unfinished.load (std::memory_order_acquire) > 0; ++spins)
        if (spins < 4000) breathe(); else std::this_thread::yield();
}

} // namespace ek
