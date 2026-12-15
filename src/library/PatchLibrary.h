#pragma once

#include "../plugins/PluginList.h"

namespace ek
{
class Chain;
class Keysplit;

/** Factory sounds (built into the program) and the player's own sounds and keysplits (one
    file each). */
class PatchLibrary
{
public:
    struct Entry
    {
        juce::String name, category;
        int zipIndex = -1;   // factory
        juce::File file;     // user
        bool isKeysplit = false;
        int sampled = -1;    // factory, played by the sampler
        juce::String instrument; // what plays it, as the player knows it. Empty for keysplits.
        int fm = -1;         // factory, played by the FM synth
        int cartridge = -1;  // which voice of the imported DX7 file
        int organ = -1;      // factory, played by the organ
        int ladder = -1;     // factory, played by the 3-osc analog
        int clav = -1;       // factory, played by the clav
        int wave = -1;       // factory, played by the wavetable synth
        int player = -1;     // factory, for the player's own recordings
        juce::String plugin; // which one, for an external instrument
        int vocoder = -1;    // factory, played by the vocoder
        bool isUser() const { return zipIndex < 0 && sampled < 0 && fm < 0 && cartridge < 0 && vocoder < 0 && organ < 0 && ladder < 0 && clav < 0 && wave < 0 && player < 0 && plugin.isEmpty(); }
    };

    static constexpr const char* userCategory = "My sounds";
    static constexpr const char* keysplitCategory = "My keysplits";

    explicit PatchLibrary (juce::File userFolder);

    const std::vector<Entry>& entries() const noexcept { return list; }
    juce::StringArray categories() const;
    int indexOf (const juce::String& name, const juce::String& category) const;

    /** Everything that can be played, in the order to offer it. */
    const juce::StringArray& instruments() const noexcept { return instrumentNames; }
    bool isPlugin (const juce::String& instrument) const { return pluginNames.contains (instrument); }
    int indexOfPlugin (const juce::PluginDescription&) const; // its entry, -1 if it isn't there
    int defaultSound (const juce::String& instrument) const; // an index, or -1

    /** Factory sounds replace the instrument only. The player's own sounds were saved with
        their effects, so they bring those back too. */
    bool load (int index, Chain&) const;
    bool load (int index, Keysplit&) const;

    /** Copies DX7 system exclusive files into the library. Their sounds appear under the name
        of the file. Returns the index of the first, or -1 if there is nothing in them. */
    int importCartridges (const juce::Array<juce::File>&);
    static constexpr const char* fmName = "FM Digital";
    static constexpr const char* organName = "Tonewheel Organ";
    static constexpr const char* ladderName = "3-Osc Analog";
    static constexpr const char* clavName = "Electric Clav";
    static constexpr const char* waveName = "Wavetable Synth";
    static constexpr const char* playerName = "Sample Player";
    static constexpr const char* pluginCategory = "Plugins";
    static constexpr const char* vocoderName = "Vocoder";

    /** Saves under a name, replacing one of the same kind with the same name. */
    juce::Result save (const juce::String& name, const Chain&);
    juce::Result save (const juce::String& name, const Keysplit&);
    bool exists (const juce::String& name, bool keysplit) const { return fileFor (name, keysplit).existsAsFile(); }
    void rescan();

private:
    juce::File fileFor (const juce::String& name, bool keysplit) const;
    juce::Result write (const juce::String& name, bool keysplit, std::unique_ptr<juce::XmlElement>);

    juce::File folder;
    std::unique_ptr<juce::ZipFile> factory;
    std::vector<Entry> list;
    juce::StringArray instrumentNames, pluginNames;
    juce::SharedResourcePointer<PluginList> plugins; // stays for as long as this does
};

} // namespace ek
