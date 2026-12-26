#pragma once

#include "Pedalboard.h"

namespace ek
{

/** A short riff on a modelled guitar or bass, first without the pedal and then with it, both through a clean amplifier. Takes a
    moment, so not for the message or the audio thread. Empty if `stop` says so meanwhile. */
juce::AudioBuffer<float> renderPedalDemo (const PedalType&, double sampleRate, const std::function<bool()>& stop = {});

} // namespace ek
