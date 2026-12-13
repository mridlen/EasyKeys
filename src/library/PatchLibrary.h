#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace ek
{
class Chain;

/** Factory sounds (built into the program) and the player's own (one file each). */
class PatchLibrary
{
public:
    struct Entry
    {
        juce::String name, category;
        int zipIndex = -1;   // factory
        juce::File file;     // user
        bool isUser() const { return zipIndex < 0; }
    };

    static constexpr const char* userCategory = "My sounds";

    explicit PatchLibrary (juce::File userFolder);

    const std::vector<Entry>& entries() const noexcept { return list; }
    juce::StringArray categories() const;
    int indexOf (const juce::String& name, const juce::String& category) const;

    /** Factory sounds replace the instrument only. The player's own sounds were saved with
        their effects, so they bring those back too. */
    bool load (int index, Chain&) const;

    /** Saves the whole chain under a name, replacing one with the same name. */
    juce::Result save (const juce::String& name, const Chain&);
    bool exists (const juce::String& name) const { return fileFor (name).existsAsFile(); }
    void rescan();

private:
    juce::File fileFor (const juce::String& name) const;

    juce::File folder;
    std::unique_ptr<juce::ZipFile> factory;
    std::vector<Entry> list;
};

} // namespace ek
