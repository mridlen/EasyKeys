#pragma once

#include "SongLibrary.h"
#include "SetLists.h"
#include <optional>

namespace ek
{

/** Songs, and perhaps a set list, packed into one file with the recordings and backing tracks
    they use, for another computer or for safe keeping. Sample packs and plugins can't go in:
    they are named, so that what is missing can be told. */
class SongPack
{
public:
    static constexpr const char* extension = ".easykeys";

    /** What songs use besides themselves. */
    struct Uses
    {
        juce::StringArray recordings; // the sample player's, by file name
        juce::StringArray fonts;      // SoundFonts, which stay where they are
        juce::Array<juce::File> tracks;
        juce::StringArray packs, plugins; // sample pack ids, plugin names
        void add (const juce::XmlElement& songState);
    };

    /** songs: by name, as saved. Returns what went wrong, or what had to be left out. Any thread. */
    static juce::Result write (const juce::File& to, const std::vector<std::pair<juce::String, std::unique_ptr<juce::XmlElement>>>& songs,
                               const SetList* set, juce::StringArray& leftOut);

    //==============================================================================
    /** One that has been opened, to be looked at before it is put in. */
    static std::unique_ptr<SongPack> open (const juce::File&, juce::String& problem);

    juce::StringArray songNames() const;
    const std::optional<SetList>& setList() const { return set; }

    /** Songs, and the set list, with the names of some that are there already. */
    juce::StringArray clashes (const SongLibrary&, const SetLists&) const;

    /** Puts the recordings with the player's own, the backing tracks in their folder, and the songs and
        set list in their libraries. Those with names that are taken replace them, or get new names.
        added: what they are called now. */
    juce::Result install (SongLibrary&, SetLists&, const juce::File& tracksFolder, bool replace, juce::StringArray& added);

    /** What it uses that is not on this computer: sample pack names, and plugin names that the list doesn't know. */
    juce::StringArray missingPacks() const;
    juce::StringArray pluginsUsed() const { return plugins; }

private:
    SongPack() = default;
    std::unique_ptr<juce::InputStream> entry (const juce::String& path) const;
    bool copyOut (const juce::String& path, const juce::File& to) const;

    juce::File file;
    std::unique_ptr<juce::ZipFile> zip;
    struct Packed { juce::String name, entry; };
    std::vector<Packed> songs;
    juce::StringArray recordings;
    std::vector<Packed> tracks; // name: as it was called
    juce::StringArray packs, plugins;
    std::optional<SetList> set;
};

} // namespace ek
