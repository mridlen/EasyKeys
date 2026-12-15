#pragma once

#include <juce_core/juce_core.h>

namespace ek
{

/** The songs of one gig, in the order they are played. A song may be in it more than once. */
struct SetList
{
    juce::String name;
    juce::StringArray songs; // by their names in the song library

    std::unique_ptr<juce::XmlElement> toXml() const;
    static SetList fromXml (const juce::XmlElement&);
};

/** The player's set lists, one file each, next to their songs. */
class SetLists
{
public:
    explicit SetLists (juce::File f) : folder (std::move (f)) {}

    juce::StringArray names() const; // in alphabetical order
    bool exists (const juce::String& name) const { return fileFor (name).existsAsFile(); }
    std::optional<SetList> read (const juce::String& name) const;
    juce::Result save (const SetList&); // under its own name, replacing any that has it
    bool remove (const juce::String& name); // to the Trash, where there is one
    juce::StringArray containing (const juce::String& song) const; // the set lists it is in
    juce::StringArray renameSong (const juce::String& from, const juce::String& to); // in every set list; returns those changed
    juce::Result rename (const juce::String& from, const juce::String& to);
    juce::String unusedName() const; // for a new one

private:
    juce::File fileFor (const juce::String& name) const;
    juce::File folder;
};

} // namespace ek
