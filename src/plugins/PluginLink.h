#pragma once

#include "PluginShared.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace ek
{

/** Where the song is as a block begins, for a plugin that keeps time. The beat is below 0 without a song. */
struct SongTime { double tempo = 120.0, beat = -1.0; int beatsInBar = 4; };

/** A plugin that runs in a program of its own, so that EasyKeys goes on whatever happens to it. */
class PluginLink final : private juce::Thread, private juce::AsyncUpdater
{
public:
    struct Control { juce::String id, name, text; float value = 0.0f, defaultValue = 0.0f; int steps = 0; };

    /** Starts it. Nothing here waits for it. */
    PluginLink (const juce::PluginDescription&, double sampleRate, int block, const juce::MemoryBlock& state);
    ~PluginLink() override;

    enum class State { starting, running, failed, stopped }; // failed: it couldn't be loaded. Stopped: it crashed or hangs.
    State state() const noexcept { return current.load(); }
    bool isSlowToStart() const noexcept { return state() == State::starting && juce::Time::getMillisecondCounter() - begun > 20000; } // or it never will

    // On the message thread
    juce::String problem; // once failed
    std::function<void (const std::vector<Control>&)> onLoaded;
    std::function<void (int index, float value, const juce::String& text, bool inWindow)> onControl; // it was moved, by whoever
    std::function<void()> onWindowClosed;
    bool hasWindow = false; // once it has loaded
    std::function<void (const juce::MemoryBlock&)> onState; // after something has changed in it
    std::function<void()> onEnded; // it failed or stopped

    void prepare (double sampleRate, int block);
    void setControl (int index, float value);
    void setState (const juce::MemoryBlock&);
    void showWindow(); // its own, or brings it to the front

    /** Replaces the buffer by what the plugin makes of it. Silence if it isn't ready, or late, or what came in. Audio thread. */
    void render (juce::AudioBuffer<float>&, const juce::MidiBuffer&, bool keepsInput = false, SongTime = {}) noexcept; // as it is, for an effect
    void reset() noexcept { resets.fetch_add (1); } // silence, audio thread

    /** For rendering faster than real time: waits for it as long as it takes. */
    static std::atomic<bool> patient;

private:
    void run() override;
    void handleAsyncUpdate() override;
    bool launch();
    bool answer (double seconds) noexcept;

    const juce::uint32 begun = juce::Time::getMillisecondCounter();
    const juce::String name;
    const juce::File file;
    std::unique_ptr<juce::MemoryMappedFile> memory;
    PluginShared* shared = nullptr;
    std::unique_ptr<Bell> go, done;
    std::unique_ptr<PluginPost> post;
    juce::ChildProcess process;

    std::atomic<State> current { State::starting };
    std::atomic<juce::uint32> wanted { 0 }, resets { 0 };
    std::atomic<double> rate { 48000.0 };

    juce::CriticalSection lock; // for what has arrived and waits for the message thread
    struct Arrived { PluginMessage type; juce::MemoryBlock data; };
    std::vector<Arrived> arrived;

    // Audio thread
    juce::uint32 number = 0;
    juce::MidiBuffer owed; // what it hasn't been told because it was late
    bool isLate = false;
};

} // namespace ek
