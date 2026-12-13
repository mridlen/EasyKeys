#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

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
        bool isUser() const { return zipIndex < 0 && sampled < 0; }
    };

    static constexpr const char* userCategory = "My sounds";
    static constexpr const char* keysplitCategory = "My keysplits";

    explicit PatchLibrary (juce::File userFolder);

    const std::vector<Entry>& entries() const noexcept { return list; }
    juce::StringArray categories() const;
    int indexOf (const juce::String& name, const juce::String& category) const;

    /** Factory sounds replace the instrument only. The player's own sounds were saved with
        their effects, so they bring those back too. */
    bool load (int index, Chain&) const;
    bool load (int index, Keysplit&) const;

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
};

} // namespace ek
