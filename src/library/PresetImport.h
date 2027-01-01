#pragma once

#include "../core/Module.h"
#include <optional>

namespace ek
{

/** Sounds made for other instruments, turned into settings of ours. They keep their character rather than
    every detail: what one of our instruments cannot do is left out or done in the nearest way there is. */
namespace preset
{
    enum class Kind { dx7, prophet5, nordLead, synth1, virus, obxf, nordLead3, voyager, fm8, nordLead4, micron, nordLead4Set, cz }; // new ones at the end: banks are kept by their number too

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

    /** The effects that a sound has of its own, in their order. Nothing for sounds that don't bring any information about them. */
    struct Effect
    {
        const char* id; // one of ours
        Module::Settings settings;
    };
    std::optional<std::vector<Effect>> effectsOf (Kind, const juce::MemoryBlock&);

    /** What the buttons that change some knobs at once change them to: the Morph Lead's impulses. Empty for sounds without. */
    std::vector<Module::Settings> impulsesOf (Kind, const juce::MemoryBlock&);

    /** The settings of our arpeggiator, for a sound that was made to play in one. */
    std::optional<Module::Settings> arpeggioOf (Kind, const juce::MemoryBlock&);
    /** The rhythm that it plays to, if the sound has one of its own. */
    struct Beat { bool plays = false; int loudness = 100; bool holdsOn = false; };
    std::vector<Beat> rhythmOf (Kind, const juce::MemoryBlock&);

    /** Some are several sounds at once, layered or side by side on the keyboard: a keysplit of ours. */
    bool isKeysplit (Kind);
    struct Place
    {
        juce::String name; // as its players know it
        Module::Settings settings;
        int low, high;
        std::vector<Module::Settings> impulses;
        std::optional<Module::Settings> arpeggio;
    };
    std::vector<Place> partsOf (Kind, const juce::MemoryBlock&); // empty if it cannot be read

    /** How a bank is kept, and how it is read again: all of it, or only what is in it. */
    juce::MemoryBlock pack (const std::vector<Sound>&);
    juce::StringArray namesIn (const juce::MemoryBlock& packed);
    bool unpack (const juce::MemoryBlock& packed, int index, Sound&);

    constexpr juce::int64 largestFile = 64 << 20;
}

} // namespace ek
