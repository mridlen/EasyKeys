#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace ek
{

/** CLAP plugins, which JUCE doesn't host by itself. One file can hold several plugins: a description's
    uniqueId says which, made from the plugin's own id. Like the other formats it is only used in the
    programs that plugins run in, so a plugin that misbehaves can't stop the sound. */
class ClapFormat final : public juce::AudioPluginFormat
{
public:
    juce::String getName() const override { return "CLAP"; }
    void findAllTypesForFile (juce::OwnedArray<juce::PluginDescription>&, const juce::String& path) override;
    bool fileMightContainThisPluginType (const juce::String& path) override { return path.endsWithIgnoreCase (".clap"); }
    juce::String getNameOfPluginFromIdentifier (const juce::String& path) override { return juce::File (path).getFileNameWithoutExtension(); }
    bool pluginNeedsRescanning (const juce::PluginDescription&) override { return false; }
    bool doesPluginStillExist (const juce::PluginDescription& d) override { return juce::File (d.fileOrIdentifier).exists(); }
    bool canScanForPlugins() const override { return true; }
    bool isTrivialToScan() const override { return false; }
    juce::StringArray searchPathsForPlugins (const juce::FileSearchPath&, bool recursive, bool) override;
    juce::FileSearchPath getDefaultLocationsToSearch() override;
    bool requiresUnblockedMessageThreadDuringCreation (const juce::PluginDescription&) const override { return false; }

    /** The number a description keeps for a plugin's id, which is text in CLAP. */
    static int numberFor (const juce::String& clapId) { return juce::String ("clap:" + clapId).hashCode(); }

private:
    void createPluginInstance (const juce::PluginDescription&, double rate, int block, PluginCreationCallback) override;
};

} // namespace ek
