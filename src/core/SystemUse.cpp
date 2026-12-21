#include "SystemUse.h"

#if JUCE_LINUX || JUCE_BSD
 #include <unistd.h>
#elif JUCE_MAC
 #include <libproc.h>
 #include <mach/mach.h>
 #include <mach/mach_time.h>
 #include <unistd.h>
#elif JUCE_WINDOWS
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
 #include <tlhelp32.h>
 #include <psapi.h>
#endif

namespace ek
{

namespace
{
struct Raw
{
    int pid = 0;
    juce::String name;
    double cpuSeconds = -1.0, memoryMB = -1.0;
    int threads = -1;
};

struct CoreTimes { double busy = 0.0, all = 0.0; };

#if JUCE_LINUX || JUCE_BSD
juce::String readSmall (const juce::String& path)
{
    juce::FileInputStream in (juce::File { path });
    return in.openedOk() ? in.readString() : juce::String();
}

std::vector<CoreTimes> readCores()
{
    std::vector<CoreTimes> v;
    for (const auto& line : juce::StringArray::fromLines (readSmall ("/proc/stat")))
    {
        if (! line.startsWith ("cpu") || line.startsWith ("cpu ")) continue;
        const auto f = juce::StringArray::fromTokens (line, " ", "");
        if (f.size() < 8) continue;
        double all = 0.0;
        for (int i = 1; i < f.size(); ++i) all += f[i].getDoubleValue();
        const auto idle = f[4].getDoubleValue() + f[5].getDoubleValue(); // idle and waiting for the disk
        v.push_back ({ all - idle, all });
    }
    return v;
}

Raw readProcess (int pid)
{
    Raw r;
    r.pid = pid;
    const auto stat = readSmall ("/proc/" + juce::String (pid) + "/stat");
    const auto open = stat.indexOfChar ('('), close = stat.lastIndexOfChar (')');
    if (open < 0 || close < open) return r;
    r.name = stat.substring (open + 1, close);
    // After the name: state is field 3, so field n is at n - 3 here
    const auto f = juce::StringArray::fromTokens (stat.substring (close + 2), " ", "");
    if (f.size() < 22) return r;
    static const auto ticks = (double) sysconf (_SC_CLK_TCK);
    static const auto page = (double) sysconf (_SC_PAGESIZE);
    r.cpuSeconds = (f[14 - 3].getDoubleValue() + f[15 - 3].getDoubleValue()) / ticks;
    r.threads = f[20 - 3].getIntValue();
    r.memoryMB = f[24 - 3].getDoubleValue() * page / (1024.0 * 1024.0);
    return r;
}

std::vector<int> children (int self)
{
    // Each thread lists the children it started; where the system doesn't say, look at every process's parent
    std::vector<int> v;
    bool told = false;
    for (const auto& task : juce::File ("/proc/" + juce::String (self) + "/task").findChildFiles (juce::File::findDirectories, false))
    {
        const auto list = task.getChildFile ("children");
        if (! list.existsAsFile()) continue;
        told = true;
        for (const auto& t : juce::StringArray::fromTokens (readSmall (list.getFullPathName()), " \n", ""))
            if (t.getIntValue() > 0) v.push_back (t.getIntValue());
    }
    if (! told)
        for (const auto& d : juce::File ("/proc").findChildFiles (juce::File::findDirectories, false))
            if (const auto pid = d.getFileName().getIntValue(); pid > 0)
            {
                const auto stat = readSmall (d.getChildFile ("stat").getFullPathName());
                const auto close = stat.lastIndexOfChar (')');
                const auto f = juce::StringArray::fromTokens (stat.substring (close + 2), " ", "");
                if (close > 0 && f.size() > 1 && f[1].getIntValue() == self) v.push_back (pid);
            }
    return v;
}

int ownPid() { return (int) getpid(); }

#elif JUCE_MAC
std::vector<CoreTimes> readCores()
{
    std::vector<CoreTimes> v;
    natural_t count = 0;
    processor_info_array_t info = nullptr;
    mach_msg_type_number_t size = 0;
    if (host_processor_info (mach_host_self(), PROCESSOR_CPU_LOAD_INFO, &count, &info, &size) != KERN_SUCCESS) return v;
    const auto* load = reinterpret_cast<const processor_cpu_load_info_data_t*> (info);
    for (natural_t i = 0; i < count; ++i)
    {
        const auto& t = load[i].cpu_ticks;
        const auto busy = (double) t[CPU_STATE_USER] + (double) t[CPU_STATE_SYSTEM] + (double) t[CPU_STATE_NICE];
        v.push_back ({ busy, busy + (double) t[CPU_STATE_IDLE] });
    }
    vm_deallocate (mach_task_self(), (vm_address_t) info, (vm_size_t) size * sizeof (integer_t));
    return v;
}

Raw readProcess (int pid)
{
    Raw r;
    r.pid = pid;
    char name[PROC_PIDPATHINFO_MAXSIZE] {};
    if (proc_name (pid, name, sizeof (name)) > 0) r.name = juce::String::fromUTF8 (name);
    proc_taskinfo info {};
    if (proc_pidinfo (pid, PROC_PIDTASKINFO, 0, &info, sizeof (info)) != (int) sizeof (info)) return r;
    // In units of the machine's clock, which on Apple silicon are not nanoseconds
    static const auto toSeconds = []
    {
        mach_timebase_info_data_t base {};
        mach_timebase_info (&base);
        return base.denom != 0 ? (double) base.numer / (double) base.denom * 1.0e-9 : 1.0e-9;
    }();
    r.cpuSeconds = (double) (info.pti_total_user + info.pti_total_system) * toSeconds;
    r.memoryMB = (double) info.pti_resident_size / (1024.0 * 1024.0);
    r.threads = info.pti_threadnum;
    return r;
}

std::vector<int> children (int self)
{
    std::vector<pid_t> pids (256);
    const auto n = proc_listchildpids (self, pids.data(), (int) (pids.size() * sizeof (pid_t)));
    std::vector<int> v;
    for (int i = 0; i < juce::jlimit (0, (int) pids.size(), n); ++i) if (pids[(size_t) i] > 0) v.push_back ((int) pids[(size_t) i]);
    return v;
}

int ownPid() { return (int) getpid(); }

#elif JUCE_WINDOWS
struct ProcessorTimes { LARGE_INTEGER idle, kernel, user, dpc, interrupt; ULONG count; }; // the NT counters' own layout

std::vector<CoreTimes> readCores()
{
    std::vector<CoreTimes> v;
    using Query = LONG (WINAPI*) (int, void*, ULONG, ULONG*);
    static const auto query = reinterpret_cast<Query> (reinterpret_cast<void*> (GetProcAddress (GetModuleHandleW (L"ntdll.dll"), "NtQuerySystemInformation")));
    if (query == nullptr) return v;
    std::vector<ProcessorTimes> t ((size_t) juce::jmax (1, juce::SystemStats::getNumCpus()) + 64);
    ULONG got = 0;
    if (query (8 /* processor performance */, t.data(), (ULONG) (t.size() * sizeof (ProcessorTimes)), &got) != 0) return v;
    for (size_t i = 0; i < got / sizeof (ProcessorTimes); ++i)
    {
        const auto idle = (double) t[i].idle.QuadPart, all = (double) t[i].kernel.QuadPart + (double) t[i].user.QuadPart; // kernel time includes idle
        v.push_back ({ all - idle, all });
    }
    return v;
}

Raw readProcess (int pid, const juce::String& name, int threads)
{
    Raw r;
    r.pid = pid;
    r.name = name;
    r.threads = threads;
    if (auto h = OpenProcess (PROCESS_QUERY_LIMITED_INFORMATION, FALSE, (DWORD) pid))
    {
        FILETIME made, ended, kernel, user;
        const auto seconds = [] (FILETIME f) { return (double) (((ULONGLONG) f.dwHighDateTime << 32) | f.dwLowDateTime) * 1.0e-7; };
        if (GetProcessTimes (h, &made, &ended, &kernel, &user)) r.cpuSeconds = seconds (kernel) + seconds (user);
        PROCESS_MEMORY_COUNTERS m {};
        if (K32GetProcessMemoryInfo (h, &m, sizeof (m))) r.memoryMB = (double) m.WorkingSetSize / (1024.0 * 1024.0);
        CloseHandle (h);
    }
    return r;
}

int ownPid() { return (int) GetCurrentProcessId(); }
#else
std::vector<CoreTimes> readCores() { return {}; }
Raw readProcess (int pid) { Raw r; r.pid = pid; return r; }
std::vector<int> children (int) { return {}; }
int ownPid() { return 0; }
#endif

std::vector<Raw> readOwnProcesses()
{
    std::vector<Raw> v;
    const auto self = ownPid();
#if JUCE_WINDOWS
    // One look at every process gives the names, the parents and the threads
    const auto snap = CreateToolhelp32Snapshot (TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return { readProcess (self, "EasyKeys", -1) };
    PROCESSENTRY32W e {};
    e.dwSize = sizeof (e);
    std::vector<PROCESSENTRY32W> all;
    for (auto ok = Process32FirstW (snap, &e); ok; ok = Process32NextW (snap, &e)) all.push_back (e);
    CloseHandle (snap);
    for (const auto& p : all)
        if ((int) p.th32ProcessID == self) v.push_back (readProcess (self, juce::String (p.szExeFile), (int) p.cntThreads));
    if (v.empty()) v.push_back (readProcess (self, "EasyKeys", -1));
    for (const auto& p : all)
        if ((int) p.th32ParentProcessID == self && (int) p.th32ProcessID != self)
            v.push_back (readProcess ((int) p.th32ProcessID, juce::String (p.szExeFile), (int) p.cntThreads));
#else
    v.push_back (readProcess (self));
    for (const auto pid : children (self)) v.push_back (readProcess (pid));
#endif
    return v;
}
} // namespace

void SystemUse::sample()
{
    const auto began = juce::Time::getMillisecondCounterHiRes();
    const auto now = began * 0.001;

    const auto times = readCores();
    coreUse.clear();
    if (times.size() == lastCores.size())
        for (size_t i = 0; i < times.size(); ++i)
        {
            const auto all = times[i].all - lastCores[i].all, busy = times[i].busy - lastCores[i].busy;
            coreUse.push_back (all > 0.0 ? juce::jlimit (0.0f, 1.0f, (float) (busy / all)) : 0.0f);
        }
    lastCores.clear();
    for (const auto& t : times) lastCores.push_back ({ t.busy, t.all });

    const auto raw = readOwnProcesses();
    const auto elapsed = now - lastSampleAt;
    std::map<int, double> seen;
    procs.clear();
    for (const auto& r : raw)
    {
        Process p;
        p.pid = r.pid; p.name = r.name; p.memoryMB = r.memoryMB; p.threads = r.threads;
        if (const auto was = lastCpuSeconds.find (r.pid); was != lastCpuSeconds.end() && r.cpuSeconds >= 0.0 && elapsed > 0.0)
            p.cpu = juce::jmax (0.0, (r.cpuSeconds - was->second) / elapsed);
        if (r.cpuSeconds >= 0.0) seen[r.pid] = r.cpuSeconds;
        procs.push_back (p);
    }
    lastCpuSeconds = std::move (seen);
    lastSampleAt = now;
    cost = juce::Time::getMillisecondCounterHiRes() - began;
}

} // namespace ek
