#pragma once

#include <juce_dsp/juce_dsp.h>

namespace ek
{

/** Reads every convolution's impulse responses into shape, one thread for all of them. Use it through a SharedResourcePointer. */
struct ImpulseQueue { juce::dsp::ConvolutionMessageQueue queue; };

} // namespace ek
