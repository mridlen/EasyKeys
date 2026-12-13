#pragma once

#include "../core/Song.h"

namespace ek
{

/** The player's songs, one file each. */
class SongLibrary
{
public:
    explicit SongLibrary (juce::File f) : folder (std::move (f)) {}

    juce::StringArray names() const; // in alphabetical order
    bool exists (const juce::String& name) const { return fileFor (name).existsAsFile(); }
    std::unique_ptr<juce::XmlElement> read (const juce::String& name) const; // null if it can't be read

    /** Saves under a name, which becomes the song's own, replacing any song that has it. */
    juce::Result save (const juce::String& name, Song&);

private:
    juce::File fileFor (const juce::String& name) const;
    juce::File folder;
};

} // namespace ek
