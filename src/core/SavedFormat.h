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
inline constexpr int newest = 5;

/** What this module, as it was saved, needs at the least. */
inline int neededFor (const juce::XmlElement& module)
{
    const auto id = module.getStringAttribute ("id");
    if (juce::StringArray { "eq31", "parameq", "delayadv" }.contains (id)) return 5; // 5, with the two EQs and the advanced delay
    // 4, with 1.0.5: what the Hyper Synth says it needs, and an arpeggiator whose order goes to a rhythm
    if (id == "hyper" && module.getIntAttribute ("hyperVersion", 1) >= 3) return 4;
    if (id == "arpeggiator")
        for (auto* p : module.getChildWithTagNameIterator ("Param"))
            if (p->getStringAttribute ("id") == "rhythm" && (p->getDoubleAttribute ("value") > 0.0 || p->hasAttribute ("cc"))) return 4;
    if (id == "filter") return 3; // with the Filter effect
    // 2, with 1.0.1: more chip synths, the tracker sampler and the SoundFont player, and the chips that cartridges added to the 8-Bit Console
    if (juce::StringArray { "pocket", "early", "computer16", "smallwaves", "soundcard", "tracker", "soundfont" }.contains (id)) return 2;
    if (id == "console8")
        for (auto* p : module.getChildWithTagNameIterator ("Param"))
            if (juce::StringArray { "pulse3", "pulse4", "saw", "disk", "short" }.contains (p->getStringAttribute ("id")) && (p->getDoubleAttribute ("value") > 0.0 || p->hasAttribute ("cc"))) return 2;
    return 1;
}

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
