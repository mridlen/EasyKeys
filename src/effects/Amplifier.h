#pragma once

#include "../core/Module.h"

namespace ek
{

/** An amplifier can play files of the player's own: a capture of a real one, and the sound of a loudspeaker. */
class TakesAmpFiles
{
public:
    virtual ~TakesAmpFiles() = default;
    virtual void setCapture (const juce::String& file) = 0; // as Capture::import() named it. Message thread
    virtual void setCabinet (const juce::String& file) = 0; // as SampleStore::import() did
    virtual juce::String capture() const = 0;
    virtual juce::String cabinet() const = 0;
};

} // namespace ek
