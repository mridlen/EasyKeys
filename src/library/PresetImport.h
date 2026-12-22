#pragma once

#include "../core/Module.h"

namespace ek
{

/** Sounds made for other instruments, turned into settings of ours. They keep their character rather than
    every detail: what one of our instruments cannot do is left out or done in the nearest way there is. */
namespace preset
{
    enum class Kind { dx7, prophet5, nordLead, synth1, virus, obxf, nordLead3, voyager, fm8, nordLead4, micron }; // new ones at the end: banks are kept by their number too

    struct Format
    {
        Kind kind;
        const char *id;         // the folder its banks are kept in
        const char *instrument; // which of ours plays them
        const char *madeFor;    // what they were made for, as its players know it
        const char *files;      // the names such files have
    };
    const std::vector<Format>& formats(); // in the order to offer them
    const Format& formatOf (Kind);

    /** One sound as it was found: only the bytes that describe it, checked and the right size. */
    struct Sound
    {
        juce::String name;
        juce::MemoryBlock data;
    };
    struct Bank
    {
        juce::String name;
        std::vector<Sound> sounds;
    };

    /** Every sound of one kind in a file: a system exclusive dump, a MIDI file with one inside, a Synth1
        preset, or a zip of any of these. Nothing in it is trusted. Empty if there are none. */
    std::vector<Bank> read (Kind, const juce::String& fileName, const juce::MemoryBlock&);

    /** The settings for the instrument that plays it. Not for DX7 and OB sounds, which are loaded as they are. */
    Module::Settings settingsOf (Kind, const juce::MemoryBlock&);

    /** How a bank is kept, and how it is read again: all of it, or only what is in it. */
    juce::MemoryBlock pack (const std::vector<Sound>&);
    juce::StringArray namesIn (const juce::MemoryBlock& packed);
    bool unpack (const juce::MemoryBlock& packed, int index, Sound&);

    constexpr juce::int64 largestFile = 64 << 20;
}

} // namespace ek
