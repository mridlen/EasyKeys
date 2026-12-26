#pragma once

#include "PluginShared.h"
#include "../core/Urgency.h"
#include <set>
#include <thread>
#include <juce_audio_processors/juce_audio_processors.h>

namespace ek
{

/** The other program: the same executable, started for one plugin or to find out what is in a file. */
class PluginWorker final : private juce::Thread, private juce::AsyncUpdater, private juce::AudioProcessorListener, private juce::AudioPlayHead
{
public:
    /** True if this program was started for that. Then it should do nothing but start() and let
        messages be dispatched. It ends by itself. */
    static bool isWorker (const juce::StringArray& arguments);
    static std::unique_ptr<PluginWorker> start (const juce::StringArray& arguments);

    /** The program that is started for that: this one, unless a helper is set, as the plugin of
        EasyKeys does, which lives in a DAW and so can't start itself. */
    static juce::File program();
    static juce::File helper;
    ~PluginWorker() override;

    /** The formats that can be used. Tests bring one of their own. */
    static void addFormats (juce::AudioPluginFormatManager&);
    static std::function<void (juce::AudioPluginFormatManager&)> extraFormats;

private:
    explicit PluginWorker (const juce::File& memory);
    static void scan (const juce::File& request);

    void run() override; // carries messages
    void handleAsyncUpdate() override;
    void makeSound();
    void load (juce::MemoryInputStream&);
    void use (std::unique_ptr<juce::AudioPluginInstance>, const juce::String& problem);
    void prepare();
    void sayState();
    void showWindow();
    void closeWindow();

    // Any thread
    void audioProcessorParameterChanged (juce::AudioProcessor*, int index, float) override;
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override;
    juce::Optional<PositionInfo> getPosition() const override;

    std::unique_ptr<juce::MemoryMappedFile> memory;
    PluginShared& shared;
    Bell go, done;
    PluginPost post;
    Urgency urgency;
    juce::AudioPluginFormatManager formats;

    juce::CriticalSection lock;
    struct Arrived { PluginMessage type; juce::MemoryBlock data; };
    std::vector<Arrived> arrived;
    std::set<int> moved; // which parameters, since they were last told about

    juce::CriticalSection using_; // the plugin: for making sound, or for preparing it
    std::unique_ptr<juce::AudioPluginInstance> plugin;
    std::unique_ptr<juce::DocumentWindow> window;
    juce::MemoryBlock firstState;
    double rate = 48000.0;
    int block = 512, number = 0;
    bool isPrepared = false;
    std::atomic<juce::uint32> changedAt { 0 }, quietUntil { 0 }; // in milliseconds

    juce::AudioBuffer<float> buffer;
    juce::MidiBuffer midi;
    juce::uint32 resets = 0;
    std::atomic<juce::int64> played { 0 };
    std::atomic<double> tempo { 120.0 }, beat { 0.0 }; // where the piece that is being made begins
    std::atomic<int> beatsInBar { 4 };
    std::thread sound;
};

} // namespace ek
