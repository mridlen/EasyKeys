#include "Urgency.h"

#if JUCE_LINUX
 #include <cerrno>
 #include <csignal>
 #include <dlfcn.h>
 #include <sched.h>
 #include <sys/resource.h>
 #include <sys/syscall.h>
 #include <unistd.h>
#endif

namespace ek
{

#if JUCE_LINUX

static constexpr int numSlots = 16;
static constexpr int level = 15;                                    // below the sound server's own, which is 20
static constexpr rlim_t stepBackAfter = 100000, killedAfter = 200000; // microseconds; RealtimeKit insists on the second
static std::array<std::atomic<int>, numSlots> members;              // thread ids; 0 for none
static std::atomic<bool> uneven { false };
static std::atomic<int> steppedBack { 0 };
static std::atomic<Urgency::State> current { Urgency::State::unknown };

static bool isUrgent (int id) noexcept
{
    const auto policy = sched_getscheduler (id);
    return policy >= 0 && ((policy & ~SCHED_RESET_ON_FORK) == SCHED_RR || (policy & ~SCHED_RESET_ON_FORK) == SCHED_FIFO);
}

static void makeOrdinary (int id) noexcept
{
    const sched_param p {};
    sched_setscheduler (id, SCHED_OTHER | SCHED_RESET_ON_FORK, &p); // refused without that flag, as RealtimeKit has set it
}

/** A thread has gone on for too long. Only calls what a signal handler may. */
static void stepBack (int)
{
    const auto before = errno;
    makeOrdinary (Urgency::currentThread());
    for (auto& m : members)
        if (const auto id = m.load()) makeOrdinary (id);
    uneven = false;
    current = Urgency::State::unknown;
    steppedBack.fetch_add (1);
    errno = before;
}

/** The kernel moves the first of these each time it is reached, and the sound server's library
    sets them both to the same, which would leave no time to step back. */
static bool setTimeLimits()
{
    rlimit r {};
    if (getrlimit (RLIMIT_RTTIME, &r) != 0) return false;
    if (r.rlim_cur == stepBackAfter && r.rlim_max <= killedAfter) return true;
    r.rlim_max = juce::jmin (r.rlim_max, killedAfter);
    r.rlim_cur = juce::jmin (r.rlim_max / 2, stepBackAfter);
    return setrlimit (RLIMIT_RTTIME, &r) == 0;
}

/** Asks RealtimeKit over D-Bus. The library is there on any desktop, and is only looked for
    when needed, so that EasyKeys still starts where it isn't. */
class RealtimeKit
{
public:
    RealtimeKit()
    {
        lib = dlopen ("libdbus-1.so.3", RTLD_NOW | RTLD_LOCAL);
        if (lib == nullptr) return;
        const auto ok = find (getReady, "dbus_threads_init_default") && find (connect, "dbus_bus_get_private") && find (exitOnDisconnect, "dbus_connection_set_exit_on_disconnect")
                     && find (newCall, "dbus_message_new_method_call") && find (append, "dbus_message_append_args")
                     && find (send, "dbus_connection_send_with_reply_and_block") && find (dropMessage, "dbus_message_unref")
                     && find (close, "dbus_connection_close") && find (dropConnection, "dbus_connection_unref");
        if (! ok) return;
        if (! getReady()) return; // for use by several threads, as the sound server's library may be using it too
        bus = connect (1, nullptr); // the system's
        if (bus != nullptr) exitOnDisconnect (bus, 0); // or it would end the program
    }

    ~RealtimeKit()
    {
        if (bus != nullptr) { close (bus); dropConnection (bus); }
        // The library stays: it isn't made to be unloaded
    }

    bool ask (int thread)
    {
        if (bus == nullptr) return false;
        auto* m = newCall ("org.freedesktop.RealtimeKit1", "/org/freedesktop/RealtimeKit1", "org.freedesktop.RealtimeKit1", "MakeThreadRealtime");
        if (m == nullptr) return false;
        const auto id = (juce::uint64) thread;
        const auto wanted = (juce::uint32) level;
        void* reply = nullptr;
        if (append (m, (int) 't', &id, (int) 'u', &wanted, 0)) reply = send (bus, m, 2000, nullptr);
        dropMessage (m);
        if (reply != nullptr) dropMessage (reply);
        return reply != nullptr;
    }

private:
    template <typename F> bool find (F& f, const char* name) { f = reinterpret_cast<F> (dlsym (lib, name)); return f != nullptr; }

