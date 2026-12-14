#pragma once

#include <juce_events/juce_events.h>

namespace ek
{

/** Recordings of a real instrument that can be downloaded. */
struct SamplePack
{
    juce::String id; // its folder
    juce::String checksum, name, description;
    juce::int64 bytes = 0;

    static const std::vector<SamplePack>& all();
    bool isInstalled() const;
    juce::String size() const { return juce::String (juce::roundToInt ((double) bytes / 1.0e6)) + " MB"; }

    /** Only what was downloaded for this user can be removed. Returns what went wrong, if anything. */
    bool canBeRemoved() const;
    juce::Result remove() const;
};

/** Downloads packs one after the other, in the background. Whatever goes wrong on the way, a pack
    is either there completely or not at all. Message thread, apart from its own. */
class SampleDownloads final : private juce::Thread, private juce::AsyncUpdater
{
public:
    /** Where to get them. Tests use a folder. */
    explicit SampleDownloads (juce::String address = "https://github.com/mridlen/EasyKeys/releases/download/samples-1/");
    ~SampleDownloads() override;

    void start (const SamplePack&);
    void cancel (const SamplePack&);

    enum class State { idle, waiting, downloading, checking, failed };
    struct Status { State state = State::idle; float done = 0.0f; juce::String problem; };
    Status statusOf (const SamplePack&) const;
    bool isBusy() const;

    std::function<void()> onInstalled; // after each one

private:
    void run() override;
    void handleAsyncUpdate() override { if (onInstalled) onInstalled(); }
    juce::String fetch (const SamplePack&); // empty when it went well
    void show (const SamplePack&, State, float done = 0.0f, juce::String problem = {});
    bool isCancelled (const SamplePack&) const;

    const juce::String address;
    juce::CriticalSection lock;
    std::map<juce::String, Status> statuses;
    std::vector<const SamplePack*> queue; // the first is being worked on
};

} // namespace ek
