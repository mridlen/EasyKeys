#pragma once

#include "../core/Module.h"
#include "../plugins/PluginLink.h"
#include "../plugins/PluginList.h"

namespace ek
{

/** Plays an external plugin, an instrument or an effect. Which one is part of its state, like everything that is set in it. */
class PluginModule final : public Module, private juce::Timer
{
public:
    explicit PluginModule (bool isEffect = false);
    ~PluginModule() override;

    // Message thread
    void choose (const juce::PluginDescription&, const juce::MemoryBlock& state = {});
    void unload(); // and forgets about it
    void wake();    // starts the plugin, if there is one and it isn't running
    void suspend(); // ends it in a moment, to make room. It is as it was once it wakes again.
    void restart();

    /** The plugin's own window. Opens once it has started, if it is still wanted by then. */
    bool hasWindow() const { return link != nullptr && link->hasWindow; }
    void openWindow();
    bool isWindowWanted() const noexcept { return wantsWindow; }

    /** What was last moved in its window, newest first, so that it can be connected to the keyboard. */
    const std::vector<Param*>& recentlyMoved() const noexcept { return recent; }
    int recentVersion() const noexcept { return recentMade; }

    juce::String pluginName() const { return description.name; } // empty for none
    juce::String maker() const { return description.manufacturerName; }
    bool isRunning() const { return link != nullptr && link->state() == PluginLink::State::running; }

    std::vector<Param*> extraParams() const override; // what can be set in it
    int version() const noexcept { return made; }     // goes up when those are others than before

    std::vector<Page> panel() override { return { { "Sound", {} } }; } // has a panel of its own
    juce::String status() const override;
    Remedy remedy() const override;
    juce::String madeBy() const override { return maker(); }
    juce::String displayName() const override { return description.name.isNotEmpty() ? description.name : info.name; }

    void prepareToPlay (double sampleRate, int maxBlock) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    void reset() override;

protected:
    void saveExtra (juce::XmlElement&) const override;
    void loadExtra (const juce::XmlElement&) override;

private:
    struct Control;
    void start();
    void replaceLink (std::unique_ptr<PluginLink>);
    void loaded (const std::vector<PluginLink::Control>&);
    void timerCallback() override { stopTimer(); replaceLink (nullptr); }

    juce::PluginDescription description;
    juce::MemoryBlock state; // as it last said, empty while nothing has been changed
    std::vector<std::unique_ptr<Control>> controls, former; // the former ones may still be on screen
    std::map<juce::String, std::unique_ptr<juce::XmlElement>> learned; // by parameter, for when it has loaded
    std::vector<Param*> recent;
    int made = 0, recentMade = 0;
    bool wantsWindow = false;
    bool isMissing = false, isWanted = false;
    juce::SharedResourcePointer<PluginList> plugins;
    double rate = 0.0;
    int block = 0;

    juce::CriticalSection using_; // the link. The audio thread only tries it.
    std::unique_ptr<PluginLink> link;
};

} // namespace ek
