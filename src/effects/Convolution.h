#pragma once

#include "../core/Module.h"

namespace ek
{

/** A reverb that plays a recording of a space: an impulse response. EasyKeys makes its own (rooms, halls,
    a plate and a spring), comes with a few recorded ones, and the player can choose a file of their own,
    which is copied among their recordings like a sample. */
class ConvolutionReverb : public Module
{
public:
    using Module::Module;

    /** The spaces it makes, the player's own, and then recordings of real spaces that come with it. */
    static const juce::StringArray& spaces();
    static int ownSpace() { return 7; }
    static bool isRecorded (int space) { return space > ownSpace() && space < spaces().size(); }

    /** A file in SampleStore::ownFolder(), as SampleStore::import() named it, or none. Message thread. */
    virtual void setOwn (const juce::String& file) = 0;
    virtual juce::String own() const = 0;

    /** The length, in samples, of the space now heard, once it has been made ready. Any thread. */
    virtual int heardLength() const noexcept = 0;

    /** One of its own spaces, as it makes it: left and right. For the tests. */
    static juce::AudioBuffer<float> makeSpace (int space, double sampleRate, float length = 1.0f);

    /** One of the recordings that come with it, read when it is wanted, at the rate it was recorded at. Empty
        for any other space. */
    static juce::AudioBuffer<float> recordedSpace (int space, double& sampleRate, float length = 1.0f);
};

std::unique_ptr<Module> createConvolution();

} // namespace ek
