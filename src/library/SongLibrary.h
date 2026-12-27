#pragma once

#include "../core/Song.h"

namespace ek
{

/** Deleted songs and set lists go to the Trash, so that they can be got back. Tests turn it off, to leave it alone. */
inline bool deletedGoToTrash = true;
inline bool removeFile (const juce::File& f) { return f.existsAsFile() && ((deletedGoToTrash && f.moveToTrash()) || f.deleteFile()); }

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
    juce::Result write (const juce::String& name, const juce::XmlElement& songState); // as it is
    juce::File where() const { return folder; }

    /** The last few songs: those in `used`, which are the ones opened or saved last with the latest first, as far as they
        are still there, and then the ones whose files were changed last. */
    juce::StringArray recent (const juce::StringArray& used, int most) const;

    /** Fails if the new name is taken by another song. */
    juce::Result rename (const juce::String& from, const juce::String& to);
    bool remove (const juce::String& name); // to the Trash, where there is one

private:
    juce::File fileFor (const juce::String& name) const;
    juce::File folder;
};

} // namespace ek
