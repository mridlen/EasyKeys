#include "Bell.h"

#if JUCE_WINDOWS
 #include <windows.h>
#else
 #include <cerrno>
 #include <ctime>
 #include <fcntl.h>
 #include <semaphore.h>
 #include <unistd.h>
#endif

namespace ek
{

#if JUCE_WINDOWS

Bell::Bell (const juce::String& n, bool make) : name ("Local\\" + n)
{
    handle = make ? CreateSemaphoreW (nullptr, 0, 0x7fffffff, name.toWideCharPointer())
                  : OpenSemaphoreW (SEMAPHORE_MODIFY_STATE | SYNCHRONIZE, FALSE, name.toWideCharPointer());
}

Bell::~Bell() { if (handle != nullptr) CloseHandle (handle); }
void Bell::ring() noexcept { ReleaseSemaphore (handle, 1, nullptr); }
bool Bell::wait (double seconds) noexcept { return WaitForSingleObject (handle, (DWORD) juce::jmax (1.0, seconds * 1000.0)) == WAIT_OBJECT_0; }
void Bell::forgetName() {} // Windows does that by itself

#else

Bell::Bell (const juce::String& n, bool make) : name ("/" + n)
{
    auto* s = make ? sem_open (name.toRawUTF8(), O_CREAT | O_EXCL, 0600, 0) : sem_open (name.toRawUTF8(), 0);
    handle = s == SEM_FAILED ? nullptr : s;
}

Bell::~Bell() { if (handle != nullptr) sem_close (static_cast<sem_t*> (handle)); }
void Bell::ring() noexcept { sem_post (static_cast<sem_t*> (handle)); }
void Bell::forgetName() { sem_unlink (name.toRawUTF8()); }

bool Bell::wait (double seconds) noexcept
{
    auto* s = static_cast<sem_t*> (handle);
   #if JUCE_MAC
    // There is no waiting with a time limit here, so it looks often instead
    const auto end = juce::Time::getMillisecondCounterHiRes() + seconds * 1000.0;
    while (sem_trywait (s) != 0)
    {
        if (juce::Time::getMillisecondCounterHiRes() >= end) return false;
        usleep (seconds > 0.05 ? 500 : 50);
    }
    return true;
   #else
    timespec t {};
    clock_gettime (CLOCK_REALTIME, &t);
    const auto nanos = (juce::int64) t.tv_nsec + (juce::int64) (seconds * 1.0e9);
    t.tv_sec += (time_t) (nanos / 1000000000);
    t.tv_nsec = (long) (nanos % 1000000000);
    while (sem_timedwait (s, &t) != 0) if (errno != EINTR) return false;
    return true;
   #endif
}

#endif

} // namespace ek