    void* lib = nullptr;
    void* bus = nullptr;
    juce::uint32 (*getReady)() = nullptr;
    void* (*connect) (int, void*) = nullptr;
    void (*exitOnDisconnect) (void*, juce::uint32) = nullptr;
    void* (*newCall) (const char*, const char*, const char*, const char*) = nullptr;
    juce::uint32 (*append) (void*, int, ...) = nullptr;
    void* (*send) (void*, void*, int, void*) = nullptr;
    void (*dropMessage) (void*) = nullptr;
    void (*close) (void*) = nullptr;
    void (*dropConnection) (void*) = nullptr;
};

static bool makeUrgent (const std::vector<int>& ids)
{
    // One at a time: the D-Bus library sets itself up when it is first used
    static juce::CriticalSection asking;
    const juce::ScopedLock lock (asking);

    if (! setTimeLimits()) return false;
    std::unique_ptr<RealtimeKit> kit;
    for (const auto id : ids)
    {
        if (isUrgent (id)) continue; // by the sound server, or already
        sched_param p {};
        p.sched_priority = level;
        if (sched_setscheduler (id, SCHED_RR | SCHED_RESET_ON_FORK, &p) == 0) continue; // some systems allow it outright
        if (kit == nullptr) kit = std::make_unique<RealtimeKit>();
        if (! kit->ask (id)) return false;
    }
    return true;
}

int Urgency::currentThread() noexcept { return (int) syscall (SYS_gettid); }

void Urgency::join() noexcept
{
    const auto id = currentThread();
    for (auto& m : members) if (m == id) return;
    for (auto& m : members)
    {
        int none = 0;
        if (m.compare_exchange_strong (none, id)) return;
    }
}

void Urgency::leave (int id) noexcept
{
    for (auto& m : members) { auto is = id; m.compare_exchange_strong (is, 0); }
}

Urgency::Urgency() : Thread ("Sound priority")
{
    struct sigaction a {};
    a.sa_handler = stepBack;
    a.sa_flags = SA_RESTART;
    sigemptyset (&a.sa_mask);
    sigaction (SIGXCPU, &a, nullptr);
    startThread (Priority::normal);
}

Urgency::~Urgency() { stopThread (8000); } // the handler stays, as some thread may still be urgent

void Urgency::run()
{
    int seen = steppedBack;
    juce::uint32 quietUntil = 0;
    std::vector<int> refusedFor;
    while (! threadShouldExit())
    {
        wait (100);
        const auto now = juce::Time::getMillisecondCounter();
        if (const auto times = steppedBack.load(); times != seen) { seen = times; quietUntil = now + 3000; }

        std::vector<int> ids;
        for (auto& m : members) if (const auto id = m.load()) ids.push_back (id);
        const auto urgent = (size_t) std::count_if (ids.begin(), ids.end(), isUrgent);
        if (ids.empty()) { uneven = false; current = State::unknown; refusedFor.clear(); continue; }

        if (urgent == ids.size())
        {
            setTimeLimits();
            uneven = false;
            current = State::granted;
            continue;
        }
        uneven = urgent > 0;
        if (now < quietUntil || ids == refusedFor) continue;
        if (makeUrgent (ids)) { uneven = false; current = State::granted; }
        else                  { refusedFor = ids; current = State::refused; } // the answer won't change, so don't keep asking
    }
}

bool Urgency::isUneven() noexcept              { return uneven.load (std::memory_order_relaxed); }
Urgency::State Urgency::state() noexcept       { return current; }

#else

Urgency::Urgency() : Thread ("Sound priority") {}
Urgency::~Urgency() = default;
void Urgency::run() {}
void Urgency::join() noexcept {}
void Urgency::leave (int) noexcept {}
int Urgency::currentThread() noexcept          { return 0; }
bool Urgency::isUneven() noexcept              { return false; }
Urgency::State Urgency::state() noexcept       { return State::unknown; }

#endif

void Urgency::leave() noexcept { leave (currentThread()); }

} // namespace ek
