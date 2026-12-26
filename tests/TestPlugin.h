#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

/** A plugin format for the tests. Its plugins are files that only have a name, and the name says how
    they behave. They play a sine, and some keys make them go wrong. */
struct TestPlugin final : juce::AudioPluginInstance
{
    explicit TestPlugin (juce::PluginDescription d)
        : AudioPluginInstance (busesFor (d)), description (std::move (d)), isEffect (! description.isInstrument)
    {
        static_cast<juce::AudioProcessor&> (*this).addParameter (level = new juce::AudioParameterFloat ({ "level", 1 }, "Level", 0.0f, 1.0f, 0.5f));
        static_cast<juce::AudioProcessor&> (*this).addParameter (high = new juce::AudioParameterBool ({ "high", 1 }, "Octave up", false));
    }

    static BusesProperties busesFor (const juce::PluginDescription& d)
    {
        auto b = BusesProperties().withOutput ("Out", juce::AudioChannelSet::stereo());
        return d.isInstrument ? b : b.withInput ("In", juce::AudioChannelSet::stereo());
    }

    static constexpr int crashes = 1, hangs = 2, isSlow = 3, isBroken = 4, turnsItself = 5, tellsTime = 6; // keys, the last as a hand in its window would

    void fillInPluginDescription (juce::PluginDescription& d) const override { d = description; }
    const juce::String getName() const override { return description.name; }
    void prepareToPlay (double r, int) override { rate = r; }
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer& midi) override
    {
        if (isEffect) // twice as loud at its usual level. "Octave up" crashes it.
        {
            if (*high) std::abort();
            b.applyGain (*level * 2.0f);
            return;
        }
        b.clear();
        if (tellsNow) // the tempo and the beat, instead of a sound
        {
            if (auto* head = getPlayHead())
                if (const auto at = head->getPosition())
                    for (int i = 0; i < b.getNumSamples(); ++i)
                    {
                        b.setSample (0, i, (float) (at->getBpm().orFallback (0.0) / 1000.0 + at->getTimeSignature().orFallback (juce::AudioPlayHead::TimeSignature {}).numerator));
                        b.setSample (1, i, (float) (at->getPpqPosition().orFallback (0.0) / 100.0));
                    }
            for (const auto e : midi) if (e.getMessage().isNoteOff()) tellsNow = false;
            return;
        }
        auto isNaN = false;
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            for (const auto e : midi)
            {
                if (e.samplePosition != i) continue;
                const auto m = e.getMessage();
                if (m.isNoteOn())
                {
                    if (m.getNoteNumber() == crashes) std::abort();
                    if (m.getNoteNumber() == hangs) for (;;) juce::Thread::sleep (100);
                    if (m.getNoteNumber() == isSlow) juce::Thread::sleep (300);
                    if (m.getNoteNumber() == isBroken) { isNaN = true; continue; }
                    if (m.getNoteNumber() == turnsItself) { high->setValueNotifyingHost (*high ? 0.0f : 1.0f); continue; }
                    if (m.getNoteNumber() == tellsTime) { tellsNow = true; continue; }
                    note = m.getNoteNumber();
                }
                else if ((m.isNoteOff() && m.getNoteNumber() == note) || m.isAllSoundOff()) note = -1;
            }
            if (note < 0) continue;
            phase += juce::MidiMessage::getMidiNoteInHertz (note) * (*high ? 2.0 : 1.0) / rate;
            for (int ch = 0; ch < b.getNumChannels(); ++ch) b.setSample (ch, i, *level * (float) std::sin (juce::MathConstants<double>::twoPi * phase));
        }
        if (isNaN) b.setSample (0, 0, std::numeric_limits<float>::quiet_NaN());
    }
    using AudioProcessor::processBlock;
    void reset() override { note = -1; }
    void getStateInformation (juce::MemoryBlock& m) override { const float v[] { *level, *high ? 1.0f : 0.0f }; m.replaceAll (v, sizeof (v)); }
    void setStateInformation (const void* d, int n) override
    {
        if (n != 8) return;
        float v[2];
        memcpy (v, d, 8);
        *level = v[0];
        *high = v[1] > 0.5f;
    }
    double getTailLengthSeconds() const override { return 0.0; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool hasEditor() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    const juce::PluginDescription description;
    const bool isEffect;
    juce::AudioParameterFloat* level;
    juce::AudioParameterBool* high;
    double rate = 48000.0, phase = 0.0;
    int note = -1;
    bool tellsNow = false;
};

struct TestFormat final : juce::AudioPluginFormat
{
    juce::String getName() const override { return "Test"; }
    void findAllTypesForFile (juce::OwnedArray<juce::PluginDescription>& to, const juce::String& path) override
    {
        const auto name = juce::File (path).getFileNameWithoutExtension();
        if (name == "Crashes when looked at") std::abort();
        if (name == "Hangs when looked at") for (;;) juce::Thread::sleep (100);
        auto* d = to.add (new juce::PluginDescription());
        d->name = name;
        d->pluginFormatName = getName();
        d->manufacturerName = "Nobody";
        d->fileOrIdentifier = path;
        d->uniqueId = name.hashCode();
        d->isInstrument = ! name.contains ("effect");
        d->numOutputChannels = 2;
        d->numInputChannels = d->isInstrument ? 0 : 2;
        d->category = d->isInstrument ? "Instrument|Synth" : "Fx|Delay";
    }
    bool fileMightContainThisPluginType (const juce::String& f) override { return f.endsWith (".testplugin"); }
    juce::String getNameOfPluginFromIdentifier (const juce::String& f) override { return juce::File (f).getFileNameWithoutExtension(); }
    bool pluginNeedsRescanning (const juce::PluginDescription&) override { return false; }
    bool doesPluginStillExist (const juce::PluginDescription& d) override { return juce::File (d.fileOrIdentifier).exists(); }
    bool canScanForPlugins() const override { return true; }
    bool isTrivialToScan() const override { return false; }
    juce::StringArray searchPathsForPlugins (const juce::FileSearchPath& p, bool recursive, bool) override
    {
        juce::StringArray all;
        for (const auto& f : p.findChildFiles (juce::File::findFiles, recursive, "*.testplugin")) all.add (f.getFullPathName());
        all.sort (false);
        return all;
    }
    juce::FileSearchPath getDefaultLocationsToSearch() override { return {}; }
    bool requiresUnblockedMessageThreadDuringCreation (const juce::PluginDescription&) const override { return false; }

private:
    void createPluginInstance (const juce::PluginDescription& d, double, int, PluginCreationCallback done) override
    {
        if (d.name == "Refuses") return done (nullptr, "It doesn't want to");
        done (std::make_unique<TestPlugin> (d), {});
    }
};
