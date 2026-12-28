#pragma once

#include <juce_core/juce_core.h>

namespace ek::saved
{

/** What songs, keysplits, sounds, presets and set lists are saved in: format="1". A file with a higher number is refused, as
    whatever this EasyKeys doesn't know in it would be dropped, and lost when it is saved again.

    Raise it when something is added that an older EasyKeys would lose: an instrument, an effect, or a setting that matters.
    Then let saveState() write the higher number only where that is used: a song without it still opens in older ones, and
    songs that are saved already still compare equal to what is open. It never goes down, and older numbers stay readable
    for ever (see tests/saved). */
inline constexpr int newest = 1;

/** Whether this, or anything saved within it, is from a newer EasyKeys. */
inline bool isNewer (const juce::XmlElement& xml)
{
    for (auto* tag : { "Song", "Keysplit", "Chain", "Module", "SetList", "PlayingSet" })
        if (xml.hasTagName (tag) && xml.getIntAttribute ("format", 1) > newest) return true;
    for (auto* e : xml.getChildIterator())
        if (isNewer (*e)) return true;
    return false;
}

inline juce::String newerProblem (const juce::String& name) { return "\"" + name + "\" is from a newer EasyKeys: update this one to open it"; }

/** Why something couldn't be opened, for the player. xml may be null. */
inline juce::String problem (const juce::String& name, const juce::XmlElement* xml)
{
    return xml != nullptr && isNewer (*xml) ? newerProblem (name) : "\"" + name + "\" could not be read";
}

} // namespace ek::saved
