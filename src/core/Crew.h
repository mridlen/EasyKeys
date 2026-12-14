#pragma once

#include <semaphore>
#include <juce_audio_basics/juce_audio_basics.h>

namespace ek
{

/** Threads that help the audio thread, each on a processor core of its own. The audio thread
    hands out jobs that don't depend on each other, does its share, and goes on when all of
    them are done. Nothing here locks or allocates while there is sound. */
class Crew final
{
public:
    Crew();
    ~Crew();

    static int sensibleSize(); // how many helpers suit this computer

    /** Not while run() may be called. The block is how much sound is made at a time. */
    void start (int helpers, double sampleRate, int block);
    void stop();
    int size() const noexcept { return (int) helpers.size(); }

    /** Calls work (context, i) for every i below count, in no particular order, and returns
        when all have finished. From one thread at a time. */
    using Work = void (*) (void* context, int index);
    void run (int count, Work, void* context);

private:
    struct Helper;
    bool takeOne (juce::uint32 round);
    void help();

    std::vector<std::unique_ptr<Helper>> helpers;
    bool urgent = true; // whether the system lets the helpers go before other programs

    // The round of work, how many jobs it has and which is next, all in one number. A helper
    // that wakes up late finds another round there, and can't take a job from the wrong one.
    static constexpr juce::uint64 pack (juce::uint32 round, int count, int next) { return ((juce::uint64) round << 32) | ((juce::uint64) count << 16) | (juce::uint64) next; }
    std::atomic<juce::uint64> ticket { 0 };
    std::atomic<int> unfinished { 0 };
    std::atomic<bool> leaving { false };
    std::counting_semaphore<> bell { 0 };
    juce::uint32 round = 0;
    Work work = nullptr;
    void* context = nullptr;
};

} // namespace ek
