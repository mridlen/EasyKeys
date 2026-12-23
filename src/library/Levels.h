#pragma once

#include <juce_core/juce_core.h>
#include <map>

namespace ek
{

/** By how much a ready-made sound is turned up or down, in dB, so that going from one to the next is no surprise.
    Measured, not set by ear: Levels.cpp is what `easykeys_tests --levels` writes. Message thread. */
float levelOf (const juce::String& instrumentId, const juce::String& sound);

} // namespace ek
