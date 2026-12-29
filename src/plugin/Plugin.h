#pragma once

#include "../ui/MainView.h"

namespace ek
{

/** EasyKeys inside a DAW: the same song, sounds and screen as the application, with sound and
    MIDI from the DAW. The screen is made once and lives as long as this, because it does more
    than show: it follows the controllers that have been learned, and the layouts that a keyboard
    switches to. The DAW's window only borrows it. */
class PluginProcessor final : public juce::AudioProcessor
{
public:
    PluginProcessor();
    ~PluginProcessor() override;

    const juce::String getName() const override { return "EasyKeys"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void prepareToPlay (double sampleRate, int maxBlock) override;
    void releaseResources() override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;

    /** Everything the application keeps between runs, but in the DAW's project. */
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void* data, int size) override;

    MainView& view() { return *screen; }
    juce::Point<int> editorSize;

    /** The size chosen last in any of them, for one that is new in a project. 0 when none was. */
    float usualScale() const;
    void setUsualScale (float);

private:
    juce::File scaleFile() const;
    juce::File folder;
    std::unique_ptr<Song> song;
    std::unique_ptr<PatchLibrary> library;
    std::unique_ptr<SongLibrary> songs;
    std::unique_ptr<AudioHost> host;
    juce::PropertySet session; // as the application's settings file, for the project
    std::unique_ptr<MainView> screen;
    juce::CriticalSection arrivedLock;
    juce::MemoryBlock newer; // what the DAW gave, if it is from a newer EasyKeys: given back as it is, never saved over
    std::shared_ptr<const juce::XmlElement> arrived; // from the DAW, until the message thread has loaded it

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginProcessor)
};

} // namespace ek
