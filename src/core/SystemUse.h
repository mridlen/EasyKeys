#pragma once

#include <juce_core/juce_core.h>
#include <atomic>
#include <map>
#include <vector>

namespace ek
{

/** What the computer and EasyKeys's own processes are doing, read from what the system already counts (/proc on
    Linux, Mach and libproc on macOS, Toolhelp and the NT counters on Windows), and only when asked: nothing is
    measured between calls. Message thread. */
class SystemUse
{
public:
    struct Process
    {
        int pid = 0;
        juce::String name;
        double cpu = -1.0;   // the share of one core since the last sample; -1 until there are two
        double memoryMB = -1.0;
        int threads = -1;    // -1 where it can't be read
    };

    /** Reads everything once. Use is worked out between one sample and the next. */
    void sample();

    /** Each core's use between the last two samples, 0 to 1; empty until there are two, or where it can't be read. */
    const std::vector<float>& cores() const noexcept { return coreUse; }

    /** This program first, then the processes it started that are still running (plugins, plugin scans). */
    const std::vector<Process>& processes() const noexcept { return procs; }

    /** How long the last sample took, in milliseconds. */
    double lastCostMs() const noexcept { return cost; }

    /** Counted wherever EasyKeys starts a process, so that one that keeps rising shows. */
    static void processStarted() noexcept { started.fetch_add (1, std::memory_order_relaxed); }
    static int processesStarted() noexcept { return started.load (std::memory_order_relaxed); }

private:
    struct Times { double busy = 0.0, all = 0.0; };
    std::vector<Times> lastCores;
    std::vector<float> coreUse;
    std::map<int, double> lastCpuSeconds; // by pid
    double lastSampleAt = 0.0, cost = 0.0;
    std::vector<Process> procs;
    static inline std::atomic<int> started { 0 };
};

} // namespace ek
